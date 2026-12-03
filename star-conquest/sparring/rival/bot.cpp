// rival：独立写的模拟参赛者，用来检验规则参数是不是只对现有陪练有效。
//
// 每回合的做法：
// 1. 推演：按已知舰队把每颗星往后推（产兵、到达、战斗），得到"不再出兵时每颗星的未来"。
//    自己的星由此算出能拿走多少兵而不丢（可用兵），再按附近对手的兵减去自己邻星能来救的兵，
//    留一份储备。
// 2. 任务：反复挑"目标星 + 最晚到达回合 T"。每颗出兵星用能在 T 回合内赶到的最慢速度（损耗最少），
//    从近到远凑够"拿下并守到已知舰队都到齐"的兵，再加一份留守：对手在 T 回合内能打来的兵 × 系数
//    （打过对手的星没打下，就把对这个对手的系数调大）。
//    收益按兵力差算：折现后的产量（打对手的星另算对手少的产量）+ 拆掉对手的兵 - 派出又没留下的兵。
//    同一目标挑净收益最高的到达回合，不同目标按 净收益 ÷ 派出兵力 排序。
//    抢中立、打对手、救自己要丢的星、捡对手刚打下的星都走这一套。
// 3. 剩下的兵沿自己的星一跳一跳往离对手更近的星送（慢档，攒够一批才送）。
//
// 混战里打对手的星收益按存活对手数打折，谁弱、谁近、谁的星便宜就先打谁；
// 从来不派兵的对手（屯兵不动）按很小的威胁算，兵够了就去打。
// 最后几回合兵不值钱：派兵的成本打折，守住自己的星价值调高。
//
// 增长形式从开局的 growth 行读。logistic（上限 K = c·g，增长 ⌊4gN(K−N)/K²⌋，低于上限至少 +1，
// 到上限不长）时：推演、储备里的自产兵都按这个公式算；刚打下的星按留下的兵算晚几回合才满速；
// 每颗星留 0.7 × 一半上限的兵（长得最快），多出来的先补给附近兵不到这个数的自己的星，再往前线送；
// 留守和储备的系数比线性时高（留在星上的兵还在长，不那么亏）。
//
// 编译：g++ -O2 -std=c++17 -o rival bot.cpp
// 命令行：--fixed-speed N 只用速度 N 出兵；--debug 往标准错误写决策；--p 名字=值 调参（调试用）。
// 确定性：不用随机数，计算量固定；只有一道正常情况下不会触发的超时保险。

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace std;

// ---------------- 参数 ----------------
struct Params {
    double gamma = 0.98;      // 产量折现
    double theta = 0.05;      // 任务 净收益/派出兵力 的门槛
    double mu = 0.5;          // 同一个目标挑到达回合时：净收益 - mu × 派出兵力
    double holdK = 2.0;       // 守不守得住：min(1, holdK × 自己附近的兵 / (自己 + 对手))
    double denyW = 1.0;       // 打对手的星：对手少的产量折算（混战按存活对手数打折）
    double killW = 1.0;       // 拆掉对手一个兵算多少（混战除以存活对手数）
    double elimBonus = 150;   // 打下对手最后一颗星
    double reactW = 0.6;      // 打下后对手能打来的兵，按这个系数要求留守
    double reactWLogi = 0.8;  // logistic 下的 reactW：打下的星留下的兵还能带动增长，多留一些
    double reactEnd = 0.5;    // 最后几回合 reactW 再乘这个
    double adaptUp = 0.15;    // 预计打下的对手星没打下，对这个对手的反扑系数加这么多
    double adaptDown = 0.03;  // 打下了，减这么多（不低于 1）
    double adaptMax = 1.7;
    double failDecay = 0.97;  // 同一颗星打失败的记忆，每回合衰减
    double failK = 0.5;       // 每失败一次，多要 failK × 需要的兵 + failC
    double failC = 5;
    double threatA = 0.6;     // 储备：对手可能打来的兵按这个系数
    double threatALogi = 0.8; // logistic 下的 threatA：留在星上的兵（一半上限以内）还在长，储备不那么亏
    double helpB = 1.2;       // 储备：自己邻星能来救的兵按这个系数
    double actDecay = 0.995;  // 对手主动程度（一回合派出的兵占总兵力的比例）的衰减
    double actK = 3.0;        // 主动来打的威胁权重 = actK × 主动程度，夹在 [actMin, 1]
    double actMin = 0.3;
    int actStart = 15;        // 前几回合不判断，威胁按 1 算
    int defWin = 60;          // 最近这么多回合派过兵的对手，按会增援、会反扑算
    int tcap = 60;            // 任务最晚到达
    int endPhase = 30;        // 最后几回合
    double endW = 20;         // 最后几回合打下一点产量的额外价值
    double endWdef = 300;     // 最后几回合守住自己一点产量的额外价值
    double fwdSlack = 4;      // 往前线送兵时允许绕的距离
    int minChunk = 30;        // 往前线送兵的最少兵数
    double keepHalf = 0.7;    // logistic：每颗星留 keepHalf × 一半上限 的兵
    int seedDist = 15;        // logistic：补给兵不到一半上限的星，最远这么远
    int minSeed = 10;         // 补给的最少兵数
    int invest = 0;           // --invest：优先投资后方的中立大星
    int investMinG = 0;       // 投资目标产量至少这么多（也至少等于自己最高产的星）
    int investMinShips = 30;  // 守军至少这么多才算"要投资"的星，便宜的交给普通任务
    int chipDist = 20;        // 磨兵的星离目标最远这么远
    double investSafe = 0.8;  // 自己到目标的距离 ≤ 这个倍数 × 对手到目标的距离
    int chipMin = 15;         // 一批磨兵至少这么多
    double frontW = 1.0;      // 投资模式：前线储备缺口按这个比例先补
    double investKeep = 0.3;  // 投资模式下进攻任务给出发星留的兵（一半上限的比例）
    double investReady = 0.8; // 上一颗投资星驻军到一半上限的这个比例，才挑下一颗
};
Params PR;
bool DEBUG = false;

// ---------------- 协议 ----------------
struct Game {
    int players = 0, n = 0, maxTurns = 0;
    long long seed = 0;
    string decay;
    int k = 0;
    vector<int> speeds;
    string growthMode = "linear";  // linear | logistic
    long long capC = 0;            // logistic：上限 = capC × 产量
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
            double c;
            cin >> g.growthMode >> c;
            g.capC = (long long)llround(c);
        } else if (tag == "planet") {
            int id, gr;
            double x, y;
            cin >> id >> x >> y >> gr;
            g.x.push_back(x);
            g.y.push_back(y);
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

// ---------------- 规则工具 ----------------
Game G;
int NP;              // 人数
vector<int> SPEEDS;  // 允许使用的速度（升序）
int MAXD = 1;        // 最大距离

static int arriveShips(long long sent, int speed, int d) {
    long long x = (long long)speed * d;
    if (G.decay == "linear") {
        long long keep = max(0LL, 1000 - (long long)G.k * x);
        return (int)(sent * keep / 1000);
    }
    return (int)(sent * pow(1 - G.k / 1000.0, (double)x) + 1e-9);
}
// 有主的星这回合产几个兵（和裁判相同）：线性 +g；logistic 按上限 K = c·g
static bool LOGI = false;
static int growAmt(long long ships, int p) {
    long long g = G.growth[p];
    if (!LOGI) return (int)g;
    long long cap = G.capC * g;
    if (ships >= cap) return 0;
    return (int)max(1LL, 4 * g * ships * (cap - ships) / (cap * cap));
}
// logistic 下每颗星"最划算"的驻军：增长最快的一半上限；线性下不限
static int halfCap(int p) { return LOGI ? (int)(G.capC * G.growth[p] / 2) : 0; }
// 从驻军 N0 起，把多出一半上限的兵随时调走，比一直按满速 g 增长晚了多少回合（线性为 0）
vector<vector<double>> delayTab;
static void buildDelay() {
    delayTab.assign(G.n, {});
    if (!LOGI) return;
    for (int p = 0; p < G.n; p++) {
        int h = halfCap(p), g = G.growth[p];
        if (g <= 0) continue;
        delayTab[p].assign(h + 1, 0);
        for (int n0 = 0; n0 <= h; n0++) {
            long long N = n0;
            int t = 0;
            while (N < h && t < 2000) N += growAmt(N, p), t++;
            delayTab[p][n0] = max(0.0, t - (double)(h - n0) / g);
        }
    }
}
static double growDelay(int p, int n0) {
    if (!LOGI || delayTab[p].empty()) return 0;
    if (n0 < 0) n0 = 0;
    if (n0 >= (int)delayTab[p].size()) return 0;
    return delayTab[p][n0];
}

static int flightT(int speed, int d) { return max(1, (d + speed - 1) / speed); }
static double keepRate(int speed, int d) { return arriveShips(1000000, speed, d) / 1e6; }

// 到达至少 a 个兵要派多少；派不到返回 -1
static int sendFor(int a, int speed, int d) {
    if (a <= 0) return 0;
    double r = keepRate(speed, d);
    if (r <= 0) return -1;
    long long s = (long long)floor(a / r) - 2;
    if (s < 1) s = 1;
    while (arriveShips(s, speed, d) < a) s++;
    while (s > 1 && arriveShips(s - 1, speed, d) >= a) s--;
    return (int)s;
}

// KB(d, t)：在 t 回合内飞完距离 d 的最慢速度的保留率（飞不到为 0）
const int KT = 80;
vector<double> kbTab;
static void buildKB() {
    kbTab.assign((MAXD + 1) * (KT + 1), 0);
    for (int d = 0; d <= MAXD; d++)
        for (int t = 0; t <= KT; t++) {
            double b = 0;
            for (int v : SPEEDS)
                if (flightT(v, d) <= t) b = max(b, keepRate(v, d));
            kbTab[d * (KT + 1) + t] = b;
        }
}
static double KB(int d, int t) {
    if (t > KT) {  // 超出表：直接算
        double b = 0;
        for (int v : SPEEDS)
            if (flightT(v, d) <= t) b = max(b, keepRate(v, d));
        return b;
    }
    return kbTab[min(d, MAXD) * (KT + 1) + max(0, t)];
}

// ---------------- 推演 ----------------
struct Arr {
    int t, owner, ships;
};

static void battle(int& owner, int& ships, const int* f) {
    int mx = -1;
    for (int i = 0; i <= NP; i++) mx = max(mx, f[i]);
    int cnt = 0, second = 0;
    bool seen = false;
    for (int i = 0; i <= NP; i++) {
        if (f[i] == mx) {
            cnt++;
            if (seen) second = max(second, f[i]);
            seen = true;
        } else
            second = max(second, f[i]);
    }
    if (cnt == 1) {
        for (int i = 0; i <= NP; i++)
            if (f[i] == mx) owner = i;
        ships = mx - second;
        return;
    }
    ships = 0;
    if (f[owner] == mx) return;
    // 并列的进攻方随机给一家；推演里悲观：先给对手
    int pick = -1;
    for (int i = 2; i <= NP; i++)
        if (f[i] == mx) {
            pick = i;
            break;
        }
    owner = pick < 0 ? 1 : pick;
}

// arrivals 按到达回合排好序；推演第 1..H 步，输出 own[0..H]、sh[0..H]
static void simulate(int p, int o0, int s0, const vector<Arr>& A, int H, int* own, int* sh) {
    int o = o0, s = s0;
    own[0] = o;
    sh[0] = s;
    size_t i = 0;
    int f[8];
    for (int t = 1; t <= H; t++) {
        if (o) s += growAmt(s, p);
        if (i < A.size() && A[i].t == t) {
            for (int j = 0; j <= NP; j++) f[j] = 0;
            f[o] += s;
            while (i < A.size() && A[i].t == t) {
                f[A[i].owner] += A[i].ships;
                i++;
            }
            battle(o, s, f);
        }
        own[t] = o;
        sh[t] = s;
    }
}

// ---------------- 决策用的状态 ----------------
struct Order {
    int src, dst, ships, speed;
};

const int HMAX = 400;
const int INF = 1 << 29;
int turnNo, R;             // R：还能结算的回合数（含本回合）
State S;
vector<vector<Arr>> arrs;  // 每颗星的到达（已知舰队 + 本回合已安排的）
vector<int> sentFrom;      // 本回合已从这颗星派出的兵
vector<int> lastArr;       // 每颗星最后一次到达是第几步
static int own_[HMAX + 2], sh_[HMAX + 2];

static void addArr(int p, Arr a) {
    auto& v = arrs[p];
    auto it = v.begin();
    while (it != v.end() && it->t <= a.t) ++it;
    v.insert(it, a);
    lastArr[p] = max(lastArr[p], a.t);
}

// 加一支我在第 T 步到达的 A 个兵后，从 T 到最后一次到达是否一直归我
static bool holds(int p, int T, int A) {
    int H = min(HMAX, max(T, lastArr[p]));
    vector<Arr> v = arrs[p];
    auto it = v.begin();
    while (it != v.end() && it->t <= T) ++it;
    v.insert(it, Arr{T, 1, A});
    simulate(p, S.owner[p], S.ships[p] - sentFrom[p], v, H, own_, sh_);
    for (int t = T; t <= H; t++)
        if (own_[t] != 1) return false;
    return true;
}

// 第 T 步至少要到达多少兵才能拿下并守住（已经守得住返回 0，怎么都不行返回 INF）
static int needAt(int p, int T) {
    if (holds(p, T, 0)) return 0;
    int hi = 64;
    while (!holds(p, T, hi)) {
        hi *= 2;
        if (hi > 200000) return INF;
    }
    int lo = 0;  // lo 不够，hi 够
    while (hi - lo > 1) {
        int m = (lo + hi) / 2;
        if (holds(p, T, m))
            hi = m;
        else
            lo = m;
    }
    return hi;
}

// 不再派兵时，从第几步起一直归我（INF：最后不归我）
static int captureTime(int p) {
    int H = min(HMAX, max(1, lastArr[p]));
    simulate(p, S.owner[p], S.ships[p] - sentFrom[p], arrs[p], H, own_, sh_);
    if (own_[H] != 1) return INF;
    int t = H;
    while (t > 0 && own_[t - 1] == 1) t--;
    return t;
}

// 自己的星：现在能拿走多少兵而一直不丢（-1：不派也会丢）
static int availOf(int p) {
    int H = min(HMAX, max(1, lastArr[p]));
    int base = S.ships[p] - sentFrom[p];
    auto ok = [&](int x) {
        simulate(p, 1, base - x, arrs[p], H, own_, sh_);
        for (int t = 0; t <= H; t++)
            if (own_[t] != 1) return false;
        return true;
    };
    if (!ok(0)) return -1;
    if (ok(base)) return base;
    int lo = 0, hi = base;  // lo 行，hi 不行
    while (hi - lo > 1) {
        int m = (lo + hi) / 2;
        if (ok(m))
            lo = m;
        else
            hi = m;
    }
    return lo;
}

// 某颗星第 T 步（不加新舰队）归谁
static int ownerAt(int p, int T) {
    int H = min(HMAX, T);
    simulate(p, S.owner[p], S.ships[p] - sentFrom[p], arrs[p], H, own_, sh_);
    return own_[H];
}

static double discSum(int a, int b) {  // sum_{t=a}^{b} gamma^t
    if (b < a) return 0;
    double g = PR.gamma;
    return (pow(g, a) - pow(g, b + 1)) / (1 - g);
}

// 跨回合的记忆
struct Expect {
    int X, turnAbs, enemy;  // 预计第 turnAbs 回合打下对手 enemy 的星 X
};
vector<Expect> expects;
vector<double> failX;     // 每颗星最近打失败了几次（带衰减）
vector<double> adapt;     // 每个对手的反扑系数
vector<double> actMax;    // 每个对手的主动程度
vector<int> lastLaunch;   // 每个对手最近一次派兵的回合

chrono::steady_clock::time_point turnStart;
static double elapsedMs() {
    return chrono::duration<double, milli>(chrono::steady_clock::now() - turnStart).count();
}

// ---------------- 每回合决策 ----------------
vector<Order> decide() {
    int n = G.n;
    turnNo = S.turn;
    R = G.maxTurns - turnNo + 1;
    arrs.assign(n, {});
    lastArr.assign(n, 0);
    sentFrom.assign(n, 0);
    for (auto& f : S.fleets) addArr(f.dst, Arr{f.left, f.owner, f.arrive});
    // 超时保险：正常每回合只要几毫秒，到不了这里
    const double turnBudget = turnNo == 1 ? 400.0 : 30.0;

    // 谁还活着
    vector<int> alive(NP + 1, 0), planetsOf(NP + 1, 0);
    for (int p = 0; p < n; p++)
        if (S.owner[p]) {
            alive[S.owner[p]] = 1;
            planetsOf[S.owner[p]]++;
        }
    for (auto& f : S.fleets) alive[f.owner] = 1;
    int aliveOpp = 0;
    for (int j = 2; j <= NP; j++) aliveOpp += alive[j];
    double deny = aliveOpp <= 1 ? PR.denyW : PR.denyW * (0.5 + 0.5 / aliveOpp);
    double killw = aliveOpp <= 1 ? PR.killW : PR.killW / aliveOpp;

    // 对手有多主动：上回合新派出的兵占总兵力的比例（带衰减的最大值）
    {
        vector<double> launched(NP + 1, 0), total(NP + 1, 0);
        for (int p = 0; p < n; p++) total[S.owner[p]] += S.ships[p];
        for (auto& f : S.fleets) {
            total[f.owner] += f.sent;
            if (f.left == flightT(f.speed, G.dist[f.src][f.dst]) - 1) launched[f.owner] += f.sent;
        }
        for (int j = 2; j <= NP; j++) {
            if (launched[j] > 0) lastLaunch[j] = turnNo;
            actMax[j] *= PR.actDecay;
            if (total[j] > 0) actMax[j] = max(actMax[j], launched[j] / total[j]);
        }
    }
    vector<double> thw(NP + 1, 1.0);   // 对手主动来打的威胁权重
    vector<double> thwD(NP + 1, 1.0);  // 对手会不会增援、反扑：最近派过兵就算会
    for (int j = 2; j <= NP; j++) {
        thw[j] = turnNo < PR.actStart ? 1.0 : min(1.0, max(PR.actMin, PR.actK * actMax[j]));
        thwD[j] = (turnNo < PR.actStart || turnNo - lastLaunch[j] <= PR.defWin) ? 1.0 : PR.actMin;
    }

    // 上回合预计打下的对手星：打下了就把反扑系数往回调，没打下就调大，并记住这颗星
    for (auto& f : failX) f *= PR.failDecay;
    {
        vector<Expect> keepE;
        for (auto& e : expects) {
            if (e.turnAbs >= turnNo) {
                keepE.push_back(e);
                continue;
            }
            if (e.turnAbs != turnNo - 1) continue;
            int o = S.owner[e.X];
            if (o == 1)
                adapt[e.enemy] = max(1.0, adapt[e.enemy] - PR.adaptDown);
            else if (o >= 2) {
                adapt[o] = min(PR.adaptMax, adapt[o] + PR.adaptUp);
                failX[e.X] += 1;
            }
        }
        expects = keepE;
    }
    if (DEBUG && turnNo % 10 == 0) {
        cerr << "turn " << turnNo << " thw/thwD/adapt";
        for (int j = 2; j <= NP; j++) cerr << ' ' << thw[j] << '/' << thwD[j] << '/' << adapt[j];
        cerr << '\n';
    }

    // 自己的星：可用兵和储备
    vector<int> avail(n, 0), reserve(n, 0), shortfall(n, 0);
    for (int p = 0; p < n; p++)
        if (S.owner[p] == 1) avail[p] = max(0, availOf(p));
    for (int p = 0; p < n; p++) {
        if (S.owner[p] != 1) continue;
        int worst = 0;
        // 不派兵时这颗星 t 回合内自己能长多少
        int cumG[41];
        {
            long long N = S.ships[p];
            cumG[0] = 0;
            for (int t = 1; t <= 40; t++) {
                int a = growAmt(N, p);
                N += a;
                cumG[t] = cumG[t - 1] + a;
            }
        }
        for (int j = 2; j <= NP; j++) {
            if (!alive[j]) continue;
            double tw = R < PR.endPhase ? max(thw[j], thwD[j]) : thw[j];
            for (int t = 1; t <= min(40, R); t++) {  // 结束以后才到的威胁不用管
                double th = 0, help = 0;
                for (int e = 0; e < n; e++)
                    if (S.owner[e] == j) th += tw * S.ships[e] * KB(G.dist[e][p], t);
                if (th <= 0) continue;
                if (t > 1)
                    for (int q = 0; q < n; q++)
                        if (q != p && S.owner[q] == 1) help += S.ships[q] * KB(G.dist[q][p], t - 1);
                double need = (LOGI ? PR.threatALogi : PR.threatA) * th - cumG[t] - PR.helpB * help;
                worst = max(worst, (int)ceil(need));
            }
        }
        reserve[p] = min(avail[p], worst);
        shortfall[p] = max(0, worst - avail[p]);  // 储备不够的部分
    }
    vector<int> availM(n);
    for (int p = 0; p < n; p++) availM[p] = avail[p] - reserve[p];
    if (DEBUG && turnNo % 5 == 0) {
        cerr << "turn " << turnNo << " ships/avail/reserve:";
        for (int p = 0; p < n; p++)
            if (S.owner[p] == 1) cerr << ' ' << p << ':' << S.ships[p] << '/' << avail[p] << '/' << reserve[p];
        cerr << '\n';
    }

    vector<Order> orders;
    auto send = [&](int s, int d, int ships, int v) {
        if (ships <= 0) return;
        orders.push_back({s, d, ships, v});
        sentFrom[s] += ships;
        addArr(d, Arr{flightT(v, G.dist[s][d]), 1, arriveShips(ships, v, G.dist[s][d])});
    };

    int tcap = min(PR.tcap, R);
    auto keep1 = [&](int d) { return keepRate(SPEEDS[0], d); };

    // ---- 投资模式（--invest）：挑一颗产量高、守军多、在自己后方的中立大星，用后方的余兵一批批磨掉守军 ----
    // 中立星不长兵，守军只减不增，所以不用一次凑齐。磨到打下以后照顾它长到一半上限，再挑下一颗。
    int investX = -1;
    if (PR.invest) {
        static int curInv = -1;
        int myMaxG = 0;
        for (int p = 0; p < n; p++)
            if (S.owner[p] == 1) myMaxG = max(myMaxG, G.growth[p]);
        auto dmin = [&](int X, bool mine) {
            int b = INF;
            for (int q = 0; q < n; q++)
                if (q != X && (mine ? S.owner[q] == 1 : S.owner[q] >= 2)) b = min(b, G.dist[q][X]);
            return b;
        };
        auto eligible = [&](int X, bool fresh) {
            if (S.owner[X] != 0 || G.growth[X] < max(PR.investMinG, myMaxG)) return false;
            if (fresh && S.ships[X] < PR.investMinShips) return false;
            for (auto& f : S.fleets)
                if (f.dst == X && f.owner >= 2) return false;  // 对手也盯上了：交还给普通任务去争
            int dm = dmin(X, true), de = dmin(X, false);
            return dm <= PR.chipDist && (de >= INF || dm <= PR.investSafe * de);
        };
        static vector<char> invested;
        if (invested.empty()) invested.assign(n, 0);
        if (curInv >= 0 && S.owner[curInv] == 1) invested[curInv] = 1;
        if (curInv >= 0 && !eligible(curInv, false)) curInv = -1;
        if (curInv < 0) {
            // 先把已经打下的投资星养到一半上限（logistic；线性下不用等）
            bool ready = true;
            for (int q = 0; q < n; q++)
                if (invested[q] && S.owner[q] == 1 && LOGI && S.ships[q] < PR.investReady * halfCap(q)) ready = false;
            double best = 0;
            for (int X = 0; X < n; X++) {
                if (!ready || !eligible(X, true)) continue;
                double sc = G.growth[X] * keep1(dmin(X, true)) / (S.ships[X] + 1.0);
                if (sc > best) best = sc, curInv = X;
            }
        }
        investX = curInv;
        if (DEBUG && investX >= 0) cerr << "turn " << turnNo << " invest " << investX << " garrison " << S.ships[investX] << '\n';
    }

    // ---- 任务循环 ----
    for (int iter = 0; iter < 40; iter++) {
        if (elapsedMs() > turnBudget) break;
        double bestScore = PR.theta;
        int bestX = -1;
        vector<pair<int, int>> bestPlan;  // (出发星, 速度)
        vector<int> bestAmt;
        double costScale = R < PR.endPhase ? max(0.05, (double)R / PR.endPhase) : 1.0;
        for (int X = 0; X < n; X++) {
            if (X == investX) continue;  // 投资目标交给下面的磨兵
            struct Cand {
                int s, v, ft;
                double keep;
            };
            vector<Cand> cands;
            for (int s = 0; s < n; s++) {
                if (s == X || S.owner[s] != 1 || availM[s] <= 0) continue;
                for (int v : SPEEDS) {
                    int d = G.dist[s][X];
                    int ft = flightT(v, d);
                    double kp = keepRate(v, d);
                    if (ft > tcap || kp <= 0) continue;
                    cands.push_back({s, v, ft, kp});
                }
            }
            if (cands.empty()) continue;
            vector<int> Ts;
            for (auto& c : cands) Ts.push_back(c.ft);
            sort(Ts.begin(), Ts.end());
            Ts.erase(unique(Ts.begin(), Ts.end()), Ts.end());
            sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
                if (a.keep != b.keep) return a.keep > b.keep;
                return a.s < b.s;
            });
            bool mineNow = S.owner[X] == 1;
            int capT = captureTime(X);
            // 守不守得住：附近对手的兵 vs 自己的兵（不含这次派出的留守）
            double enPot = 0, myPot0 = 0;
            for (int j = 2; j <= NP; j++) {
                double e = 0;
                for (int q = 0; q < n; q++)
                    if (q != X && S.owner[q] == j) e += thwD[j] * S.ships[q] * keep1(G.dist[q][X]);
                enPot = max(enPot, e);
            }
            for (int q = 0; q < n; q++)
                if (q != X && S.owner[q] == 1) myPot0 += max(0, availM[q]) * keep1(G.dist[q][X]);

            double xBest = -1e18, xScore = 0;
            vector<pair<int, int>> xPlan;
            vector<int> xAmt;
            for (int T : Ts) {
                int need = needAt(X, T);
                if (need <= 0 || need >= INF) continue;
                int ownT = ownerAt(X, T);  // 不派兵时第 T 步归谁
                // 留守：对手在 W 回合内能打来多少。平时 W = T；最后几回合，正好最后一回合到达
                // 只给对手 T-1 回合增援，提前到达则对手到结束前都能反扑
                int W = T;
                if (R < PR.endPhase) W = (T == R) ? T - 1 : max(T, R - 1);
                double E = 0;
                for (int j = 2; j <= NP; j++) {
                    if (!alive[j]) continue;
                    double e = 0;
                    for (int q = 0; q < n; q++)
                        if (q != X && S.owner[q] == j) e += thwD[j] * S.ships[q] * KB(G.dist[q][X], W);
                    E = max(E, adapt[j] * e);
                }
                double rw0 = LOGI ? PR.reactWLogi : PR.reactW;
                double rw = R < PR.endPhase ? rw0 * PR.reactEnd : rw0;
                int react = max(0, (int)ceil(rw * E));
                int want = need + react + (int)ceil(failX[X] * (PR.failK * need + PR.failC));

                // 从近到远凑兵：每颗出发星用能在 T 回合内到的最慢速度
                vector<char> used(n, 0);
                vector<pair<int, int>> plan;
                vector<int> amt;
                int got = 0, cost = 0;
                for (auto& c : cands) {
                    if (c.ft > T || used[c.s]) continue;
                    used[c.s] = 1;
                    int d = G.dist[c.s][X];
                    int cap = availM[c.s];
                    // 投资模式：不把出发星抽到一半上限的 investKeep 以下；只有守产量不低于出发星的自己的星时例外
                    if (PR.invest && LOGI && !((mineNow || ownT == 1) && G.growth[X] >= G.growth[c.s]))
                        cap = min(cap, max(0, S.ships[c.s] - sentFrom[c.s] - (int)(PR.investKeep * halfCap(c.s))));
                    int maxArr = arriveShips(cap, c.v, d);
                    if (maxArr <= 0) continue;
                    int snd = sendFor(min(maxArr, want - got), c.v, d);
                    if (snd < 0 || snd > cap) snd = cap;
                    plan.push_back({c.s, c.v});
                    amt.push_back(snd);
                    got += arriveShips(snd, c.v, d);
                    cost += snd;
                    if (got >= want) break;
                }
                if (DEBUG && R < 40 && iter == 0 && S.owner[X] >= 2)
                    cerr << "  end X=" << X << " T=" << T << " need=" << need << " react=" << react << " got=" << got << '\n';
                if (got < want) continue;

                // 收益（按兵力差）：产量 + 拆掉对手的兵 - (派出 - 留在目标上的兵)
                int g = G.growth[X];
                double prod = g * discSum(T + 1, R);
                // logistic：刚打下的星兵少、长得慢，按留下的兵算晚几回合才满速
                double prodNew = LOGI ? g * discSum(T + 1 + (int)lround(growDelay(X, max(0, got - max(0, need - 1)))), R) : prod;
                int defForce = max(0, need - 1);
                int leftover = max(0, got - defForce);
                double myPot = myPot0 + leftover;
                double fh = min(1.0, PR.holdK * myPot / (myPot + enPot + 1));
                double gain, loss;
                if (capT < INF) {
                    // 已经有舰队会拿下，这次只是提前
                    if (T >= capT) continue;
                    gain = g * discSum(T + 1, capT) * (ownT >= 2 ? 1 + deny : 1.0) * fh;
                    loss = cost - got;
                } else if (mineNow || ownT == 1) {
                    // 救自己的星（或刚打下、马上要被反扑的星）
                    gain = prod * (1 + deny) * fh;
                    loss = cost - got;
                } else if (ownT >= 2) {
                    gain = prodNew * (1 + deny) * fh + killw * defForce;
                    if (planetsOf[ownT] == 1 && S.owner[X] == ownT) gain += PR.elimBonus;
                    loss = cost - leftover;
                } else {
                    gain = prodNew * fh;
                    loss = cost - leftover;
                }
                if (R < PR.endPhase) {
                    bool defend = mineNow || ownT == 1 || (capT < INF && S.owner[X] == 1);
                    gain += g * (defend ? PR.endWdef : PR.endW) * (1 + (ownT >= 2 || defend ? deny : 0));
                }
                double net = gain - loss * costScale;
                if (net <= 0) continue;
                double score = net / (cost * costScale + 1);
                double xs = net - PR.mu * cost * costScale;
                if (xs > xBest) {
                    xBest = xs;
                    xScore = score;
                    xPlan = plan;
                    xAmt = amt;
                }
            }
            if (xBest > -1e17 && xScore > bestScore) {
                bestScore = xScore;
                bestX = X;
                bestPlan = xPlan;
                bestAmt = xAmt;
            }
        }
        if (bestX < 0) break;
        if (DEBUG) cerr << "turn " << turnNo << " mission X=" << bestX << " score=" << bestScore << '\n';
        for (size_t i = 0; i < bestPlan.size(); i++) {
            int s = bestPlan[i].first, v = bestPlan[i].second;
            if (DEBUG) cerr << "   from " << s << " n=" << bestAmt[i] << " v=" << v << " d=" << G.dist[s][bestX] << '\n';
            send(s, bestX, bestAmt[i], v);
            availM[s] -= bestAmt[i];
        }
        // 记下预计打下对手星的回合，事后核对
        int ct = captureTime(bestX);
        if (ct < INF && ct > 0) {
            int ownBefore = ownerAt(bestX, ct - 1);
            if (ownBefore >= 2) expects.push_back({bestX, turnNo + ct - 1, ownBefore});
        }
    }

    // ---- 往前线送兵：送到离对手更近、又基本顺路的最近一颗自己的星 ----
    vector<int> fd(n, INF);  // 到最近的对手星的距离
    bool anyEnemy = false;
    for (int p = 0; p < n; p++) {
        if (S.owner[p] != 1) continue;
        for (int e = 0; e < n; e++)
            if (S.owner[e] >= 2) {
                fd[p] = min(fd[p], G.dist[p][e]);
                anyEnemy = true;
            }
    }
    // logistic：每颗星留一半上限（长得最快）的兵，多出来的才往外送，先补给附近兵不到一半上限的自己的星
    auto keepOf = [&](int p) { return LOGI ? (int)(PR.keepHalf * halfCap(p)) : 0; };
    auto surplus = [&](int p) { return min(availM[p], max(0, S.ships[p] - sentFrom[p] - keepOf(p))); };
    if (LOGI && R > 5 && PR.seedDist > 0) {
        int v = SPEEDS[0];
        vector<long long> proj(n, 0);  // 自己的星：现有驻军 + 自己正飞过来的兵
        for (int q = 0; q < n; q++) {
            if (S.owner[q] != 1) continue;
            proj[q] = S.ships[q] - sentFrom[q];
            for (auto& a : arrs[q])
                if (a.owner == 1) proj[q] += a.ships;
        }
        for (int p = 0; p < n; p++) {
            if (S.owner[p] != 1) continue;
            int sp = surplus(p);
            while (sp >= PR.minSeed) {
                int best = -1;
                double bv = 0;
                for (int q = 0; q < n; q++) {
                    if (q == p || S.owner[q] != 1 || G.dist[p][q] > PR.seedDist) continue;
                    long long def = keepOf(q) - proj[q];
                    if (def < PR.minSeed) continue;
                    double val = G.growth[q] * keep1(G.dist[p][q]) / (1.0 + G.dist[p][q]);
                    if (val > bv) bv = val, best = q;
                }
                if (best < 0) break;
                int d = G.dist[p][best];
                int need = sendFor((int)(keepOf(best) - proj[best]), v, d);
                int amt = need < 0 ? sp : min(sp, need);
                send(p, best, amt, v);
                proj[best] += arriveShips(amt, v, d);
                availM[p] -= amt;
                sp -= amt;
            }
        }
    }
    if (investX >= 0 && R > 5) {
        // 后方的星（离投资目标比离对手近）把余兵送去磨守军；磨穿后到的兵就是新星的驻军。
        // 前线有星储备不够时，先补前线（只算自己正飞过去的兵还没补上的部分）
        int v = SPEEDS[0];
        vector<long long> need(n, 0);
        for (int q = 0; q < n; q++) {
            if (S.owner[q] != 1 || shortfall[q] <= 0) continue;
            long long inc = 0;
            for (auto& a : arrs[q])
                if (a.owner == 1) inc += a.ships;
            need[q] = max(0LL, (long long)(PR.frontW * shortfall[q]) - inc);
        }
        for (int p = 0; p < n; p++) {
            if (S.owner[p] != 1) continue;
            int d = G.dist[p][investX];
            if (d > PR.chipDist || d >= fd[p]) continue;
            int sp = surplus(p);
            while (sp >= PR.chipMin) {
                int best = -1;
                for (int q = 0; q < n; q++)
                    if (q != p && need[q] > 0 && G.dist[p][q] <= PR.chipDist && (best < 0 || need[q] > need[best])) best = q;
                if (best < 0) break;
                int dq = G.dist[p][best];
                int want = sendFor((int)need[best], v, dq);
                int amt = want < 0 ? sp : min(sp, want);
                send(p, best, amt, v);
                need[best] -= arriveShips(amt, v, dq);
                availM[p] -= amt;
                sp -= amt;
            }
            if (sp < PR.chipMin) continue;
            send(p, investX, sp, v);
            availM[p] -= sp;
        }
    }
    if (anyEnemy && R > 5) {
        int v = SPEEDS[0];
        for (int p = 0; p < n; p++) {
            if (S.owner[p] != 1) continue;
            int sp = surplus(p);
            if (sp < PR.minChunk) continue;
            int best = -1;
            long long bestKey = 0;
            for (int q = 0; q < n; q++) {
                if (q == p || S.owner[q] != 1 || fd[q] >= fd[p]) continue;
                if (G.dist[p][q] + fd[q] > fd[p] + PR.fwdSlack) continue;
                long long key = (long long)G.dist[p][q] * 1000 + fd[q];
                if (best < 0 || key < bestKey) bestKey = key, best = q;
            }
            if (best < 0 && PR.invest) {
                // 投资模式：后方大星不顺路也要把余兵送出去，送到离对手更近的最近一颗自己的星
                for (int q = 0; q < n; q++) {
                    if (q == p || S.owner[q] != 1 || fd[q] >= fd[p]) continue;
                    long long key = (long long)G.dist[p][q] * 1000 + fd[q];
                    if (best < 0 || key < bestKey) bestKey = key, best = q;
                }
            }
            if (best >= 0) {
                send(p, best, sp, v);
                availM[p] -= sp;
            }
        }
    }

    // 合并同样的指令
    map<tuple<int, int, int>, int> merged;
    for (auto& o : orders) merged[make_tuple(o.src, o.dst, o.speed)] += o.ships;
    vector<Order> out;
    for (auto& kv : merged) out.push_back({get<0>(kv.first), get<1>(kv.first), kv.second, get<2>(kv.first)});
    return out;
}

static void setParam(const string& k, double v) {
    struct {
        const char* name;
        double* d;
        int* i;
    } tab[] = {
        {"gamma", &PR.gamma, nullptr},         {"theta", &PR.theta, nullptr},
        {"mu", &PR.mu, nullptr},               {"holdK", &PR.holdK, nullptr},
        {"denyW", &PR.denyW, nullptr},         {"killW", &PR.killW, nullptr},
        {"elimBonus", &PR.elimBonus, nullptr}, {"reactW", &PR.reactW, nullptr},
        {"reactWLogi", &PR.reactWLogi, nullptr},
        {"reactEnd", &PR.reactEnd, nullptr},   {"adaptUp", &PR.adaptUp, nullptr},
        {"adaptDown", &PR.adaptDown, nullptr}, {"adaptMax", &PR.adaptMax, nullptr},
        {"failDecay", &PR.failDecay, nullptr}, {"failK", &PR.failK, nullptr},
        {"failC", &PR.failC, nullptr},         {"threatA", &PR.threatA, nullptr},
        {"helpB", &PR.helpB, nullptr},
        {"threatALogi", &PR.threatALogi, nullptr},         {"actDecay", &PR.actDecay, nullptr},
        {"actK", &PR.actK, nullptr},           {"actMin", &PR.actMin, nullptr},
        {"actStart", nullptr, &PR.actStart},   {"defWin", nullptr, &PR.defWin},
        {"tcap", nullptr, &PR.tcap},           {"endPhase", nullptr, &PR.endPhase},
        {"endW", &PR.endW, nullptr},           {"endWdef", &PR.endWdef, nullptr},
        {"fwdSlack", &PR.fwdSlack, nullptr},   {"minChunk", nullptr, &PR.minChunk},
        {"keepHalf", &PR.keepHalf, nullptr},   {"seedDist", nullptr, &PR.seedDist},
        {"minSeed", nullptr, &PR.minSeed},
        {"invest", nullptr, &PR.invest},       {"investMinG", nullptr, &PR.investMinG},
        {"investMinShips", nullptr, &PR.investMinShips}, {"chipDist", nullptr, &PR.chipDist},
        {"investSafe", &PR.investSafe, nullptr}, {"chipMin", nullptr, &PR.chipMin},
        {"investReady", &PR.investReady, nullptr}, {"investKeep", &PR.investKeep, nullptr},
        {"frontW", &PR.frontW, nullptr},
    };
    for (auto& e : tab)
        if (k == e.name) {
            if (e.d) *e.d = v;
            if (e.i) *e.i = (int)v;
            return;
        }
    cerr << "rival: 不认识的参数 " << k << '\n';
}

int main(int argc, char** argv) {
    ios::sync_with_stdio(false);
    int fixedSpeed = 0;
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "--debug")
            DEBUG = true;
        else if (a == "--invest")
            PR.invest = 1;
        else if (a == "--fixed-speed" && i + 1 < argc)
            fixedSpeed = atoi(argv[++i]);
        else if (a == "--p" && i + 1 < argc) {
            string kv = argv[++i];
            auto eq = kv.find('=');
            if (eq != string::npos) setParam(kv.substr(0, eq), atof(kv.substr(eq + 1).c_str()));
        }
    }
    if (!readInit(G)) return 0;
    NP = G.players;
    SPEEDS = G.speeds;
    sort(SPEEDS.begin(), SPEEDS.end());
    if (fixedSpeed > 0) {
        // 只用这一档；规则里没有这一档就用最接近的
        int pick = SPEEDS.empty() ? fixedSpeed : SPEEDS[0];
        for (int v : SPEEDS)
            if (abs(v - fixedSpeed) < abs(pick - fixedSpeed)) pick = v;
        if (pick != fixedSpeed) cerr << "rival: 规则里没有速度 " << fixedSpeed << "，改用 " << pick << '\n';
        SPEEDS = {pick};
    }
    for (auto& row : G.dist)
        for (int d : row) MAXD = max(MAXD, d);
    LOGI = G.growthMode == "logistic" && G.capC > 0;
    buildKB();
    buildDelay();
    failX.assign(G.n, 0);
    adapt.assign(NP + 1, 1.0);
    actMax.assign(NP + 1, 0);
    lastLaunch.assign(NP + 1, -1000);
    while (true) {
        if (!readTurn(S)) break;
        turnStart = chrono::steady_clock::now();
        vector<Order> os = decide();
        for (const Order& o : os) cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        cout << "go" << endl;
    }
    return 0;
}
