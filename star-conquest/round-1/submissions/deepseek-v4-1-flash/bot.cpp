// 星球争夺 bot：贪心经济 + 防守 + 进攻
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

struct Game {
    int players = 0, n = 0, maxTurns = 0;
    long long seed = 0;
    string decay = "linear";
    int k = 15;
    vector<int> speeds;
    string growthType = "logistic";
    int capMul = 20;
    vector<double> px, py;
    vector<int> g;
    vector<vector<int>> dist;
};

struct Fleet {
    int owner, src, dst, sent, arrive, speed, left;
};

struct State {
    int turn = 0;
    vector<int> owner, ships;
    vector<Fleet> fleets;
};

bool readInit(Game& g) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") {
            cin >> g.players >> g.n >> g.maxTurns >> g.seed;
        } else if (tag == "rules") {
            cin >> g.decay >> g.k;
            string rest;
            getline(cin, rest);
            istringstream ss(rest);
            for (int v; ss >> v;) g.speeds.push_back(v);
        } else if (tag == "growth") {
            cin >> g.growthType >> g.capMul;
        } else if (tag == "planet") {
            int id, gr;
            double x, y;
            cin >> id >> x >> y >> gr;
            g.px.push_back(x);
            g.py.push_back(y);
            g.g.push_back(gr);
        } else if (tag == "dist") {
            int id;
            cin >> id;
            vector<int> row(g.n);
            for (int& d : row) cin >> d;
            g.dist.push_back(row);
        } else if (tag == "end") {
            return true;
        }
    }
    return false;
}

bool readTurn(State& s) {
    s = State();
    string tag;
    while (cin >> tag) {
        if (tag == "turn") {
            cin >> s.turn;
        } else if (tag == "p") {
            int id, o, sh;
            cin >> id >> o >> sh;
            s.owner.push_back(o);
            s.ships.push_back(sh);
        } else if (tag == "f") {
            Fleet f;
            cin >> f.owner >> f.src >> f.dst >> f.sent >> f.arrive >> f.speed >> f.left;
            s.fleets.push_back(f);
        } else if (tag == "go") {
            return true;
        }
    }
    return false;
}

int arriveShips(const Game& g, int sent, int speed, int d) {
    long long x = (long long)speed * d;
    if (g.decay == "linear") {
        long long keep = max(0LL, 1000LL - (long long)g.k * x);
        return (int)((long long)sent * keep / 1000LL);
    }
    return (int)(sent * pow(1.0 - g.k / 1000.0, (double)x) + 1e-9);
}

int keepPermille(const Game& g, int speed, int d) {
    long long x = (long long)speed * d;
    if (g.decay == "linear") return (int)max(0LL, 1000LL - (long long)g.k * x);
    return (int)(1000.0 * pow(1.0 - g.k / 1000.0, (double)x) + 1e-9);
}

int flightTurns(int speed, int d) { return max(1, (d + speed - 1) / speed); }

int grow1(const Game& g, int ships, int gr) {
    if (g.growthType == "linear") return gr;
    long long K = (long long)g.capMul * gr;
    if (K <= 0) return 0;
    if (ships >= K) return 0;
    long long val = 4LL * gr * ships * (K - ships) / (K * K);
    return (int)max(1LL, val);
}

struct Ev { int t, o, a; };

struct SimOut {
    int own = 0, sh = 0;
    int lossTurn = -1;
    int lossNeed = 0;
};

// 只模拟一颗星；horizon 回合。lossTurn 是“我第一次丢掉它”的回合，
// lossNeed 是若该回合额外到达这么多友军就能守住（至少剩 1）。
SimOut simulate(const Game& g, int p, int own, int sh, vector<Ev> ev, int horizon) {
    sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
    SimOut r;
    int idx = 0;
    for (int t = 1; t <= horizon; t++) {
        if (own != 0) sh += grow1(g, sh, g.g[p]);
        int amt[5] = {0, 0, 0, 0, 0};
        bool any = false;
        while (idx < (int)ev.size() && ev[idx].t <= t) {
            int o = ev[idx].o;
            if (o >= 0 && o <= 4) amt[o] += ev[idx].a;
            any = true;
            idx++;
        }
        if (!any) continue;
        int old = own;
        amt[old] += sh;
        int bv = -1, cnt = 0, second = 0, best = -1;
        for (int q = 0; q <= 4; q++) {
            int v = amt[q];
            if (v <= 0) continue;
            if (v > bv) { second = bv; bv = v; best = q; cnt = 1; }
            else if (v == bv) { cnt++; second = bv; }
            else if (v > second) second = v;
        }
        if (bv <= 0) continue;
        int newOwn, left;
        if (cnt == 1) { newOwn = best; left = bv - second; }
        else {
            bool oldIn = false;
            int ft = -1;
            for (int q = 0; q <= 4; q++) if (amt[q] == bv) { if (q == old) oldIn = true; if (ft < 0) ft = q; }
            if (oldIn) { newOwn = old; left = 0; }
            else { newOwn = ft; left = 0; }
        }
        if (r.lossTurn < 0 && old == 1 && newOwn != 1) {
            int myF = amt[1], topE = 0;
            for (int q = 0; q <= 4; q++) if (q != 1) topE = max(topE, amt[q]);
            r.lossTurn = t;
            r.lossNeed = max(0, topE + 1 - myF);
        }
        own = newOwn;
        sh = max(0, left);
    }
    r.own = own;
    r.sh = sh;
    return r;
}

struct Order { int src, dst, ships, speed; };

vector<Order> decide(const Game& g, const State& s, vector<char>& isHome) {
    int N = g.n;
    vector<Order> orders;
    vector<int> used(N, 0);
    vector<vector<Ev>> ev(N);
    for (const Fleet& f : s.fleets)
        if (f.dst >= 0 && f.dst < N) ev[f.dst].push_back({f.left, f.owner, f.arrive});

    if ((int)isHome.size() != N) {
        isHome.assign(N, 0);
        for (int i = 0; i < N; i++) if (s.owner[i] != 0) isHome[i] = 1;
    }
    static int myHome = -1;
    if (myHome < 0)
        for (int i = 0; i < N; i++) if (s.owner[i] == 1) { myHome = i; break; }

    int horizon = min(80, max(10, g.maxTurns - s.turn + 2));

    // 判断经济是否领先：领先时更保守，落后时更激进
    int myProd = 0;
    vector<int> otherProd(g.players + 1, 0);
    for (int i = 0; i < N; i++) {
        if (s.owner[i] == 1) myProd += g.g[i];
        else if (s.owner[i] >= 2) otherProd[s.owner[i]] += g.g[i];
    }
    int maxOther = 0;
    for (int q = 2; q <= g.players; q++) maxOther = max(maxOther, otherProd[q]);
    bool ahead = (g.players != 3) && (myProd > maxOther + 1);

    // ---------------- 防守 ----------------
    vector<char> hopeless(N, 0), lostBase(N, 0);
    for (int p = 0; p < N; p++) {
        if (s.owner[p] != 1) continue;
        SimOut o = simulate(g, p, 1, s.ships[p], ev[p], horizon);
        if (o.lossTurn >= 0) lostBase[p] = 1;
    }
    for (int guard = 0; guard < 10; guard++) {
        int pickP = -1, pickL = 0, pickNeed = 0;
        double pickVal = -1;
        int bestL = 1 << 30;
        for (int p = 0; p < N; p++) {
            if (s.owner[p] != 1 || hopeless[p]) continue;
            SimOut o = simulate(g, p, 1, s.ships[p], ev[p], horizon);
            if (o.lossTurn < 0) continue;
            double val = g.g[p] * 10.0 + 2.0;
            if (isHome[p]) val += 20.0;
            if (o.lossTurn < bestL || (o.lossTurn == bestL && val > pickVal)) {
                bestL = o.lossTurn; pickP = p; pickL = o.lossTurn; pickNeed = o.lossNeed; pickVal = val;
            }
        }
        if (pickP < 0) break;
        int p = pickP;
        int needR = pickNeed;
        if (needR > 0) needR = needR * 2 + 5;   // 防守多留一点余量
        if (needR <= 0) { hopeless[p] = 1; continue; }

        struct DOpt { int src, v, t, keep; };
        vector<DOpt> opts;
        for (int src = 0; src < N; src++) {
            if (s.owner[src] != 1 || src == p) continue;
            if (lostBase[src]) continue;
            int free = s.ships[src] - used[src];
            if (free <= 0) continue;
            for (int v : g.speeds) {
                int d = g.dist[src][p];
                int t = flightTurns(v, d);
                if (t > pickL) continue;
                int keep = keepPermille(g, v, d);
                if (keep <= 0) continue;
                if ((long long)free * keep / 1000 <= 0) continue;
                opts.push_back({src, v, t, keep});
            }
        }
        sort(opts.begin(), opts.end(), [](const DOpt& a, const DOpt& b) { return a.keep > b.keep; });
        long long rem = needR;
        vector<char> picked(N, 0);
        struct DPlan { int src, sent, v, del, t; };
        vector<DPlan> plan;
        for (const DOpt& o : opts) {
            if (picked[o.src]) continue;
            int free = s.ships[o.src] - used[o.src];
            if (free <= 0) continue;
            long long deliverable = (long long)free * o.keep / 1000;
            if (deliverable <= 0) continue;
            long long takeDel = min(rem, deliverable);
            long long sent = (takeDel * 1000 + o.keep - 1) / o.keep;
            if (sent > free) sent = free;
            long long del = sent * o.keep / 1000;
            if (del <= 0) continue;
            plan.push_back({o.src, (int)sent, o.v, (int)del, o.t});
            picked[o.src] = 1;
            rem -= del;
            if (rem <= 0) break;
        }
        if (rem > 0) {
            // 守不住：放弃，不白送援军
            hopeless[p] = 1;
            continue;
        }
        for (const DPlan& pl : plan) {
            orders.push_back({pl.src, p, pl.sent, pl.v});
            used[pl.src] += pl.sent;
            ev[p].push_back({pl.t, 1, pl.del});
        }
    }

    // ---------------- 扩张 / 进攻 ----------------
    int H = 90;
    // 目标防守值随时间变化
    vector<vector<int>> def(N, vector<int>(H + 1, 0));
    for (int d = 0; d < N; d++) {
        if (s.owner[d] == 1) continue;
        def[d][0] = s.ships[d];
        int cur = s.ships[d];
        for (int t = 1; t <= H; t++) {
            if (s.owner[d] != 0) cur += grow1(g, cur, g.g[d]);
            def[d][t] = cur;
        }
    }

    vector<vector<int>> myIn(N, vector<int>(H + 2, 0));
    vector<char> hasMyIn(N, 0);
    for (const Fleet& f : s.fleets) {
        if (f.owner != 1) continue;
        int t = min(H + 1, max(1, f.left));
        myIn[f.dst][t] += f.arrive;
        hasMyIn[f.dst] = 1;
    }

    vector<int> avail(N, 0);
    for (int p = 0; p < N; p++) {
        if (s.owner[p] != 1) continue;
        int capTotal = g.capMul * g.g[p];
        int near = 1000;
        for (int d = 0; d < N; d++)
            if (s.owner[d] != 0 && s.owner[d] != 1) near = min(near, g.dist[p][d]);
        int keep;
        if (near <= 10) keep = capTotal / 2;          // 近敌：50%
        else keep = capTotal * 7 / 20;                // 后方：35%
        if (ahead) keep = keep * 11 / 10;             // 领先时多留一点防守
        if (keep < 1) keep = 1;
        avail[p] = max(0, s.ships[p] - used[p] - keep);
    }

    struct PlanPart { int src, sent, speed, del; };
    struct TargetPlan { int d = -1, t = 0; double score = -1; vector<PlanPart> parts; };
    vector<char> done(N, 0);
    int tcap = (g.players >= 4) ? 30 : 14;

    for (int pass = 0; pass < N + 2; pass++) {
        TargetPlan best;
        for (int d = 0; d < N; d++) {
            if (s.owner[d] == 1 || done[d]) continue;
            double baseVal = g.g[d] * 2.0 + 0.5;
            if (s.owner[d] == 0 && g.g[d] >= 7) baseVal = g.g[d] * 4.0;
            if (s.owner[d] != 0) baseVal = g.g[d] * 2.0 + 0.5;
            if (s.owner[d] != 0 && isHome[d]) baseVal += 5.0;
            // 每个到达回合的候选：把能在该回合到达的 (源,速度) 找出来
            vector<vector<pair<int, pair<int,int>>>> byT(H + 2); // t -> (keep, (src,v))
            for (int src = 0; src < N; src++) {
                if (s.owner[src] != 1 || avail[src] <= 0) continue;
                for (int v : g.speeds) {
                    int dist = g.dist[src][d];
                    int t = flightTurns(v, dist);
                    if (t > H) continue;
                    if (t > tcap) continue;
                    int keep = keepPermille(g, v, dist);
                    if (keep <= 0) continue;
                    byT[t].push_back({keep, {src, v}});
                }
            }
            for (int t = 1; t <= H; t++) {
                if (byT[t].empty()) continue;
                int defv = def[d][t];
                int need = defv + 1 + max(1, defv / 12);
                if (hasMyIn[d]) {
                    if (myIn[d][t] <= 0) continue;
                    need -= myIn[d][t];
                }
                if (need <= 0) continue;
                auto& lst = byT[t];
                sort(lst.begin(), lst.end(), [](const pair<int,pair<int,int>>& a,
                                                const pair<int,pair<int,int>>& b) {
                    return a.first > b.first;
                });
                long long rem = need, cost = 0;
                vector<PlanPart> parts;
                vector<char> srcUsed(N, 0);
                for (auto& e : lst) {
                    int keep = e.first, src = e.second.first, v = e.second.second;
                    if (srcUsed[src]) continue;
                    long long deliverable = (long long)avail[src] * keep / 1000;
                    if (deliverable <= 0) continue;
                    long long takeDel = min(rem, deliverable);
                    long long sent = (takeDel * 1000 + keep - 1) / keep;
                    if (sent > avail[src]) sent = avail[src];
                    long long del = sent * keep / 1000;
                    if (del <= 0) continue;
                    parts.push_back({src, (int)sent, v, (int)del});
                    srcUsed[src] = 1;
                    rem -= del;
                    cost += sent;
                    if (rem <= 0) break;
                }
                if (rem > 0) continue;
                double score = baseVal * 100.0 / ((double)cost + 2.0 * t + 3.0);
                if (score > best.score) {
                    best.score = score;
                    best.d = d;
                    best.t = t;
                    best.parts = parts;
                }
            }
        }
        if (best.d < 0) break;
        for (const PlanPart& p : best.parts) {
            orders.push_back({p.src, best.d, p.sent, p.speed});
            avail[p.src] -= p.sent;
        }
        done[best.d] = 1;
    }

    int REINF_TARGET = 45;
    if (REINF_TARGET > 0) {
    vector<int> addIn(N, 0);
    for (int d = 0; d < N; d++)
        for (int t = 0; t <= H + 1; t++) addIn[d] += myIn[d][t];

    for (int pass = 0; pass < 80; pass++) {
        double bestScore = -1;
        int bd = -1, bs = -1, bv = 0, bsent = 0, bdel = 0;
        for (int d = 0; d < N; d++) {
            if (s.owner[d] != 1) continue;
            int capTot = g.capMul * g.g[d];
            int target = capTot * REINF_TARGET / 100;
            int cur = s.ships[d] + addIn[d];
            if (cur >= target) continue;
            int need = target - cur;
            for (int src = 0; src < N; src++) {
                if (s.owner[src] != 1 || src == d || avail[src] <= 0) continue;
                for (int v : g.speeds) {
                    int dist = g.dist[src][d];
                    int t = flightTurns(v, dist);
                    if (t > 50) continue;
                    int keep = keepPermille(g, v, dist);
                    if (keep <= 0) continue;
                    long long sent = ((long long)need * 1000 + keep - 1) / keep;
                    if (sent > avail[src]) continue;
                    int del = (int)(sent * keep / 1000);
                    if (del < need) continue;
                    double score = (g.g[d] + 0.4) * 60.0 / ((double)sent + 2.0 * t + 3.0);
                    if (score > bestScore) {
                        bestScore = score; bd = d; bs = src; bv = v; bsent = (int)sent; bdel = del;
                    }
                }
            }
        }
        if (bd < 0) break;
        orders.push_back({bs, bd, bsent, bv});
        avail[bs] -= bsent;
        addIn[bd] += bdel;
    }
    }

    return orders;
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game g;
    if (!readInit(g)) return 0;
    State s;
    vector<char> isHome;
    while (readTurn(s)) {
        vector<Order> orders = decide(g, s, isHome);
        for (const Order& o : orders)
            cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        cout << "go" << endl;
    }
    return 0;
}
