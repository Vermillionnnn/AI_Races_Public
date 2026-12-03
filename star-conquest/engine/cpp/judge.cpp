// 星球争夺比赛：C++ 版裁判。
//
// 规则和协议以 ../../rules/接口.md 为准。和 Python 版（../py/engine.py）逐局结果相同：
// 同样的地图、规则、种子和选手，每回合的局面、指令、事件和最终名次都一样，
// 由 ../test_engine.py 对拍检查。只用标准库和 POSIX。
//
// 编译：g++ -O2 -std=c++17 -o temp/star-conquest/bin/judge star-conquest/engine/cpp/judge.cpp
// 用法：judge --map 地图.json [--rules 规则.json] [--seed N] [--out 录像.json] [--log-dir 目录]
//             [--decay linear|exp] [--k N] [--max-turns N] [--turn-ms N] [--growth linear|logistic] [--capacity N] [--json] 选手命令...
// 选手命令交给 /bin/sh 执行，个数要和地图人数一致。--json 时只往标准输出写一行结果 JSON。

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <tuple>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace std;
using ll = long long;

// ================================================================ JSON

struct J {
    enum T { NUL, BOOL, NUM, STR, ARR, OBJ } t = NUL;
    bool b = false;
    double num = 0;
    string s;
    vector<J> a;
    vector<pair<string, J>> o;
    const J* get(const string& k) const {
        for (auto& p : o)
            if (p.first == k) return &p.second;
        return nullptr;
    }
};

struct JsonParser {
    const string& s;
    size_t i = 0;
    explicit JsonParser(const string& src) : s(src) {}
    [[noreturn]] void fail(const string& why) { throw runtime_error("JSON 解析失败（第 " + to_string(i) + " 字节）：" + why); }
    void ws() { while (i < s.size() && isspace((unsigned char)s[i])) i++; }
    bool lit(const char* w) {
        size_t n = strlen(w);
        if (s.compare(i, n, w) == 0) { i += n; return true; }
        return false;
    }
    static void utf8(string& out, unsigned cp) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | cp >> 6); out += (char)(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | cp >> 12); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
        else { out += (char)(0xF0 | cp >> 18); out += (char)(0x80 | (cp >> 12 & 63)); out += (char)(0x80 | (cp >> 6 & 63)); out += (char)(0x80 | (cp & 63)); }
    }
    unsigned hex4() {
        if (i + 4 > s.size()) fail("\\u 不完整");
        unsigned v = stoul(s.substr(i, 4), nullptr, 16);
        i += 4;
        return v;
    }
    string str() {
        if (s[i] != '"') fail("应为字符串");
        i++;
        string out;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) fail("转义不完整");
            char e = s[i++];
            switch (e) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && lit("\\u")) cp = 0x10000 + ((cp - 0xD800) << 10) + (hex4() - 0xDC00);
                    utf8(out, cp);
                    break;
                }
                default: out += e;
            }
        }
        if (i >= s.size()) fail("字符串没有结尾");
        i++;
        return out;
    }
    J value() {
        ws();
        if (i >= s.size()) fail("意外的结尾");
        J v;
        char c = s[i];
        if (c == '{') {
            v.t = J::OBJ;
            i++;
            ws();
            if (s[i] == '}') { i++; return v; }
            while (true) {
                ws();
                string k = str();
                ws();
                if (s[i++] != ':') fail("应为冒号");
                v.o.emplace_back(k, value());
                ws();
                if (s[i] == ',') { i++; continue; }
                if (s[i] == '}') { i++; return v; }
                fail("应为逗号或 }");
            }
        }
        if (c == '[') {
            v.t = J::ARR;
            i++;
            ws();
            if (s[i] == ']') { i++; return v; }
            while (true) {
                v.a.push_back(value());
                ws();
                if (s[i] == ',') { i++; continue; }
                if (s[i] == ']') { i++; return v; }
                fail("应为逗号或 ]");
            }
        }
        if (c == '"') { v.t = J::STR; v.s = str(); return v; }
        if (lit("true")) { v.t = J::BOOL; v.b = true; return v; }
        if (lit("false")) { v.t = J::BOOL; return v; }
        if (lit("null")) return v;
        char* end;
        v.num = strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) fail("无法识别的值");
        i = end - s.c_str();
        v.t = J::NUM;
        return v;
    }
};

J parseJsonFile(const string& path) {
    ifstream f(path, ios::binary);
    if (!f) throw runtime_error("打不开文件：" + path);
    stringstream ss;
    ss << f.rdbuf();
    string text = ss.str();
    JsonParser p(text);
    return p.value();
}

// 输出 JSON 用的小工具
string jstr(const string& s) {
    string out = "\"";
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += (char)c;
    }
    return out + "\"";
}

string jnum(double x) {
    if (x == floor(x) && fabs(x) < 1e15) return to_string((ll)x);
    char b[32];
    for (int prec = 15; prec <= 17; prec++) {  // 最短的能原样读回的写法，和 Python 的 repr 一样短
        snprintf(b, sizeof b, "%.*g", prec, x);
        if (strtod(b, nullptr) == x) break;
    }
    return b;
}

template <class T>
string jarr(const vector<T>& v) {
    string out = "[";
    for (size_t i = 0; i < v.size(); i++) out += (i ? "," : "") + to_string(v[i]);
    return out + "]";
}

// ================================================================ 规则

struct Rules {
    int maxTurns = 200;
    vector<int> speeds{1, 2, 3};
    string decay = "linear";
    ll k = 10;
    int turnMs = 50, initMs = 1000;
    string growth = "linear";
    ll capacity = 0;
    int maxTimeouts = 20;
};

Rules loadRules(const string& path) {
    J j = parseJsonFile(path);
    Rules r;
    if (auto v = j.get("max_turns")) r.maxTurns = (int)v->num;
    if (auto v = j.get("speeds")) { r.speeds.clear(); for (auto& x : v->a) r.speeds.push_back((int)x.num); }
    if (auto v = j.get("decay")) r.decay = v->s;
    if (auto v = j.get("decay_k")) r.k = (ll)v->num;
    if (auto v = j.get("turn_ms")) r.turnMs = (int)v->num;
    if (auto v = j.get("init_ms")) r.initMs = (int)v->num;
    if (auto v = j.get("growth")) r.growth = v->s;
    if (auto v = j.get("capacity")) r.capacity = (ll)v->num;
    if (auto v = j.get("max_timeouts")) r.maxTimeouts = (int)v->num;
    return r;
}

string rulesJson(const Rules& r) {
    return "{\"max_turns\":" + to_string(r.maxTurns) + ",\"speeds\":" + jarr(r.speeds) + ",\"decay\":" + jstr(r.decay) +
           ",\"decay_k\":" + to_string(r.k) + ",\"turn_ms\":" + to_string(r.turnMs) + ",\"init_ms\":" + to_string(r.initMs) +
           ",\"growth\":" + jstr(r.growth) + ",\"capacity\":" + to_string(r.capacity) +
           ",\"max_timeouts\":" + to_string(r.maxTimeouts) + "}";
}

ll arriveShips(ll sent, ll speed, ll dist, const Rules& r) {
    ll x = speed * dist;
    if (r.decay == "linear") {
        ll keep = max(0LL, 1000 - r.k * x);
        return sent * keep / 1000;
    }
    if (r.decay == "exp") return (ll)(sent * pow(1 - r.k / 1000.0, (double)x) + 1e-9);
    throw runtime_error("未知的损耗形式：" + r.decay);
}

// 有主星球本回合产几个兵，和 Python 版 grow() 相同
ll grow(ll ships, ll growth, const Rules& r) {
    if (r.growth == "linear") return growth;
    if (r.growth != "logistic") throw runtime_error("未知的增长形式：" + r.growth);
    ll cap = r.capacity * growth;
    if (ships >= cap) return 0;
    return max(1LL, 4 * growth * ships * (cap - ships) / (cap * cap));
}

ll flightTurns(ll speed, ll dist) { return max(1LL, (dist + speed - 1) / speed); }

// 和 Python 版逐位相同的浮点运算：floor 舍入、sqrt 求距离
double round6(double v) { return floor(v * 1e6 + 0.5) / 1e6; }

pair<double, double> rotate(double x, double y, int k, int n) {
    k = ((k % n) + n) % n;
    if ((4 * k) % n == 0) {
        int q = (4 * k / n) % 4;
        for (int t = 0; t < q; t++) { double nx = -y, ny = x; x = nx; y = ny; }
        return {x, y};
    }
    double a = 2 * M_PI * k / n;
    double c = cos(a), s = sin(a);
    return {round6(x * c - y * s), round6(x * s + y * c)};
}

int ceilDist(double dx, double dy) { return max(1, (int)ceil(sqrt(dx * dx + dy * dy) - 1e-9)); }

struct SplitMix64 {
    uint64_t state;
    int draws = 0;
    explicit SplitMix64(ll seed) : state((uint64_t)seed) {}
    uint64_t next() {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    int choice(const vector<int>& items) { draws++; return items[next() % items.size()]; }
};

// ================================================================ 地图

struct Planet { double x, y; ll growth, ships; bool home; };

struct GameMap {
    string name;
    int n = 0, C = 0, m = 0, N = 0, homeB = -1;
    optional<Planet> center;
    vector<Planet> sector;
    vector<pair<int, int>> gb;  // (扇区, 扇区内编号)，中心星是 (-1, -1)
    vector<ll> growth, initShips;
    vector<int> initOwner;
    vector<vector<int>> dist;

    explicit GameMap(const J& d) {
        auto readP = [](const J& p) {
            Planet q{0, 0, 0, 0, false};
            if (auto v = p.get("x")) q.x = v->num;
            if (auto v = p.get("y")) q.y = v->num;
            q.growth = (ll)p.get("growth")->num;
            q.ships = (ll)p.get("ships")->num;
            if (auto v = p.get("home")) q.home = v->t == J::BOOL ? v->b : v->num != 0;
            return q;
        };
        if (auto v = d.get("name")) name = v->s;
        n = (int)d.get("players")->num;
        if (auto v = d.get("center"); v && v->t == J::OBJ) {
            center = readP(*v);
            if (center->x != 0 || center->y != 0) throw runtime_error("中心星必须在原点");
        }
        for (auto& p : d.get("sector")->a) sector.push_back(readP(p));
        int homes = 0;
        for (int b = 0; b < (int)sector.size(); b++)
            if (sector[b].home) homes++, homeB = b;
        if (homes != 1) throw runtime_error("每个扇区要有且只有一颗母星");
        C = center ? 1 : 0;
        m = (int)sector.size();
        N = C + n * m;
        if (center) gb.push_back({-1, -1});
        for (int g = 0; g < n; g++)
            for (int b = 0; b < m; b++) gb.push_back({g, b});
        for (int i = 0; i < N; i++) {
            const Planet& p = base(i);
            growth.push_back(p.growth);
            initShips.push_back(p.ships);
        }
        initOwner.assign(N, 0);
        for (int g = 0; g < n; g++) initOwner[gid(g, homeB)] = g + 1;
        dist.assign(N, vector<int>(N, 0));
        for (int i = 0; i < N; i++)
            for (int j = 0; j < N; j++)
                if (i != j) dist[i][j] = canonDist(i, j);
    }

    int gid(int g, int b) const { return C + g * m + b; }
    const Planet& base(int i) const { return gb[i].first < 0 ? *center : sector[gb[i].second]; }

    pair<double, double> coords(int i, int rot = 0) const {
        auto [g, b] = gb[i];
        if (g < 0) return {0, 0};
        return rotate(sector[b].x, sector[b].y, g - rot, n);
    }

    int canonDist(int i, int j) const {
        auto [gi, bi] = gb[i];
        auto [gj, bj] = gb[j];
        if (gi < 0 || gj < 0) {
            const Planet& p = sector[gi < 0 ? bj : bi];
            return ceilDist(p.x, p.y);
        }
        auto key = min(make_tuple(bi, bj, ((gj - gi) % n + n) % n), make_tuple(bj, bi, ((gi - gj) % n + n) % n));
        auto [b1, b2, delta] = key;
        const Planet& p1 = sector[b1];
        auto [x2, y2] = rotate(sector[b2].x, sector[b2].y, delta, n);
        return ceilDist(x2 - p1.x, y2 - p1.y);
    }

    int viewId(int seat, int i) const {
        auto [g, b] = gb[i];
        if (g < 0) return i;
        return gid(((g - seat) % n + n) % n, b);
    }
    int globalId(int seat, int v) const {
        auto [g, b] = gb[v];
        if (g < 0) return v;
        return gid((g + seat) % n, b);
    }
    int viewOwner(int seat, int q) const { return q == 0 ? 0 : ((q - 1 - seat) % n + n) % n + 1; }
};

// ================================================================ 对局

struct Fleet { ll owner, src, dst, sent, arrive, speed, total, left; };
struct Order { ll s, d, c, v; };

string fmtNum(double x) {
    if (x == floor(x)) return to_string((ll)x);
    char b[64];
    snprintf(b, sizeof b, "%.6f", x);
    string s = b;
    while (!s.empty() && s.back() == '0') s.pop_back();
    return s;
}

struct Game {
    const GameMap& M;
    Rules rules;
    ll seed;
    SplitMix64 rng;
    int n, turn = 1;
    vector<int> owner;
    vector<ll> ships;
    vector<Fleet> fleets;
    vector<bool> alive;
    vector<int> elimTurn, forfeitTurn;  // 0 表示没有
    bool over = false;
    string endReason;

    Game(const GameMap& m, const Rules& r, ll s)
        : M(m), rules(r), seed(s), rng(s), n(m.n), owner(m.initOwner), ships(m.initShips),
          alive(m.n, true), elimTurn(m.n, 0), forfeitTurn(m.n, 0) {}

    vector<int> viewOrder(int seat) const {
        vector<int> order(M.N);
        for (int i = 0; i < M.N; i++) order[M.viewId(seat, i)] = i;
        return order;
    }

    string initText(int seat) const {
        string out = "init " + to_string(n) + " " + to_string(M.N) + " " + to_string(rules.maxTurns) + " " + to_string(seed) + "\n";
        out += "rules " + rules.decay + " " + to_string(rules.k);
        for (int v : rules.speeds) out += " " + to_string(v);
        out += "\ngrowth " + rules.growth + " " + to_string(rules.capacity) + "\n";
        auto order = viewOrder(seat);
        for (int i : order) {
            auto [x, y] = M.coords(i, seat);
            out += "planet " + to_string(M.viewId(seat, i)) + " " + fmtNum(x) + " " + fmtNum(y) + " " + to_string(M.growth[i]) + "\n";
        }
        for (int i : order) {
            out += "dist " + to_string(M.viewId(seat, i));
            for (int j : order) out += " " + to_string(M.dist[i][j]);
            out += "\n";
        }
        return out + "end\n";
    }

    string turnText(int seat) const {
        string out = "turn " + to_string(turn) + "\n";
        for (int i : viewOrder(seat))
            out += "p " + to_string(M.viewId(seat, i)) + " " + to_string(M.viewOwner(seat, owner[i])) + " " + to_string(ships[i]) + "\n";
        vector<array<ll, 7>> fl;
        for (auto& f : fleets)
            fl.push_back({M.viewOwner(seat, (int)f.owner), M.viewId(seat, (int)f.src), M.viewId(seat, (int)f.dst), f.sent, f.arrive, f.speed, f.left});
        sort(fl.begin(), fl.end());
        for (auto& f : fl) {
            out += "f";
            for (ll v : f) out += " " + to_string(v);
            out += "\n";
        }
        return out + "go\n";
    }

    // 返回本回合事件（JSON 字符串）
    vector<string> step(const vector<vector<Order>>& orders) {
        vector<string> events;
        // 1. 出发
        for (int seat = 0; seat < n; seat++) {
            if (!alive[seat]) continue;
            int q = seat + 1;
            for (const Order& o : orders[seat]) {
                const char* why = nullptr;
                if (!(0 <= o.s && o.s < M.N && 0 <= o.d && o.d < M.N)) why = "星球编号越界";
                else if (o.s == o.d) why = "出发星和目标星相同";
                else if (owner[o.s] != q) why = "出发星不归你";
                else if (find(rules.speeds.begin(), rules.speeds.end(), o.v) == rules.speeds.end()) why = "没有这档速度";
                else if (o.c < 1) why = "兵力至少为 1";
                else if (o.c > ships[o.s]) why = "出发星上的兵不够";
                if (why) {
                    events.push_back("{\"type\":\"invalid\",\"seat\":" + to_string(seat) + ",\"order\":" +
                                     jarr(vector<ll>{o.s, o.d, o.c, o.v}) + ",\"why\":" + jstr(why) + "}");
                    continue;
                }
                ships[o.s] -= o.c;
                ll d = M.dist[o.s][o.d];
                ll t = flightTurns(o.v, d);
                fleets.push_back({q, o.s, o.d, o.c, arriveShips(o.c, o.v, d, rules), o.v, t, t});
            }
        }
        // 2. 产兵
        for (int i = 0; i < M.N; i++)
            if (owner[i] != 0) ships[i] += grow(ships[i], M.growth[i], rules);
        // 3. 飞行
        map<int, vector<Fleet>> arrivals;
        vector<Fleet> flying;
        for (auto& f : fleets) {
            f.left -= 1;
            if (f.left == 0) arrivals[(int)f.dst].push_back(f);
            else flying.push_back(f);
        }
        fleets = flying;
        // 4. 战斗
        for (auto& [i, arr] : arrivals) {
            vector<pair<int, ll>> forces;  // 按出现顺序，和 Python 的 dict 一致
            auto add = [&](int q, ll v) {
                for (auto& p : forces)
                    if (p.first == q) { p.second += v; return; }
                forces.push_back({q, v});
            };
            add(owner[i], ships[i]);
            for (auto& f : arr) add((int)f.owner, f.arrive);
            vector<ll> values;
            for (auto& p : forces) values.push_back(p.second);
            sort(values.rbegin(), values.rend());
            ll top = values[0], second = values.size() > 1 ? values[1] : 0;
            vector<int> tied;
            for (auto& p : forces)
                if (p.second == top) tied.push_back(p.first);
            sort(tied.begin(), tied.end());
            int old = owner[i], nw;
            ll left;
            if (tied.size() == 1) nw = tied[0], left = top - second;
            else if (find(tied.begin(), tied.end(), old) != tied.end()) nw = old, left = 0;
            else {
                nw = rng.choice(tied), left = 0;
                events.push_back("{\"type\":\"tie_random\",\"planet\":" + to_string(i) + ",\"tied\":" + jarr(tied) +
                                 ",\"winner\":" + to_string(nw) + "}");
            }
            if (forces.size() > 1) {
                string fs = "{";
                for (size_t k = 0; k < forces.size(); k++)
                    fs += (k ? "," : "") + jstr(to_string(forces[k].first)) + ":" + to_string(forces[k].second);
                fs += "}";
                events.push_back("{\"type\":\"battle\",\"planet\":" + to_string(i) + ",\"forces\":" + fs +
                                 ",\"owner_before\":" + to_string(old) + ",\"owner_after\":" + to_string(nw) +
                                 ",\"ships_after\":" + to_string(left) + "}");
            }
            owner[i] = nw;
            ships[i] = left;
        }
        // 5. 出局和结束
        for (int seat = 0; seat < n; seat++) {
            if (alive[seat] && !hasAnything(seat + 1)) {
                alive[seat] = false;
                elimTurn[seat] = turn;
                events.push_back("{\"type\":\"eliminated\",\"seat\":" + to_string(seat) + "}");
            }
        }
        if (aliveCount() <= 1) over = true, endReason = "elimination";
        else if (turn >= rules.maxTurns) over = true, endReason = "max_turns";
        turn++;
        return events;
    }

    string forfeit(int seat, const string& why) {
        int q = seat + 1;
        alive[seat] = false;
        forfeitTurn[seat] = turn;
        for (int i = 0; i < M.N; i++)
            if (owner[i] == q) owner[i] = 0;
        vector<Fleet> keep;
        for (auto& f : fleets)
            if (f.owner != q) keep.push_back(f);
        fleets = keep;
        if (aliveCount() <= 1) over = true, endReason = "forfeit";
        return "{\"type\":\"forfeit\",\"seat\":" + to_string(seat) + ",\"why\":" + jstr(why) + "}";
    }

    int aliveCount() const { return (int)count(alive.begin(), alive.end(), true); }

    bool hasAnything(int q) const {
        if (find(owner.begin(), owner.end(), q) != owner.end()) return true;
        for (auto& f : fleets)
            if (f.owner == q) return true;
        return false;
    }

    ll totalShips(int seat) const {
        int q = seat + 1;
        ll t = 0;
        for (int i = 0; i < M.N; i++)
            if (owner[i] == q) t += ships[i];
        for (auto& f : fleets)
            if (f.owner == q) t += f.arrive;
        return t;
    }

    ll production(int seat) const {
        ll t = 0;
        for (int i = 0; i < M.N; i++)
            if (owner[i] == seat + 1) t += M.growth[i];
        return t;
    }

    // 活到最后的按产量排，不看兵力；出局的按出局回合；判负的排最后
    vector<int> ranks() const {
        vector<pair<int, ll>> keys;
        for (int s = 0; s < n; s++) {
            if (alive[s]) keys.push_back({2, production(s)});
            else if (!forfeitTurn[s]) keys.push_back({1, elimTurn[s]});
            else keys.push_back({0, forfeitTurn[s]});
        }
        vector<int> r;
        for (int s = 0; s < n; s++) {
            int better = 0;
            for (auto& k : keys)
                if (k > keys[s]) better++;
            r.push_back(1 + better);
        }
        return r;
    }

    // 两两得分：名次相同各 0.5；名次低的一方出局或判负是真打赢 1 比 0；都活着按产量分出高低是小胜 0.75 比 0.25
    vector<vector<double>> pairScores() const {
        auto r = ranks();
        vector<vector<double>> s(n, vector<double>(n, 0));
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n; j++) {
                if (i == j) continue;
                if (r[i] == r[j]) { s[i][j] = 0.5; continue; }
                int loser = r[i] < r[j] ? j : i;
                double win = alive[loser] ? 0.75 : 1.0;
                s[i][j] = r[i] < r[j] ? win : 1 - win;
            }
        return s;
    }

    string snapshot() const {
        string fl = "[";
        for (size_t k = 0; k < fleets.size(); k++) {
            auto& f = fleets[k];
            fl += (k ? "," : "") + jarr(vector<ll>{f.owner, f.src, f.dst, f.sent, f.arrive, f.speed, f.total, f.left});
        }
        return "\"t\":" + to_string(turn) + ",\"owner\":" + jarr(owner) + ",\"ships\":" + jarr(ships) + ",\"fleets\":" + fl + "]";
    }
};

// ================================================================ 进程

double now() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

string strip(const string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

struct Bot {
    pid_t pid = -1;
    int in = -1, out = -1;  // 写给选手的、从选手读的
    string buf;
    vector<string> cur;
    bool dead = false, closed = false;
    int owed = 0;       // 超时的回合还没收到的 go 个数；之后收到的先抵掉，晚到的指令作废
    double sentAt = 0;  // 最近一次发完局面的时刻，计时从这里开始

    Bot(const string& cmd, const string& logPath) {
        int pin[2], pout[2];
        // 不用 Linux 才有的 pipe2，macOS 也能编译
        if (pipe(pin) || pipe(pout)) throw runtime_error("建管道失败");
        for (int fd : {pin[0], pin[1], pout[0], pout[1]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
        int err = logPath.empty() ? open("/dev/null", O_WRONLY | O_CLOEXEC)
                                  : open(logPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        pid = fork();
        if (pid < 0) throw runtime_error("fork 失败");
        if (pid == 0) {
            dup2(pin[0], 0);
            dup2(pout[1], 1);
            if (err >= 0) dup2(err, 2);
            string full = "exec " + cmd;
            execl("/bin/sh", "sh", "-c", full.c_str(), (char*)nullptr);
            _exit(127);
        }
        close(pin[0]);
        close(pout[1]);
        if (err >= 0) close(err);
        in = pin[1];
        out = pout[0];
        fcntl(out, F_SETFL, fcntl(out, F_GETFL) | O_NONBLOCK);
    }

    void send(const string& text) {
        if (dead) return;
        size_t off = 0;
        while (off < text.size()) {
            ssize_t w = write(in, text.data() + off, text.size() - off);
            if (w < 0) {
                if (errno == EINTR) continue;
                dead = true;
                return;
            }
            off += w;
        }
        sentAt = now();
    }

    // 缓冲区里有完整的一回合输出（以 go 结尾）就取出来
    bool take(vector<string>& lines) {
        size_t p;
        while ((p = buf.find('\n')) != string::npos) {
            string line = strip(buf.substr(0, p));
            buf.erase(0, p + 1);
            if (line == "go") {
                if (owed) {  // 前面超时回合晚到的输出，丢掉
                    owed--;
                    cur.clear();
                    continue;
                }
                lines.swap(cur);
                cur.clear();
                return true;
            }
            if (!line.empty()) cur.push_back(line);
        }
        return false;
    }

    void feed() {
        char chunk[65536];
        ssize_t r = read(out, chunk, sizeof chunk);
        if (r > 0) buf.append(chunk, r);
        else if (r == 0) dead = true;
        else if (errno != EAGAIN && errno != EINTR) dead = true;
    }

    void finish(bool nowKill) {
        if (closed) return;
        closed = true;
        close(in);
        bool exited = false;
        double until = now() + (nowKill ? 0 : 1);
        while (true) {
            int st;
            pid_t r = waitpid(pid, &st, WNOHANG);
            if (r == pid || r < 0) { exited = true; break; }
            if (now() >= until) break;
            usleep(2000);
        }
        if (!exited) {
            kill(pid, SIGKILL);
            waitpid(pid, nullptr, 0);
        }
        close(out);
    }
};

struct Got { vector<string> lines; string status; double ms; };

map<int, Got> collect(vector<Bot>& bots, const vector<int>& seats, double limit) {
    // 所有选手同时思考：一起等，每个人从发完他的局面起各自计时
    vector<int> pending = seats;
    map<int, Got> out;
    while (!pending.empty()) {
        vector<int> still;
        double t = now();
        for (int seat : pending) {
            vector<string> lines;
            if (bots[seat].take(lines)) {
                if (t <= bots[seat].sentAt + limit) out[seat] = {lines, "ok", (t - bots[seat].sentAt) * 1000};
                else out[seat] = {{}, "timeout", limit * 1000};  // go 晚到了：这回合算超时，晚到的指令作废
            }
            else if (bots[seat].dead) out[seat] = {{}, "exited", 0};
            else if (t >= bots[seat].sentAt + limit) out[seat] = {{}, "timeout", limit * 1000}, bots[seat].owed++;
            else still.push_back(seat);
        }
        pending = still;
        if (pending.empty()) break;
        double first = bots[pending[0]].sentAt;
        for (int seat : pending) first = min(first, bots[seat].sentAt);
        double remaining = first + limit - now();
        if (remaining <= 0) continue;
        vector<pollfd> fds;
        for (int seat : pending) fds.push_back({bots[seat].out, POLLIN, 0});
        // 用 poll 而不是 Linux 才有的 ppoll；毫秒向上取整，到点后下一轮判超时
        int r = poll(fds.data(), fds.size(), (int)ceil(remaining * 1000));
        if (r > 0)
            for (size_t k = 0; k < fds.size(); k++)
                if (fds[k].revents) bots[pending[k]].feed();
    }
    return out;
}

bool isInt(const string& p) {
    size_t i = (p[0] == '+' || p[0] == '-') ? 1 : 0;
    if (i >= p.size()) return false;
    for (; i < p.size(); i++)
        if (p[i] < '0' || p[i] > '9') return false;
    return true;
}

void parseOrders(const vector<string>& lines, vector<Order>& orders, int& bad) {
    for (auto& line : lines) {
        istringstream ss(line);
        vector<string> parts;
        for (string p; ss >> p;) parts.push_back(p);
        bool ok = parts.size() == 4;
        for (auto& p : parts) ok = ok && isInt(p) && p.size() < 19;
        if (!ok) { bad++; continue; }
        orders.push_back({stoll(parts[0]), stoll(parts[1]), stoll(parts[2]), stoll(parts[3])});
    }
}

struct Stat { int timeouts = 0, invalid = 0, unparsed = 0; double maxMs = 0; string status = "ok"; };

// 跑一局，返回 (录像 JSON, 结果 JSON)
pair<string, string> play(const GameMap& gmap, const Rules& rules, const vector<string>& cmds, ll seed,
                          const string& logDir, bool record) {
    if ((int)cmds.size() != gmap.n)
        throw runtime_error("这张图要 " + to_string(gmap.n) + " 个选手，给了 " + to_string(cmds.size()) + " 个");
    Game game(gmap, rules, seed);
    vector<Bot> bots;
    bots.reserve(cmds.size());
    for (size_t s = 0; s < cmds.size(); s++)
        bots.emplace_back(cmds[s], logDir.empty() ? "" : logDir + "/seat" + to_string(s) + ".stderr.txt");
    vector<Stat> stats(cmds.size());
    string turns;
    for (int s = 0; s < gmap.n; s++) bots[s].send(game.initText(s));
    bool first = true;
    while (!game.over) {
        string before = game.snapshot();
        vector<vector<Order>> orders(gmap.n);
        vector<int> seats;
        for (int s = 0; s < gmap.n; s++)
            if (game.alive[s]) bots[s].send(game.turnText(s)), seats.push_back(s);
        double limit = (rules.turnMs + (first ? rules.initMs : 0)) / 1000.0;
        auto got = collect(bots, seats, limit);
        vector<string> events;
        for (auto& [seat, g] : got) {
            Stat& st = stats[seat];
            if (g.status == "timeout") {  // 超时：这回合空过；累计到 maxTimeouts 次判负
                st.timeouts++;
                events.push_back("{\"type\":\"timeout\",\"seat\":" + to_string(seat) + ",\"count\":" +
                                 to_string(st.timeouts) + "}");
                if (st.timeouts < rules.maxTimeouts) continue;
            }
            if (g.status != "ok") {
                st.status = g.status;
                events.push_back(game.forfeit(seat, g.status));
                bots[seat].finish(true);
                continue;
            }
            st.maxMs = max(st.maxMs, round(g.ms * 10) / 10);
            vector<Order> parsed;
            parseOrders(g.lines, parsed, st.unparsed);
            for (auto& o : parsed)
                orders[seat].push_back({0 <= o.s && o.s < gmap.N ? gmap.globalId(seat, (int)o.s) : -1,
                                        0 <= o.d && o.d < gmap.N ? gmap.globalId(seat, (int)o.d) : -1, o.c, o.v});
        }
        first = false;
        if (!game.over)
            for (auto& e : game.step(orders)) events.push_back(e);
        for (auto& e : events)
            if (e.rfind("{\"type\":\"invalid\",\"seat\":", 0) == 0) stats[stoi(e.substr(25))].invalid++;
        if (record) {
            string os = "[";
            for (int s = 0; s < gmap.n; s++) {
                os += s ? ",[" : "[";
                for (size_t k = 0; k < orders[s].size(); k++) {
                    auto& o = orders[s][k];
                    os += (k ? "," : "") + jarr(vector<ll>{o.s, o.d, o.c, o.v});
                }
                os += "]";
            }
            os += "]";
            string ev = "[";
            for (size_t k = 0; k < events.size(); k++) ev += (k ? "," : "") + events[k];
            ev += "]";
            turns += (turns.empty() ? "{" : ",{") + before + ",\"orders\":" + os + ",\"events\":" + ev + "}";
        }
    }
    for (auto& b : bots) b.finish(false);

    vector<ll> totals;
    for (int s = 0; s < gmap.n; s++) totals.push_back(game.totalShips(s));
    string st = "[";
    for (size_t s = 0; s < stats.size(); s++) {
        st += (s ? "," : "") + string("{\"timeouts\":") + to_string(stats[s].timeouts) + ",\"invalid\":" +
              to_string(stats[s].invalid) + ",\"unparsed\":" +
              to_string(stats[s].unparsed) + ",\"max_ms\":" + jnum(stats[s].maxMs) + ",\"status\":" + jstr(stats[s].status) + "}";
    }
    st += "]";
    vector<ll> prod;
    string alive = "[", scores = "[";
    for (int s = 0; s < gmap.n; s++) {
        prod.push_back(game.production(s));
        alive += string(s ? "," : "") + (game.alive[s] ? "true" : "false");
    }
    auto ps = game.pairScores();
    for (int i = 0; i < gmap.n; i++) {
        scores += i ? ",[" : "[";
        for (int j = 0; j < gmap.n; j++) scores += (j ? "," : "") + jnum(ps[i][j]);
        scores += "]";
    }
    alive += "]";
    scores += "]";
    string result = "{\"ranks\":" + jarr(game.ranks()) + ",\"scores\":" + scores + ",\"turns\":" + to_string(game.turn - 1) +
                    ",\"reason\":" + jstr(game.endReason) + ",\"alive\":" + alive + ",\"production\":" + jarr(prod) +
                    ",\"ships\":" + jarr(totals) + ",\"stats\":" + st + "}";

    string replay;
    if (record) {
        string players = "[";
        for (size_t s = 0; s < cmds.size(); s++) players += (s ? "," : "") + jstr(cmds[s]);
        players += "]";
        string planets = "[";
        for (int i = 0; i < gmap.N; i++) {
            auto [x, y] = gmap.coords(i);
            planets += (i ? "," : "") + string("{\"x\":") + jnum(x) + ",\"y\":" + jnum(y) + ",\"growth\":" + to_string(gmap.growth[i]) + "}";
        }
        planets += "]";
        replay = "{\"map\":" + jstr(gmap.name) + ",\"players\":" + players + ",\"seed\":" + to_string(seed) +
                 ",\"rules\":" + rulesJson(rules) + ",\"planets\":" + planets + ",\"turns\":[" + turns +
                 "],\"final\":{" + game.snapshot() + "},\"result\":" + result + "}";
    }
    return {replay, result};
}

// ================================================================ 命令行

void mkdirs(const string& path) {
    for (size_t p = 1; p <= path.size(); p++)
        if (p == path.size() || path[p] == '/') mkdir(path.substr(0, p).c_str(), 0755);
}

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    string mapPath, rulesPath = "star-conquest/engine/rules.json", outPath, logDir;
    ll seed = 0;
    bool json = false;
    optional<string> decay;
    optional<ll> k, maxTurns, turnMs, capacity;
    optional<string> growth;
    vector<string> cmds;
    try {
        for (int i = 1; i < argc; i++) {
            string a = argv[i];
            auto val = [&]() -> string {
                if (i + 1 >= argc) throw runtime_error(a + " 后面缺参数");
                return argv[++i];
            };
            if (a == "--map") mapPath = val();
            else if (a == "--rules") rulesPath = val();
            else if (a == "--seed") seed = stoll(val());
            else if (a == "--out") outPath = val();
            else if (a == "--log-dir") logDir = val();
            else if (a == "--decay") decay = val();
            else if (a == "--k") k = stoll(val());
            else if (a == "--max-turns") maxTurns = stoll(val());
            else if (a == "--turn-ms") turnMs = stoll(val());
            else if (a == "--growth") growth = val();
            else if (a == "--capacity") capacity = stoll(val());
            else if (a == "--json") json = true;
            else if (a == "-h" || a == "--help") {
                cout << "用法：judge --map 地图.json [--rules 规则.json] [--seed N] [--out 录像.json] [--log-dir 目录]\n"
                        "             [--decay linear|exp] [--k N] [--max-turns N] [--turn-ms N] [--growth linear|logistic] [--capacity N] [--json] 选手命令...\n";
                return 0;
            } else if (a.rfind("--", 0) == 0) throw runtime_error("不认识的参数：" + a);
            else cmds.push_back(a);
        }
        if (mapPath.empty()) throw runtime_error("要用 --map 指定地图");
        Rules rules = loadRules(rulesPath);
        if (decay) rules.decay = *decay;
        if (k) rules.k = *k;
        if (maxTurns) rules.maxTurns = (int)*maxTurns;
        if (turnMs) rules.turnMs = (int)*turnMs;
        if (growth) rules.growth = *growth;
        if (capacity) rules.capacity = *capacity;
        GameMap gmap(parseJsonFile(mapPath));
        if (!logDir.empty()) mkdirs(logDir);
        auto [replay, result] = play(gmap, rules, cmds, seed, logDir, !outPath.empty());
        if (!outPath.empty()) {
            size_t slash = outPath.rfind('/');
            if (slash != string::npos) mkdirs(outPath.substr(0, slash));
            ofstream(outPath, ios::binary) << replay;
        }
        if (json) {
            cout << result << endl;
            return 0;
        }
        J r = JsonParser(result).value();
        cout << "回合 " << (ll)r.get("turns")->num << "，结束原因 " << r.get("reason")->s << "\n";
        for (size_t s = 0; s < cmds.size(); s++) {
            const J& st = r.get("stats")->a[s];
            char line[512];
            snprintf(line, sizeof line, "  座位 %zu  名次 %d  兵力 %5lld  无效指令 %d  解析失败 %d  最慢 %.1f ms  %s  ", s,
                     (int)r.get("ranks")->a[s].num, (ll)r.get("ships")->a[s].num, (int)st.get("invalid")->num,
                     (int)st.get("unparsed")->num, st.get("max_ms")->num, st.get("status")->s.c_str());
            cout << line << cmds[s] << "\n";
        }
    } catch (const exception& e) {
        cerr << "judge：" << e.what() << "\n";
        return 2;
    }
    return 0;
}
