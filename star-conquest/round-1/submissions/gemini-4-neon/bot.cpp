#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

static constexpr int INF = 1000000000;
static constexpr int MAX_H = 76;
static constexpr int MAX_P = 5;  // owners 0..4

struct Game {
    int players = 0;
    int n = 0;
    int maxTurns = 300;
    long long seed = 0;
    string decay = "linear";
    int k = 15;
    vector<int> speeds;
    string growthMode = "logistic";
    int capacity = 20;

    vector<double> x, y;
    vector<int> growth;
    vector<int> cap;
    vector<vector<int>> dist;

    int maxG = 0;
    vector<vector<vector<int>>> pureGain;
    vector<int> gIndex;

    vector<vector<vector<int>>> fTurns;   // [si][u][v]
    vector<vector<vector<double>>> surv;  // [si][u][v]
};

struct Fleet {
    int owner, src, dst, sent, arrive, speed, left;
};

struct State {
    int turn = 0;
    vector<int> owner;
    vector<int> ships;
    vector<Fleet> fleets;
};

struct Order {
    int src, dst, ships, speed;
};

inline int arriveShips(const Game& g, int sent, int speed, int dist) {
    if (sent <= 0) return 0;
    long long x = 1LL * speed * dist;
    if (g.decay == "linear") {
        long long keep = max(0LL, 1000LL - 1LL * g.k * x);
        return (int)((1LL * sent * keep) / 1000LL);
    }
    double p = pow(1.0 - g.k / 1000.0, (double)x);
    return (int)(sent * p + 1e-9);
}

inline int minSent(const Game& g, int need, int speed, int dist) {
    if (need <= 0) return 0;
    long long x = 1LL * speed * dist;
    if (g.decay == "linear") {
        long long keep = max(0LL, 1000LL - 1LL * g.k * x);
        if (keep <= 0) return INF;
        long long s = (1LL * need * 1000LL + keep - 1) / keep;
        if (s > INF) return INF;
        return (int)s;
    }
    double p = pow(1.0 - g.k / 1000.0, (double)x);
    if (p <= 1e-12) return INF;
    int s = max(1, (int)floor(need / p));
    while (s > 1 && arriveShips(g, s - 1, speed, dist) >= need) s--;
    while (s < INF && arriveShips(g, s, speed, dist) < need) s++;
    return s;
}

inline int flightTurns(int speed, int dist) {
    return max(1, (dist + speed - 1) / speed);
}

inline int growShips(const Game& g, int ships, int gr) {
    if (gr <= 0) return 0;
    if (g.growthMode == "linear") return gr;
    long long c = 1LL * g.capacity * gr;
    if (ships >= c) return 0;
    long long num = 4LL * gr * ships * (c - ships);
    long long den = c * c;
    return (int)max(1LL, num / den);
}

inline int pureGrowthGain(const Game& g, int gr, int ships, int h) {
    if (gr <= 0 || h <= 0) return 0;
    if (g.growthMode == "linear") return gr * h;
    int c = g.capacity * gr;
    if (ships >= c) return 0;
    if (ships < 0) ships = 0;
    if (gr <= g.maxG && g.gIndex[gr] >= 0 && h < MAX_H && c <= 400) {
        return g.pureGain[g.gIndex[gr]][ships][h];
    }
    int cur = ships;
    for (int i = 0; i < h; i++) {
        int dg = growShips(g, cur, gr);
        if (dg == 0) break;
        cur += dg;
    }
    return cur - ships;
}

void precomputeGame(Game& g) {
    sort(g.speeds.begin(), g.speeds.end());
    g.speeds.erase(unique(g.speeds.begin(), g.speeds.end()), g.speeds.end());
    g.cap.assign(g.n, 0);
    g.maxG = 0;
    for (int i = 0; i < g.n; i++) {
        g.maxG = max(g.maxG, g.growth[i]);
        g.cap[i] = (g.growthMode == "logistic") ? g.capacity * g.growth[i] : INF;
    }
    g.gIndex.assign(g.maxG + 1, -1);
    if (g.growthMode == "logistic") {
        int idx = 0;
        for (int i = 0; i < g.n; i++) {
            int gr = g.growth[i];
            if (gr > 0 && g.gIndex[gr] == -1 && g.capacity * gr <= 400) {
                g.gIndex[gr] = idx++;
                int c = g.capacity * gr;
                vector<vector<int>> tbl(c + 1, vector<int>(MAX_H, 0));
                for (int s = 0; s <= c; s++) {
                    int cur = s;
                    for (int h = 1; h < MAX_H; h++) {
                        cur += growShips(g, cur, gr);
                        tbl[s][h] = cur - s;
                    }
                }
                g.pureGain.push_back(std::move(tbl));
            }
        }
    }

    int ns = (int)g.speeds.size();
    g.fTurns.assign(ns, vector<vector<int>>(g.n, vector<int>(g.n, 1)));
    g.surv.assign(ns, vector<vector<double>>(g.n, vector<double>(g.n, 0.0)));
    for (int si = 0; si < ns; si++) {
        int v = g.speeds[si];
        for (int u = 0; u < g.n; u++) {
            for (int w = 0; w < g.n; w++) {
                int d = g.dist[u][w];
                g.fTurns[si][u][w] = flightTurns(v, d);
                long long x = 1LL * v * d;
                if (g.decay == "linear") {
                    g.surv[si][u][w] = max(0.0, (1000.0 - g.k * (double)x) / 1000.0);
                } else {
                    g.surv[si][u][w] = pow(1.0 - g.k / 1000.0, (double)x);
                }
            }
        }
    }
}

bool readInit(Game& g) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") {
            cin >> g.players >> g.n >> g.maxTurns >> g.seed;
            g.x.assign(g.n, 0.0);
            g.y.assign(g.n, 0.0);
            g.growth.assign(g.n, 0);
            g.dist.assign(g.n, vector<int>(g.n, 0));
        } else if (tag == "rules") {
            cin >> g.decay >> g.k;
            string rest;
            getline(cin, rest);
            istringstream ss(rest);
            g.speeds.clear();
            for (int v; ss >> v;) g.speeds.push_back(v);
        } else if (tag == "growth") {
            cin >> g.growthMode >> g.capacity;
        } else if (tag == "planet") {
            int id, gr;
            double px, py;
            cin >> id >> px >> py >> gr;
            if (id >= 0 && id < g.n) {
                g.x[id] = px;
                g.y[id] = py;
                g.growth[id] = gr;
            }
        } else if (tag == "dist") {
            int id;
            cin >> id;
            if (id >= 0 && id < g.n) {
                for (int j = 0; j < g.n; j++) cin >> g.dist[id][j];
            } else {
                for (int j = 0; j < g.n; j++) {
                    int dummy;
                    cin >> dummy;
                }
            }
        } else if (tag == "end") {
            precomputeGame(g);
            return true;
        }
    }
    return false;
}

bool readTurn(const Game& g, State& s) {
    s.turn = 0;
    s.owner.assign(g.n, 0);
    s.ships.assign(g.n, 0);
    s.fleets.clear();
    string tag;
    while (cin >> tag) {
        if (tag == "turn") {
            cin >> s.turn;
        } else if (tag == "p") {
            int id, o, sh;
            cin >> id >> o >> sh;
            if (id >= 0 && id < g.n) {
                s.owner[id] = o;
                s.ships[id] = sh;
            }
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

struct Timeline {
    int H = 0;
    int owner[MAX_H];
    int ships[MAX_H];
};

struct Planner {
    const Game& g;
    const State& s;
    int N, P, H, remTurns;

    vector<int> curShips;
    vector<int> reserved;
    vector<bool> doomed;
    vector<bool> handledDst;

    vector<array<array<int, MAX_P>, MAX_H>> inArr;
    vector<Timeline> tl;
    vector<int> hardSafe;
    vector<int> softReserve;

    // Strategic metrics
    int aliveCount = 0;
    int myPlanets = 0;
    vector<int> prod, futProd, totalShips, planetCnt;
    vector<int> incomingFromEnemy;
    vector<int> enemyUnderAttack;
    vector<bool> playerAlive;
    double avgEnemyProd = 1.0;
    int leaderId = -1;
    int leaderProd = -1;
    int maxEnemyShips = 1;
    int totalEnemyShips = 1;
    double shipAdv = 1.0;
    double prodAdv = 1.0;
    bool pushKillMode = false;
    bool urgentKillMode = false;
    int frontierGap = 12;

    vector<double> enemyBusyFrac;

    int rallyBigNeutral = -1;
    vector<bool> isBigRallyStager;

    vector<int> distToEnemy;
    vector<int> distToUs;
    vector<int> distToCenter;
    vector<Order> orders;

    Planner(const Game& game, const State& state) : g(game), s(state) {
        N = g.n;
        P = g.players;
        remTurns = max(1, g.maxTurns - s.turn + 1);

        int maxLeft = 0;
        for (const auto& f : s.fleets) {
            if (f.left <= remTurns) maxLeft = max(maxLeft, f.left);
        }
        // Compute quick initial frontier gap so H adapts cleanly to wide-gap / island maps!
        int initGap = 12;
        int minGap = INF;
        for (int i = 0; i < N; i++) {
            if (s.owner[i] != 1) continue;
            for (int j = 0; j < N; j++) {
                if (s.owner[j] >= 2 && g.dist[i][j] < minGap) minGap = g.dist[i][j];
            }
        }
        if (minGap < INF) initGap = minGap;
        int baseH = (initGap >= 24) ? max(42, initGap + 6) : 42;
        H = min(remTurns, min(MAX_H - 1, max(baseH, maxLeft + 2)));
        if (H < 1) H = 1;

        curShips = s.ships;
        reserved.assign(N, 0);
        doomed.assign(N, false);
        handledDst.assign(N, false);
        isBigRallyStager.assign(N, false);
        enemyBusyFrac.assign(N, 0.0);
        inArr.assign(N, {});
        for (int i = 0; i < N; i++) {
            for (int t = 0; t <= H; t++)
                for (int q = 0; q < MAX_P; q++) inArr[i][t][q] = 0;
        }
        for (const auto& f : s.fleets) {
            if (f.dst >= 0 && f.dst < N && f.left >= 1 && f.left <= H && f.owner >= 1 && f.owner <= P) {
                inArr[f.dst][f.left][f.owner] += f.arrive;
            }
        }
        tl.resize(N);
        hardSafe.assign(N, 0);
        softReserve.assign(N, 0);
    }

    Timeline simulatePlanet(int p, int withdrawNow = 0, int addT = -1, int addOwner = 1, int addShips = 0) const {
        Timeline res;
        res.H = H;
        int o = s.owner[p];
        int sh = max(0, curShips[p] - withdrawNow);
        res.owner[0] = o;
        res.ships[0] = sh;

        int gr = g.growth[p];
        for (int t = 1; t <= H; t++) {
            if (o != 0) {
                sh += growShips(g, sh, gr);
            }
            bool anyArr = (t == addT && addShips > 0);
            if (!anyArr) {
                for (int q = 1; q <= P; q++) {
                    if (inArr[p][t][q] > 0) {
                        anyArr = true;
                        break;
                    }
                }
            }
            if (anyArr) {
                int forces[MAX_P] = {0, 0, 0, 0, 0};
                forces[o] += sh;
                for (int q = 1; q <= P; q++) forces[q] += inArr[p][t][q];
                if (t == addT && addShips > 0) forces[addOwner] += addShips;

                int top = -1, second = 0;
                for (int q = 0; q <= P; q++) {
                    if (forces[q] > top) {
                        second = top;
                        top = forces[q];
                    } else if (forces[q] > second) {
                        second = forces[q];
                    }
                }
                if (second < 0) second = 0;

                int tiedCnt = 0;
                int singleWinner = o;
                int nonMeWinner = -1;
                for (int q = 0; q <= P; q++) {
                    if (forces[q] == top) {
                        tiedCnt++;
                        singleWinner = q;
                        if (q != 1 && nonMeWinner == -1) nonMeWinner = q;
                    }
                }
                if (tiedCnt == 1) {
                    o = singleWinner;
                    sh = top - second;
                } else if (forces[o] == top) {
                    sh = 0;
                } else {
                    o = (nonMeWinner >= 0) ? nonMeWinner : singleWinner;
                    sh = 0;
                }
            }
            res.owner[t] = o;
            res.ships[t] = sh;
        }
        return res;
    }

    int computeHardSafe(int p) const {
        if (s.owner[p] != 1) return 0;
        auto staysMine = [&](int w) {
            Timeline t = simulatePlanet(p, w);
            for (int k = 1; k <= H; k++) {
                if (t.owner[k] != 1) return false;
            }
            return true;
        };
        if (!staysMine(0)) return 0;
        int lo = 0, hi = curShips[p];
        while (lo < hi) {
            int mid = (lo + hi + 1) >> 1;
            if (staysMine(mid)) lo = mid;
            else hi = mid - 1;
        }
        return lo;
    }

    void refreshPlanet(int p) {
        tl[p] = simulatePlanet(p);
        hardSafe[p] = computeHardSafe(p);
    }

    void refreshAll() {
        for (int p = 0; p < N; p++) refreshPlanet(p);
    }

    void commitOrder(int src, int dst, int sent, int speed) {
        if (src < 0 || src >= N || dst < 0 || dst >= N || src == dst) return;
        if (s.owner[src] != 1 || sent < 1 || sent > curShips[src]) return;
        int arr = arriveShips(g, sent, speed, g.dist[src][dst]);
        int t = flightTurns(speed, g.dist[src][dst]);
        orders.push_back({src, dst, sent, speed});
        curShips[src] -= sent;
        if (t >= 1 && t <= H) {
            inArr[dst][t][1] += arr;
        }
        refreshPlanet(src);
        refreshPlanet(dst);
    }

    int minArriveToCaptureAndHold(int p, int tArr) const {
        if (tArr < 1 || tArr > H) return INF;
        auto wins = [&](int arr) {
            Timeline sim = simulatePlanet(p, 0, tArr, 1, arr);
            for (int t = tArr; t <= H; t++) {
                if (sim.owner[t] != 1) return false;
            }
            return true;
        };
        if (wins(0)) return 0;
        int lo = 1, hi = 1;
        while (hi < 100000 && !wins(hi)) hi <<= 1;
        if (!wins(hi)) return INF;
        while (lo < hi) {
            int mid = (lo + hi) >> 1;
            if (wins(mid)) hi = mid;
            else lo = mid + 1;
        }
        return lo;
    }

    int minArriveWithLeftover(int p, int tArr, int minLeftover) const {
        if (tArr < 1 || tArr > H) return INF;
        auto ok = [&](int arr) {
            Timeline sim = simulatePlanet(p, 0, tArr, 1, arr);
            if (sim.owner[tArr] != 1 || sim.ships[tArr] < minLeftover) return false;
            for (int t = tArr; t <= H; t++) {
                if (sim.owner[t] != 1) return false;
            }
            return true;
        };
        if (ok(0)) return 0;
        int lo = 1, hi = max(1, minLeftover);
        while (hi < 100000 && !ok(hi)) hi <<= 1;
        if (!ok(hi)) return INF;
        while (lo < hi) {
            int mid = (lo + hi) >> 1;
            if (ok(mid)) hi = mid;
            else lo = mid + 1;
        }
        return lo;
    }

    void analyzeSituation() {
        prod.assign(P + 1, 0);
        futProd.assign(P + 1, 0);
        totalShips.assign(P + 1, 0);
        planetCnt.assign(P + 1, 0);
        incomingFromEnemy.assign(P + 1, 0);
        enemyUnderAttack.assign(P + 1, 0);
        playerAlive.assign(P + 1, false);

        int futT = min(H, 12);
        for (int i = 0; i < N; i++) {
            int o = s.owner[i];
            if (o >= 1 && o <= P) {
                prod[o] += g.growth[i];
                totalShips[o] += s.ships[i];
                planetCnt[o]++;
                playerAlive[o] = true;
            }
            int fo = tl[i].owner[futT];
            if (fo >= 1 && fo <= P) futProd[fo] += g.growth[i];
        }
        for (const auto& f : s.fleets) {
            if (f.owner >= 1 && f.owner <= P) {
                totalShips[f.owner] += f.arrive;
                playerAlive[f.owner] = true;
                int dstO = s.owner[f.dst];
                if (f.owner >= 2 && dstO == 1) {
                    incomingFromEnemy[f.owner] += f.arrive;
                }
                if (dstO >= 2 && f.owner != dstO) {
                    enemyUnderAttack[dstO] += f.arrive;
                }
            }
        }

        aliveCount = 0;
        int enemyAlive = 0;
        int sumEnemyProd = 0;
        leaderId = -1;
        leaderProd = -1;
        maxEnemyShips = 1;
        totalEnemyShips = 0;
        int maxEnemyProd = 1;

        for (int q = 1; q <= P; q++) {
            if (playerAlive[q]) aliveCount++;
            if (q >= 2 && playerAlive[q]) {
                enemyAlive++;
                int effP = max(prod[q], futProd[q]);
                sumEnemyProd += prod[q];
                totalEnemyShips += totalShips[q];
                maxEnemyShips = max(maxEnemyShips, totalShips[q]);
                maxEnemyProd = max(maxEnemyProd, prod[q]);
                if (effP > leaderProd) {
                    leaderProd = effP;
                    leaderId = q;
                }
            }
        }
        if (totalEnemyShips < 1) totalEnemyShips = 1;
        myPlanets = planetCnt[1];
        avgEnemyProd = (enemyAlive > 0) ? (double)sumEnemyProd / enemyAlive : 1.0;

        shipAdv = (double)totalShips[1] / (double)maxEnemyShips;
        prodAdv = (double)prod[1] / (double)maxEnemyProd;
        double sumShipAdv = (double)totalShips[1] / (double)totalEnemyShips;

        pushKillMode = (aliveCount == 2 && shipAdv >= 1.46 && prodAdv >= 1.28) ||
                       (aliveCount == 2 && shipAdv >= 1.78) ||
                       (sumShipAdv >= 1.45 && prod[1] >= sumEnemyProd * 1.25);

        urgentKillMode = pushKillMode && (remTurns <= 58 || (aliveCount == 2 && shipAdv >= 2.25));

        distToEnemy.assign(N, INF);
        distToUs.assign(N, INF);
        distToCenter.assign(N, 0);
        frontierGap = INF;
        for (int i = 0; i < N; i++) {
            distToCenter[i] = (int)ceil(hypot(g.x[i], g.y[i]));
            for (int j = 0; j < N; j++) {
                if (s.owner[j] >= 2 || tl[j].owner[H] >= 2) {
                    distToEnemy[i] = min(distToEnemy[i], g.dist[i][j]);
                }
                if (s.owner[j] == 1) {
                    distToUs[i] = min(distToUs[i], g.dist[i][j]);
                }
            }
            if (s.owner[i] == 1 && distToEnemy[i] < frontierGap) {
                frontierGap = distToEnemy[i];
            }
        }
        if (frontierGap >= INF) frontierGap = 12;

        // Identify major uncaptured high-value neutral for coordinated rally (e.g. Center Giant!)
        rallyBigNeutral = -1;
        if (remTurns >= 48 && s.turn >= 10) {
            int cheapOwnNeutrals = 0;
            for (int i = 0; i < N; i++) {
                if (s.owner[i] == 0 && tl[i].owner[H] == 0 && s.ships[i] <= 26 && distToUs[i] + 1 <= distToEnemy[i]) {
                    cheapOwnNeutrals++;
                }
            }
            if (cheapOwnNeutrals <= 1 || s.turn >= 20) {
                double bestBigScore = 0.0;
                for (int i = 0; i < N; i++) {
                    if (s.owner[i] != 0 || tl[i].owner[H] != 0) continue;
                    if (g.growth[i] < 4 || s.ships[i] < 32) continue;
                    if (distToUs[i] > distToEnemy[i] + 4) continue;
                    if (distToUs[i] > 16) continue;
                    double sc = (double)g.growth[i] * 35.0 / (s.ships[i] + 15.0);
                    if (sc > 1.2 && sc > bestBigScore) {
                        bestBigScore = sc;
                        rallyBigNeutral = i;
                    }
                }
            }
        }
        if (rallyBigNeutral >= 0) {
            vector<pair<int, int>> near;
            for (int u = 0; u < N; u++) {
                if (s.owner[u] == 1 && g.dist[u][rallyBigNeutral] <= 15 && g.surv[0][u][rallyBigNeutral] >= 0.72) {
                    near.push_back({g.dist[u][rallyBigNeutral], u});
                }
            }
            sort(near.begin(), near.end());
            int cnt = min((int)near.size(), 4);
            for (int i = 0; i < cnt; i++) isBigRallyStager[near[i].second] = true;
        }

        // Compute proactive softReserve for owned planets
        int fastestSi = (int)g.speeds.size() - 1;
        int midSi = (int)g.speeds.size() / 2;
        bool endgame = (remTurns <= 22);

        for (int p = 0; p < N; p++) {
            softReserve[p] = 0;
            if (s.owner[p] != 1) continue;
            if (endgame && remTurns <= 10) {
                int localThreat = 0;
                for (int e = 0; e < N; e++) {
                    if (s.owner[e] < 2) continue;
                    int d = g.dist[e][p];
                    for (int si = fastestSi; si >= 0; si--) {
                        int t = g.fTurns[si][e][p];
                        if (t <= remTurns - 1 && g.surv[si][e][p] > 0.25) {
                            int arr = arriveShips(g, s.ships[e], g.speeds[si], d);
                            if (arr > localThreat) localThreat = arr;
                        }
                    }
                }
                double frac = pushKillMode ? 0.18 : 0.45;
                softReserve[p] = min(hardSafe[p], (int)(localThreat * frac));
                continue;
            }

            double uncoverableThreat = 0.0;
            for (int e = 0; e < N; e++) {
                if (s.owner[e] < 2 || s.ships[e] < 4) continue;
                int d = g.dist[e][p];
                if (d > 20) continue;

                double bestThreat = 0.0;
                int bestT = INF;
                for (int si = fastestSi; si >= 0; si--) {
                    double sv = g.surv[si][e][p];
                    if (sv < 0.34) continue;
                    int t = g.fTurns[si][e][p];
                    double effArr = s.ships[e] * sv;
                    if (t <= 6 && effArr > bestThreat) {
                        bestThreat = effArr;
                        bestT = t;
                    } else if (bestT == INF && sv >= 0.55) {
                        bestThreat = effArr;
                        bestT = t;
                    }
                }
                if (bestThreat < 3.0) continue;

                double cover = 0.0;
                for (int q = 0; q < N; q++) {
                    if (q == p || s.owner[q] != 1) continue;
                    for (int si = 0; si <= midSi; si++) {
                        if (g.fTurns[si][q][p] <= bestT - 1 && g.surv[si][q][p] >= 0.48) {
                            cover += hardSafe[q] * g.surv[si][q][p] * 0.70;
                            break;
                        }
                    }
                }
                double net = max(0.0, bestThreat * 0.62 - cover);
                uncoverableThreat = max(uncoverableThreat, net);
            }

            double modeMul = (aliveCount >= 3) ? 1.08 : 0.80;
            if (pushKillMode) modeMul *= 0.42;
            int threatRes = (int)ceil(uncoverableThreat * modeMul);

            int maxRes = (int)(g.growth[p] * (aliveCount >= 3 ? 9.0 : 7.0) + 4);
            if (pushKillMode) maxRes = min(maxRes, g.growth[p] * 4 + 3);
            if (distToEnemy[p] > 15) threatRes = min(threatRes, max(0, threatRes / 2));
            softReserve[p] = min(hardSafe[p], min(threatRes, maxRes));
        }
    }

    // Exact Turn-1 Opening Multiple-Choice Knapsack DP!
    // v6: proper high-g valuation (never skips nearby g=5 crown jewels for distant g=2 scraps!),
    // exact -1.0 * sent cost (rejects wasteful speed-3 premiums!), reach up to t <= 21, and anti-snipe guard!
    bool runOpeningKnapsack() {
        if (s.turn != 1 || myPlanets != 1) return false;
        int home = -1;
        for (int i = 0; i < N; i++) {
            if (s.owner[i] == 1) {
                home = i;
                break;
            }
        }
        if (home < 0 || curShips[home] <= 0) return false;
        int B = curShips[home];
        if (B > 250) return false;

        struct Opt {
            int si;
            int sent;
            double val;
        };
        struct Item {
            int dst;
            vector<Opt> opts;
        };
        vector<Item> items;

        int evalH = min(remTurns, 34);
        for (int dst = 0; dst < N; dst++) {
            if (dst == home || s.owner[dst] != 0) continue;
            int dHome = g.dist[home][dst];
            if (distToEnemy[dst] + 2 < dHome) continue;

            bool contested = (distToEnemy[dst] <= dHome + 3);
            // Anti-snipe guard on Turn 1: skip heavy equidistant neutrals
            if (contested && s.ships[dst] >= 18) continue;

            int need = s.ships[dst] + 1;
            double contestMul = contested ? (aliveCount <= 2 ? 1.22 : 1.10) : 1.0;
            // Don't fire 18-turn Turn-1 missiles at far-away equidistant scraps over nearby core high-g planets!
            if (contested && dHome >= 16) contestMul *= 0.78;

            Item it;
            it.dst = dst;
            for (int si = 0; si < (int)g.speeds.size(); si++) {
                double sv = g.surv[si][home][dst];
                if (sv < 0.50) continue;
                int t = g.fTurns[si][home][dst];
                if (t > 21) continue;
                int sent = minSent(g, need, g.speeds[si], dHome);
                if (sent > B || sent >= INF) continue;

                int effH = evalH - t;
                if (effH <= 4) continue;

                int pureG = pureGrowthGain(g, g.growth[dst], 1, min(effH, 26));
                double steadyG = g.growth[dst] * max(0, effH - 26) * 0.85;
                // Blend actual logistic startup with seeded steady potential (we seed g>=3 planets!)
                double growthVal = 0.45 * (pureG + steadyG) + 0.55 * (g.growth[dst] * effH * 0.80);
                // Strong permanent asset value for high-growth planets (independent of speed choice!)
                double assetVal = g.growth[dst] * 11.5;
                double stepBonus = (distToEnemy[dst] < distToEnemy[home] && distToCenter[dst] < distToCenter[home]) ? 2.5 : 0.0;

                // Speed-sensitive part is ONLY `growthVal - 1.0 * sent - 0.15 * t` (prevents paying +10 ships for 1 turn at speed 3!)
                double netVal = (1.0 + growthVal + assetVal) * contestMul + stepBonus - 1.0 * sent - 0.15 * t;
                if (netVal > 2.0) {
                    it.opts.push_back({si, sent, netVal});
                }
            }
            if (!it.opts.empty()) items.push_back(std::move(it));
        }

        if (items.empty()) return false;

        int M = (int)items.size();
        vector<vector<double>> dp(M + 1, vector<double>(B + 1, -1e18));
        vector<vector<int>> choice(M + 1, vector<int>(B + 1, -1));
        dp[0][0] = 0.0;

        for (int i = 0; i < M; i++) {
            for (int sp = 0; sp <= B; sp++) {
                if (dp[i][sp] < -1e17) continue;
                if (dp[i][sp] > dp[i + 1][sp]) {
                    dp[i + 1][sp] = dp[i][sp];
                    choice[i + 1][sp] = -1;
                }
                for (int oi = 0; oi < (int)items[i].opts.size(); oi++) {
                    const auto& op = items[i].opts[oi];
                    int nsp = sp + op.sent;
                    if (nsp > B) continue;
                    double nv = dp[i][sp] + op.val;
                    if (nv > dp[i + 1][nsp]) {
                        dp[i + 1][nsp] = nv;
                        choice[i + 1][nsp] = oi;
                    }
                }
            }
        }

        double bestTotal = -1e18;
        int bestSp = 0;
        int homeH = min(remTurns, 22);
        for (int sp = 0; sp <= B; sp++) {
            if (dp[M][sp] < -1e17) continue;
            int rem = B - sp;
            int homeGrowth = pureGrowthGain(g, g.growth[home], rem, homeH);
            double tot = dp[M][sp] + homeGrowth * 1.0;
            if (tot > bestTotal) {
                bestTotal = tot;
                bestSp = sp;
            }
        }

        int curSp = bestSp;
        for (int i = M - 1; i >= 0; i--) {
            int oi = choice[i + 1][curSp];
            if (oi >= 0) {
                const auto& op = items[i].opts[oi];
                commitOrder(home, items[i].dst, op.sent, g.speeds[op.si]);
                curSp -= op.sent;
            }
        }
        return true;
    }

    double effectiveCost(int src, int sent, int evalH) const {
        if (sent <= 0) return 0.0;
        if (g.growthMode == "linear") return (double)sent;
        int h = min(evalH, min(remTurns, 20));
        int before = pureGrowthGain(g, g.growth[src], curShips[src], h);
        int after = pureGrowthGain(g, g.growth[src], max(0, curShips[src] - sent), h);
        double deltaG = (double)(after - before);
        double coef = 0.70;
        if (deltaG < 0 && s.turn <= 15 && g.growth[src] >= 4 && curShips[src] - sent < g.cap[src] / 4) {
            coef = 0.92;
        }
        double eff = (double)sent - coef * deltaG;
        if (curShips[src] > g.cap[src] + 35) {
            eff *= 0.93;
        }
        return max(0.30 * sent, eff);
    }

    int availSoft(int src) const {
        return max(0, hardSafe[src] - reserved[src] - softReserve[src]);
    }
    int availHard(int src) const {
        return max(0, hardSafe[src] - reserved[src]);
    }

    // Step 1: Exact Defense (with post-battle safety buffer against follow-up pokes!)
    void runDefense() {
        struct Threat {
            int p;
            int tFall;
            double prio;
        };
        vector<Threat> threats;
        for (int p = 0; p < N; p++) {
            bool mineNow = (s.owner[p] == 1);
            bool mineLater = false;
            int firstMine = mineNow ? 0 : -1;
            for (int t = 1; t <= H; t++) {
                if (tl[p].owner[t] == 1) {
                    mineLater = true;
                    if (firstMine == -1) firstMine = t;
                }
            }
            if (!mineNow && !mineLater) continue;

            int tFall = -1;
            for (int t = max(1, firstMine); t <= H; t++) {
                if (tl[p].owner[t] != 1) {
                    tFall = t;
                    break;
                }
            }
            if (tFall == -1) continue;

            double prio = g.growth[p] * 100.0 + (mineNow ? s.ships[p] * 1.5 : 20.0) - tFall * 3.0;
            if (myPlanets <= 2 && mineNow) prio += 10000.0;
            threats.push_back({p, tFall, prio});
        }

        sort(threats.begin(), threats.end(), [](const Threat& a, const Threat& b) {
            return a.prio > b.prio;
        });

        for (const auto& th : threats) {
            int p = th.p;
            int firstMine = (s.owner[p] == 1) ? 0 : -1;
            for (int t = 1; t <= H && firstMine == -1; t++) {
                if (tl[p].owner[t] == 1) firstMine = t;
            }
            if (firstMine == -1) continue;
            int tFall = -1;
            for (int t = max(1, firstMine); t <= H; t++) {
                if (tl[p].owner[t] != 1) {
                    tFall = t;
                    break;
                }
            }
            if (tFall == -1) continue;

            int safetyBuf = (g.growth[p] >= 2 && distToEnemy[p] <= 16 && remTurns > 5) ? min(5, 1 + g.growth[p] / 2) : 0;
            int exactNeed = minArriveToCaptureAndHold(p, tFall);
            if (exactNeed <= 0 || exactNeed >= INF) continue;
            int bufferedNeed = (safetyBuf > 0) ? minArriveWithLeftover(p, tFall, safetyBuf) : exactNeed;
            if (bufferedNeed >= INF) bufferedNeed = exactNeed;

            struct DefCand {
                int src, si, t, maxSend;
                double costPerArr;
            };
            vector<DefCand> cands;
            for (int src = 0; src < N; src++) {
                if (src == p || s.owner[src] != 1) continue;
                int av = availHard(src);
                if (av <= 0) continue;
                int bestSi = -1;
                for (int si = 0; si < (int)g.speeds.size(); si++) {
                    if (g.fTurns[si][src][p] <= tFall && g.surv[si][src][p] >= 0.25) {
                        bestSi = si;
                        break;
                    }
                }
                if (bestSi == -1) continue;
                int maxA = arriveShips(g, av, g.speeds[bestSi], g.dist[src][p]);
                if (maxA <= 0) continue;
                double cpa = 1.0 / g.surv[bestSi][src][p];
                if (availSoft(src) <= 0) cpa *= 1.15;
                cands.push_back({src, bestSi, g.fTurns[bestSi][src][p], av, cpa});
            }

            sort(cands.begin(), cands.end(), [](const DefCand& a, const DefCand& b) {
                return a.costPerArr < b.costPerArr;
            });

            struct Alloc {
                int src, si, t, sent, arr;
            };
            auto tryPlanDef = [&](int targetNeed, vector<Alloc>& outAllocs, int& outSent) -> bool {
                outAllocs.clear();
                outSent = 0;
                int gotArr = 0;
                for (const auto& c : cands) {
                    if (gotArr >= targetNeed) break;
                    int remNeed = targetNeed - gotArr;
                    int maxA = arriveShips(g, c.maxSend, g.speeds[c.si], g.dist[c.src][p]);
                    int takeA = min(remNeed, maxA);
                    int sent = minSent(g, takeA, g.speeds[c.si], g.dist[c.src][p]);
                    if (sent > c.maxSend) sent = c.maxSend;
                    int realA = arriveShips(g, sent, g.speeds[c.si], g.dist[c.src][p]);
                    if (realA <= 0) continue;
                    outAllocs.push_back({c.src, c.si, c.t, sent, realA});
                    gotArr += realA;
                    outSent += sent;
                }
                return gotArr >= targetNeed;
            };

            vector<Alloc> allocs;
            int totalSent = 0;
            bool ok = tryPlanDef(bufferedNeed, allocs, totalSent);
            if (!ok) {
                ok = tryPlanDef(exactNeed, allocs, totalSent);
            }

            if (!ok) {
                if (s.owner[p] == 1) doomed[p] = true;
                continue;
            }

            int horizonWorth = min(remTurns, 32);
            double swingMul = (aliveCount <= 2) ? 2.15 : 1.55;
            double worth = g.growth[p] * horizonWorth * swingMul + (s.owner[p] == 1 ? s.ships[p] * 1.1 : 0.0) + 14.0;
            if (remTurns <= 20) worth = g.growth[p] * 60.0 + 10.0;
            if (myPlanets <= 2 && s.owner[p] == 1) worth = 1e9;

            if (totalSent > worth) {
                if (bufferedNeed > exactNeed && tryPlanDef(exactNeed, allocs, totalSent) && totalSent <= worth) {
                    // Proceed with exactNeed
                } else {
                    if (s.owner[p] == 1) doomed[p] = true;
                    continue;
                }
            }

            for (const auto& a : allocs) {
                bool sendNow = false;
                if (a.t >= tFall) {
                    sendNow = true;
                } else if (a.si == 0 && (a.t >= tFall - 1 || curShips[a.src] > (int)(0.72 * g.cap[a.src]))) {
                    sendNow = true;
                } else if (a.si == 0 && g.growth[p] >= 3 && s.owner[p] == 1 && curShips[p] < g.cap[p] / 3) {
                    sendNow = true;
                }

                if (sendNow) {
                    commitOrder(a.src, p, a.sent, g.speeds[a.si]);
                } else {
                    reserved[a.src] += a.sent;
                }
            }
        }

        // 3P/4P doomed planet evacuation on massive overkill
        if (aliveCount >= 3) {
            for (int p = 0; p < N; p++) {
                if (!doomed[p] || s.owner[p] != 1 || curShips[p] < 8) continue;
                int tFall = -1;
                for (int t = 1; t <= H; t++) {
                    if (tl[p].owner[t] != 1) {
                        tFall = t;
                        break;
                    }
                }
                if (tFall != 1) continue;
                int enemyArr = 0;
                for (int q = 2; q <= P; q++) enemyArr += inArr[p][1][q];
                if (enemyArr < (int)(curShips[p] * 1.75)) continue;
                int bestQ = -1;
                double bestSv = 0.80;
                for (int q = 0; q < N; q++) {
                    if (q == p || s.owner[q] != 1 || doomed[q]) continue;
                    double sv = g.surv[0][p][q];
                    if (sv > bestSv) {
                        bestSv = sv;
                        bestQ = q;
                    }
                }
                if (bestQ >= 0) {
                    commitOrder(p, bestQ, curShips[p], g.speeds[0]);
                }
            }
        }
    }

    struct StrikePlan {
        bool valid = false;
        int dst = -1;
        int tArr = 0;
        int needArr = 0;
        double effCost = 0.0;
        int rawSent = 0;
        double avgSurv = 0.7;
        double score = -1e18;
        bool isSnipe = false;
        struct Leg {
            int src, si, sent, arr;
            bool delayed;
        };
        vector<Leg> legs;
    };

    StrikePlan buildStrikePlan(int dst, int tArr, int needArr, bool allowHard, int maxDelay, double minSurv, bool protectRallyStagers, int evalH) const {
        StrikePlan plan;
        plan.dst = dst;
        plan.tArr = tArr;
        plan.needArr = needArr;
        if (needArr <= 0 || tArr < 1 || tArr > H) return plan;

        struct SrcCand {
            int src, si, t, av;
            bool delayed;
            double unitCost;
        };
        vector<SrcCand> cands;
        for (int src = 0; src < N; src++) {
            if (src == dst || s.owner[src] != 1) continue;
            if (protectRallyStagers && isBigRallyStager[src]) continue;
            int av = allowHard ? availHard(src) : availSoft(src);
            if (av <= 0) continue;

            // 1. Exact arrival time match
            int matchSi = -1;
            for (int si = 0; si < (int)g.speeds.size(); si++) {
                if (g.fTurns[si][src][dst] == tArr && g.surv[si][src][dst] >= minSurv) {
                    matchSi = si;
                    break;
                }
            }
            if (matchSi >= 0) {
                int maxA = arriveShips(g, av, g.speeds[matchSi], g.dist[src][dst]);
                if (maxA > 0) {
                    int probeSent = min(av, max(5, minSent(g, min(needArr, maxA), g.speeds[matchSi], g.dist[src][dst])));
                    int probeArr = max(1, arriveShips(g, probeSent, g.speeds[matchSi], g.dist[src][dst]));
                    double uc = effectiveCost(src, probeSent, evalH) / probeArr;
                    cands.push_back({src, matchSi, tArr, av, false, uc});
                    continue;
                }
            }

            // 2. Delayed match
            if (maxDelay > 0) {
                int delaySi = -1;
                for (int si = 0; si < (int)g.speeds.size(); si++) {
                    int ft = g.fTurns[si][src][dst];
                    if (ft < tArr && tArr - ft <= maxDelay && g.surv[si][src][dst] >= max(minSurv, 0.48)) {
                        delaySi = si;
                        break;
                    }
                }
                if (delaySi >= 0) {
                    int maxA = arriveShips(g, av, g.speeds[delaySi], g.dist[src][dst]);
                    if (maxA > 0) {
                        int delay = tArr - g.fTurns[delaySi][src][dst];
                        double uc = (1.0 / g.surv[delaySi][src][dst]) * (1.03 + 0.025 * delay);
                        cands.push_back({src, delaySi, g.fTurns[delaySi][src][dst], av, true, uc});
                    }
                }
            }
        }

        if (cands.empty()) return plan;
        sort(cands.begin(), cands.end(), [](const SrcCand& a, const SrcCand& b) {
            return a.unitCost < b.unitCost;
        });

        int got = 0;
        int immediateGot = 0;
        int delayedGot = 0;
        double totalEffCost = 0.0;
        int totalRaw = 0;

        for (const auto& c : cands) {
            if (got >= needArr) break;
            int rem = needArr - got;
            int maxA = arriveShips(g, c.av, g.speeds[c.si], g.dist[c.src][dst]);
            int wantA = min(rem, maxA);
            int sent = minSent(g, wantA, g.speeds[c.si], g.dist[c.src][dst]);
            if (sent > c.av) sent = c.av;
            int realA = arriveShips(g, sent, g.speeds[c.si], g.dist[c.src][dst]);
            if (realA <= 0) continue;
            plan.legs.push_back({c.src, c.si, sent, realA, c.delayed});
            got += realA;
            if (c.delayed) delayedGot += realA;
            else immediateGot += realA;
            totalEffCost += effectiveCost(c.src, sent, evalH);
            totalRaw += sent;
        }

        if (got < needArr) return plan;
        if (immediateGot == 0) return plan;
        if (delayedGot > 0 && immediateGot * 100 < needArr * 22) return plan;

        plan.valid = true;
        plan.effCost = totalEffCost;
        plan.rawSent = totalRaw;
        plan.avgSurv = (totalRaw > 0) ? (double)got / totalRaw : 0.7;
        return plan;
    }

    int estimateEnemyReinforce(int dst, int targetOwner, int tArr) const {
        if (targetOwner < 2 || tArr <= 1) return 0;
        int reactWindow = tArr - 1;
        if (reactWindow <= 0 || planetCnt[targetOwner] <= 1) return 0;
        double pot = 0.0;
        for (int e = 0; e < N; e++) {
            if (e == dst || s.owner[e] != targetOwner) continue;
            if (s.ships[e] < 4) continue;
            int bestSi = -1;
            for (int si = 0; si < (int)g.speeds.size(); si++) {
                if (g.fTurns[si][e][dst] <= reactWindow && g.surv[si][e][dst] >= 0.45) {
                    bestSi = si;
                    break;
                }
            }
            if (bestSi == -1) continue;
            double availFrac = max(0.35, 1.0 - enemyBusyFrac[e]);
            double frac = (bestSi == 0) ? 0.42 : 0.26;
            pot += s.ships[e] * g.surv[bestSi][e][dst] * frac * availFrac;
        }
        double rangeScale = (tArr <= 4) ? 0.36 : ((tArr <= 7) ? 0.46 : 0.58);
        if (totalShips[targetOwner] < 40 || planetCnt[targetOwner] <= 2) rangeScale *= 0.58;
        else if (urgentKillMode) rangeScale *= 0.65;
        else if (pushKillMode && shipAdv > 2.0) rangeScale *= 0.72;
        if (aliveCount >= 3 && enemyUnderAttack[targetOwner] > 25) {
            rangeScale *= 0.75;
        }
        int capMargin = (tArr <= 4) ? (6 + 2 * reactWindow + g.growth[dst])
                                    : (8 + 3 * reactWindow + g.growth[dst] * 2);
        return min(capMargin, (int)round(pot * rangeScale));
    }

    // Step 2 & 3: Unified Snipes (including 3-way FFA battle vulturing!) + Expansion + Coordinated Attacks
    void runOpportunities() {
        bool wideGap = (frontierGap >= 24);
        int endgameWindow = wideGap ? min(44, frontierGap + 6) : 24;
        bool endgame = (remTurns <= endgameWindow);
        int evalH = min(remTurns, 34);

        // Pre-reserve for imminent neutral AND enemy-vs-enemy battle snipes!
        for (int p = 0; p < N; p++) {
            if (s.owner[p] == 1 && !doomed[p]) continue;
            int tCap = -1;
            for (int t = 1; t <= H - 1; t++) {
                if (tl[p].owner[t - 1] != tl[p].owner[t] && tl[p].owner[t] >= 2) {
                    tCap = t;
                    break;
                }
            }
            if (tCap == -1 || tCap + 1 > H) continue;
            int tSnipe = tCap + 1;
            int bestMinT = INF;
            for (int src = 0; src < N; src++) {
                if (s.owner[src] != 1) continue;
                int ft = g.fTurns[0][src][p];
                if (ft < bestMinT && g.surv[0][src][p] >= 0.50) bestMinT = ft;
            }
            int waitTurns = tSnipe - bestMinT;
            if (waitTurns >= 1 && waitTurns <= (g.growth[p] >= 5 ? 7 : 4)) {
                int need = minArriveToCaptureAndHold(p, tSnipe);
                int buffer = min(14, 2 + g.growth[p]);
                bool cheapVulture = (s.owner[p] == 0) ? (need < s.ships[p] * 0.75 + 15) : (need <= 18 + g.growth[p] * 3);
                if (need > 0 && need < INF && cheapVulture) {
                    int toRes = need + buffer;
                    vector<pair<double, int>> cands;
                    for (int src = 0; src < N; src++) {
                        if (s.owner[src] != 1) continue;
                        if (g.fTurns[0][src][p] < tSnipe && g.surv[0][src][p] >= 0.50) {
                            cands.push_back({1.0 / g.surv[0][src][p], src});
                        }
                    }
                    sort(cands.begin(), cands.end());
                    int got = 0;
                    for (auto [cpa, src] : cands) {
                        if (got >= toRes) break;
                        int av = availSoft(src);
                        if (av <= 0) continue;
                        int want = min(toRes - got, arriveShips(g, av, g.speeds[0], g.dist[src][p]));
                        int sent = minSent(g, want, g.speeds[0], g.dist[src][p]);
                        if (sent <= av) {
                            reserved[src] += sent;
                            got += want;
                        }
                    }
                }
            }
        }

        // Iterative greedy allocator
        for (int iter = 0; iter < 50; iter++) {
            StrikePlan best;
            best.score = 0.0;

            for (int dst = 0; dst < N; dst++) {
                if (handledDst[dst]) continue;
                if (tl[dst].owner[H] == 1) continue;
                if (s.owner[dst] == 1 && !doomed[dst]) continue;

                int existingWaveT = -1;
                int existingWaveShips = 0;
                for (int t = 1; t <= H; t++) {
                    if (inArr[dst][t][1] > existingWaveShips) {
                        existingWaveShips = inArr[dst][t][1];
                        existingWaveT = t;
                    }
                }

                bool isCandidateT[MAX_H] = {false};
                int snipeT = -1;
                // Detect BOTH neutral snipes AND enemy-vs-enemy battle vulture snipes!
                for (int t = 1; t <= H - 1; t++) {
                    if (tl[dst].owner[t - 1] != tl[dst].owner[t] && tl[dst].owner[t] >= 2) {
                        snipeT = t + 1;
                        isCandidateT[snipeT] = true;
                        if (snipeT + 1 <= H) isCandidateT[snipeT + 1] = true;
                        break;
                    }
                }
                if (existingWaveT > 0) isCandidateT[existingWaveT] = true;

                bool isEnemyNow = (s.owner[dst] >= 2);
                bool isBigTarget = (dst == rallyBigNeutral);

                int maxT = endgame ? remTurns : (isEnemyNow ? (wideGap ? min(H, frontierGap + 6) : max(14, min(24, frontierGap + 4))) : 22);
                double wideGapSurvFloor = wideGap ? max(0.30, 1.0 - 0.015 * (frontierGap + 6)) : 0.60;

                for (int src = 0; src < N; src++) {
                    if (src == dst || s.owner[src] != 1) continue;
                    if (availHard(src) <= 0) continue;
                    for (int si = 0; si < (int)g.speeds.size(); si++) {
                        int ft = g.fTurns[si][src][dst];
                        if (ft >= 1 && ft <= H && ft <= maxT) {
                            double reqSv = endgame ? 0.28 : (isBigTarget ? 0.62 : (ft <= 6 ? 0.48 : (ft <= 9 ? 0.54 : (si == 0 ? wideGapSurvFloor : 0.60))));
                            if (pushKillMode && isEnemyNow) reqSv = min(reqSv, urgentKillMode ? 0.40 : 0.46);
                            if (g.surv[si][src][dst] >= reqSv) {
                                isCandidateT[ft] = true;
                            }
                        }
                    }
                }

                bool isMySectorNeutral = (s.owner[dst] == 0 && distToUs[dst] + 2 < distToEnemy[dst]);
                bool isEnemySectorNeutral = (s.owner[dst] == 0 && distToEnemy[dst] + 3 < distToUs[dst]);
                bool isContestedNeutral = (s.owner[dst] == 0 && !isMySectorNeutral && !isEnemySectorNeutral);

                for (int tArr = 1; tArr <= H; tArr++) {
                    if (!isCandidateT[tArr] || tArr > remTurns) continue;

                    int targetOwnerAtT = tl[dst].owner[tArr];
                    bool isSnipe = (snipeT != -1 && (tArr == snipeT || tArr == snipeT + 1));

                    if (existingWaveT > 0 && tArr != existingWaveT && abs(tArr - existingWaveT) <= 5 && existingWaveShips >= 8 && !isSnipe && !endgame) {
                        continue;
                    }
                    if (snipeT != -1 && tArr == snipeT - 1 && s.owner[dst] == 0) continue;
                    if (isEnemySectorNeutral && !isSnipe && !pushKillMode && s.turn <= 45) continue;

                    if (isContestedNeutral && !isSnipe && s.turn <= 12 && s.ships[dst] >= 22 && tArr >= 6) {
                        continue;
                    }

                    int desiredLeftover = 1;
                    if (targetOwnerAtT == 0 && !isSnipe) {
                        if (isContestedNeutral && s.ships[dst] >= 28 && !endgame) {
                            // Game-theoretic anti-snipe buffer: measure ACTUAL enemy snipe capacity near dst!
                            double enemySnipePot = 0.0;
                            for (int e = 0; e < N; e++) {
                                if (s.owner[e] >= 2 && g.dist[e][dst] <= max(14, tArr + 4)) {
                                    double bestSv = 0.0;
                                    for (int si = 0; si < (int)g.speeds.size(); si++) {
                                        if (g.fTurns[si][e][dst] <= tArr + 1 && g.surv[si][e][dst] > bestSv) {
                                            bestSv = g.surv[si][e][dst];
                                        }
                                    }
                                    enemySnipePot += s.ships[e] * bestSv;
                                }
                            }
                            int capHalf = max(20, g.cap[dst] / 2);
                            desiredLeftover = min(capHalf, max(16, (int)(enemySnipePot * 0.48)));
                        } else {
                            desiredLeftover = 1;
                        }
                    } else if (targetOwnerAtT >= 2) {
                        if (endgame && tArr >= remTurns - 1) {
                            desiredLeftover = 1;
                        } else if (planetCnt[targetOwnerAtT] <= 2 && totalShips[targetOwnerAtT] <= 40) {
                            desiredLeftover = 1 + min(5, g.growth[dst]);
                        } else {
                            int rein = isSnipe ? min(8, g.growth[dst] + 2) : estimateEnemyReinforce(dst, targetOwnerAtT, tArr);
                            desiredLeftover = 1 + rein;
                        }
                    }

                    int needArr = (desiredLeftover > 1)
                                      ? minArriveWithLeftover(dst, tArr, desiredLeftover)
                                      : minArriveToCaptureAndHold(dst, tArr);
                    if (needArr <= 0 || needArr >= INF) continue;

                    bool killPush = (targetOwnerAtT >= 2 && (planetCnt[targetOwnerAtT] <= 3 || pushKillMode));
                    int endgameScoreWin = wideGap ? min(42, frontierGap + 5) : 22;
                    bool inEndgameScore = (endgame && remTurns <= endgameScoreWin);

                    bool allowHard = (isSnipe || killPush || isBigTarget || (endgame && remTurns <= (wideGap ? min(38, frontierGap + 4) : 16)));
                    int maxDelay = 0;
                    if (!endgame || remTurns >= 10) {
                        if (isBigTarget || needArr >= 45) maxDelay = 5;
                        else if (needArr >= 16 && tArr >= 3) maxDelay = 4;
                    }

                    double legMinSurv = inEndgameScore ? 0.28 : (isSnipe ? 0.38 : (isBigTarget ? 0.62 : (tArr <= 6 ? 0.48 : (tArr <= 9 ? 0.54 : wideGapSurvFloor))));
                    if (pushKillMode && targetOwnerAtT >= 2) legMinSurv = min(legMinSurv, urgentKillMode ? 0.40 : 0.46);

                    // For extreme wide-gap maps in late endgame, wait until Turn-300 strike window on enemy planets
                    if (wideGap && inEndgameScore && targetOwnerAtT >= 2 && !(planetCnt[targetOwnerAtT] <= 3 || pushKillMode) && remTurns - tArr >= 3 && remTurns > 10) {
                        continue;
                    }

                    bool protectStagers = (rallyBigNeutral >= 0 && dst != rallyBigNeutral && !isSnipe && targetOwnerAtT >= 2 && !killPush && (tArr >= 7 || needArr >= 16));

                    StrikePlan plan = buildStrikePlan(dst, tArr, needArr, allowHard, maxDelay, legMinSurv, protectStagers, evalH);
                    if (!plan.valid) continue;
                    plan.isSnipe = isSnipe;

                    double score = 0.0;
                    int effRem = remTurns - tArr;

                    if (inEndgameScore) {
                        bool canElim = (targetOwnerAtT >= 2 && (planetCnt[targetOwnerAtT] <= 3 || pushKillMode));
                        double ownerMul = (targetOwnerAtT >= 2) ? (aliveCount <= 2 ? 2.2 : 1.50) : 1.0;
                        if (canElim) ownerMul *= 2.8;
                        double timingMul = 1.0;
                        if (targetOwnerAtT >= 2 && !canElim && remTurns <= max(15, frontierGap + 3)) {
                            int turnsLeftAfter = remTurns - tArr;
                            if (turnsLeftAfter == 0) timingMul = 1.65;
                            else if (turnsLeftAfter == 1) timingMul = 1.35;
                            else if (turnsLeftAfter >= 4) timingMul = 0.72;
                        }
                        double val = (g.growth[dst] * 24.0 + (canElim ? 60.0 : 0.0)) * ownerMul * timingMul;
                        score = val / (plan.rawSent + 2.0);
                    } else {
                        int gHorizon = min(effRem, 34);
                        if (gHorizon <= 0) continue;

                        int startPop = max(1, desiredLeftover);
                        int pureG = pureGrowthGain(g, g.growth[dst], startPop, min(gHorizon, 24));
                        double steadyG = g.growth[dst] * max(0, gHorizon - 24) * 0.85;
                        double prodVal = 0.48 * (pureG + steadyG) + 0.52 * (g.growth[dst] * gHorizon * 0.84);
                        double leftoverCredit = desiredLeftover * 0.72;

                        // Disciplined enemyKillCredit: ONLY reward ship-trading when survival is high (>= 0.78) OR we have a decisive surplus/stalemate!
                        // Never trick the bot into losing decay trades against strong defenders!
                        double enemyKillCredit = 0.0;
                        if (targetOwnerAtT >= 2) {
                            int enemyGarAtT = tl[dst].ships[tArr];
                            if (aliveCount <= 2) {
                                if (plan.avgSurv >= 0.78) {
                                    enemyKillCredit = enemyGarAtT * 0.35;
                                } else if (shipAdv >= 1.32 || (totalShips[1] >= 360 && shipAdv >= 1.12)) {
                                    enemyKillCredit = enemyGarAtT * 0.42;
                                }
                            } else {
                                bool weakOrLeader = (planetCnt[targetOwnerAtT] <= 2 ||
                                                     prod[targetOwnerAtT] < avgEnemyProd * 0.58);
                                if (weakOrLeader && plan.avgSurv >= 0.70) {
                                    enemyKillCredit = enemyGarAtT * 0.25;
                                }
                            }
                        }

                        double ownerMul = 1.0;
                        double bonus = 0.0;

                        if (targetOwnerAtT == 0) {
                            if (isContestedNeutral) {
                                ownerMul = (aliveCount <= 2) ? 1.45 : 1.25;
                                if (s.ships[dst] >= 40 && tArr >= 13 && distToEnemy[dst] <= tArr + 1) {
                                    ownerMul *= 0.45;
                                }
                            } else if (isEnemySectorNeutral) {
                                ownerMul = 0.28;
                            } else {
                                ownerMul = 1.08;
                                if (s.turn <= 12 && g.growth[dst] >= 3) ownerMul = 1.24;
                            }
                            if (isBigTarget) {
                                ownerMul *= 1.38;
                                bonus += 28.0;
                            }
                            if (!isEnemySectorNeutral && distToCenter[dst] < 16) bonus += 2.5;
                        } else {
                            if (aliveCount <= 2) {
                                ownerMul = 2.05;
                                if (pushKillMode) ownerMul = 2.75;
                                if (planetCnt[targetOwnerAtT] <= 2) ownerMul = 3.9;
                            } else {
                                ownerMul = 1.18;
                                if (planetCnt[targetOwnerAtT] <= 2 || prod[targetOwnerAtT] < avgEnemyProd * 0.58) {
                                    ownerMul = 2.15;
                                } else if (targetOwnerAtT == leaderId && leaderProd > prod[1] * 1.15) {
                                    ownerMul = 1.55;
                                } else if (enemyUnderAttack[targetOwnerAtT] > 25) {
                                    ownerMul = 1.48;
                                } else if (incomingFromEnemy[targetOwnerAtT] > 15) {
                                    ownerMul = 1.42;
                                }
                                if (pushKillMode) ownerMul *= 1.40;
                            }
                            if (isSnipe) ownerMul *= 1.42;
                        }

                        double totalVal = prodVal * ownerMul + leftoverCredit + enemyKillCredit + bonus;

                        double minRatio = (targetOwnerAtT >= 2 && aliveCount <= 2) ? 0.88 : (targetOwnerAtT >= 2 ? 1.12 : 0.90);
                        if (pushKillMode && targetOwnerAtT >= 2) minRatio = urgentKillMode ? 0.38 : 0.48;
                        if (isSnipe) minRatio = 0.62;
                        if (isBigTarget) minRatio = 0.72;
                        if (targetOwnerAtT >= 2 && (planetCnt[targetOwnerAtT] <= 2 || (aliveCount >= 3 && prod[targetOwnerAtT] < avgEnemyProd * 0.58))) {
                            minRatio = 0.35;
                        }
                        if (totalVal < plan.effCost * minRatio) continue;

                        score = (totalVal - 0.50 * plan.effCost) / (plan.effCost + 3.5 + 0.35 * tArr);
                        score *= 1.0 / (1.0 + 0.032 * tArr);
                        if (existingWaveT == tArr) score *= 1.25;
                        if (isSnipe) score *= 1.40;
                        if (isBigTarget) score *= 1.45;
                    }

                    plan.score = score;
                    if (plan.score > best.score) {
                        best = plan;
                    }
                }
            }

            if (!best.valid || best.score <= 0.0) break;

            handledDst[best.dst] = true;
            int tgtOwner = tl[best.dst].owner[best.tArr];
            if (tgtOwner >= 2) {
                for (int e = 0; e < N; e++) {
                    if (e != best.dst && s.owner[e] == tgtOwner && g.dist[e][best.dst] <= max(10, best.tArr * 2)) {
                        enemyBusyFrac[e] = min(0.60, enemyBusyFrac[e] + 0.30);
                    }
                }
            }
            for (const auto& leg : best.legs) {
                if (leg.delayed) {
                    reserved[leg.src] += leg.sent;
                } else {
                    commitOrder(leg.src, best.dst, leg.sent, g.speeds[leg.si]);
                }
            }
        }
    }

    // Step 4: Zero-Ping-Pong Logistic Seeding + Load-Balanced Multi-Front Relaying
    void runLogistics() {
        if (remTurns <= 5) return;

        vector<int> owned;
        for (int i = 0; i < N; i++) {
            if (s.owner[i] == 1 && !doomed[i]) owned.push_back(i);
        }
        if (owned.size() <= 1) return;

        vector<int> attractors;
        for (int i = 0; i < N; i++) {
            if (s.owner[i] >= 2 || tl[i].owner[H] >= 2) {
                attractors.push_back(i);
            } else if (i == rallyBigNeutral || (s.owner[i] == 0 && tl[i].owner[H] == 0 && g.growth[i] >= 4 && distToUs[i] <= distToEnemy[i] + 3 && remTurns > 35)) {
                attractors.push_back(i);
            }
        }
        if (attractors.empty()) return;

        vector<int> distToAttr(N, INF);
        vector<bool> isFront(N, false);
        for (int a : attractors) {
            int bestD = INF;
            for (int u : owned) bestD = min(bestD, g.dist[u][a]);
            for (int u : owned) {
                int effD = g.dist[u][a];
                if (a == rallyBigNeutral) effD = max(1, effD - 3);
                distToAttr[u] = min(distToAttr[u], effD);
                if (g.dist[u][a] <= bestD + 2) {
                    isFront[u] = true;
                }
            }
        }
        if (rallyBigNeutral >= 0) {
            for (int u : owned) {
                if (isBigRallyStager[u]) isFront[u] = true;
            }
        }

        // 4A. Zero-Ping-Pong Forward/Sideways Logistic Growth Seeding
        if (g.growthMode == "logistic" && remTurns >= 22 && !pushKillMode) {
            for (int dst = 0; dst < N; dst++) {
                if (s.owner[dst] != 1 || doomed[dst] || g.growth[dst] < 3) continue;
                int targetPop = (int)(0.34 * g.cap[dst]);
                int peakProj = 0;
                int lim = min(H, 14);
                for (int t = 0; t <= lim; t++) {
                    if (tl[dst].owner[t] == 1) peakProj = max(peakProj, tl[dst].ships[t]);
                }
                if (peakProj >= targetPop - 4) continue;
                int want = targetPop - peakProj;

                for (int src = 0; src < N && want >= 5; src++) {
                    if (src == dst || s.owner[src] != 1) continue;
                    if (distToAttr[dst] > distToAttr[src] + 2) continue;
                    if (isBigRallyStager[src] && !isBigRallyStager[dst]) continue;
                    double sv = g.surv[0][src][dst];
                    if (sv < 0.80) continue;
                    int srcFloor = (g.growth[src] >= 3) ? (int)(0.62 * g.cap[src]) : (g.growth[src] == 2 ? 22 : 12);
                    int excess = min(availSoft(src), curShips[src] - srcFloor);
                    if (excess < 6) continue;
                    int maxA = arriveShips(g, excess, g.speeds[0], g.dist[src][dst]);
                    int takeA = min(want, maxA);
                    int sent = minSent(g, takeA, g.speeds[0], g.dist[src][dst]);
                    if (sent >= 6 && sent <= excess) {
                        commitOrder(src, dst, sent, g.speeds[0]);
                        want -= arriveShips(g, sent, g.speeds[0], g.dist[src][dst]);
                    }
                }
            }
        }

        // 4B. Load-Balanced Multi-Hop Optimal-Decay Relaying
        int relaySi = 0;
        if (urgentKillMode && g.speeds.size() >= 2) relaySi = 1;

        int frontCnt = 0;
        double frontSum = 0.0;
        for (int u : owned) {
            if (isFront[u]) {
                frontCnt++;
                frontSum += curShips[u];
            }
        }
        double avgFrontShips = (frontCnt > 0) ? frontSum / frontCnt : 20.0;

        vector<double> bestSurvToFront(N, 0.0);
        vector<int> nextHop(N, -1);
        vector<bool> vis(N, false);

        for (int u : owned) {
            if (isFront[u]) {
                double pull = 1.0;
                if (isBigRallyStager[u]) pull = 1.06;
                else if (frontCnt >= 2 && curShips[u] > max(40.0, avgFrontShips * 2.2)) pull = 0.95;
                else if (frontCnt >= 2 && curShips[u] < avgFrontShips * 0.60) pull = 1.025;
                bestSurvToFront[u] = pull;
            }
        }

        for (size_t iter = 0; iter < owned.size(); iter++) {
            int bestU = -1;
            double bestVal = 0.0;
            for (int u : owned) {
                if (!vis[u] && bestSurvToFront[u] > bestVal) {
                    bestVal = bestSurvToFront[u];
                    bestU = u;
                }
            }
            if (bestU == -1) break;
            vis[bestU] = true;

            for (int v : owned) {
                if (vis[v] || isFront[v]) continue;
                if (distToAttr[bestU] >= distToAttr[v]) continue;
                int useSi = (relaySi == 1 && g.surv[1][v][bestU] >= 0.65) ? 1 : 0;
                double edgeSv = g.surv[useSi][v][bestU];
                if (edgeSv <= 0.45) continue;
                double capFactor = (curShips[bestU] < (int)(0.75 * g.cap[bestU]) || g.growth[bestU] <= 2 || isBigRallyStager[bestU]) ? 1.015 : 0.990;
                double cand = bestSurvToFront[bestU] * edgeSv * capFactor;
                if (cand > bestSurvToFront[v]) {
                    bestSurvToFront[v] = cand;
                    nextHop[v] = bestU;
                }
            }
        }

        double keepScale = 1.0;
        if (remTurns <= 38 || urgentKillMode) keepScale = 0.0;
        else if (pushKillMode) {
            if (shipAdv >= 1.85 || prodAdv >= 1.70) keepScale = 0.12;
            else keepScale = 0.40;
        } else if (rallyBigNeutral >= 0) {
            keepScale = 0.72;
        }

        for (int u : owned) {
            int av = pushKillMode ? availHard(u) : availSoft(u);
            if (av <= 0) continue;

            int hop = nextHop[u];
            if (!isFront[u] && hop >= 0) {
                int keepPop = 0;
                if (g.growthMode == "logistic" && keepScale > 0.01) {
                    if (g.growth[u] >= 4) keepPop = (int)(0.48 * g.cap[u] * keepScale);
                    else if (g.growth[u] == 3) keepPop = (int)(0.42 * g.cap[u] * keepScale);
                    else if (g.growth[u] == 2) keepPop = (int)(18 * keepScale);
                    else keepPop = 0;
                }
                int excess = min(av, curShips[u] - keepPop);
                if (g.growthMode == "logistic" && curShips[u] >= (int)(0.82 * g.cap[u])) {
                    excess = max(excess, min(av, curShips[u] - (int)(0.58 * g.cap[u])));
                }
                int minChunk = (g.growth[u] <= 1) ? 5 : ((g.growth[u] == 2) ? 7 : 9);
                if (curShips[u] >= g.cap[u] - 2 || pushKillMode) minChunk = min(minChunk, 4);
                if (excess >= minChunk) {
                    int useSi = (relaySi == 1 && g.surv[1][u][hop] >= 0.65 && g.fTurns[1][u][hop] < remTurns - 2) ? 1 : 0;
                    if (g.fTurns[useSi][u][hop] >= remTurns - 1) continue;
                    int arr = arriveShips(g, excess, g.speeds[useSi], g.dist[u][hop]);
                    if (arr > 0) {
                        int exactSent = minSent(g, arr, g.speeds[useSi], g.dist[u][hop]);
                        if (exactSent <= excess && exactSent >= 1) {
                            commitOrder(u, hop, exactSent, g.speeds[useSi]);
                        }
                    }
                }
            } else if (isFront[u]) {
                bool exposedFront = (distToEnemy[u] <= 13);
                bool capped = (g.growthMode == "logistic" && g.growth[u] >= 3 && curShips[u] >= (int)(0.88 * g.cap[u]));
                bool pushForward = (pushKillMode && !exposedFront && curShips[u] >= 14);
                if (!capped && !pushForward) continue;

                int bestN = -1;
                double bestS = -1.0;
                for (int v : owned) {
                    if (v == u || !isFront[v]) continue;
                    double sv = g.surv[0][u][v];
                    if (sv < 0.80) continue;
                    if (pushForward && !capped && distToAttr[v] >= distToAttr[u] - 2) continue;
                    if (capped && distToAttr[v] > distToAttr[u]) continue;
                    if (capped && curShips[v] >= (int)(0.85 * g.cap[v]) && g.growth[v] >= g.growth[u]) continue;
                    double sc = sv + (distToAttr[u] - distToAttr[v]) * 0.05 + (g.growth[v] < g.growth[u] ? 0.04 : 0.0);
                    if (isBigRallyStager[v] && !isBigRallyStager[u]) sc += 0.12;
                    if (sc > bestS) {
                        bestS = sc;
                        bestN = v;
                    }
                }
                if (bestN >= 0) {
                    int keepHere = pushForward ? 6 : max(softReserve[u], (int)(0.64 * g.cap[u]));
                    int excess = min(av, curShips[u] - keepHere);
                    if (excess >= 10 && g.fTurns[0][u][bestN] < remTurns - 2) {
                        int arr = arriveShips(g, excess, g.speeds[0], g.dist[u][bestN]);
                        if (arr > 0) {
                            int exactSent = minSent(g, arr, g.speeds[0], g.dist[u][bestN]);
                            if (exactSent <= excess) commitOrder(u, bestN, exactSent, g.speeds[0]);
                        }
                    }
                }
            }
        }
    }

    // Step 5: Last-stand survival fleet
    void runSurvivalCheck() {
        bool anySurvivingPlanet = false;
        int latestFall = 0;
        for (int p = 0; p < N; p++) {
            if (tl[p].owner[H] == 1) {
                anySurvivingPlanet = true;
                break;
            }
            if (s.owner[p] == 1) {
                for (int t = 1; t <= H; t++) {
                    if (tl[p].owner[t] != 1) {
                        latestFall = max(latestFall, t);
                        break;
                    }
                }
            }
        }
        if (anySurvivingPlanet || latestFall != 1) return;

        int maxMyFleetLeft = 0;
        for (const auto& f : s.fleets) {
            if (f.owner == 1) maxMyFleetLeft = max(maxMyFleetLeft, f.left);
        }
        if (maxMyFleetLeft >= remTurns) return;

        for (int p = 0; p < N; p++) {
            if (s.owner[p] == 1 && curShips[p] >= 1) {
                int farDst = -1, farD = -1;
                for (int d = 0; d < N; d++) {
                    if (d != p && g.dist[p][d] > farD) {
                        farD = g.dist[p][d];
                        farDst = d;
                    }
                }
                if (farDst >= 0 && flightTurns(g.speeds[0], farD) > maxMyFleetLeft) {
                    commitOrder(p, farDst, 1, g.speeds[0]);
                    break;
                }
            }
        }
    }

    vector<Order> solve() {
        refreshAll();
        analyzeSituation();
        if (runOpeningKnapsack()) {
            return orders;
        }
        runDefense();
        runOpportunities();
        runLogistics();
        runSurvivalCheck();
        return orders;
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    Game g;
    if (!readInit(g)) return 0;

    State s;
    while (readTurn(g, s)) {
        Planner planner(g, s);
        vector<Order> orders = planner.solve();
        for (const auto& o : orders) {
            cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        }
        cout << "go" << endl;
    }
    return 0;
}
