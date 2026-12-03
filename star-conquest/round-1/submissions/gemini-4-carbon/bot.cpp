#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

static constexpr int INF = 1e9;

struct Game {
    int players = 0;
    int n = 0;
    int maxTurns = 300;
    uint64_t seed = 0;
    string decayType = "linear";
    int k = 15;
    vector<int> speeds;
    string growthType = "logistic";
    int capMult = 20;
    vector<double> x, y;
    vector<int> growth;
    vector<vector<int>> dist;
};

struct Fleet {
    int owner = 0;
    int src = 0;
    int dst = 0;
    int sent = 0;
    int arrive = 0;
    int speed = 1;
    int left = 1;
};

struct State {
    int turn = 1;
    vector<int> owner;
    vector<int> ships;
    vector<Fleet> fleets;
};

struct Order {
    int src, dst, ships, speed;
};

static bool readInit(Game& g) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") {
            cin >> g.players >> g.n >> g.maxTurns >> g.seed;
            g.x.assign(g.n, 0.0);
            g.y.assign(g.n, 0.0);
            g.growth.assign(g.n, 0);
            g.dist.assign(g.n, vector<int>(g.n, 0));
        } else if (tag == "rules") {
            cin >> g.decayType >> g.k;
            string rest;
            getline(cin, rest);
            istringstream ss(rest);
            g.speeds.clear();
            for (int v; ss >> v;) g.speeds.push_back(v);
            sort(g.speeds.begin(), g.speeds.end());
            g.speeds.erase(unique(g.speeds.begin(), g.speeds.end()), g.speeds.end());
        } else if (tag == "growth") {
            cin >> g.growthType >> g.capMult;
        } else if (tag == "planet") {
            int id = 0, gr = 0;
            double px = 0.0, py = 0.0;
            cin >> id >> px >> py >> gr;
            if (0 <= id && id < g.n) {
                g.x[id] = px;
                g.y[id] = py;
                g.growth[id] = gr;
            }
        } else if (tag == "dist") {
            int id = 0;
            cin >> id;
            for (int j = 0; j < g.n; j++) {
                int d = 0;
                cin >> d;
                if (0 <= id && id < g.n) g.dist[id][j] = d;
            }
        } else if (tag == "end") {
            if (g.speeds.empty()) g.speeds = {1, 2, 3};
            return true;
        }
    }
    return false;
}

static bool readTurn(const Game& g, State& s) {
    s.turn = 0;
    s.owner.assign(g.n, 0);
    s.ships.assign(g.n, 0);
    s.fleets.clear();
    string tag;
    while (cin >> tag) {
        if (tag == "turn") {
            cin >> s.turn;
        } else if (tag == "p") {
            int id = 0, o = 0, sh = 0;
            cin >> id >> o >> sh;
            if (0 <= id && id < g.n) {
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

static inline int flightTurns(int speed, int dist) {
    return max(1, (dist + speed - 1) / speed);
}

static inline int arriveShips(const Game& g, int sent, int speed, int dist) {
    if (sent <= 0) return 0;
    long long x = 1LL * speed * dist;
    if (g.decayType == "linear") {
        long long keep = max(0LL, 1000LL - 1LL * g.k * x);
        return (int)((1LL * sent * keep) / 1000LL);
    }
    double factor = pow(1.0 - g.k / 1000.0, (double)x);
    if (factor <= 0.0) return 0;
    return (int)(sent * factor + 1e-9);
}

static inline int growShips(const Game& g, int ships, int gr) {
    if (gr <= 0) return 0;
    if (g.growthType == "linear") return gr;
    long long cap = 1LL * g.capMult * gr;
    if (cap <= 0 || ships >= cap) return 0;
    long long val = (4LL * gr * ships * (cap - ships)) / (cap * cap);
    return (int)max(1LL, val);
}

static inline int planetCap(const Game& g, int p) {
    if (g.growthType == "linear") return INF / 2;
    return g.capMult * g.growth[p];
}

static int minSentForArrive(const Game& g, int need, int speed, int dist) {
    if (need <= 0) return 0;
    if (arriveShips(g, 1000000, speed, dist) == 0) return INF;
    long long x = 1LL * speed * dist;
    int est = need;
    if (g.decayType == "linear") {
        long long keep = max(0LL, 1000LL - 1LL * g.k * x);
        if (keep <= 0) return INF;
        est = (int)((1000LL * need + keep - 1) / keep);
    } else {
        double factor = pow(1.0 - g.k / 1000.0, (double)x);
        if (factor <= 1e-9) return INF;
        est = max(1, (int)ceil((need - 1e-9) / factor));
    }
    est = max(1, est);
    while (est > 1 && arriveShips(g, est - 1, speed, dist) >= need) est--;
    while (arriveShips(g, est, speed, dist) < need) est++;
    return est;
}

static int tightenSent(const Game& g, int sent, int speed, int dist) {
    if (sent <= 1) return sent;
    int arr = arriveShips(g, sent, speed, dist);
    if (arr <= 0) return 0;
    while (sent > 1 && arriveShips(g, sent - 1, speed, dist) == arr) sent--;
    return sent;
}

struct ArrEvent {
    int owner;
    int arrive;
    int step;
};

struct Timeline {
    vector<int> owner;
    vector<int> ships;
    int totalMyGrowth = 0;
    vector<int> enemyGrowth;
};

static Timeline simulatePlanet(
    const Game& g,
    int p,
    int initOwner,
    int initShips,
    const vector<ArrEvent>& baseEvents,
    const vector<ArrEvent>* extraEvents,
    int H
) {
    Timeline tl;
    tl.owner.resize(H + 1);
    tl.ships.resize(H + 1);
    tl.enemyGrowth.assign(g.players + 1, 0);
    tl.owner[0] = initOwner;
    tl.ships[0] = initShips;

    int gr = g.growth[p];
    int P = g.players;
    int forces[8];

    for (int t = 1; t <= H; t++) {
        int o = tl.owner[t - 1];
        int sh = tl.ships[t - 1];
        if (o != 0) {
            int add = growShips(g, sh, gr);
            sh += add;
            if (o == 1) tl.totalMyGrowth += add;
            else if (o <= P) tl.enemyGrowth[o] += add;
        }

        bool anyArrival = false;
        for (const auto& ev : baseEvents) {
            if (ev.step == t) { anyArrival = true; break; }
        }
        if (!anyArrival && extraEvents) {
            for (const auto& ev : *extraEvents) {
                if (ev.step == t) { anyArrival = true; break; }
            }
        }

        if (anyArrival) {
            for (int q = 0; q <= P; q++) forces[q] = 0;
            forces[o] += sh;
            for (const auto& ev : baseEvents) {
                if (ev.step == t && ev.arrive > 0) forces[ev.owner] += ev.arrive;
            }
            if (extraEvents) {
                for (const auto& ev : *extraEvents) {
                    if (ev.step == t && ev.arrive > 0) forces[ev.owner] += ev.arrive;
                }
            }
            int top = -1, second = 0, cntTop = 0, uniqueWinner = 0;
            for (int q = 0; q <= P; q++) {
                if (forces[q] > top) {
                    second = max(0, top);
                    top = forces[q];
                    cntTop = 1;
                    uniqueWinner = q;
                } else if (forces[q] == top) {
                    second = top;
                    cntTop++;
                } else if (forces[q] > second) {
                    second = forces[q];
                }
            }
            if (cntTop == 1) {
                o = uniqueWinner;
                sh = top - second;
            } else if (forces[o] == top) {
                sh = 0;
            } else {
                int nonMe = 0;
                for (int q = 2; q <= P; q++) {
                    if (forces[q] == top) { nonMe = q; break; }
                }
                o = (nonMe != 0) ? nonMe : 0;
                sh = 0;
            }
        }
        tl.owner[t] = o;
        tl.ships[t] = sh;
    }
    return tl;
}

class Planner {
public:
    const Game& g;
    const State& s;
    int remSteps;
    int Hsim;
    int maxCandTau;
    int aliveEnemies;
    int sumEnemyShips = 0;
    bool dominatingMap = false;
    vector<bool> enemyAlive;
    vector<int> prod;
    vector<int> totShips;
    vector<int> planetCnt;

    vector<int> remShips;
    vector<vector<ArrEvent>> pEvents;
    vector<Timeline> curTl;
    vector<int> keepInFlight;
    vector<int> unseenReserve;
    vector<int> primaryThreatOwner;
    vector<Order> orders;

    Planner(const Game& game, const State& state) : g(game), s(state) {
        remSteps = max(1, g.maxTurns - s.turn + 1);
        Hsim = min(54, remSteps);

        prod.assign(g.players + 1, 0);
        totShips.assign(g.players + 1, 0);
        planetCnt.assign(g.players + 1, 0);
        enemyAlive.assign(g.players + 1, false);

        for (int i = 0; i < g.n; i++) {
            int o = s.owner[i];
            if (o >= 1 && o <= g.players) {
                prod[o] += g.growth[i];
                totShips[o] += s.ships[i];
                planetCnt[o]++;
                if (o >= 2) enemyAlive[o] = true;
            }
        }
        for (const auto& f : s.fleets) {
            if (f.owner >= 1 && f.owner <= g.players) {
                totShips[f.owner] += f.arrive;
                if (f.owner >= 2) enemyAlive[f.owner] = true;
            }
        }
        aliveEnemies = 0;
        sumEnemyShips = 0;
        for (int q = 2; q <= g.players; q++) {
            if (enemyAlive[q]) {
                aliveEnemies++;
                sumEnemyShips += totShips[q];
            }
        }
        aliveEnemies = max(1, aliveEnemies);
        dominatingMap = (totShips[1] > (int)(1.65 * max(1, sumEnemyShips)) + 55);

        // In 1v1 (or domination clean-up), allow long-range strikes up to 40 turns;
        // In active 3p/4p FFA, keep strike horizon compact (22 turns) so fleets stay close to defend/snowball!
        if (aliveEnemies == 1 || dominatingMap) {
            maxCandTau = min(40, Hsim);
        } else {
            maxCandTau = min(22, Hsim);
        }

        remShips = s.ships;
        pEvents.assign(g.n, {});
        for (const auto& f : s.fleets) {
            if (0 <= f.dst && f.dst < g.n && f.left >= 1 && f.left <= Hsim) {
                pEvents[f.dst].push_back({f.owner, f.arrive, f.left});
            }
        }

        curTl.resize(g.n);
        for (int i = 0; i < g.n; i++) {
            curTl[i] = simulatePlanet(g, i, s.owner[i], remShips[i], pEvents[i], nullptr, Hsim);
        }

        computeReserves();
    }

    bool holdsAllSteps(const Timeline& tl, int fromStep = 1) const {
        for (int t = fromStep; t <= Hsim; t++) {
            if (tl.owner[t] != 1) return false;
        }
        return true;
    }

    int maxEnemyProd() const {
        int mp = 0;
        for (int q = 2; q <= g.players; q++) mp = max(mp, prod[q]);
        return mp;
    }

    int maxEnemyShips() const {
        int ms = 0;
        for (int q = 2; q <= g.players; q++) ms = max(ms, totShips[q]);
        return ms;
    }

    int closestEnemyDist(int p) const {
        int best = INF;
        for (int e = 0; e < g.n; e++) {
            if (s.owner[e] >= 2 || curTl[e].owner[min(5, Hsim)] >= 2) {
                best = min(best, g.dist[p][e]);
            }
        }
        return best;
    }

    void updateSingleReserve(int p) {
        keepInFlight[p] = 0;
        unseenReserve[p] = 0;
        primaryThreatOwner[p] = 0;
        if (s.owner[p] != 1) return;

        if (holdsAllSteps(curTl[p], 1)) {
            int lo = 0, hi = remShips[p];
            while (lo < hi) {
                int mid = (lo + hi) / 2;
                Timeline test = simulatePlanet(g, p, 1, mid, pEvents[p], nullptr, Hsim);
                if (holdsAllSteps(test, 1)) hi = mid;
                else lo = mid + 1;
            }
            keepInFlight[p] = lo;
        }

        int maxSpd = g.speeds.back();
        int medSpd = g.speeds[g.speeds.size() / 2];
        double maxThreat = 0.0;
        int bestThreatQ = 0;

        for (int q = 2; q <= g.players; q++) {
            if (!enemyAlive[q]) continue;
            double qThreat = 0.0;
            int minT = INF;
            for (int e = 0; e < g.n; e++) {
                if (s.owner[e] != q) continue;
                int d = g.dist[e][p];
                int tFast = flightTurns(maxSpd, d);
                if (tFast > 4) continue;
                minT = min(minT, tFast);
                int tMed = flightTurns(medSpd, d);
                int useSpd = (tMed <= 4) ? medSpd : maxSpd;
                int useT = flightTurns(useSpd, d);
                int eSend = (int)(0.55 * s.ships[e]);
                int arr = arriveShips(g, eSend, useSpd, d);
                double w = (useT <= 2) ? 0.75 : (useT == 3 ? 0.50 : 0.28);
                qThreat += w * arr;
            }
            if (qThreat > 0.0 && minT < INF) {
                double netThreat = qThreat - g.growth[p] * max(0, minT - 1);
                if (netThreat > maxThreat) {
                    maxThreat = netThreat;
                    bestThreatQ = q;
                }
            }
        }

        if (maxThreat > 0.0) {
            int capLim = min(remShips[p], planetCap(g, p) / 2 + 3 * g.growth[p]);
            double endScale = (remSteps <= 18 && prod[1] <= maxEnemyProd()) ? 0.30 : (dominatingMap ? 0.65 : 1.0);
            unseenReserve[p] = max(0, min(capLim, (int)ceil(maxThreat * endScale)));
            primaryThreatOwner[p] = bestThreatQ;
        }
    }

    void computeReserves() {
        keepInFlight.assign(g.n, 0);
        unseenReserve.assign(g.n, 0);
        primaryThreatOwner.assign(g.n, 0);
        for (int p = 0; p < g.n; p++) updateSingleReserve(p);
    }

    double computeSrcCost(int src, int curSh, int sent) const {
        if (sent <= 0) return 0.0;
        int afterSh = curSh - sent;

        if (!holdsAllSteps(curTl[src], 1)) {
            Timeline stayTl = curTl[src];
            Timeline leaveTl = simulatePlanet(g, src, 1, afterSh, pEvents[src], nullptr, min(6, Hsim));
            int stepCheck = 1;
            for (int t = 1; t <= min(6, Hsim); t++) {
                if (stayTl.owner[t] != 1) { stepCheck = t; break; }
            }
            if (stayTl.owner[stepCheck] >= 2) {
                int dmgLost = max(0, leaveTl.ships[stepCheck] - stayTl.ships[stepCheck]);
                return (1.0 / aliveEnemies) * dmgLost + 0.05 * sent;
            }
            return 0.25 * sent;
        }

        if (g.growthType == "linear" || g.growth[src] <= 1) {
            int cap1 = planetCap(g, src);
            int above1 = max(0, curSh - max(afterSh, cap1));
            int normal1 = sent - above1;
            double base1 = (dominatingMap ? 0.35 : 0.68) * above1 + 1.0 * normal1;
            double endDisc = (remSteps <= 16) ? max(0.25, remSteps / 18.0) : 1.0;
            return base1 * endDisc;
        }

        int gr = g.growth[src];
        int cap = planetCap(g, src);
        int half = cap / 2;

        int aboveCap = max(0, curSh - max(afterSh, cap));
        int upperHalf = max(0, min(curSh, cap) - max(afterSh, half));
        int lowerHalf = max(0, min(curSh, half) - afterSh);

        double cost = 0.0;
        cost += (dominatingMap ? 0.38 : 0.74) * aboveCap;

        if (upperHalf > 0) {
            int s0 = min(curSh, cap);
            int s1 = max(afterSh, half);
            int g0 = 0, g1 = 0;
            int a = s0, b = s1;
            int w = min(3, remSteps);
            for (int t = 0; t < w; t++) {
                int da = growShips(g, a, gr);
                int db = growShips(g, b, gr);
                g0 += da; a += da;
                g1 += db; b += db;
            }
            int unlocked = max(0, g1 - g0);
            cost += max(0.60 * upperHalf, (double)upperHalf - 0.85 * unlocked);
        }

        if (lowerHalf > 0) {
            int s0 = min(curSh, half);
            int s1 = afterSh;
            int g0 = 0, g1 = 0;
            int a = s0, b = s1;
            int w = min(11, remSteps);
            for (int t = 0; t < w; t++) {
                int da = growShips(g, a, gr);
                int db = growShips(g, b, gr);
                g0 += da; a += da;
                g1 += db; b += db;
            }
            int lostGrowth = max(0, g0 - g1);
            cost += lowerHalf + 1.10 * lostGrowth;
        }

        if (remSteps <= 16) {
            cost *= max(0.25, remSteps / 18.0);
        }
        return cost;
    }

    double evalTargetTimeline(int dst, const Timeline& tl, int T) const {
        T = clamp(T, 1, Hsim);
        double enemyWeight = 1.0 / aliveEnemies;
        int gr = g.growth[dst];

        double shipVal = 0.0;
        int endO = tl.owner[T];
        int endSh = tl.ships[T];
        if (endO == 1) {
            shipVal += endSh;
        } else if (endO >= 2) {
            shipVal -= enemyWeight * endSh;
        }

        double tempoVal = 0.0;
        for (int t = 1; t <= T; t++) {
            double disc = 0.25 * (double)(T - t + 1) / T;
            if (tl.owner[t] == 1) tempoVal += disc * gr;
            else if (tl.owner[t] >= 2) tempoVal -= enemyWeight * disc * gr;
        }

        double prodWeight = dominatingMap ? 12.5 : 9.0;
        if (remSteps <= 35) {
            double endUrgency = 1.0 + 30.0 * pow(max(0.0, (36.0 - remSteps) / 35.0), 1.7);
            prodWeight = 9.0 * endUrgency;
            if (remSteps <= 20) shipVal *= max(0.15, remSteps / 22.0);
        }

        double termVal = 0.0;
        if (endO == 1) {
            termVal += prodWeight * gr;
        } else if (endO >= 2) {
            double qMult = enemyWeight;
            if (planetCnt[endO] <= 2 && totShips[endO] < totShips[1] * 0.80) {
                qMult *= 1.50;
            }
            if (remSteps <= 35 && abs(prod[endO] - prod[1]) <= 10) {
                qMult *= 1.25;
            }
            termVal -= qMult * prodWeight * gr;
        }

        return shipVal + tempoVal + termVal;
    }

    double neutralCrackRiskPenalty(int dst, int tau, const Timeline& afterTl) const {
        if (s.owner[dst] != 0) return 0.0;
        if (curTl[dst].owner[max(0, tau - 1)] != 0) return 0.0;
        int neutGuard = curTl[dst].ships[max(0, tau - 1)];
        if (neutGuard < 14) return 0.0;
        if (afterTl.owner[tau] != 1) return 0.0;

        int landMargin = afterTl.ships[tau];
        int medSpd = g.speeds[g.speeds.size() / 2];
        int maxSpd = g.speeds.back();

        int closestEn = INF;
        double maxEnCounter = 0.0;
        double sumEnCounter = 0.0;

        for (int q = 2; q <= g.players; q++) {
            if (!enemyAlive[q]) continue;
            double qPow = 0.0;
            for (int e = 0; e < g.n; e++) {
                if (s.owner[e] != q) continue;
                int d = g.dist[e][dst];
                closestEn = min(closestEn, d);
                int tMed = flightTurns(medSpd, d);
                int tFast = flightTurns(maxSpd, d);
                if (tFast <= tau + 5) {
                    int spd = (tMed <= tau + 5) ? medSpd : maxSpd;
                    qPow += arriveShips(g, (int)(0.55 * s.ships[e]), spd, d);
                }
            }
            maxEnCounter = max(maxEnCounter, qPow);
            sumEnCounter += qPow;
        }

        int closestMe = INF;
        for (int u = 0; u < g.n; u++) {
            if (s.owner[u] == 1) closestMe = min(closestMe, g.dist[u][dst]);
        }

        if (closestEn > closestMe + 5) return 0.0;

        double holdCap = landMargin + 3.0 * g.growth[dst];
        double threatRef = (aliveEnemies >= 2) ? (0.7 * maxEnCounter + 0.35 * sumEnCounter) : maxEnCounter;
        if (threatRef <= holdCap) return 0.0;

        double deficitRatio = min(1.5, (threatRef - holdCap) / max(10.0, threatRef));
        double ffaFactor = (aliveEnemies >= 2) ? (1.40 + 0.25 * (aliveEnemies - 1)) : 0.90;
        return neutGuard * deficitRatio * ffaFactor;
    }

    struct SrcContrib {
        int src;
        int speed;
        int sent;
        int arrive;
        int step;
    };

    struct ActionPlan {
        int dst = -1;
        int tau = 0;
        bool isDefense = false;
        double netScore = -1e18;
        double roiScore = -1e18;
        vector<SrcContrib> contribs;
    };

    int availForAction(int src, int dst, int tau, bool isUrgentDefense) const {
        int floorKeep = keepInFlight[src];
        if (!isUrgentDefense) {
            int res = unseenReserve[src];
            if (s.owner[dst] >= 2 && s.owner[dst] == primaryThreatOwner[src] && g.dist[src][dst] <= 9 && tau <= 3) {
                res = (int)(0.45 * res);
            }
            floorKeep = max(floorKeep, res);
        } else {
            floorKeep = max(keepInFlight[src], unseenReserve[src] / 2);
        }
        return max(0, remShips[src] - floorKeep);
    }

    ActionPlan buildPackage(int dst, int tau, int needArrive, bool isDefense) const {
        ActionPlan plan;
        plan.dst = dst;
        plan.tau = tau;
        plan.isDefense = isDefense;
        if (needArrive <= 0 || tau < 1 || tau > Hsim) return plan;

        struct Cand {
            int src;
            int speed;
            int step;
            int maxSent;
            int maxArr;
            double unitCostPerArr;
        };
        vector<Cand> cands;
        cands.reserve(g.n);

        bool neutralSafeBeforeTau = true;
        for (int t = 0; t < tau; t++) {
            if (curTl[dst].owner[t] != 0) { neutralSafeBeforeTau = false; break; }
        }
        int dstEnemyDist = closestEnemyDist(dst);
        bool overwhelmingArmy = dominatingMap || (totShips[1] > (int)(1.45 * maxEnemyShips()) + 60);
        int minKeepPct = dominatingMap ? 22 : ((isDefense || remSteps <= 24 || overwhelmingArmy) ? 35 : 50);

        for (int src = 0; src < g.n; src++) {
            if (src == dst || s.owner[src] != 1) continue;
            int avail = availForAction(src, dst, tau, isDefense);
            if (avail <= 0) continue;
            int d = g.dist[src][dst];

            int chosenSpd = -1, chosenStep = -1, chosenArr = 0;
            if (isDefense) {
                for (int sp : g.speeds) {
                    int st = flightTurns(sp, d);
                    if (st <= tau) {
                        int arr = arriveShips(g, avail, sp, d);
                        if (arr > 0 && arr * 100 >= avail * minKeepPct) {
                            chosenSpd = sp;
                            chosenStep = st;
                            chosenArr = arr;
                            break;
                        }
                    }
                }
            } else if (neutralSafeBeforeTau) {
                int earliestAllowed = (dstEnemyDist >= 16) ? max(1, tau - 1) : tau;
                for (int sp : g.speeds) {
                    int st = flightTurns(sp, d);
                    if (st >= earliestAllowed && st <= tau) {
                        int arr = arriveShips(g, avail, sp, d);
                        if (arr > 0 && arr * 100 >= avail * minKeepPct) {
                            chosenSpd = sp;
                            chosenStep = st;
                            chosenArr = arr;
                            break;
                        }
                    }
                }
            } else {
                int maxLead = (overwhelmingArmy || remShips[src] >= planetCap(g, src)) ? 3 : 2;
                double bestCandMetric = -1.0;
                for (int sp : g.speeds) {
                    int st = flightTurns(sp, d);
                    if (st <= tau && st >= max(1, tau - maxLead)) {
                        if (st < tau && curTl[dst].owner[st - 1] < 2) continue;
                        int arr = arriveShips(g, avail, sp, d);
                        if (arr <= 0 || arr * 100 < avail * minKeepPct) continue;
                        double syncPenalty = 0.09 * (tau - st);
                        double metric = (double)arr / avail - syncPenalty;
                        if (metric > bestCandMetric) {
                            bestCandMetric = metric;
                            chosenSpd = sp;
                            chosenStep = st;
                            chosenArr = arr;
                        }
                    }
                }
            }

            if (chosenSpd != -1 && chosenArr > 0) {
                int probeSent = min(avail, max(1, minSentForArrive(g, min(chosenArr, needArrive), chosenSpd, d)));
                int probeArr = max(1, arriveShips(g, probeSent, chosenSpd, d));
                if (!isDefense && probeArr * 100 < probeSent * minKeepPct) continue;
                double scCost = computeSrcCost(src, remShips[src], probeSent);
                double syncExtra = (!isDefense && !neutralSafeBeforeTau) ? (0.14 * (tau - chosenStep)) : 0.0;
                double unitCost = scCost / probeArr + syncExtra;
                cands.push_back({src, chosenSpd, chosenStep, avail, chosenArr, unitCost});
            }
        }

        int totalPossibleArr = 0;
        for (const auto& c : cands) totalPossibleArr += c.maxArr;
        if (totalPossibleArr < needArrive) return plan;

        sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
            return a.unitCostPerArr < b.unitCostPerArr;
        });

        int remNeed = needArrive;
        int earliestEarlyStep = tau;
        vector<ArrEvent> extraEvs;

        for (const auto& c : cands) {
            if (remNeed <= 0) break;
            int growthComp = 0;
            if (!isDefense && !neutralSafeBeforeTau && c.step < earliestEarlyStep) {
                growthComp = (earliestEarlyStep - c.step) * g.growth[dst];
            }
            int effNeed = remNeed + growthComp;
            int sent = 0;
            if (c.maxArr <= effNeed) {
                sent = c.maxSent;
            } else {
                sent = min(c.maxSent, minSentForArrive(g, effNeed, c.speed, g.dist[c.src][dst]));
            }
            sent = tightenSent(g, sent, c.speed, g.dist[c.src][dst]);
            int arr = arriveShips(g, sent, c.speed, g.dist[c.src][dst]);
            if (sent <= 0 || arr <= 0) continue;
            if (c.step < earliestEarlyStep) earliestEarlyStep = c.step;
            plan.contribs.push_back({c.src, c.speed, sent, arr, c.step});
            extraEvs.push_back({1, arr, c.step});
            remNeed = effNeed - arr;
        }
        if (plan.contribs.empty()) return plan;

        Timeline newDstTl = simulatePlanet(g, dst, s.owner[dst], remShips[dst], pEvents[dst], &extraEvs, Hsim);

        if (isDefense) {
            if (!holdsAllSteps(newDstTl, tau)) return plan;
        } else {
            if (newDstTl.owner[tau] != 1) return plan;
        }

        int evalH = (aliveEnemies == 1 || dominatingMap)
                        ? min(Hsim, max(min(22, remSteps), tau + 14))
                        : min(22, remSteps);
        double rawDstDelta = evalTargetTimeline(dst, newDstTl, evalH) - evalTargetTimeline(dst, curTl[dst], evalH);
        double delayDisc = (!isDefense && (aliveEnemies == 1 || dominatingMap) && tau > 6)
                               ? pow(0.986, tau - 6)
                               : 1.0;
        double dstDelta = (rawDstDelta > 0.0) ? (rawDstDelta * delayDisc) : rawDstDelta;

        double totalSrcCost = 0.0;
        for (const auto& sc : plan.contribs) {
            totalSrcCost += computeSrcCost(sc.src, remShips[sc.src], sc.sent);
        }

        double riskPen = neutralCrackRiskPenalty(dst, tau, newDstTl);
        double net = dstDelta - totalSrcCost - riskPen;
        plan.netScore = net;
        if (net > 0.0) {
            double denom = pow(max(5.0, totalSrcCost), 0.72);
            double defBoost = isDefense ? 1.25 : 1.0;
            plan.roiScore = (net / denom) * defBoost;
        }
        return plan;
    }

    int estimateEnemyReinforceBuffer(int dst, int defOwner, int tau) const {
        if (defOwner < 2 || tau <= 1) return max(1, g.growth[dst]);
        int reactTurns = tau - 1;

        if (aliveEnemies >= 2 && !dominatingMap) {
            int medSpd = g.speeds[g.speeds.size() / 2];
            int maxSpd = g.speeds.back();
            double adjHelp = 0.0;
            for (int e = 0; e < g.n; e++) {
                if (e == dst || s.owner[e] != defOwner) continue;
                int d = g.dist[e][dst];
                int tFast = flightTurns(maxSpd, d);
                if (tFast > reactTurns) continue;
                int spd = (flightTurns(medSpd, d) <= reactTurns) ? medSpd : maxSpd;
                adjHelp += arriveShips(g, (int)(0.30 * s.ships[e]), spd, d);
            }
            int baseBuf = max(3, g.growth[dst] + min(5, tau));
            int reinfBuf = min(28, (int)ceil(0.28 * adjHelp));
            return baseBuf + reinfBuf;
        }

        double adjHelp = 0.0;
        for (int e = 0; e < g.n; e++) {
            if (e == dst || s.owner[e] != defOwner) continue;
            int d = g.dist[e][dst];
            int bestSpd = -1;
            for (int sp : g.speeds) {
                if (flightTurns(sp, d) <= reactTurns) {
                    bestSpd = sp;
                    break;
                }
            }
            if (bestSpd == -1) continue;
            int sendEst = (int)(0.35 * s.ships[e]);
            if (reactTurns >= 5) {
                sendEst += (int)(0.28 * (reactTurns - 3) * g.growth[e]);
            }
            adjHelp += arriveShips(g, sendEst, bestSpd, d);
        }
        int baseBuf = max(3, g.growth[dst] + min(6, tau));
        int capHelp = max(8, (int)(0.58 * totShips[defOwner]));
        int reinfBuf = min(capHelp, (int)ceil(0.35 * adjHelp));
        return baseBuf + reinfBuf;
    }

    void commitPlan(const ActionPlan& plan) {
        for (const auto& sc : plan.contribs) {
            orders.push_back({sc.src, plan.dst, sc.sent, sc.speed});
            remShips[sc.src] -= sc.sent;
            pEvents[plan.dst].push_back({1, sc.arrive, sc.step});
            curTl[sc.src] = simulatePlanet(g, sc.src, s.owner[sc.src], remShips[sc.src], pEvents[sc.src], nullptr, Hsim);
            updateSingleReserve(sc.src);
        }
        curTl[plan.dst] = simulatePlanet(g, plan.dst, s.owner[plan.dst], remShips[plan.dst], pEvents[plan.dst], nullptr, Hsim);
        updateSingleReserve(plan.dst);
    }

    void runTacticalPhase() {
        for (int iter = 0; iter < 45; iter++) {
            ActionPlan best;
            best.roiScore = 0.10;

            for (int dst = 0; dst < g.n; dst++) {
                int firstOwned = -1, loseStep = -1;
                for (int t = 0; t <= Hsim; t++) {
                    if (curTl[dst].owner[t] == 1 && firstOwned == -1) firstOwned = t;
                    if (firstOwned != -1 && t > firstOwned && curTl[dst].owner[t] != 1) {
                        loseStep = t;
                        break;
                    }
                }
                if (loseStep != -1) {
                    int lo = 1, hi = 2500, needDef = -1;
                    while (lo <= hi) {
                        int mid = (lo + hi) / 2;
                        vector<ArrEvent> ev = {{1, mid, loseStep}};
                        Timeline test = simulatePlanet(g, dst, s.owner[dst], remShips[dst], pEvents[dst], &ev, Hsim);
                        if (holdsAllSteps(test, loseStep)) {
                            needDef = mid;
                            hi = mid - 1;
                        } else {
                            lo = mid + 1;
                        }
                    }
                    if (needDef != -1) {
                        ActionPlan defPlanCush = buildPackage(dst, loseStep, needDef + 2, true);
                        if (defPlanCush.netScore > 0.5 && defPlanCush.roiScore > best.roiScore) best = defPlanCush;
                        ActionPlan defPlan = buildPackage(dst, loseStep, needDef, true);
                        if (defPlan.netScore > 0.5 && defPlan.roiScore > best.roiScore) best = defPlan;
                    }
                }

                if (curTl[dst].owner[Hsim] == 1 && loseStep == -1) continue;

                vector<int> candTaus;
                for (int src = 0; src < g.n; src++) {
                    if (src == dst || s.owner[src] != 1 || remShips[src] <= keepInFlight[src]) continue;
                    int d = g.dist[src][dst];
                    for (int sp : g.speeds) {
                        int st = flightTurns(sp, d);
                        if (st <= maxCandTau) candTaus.push_back(st);
                    }
                }
                for (const auto& ev : pEvents[dst]) {
                    if (ev.step + 1 <= maxCandTau) candTaus.push_back(ev.step + 1);
                }
                sort(candTaus.begin(), candTaus.end());
                candTaus.erase(unique(candTaus.begin(), candTaus.end()), candTaus.end());

                for (int tau : candTaus) {
                    if (curTl[dst].owner[tau] == 1 && holdsAllSteps(curTl[dst], tau)) continue;

                    int prevO = curTl[dst].owner[tau - 1];
                    int prevSh = curTl[dst].ships[tau - 1];
                    if (prevO != 0) prevSh += growShips(g, prevSh, g.growth[dst]);

                    int forces[8] = {0};
                    forces[prevO] += prevSh;
                    for (const auto& ev : pEvents[dst]) {
                        if (ev.step == tau) forces[ev.owner] += ev.arrive;
                    }
                    int maxOpp = 0;
                    int topOppOwner = prevO;
                    for (int q = 0; q <= g.players; q++) {
                        if (q != 1 && forces[q] > maxOpp) {
                            maxOpp = forces[q];
                            topOppOwner = q;
                        }
                    }

                    int margin = 1;
                    if (topOppOwner >= 2) {
                        margin = estimateEnemyReinforceBuffer(dst, topOppOwner, tau);
                    }
                    int minWin = max(1, maxOpp - forces[1] + margin);

                    int holdWin = minWin;
                    if (!pEvents[dst].empty()) {
                        vector<ArrEvent> ev0 = {{1, minWin, tau}};
                        Timeline t0 = simulatePlanet(g, dst, s.owner[dst], remShips[dst], pEvents[dst], &ev0, Hsim);
                        if (!holdsAllSteps(t0, tau)) {
                            int lo = minWin + 1, hi = minWin + 1500, found = -1;
                            while (lo <= hi) {
                                int mid = (lo + hi) / 2;
                                vector<ArrEvent> evM = {{1, mid, tau}};
                                Timeline tM = simulatePlanet(g, dst, s.owner[dst], remShips[dst], pEvents[dst], &evM, Hsim);
                                if (holdsAllSteps(tM, tau)) { found = mid; hi = mid - 1; }
                                else lo = mid + 1;
                            }
                            if (found != -1) holdWin = found;
                        }
                    }

                    ActionPlan p1 = buildPackage(dst, tau, holdWin, false);
                    if (p1.netScore > 1.0 && p1.roiScore > best.roiScore) best = p1;

                    if (topOppOwner >= 2 && (remSteps <= 14 || tau == 1)) {
                        int tightNeed = max(1, maxOpp - forces[1] + 2);
                        if (tightNeed < holdWin) {
                            ActionPlan pTight = buildPackage(dst, tau, tightNeed, false);
                            if (pTight.netScore > 1.0 && pTight.roiScore > best.roiScore) best = pTight;
                        }
                    }

                    if (s.owner[dst] == 0 && curTl[dst].ships[max(0, tau - 1)] >= 18 && g.growth[dst] >= 3) {
                        int fortMargin = min(planetCap(g, dst) / 2, 6 * g.growth[dst]);
                        ActionPlan p2 = buildPackage(dst, tau, holdWin + fortMargin, false);
                        if (p2.netScore > 1.0 && p2.roiScore > best.roiScore) best = p2;
                    }
                }
            }

            if (best.dst == -1) break;
            commitPlan(best);
        }
    }

    void runLogisticsPhase() {
        int minSpd = g.speeds.front();

        vector<int> enemyDist(g.n, INF);
        bool hasEnemy = false;
        for (int i = 0; i < g.n; i++) {
            if (s.owner[i] >= 2 || curTl[i].owner[min(8, Hsim)] >= 2) {
                enemyDist[i] = 0;
                hasEnemy = true;
            }
        }
        if (!hasEnemy) {
            for (int i = 0; i < g.n; i++) {
                if (s.owner[i] != 1) { enemyDist[i] = 0; hasEnemy = true; }
            }
        }
        if (!hasEnemy) return;

        for (int i = 0; i < g.n; i++) {
            if (s.owner[i] == 1) {
                for (int e = 0; e < g.n; e++) {
                    if (enemyDist[e] == 0) {
                        enemyDist[i] = min(enemyDist[i], g.dist[i][e]);
                    }
                }
            }
        }

        vector<bool> vis(g.n, false);
        for (int it = 0; it < g.n; it++) {
            int u = -1;
            for (int i = 0; i < g.n; i++) {
                if (!vis[i] && (u == -1 || enemyDist[i] < enemyDist[u])) u = i;
            }
            if (u == -1 || enemyDist[u] == INF) break;
            vis[u] = true;
            for (int v = 0; v < g.n; v++) {
                if (s.owner[v] != 1) continue;
                int d = g.dist[u][v];
                if (arriveShips(g, 100, minSpd, d) <= 35) continue;
                int nd = enemyDist[u] + d + 1;
                if (nd < enemyDist[v]) enemyDist[v] = nd;
            }
        }

        int minFriendlyEnemyDist = INF;
        for (int i = 0; i < g.n; i++) {
            if (s.owner[i] == 1 && holdsAllSteps(curTl[i], 1)) {
                minFriendlyEnemyDist = min(minFriendlyEnemyDist, enemyDist[i]);
            }
        }

        for (int dst = 0; dst < g.n; dst++) {
            if (s.owner[dst] != 1 || g.growth[dst] < 2 || !holdsAllSteps(curTl[dst], 1)) continue;
            int halfDst = planetCap(g, dst) / 2;
            int projDst = curTl[dst].ships[min(6, Hsim)];
            if (projDst >= halfDst - g.growth[dst]) continue;

            for (int src = 0; src < g.n; src++) {
                if (src == dst || s.owner[src] != 1 || !holdsAllSteps(curTl[src], 1)) continue;
                int d = g.dist[src][dst];
                if (d > 12) continue;
                int floorSrc = max(keepInFlight[src], unseenReserve[src]);
                int halfSrc = (g.growth[src] >= 2) ? (planetCap(g, src) / 2) : 0;
                int surplus = remShips[src] - max(floorSrc, halfSrc);
                if (surplus <= 2) continue;

                int wantArr = halfDst - projDst;
                int sent = min(surplus, minSentForArrive(g, wantArr, minSpd, d));
                sent = tightenSent(g, sent, minSpd, d);
                int arr = arriveShips(g, sent, minSpd, d);
                if (sent <= 0 || arr <= 0) continue;
                if (arr * 100 < sent * 82 && enemyDist[dst] > enemyDist[src]) continue;

                int st = flightTurns(minSpd, d);
                if (st >= remSteps) continue;
                orders.push_back({src, dst, sent, minSpd});
                remShips[src] -= sent;
                if (st <= Hsim) {
                    pEvents[dst].push_back({1, arr, st});
                    curTl[dst] = simulatePlanet(g, dst, 1, remShips[dst], pEvents[dst], nullptr, Hsim);
                }
                projDst = curTl[dst].ships[min(6, Hsim)];
                if (projDst >= halfDst - g.growth[dst]) break;
            }
        }

        for (int src = 0; src < g.n; src++) {
            if (s.owner[src] != 1 || !holdsAllSteps(curTl[src], 1)) continue;
            int capSrc = planetCap(g, src);
            bool isCapped = (remShips[src] >= capSrc - 1);
            int frontBand = (aliveEnemies >= 2) ? 3 : 2;
            if (!isCapped && enemyDist[src] <= minFriendlyEnemyDist + frontBand) continue;

            int floorSrc = max(keepInFlight[src], unseenReserve[src]);
            int avail = remShips[src] - floorSrc;
            if (avail <= 0) continue;

            int bestHub = -1;
            double bestHubScore = -1e18;
            int minStepGain = isCapped ? 0 : ((aliveEnemies >= 2) ? 2 : 1);
            for (int dst = 0; dst < g.n; dst++) {
                if (dst == src || s.owner[dst] != 1 || !holdsAllSteps(curTl[dst], 1)) continue;
                if (enemyDist[dst] + minStepGain > enemyDist[src]) continue;
                if (isCapped && enemyDist[dst] == enemyDist[src] && remShips[dst] >= planetCap(g, dst) - 2) continue;

                int d = g.dist[src][dst];
                int st = flightTurns(minSpd, d);
                if (st >= remSteps) continue;
                int testArr = arriveShips(g, 100, minSpd, d);
                if (testArr <= 42) continue;
                double progress = max(0.5, (double)(enemyDist[src] - enemyDist[dst]));
                double keepFrac = testArr / 100.0;
                double sc = progress * keepFrac * keepFrac * keepFrac - 0.12 * d;
                if (sc > bestHubScore) {
                    bestHubScore = sc;
                    bestHub = dst;
                }
            }
            if (bestHub == -1) continue;

            int d = g.dist[src][bestHub];
            int st = flightTurns(minSpd, d);
            int gr = g.growth[src];
            int halfCap = (gr >= 2) ? (capSrc / 2) : 0;

            int targetKeep = max(floorSrc, halfCap);
            if (remSteps <= 26 && flightTurns(minSpd, enemyDist[src]) >= remSteps - 8) {
                targetKeep = floorSrc;
            }

            int excess = remShips[src] - targetKeep;
            if (excess <= 0) continue;

            bool shouldSend = false;
            if (gr >= 2 && targetKeep == halfCap && remShips[src] > halfCap) {
                int arrNow = arriveShips(g, excess, minSpd, d);
                int arrNext = arriveShips(g, gr, minSpd, d);
                int growToday = growShips(g, remShips[src], gr);
                int arrWait = arriveShips(g, excess + growToday, minSpd, d);
                if (arrNow >= 1 && (arrNow + arrNext >= arrWait || remShips[src] >= capSrc)) {
                    shouldSend = true;
                }
            } else if (gr <= 1 || targetKeep < halfCap) {
                int arr = arriveShips(g, excess, minSpd, d);
                if (arr >= 1 && (excess >= 6 || isCapped || remSteps <= 26)) {
                    shouldSend = true;
                }
            }

            if (shouldSend) {
                int sent = tightenSent(g, excess, minSpd, d);
                int arr = arriveShips(g, sent, minSpd, d);
                if (sent > 0 && arr > 0 && remShips[src] - sent >= floorSrc) {
                    orders.push_back({src, bestHub, sent, minSpd});
                    remShips[src] -= sent;
                    if (st <= Hsim) pEvents[bestHub].push_back({1, arr, st});
                }
            }
        }
    }

    void runLifeboatCheck() {
        bool anySurvivingPlanet = false;
        for (int i = 0; i < g.n; i++) {
            if (curTl[i].owner[1] == 1) { anySurvivingPlanet = true; break; }
        }
        if (anySurvivingPlanet) return;

        bool anySurvivingFleet = false;
        for (const auto& f : s.fleets) {
            if (f.owner == 1 && f.left >= 2) { anySurvivingFleet = true; break; }
        }
        for (const auto& o : orders) {
            if (flightTurns(o.speed, g.dist[o.src][o.dst]) >= 2) { anySurvivingFleet = true; break; }
        }
        if (anySurvivingFleet) return;

        int bestSrc = -1, bestDst = -1, bestTurns = -1;
        int minSpd = g.speeds.front();
        for (int src = 0; src < g.n; src++) {
            if (s.owner[src] != 1 || remShips[src] < 1) continue;
            for (int dst = 0; dst < g.n; dst++) {
                if (dst == src) continue;
                int t = flightTurns(minSpd, g.dist[src][dst]);
                if (t > bestTurns) {
                    bestTurns = t;
                    bestSrc = src;
                    bestDst = dst;
                }
            }
        }
        if (bestSrc != -1 && bestTurns >= 2) {
            orders.push_back({bestSrc, bestDst, 1, minSpd});
            remShips[bestSrc] -= 1;
        }
    }

    vector<Order> solve() {
        runTacticalPhase();
        runLogisticsPhase();
        runLifeboatCheck();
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
        for (const Order& o : orders) {
            cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        }
        cout << "go" << endl;
    }
    return 0;
}
