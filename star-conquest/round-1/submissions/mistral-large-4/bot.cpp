// 星球争夺对战程序（Mistral Large 4）
// 策略概要：
//  1. 每回合统计所有在飞舰队（按主人、目标、到达回合分桶），预测各星未来驻军（logistic 增长）。
//  2. 对我的每颗星二分搜索“守住所需的最少兵力”：敌方压倒性优势才弃守（兵力撤走/砸向目标），
//     小劣势则死守让对方放血；平时保留防守兵力 + 一小部分驻军（约上限 1/4，兼顾 logistic 增长）。
//  3. 富余兵力贪心选目标：评分 value/(派出兵力 + 0.5*距离 + 4)。中立星 value=产量，
//     敌星 value=2*产量+1（剥夺敌方产能）。需要兵力 = 到达时刻的 max(守军, 其他敌方攻击方) + 1
//     再加少量缓冲，保证严格大于（平局守方守住）。速度三档都试，选评分最高且派得起的一档；
//     中立星若有敌方舰队赶来，只用能在敌方之前（或同时）到达的速度。
//  4. 混战（3/4 人）前中期少打敌星（除非优势大或敌方弱），避免鹬蚌相争；残局或只剩一个敌人时
//     激进攻击敌星，争取真打赢（1:0 比 0.75:0.25 值钱）。
// 协议读写部分参考 example/sample.cpp。只依赖标准库，单线程，确定性（不用随机数）。

#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

struct Game {
    int players = 0, n = 0, maxTurns = 0;
    long long seed = 0;
    string decay;
    int k = 0;
    vector<int> speeds;
    string growthForm;
    int capC = 0;
    vector<double> x, y;
    vector<int> growth;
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

static bool readInit(Game& g) {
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
            cin >> g.growthForm >> g.capC;
        } else if (tag == "planet") {
            int id, gr;
            double px, py;
            cin >> id >> px >> py >> gr;
            g.x.push_back(px);
            g.y.push_back(py);
            g.growth.push_back(gr);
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

static bool readTurn(State& s) {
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

static int flightTurns(int speed, int d) { return max(1, (d + speed - 1) / speed); }

static int arriveAmt(const Game& g, int sent, int speed, int d) {
    long long x = (long long)speed * d;
    if (g.decay == "linear") {
        long long keep = max(0LL, 1000LL - (long long)g.k * x);
        return (int)((long long)sent * keep / 1000LL);
    }
    return (int)(sent * pow(1.0 - g.k / 1000.0, (double)x) + 1e-9);
}

// 星球 p 驻军为 N 时，本回合长几个兵（与引擎一致）
static int growOne(const Game& g, int p, int N) {
    if (g.growthForm != "logistic") return g.growth[p];  // linear：固定加产量
    int gr = g.growth[p];
    if (gr <= 0) return 0;
    int cap = g.capC * gr;
    if (N >= cap) return 0;
    long long v = 4LL * gr * N * (cap - N);
    long long r = v / (1LL * cap * cap);
    return (int)max(1LL, r);
}

struct Order {
    int src, dst, ships, speed;
};

static vector<Order> decide(const Game& g, const State& s) {
    int n = g.n, P = g.players;
    vector<Order> orders;
    if (n <= 0) return orders;

    int H = 2;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            if (g.dist[i][j] > H) H = g.dist[i][j];
    H = min(H, 90) + 2;  // 预测视野（回合偏移）

    // inc[o][p][t]：主人 o 的舰队将在偏移 t 回合到达星 p 的兵力之和
    vector<vector<vector<int>>> inc(P + 1, vector<vector<int>>(n, vector<int>(H + 1, 0)));
    vector<int> eEarliest(n, 1 << 29);  // 敌方最早到达星 p 的回合偏移
    for (const Fleet& f : s.fleets) {
        int t = min(f.left, H);
        inc[f.owner][f.dst][t] += f.arrive;
        if (f.owner != 1 && f.left < eEarliest[f.dst]) eEarliest[f.dst] = f.left;
    }
    // 累计：cum[o][p][t] = 偏移 <= t 到达 p 的 o 方兵力
    vector<vector<vector<int>>> cum(P + 1, vector<vector<int>>(n, vector<int>(H + 1, 0)));
    for (int o = 0; o <= P; o++)
        for (int p = 0; p < n; p++) {
            int run = 0;
            for (int t = 0; t <= H; t++) {
                run += inc[o][p][t];
                cum[o][p][t] = run;
            }
        }
    vector<int> contested(n, 0);  // 是否有其他敌方（非星主）舰队盯着星 p
    for (int p = 0; p < n; p++)
        for (int e = 2; e <= P; e++)
            if (e != s.owner[p]) contested[p] = max(contested[p], cum[e][p][H]);

    // growEst[p][t]：星 p 现在由星主占据的话，t 回合后的驻军（中立星不长兵）
    vector<vector<int>> growEst(n, vector<int>(H + 1, 0));
    for (int p = 0; p < n; p++) {
        growEst[p][0] = s.ships[p];
        for (int t = 1; t <= H; t++) {
            if (s.owner[p] == 0)
                growEst[p][t] = s.ships[p];
            else
                growEst[p][t] = growEst[p][t - 1] + growOne(g, p, growEst[p][t - 1]);
        }
    }
    // base[p][T]：我若在偏移 T 到达星 p，需要多少兵力才能严格压过所有其他方
    vector<vector<int>> base(n, vector<int>(H + 1, 0));
    for (int p = 0; p < n; p++) {
        for (int T = 1; T <= H; T++) {
            int defF = (s.owner[p] == 0) ? s.ships[p] : growEst[p][T] + cum[s.owner[p]][p][T];
            int oth = 0;
            for (int e = 2; e <= P; e++)
                if (e != s.owner[p]) oth = max(oth, cum[e][p][T]);
            base[p][T] = 1 + max(defF, oth);
        }
    }

    // 产能统计
    vector<int> prod(P + 1, 0);
    for (int p = 0; p < n; p++) prod[s.owner[p]] += g.growth[p];
    int myProd = prod[1];
    vector<char> aliveE(P + 1, 0);
    for (int p = 0; p < n; p++)
        if (s.owner[p] >= 2) aliveE[s.owner[p]] = 1;
    for (const Fleet& f : s.fleets)
        if (f.owner >= 2) aliveE[f.owner] = 1;
    int cntE = 0, weakest = -1, minProd = 1 << 29;
    for (int e = 2; e <= P; e++)
        if (aliveE[e]) {
            cntE++;
            if (prod[e] < minProd) {
                minProd = prod[e];
                weakest = e;
            }
        }
    bool aggressive = (cntE <= 1) || (s.turn > g.maxTurns - 40);
    bool lateGame = s.turn > g.maxTurns - 70;

    // 距每个星最近的敌星距离（判断前线）
    vector<int> distToEnemy(n, 1 << 29);
    for (int p = 0; p < n; p++)
        for (int q = 0; q < n; q++)
            if (s.owner[q] >= 2) distToEnemy[p] = min(distToEnemy[p], g.dist[p][q]);
    // 集结点：我的星里离敌最近的那颗
    int rally = -1, rd = 1 << 29;
    for (int p = 0; p < n; p++)
        if (s.owner[p] == 1 && distToEnemy[p] < rd) {
            rd = distToEnemy[p];
            rally = p;
        }

    // 防守：对我的每颗星二分"守住所需的最少驻军"，并记录最大缺口和发生时刻
    vector<int> need(n, 0), keep(n, 0), remain(n, 0);
    vector<int> worst(n, 0), critT(n, 0);
    vector<char> losing(n, 0);
    for (int p = 0; p < n; p++) {
        remain[p] = s.ships[p];
        if (s.owner[p] != 1) continue;
        // 保留 K 兵能否守住：对所有 t 和敌方 e，敌方累计攻力 <= 我方驻军(从 K 增长)+我方累计援军
        auto holds = [&](int K) -> bool {
            int gar = K;
            for (int t = 1; t <= H; t++) {
                gar += growOne(g, p, gar);
                int myF = gar + cum[1][p][t];
                for (int e = 2; e <= P; e++)
                    if (cum[e][p][t] > myF) return false;
            }
            return true;
        };
        // 用全部兵力防守时的最大缺口
        int gar = s.ships[p];
        for (int t = 1; t <= H; t++) {
            gar += growOne(g, p, gar);
            int myF = gar + cum[1][p][t];
            for (int e = 2; e <= P; e++) {
                int ef = cum[e][p][t];
                if (ef > myF && ef - myF + 1 > worst[p]) {
                    worst[p] = ef - myF + 1;
                    critT[p] = t;
                }
            }
        }
        int myTotal = s.ships[p] + cum[1][p][H];
        if (worst[p] == 0) {
            int lo = 0, hi = s.ships[p];
            while (lo < hi) {
                int mid = (lo + hi) / 2;
                if (holds(mid)) hi = mid;
                else lo = mid + 1;
            }
            need[p] = lo;
        } else if (worst[p] >= myTotal * 3 / 2 + 5) {
            // 敌方压倒性优势才弃守；否则死守，让对方多放血
            losing[p] = 1;
            need[p] = 0;
        } else {
            need[p] = s.ships[p];
        }
        int cap = g.capC * g.growth[p];
        int gk = lateGame ? 0 : min(s.ships[p], max(cap / 4, 5));
        keep[p] = losing[p] ? 0 : max(need[p], gk);
        if (keep[p] > s.ships[p]) keep[p] = s.ships[p];
    }

    // 进攻：富余兵力贪心分配
    vector<int> srcs;
    for (int p = 0; p < n; p++)
        if (s.owner[p] == 1) srcs.push_back(p);
    sort(srcs.begin(), srcs.end(), [&](int a, int b) { return remain[a] > remain[b]; });
    int nsp = (int)g.speeds.size();
    for (int pass = 0; pass < 3; pass++) {
        for (int src : srcs) {
            if (s.owner[src] != 1) continue;
            for (int it = 0; it < 8; it++) {
                int surplus = remain[src] - keep[src];
                if (surplus <= 0) break;
                int bestDst = -1, bestV = 0, bestSent = 0;
                double bestScore = -1;
                for (int dst = 0; dst < n; dst++) {
                    if (dst == src) continue;
                    int od = s.owner[dst];
                    double val;
                    bool ownTarget = false;
                    int needMore = 0, urgT = 1 << 29;
                    if (od == 1) {
                        // 增援己方受压的星：缺口 = 守不住时的最大缺口，需在 critT 前赶到
                        if (worst[dst] <= 0 || losing[dst]) continue;
                        needMore = worst[dst];
                        ownTarget = true;
                        val = 4.0 * g.growth[dst] + 6.0 + worst[dst];
                        urgT = critT[dst];
                    } else if (od == 0) {
                        val = g.growth[dst];
                        if (val <= 0) continue;
                    } else {
                        if (P > 2 && !aggressive) {
                            // 混战前中期：占优、敌弱、敌星驻军少或后期才打敌星
                            if (!(s.turn > 120 || myProd >= prod[od] || prod[od] * 2 <= myProd ||
                                  s.ships[dst] <= 8))
                                continue;
                        }
                        val = g.growth[dst] * 2.0 + 1.0 + min(6.0, s.ships[dst] / 10.0);
                        if (P > 2 && contested[dst] > 0) val *= 0.4;  // 别人也在打的星少碰
                        if (aggressive && od == weakest) val *= 1.6;
                        if (s.turn > g.maxTurns - 40) val *= 1.5;
                    }
                    int d = g.dist[src][dst];
                    for (int vi = 0; vi < nsp; vi++) {
                        int v = g.speeds[vi];
                        int T = flightTurns(v, d);
                        if (T > H) continue;
                        int nd;
                        if (ownTarget) {
                            if (T > urgT) continue;  // 必须在敌方打下之前赶到
                            nd = needMore + max(2, needMore / 3);
                        } else {
                            // 中立星有敌方赶来：必须能在敌方之前或同时到达
                            if (od == 0 && eEarliest[dst] < (1 << 29) && T > eEarliest[dst]) continue;
                            nd = base[dst][T] - cum[1][dst][T];
                            if (nd <= 0) continue;  // 已有足够兵力拿下
                            if (od >= 2)
                                nd = nd * 3 / 2 + 2;  // 打敌星多带兵，打下来后留住驻军
                            else
                                nd = nd + max(2, nd / 3);  // 缓冲，别只剩 1 个兵
                        }
                        int sent;
                        if (g.decay == "linear") {
                            long long keep1 = max(0LL, 1000LL - (long long)g.k * (long long)v * d);
                            if (keep1 <= 0) continue;
                            sent = (int)(((long long)nd * 1000 + keep1 - 1) / keep1);
                        } else {
                            double f = pow(1.0 - g.k / 1000.0, (double)v * (double)d);
                            if (f <= 1e-12) continue;
                            sent = (int)ceil(nd / f);
                        }
                        if (sent > surplus) continue;
                        double score = val / (sent + 0.5 * d + 4.0);
                        if (score > bestScore) {
                            bestScore = score;
                            bestDst = dst;
                            bestV = v;
                            bestSent = sent;
                        }
                    }
                }
                bool canConsolidate = src != rally && rally >= 0 && s.owner[rally] == 1 &&
                                      !losing[rally] && distToEnemy[src] > 25 && s.turn > 25;
                if (bestDst < 0) {
                    // 后方星找不到好目标：把富余兵力运到前线集结点
                    if (canConsolidate) {
                        int d = g.dist[src][rally];
                        int v = g.speeds[0];
                        for (int vi = 0; vi < nsp; vi++)
                            if (arriveAmt(g, surplus, g.speeds[vi], d) > 0) {
                                v = g.speeds[vi];
                                break;
                            }
                        orders.push_back({src, rally, surplus, v});
                        remain[src] = keep[src];
                        int T = flightTurns(v, d);
                        int arr = arriveAmt(g, surplus, v, d);
                        for (int t = T; t <= H; t++) cum[1][rally][t] += arr;
                    }
                    break;
                }
                // 后方星直接打分太低时，也把兵运到前线集结
                if (canConsolidate && bestScore < 0.05) {
                    int d = g.dist[src][rally];
                    int v = g.speeds[0];
                    for (int vi = 0; vi < nsp; vi++)
                        if (arriveAmt(g, surplus, g.speeds[vi], d) > 0) {
                            v = g.speeds[vi];
                            break;
                        }
                    orders.push_back({src, rally, surplus, v});
                    remain[src] = keep[src];
                    int T = flightTurns(v, d);
                    int arr = arriveAmt(g, surplus, v, d);
                    for (int t = T; t <= H; t++) cum[1][rally][t] += arr;
                    break;
                }
                if (losing[src]) bestSent = surplus;  // 溃败星：全部家当砸向最优目标
                else if (surplus >= 15 && bestSent * 2 <= surplus)
                    bestSent = surplus;  // 大兵力集中一击，别化整为零
                orders.push_back({src, bestDst, bestSent, bestV});
                remain[src] -= bestSent;
                int T = flightTurns(bestV, g.dist[src][bestDst]);
                int arr = arriveAmt(g, bestSent, bestV, g.dist[src][bestDst]);
                for (int t = T; t <= H; t++) cum[1][bestDst][t] += arr;
            }
        }
    }

    // 溃败星剩余兵力撤到最近的安全己方星
    for (int src : srcs) {
        if (!losing[src] || remain[src] <= 0) continue;
        int best = -1, bd = 1 << 29;
        for (int p = 0; p < n; p++)
            if (s.owner[p] == 1 && !losing[p] && p != src) {
                int d = g.dist[src][p];
                if (d < bd) {
                    bd = d;
                    best = p;
                }
            }
        if (best < 0) continue;
        int v = g.speeds[0];
        for (int vi = 0; vi < nsp; vi++) {
            if (arriveAmt(g, remain[src], g.speeds[vi], bd) > 0) {
                v = g.speeds[vi];
                break;
            }
            v = g.speeds[vi];
        }
        orders.push_back({src, best, remain[src], v});
        remain[src] = 0;
    }

    return orders;
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game g;
    if (!readInit(g)) return 0;
    State s;
    while (readTurn(s)) {
        vector<Order> ord = decide(g, s);
        for (const Order& o : ord) cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        cout << "go" << endl;  // endl flush
    }
    return 0;
}
