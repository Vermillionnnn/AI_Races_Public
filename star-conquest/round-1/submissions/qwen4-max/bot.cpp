// 星球争夺对战程序 —— 单文件 C++17，只用标准库。
//
// 策略概要：
//  1. 防守：敌方舰队全可见，对每颗己方星逐回合推演（增长+已知舰队到达+战斗结算），
//     算出最小留守兵力和缺口；缺口从能按时赶到的星补兵，选最便宜且赶得上的速度。
//  2. 扩张/进攻：对每个非己方目标做逐回合投影，评估各（出发星,速度）组合，
//     按 价值/成本 − 时间惩罚 排序，贪心 committing；价值含产量、剥夺对手产量、消灭奖励。
//  3. 兵力调度：各星保留 ~K/2（logistic 增长最优点），多余兵力先防守、再进攻、最后往前线集结。
//  4. 残局：只派能在回合上限前到达的兵；领先时收紧进攻。
//
// 编译：g++ -O2 -std=c++17 -o bot bot.cpp

#include <algorithm>
#include <chrono>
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
    string decay, growthMode;
    int k = 0, c = 0;
    vector<int> speeds;
    vector<double> x, y;
    vector<int> g;
    vector<vector<int>> dist;
};

struct Fleet { int owner, src, dst, sent, arrive, speed, left; };

struct State {
    int turn = 0;
    vector<int> owner, ships;
    vector<Fleet> fleets;
};

bool readInit(Game& g) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") cin >> g.players >> g.n >> g.maxTurns >> g.seed;
        else if (tag == "rules") {
            cin >> g.decay >> g.k;
            string rest; getline(cin, rest);
            istringstream ss(rest);
            for (int v; ss >> v;) g.speeds.push_back(v);
        } else if (tag == "growth") cin >> g.growthMode >> g.c;
        else if (tag == "planet") {
            int id, gr; double x, y;
            cin >> id >> x >> y >> gr;
            g.x.push_back(x); g.y.push_back(y); g.g.push_back(gr);
        } else if (tag == "dist") {
            int id; cin >> id;
            vector<int> row(g.n);
            for (int& d : row) cin >> d;
            g.dist.push_back(row);
        } else if (tag == "end") return true;
    }
    return false;
}

bool readTurn(State& s) {
    s = State();
    string tag;
    while (cin >> tag) {
        if (tag == "turn") cin >> s.turn;
        else if (tag == "p") {
            int id, o, sh; cin >> id >> o >> sh;
            s.owner.push_back(o); s.ships.push_back(sh);
        } else if (tag == "f") {
            Fleet f;
            cin >> f.owner >> f.src >> f.dst >> f.sent >> f.arrive >> f.speed >> f.left;
            s.fleets.push_back(f);
        } else if (tag == "go") return true;
    }
    return false;
}

struct Order { int src, dst, ships, speed; };

struct Bot {
    Game gm;
    int n = 0, ns = 0;
    vector<int> K;                          // 人口上限
    vector<vector<vector<int>>> keepPct;    // [src][dst][speedIdx] 线性损耗千分比
    vector<vector<vector<double>>> keepF;   // exp 损耗比例
    vector<vector<vector<int>>> flyT;       // [src][dst][speedIdx] 飞行回合
    vector<int> minDistEnemy;               // 每颗星到最近敌方星的距离（集结用）

    void init(Game g) {
        gm = g; n = gm.n; ns = (int)gm.speeds.size();
        sort(gm.speeds.begin(), gm.speeds.end());
        K.assign(n, 0);
        for (int i = 0; i < n; i++) K[i] = gm.c * gm.g[i];
        keepPct.assign(n, vector<vector<int>>(n, vector<int>(ns, 0)));
        keepF.assign(n, vector<vector<double>>(n, vector<double>(ns, 0)));
        flyT.assign(n, vector<vector<int>>(n, vector<int>(ns, 0)));
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) for (int s = 0; s < ns; s++) {
            int d = gm.dist[i][j], v = gm.speeds[s];
            flyT[i][j][s] = max(1, (d + v - 1) / v);
            long long x = (long long)v * d;
            if (gm.decay == "linear") keepPct[i][j][s] = (int)max(0LL, 1000 - (long long)gm.k * x);
            else keepF[i][j][s] = pow(1.0 - gm.k / 1000.0, (double)x);
        }
    }

    int growOnce(int i, int N) const {
        if (gm.growthMode == "linear") return N + gm.g[i];
        int g = gm.g[i], cap = K[i];
        if (g == 0 || N >= cap) return N;
        long long inc = 4LL * g * N * (cap - N) / ((long long)cap * cap);
        return N + (int)max(1LL, inc);
    }

    int arriveF(int sent, int i, int j, int s) const {
        if (gm.decay == "linear") return (int)((long long)sent * keepPct[i][j][s] / 1000);
        return (int)(sent * keepF[i][j][s] + 1e-9);
    }
    // 要到达 need 个兵，至少要派多少
    int sentFor(int need, int i, int j, int s) const {
        if (need <= 0) return 0;
        if (gm.decay == "linear") {
            int kp = keepPct[i][j][s];
            if (kp <= 0) return INT32_MAX;
            return (int)(((long long)need * 1000 + kp - 1) / kp);
        }
        double f = keepF[i][j][s];
        if (f <= 1e-12) return INT32_MAX;
        double ds = ceil(need / f - 1e-9);
        if (ds > 1e8) return INT32_MAX;
        int sent = (int)ds;
        while (arriveF(sent, i, j, s) < need) sent++;
        return sent;
    }

    // ---- 投影：目标星 j 在未来 t 回合（只算已知舰队）的战斗前状态与各方到达兵力
    struct Proj {
        vector<int> owner, ships;               // t=0..H，战斗前
        vector<vector<int>> arr;                // arr[t][owner] 到达兵力（owner 1..4）
    };
    vector<Proj> projs;
    int H = 0;

    void buildProjs(const State& st) {
        H = min(40, gm.maxTurns - st.turn + 1);
        projs.assign(n, Proj());
        for (int j = 0; j < n; j++) {
            Proj& p = projs[j];
            p.owner.assign(H + 1, 0); p.ships.assign(H + 1, 0);
            p.arr.assign(H + 1, vector<int>(5, 0));
            for (const Fleet& f : st.fleets)
                if (f.dst == j && f.left <= H) p.arr[f.left][f.owner] += f.arrive;
            int o = st.owner[j], N = st.ships[j];
            p.owner[0] = o; p.ships[0] = N;
            for (int t = 1; t <= H; t++) {
                if (o != 0) N = growOnce(j, N);
                // 战斗结算（和引擎一致）
                int forces[5] = {0, 0, 0, 0, 0};
                forces[o] += N;
                bool battle = false;
                for (int q = 1; q <= 4; q++) if (p.arr[t][q]) { forces[q] += p.arr[t][q]; battle = true; }
                if (battle) {
                    int top = 0, second = 0, topCnt = 0, topOwner = -1;
                    for (int q = 0; q <= 4; q++) {
                        int v = forces[q];
                        if (v > top) { second = top; top = v; topCnt = 1; topOwner = q; }
                        else if (v == top && v > 0) { topCnt++; second = max(second, v); }
                        else if (v > second && v < top) second = v;
                    }
                    if (topCnt == 1) { o = topOwner; N = top - second; }
                    else if (forces[o] == top && o != 0) { N = 0; }   // 原主在平局里：保留，清零
                    else if (o == 0 && forces[0] == top) { N = 0; }
                    else { o = -1; N = 0; }                            // 进攻方平局：不确定，记 -1
                }
                p.owner[t] = o; p.ships[t] = N;
                if (o == -1) { // 不确定之后按中立 0 近似继续
                    o = 0;
                }
            }
        }
    }

    struct DefSim { int lostTurn = 0, deficit = 0; };

    vector<Order> decide(const State& st) {
        auto t0 = chrono::steady_clock::now();
        double budgetMs = (st.turn == 1) ? 900.0 : 18.0;
        auto elapsed = [&]() {
            return chrono::duration<double, milli>(chrono::steady_clock::now() - t0).count();
        };
        vector<Order> orders;
        buildProjs(st);
        int turnsLeft = gm.maxTurns - st.turn;

        // 到达表：myArr[i][t] 己方已知舰队，enArr[i][t][q] 敌方舰队
        vector<vector<int>> myArr(n, vector<int>(H + 1, 0));
        vector<vector<vector<int>>> enArr(n, vector<vector<int>>(H + 1, vector<int>(5, 0)));
        vector<int> myIncoming(n, 0);
        for (const Fleet& f : st.fleets) {
            if (f.left > H) continue;
            if (f.owner == 1) { myArr[f.dst][f.left] += f.arrive; myIncoming[f.dst] += f.arrive; }
            else enArr[f.dst][f.left][f.owner] += f.arrive;
        }

        // 防守推演（含额外增援），返回首次失守回合与缺口
        auto simDef = [&](int i, int N0, const vector<pair<int, int>>& extra) -> DefSim {
            int N = N0;
            DefSim r;
            for (int t = 1; t <= H; t++) {
                N = growOnce(i, N);
                int me = N + myArr[i][t];
                for (auto& e : extra) if (e.first == t) me += e.second;
                int maxEn = 0, secondEn = 0;
                for (int q = 2; q <= 4; q++) {
                    int v = enArr[i][t][q];
                    if (v > maxEn) { secondEn = maxEn; maxEn = v; }
                    else if (v > secondEn) secondEn = v;
                }
                if (maxEn == 0) { N = me; continue; }
                if (me > maxEn) { N = me - maxEn; continue; }
                if (me == maxEn) { N = 0; continue; }   // 平局原主保留
                r.lostTurn = t; r.deficit = maxEn - me + 1;
                return r;
            }
            return r;
        };

        vector<int> committed(n, 0);
        vector<int> defStay(n, 0);
        vector<vector<pair<int, int>>> extra(n);
        struct Threat { int planet, need, deadline; };
        vector<Threat> threats;

        for (int i = 0; i < n; i++) {
            if (st.owner[i] != 1) continue;
            DefSim full = simDef(i, st.ships[i], extra[i]);
            if (full.lostTurn == 0) {
                // 二分最小留守
                int lo = 0, hi = st.ships[i];
                while (lo < hi) {
                    int mid = (lo + hi) / 2;
                    if (simDef(i, mid, extra[i]).lostTurn == 0) hi = mid; else lo = mid + 1;
                }
                defStay[i] = lo;
            } else {
                defStay[i] = st.ships[i];
                threats.push_back({i, full.deficit + 1, full.lostTurn});
            }
        }

        // 增援：按紧急程度排序
        sort(threats.begin(), threats.end(), [](const Threat& a, const Threat& b) {
            if (a.deadline != b.deadline) return a.deadline < b.deadline;
            return a.planet < b.planet;
        });
        for (auto& th : threats) {
            int i = th.planet;
            for (int wave = 0; wave < 4; wave++) {
                DefSim cur = simDef(i, st.ships[i], extra[i]);
                if (cur.lostTurn == 0) break;
                int need = cur.deficit + 1, deadline = cur.lostTurn;
                int bestSent = INT32_MAX, bestJ = -1, bestS = -1, bestT = 0;
                for (int j = 0; j < n; j++) {
                    if (j == i || st.owner[j] != 1) continue;
                    int avail = st.ships[j] - committed[j] - defStay[j];
                    if (avail <= 0) continue;
                    for (int s = 0; s < ns; s++) {
                        int T = flyT[j][i][s];
                        if (T > deadline) continue;
                        int sent = sentFor(need, j, i, s);
                        if (sent > avail) continue;
                        if (sent < bestSent || (sent == bestSent && T < bestT)) {
                            bestSent = sent; bestJ = j; bestS = s; bestT = T;
                        }
                    }
                }
                if (bestJ < 0) {
                    // 守不住又无援：撤出兵力到最近的己方星（舰队出发即脱离战斗）
                    if (st.ships[i] >= 5) {
                        int nearJ = -1, nearD = INT32_MAX;
                        for (int j = 0; j < n; j++) {
                            if (j == i || st.owner[j] != 1) continue;
                            if (gm.dist[i][j] < nearD) { nearD = gm.dist[i][j]; nearJ = j; }
                        }
                        if (nearJ >= 0 && flyT[i][nearJ][0] <= turnsLeft) {
                            int sent = st.ships[i] - committed[i];
                            if (sent >= 1) {
                                committed[i] += sent;
                                orders.push_back({i, nearJ, sent, gm.speeds[0]});
                            }
                        }
                    }
                    break;
                }
                committed[bestJ] += bestSent;
                extra[i].push_back({bestT, arriveF(bestSent, bestJ, i, bestS)});
                orders.push_back({bestJ, i, bestSent, gm.speeds[bestS]});
            }
        }

        // ---- 进攻 / 扩张：可以动用增长储备（暂时低于 K/2 换取永久产量）
        vector<int> spare(n, 0);
        for (int i = 0; i < n; i++) {
            if (st.owner[i] != 1) continue;
            int reserve = defStay[i] + 2;
            if (gm.growthMode != "linear") reserve = max(reserve, min(st.ships[i], K[i] / 4));
            else reserve = max(reserve, min(st.ships[i], 2 * gm.g[i]));
            spare[i] = st.ships[i] - committed[i] - reserve;
        }
        vector<int> enemyPlanets(5, 0), enemyFleets(5, 0), enemyProd(5, 0);
        int myProd = 0;
        for (int i = 0; i < n; i++) {
            if (st.owner[i] == 1) myProd += gm.g[i];
            else if (st.owner[i] >= 2) { enemyPlanets[st.owner[i]]++; enemyProd[st.owner[i]] += gm.g[i]; }
        }
        for (const Fleet& f : st.fleets) if (f.owner >= 2) enemyFleets[f.owner]++;
        int leader = 0, leaderProd = -1;
        for (int q = 2; q <= 4; q++) if (enemyProd[q] > leaderProd) { leaderProd = enemyProd[q]; leader = q; }

        struct Cand { double score; int src, dst, s, sent, T; bool enemy; };
        vector<Cand> cands;
        vector<char> covered(n, 0);
        bool endgame = turnsLeft <= 25;
        bool turtle = endgame && turnsLeft <= 12;
        for (int q = 2; q <= 4; q++) if (enemyProd[q] > myProd) turtle = false;

        // 战略蓄力：高价值大目标（g>=5）且已攒够一半兵力时，才省下昂贵的小目标进攻
        bool saveMode = false;
        if (turnsLeft > 30) {
            int bigC = INT32_MAX;
            for (int j = 0; j < n; j++) {
                if (st.owner[j] == 1 || gm.g[j] < 4) continue;
                const Proj& p = projs[j];
                for (int i = 0; i < n; i++) {
                    if (st.owner[i] != 1) continue;
                    for (int s = 0; s < ns; s++) {
                        int T = flyT[i][j][s];
                        if (T > H || T > turnsLeft) continue;
                        if (gm.decay == "linear" && keepPct[i][j][s] <= 0) continue;
                        if (gm.decay != "linear" && keepF[i][j][s] <= 1e-12) continue;
                        int po = p.owner[T]; if (po == 1) continue;
                        int maxSide = (po == 0 ? p.ships[T] : 0);
                        for (int q = 2; q <= 4; q++) maxSide = max(maxSide, (po == q ? p.ships[T] : 0) + p.arr[T][q]);
                        int sent = sentFor(maxSide + 2, i, j, s);
                        bigC = min(bigC, sent);
                    }
                }
            }
            int totalSpare = 0;
            for (int i = 0; i < n; i++) totalSpare += max(0, spare[i]);
            saveMode = (bigC < INT32_MAX) && totalSpare >= bigC / 2;
        }

        for (int j = 0; j < n; j++) {
            if (st.owner[j] == 1) continue;
            if (elapsed() > budgetMs) break;
            const Proj& p = projs[j];
            for (int i = 0; i < n; i++) {
                if (st.owner[i] != 1 || spare[i] <= 0) continue;
                for (int s = 0; s < ns; s++) {
                    int T = flyT[i][j][s];
                    if (T > H || T > turnsLeft) continue;
                    if (gm.decay == "linear" && keepPct[i][j][s] <= 0) continue;
                    if (!gm.decay.empty() && gm.decay != "linear" && keepF[i][j][s] <= 1e-12) continue;
                    int po = p.owner[T], pn = p.ships[T];
                    if (po == 1) continue;   // 届时已归我
                    // 各方兵力（战斗前驻军 + 当回合到达）
                    int maxSide = (po == 0 ? pn : 0);
                    bool enemyInvolved = (po >= 2);
                    for (int q = 2; q <= 4; q++) {
                        int side = (po == q ? pn : 0) + p.arr[T][q];
                        if (side > 0) enemyInvolved = true;
                        maxSide = max(maxSide, side);
                    }
                    int margin = enemyInvolved ? min(18, 2 + gm.g[j] * T / 3) : (T > 5 ? 2 : 1);
                    int need = maxSide + margin;
                    int sent = sentFor(need, i, j, s);
                    if (sent > spare[i]) continue;
                    double value = 12.0 * gm.g[j] + (enemyInvolved ? 6.0 * gm.g[j] : 0);
                    int targetOwner = (po >= 2) ? po : 0;
                    if (targetOwner == 0) {
                        for (int q = 2; q <= 4; q++) if (p.arr[T][q] > 0) { targetOwner = q; break; }
                    }
                    if (targetOwner >= 2 && enemyPlanets[targetOwner] == 1 && enemyFleets[targetOwner] == 0)
                        value += 60;   // 消灭奖励
                    if (targetOwner == leader && gm.players > 2) value += 2.0 * gm.g[j];
                    double score = value / (sent + 8.0) - 0.20 * T;
                    if (turtle && score < 0.3) continue;
                    cands.push_back({score, i, j, s, sent, T, enemyInvolved});
                }
            }
        }
        sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
            if (a.score != b.score) return a.score > b.score;
            return a.dst < b.dst;
        });
        for (const Cand& cd : cands) {
            if (elapsed() > budgetMs) break;
            if (covered[cd.dst]) continue;
            if (spare[cd.src] < cd.sent) continue;
            if (saveMode && !cd.enemy && gm.g[cd.dst] <= 2 && cd.sent > 10) continue;
            spare[cd.src] -= cd.sent;
            committed[cd.src] += cd.sent;
            covered[cd.dst] = 1;
            orders.push_back({cd.src, cd.dst, cd.sent, gm.speeds[cd.s]});
        }

        // ---- 合围：单源打不动的高价值目标，多源同回合到达
        if (elapsed() < budgetMs) {
            for (int j = 0; j < n; j++) {
                if (st.owner[j] == 1 || covered[j]) continue;
                if (gm.g[j] < 2) continue;
                const Proj& p = projs[j];
                double bestScore = -1e18;
                vector<Order> bestPlan;
                int maxT = min({H, turnsLeft, 14});
                for (int T = 1; T <= maxT; T++) {
                    if (elapsed() > budgetMs) break;
                    int po = p.owner[T], pn = p.ships[T];
                    if (po == 1) continue;
                    int maxSide = (po == 0 ? pn : 0);
                    bool enemyInvolved = (po >= 2);
                    for (int q = 2; q <= 4; q++) {
                        int side = (po == q ? pn : 0) + p.arr[T][q];
                        if (side > 0) enemyInvolved = true;
                        maxSide = max(maxSide, side);
                    }
                    int margin = enemyInvolved ? min(18, 2 + gm.g[j] * T / 3) : (T > 5 ? 2 : 1);
                    int need = maxSide + margin;
                    // 收集能恰好在 T 回合到达的源，按损耗效率排序
                    struct Src { int i, s, sent; double keep; };
                    vector<Src> srcs;
                    for (int i = 0; i < n; i++) {
                        if (st.owner[i] != 1 || spare[i] <= 0) continue;
                        int bs = -1; double bk = -1;
                        for (int s = 0; s < ns; s++) {
                            if (flyT[i][j][s] != T) continue;
                            double kp = (gm.decay == "linear") ? keepPct[i][j][s] / 1000.0 : keepF[i][j][s];
                            if (kp > bk) { bk = kp; bs = s; }
                        }
                        if (bs >= 0 && bk > 0) srcs.push_back({i, bs, 0, bk});
                    }
                    if (srcs.empty()) continue;
                    sort(srcs.begin(), srcs.end(), [](const Src& a, const Src& b) { return a.keep > b.keep; });
                    int rem = need, totalSent = 0;
                    vector<Order> plan;
                    for (auto& sc : srcs) {
                        if (rem <= 0) break;
                        int sent = sentFor(rem, sc.i, j, sc.s);
                        if (sent > spare[sc.i]) sent = spare[sc.i];
                        if (sent <= 0) continue;
                        int arr = arriveF(sent, sc.i, j, sc.s);
                        if (arr <= 0) continue;
                        rem -= arr; totalSent += sent;
                        plan.push_back({sc.i, j, sent, gm.speeds[sc.s]});
                    }
                    if (rem > 0) continue;
                    double value = 12.0 * gm.g[j] + (enemyInvolved ? 6.0 * gm.g[j] : 0);
                    double score = value / (totalSent + 8.0) - 0.20 * T;
                    if (score > bestScore) { bestScore = score; bestPlan = plan; }
                }
                if (!bestPlan.empty() && (!turtle || bestScore >= 0.3)) {
                    for (const Order& o : bestPlan) {
                        spare[o.src] -= o.ships;
                        committed[o.src] += o.ships;
                        orders.push_back(o);
                    }
                    covered[j] = 1;
                }
                if (elapsed() > budgetMs) break;
            }
        }

        // ---- 多余兵力只从后方往前线集结（绝不回流），保留增长储备
        if (elapsed() < budgetMs) {
            for (int i = 0; i < n; i++) {
                if (st.owner[i] != 1) continue;
                int keep = max(defStay[i] + 5, min(st.ships[i], K[i] / 2));
                int excess = st.ships[i] - committed[i] - keep;
                if (excess < 3) continue;
                int bestJ = -1; double bestScore = -1e18;
                for (int j = 0; j < n; j++) {
                    if (j == i || st.owner[j] != 1) continue;
                    if (minDistEnemy[j] > minDistEnemy[i] - 3) continue;   // 必须更靠前
                    int T1 = flyT[i][j][0];
                    if (T1 > turnsLeft) continue;
                    double sc = -1.0 * minDistEnemy[j] + 0.4 * gm.g[j];
                    if (st.ships[j] + myIncoming[j] < K[j]) sc += 3;
                    sc -= 0.05 * gm.dist[i][j];
                    if (sc > bestScore) { bestScore = sc; bestJ = j; }
                }
                if (bestJ >= 0) {
                    spare[i] = 0;
                    orders.push_back({i, bestJ, excess, gm.speeds[0]});
                }
            }
        }
        return orders;
    }

    void computeMinDistEnemy(const State& st) {
        minDistEnemy.assign(n, 1000);
        for (int i = 0; i < n; i++) {
            for (int j = 0; j < n; j++) {
                if (st.owner[j] >= 2) minDistEnemy[i] = min(minDistEnemy[i], gm.dist[i][j]);
            }
            if (st.owner[i] >= 2) minDistEnemy[i] = 0;
        }
    }
};

int main() {
    ios::sync_with_stdio(false);
    Game g;
    if (!readInit(g)) return 0;
    Bot bot;
    bot.init(g);
    State s;
    while (readTurn(s)) {
        bot.computeMinDistEnemy(s);
        for (const Order& o : bot.decide(s))
            cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        cout << "go" << endl;
    }
    return 0;
}
