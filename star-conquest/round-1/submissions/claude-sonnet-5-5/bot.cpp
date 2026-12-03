// 星球争夺对战程序。
//
// 思路：整个盘面公开、舰队到达兵力在出发时就定了，所以每颗星在"不再下新命令"时的未来是可以精确推演的。
// 每回合：
//   1. 对每颗星推演时间线（产兵、到达、战斗，和裁判完全一致）；
//   2. 算每颗自己的星能抽走多少兵（已知舰队下不丢，并为敌方可能的突袭留一部分）；
//   3. 候选任务 = (目标星, 到达回合 T)。对每个任务算需要多少到达兵力（含对敌方增援的余量），
//      从多颗星里挑损耗最小的组合同步到达（能晚发就晚发），用"价值变化 / 投入兵力"打分，贪心挑；
//      扩张、进攻、防守、增援都走这一套；
//   4. 再做一轮"闲兵投资"：超过上限一定比例的兵按长账去拿靠自己这边的中立星；
//   5. 后方多出来的兵沿着往敌方方向的己方星球分段转运。
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <queue>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

namespace {

constexpr int HZ = 64;  // 时间线最长推演回合数
constexpr int NO = 5;   // 主人编号 0..4

struct Params {
    double horizon = 20;     // 估值的时间范围
    double tmax = 36;        // 任务最远到达时间
    double wp = 1.0;         // 每点产量每回合的地盘价值
    double ws = 1.0;         // 末端兵力价值
    double disc = 0.85;      // 地盘价值按回合折扣
    double multiW = 0.25;    // 混战时敌方东西的权重
    double mThDef = 0.75;    // 混战时的 thDef
    double mThAtt = 1.0;     // 混战时的 thAtt
    double mThHold = 1.0;    // 混战时的 thHold
    double spill = 0.75;     // 没处可往前运的星超过上限的这个比例时，分给附近缺兵的己方星（0 关闭）
    double term = 0;         // 估值末端地盘的残值（乘产量）
    double leadW = 1.0;      // 混战时地盘最大的对手的权重再乘这个数
    double nHorizon = 30;    // 靠自己这边的中立星按这么远估值
    double nDisc = 0.93;     // 同上的地盘折扣
    double idleAt = 0.35;    // 超过上限这个比例的部分算闲兵
    double investE = 0;      // 投资阶段是否连敌星一起考虑
    double strikeAt = 1.5;   // 超过上限这个倍数的废兵参与出击阶段（0 关闭）
    double strikeCost = 0.2; // 出击阶段废兵的成本权重
    double nRatio = 0.9;     // 离最近己方星小于离最近敌星的这个倍数，才算靠自己这边
    double invest = 1;       // 是否做第二轮"闲兵投资"（0 关闭）
    double hopExp = 1.6;     // 转运选下一站时对跳距的惩罚指数（越大越偏向短跳）
    double minProg = 2;      // 转运至少要离敌人近这么多
    double mDisc = 0.85;     // 混战时的 disc
    double mHorizon = 20;    // 混战时的 horizon
    double thDef = 0.8;      // 守家时按敌方可达兵力的多少留兵
    double thSup = 0.9;      // 守家时己方可达援军按多少算
    double thAtt = 0.8;      // 进攻敌星时对敌方增援留的余量
    double thHold = 0.35;    // 占下以后为防反扑多带的兵
    double c0 = 5;           // 打分分母常数
    double tpen = 0.01;      // 到达越晚打分越低
    double wg = 0.75;        // 出兵星增长变化的权重
    double minGain = 2;      // 任务最小收益
    double fill = 0.5;       // 后方星球超过上限的这个比例就往前运（0.5 时增长恰好等于产量）
    double pumpMin = 3;      // 多出来的兵不到这么多就先攒着（小舰队被下取整吃掉的比例太大）
    double pumpOne = 8;      // 产量 1 的星（增长与驻军无关）攒到多少再运
    double need = 0;         // 往缺兵的己方星补兵的吸引力
    double trim = 0;         // 裁掉舰队里被下取整吃掉的零头
    double thHoldE = 0.2;    // 打下敌星后为防原主反扑多带的兵
    double alpha = 1.15;     // 打分时对投入兵力的惩罚指数
    double boost = 0;        // 占中立星时可额外多带上限的这个比例
    double thDefM = 0.4;     // 救自己的星时为对方加派留的余量
    double adv = 1.8;        // 兵力领先超过这个倍数时转入强攻（<=1 表示不启用）
    double advK = 0.6;       // 强攻时守家和进攻余量乘以这个系数
    double kill = 25;        // 敌人星很少时打掉它的额外价值
    double defH = 26;        // 守家考虑多远的威胁
    double fin = 25;         // 终局地盘的额外权重
    double budget = 12;      // 主任务阶段的思考时间上限 ms，投资阶段最多再加 3 ms
};
Params P;

void parseArgs(int argc, char** argv) {
    map<string, double*> m = {
        {"horizon", &P.horizon}, {"tmax", &P.tmax},     {"wp", &P.wp},       {"ws", &P.ws},
        {"disc", &P.disc},       {"multiW", &P.multiW}, {"thDef", &P.thDef}, {"thSup", &P.thSup},
        {"thAtt", &P.thAtt},     {"thHold", &P.thHold}, {"c0", &P.c0},       {"tpen", &P.tpen},
        {"wg", &P.wg},           {"minGain", &P.minGain}, {"fill", &P.fill}, {"kill", &P.kill},
        {"defH", &P.defH},       {"fin", &P.fin},       {"budget", &P.budget},
        {"pumpMin", &P.pumpMin}, {"pumpOne", &P.pumpOne}, {"need", &P.need}, {"trim", &P.trim},
        {"thHoldE", &P.thHoldE}, {"alpha", &P.alpha},     {"boost", &P.boost}, {"thDefM", &P.thDefM},
        {"adv", &P.adv},         {"advK", &P.advK},       {"mThDef", &P.mThDef}, {"mThAtt", &P.mThAtt},
        {"mThHold", &P.mThHold}, {"mDisc", &P.mDisc},     {"mHorizon", &P.mHorizon},
        {"spill", &P.spill},     {"term", &P.term},       {"leadW", &P.leadW}, {"hopExp", &P.hopExp},
        {"minProg", &P.minProg}, {"nHorizon", &P.nHorizon}, {"nDisc", &P.nDisc}, {"nRatio", &P.nRatio},
        {"invest", &P.invest},   {"idleAt", &P.idleAt},   {"investE", &P.investE},
        {"strikeAt", &P.strikeAt}, {"strikeCost", &P.strikeCost}};
    // 自测调参用，写法是 名:值；正式比赛不带参数，用上面写死的默认值
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        size_t e = a.find(':');
        if (e == string::npos) continue;
        auto it = m.find(a.substr(0, e));
        if (it != m.end()) *it->second = atof(a.c_str() + e + 1);
    }
}

struct Fleet {
    int owner, src, dst, sent, arr, speed, left;
};

struct Rules {
    int players = 2, n = 0, maxTurns = 300;
    long long seed = 0;
    bool expDecay = false;
    int k = 15;
    vector<int> speeds;  // 升序
    bool logistic = true;
    int cap = 20;
    vector<int> g;
    vector<vector<int>> d;

    int grow(int ships, int gr) const {
        if (!logistic) return gr;
        long long K = (long long)cap * gr;
        if (ships >= K) return 0;
        long long v = 4LL * gr * ships * (K - ships) / (K * K);
        return (int)max(1LL, v);
    }
    int arrive(int sent, int v, int dist) const {
        long long x = (long long)v * dist;
        if (!expDecay) {
            long long keep = max(0LL, 1000 - (long long)k * x);
            return (int)(sent * keep / 1000);
        }
        return (int)(sent * pow(1 - k / 1000.0, (double)x) + 1e-9);
    }
    static int flight(int v, int dist) { return max(1, (dist + v - 1) / v); }
    // 要让到达兵力至少为 need，最少派几个；超过 limit 返回 -1。
    int minSend(int need, int v, int dist, int limit) const {
        if (need <= 0) return 0;
        if (arrive(limit, v, dist) < need) return -1;
        int lo = 1, hi = limit;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (arrive(mid, v, dist) >= need) hi = mid;
            else lo = mid + 1;
        }
        return lo;
    }
};

struct TL {
    uint8_t o[HZ + 1];
    int s[HZ + 1];
};

struct Part {
    int src, ships, speed, delay, arr;
};

struct Plan {
    double score = 0, gain = 0;
    int dst = -1, T = 0;
    vector<Part> parts;
};

struct Cand {
    double score;
    int dst, T;
    bool operator<(const Cand& o) const {
        if (score != o.score) return score < o.score;
        if (T != o.T) return T > o.T;
        return dst > o.dst;
    }
};

struct Order {
    int src, dst, ships, speed;
};

struct Bot {
    Rules R;
    int N = 0;
    int turn = 0;
    vector<int> owner, ships;
    vector<Fleet> fleets;

    vector<int> inc;    // [p][t][o]
    vector<char> has;   // [p][t]
    vector<TL> tl;
    vector<int> reach;  // [o][p][t]：o 方现有兵力在 t 回合内最多能送到 p 的兵
    vector<int> avail;
    vector<int> blocked;  // 本回合已经安排过到 p 的占领任务，更早的就不要再叠加了
    vector<Order> out;

    double ew[NO] = {0, -1, 1, 1, 1};
    int planetCount[NO] = {0};
    int H = HZ, He = 45, endIdx = 1000;
    double wsEff = 1, wpEff = 1;
    double agg = 1;  // 兵力大幅领先时小于 1
    double cDef = 0.8, cAtt = 0.7, cHold = 0.35;  // 本回合实际用的余量（按还剩几个对手选）
    double dpow[HZ + 1], dpowFar[HZ + 1];
    int HeFar = 20;
    int phase = 0;  // 0 主任务，1 闲兵投资，2 废兵出击
    vector<int> nearMine, nearEnemy;  // 每颗星离最近的己方星、敌方星多远

    int ii(int p, int t) const { return (p * (HZ + 1) + t) * NO; }
    int hi(int p, int t) const { return p * (HZ + 1) + t; }
    int ri(int o, int p, int t) const { return (o * N + p) * (HZ + 1) + t; }

    static void resolve(const int f[NO], int& o, int& n) {
        int top = -1, second = -1, w = o;
        for (int q = 0; q < NO; q++) {
            if (f[q] > top) second = top, top = f[q], w = q;
            else if (f[q] > second) second = f[q];
        }
        if (top == second) {
            if (f[o] != top) {
                // 进攻方并列由裁判抽签，按最坏情况算给别人
                for (int q = NO - 1; q >= 0; q--)
                    if (f[q] == top) {
                        w = q;
                        if (q != 1) break;
                    }
                o = w;
            }
            n = 0;
        } else {
            o = w;
            n = top - max(second, 0);
        }
    }

    // 从当前主人 o0、驻军 n0 推演 p 星；exT 回合我方额外到达 exA。
    void simulate(int p, int o0, int n0, TL& t_, int exT = 0, int exA = 0) const {
        int o = o0, n = n0;
        int gr = R.g[p];
        t_.o[0] = o;
        t_.s[0] = n;
        for (int t = 1; t <= H; t++) {
            if (o) n += R.grow(n, gr);
            bool any = has[hi(p, t)];
            if (any || t == exT) {
                int f[NO] = {0, 0, 0, 0, 0};
                if (any) {
                    const int* a = &inc[ii(p, t)];
                    for (int q = 0; q < NO; q++) f[q] = a[q];
                }
                if (t == exT) f[1] += exA;
                f[o] += n;
                resolve(f, o, n);
            }
            t_.o[t] = (uint8_t)o;
            t_.s[t] = n;
        }
    }

    // t 回合结算时战斗前各方兵力。
    void forcesAt(int p, int t, int f[NO], int& prevOwner) const {
        const TL& c = tl[p];
        int o = c.o[t - 1], n = c.s[t - 1];
        if (o) n += R.grow(n, R.g[p]);
        for (int q = 0; q < NO; q++) f[q] = inc[ii(p, t) + q];
        f[o] += n;
        prevOwner = o;
    }

    double sg(int o) const { return o == 1 ? 1.0 : (o == 0 ? 0.0 : -ew[o]); }

    // longView：离自己更近的中立星算长账（投资回收慢，但不容易被抢走）
    double value(int p, const TL& c, bool longView) const {
        int end = longView ? HeFar : He;
        const double* dp = longView ? dpowFar : dpow;
        double v = 0;
        for (int t = 1; t <= end; t++)
            if (c.o[t]) v += dp[t] * sg(c.o[t]);
        v *= wpEff * R.g[p];
        v += wsEff * sg(c.o[end]) * c.s[end];
        if (endIdx <= H) v += P.fin * R.g[p] * sg(c.o[endIdx]);
        return v;
    }

    int enemyReach(int p, int t) const {
        int best = 0, sum = 0;
        for (int o = 2; o < NO; o++) {
            int r = reach[ri(o, p, t)];
            best = max(best, r);
            sum += r;
        }
        return best + (sum - best) / 4;
    }

    void computeReach() {
        reach.assign((size_t)NO * N * (HZ + 1), 0);
        int ns = (int)R.speeds.size();
        vector<int> fl(ns), am(ns);
        for (int s = 0; s < N; s++) {
            int o = owner[s];
            if (!o || ships[s] <= 0) continue;
            for (int p = 0; p < N; p++) {
                if (p == s) continue;
                int d = R.d[s][p];
                for (int i = 0; i < ns; i++) {
                    fl[i] = Rules::flight(R.speeds[i], d);
                    am[i] = R.arrive(ships[s], R.speeds[i], d);
                }
                int* row = &reach[ri(o, p, 0)];
                // 越慢到得越多：t 够大就用最慢的那档
                int upper = HZ + 1;
                for (int i = 0; i < ns; i++) {
                    for (int t = fl[i]; t < upper; t++) row[t] += am[i];
                    upper = min(upper, fl[i]);
                }
            }
        }
    }

    int surplus(int s) const {
        const TL& base = tl[s];
        int lo = 0, hiX = ships[s];
        TL tmp;
        while (lo < hiX) {
            int mid = (lo + hiX + 1) / 2;
            simulate(s, 1, ships[s] - mid, tmp);
            bool ok = true;
            for (int t = 1; t <= H; t++)
                if (base.o[t] == 1 && tmp.o[t] != 1) {
                    ok = false;
                    break;
                }
            if (ok) lo = mid;
            else hiX = mid - 1;
        }
        // 为敌方可能的突袭留兵
        double room = lo;
        int dh = min(H, (int)P.defH);
        for (int t = 1; t <= dh; t++) {
            int thr = enemyReach(s, t);
            if (thr <= 0 || base.o[t] != 1) continue;
            int sup = reach[ri(1, s, t - 1)];
            double r = base.s[t] + P.thSup * sup - cDef * agg * thr;
            room = min(room, r);
        }
        return max(0, min(lo, (int)room));
    }

    double growthSum(int s, int n) const {
        int gr = R.g[s];
        double total = 0;
        for (int t = 0; t < 12; t++) {
            int a = R.grow(n, gr);
            n += a;
            total += a;
        }
        return total;
    }

    // 任务打分；boosted 表示在刚好够用之外再多带一批，让新占的星早点长起来
    bool evaluate(int p, int T, Plan& plan) const {
        bool ok = evaluateOne(p, T, 0, plan);
        if (P.boost > 0 && ok && owner[p] == 0 && R.logistic) {
            static Plan other;
            int extra = (int)(P.boost * R.cap * R.g[p]);
            if (extra > 0 && evaluateOne(p, T, extra, other) && other.score > plan.score) plan = other;
        }
        return ok;
    }

    bool evaluateOne(int p, int T, int extra, Plan& plan) const {
        if (T < blocked[p]) return false;
        // 投资阶段只考虑靠自己这边、到达时仍是中立的星
        if (phase == 1 && !(owner[p] == 0 && tl[p].o[T] == 0 && nearMine[p] < nearEnemy[p] * P.nRatio) &&
            !(P.investE > 0 && owner[p] >= 2))
            return false;
        if (phase == 2 && !(tl[p].o[T] >= 2)) return false;  // 出击阶段只打敌星
        int f[NO], prevOwner;
        forcesAt(p, T, f, prevOwner);
        int maxOther = 0, who = 0;
        for (int q = 0; q < NO; q++)
            if (q != 1 && f[q] > maxOther) maxOther = f[q], who = q;
        const TL& cur = tl[p];

        int need = 0;
        bool capture = !(cur.o[T] == 1);
        if (capture) need = max(1, maxOther - f[1] + 1);

        if (capture && prevOwner == 1) {
            // 守自己的星：只为对方临时加派留一点余量
            if (who >= 2 && T >= 2) need += (int)(P.thDefM * reach[ri(who, p, T - 1)]);
        } else if (capture) {
            double margin = 0;
            int defender = prevOwner >= 2 ? prevOwner : (who >= 2 ? who : 0);
            if (defender && T >= 2) margin += cAtt * agg * reach[ri(defender, p, T - 1)];
            int look = min(HZ, T + 3);
            double counter = enemyReach(p, look) - (defender ? reach[ri(defender, p, look)] : 0) * 1.0 -
                             P.thSup * reach[ri(1, p, look)];
            if (!defender) counter = enemyReach(p, look) - P.thSup * reach[ri(1, p, look)];
            if (counter > 0) margin += cHold * agg * counter;
            if (defender) {
                // 敌星占下以后，原主还会拿附近的兵反扑
                double back = reach[ri(defender, p, look)] - P.thSup * reach[ri(1, p, look)];
                if (back > 0) margin += P.thHoldE * agg * back;
            }
            need += (int)margin;
        }

        // 占下（或守住）之后，已知舰队还会不会把它打掉；会的话把缺口补上
        TL sim;
        for (int it = 0; it < 4; it++) {
            simulate(p, owner[p], ships[p], sim, T, need);
            if (sim.o[T] != 1) {
                if (!capture) return false;
                need += 1;
                continue;
            }
            int fall = 0;
            for (int t = T + 1; t <= H; t++)
                if (sim.o[t] != 1) {
                    fall = t;
                    break;
                }
            if (!fall) break;
            int po = sim.o[fall - 1], n = sim.s[fall - 1];
            if (po) n += R.grow(n, R.g[p]);
            int g[NO];
            for (int q = 0; q < NO; q++) g[q] = inc[ii(p, fall) + q];
            g[po] += n;
            int mo = 0;
            for (int q = 0; q < NO; q++)
                if (q != 1) mo = max(mo, g[q]);
            need += max(1, mo - g[1]);
        }
        if (need <= 0) return false;
        need += extra;

        // 挑出兵星
        struct Src {
            int key, delay, s, v, amax;
        };
        static vector<Src> srcs;
        srcs.clear();
        long long possible = 0;
        for (int s = 0; s < N; s++) {
            if (s == p || owner[s] != 1 || avail[s] <= 0) continue;
            int d = R.d[s][p];
            int v = 0, fl = 0;
            for (int sp : R.speeds) {
                int t = Rules::flight(sp, d);
                if (t <= T) {
                    v = sp;
                    fl = t;
                    break;
                }
            }
            if (!v) continue;
            int amax = R.arrive(avail[s], v, d);
            if (amax <= 0) continue;
            srcs.push_back({v * d, T - fl, s, v, amax});
            possible += amax;
        }
        if (possible < need) return false;
        sort(srcs.begin(), srcs.end(), [](const Src& a, const Src& b) {
            if (a.key != b.key) return a.key < b.key;
            if (a.delay != b.delay) return a.delay < b.delay;
            return a.s < b.s;
        });
        plan.parts.clear();
        plan.dst = p;
        plan.T = T;
        int got = 0, sentTotal = 0;
        double cost = 0;
        for (const Src& c : srcs) {
            if (got >= need) break;
            int d = R.d[c.s][p];
            int X;
            if (c.amax >= need - got) X = R.minSend(need - got, c.v, d, avail[c.s]);
            else X = avail[c.s];
            if (X <= 0) continue;
            int a = R.arrive(X, c.v, d);
            if (P.trim > 0 && X == avail[c.s] && a > 0) X = R.minSend(a, c.v, d, X);
            plan.parts.push_back({c.s, X, c.v, c.delay, a});
            got += a;
            sentTotal += X;
            double gb = growthSum(c.s, ships[c.s] - X) - growthSum(c.s, ships[c.s]);
            // 超过上限的兵留在家里不长也没用，出击时几乎不算成本
            cost += (phase == 2 ? P.strikeCost : 1.0) * wsEff * X - P.wg * wsEff * gb;
        }
        if (got < need) return false;

        simulate(p, owner[p], ships[p], sim, T, got);
        bool longView = phase != 0;
        double gain = value(p, sim, longView) - value(p, cur, longView) - cost;
        int victim = cur.o[T];
        if (victim >= 2 && planetCount[victim] <= 3 && sim.o[He] == 1)
            gain += P.kill * wsEff / max(1, planetCount[victim]);  // 对方可能眼下没有星、只有在飞的舰队
        if (gain <= P.minGain * wsEff) return false;
        plan.gain = gain;
        plan.score = gain / pow(sentTotal + P.c0, P.alpha) / (1.0 + P.tpen * T);
        return true;
    }

    void candidateTimes(int p, vector<char>& mark) const {
        fill(mark.begin(), mark.end(), 0);
        int lim = min(H, phase == 2 ? HZ : (int)P.tmax);
        for (int s = 0; s < N; s++) {
            if (s == p || owner[s] != 1 || avail[s] <= 0) continue;
            for (int sp : R.speeds) {
                int t = Rules::flight(sp, R.d[s][p]);
                if (t <= lim) mark[t] = 1;
            }
        }
        for (int t = 1; t <= lim; t++) {
            bool enemy = false;
            for (int q = 2; q < NO; q++)
                if (inc[ii(p, t) + q] > 0) enemy = true;
            if (enemy) {
                mark[t] = 1;
                if (t + 1 <= lim) mark[t + 1] = 1;
            }
        }
    }

    void apply(const Plan& pl) {
        int p = pl.dst;
        int total = 0;
        bool wasCapture = tl[p].o[pl.T] != 1;
        for (const Part& a : pl.parts) {
            avail[a.src] -= a.ships;
            total += a.arr;
            if (a.delay == 0) {
                ships[a.src] -= a.ships;
                out.push_back({a.src, p, a.ships, a.speed});
                simulate(a.src, owner[a.src], ships[a.src], tl[a.src]);
            }
        }
        inc[ii(p, pl.T) + 1] += total;
        has[hi(p, pl.T)] = 1;
        simulate(p, owner[p], ships[p], tl[p]);
        if (wasCapture) blocked[p] = max(blocked[p], pl.T);
    }

    void forward() {
        // 每颗星离最近敌星多远
        vector<int> fd(N, 1000000);
        bool anyEnemy = false;
        for (int e = 0; e < N; e++) {
            if (owner[e] < 2) continue;
            anyEnemy = true;
            for (int p = 0; p < N; p++) fd[p] = min(fd[p], p == e ? 0 : R.d[p][e]);
        }
        if (!anyEnemy) return;
        for (int s = 0; s < N; s++) {
            if (owner[s] != 1 || avail[s] <= 0) continue;
            int level = R.logistic ? (int)(P.fill * R.cap * R.g[s]) : 0;
            int excess = min(avail[s], ships[s] - level);
            if (excess < (int)(R.g[s] <= 1 ? P.pumpOne : P.pumpMin)) continue;
            int best = -1;
            double bc = 1e18;
            for (int f = 0; f < N; f++) {
                if (f == s) continue;
                int d = R.d[s][f];
                int v = R.speeds[0];
                int t = min(H, Rules::flight(v, d));
                if (tl[f].o[t] != 1) continue;
                double progress = fd[s] - fd[f];
                if (P.need > 0 && R.logistic && R.g[f] > 0) {
                    double half = 0.5 * R.cap * R.g[f];
                    double lack = max(0.0, half - tl[f].s[t]) / half;
                    progress += P.need * lack * min(R.g[f], 5) / 5.0;
                }
                if (progress < P.minProg) continue;
                if (R.arrive(excess, v, d) <= 0) continue;
                double c = pow((double)d, P.hopExp) / progress;
                if (c < bc) bc = c, best = f;
            }
            int send = excess;
            if (best < 0 && P.spill > 0 && R.logistic && ships[s] > P.spill * R.cap * R.g[s]) {
                // 前面没有己方星可送：就近分给缺兵的星，让两边都长得起来
                int bd = 1000000;
                for (int f = 0; f < N; f++) {
                    if (f == s || R.g[f] <= 0) continue;
                    int d = R.d[s][f];
                    int t = min(H, Rules::flight(R.speeds[0], d));
                    if (tl[f].o[t] != 1) continue;
                    int lack = R.cap * R.g[f] / 2 - tl[f].s[t];
                    if (lack < 5 || d >= bd || d > 15) continue;
                    bd = d;
                    best = f;
                    send = min(excess, lack);
                }
            }
            if (best < 0 || send <= 0) continue;
            int v = R.speeds[0];
            out.push_back({s, best, send, v});
            ships[s] -= send;
            avail[s] -= send;
            int t = Rules::flight(v, R.d[s][best]);
            if (t <= HZ) {
                // 记上这批在路上的兵，后面的星就不会重复往同一处送
                inc[ii(best, t) + 1] += R.arrive(send, v, R.d[s][best]);
                has[hi(best, t)] = 1;
                simulate(best, owner[best], ships[best], tl[best]);
            }
        }
    }

    void think() {
        auto start = chrono::steady_clock::now();
        auto elapsed = [&]() {
            return chrono::duration<double, milli>(chrono::steady_clock::now() - start).count();
        };
        out.clear();
        int turnsLeft = max(1, R.maxTurns - turn + 1);
        // 还有两个以上对手活着就按混战打
        bool present[NO] = {false, false, false, false, false};
        for (int p = 0; p < N; p++) present[owner[p]] = true;
        for (const Fleet& f : fleets) present[f.owner] = true;
        int enemies = 0;
        for (int o = 2; o < NO; o++)
            if (present[o]) enemies++;
        bool melee = enemies >= 2;
        cDef = melee ? P.mThDef : P.thDef;
        cAtt = melee ? P.mThAtt : P.thAtt;
        cHold = melee ? P.mThHold : P.thHold;
        H = HZ;
        if (turnsLeft < H) H = turnsLeft;
        He = max(1, min(H, (int)(melee ? P.mHorizon : P.horizon)));
        endIdx = turnsLeft <= HZ ? turnsLeft : 1000;
        wsEff = P.ws * min(1.0, max(0.03, (turnsLeft - 4) / 40.0));
        wpEff = P.wp;
        dpow[0] = 1;
        for (int t = 1; t <= HZ; t++) dpow[t] = dpow[t - 1] * (melee ? P.mDisc : P.disc);
        HeFar = max(He, min(H, (int)P.nHorizon));
        dpowFar[0] = 1;
        for (int t = 1; t <= HZ; t++) dpowFar[t] = dpowFar[t - 1] * P.nDisc;
        nearMine.assign(N, 1000000);
        nearEnemy.assign(N, 1000000);
        for (int s = 0; s < N; s++) {
            if (!owner[s]) continue;
            vector<int>& near = owner[s] == 1 ? nearMine : nearEnemy;
            for (int p = 0; p < N; p++)
                if (p != s) near[p] = min(near[p], R.d[s][p]);
        }

        inc.assign((size_t)N * (HZ + 1) * NO, 0);
        has.assign((size_t)N * (HZ + 1), 0);
        memset(planetCount, 0, sizeof planetCount);
        for (int p = 0; p < N; p++) planetCount[owner[p]]++;
        for (const Fleet& f : fleets) {
            if (f.left >= 1 && f.left <= HZ) {
                inc[ii(f.dst, f.left) + f.owner] += f.arr;
                has[hi(f.dst, f.left)] = 1;
            }
        }
        for (int o = 2; o < NO; o++) ew[o] = melee ? P.multiW : 1.0;
        if (melee) {
            // 地盘最大的对手单独加权
            int prod[NO] = {0, 0, 0, 0, 0};
            for (int p = 0; p < N; p++) prod[owner[p]] += R.g[p];
            int leader = 2;
            for (int o = 3; o < NO; o++)
                if (prod[o] > prod[leader]) leader = o;
            ew[leader] *= P.leadW;
        }

        agg = 1.0;
        if (P.adv > 1.0) {
            double total[NO] = {0, 0, 0, 0, 0};
            for (int p = 0; p < N; p++) total[owner[p]] += ships[p];
            for (const Fleet& f : fleets) total[f.owner] += f.arr;
            double strongest = 0;
            for (int o = 2; o < NO; o++) strongest = max(strongest, total[o]);
            if (total[1] > P.adv * strongest + 20) agg = P.advK;
        }

        tl.resize(N);
        for (int p = 0; p < N; p++) simulate(p, owner[p], ships[p], tl[p]);
        computeReach();
        avail.assign(N, 0);
        for (int s = 0; s < N; s++)
            if (owner[s] == 1) avail[s] = surplus(s);
        blocked.assign(N, 0);

        phase = 0;
        greedy(elapsed, P.budget);
        if (P.invest > 0 && R.logistic) {
            // 第二轮：只动超过上限一定比例的闲兵，按长账去拿靠自己这边的中立星
            extraPass(1, P.idleAt, elapsed, P.budget + 3);
        }
        if (P.strikeAt > 0 && R.logistic) {
            // 第三轮：兵堆得远超上限（完全不长了）还没打出去，就按更长的账出击敌星，免得僵到终局
            bool piled = false;
            for (int s = 0; s < N; s++)
                if (owner[s] == 1 && avail[s] > 0 && ships[s] > P.strikeAt * R.cap * R.g[s] + 60) piled = true;
            if (piled) {
                HeFar = max(1, H);
                for (int t = 1; t <= HZ; t++) dpowFar[t] = dpowFar[t - 1] * 0.97;
                extraPass(2, P.strikeAt, elapsed, P.budget + 4);
            }
        }
        phase = 0;
        forward();
    }

    template <class Clock>
    void extraPass(int which, double keepRatio, const Clock& elapsed, double budget) {
        vector<int> whole = avail;
        for (int s = 0; s < N; s++)
            if (owner[s] == 1) avail[s] = max(0, min(avail[s], ships[s] - (int)(keepRatio * R.cap * R.g[s])));
        vector<int> before = avail;
        phase = which;
        greedy(elapsed, budget);
        for (int s = 0; s < N; s++) avail[s] = whole[s] - (before[s] - avail[s]);
    }

    template <class Clock>
    void greedy(const Clock& elapsed, double budget) {
        priority_queue<Cand> pq;
        vector<char> mark(HZ + 1, 0);
        Plan plan;
        auto pushTarget = [&](int p) {
            candidateTimes(p, mark);
            for (int T = 1; T <= HZ; T++)
                if (mark[T] && T <= H && evaluate(p, T, plan)) pq.push({plan.score, p, T});
        };
        for (int p = 0; p < N; p++) {
            if (phase == 1 && owner[p] != 0 && !(P.investE > 0 && owner[p] >= 2)) continue;
            pushTarget(p);
            if (elapsed() > budget) break;
        }
        int iter = 0;
        while (!pq.empty() && iter++ < 4000) {
            if ((iter & 15) == 0 && elapsed() > budget) break;
            Cand c = pq.top();
            pq.pop();
            if (!evaluate(c.dst, c.T, plan)) continue;
            if (!pq.empty() && plan.score < pq.top().score - 1e-12) {
                pq.push({plan.score, c.dst, c.T});
                continue;
            }
            apply(plan);
            pushTarget(c.dst);
        }
    }
};

bool readInit(Rules& R) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") {
            cin >> R.players >> R.n >> R.maxTurns >> R.seed;
            R.g.assign(R.n, 0);
            R.d.assign(R.n, vector<int>(R.n, 0));
        } else if (tag == "rules") {
            string decay;
            cin >> decay >> R.k;
            R.expDecay = decay == "exp";
            string rest;
            getline(cin, rest);
            istringstream ss(rest);
            R.speeds.clear();
            for (int v; ss >> v;) R.speeds.push_back(v);
            sort(R.speeds.begin(), R.speeds.end());
        } else if (tag == "growth") {
            string kind;
            cin >> kind >> R.cap;
            R.logistic = kind == "logistic";
        } else if (tag == "planet") {
            int id, gr;
            double x, y;
            cin >> id >> x >> y >> gr;
            if (id >= 0 && id < R.n) R.g[id] = gr;
        } else if (tag == "dist") {
            int id;
            cin >> id;
            for (int j = 0; j < R.n; j++) {
                int v;
                cin >> v;
                if (id >= 0 && id < R.n) R.d[id][j] = v;
            }
        } else if (tag == "end") {
            return true;
        }
    }
    return false;
}

bool readTurn(Bot& b) {
    string tag;
    b.fleets.clear();
    while (cin >> tag) {
        if (tag == "turn") {
            cin >> b.turn;
        } else if (tag == "p") {
            int id, o, s;
            cin >> id >> o >> s;
            if (id >= 0 && id < b.N) {
                b.owner[id] = (o >= 0 && o < NO) ? o : 0;
                b.ships[id] = s;
            }
        } else if (tag == "f") {
            Fleet f;
            cin >> f.owner >> f.src >> f.dst >> f.sent >> f.arr >> f.speed >> f.left;
            if (f.owner >= 0 && f.owner < NO && f.dst >= 0 && f.dst < b.N) b.fleets.push_back(f);
        } else if (tag == "go") {
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    parseArgs(argc, argv);
    ios::sync_with_stdio(false);
    static Bot bot;
    if (!readInit(bot.R)) return 0;
    bot.N = bot.R.n;
    bot.owner.assign(bot.N, 0);
    bot.ships.assign(bot.N, 0);
    while (readTurn(bot)) {
        bot.think();
        string o;
        for (const Order& a : bot.out) {
            if (a.ships <= 0) continue;
            o += to_string(a.src) + " " + to_string(a.dst) + " " + to_string(a.ships) + " " + to_string(a.speed) + "\n";
        }
        o += "go\n";
        fputs(o.c_str(), stdout);
        fflush(stdout);
    }
    return 0;
}
