// 星球争夺 bot：逐星时间线模拟 + 按回本时间贪心选目标。
// 只用标准库，单线程，行为确定（不用时钟、不用随机数）。
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace std;

static const int HM = 76;   // 时间线最长回合数 + 余量
static const int MAXP = 6;  // 主人编号上限（0 中立，1 自己，2.. 对手）

struct Fleet { int owner, src, dst, sent, arr, speed, left; };
struct Ex { int t, o, a; };            // 假想/计划中的到达：回合、主人、兵力
struct TL { int o[HM]; int s[HM]; };   // 一颗星的未来：每回合结算后的主人和驻军
struct Order { int src, dst, ships, speed; };

static int NP = 2, N = 0, MAXT = 300;
static long long SEED = 0;
static bool linDecay = true;
static int KK = 15;
static vector<int> speeds;
static int minSpeed = 1;
static bool logistic = true;
static int capC = 20;
static vector<int> G;
static vector<vector<int>> D;
static int turnNo = 0;
static vector<int> own, sh;
static vector<Fleet> fleets;
static int H = 1, Hbase = 60;
static vector<array<array<int, MAXP>, HM>> arrv;
static vector<array<char, HM>> hasArr;
static vector<int> econKeep, availv;
static long long simCount = 0;

// ---- 可调参数（自测时可以用命令行覆盖，正式提交用这里的默认值）
static double P_ENEMY_MULT = 2.0;   // 抢对手的星：价值倍数
static double P_SNIPE_FRAC = 2.0;// 有争议的中立星：假想对手派多少比例来偷
static double P_DEF_MARGIN = 0.15;  // 打对手的星：额外多带的比例
static double P_SUPPORT = 0.3;      // 打对手的星：把附近敌星驻军的多少算作增援
static double P_PAYMAX = 0.8;       // 回本时间不超过剩余回合的这个比例
static int P_ENDGAME = 30;          // 最后多少回合进入收官
static double P_THREAT = -1;  /* <0：按人数自动，两人 1.3，多人 1.0 */     // 留守时假想敌方单星全力来袭的比例
static int P_FRONT = 1;             // 是否往前线运兵
static long long P_BUDGET = 7000;  // 每回合模拟次数预算
static int P_EHYP = 1;             // 打对手的星：是否要求占下后顶得住附近敌星的反扑
static double P_EHFRAC = 2.5;    // 反扑按敌星驻军的多少比例算
static double P_KILLW = 1.0;        // 打对手的星：被我消灭的守军算多少成本（1 全算）
static int P_EVAC = 0;              // 守不住的星是否撤兵
static int P_LIFE = 1;              // 是否放保命船
static double P_BONUS = 1.0;        // 占领时顺手多带的兵：新星增长底数的倍数
static double P_FEED = 0.0;        // 给新星补兵补到增长底数的几倍（0 不补）
static int P_FEEDD = 12;            // 补兵的最远距离
static int P_PIN = 1;               // 中立星占完后是否把高产星钉在半个上限
static double P_TM = -1;            // 打对手的星：每飞一回合多带几个兵（飞得越久局面越可能变）。<0：两人 0，多人 1.0
static int P_PINT = 1000000;       // 到这个回合以后，即使还有中立星也钉（默认不启用）
static int P_PING = 4;             // 产量至少多少的星才钉
static double P_GW = 3.0;          // 选集结点时每点产量折算多少距离
static double P_KEEPF = 1.0;      // 增长底数的倍数
static int P_MAXSP = 99;            // 进攻/扩张最多考虑几档速度（防守不限）
static int P_EGFAST = 0;          // 收官是否优先用快档、拖到最后才出发

static inline int arriveF(long long sent, int speed, int dist) {
    long long x = (long long)speed * dist;
    if (linDecay) {
        long long keep = max(0LL, 1000 - (long long)KK * x);
        return (int)(sent * keep / 1000);
    }
    return (int)(sent * pow(1 - KK / 1000.0, (double)x) + 1e-9);
}
static inline int flightT(int speed, int dist) { return max(1, (dist + speed - 1) / speed); }
static inline int growFn(int s, int g) {
    if (!logistic) return g;
    long long cap = (long long)capC * g;
    if (s >= cap) return 0;
    long long v = 4LL * g * s * (cap - s) / (cap * cap);
    return (int)max(1LL, v);
}

static bool readInit() {
    string tag;
    while (cin >> tag) {
        if (tag == "init") {
            cin >> NP >> N >> MAXT >> SEED;
            G.assign(N, 0);
            D.assign(N, vector<int>(N, 1));
        } else if (tag == "rules") {
            string dec;
            cin >> dec >> KK;
            linDecay = (dec != "exp");
            string rest;
            getline(cin, rest);
            istringstream ss(rest);
            speeds.clear();
            for (int v; ss >> v;) speeds.push_back(v);
        } else if (tag == "growth") {
            string gt;
            cin >> gt >> capC;
            logistic = (gt == "logistic");
        } else if (tag == "planet") {
            int id, gr;
            double x, y;
            cin >> id >> x >> y >> gr;
            if (id >= 0 && id < N) G[id] = gr;
        } else if (tag == "dist") {
            int id;
            cin >> id;
            for (int j = 0; j < N; j++) {
                int d;
                cin >> d;
                if (id >= 0 && id < N) D[id][j] = d;
            }
        } else if (tag == "end") {
            return true;
        }
    }
    return false;
}

static bool readTurn() {
    fleets.clear();
    own.assign(N, 0);
    sh.assign(N, 0);
    string tag;
    while (cin >> tag) {
        if (tag == "turn") {
            cin >> turnNo;
        } else if (tag == "p") {
            int id, o, s;
            cin >> id >> o >> s;
            if (id >= 0 && id < N) {
                own[id] = min(max(o, 0), MAXP - 1);
                sh[id] = max(s, 0);
            }
        } else if (tag == "f") {
            Fleet f;
            cin >> f.owner >> f.src >> f.dst >> f.sent >> f.arr >> f.speed >> f.left;
            f.owner = min(max(f.owner, 0), MAXP - 1);
            if (f.dst >= 0 && f.dst < N) fleets.push_back(f);
        } else if (tag == "go") {
            return true;
        }
    }
    return false;
}

// 模拟星球 p 的未来 H 回合。removeNow：本回合先派走多少；ex：额外的到达。
static void sim(int p, int removeNow, const Ex* ex, int nex, TL& tl) {
    simCount++;
    int o = own[p], s = sh[p] - removeNow;
    if (s < 0) s = 0;
    tl.o[0] = o;
    tl.s[0] = s;
    const int g = G[p];
    const auto& ar = arrv[p];
    const auto& ha = hasArr[p];
    for (int t = 1; t <= H; t++) {
        if (o != 0) s += growFn(s, g);
        bool any = ha[t];
        bool anyEx = false;
        for (int i = 0; i < nex; i++)
            if (ex[i].t == t) anyEx = true;
        if (any || anyEx) {
            int f[MAXP];
            if (any)
                for (int q = 0; q < MAXP; q++) f[q] = ar[t][q];
            else
                for (int q = 0; q < MAXP; q++) f[q] = 0;
            for (int i = 0; i < nex; i++)
                if (ex[i].t == t) f[ex[i].o] += ex[i].a;
            f[o] += s;
            int top = -1, topq = -1, ties = 0;
            for (int q = 0; q < MAXP; q++) {
                if (f[q] > top) { top = f[q]; topq = q; ties = 1; }
                else if (f[q] == top) ties++;
            }
            if (ties == 1) {
                int sec = 0;
                for (int q = 0; q < MAXP; q++)
                    if (q != topq && f[q] > sec) sec = f[q];
                o = topq;
                s = top - sec;
            } else {
                if (f[o] != top) {
                    // 进攻方并列，抽签：按最坏情况，不算给自己
                    int pick = -1;
                    for (int q = 0; q < MAXP; q++)
                        if (f[q] == top && q != 1) { pick = q; break; }
                    if (pick < 0) pick = 1;
                    o = pick;
                }
                s = 0;
            }
        }
        tl.o[t] = o;
        tl.s[t] = s;
    }
}

static bool holdsAlways(int p, int removeNow, const Ex* ex, int nex) {
    TL tl;
    sim(p, removeNow, ex, nex, tl);
    for (int t = 1; t <= H; t++)
        if (tl.o[t] != 1) return false;
    return true;
}

struct Plan {
    bool valid = false;
    double score = -1e18;
    int n = 0;
    int src[8], amt[8], spd[8], tf[8], arr[8];
    bool launch[8] = {true, true, true, true, true, true, true, true};
};

static double suppByOwner[MAXP];

static bool feasible(int T, const Ex* mine, int nm, const TL& base, const vector<Ex>& hyp, TL& out) {
    Ex ex[12];
    int n = 0, tlast = 0;
    for (int i = 0; i < nm; i++) {
        ex[n++] = mine[i];
        tlast = max(tlast, mine[i].t);
    }
    int ob = base.o[tlast - 1];
    if (ob >= 2) {
        int extra = (int)(base.s[tlast - 1] * P_DEF_MARGIN + 2 + suppByOwner[ob] + P_TM * tlast);
        ex[n++] = {tlast, ob, extra};
    }
    sim(T, 0, ex, n, out);
    for (int t = tlast; t <= H; t++)
        if (out.o[t] != 1) return false;
    if (!hyp.empty() && (ob == 0 || (P_EHYP && ob >= 2))) {
        TL t2;
        for (const Ex& h : hyp) {
            int th = max(h.t, tlast + 1);
            if (th > H) continue;
            ex[n] = {th, h.o, h.a};
            sim(T, 0, ex, n + 1, t2);
            if (t2.o[H] != 1) return false;
        }
    }
    return true;
}

static double prodEff(int g) {
    if (!logistic) return g;
    if (g <= 0) return 0;
    if (g <= 2) return 1;
    return g - 1;
}

static bool computePlan(int T, Plan& best, bool endgame) {
    best.valid = false;
    best.score = -1e18;
    TL base;
    sim(T, 0, nullptr, 0, base);
    bool defense = false;
    if (own[T] == 1) {
        bool lost = false;
        for (int t = 1; t <= H; t++)
            if (base.o[t] != 1) { lost = true; break; }
        if (!lost) return false;
        defense = true;
    } else {
        if (base.o[H] == 1) return false;
    }
    vector<pair<int, int>> srcs;
    for (int p = 0; p < N; p++)
        if (own[p] == 1 && p != T && availv[p] > 0) srcs.push_back({D[p][T], p});
    if (srcs.empty()) return false;
    sort(srcs.begin(), srcs.end());
    for (int q = 0; q < MAXP; q++) suppByOwner[q] = 0;
    for (int e = 0; e < N; e++)
        if (own[e] >= 2 && e != T && D[e][T] <= 8) suppByOwner[own[e]] += sh[e] * P_SUPPORT;
    vector<Ex> hyp;
    if (own[T] == 0 || (P_EHYP && own[T] >= 2)) {
        int dM = srcs[0].first;
        double fr = own[T] == 0 ? P_SNIPE_FRAC : P_EHFRAC;
        for (int e = 0; e < N; e++)
            if (own[e] >= 2 && e != T && D[e][T] <= dM) {
                int a = arriveF((long long)(sh[e] * fr), minSpeed, D[e][T]);
                int t = flightT(minSpeed, D[e][T]);
                if (a > 0) hyp.push_back({t, own[e], a});
            }
        sort(hyp.begin(), hyp.end(), [](const Ex& a, const Ex& b) { return a.a > b.a; });
        if (hyp.size() > 2) hyp.resize(2);
    }
    double g = G[T];
    if (endgame && !defense) {
        // 收官：所有舰队卡在最后一回合到，对手来不及抢回去。
        // 每个出发星用“还赶得上的最慢速度”，只有再拖一回合就赶不上的才真的出发，其余先预留。
        if (g <= 0) return false;
        struct S { int x, p, s, tf; };
        int nsp = (int)speeds.size();
        Ex mine[8];
        int nm = 0;
        Plan pl;
        bool ok = false;
        TL out;
        // 档位从快到慢试：能用更快的速度打下来，就拖到更晚才出发，对手越来不及增援。
        for (int tier = (P_EGFAST ? nsp - 1 : 0); tier >= 0 && !ok; tier--) {
            vector<S> ss;
            for (auto& pr : srcs) {
                int p = pr.second, d = pr.first;
                for (int si = tier; si < nsp; si++) {
                    int tf = flightT(speeds[si], d);
                    if (tf <= H) { ss.push_back({speeds[si] * d, p, speeds[si], tf}); break; }
                }
            }
            sort(ss.begin(), ss.end(), [](const S& a, const S& b) { return a.x != b.x ? a.x < b.x : a.p < b.p; });
            nm = 0;
            pl = Plan();
            for (const S& c : ss) {
                if (nm >= 6) break;
                int a = arriveF(availv[c.p], c.s, D[c.p][T]);
                if (a <= 0) continue;
                mine[nm] = {H, 1, a};
                pl.src[nm] = c.p; pl.amt[nm] = availv[c.p]; pl.spd[nm] = c.s; pl.tf[nm] = c.tf; pl.arr[nm] = a;
                pl.launch[nm] = (c.tf == H);
                nm++;
                if (feasible(T, mine, nm, base, hyp, out)) { ok = true; break; }
            }
        }
        if (!ok) return false;
        int li = nm - 1;
        int p = pl.src[li], d = D[p][T], s = pl.spd[li];
        int lo = 1, hi = availv[p];
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            mine[li].a = arriveF(mid, s, d);
            if (mine[li].a > 0 && feasible(T, mine, nm, base, hyp, out)) hi = mid;
            else lo = mid + 1;
        }
        pl.amt[li] = lo;
        pl.arr[li] = arriveF(lo, s, d);
        pl.n = nm;
        double sent = 0;
        for (int i = 0; i < nm; i++) sent += pl.amt[i];
        int ob = base.o[H - 1];
        double mult = (ob >= 2) ? P_ENEMY_MULT : 1.0;
        pl.valid = true;
        pl.score = 1000.0 + mult * (g + 0.2) / (sent + 2.0);
        best = pl;
        return true;
    }
    for (size_t si = 0; si < speeds.size(); si++) {
        if (!defense && (int)si >= P_MAXSP) break;
        int s = speeds[si];
        Ex mine[8];
        int nm = 0;
        Plan pl;
        bool ok = false;
        TL out;
        for (auto& pr : srcs) {
            if (nm >= 5) break;
            int p = pr.second, d = pr.first;
            int tf = flightT(s, d);
            if (tf > H) break;
            int a = arriveF(availv[p], s, d);
            if (a <= 0) continue;
            mine[nm] = {tf, 1, a};
            pl.src[nm] = p; pl.amt[nm] = availv[p]; pl.spd[nm] = s; pl.tf[nm] = tf; pl.arr[nm] = a;
            nm++;
            if (feasible(T, mine, nm, base, hyp, out)) { ok = true; break; }
        }
        if (!ok) continue;
        int li = nm - 1;
        int p = pl.src[li], d = D[p][T];
        int lo = 1, hi = availv[p];
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            mine[li].a = arriveF(mid, s, d);
            if (mine[li].a > 0 && feasible(T, mine, nm, base, hyp, out)) hi = mid;
            else lo = mid + 1;
        }
        int x = lo;
        if (!defense && logistic && !endgame) x += min(availv[p] - x, (int)(econKeep[T] * P_BONUS));
        pl.amt[li] = x;
        pl.arr[li] = arriveF(x, s, d);
        mine[li].a = pl.arr[li];
        feasible(T, mine, nm, base, hyp, out);
        pl.n = nm;
        int tlast = 0;
        double sent = 0, arrived = 0;
        for (int i = 0; i < nm; i++) {
            tlast = max(tlast, pl.tf[i]);
            sent += pl.amt[i];
            arrived += pl.arr[i];
        }
        int ob = base.o[tlast - 1];
        double cost = defense ? (sent - arrived) : (sent - out.s[tlast]);
        if (!defense && ob >= 2 && P_KILLW < 1.0) {
            double attr = sent - arrived;
            cost = attr + (cost - attr) * P_KILLW;
        }
        if (cost < 1) cost = 1;
        double mult = (ob >= 2 || defense) ? P_ENEMY_MULT : 1.0;
        double ge = 0.5 * g + 0.5 * prodEff((int)g);
        if (g <= 0) ge = (ob >= 2 || own[T] >= 2) ? 0.3 : 0;
        if (ge <= 0) continue;
        double score;
        int remAll = MAXT - turnNo;
        if (!endgame) {
            double payback = tlast + cost / (mult * ge);
            if (payback > P_PAYMAX * remAll) continue;
            score = -payback;
        } else {
            score = 5000.0 + mult * (g + 0.2) / (cost + 2.0);  // 收官阶段的防守优先
        }
        if (score > best.score) {
            pl.valid = true;
            pl.score = score;
            best = pl;
        }
    }
    return best.valid;
}

static vector<Order> decide() {
    vector<Order> orders;
    simCount = 0;
    H = min(Hbase, MAXT - turnNo + 1);
    if (H < 1) H = 1;
    bool endgame = (MAXT - turnNo) <= P_ENDGAME;
    for (int p = 0; p < N; p++) {
        memset(&arrv[p], 0, sizeof(arrv[p]));
        memset(&hasArr[p], 0, sizeof(hasArr[p]));
    }
    for (const Fleet& f : fleets)
        if (f.left >= 1 && f.left <= H) {
            arrv[f.dst][f.left][f.owner] += f.arr;
            hasArr[f.dst][f.left] = 1;
        }
    // ---- 保命船：规则是“没有星球也没有在飞舰队才出局”。最后阶段放 1 个兵飞一条终局后才到的远路，
    //      即使星球全丢也算活到最后（小负 0.25，而不是出局 0）。只花 1 个兵。
    if (P_LIFE) {
        int need = MAXT - turnNo + 2;
        bool haveBoat = false;
        for (const Fleet& f : fleets)
            if (f.owner == 1 && f.left >= need) haveBoat = true;
        if (!haveBoat) {
            int bs = -1, bq = -1, bT = 0;
            for (int p = 0; p < N; p++) {
                if (own[p] != 1 || sh[p] < 1) continue;
                for (int q = 0; q < N; q++) {
                    if (q == p) continue;
                    int T = flightT(minSpeed, D[p][q]);
                    if (T >= need && (T > bT || (T == bT && sh[p] > sh[bs]))) { bT = T; bs = p; bq = q; }
                }
            }
            if (bs >= 0) {
                orders.push_back({bs, bq, 1, minSpeed});
                sh[bs] -= 1;
            }
        }
    }
    // ---- 每颗自己的星能安全派走多少
    availv.assign(N, 0);
    vector<char> lostFlag(N, 0);
    for (int p = 0; p < N; p++) {
        if (own[p] != 1) continue;
        if (!holdsAlways(p, 0, nullptr, 0)) { lostFlag[p] = 1; continue; }
        vector<Ex> th;
        for (int e = 0; e < N; e++) {
            if (own[e] < 2 || sh[e] <= 0) continue;
            for (int s : speeds) {
                int t = flightT(s, D[e][p]);
                if (t > H) continue;
                int a = arriveF((long long)(sh[e] * P_THREAT), s, D[e][p]);
                if (a > 0) th.push_back({t, own[e], a});
            }
        }
        sort(th.begin(), th.end(), [](const Ex& a, const Ex& b) { return a.t != b.t ? a.t < b.t : a.a > b.a; });
        vector<Ex> front;
        int bestA = 0;
        for (const Ex& e : th)
            if (e.a > bestA) { front.push_back(e); bestA = e.a; }
        vector<Ex> use;
        for (const Ex& e : front)
            if (holdsAlways(p, 0, &e, 1)) use.push_back(e);
        if (use.size() > 6) use.erase(use.begin(), use.end() - 6);
        int keep = endgame ? 0 : econKeep[p];
        int maxSend = sh[p] - keep;
        if (maxSend <= 0) continue;
        auto okX = [&](int x) {
            if (!holdsAlways(p, x, nullptr, 0)) return false;
            for (const Ex& e : use)
                if (!holdsAlways(p, x, &e, 1)) return false;
            return true;
        };
        if (okX(maxSend)) { availv[p] = maxSend; continue; }
        int lo = 0, hi = maxSend;  // lo 可行，hi 不可行
        while (hi - lo > 1) {
            int mid = (lo + hi) / 2;
            if (okX(mid)) lo = mid; else hi = mid;
        }
        availv[p] = lo;
    }
    // ---- 贪心选目标
    vector<Plan> plans(N);
    vector<char> dead(N, 0), have(N, 0);
    // 先算自己的星（防守计划），再算别的，免得模拟预算用完时漏掉防守。
    vector<int> order;
    for (int T = 0; T < N; T++)
        if (own[T] == 1) order.push_back(T);
    for (int T = 0; T < N; T++)
        if (own[T] != 1) order.push_back(T);
    for (int iter = 0; iter < 12; iter++) {
        int bestT = -1;
        for (int T : order) {
            if (dead[T]) continue;
            if (!have[T]) {
                if (simCount > P_BUDGET) { dead[T] = 1; continue; }
                if (!computePlan(T, plans[T], endgame)) { dead[T] = 1; continue; }
                have[T] = 1;
            }
            if (bestT < 0 || plans[T].score > plans[bestT].score) bestT = T;
        }
        if (bestT < 0) break;
        const Plan pl = plans[bestT];
        for (int i = 0; i < pl.n; i++) {
            if (pl.amt[i] <= 0) continue;
            if (!pl.launch[i]) {  // 收官：先预留，到时候再出发
                availv[pl.src[i]] -= pl.amt[i];
                continue;
            }
            orders.push_back({pl.src[i], bestT, pl.amt[i], pl.spd[i]});
            sh[pl.src[i]] -= pl.amt[i];
            availv[pl.src[i]] -= pl.amt[i];
            arrv[bestT][pl.tf[i]][1] += pl.arr[i];
            hasArr[bestT][pl.tf[i]] = 1;
        }
        dead[bestT] = 1;
        have[bestT] = 0;
        for (int T = 0; T < N; T++) {
            if (!have[T]) continue;
            bool share = false;
            for (int i = 0; i < plans[T].n && !share; i++)
                for (int j = 0; j < pl.n; j++)
                    if (plans[T].src[i] == pl.src[j]) { share = true; break; }
            if (share) have[T] = 0;
        }
    }
    // ---- 调兵：补新星、往前线集结
    if (!endgame) {
        vector<int> fd(N, 1000000), incoming(N, 0);
        bool anyEnemy = false;
        for (int e = 0; e < N; e++)
            if (own[e] >= 2) {
                anyEnemy = true;
                for (int p = 0; p < N; p++) fd[p] = min(fd[p], D[p][e]);
            }
        for (int p = 0; p < N; p++)
            for (int t = 1; t <= H; t++) incoming[p] += arrv[p][t][1];
        bool pinNow = P_PIN != 0;
        for (int q = 0; q < N; q++)
            if (own[q] == 0 && G[q] > 0 && turnNo < P_PINT) pinNow = false;
        for (int p = 0; p < N; p++) {
            if (own[p] != 1 || availv[p] <= 0) continue;
            // (a) 给附近长得慢的新星补兵
            int bq = -1, bd = 1000000, bneed = 0;
            for (int q = 0; q < N; q++) {
                if (own[q] != 1 || q == p || lostFlag[q]) continue;
                int need = (int)(econKeep[q] * P_FEED) - sh[q] - incoming[q];
                if (need <= 0 || D[p][q] > P_FEEDD) continue;
                if (D[p][q] < bd) { bd = D[p][q]; bq = q; bneed = need; }
            }
            if (bq >= 0) {
                int give = min(availv[p], bneed + 1 + bneed * KK * bd / 1000);
                if (give > 0) {
                    orders.push_back({p, bq, give, minSpeed});
                    sh[p] -= give;
                    availv[p] -= give;
                    int tf = flightT(minSpeed, bd);
                    int a = arriveF(give, minSpeed, bd);
                    incoming[bq] += a;
                    if (tf <= H) { arrv[bq][tf][1] += a; hasArr[bq][tf] = 1; }
                }
            }
            // (b) 屯多了往前线运
            if (P_FRONT && anyEnemy && availv[p] > 0) {
                int K = logistic ? capC * G[p] : 0;
                int surplus = min(availv[p], sh[p] - K / 2);
                bool sat = logistic ? (sh[p] * 4 >= K * 3) : (availv[p] >= 10);
                int minSend = 6;
                // 钉在半个上限：logistic 增长取整后，只有驻军正好等于 K/2 时每回合才长满 g（否则是 g−1）。
                // 中立星都占完以后，产量 ≥ pinG 的星每回合把多出来的兵送去前线，让驻军一直停在 K/2。
                if (pinNow && logistic && G[p] >= P_PING && sh[p] > K / 2) { sat = true; minSend = 1; }
                if (sat && surplus >= minSend) {
                    int fq = -1, fdist = 1000000;
                    if (P_FRONT == 2) {
                        // 集结点挑“靠前而且产量低”的星：兵屯在高产星上会让它停止增长，屯在小星上只损失很少。
                        double self = fd[p] + P_GW * G[p];
                        double bestS = self - 1.0;
                        for (int q = 0; q < N; q++) {
                            if (own[q] != 1 || q == p || lostFlag[q]) continue;
                            double sc = D[p][q] + fd[q] + P_GW * G[q];
                            if (sc < bestS) { bestS = sc; fq = q; fdist = D[p][q]; }
                        }
                        if (fq >= 0) fdist = 0;
                    } else {
                        for (int q = 0; q < N; q++) {
                            if (own[q] != 1 || q == p || lostFlag[q]) continue;
                            if (fd[q] + 3 > fd[p]) continue;
                            if (D[p][q] < fdist) { fdist = D[p][q]; fq = q; }
                        }
                    }
                    if (fq >= 0 && fdist < fd[p]) {
                        orders.push_back({p, fq, surplus, minSpeed});
                        sh[p] -= surplus;
                        availv[p] -= surplus;
                    }
                }
            }
        }
    }
    return orders;
}

int main(int argc, char** argv) {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    // 自测用的调参入口：build/bot name value name value ...
    for (int i = 1; i + 1 < argc; i += 2) {
        string k = argv[i];
        double v = atof(argv[i + 1]);
        if (k == "emult") P_ENEMY_MULT = v;
        else if (k == "snipe") P_SNIPE_FRAC = v;
        else if (k == "margin") P_DEF_MARGIN = v;
        else if (k == "support") P_SUPPORT = v;
        else if (k == "paymax") P_PAYMAX = v;
        else if (k == "endgame") P_ENDGAME = (int)v;
        else if (k == "threat") P_THREAT = v;
        else if (k == "front") P_FRONT = (int)v;
        else if (k == "budget") P_BUDGET = (long long)v;
        else if (k == "ehyp") P_EHYP = (int)v;
        else if (k == "ehfrac") P_EHFRAC = v;
        else if (k == "killw") P_KILLW = v;
        else if (k == "evac") P_EVAC = (int)v;
        else if (k == "life") P_LIFE = (int)v;
        else if (k == "egfast") P_EGFAST = (int)v;
        else if (k == "keepf") P_KEEPF = v;
        else if (k == "gw") P_GW = v;
        else if (k == "pin") P_PIN = (int)v;
        else if (k == "ping") P_PING = (int)v;
        else if (k == "pint") P_PINT = (int)v;
        else if (k == "tm") P_TM = v;
        else if (k == "bonus") P_BONUS = v;
        else if (k == "feed") P_FEED = v;
        else if (k == "feedd") P_FEEDD = (int)v;
        else if (k == "maxsp") P_MAXSP = (int)v;
    }
    if (!readInit()) return 0;
    if (P_THREAT < 0) P_THREAT = (NP <= 2) ? 1.3 : 1.0;
    if (P_TM < 0) P_TM = (NP <= 2) ? 0.0 : 1.0;
    if (speeds.empty()) speeds.push_back(1);
    sort(speeds.begin(), speeds.end());
    minSpeed = speeds[0];
    int maxD = 1;
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) maxD = max(maxD, D[i][j]);
    Hbase = min(HM - 4, (maxD + minSpeed - 1) / minSpeed + 2);
    arrv.resize(N);
    hasArr.resize(N);
    econKeep.assign(N, 0);
    for (int p = 0; p < N; p++) {
        if (!logistic || G[p] < 3) continue;
        int cap = capC * G[p];
        for (int n = 1; n <= cap; n++)
            if (growFn(n, G[p]) >= G[p] - 1) { econKeep[p] = (int)(n * P_KEEPF); break; }
    }
    while (readTurn()) {
        vector<Order> orders = decide();
        string outp;
        for (const Order& o : orders) {
            if (o.ships <= 0) continue;
            outp += to_string(o.src) + ' ' + to_string(o.dst) + ' ' + to_string(o.ships) + ' ' + to_string(o.speed) + '\n';
        }
        outp += "go\n";
        cout << outp << flush;
    }
    return 0;
}
