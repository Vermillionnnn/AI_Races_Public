#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
using namespace std;

struct Game {
    int players = 0, n = 0, maxTurns = 0, k = 0, capacity = 20;
    long long seed = 0;
    string decay, growthKind;
    vector<int> speeds, growth;
    vector<double> x, y;
    vector<vector<int>> dist;
};
struct Fleet { int owner, src, dst, sent, arrive, speed, left; };
struct State { int turn = 0; vector<int> owner, ships; vector<Fleet> fleets; };
struct Order { int src, dst, ships, speed; };

bool readInit(Game &g) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") cin >> g.players >> g.n >> g.maxTurns >> g.seed;
        else if (tag == "rules") {
            cin >> g.decay >> g.k;
            string rest; getline(cin, rest); istringstream ss(rest);
            for (int v; ss >> v;) g.speeds.push_back(v);
        } else if (tag == "growth") cin >> g.growthKind >> g.capacity;
        else if (tag == "planet") {
            int id, gr; double x, y; cin >> id >> x >> y >> gr;
            if ((int)g.growth.size() <= id) { g.growth.resize(id + 1); g.x.resize(id + 1); g.y.resize(id + 1); }
            g.growth[id] = gr; g.x[id] = x; g.y[id] = y;
        } else if (tag == "dist") {
            int id; cin >> id;
            if ((int)g.dist.size() <= id) g.dist.resize(id + 1);
            g.dist[id].resize(g.n);
            for (int &d : g.dist[id]) cin >> d;
        } else if (tag == "end") return true;
    }
    return false;
}
bool readTurn(State &s) {
    s = State(); string tag;
    while (cin >> tag) {
        if (tag == "turn") cin >> s.turn;
        else if (tag == "p") {
            int id, o, sh; cin >> id >> o >> sh;
            if ((int)s.owner.size() <= id) { s.owner.resize(id + 1); s.ships.resize(id + 1); }
            s.owner[id] = o; s.ships[id] = sh;
        } else if (tag == "f") {
            Fleet f; cin >> f.owner >> f.src >> f.dst >> f.sent >> f.arrive >> f.speed >> f.left;
            s.fleets.push_back(f);
        } else if (tag == "go") return true;
    }
    return false;
}

struct Bot {
    const Game &g;
    const State &s;
    vector<Fleet> timeline;
    vector<vector<Fleet>> incoming;
    vector<int> available;
    vector<Order> answer;
    vector<int> prod, planetCount, totalShips;
    int horizon;

    Bot(const Game &gg, const State &ss) : g(gg), s(ss), timeline(ss.fleets), available(ss.ships) {
        incoming.resize(g.n);
        for (const Fleet &f : timeline) if (f.dst >= 0 && f.dst < g.n) incoming[f.dst].push_back(f);
        prod.assign(g.players + 1, 0); planetCount = prod; totalShips = prod;
        for (int i = 0; i < g.n; ++i) if (s.owner[i] > 0) {
            prod[s.owner[i]] += g.growth[i]; planetCount[s.owner[i]]++; totalShips[s.owner[i]] += s.ships[i];
        }
        for (const Fleet &f : s.fleets) if (f.owner > 0 && f.owner <= g.players) totalShips[f.owner] += f.arrive;
        horizon = min(60, max(1, g.maxTurns - s.turn));
    }
    int grow(int ships, int gr) const {
        if (g.growthKind == "linear") return gr;
        int cap = g.capacity * gr;
        if (gr <= 0 || ships >= cap) return 0;
        return max(1, (int)(4LL * gr * ships * (cap - ships) / ((long long)cap * cap)));
    }
    int arrival(int sent, int speed, int d) const {
        long long x = 1LL * speed * d;
        if (g.decay == "linear") return (int)(1LL * sent * max(0LL, 1000 - g.k * x) / 1000);
        return (int)(sent * pow(1.0 - g.k / 1000.0, (double)x) + 1e-9);
    }
    int turns(int speed, int d) const { return max(1, (d + speed - 1) / speed); }
    int sentFor(int need, int speed, int d) const {
        if (need <= 0) return 0;
        if (arrival(1000000, speed, d) <= 0) return numeric_limits<int>::max() / 4;
        int lo = 1, hi = max(2, need + 1);
        while (hi < 1000000 && arrival(hi, speed, d) < need) hi *= 2;
        while (lo < hi) { int mid = lo + (hi - lo) / 2; if (arrival(mid, speed, d) >= need) hi = mid; else lo = mid + 1; }
        return lo;
    }
    struct Forecast {
        int owner = 0, ships = 0, oldAtArrival = 0;
        vector<int> group;
    };
    Forecast forecast(int dst, int t) const {
        Forecast r; r.group.assign(g.players + 1, 0);
        int owner = s.owner[dst], ships = s.ships[dst];
        for (int tm = 1; tm <= t; ++tm) {
            if (owner != 0) ships += grow(ships, g.growth[dst]);
            vector<int> force(g.players + 1, 0);
            force[owner] += ships;
            for (const Fleet &f : incoming[dst]) if (f.left == tm && f.owner >= 0 && f.owner <= g.players)
                force[f.owner] += f.arrive;
            if (tm == t) { r.group = force; r.oldAtArrival = owner; }
            int top = -1, second = -1;
            for (int q = 0; q <= g.players; ++q) { top = max(top, force[q]); }
            bool seen = false;
            for (int q = 0; q <= g.players; ++q) if (force[q] != top) {
                if (!seen || force[q] > second) second = force[q], seen = true;
            }
            if (!seen) second = 0;
            vector<int> tied;
            for (int q = 0; q <= g.players; ++q) if (force[q] == top) tied.push_back(q);
            if (tied.size() == 1) { owner = tied[0]; ships = top - second; }
            else if (find(tied.begin(), tied.end(), owner) != tied.end()) ships = 0;
            else { owner = tied[0]; ships = 0; }
        }
        r.owner = owner; r.ships = ships;
        return r;
    }
    vector<Forecast> forecastAll(int dst) const {
        vector<Forecast> out(horizon + 1);
        int owner = s.owner[dst], ships = s.ships[dst];
        for (int tm = 1; tm <= horizon; ++tm) {
            if (owner != 0) ships += grow(ships, g.growth[dst]);
            vector<int> force(g.players + 1, 0);
            force[owner] += ships;
            for (const Fleet &f : incoming[dst]) if (f.left == tm && f.owner >= 0 && f.owner <= g.players)
                force[f.owner] += f.arrive;
            out[tm].group = force;
            out[tm].oldAtArrival = owner;
            int top = -1, second = 0;
            for (int q = 0; q <= g.players; ++q) top = max(top, force[q]);
            bool seen = false;
            for (int q = 0; q <= g.players; ++q) if (force[q] != top) {
                if (!seen || force[q] > second) second = force[q], seen = true;
            }
            vector<int> tied;
            for (int q = 0; q <= g.players; ++q) if (force[q] == top) tied.push_back(q);
            if (tied.size() == 1) { owner = tied[0]; ships = top - second; }
            else if (find(tied.begin(), tied.end(), owner) != tied.end()) ships = 0;
            else { owner = tied[0]; ships = 0; }
            out[tm].owner = owner;
            out[tm].ships = ships;
        }
        return out;
    }
    struct Plan { vector<Order> orders; int dst = -1, t = 0, sent = 0; double score = -1; };

    int reserve(int src, bool defense, bool enemyTarget) const {
        if (defense) return 0;
        int half = g.capacity * g.growth[src] / 2;
        if (g.growthKind == "linear") half = 2 * g.growth[src];
        int late = (s.turn * 4 >= g.maxTurns * 3);
        if (late) return 0;
        if (enemyTarget) {
            int enemyShips = 0;
            for (int q = 2; q <= g.players; ++q) enemyShips = max(enemyShips, totalShips[q]);
            bool advantage = totalShips[1] * 4 >= enemyShips * 5;
            return advantage ? min(half, 2 * g.growth[src]) : half;
        }
        return half;
    }
    Plan makePlan(int dst, int t, int margin, bool defense, bool allowOwn, int forcedNeed = -1, const Forecast *known = nullptr) const {
        Plan p; p.dst = dst; p.t = t;
        Forecast f = known ? *known : forecast(dst, t);
        if (!allowOwn && (f.owner == 1 || s.owner[dst] == 1)) return p;
        if (defense && f.owner == 1) return p;
        int opp = 0;
        for (int q = 0; q <= g.players; ++q) if (q != 1) opp = max(opp, f.group[q]);
        int need = forcedNeed >= 0 ? forcedNeed : opp + margin - f.group[1];
        if (need <= 0) return p;
        struct Opt { int src, speed, usable, needSent, maxArrive; double efficiency; };
        vector<Opt> opts;
        bool enemyTarget = s.owner[dst] > 1 || f.owner > 1 || f.oldAtArrival > 1;
        for (int src = 0; src < g.n; ++src) {
            if (s.owner[src] != 1 || src == dst) continue;
            int usable = available[src] - reserve(src, defense, enemyTarget);
            if (usable <= 0) continue;
            int speed = -1;
            for (int v : g.speeds) if (turns(v, g.dist[src][dst]) == t) { speed = v; break; }
            if (speed < 0) continue;
            int ns = sentFor(need, speed, g.dist[src][dst]);
            int ma = arrival(usable, speed, g.dist[src][dst]);
            if (ma <= 0) continue;
            opts.push_back({src, speed, usable, ns, ma, (double)ma / usable});
        }
        sort(opts.begin(), opts.end(), [](const Opt &a, const Opt &b) {
            if (fabs(a.efficiency - b.efficiency) > 1e-9) return a.efficiency > b.efficiency;
            return a.needSent < b.needSent;
        });
        int remaining = need;
        for (const Opt &o : opts) {
            if (remaining <= 0) break;
            int send = min(o.usable, sentFor(remaining, o.speed, g.dist[o.src][dst]));
            if (send <= 0 || send > o.usable) continue;
            int arr = arrival(send, o.speed, g.dist[o.src][dst]);
            if (arr <= 0) continue;
            p.orders.push_back({o.src, dst, send, o.speed});
            p.sent += send; remaining -= arr;
        }
        if (remaining > 0 || p.orders.empty()) { p.orders.clear(); return p; }
        if (defense) {
            p.score = 100000000.0 / ((t + 0.5) * (t + 0.5)) + 2000.0 * g.growth[dst] / (p.sent + 1);
        } else if (allowOwn) {
            int benefit = 0, a = f.ships, b = f.ships;
            int extra = 0; for (const Order &o : p.orders) extra += arrival(o.ships, o.speed, g.dist[o.src][dst]);
            b += extra;
            for (int z = 0; z < 12; ++z) { int ga = grow(a, g.growth[dst]), gb = grow(b, g.growth[dst]); benefit += gb - ga; a += ga; b += gb; }
            if (benefit <= 0) { p.orders.clear(); return p; }
            p.score = 35.0 * benefit / (p.sent + 2.0) / (1.0 + 0.025 * t);
        } else {
            bool enemy = s.owner[dst] > 1 || f.owner > 1 || f.oldAtArrival > 1;
            double value = g.growth[dst] * (1.0 + 0.025 * g.growth[dst]);
            if (enemy) {
                value *= (g.players == 2 ? 1.65 : 1.30);
                int q = s.owner[dst] > 1 ? s.owner[dst] : (f.owner > 1 ? f.owner : 0);
                if (q > 1) {
                    if (planetCount[q] == 1) value *= 4.0;
                    else if (g.players > 2 && totalShips[q] * 3 < totalShips[1]) value *= 1.2;
                }
            }
            if (s.turn * 5 > g.maxTurns * 4) value *= 2.0;
            double tempo = enemy ? 0.030 : 0.038;
            p.score = 100.0 * value / (p.sent + 4.0) / (1.0 + tempo * t);
            if (p.orders.size() > 1) p.score *= 0.985;
        }
        return p;
    }
    void apply(const Plan &p) {
        for (const Order &o : p.orders) {
            available[o.src] -= o.ships;
            answer.push_back(o);
            Fleet nf{1, o.src, o.dst, o.ships, arrival(o.ships, o.speed, g.dist[o.src][o.dst]), o.speed, p.t};
            timeline.push_back(nf);
            incoming[o.dst].push_back(nf);
        }
    }
    bool hasEnemyAt(int dst, int t) const {
        for (const Fleet &f : timeline) if (f.dst == dst && f.left == t && f.owner > 1) return true;
        return false;
    }
    void decide() {
        // First rescue the earliest visible loss. Later iterations also cover later attack waves.
        for (int it = 0; it < g.n; ++it) {
            Plan best;
            for (int dst = 0; dst < g.n; ++dst) if (s.owner[dst] == 1) {
                for (int t = 1; t <= horizon; ++t) {
                    if (!hasEnemyAt(dst, t)) continue;
                    Forecast f = forecast(dst, t);
                    if (f.owner == 1) continue;
                    Plan p = makePlan(dst, t, max(2, g.growth[dst]), true, true);
                    if (p.score > best.score) best = p;
                    break; // handle this planet's earliest actual loss first
                }
            }
            if (best.score < 0) break;
            apply(best);
        }
        // Economic expansion and attacks, including synchronized multi-planet plans.
        vector<char> claimed(g.n, 0);
        for (int it = 0; it < 2 * g.n + 4; ++it) {
            Plan best;
            for (int dst = 0; dst < g.n; ++dst) {
                if (s.owner[dst] == 1 || claimed[dst]) continue;
                vector<Forecast> futures = forecastAll(dst);
                for (int t = 1; t <= horizon; ++t) {
                    int margin = s.owner[dst] == 0 ? min(2, max(1, g.growth[dst])) : max(2, min(5, g.growth[dst]));
                    Plan p = makePlan(dst, t, margin, false, false, -1, &futures[t]);
                    if (p.score > best.score) best = p;
                }
            }
            if (best.score < 0) break;
            apply(best);
            claimed[best.dst] = 1;
        }
        // Move surplus garrisons to young owned planets when this measurably improves growth.
        for (int it = 0; it < g.n; ++it) {
            Plan best;
            for (int dst = 0; dst < g.n; ++dst) if (s.owner[dst] == 1) {
                int half = g.capacity * g.growth[dst] / 2;
                vector<Forecast> futures = forecastAll(dst);
                for (int t = 1; t <= horizon; ++t) {
                    const Forecast &f = futures[t];
                    if (f.owner != 1 || f.ships >= half) continue;
                    Plan p = makePlan(dst, t, 0, false, true, half - f.ships, &f);
                    if (p.score > best.score) best = p;
                }
            }
            if (best.score < 0) break;
            apply(best);
        }
    }
};

int main() {
    ios::sync_with_stdio(false);
    Game g;
    if (!readInit(g)) return 0;
    sort(g.speeds.begin(), g.speeds.end());
    State s;
    while (readTurn(s)) {
        Bot bot(g, s); bot.decide();
        for (const Order &o : bot.answer) cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        cout << "go" << endl;
    }
    return 0;
}
