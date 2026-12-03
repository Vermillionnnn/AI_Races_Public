// 星球争夺对战程序
//
// 思路（全部只用公开信息：每颗星归属/驻军、所有在飞舰队及其到达兵力/回合）：
//  1. 每回合把当前局面连同「本回合已决定的指令」一起，向前做一次确定性推演
//     （产兵 -> 飞行 -> 战斗），得到每个 (回合 t, 星球 p) 上各方在战斗中的兵力分布。
//     推演以「对手不再下新指令」为基准，用来估算到达时目标星上会有多少守军、
//     以及我方哪些星球会在何时被攻下。
//  2. 依据推演结果做贪心：对每个 (出发星 s, 目标星 d, 速度 v) 估计，若我在
//     到达回合 t 向 d 投入兵力，能否赢下这场战斗、需要多少兵、值不值。
//     用「收益 / 花费」排序，逐个下指令；每下一条就重新推演，因此多源合围、
//     防守增援、抢在被攻下前把兵撤出等都能自然体现。
//  3. 速度、兵力都按损耗公式实算，只派「刚好够赢 + 安全余量」的兵，避免浪费。

#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

using namespace std;
typedef long long ll;

// ---- 可调参数 ----
static const double W_ENEMY   = 1.35;   // 抢对手的星比占中立的星更值钱（还削弱对手名次）
static const double W_DEFENSE = 2.20;   // 保住自己的星 / 增援，权重更高
static const double DEF_EXTRA = 1.40;   // 防守目标再额外加权
static const ll     MARGIN_MIN  = 3;    // 到达兵力的最小安全余量
static const double MARGIN_FRAC = 0.10; // 余量按对方兵力再加一小比例
static const double TIME_DECAY  = 0.12; // 越晚到达，收益打折（早期产能会滚雪球，抢占要快）
static const double TIME_DECAY_CONTEST = 0.22; // 争夺区更看重速度
static const double INPROGRESS = 4.0;   // 已经在合围/增援的战斗，优先补完（形成同回合合围）
static const double STOP_FRAC  = 0.04;  // 收益低于首轮最佳的一定比例就收手
static const double ELIM_MULT  = 2.5;   // 对手快被打光时，抢其星球收益放大
static const double RESERVE_PER_G = 6;  // 每颗星至少留 6*g 兵（约 0.3 上限），保证持续产兵
static const double MIN_FRAC   = 0.30;  // 进攻兵力至少达到所需兵力的这个比例，避免送死的小股部队
static const int    MAX_ITER   = 60;    // 每回合最多下多少轮决策

static const int MO = 8; // 主人编号上限（0 中立，1 自己，2..  对手），足够容纳 4 人

struct Game {
    int players = 0, n = 0, maxTurns = 0;
    ll seed = 0;
    string decay = "linear";
    int k = 15;
    vector<int> speeds;
    vector<double> x, y;
    vector<int> g;
    vector<vector<int>> dist;
    string growthType = "logistic";
    int capC = 20;
    int maxDist = 1;
};

struct Fleet { int owner, src, dst, speed, left; ll arrive; };
struct State { int turn = 0; vector<int> owner; vector<ll> ships; vector<Fleet> fleets; };
struct Order { int src, dst, v; ll sent; };

bool readInit(Game& G) {
    string tag;
    while (cin >> tag) {
        if (tag == "init") {
            cin >> G.players >> G.n >> G.maxTurns >> G.seed;
            G.x.assign(G.n, 0); G.y.assign(G.n, 0); G.g.assign(G.n, 0);
            G.dist.assign(G.n, vector<int>(G.n, 0));
        } else if (tag == "rules") {
            cin >> G.decay >> G.k;
            string rest; getline(cin, rest);
            istringstream ss(rest); int v;
            while (ss >> v) G.speeds.push_back(v);
        } else if (tag == "growth") {
            cin >> G.growthType >> G.capC;
        } else if (tag == "planet") {
            int id, gr; double xx, yy;
            cin >> id >> xx >> yy >> gr;
            if (id >= 0 && id < G.n) { G.x[id] = xx; G.y[id] = yy; G.g[id] = gr; }
        } else if (tag == "dist") {
            int id; cin >> id;
            if (id >= 0 && id < G.n)
                for (int j = 0; j < G.n; j++) cin >> G.dist[id][j];
        } else if (tag == "end") {
            for (int i = 0; i < G.n; i++)
                for (int j = 0; j < G.n; j++) G.maxDist = max(G.maxDist, G.dist[i][j]);
            return true;
        }
    }
    return false;
}

bool readTurn(State& s, int n) {
    s = State();
    s.owner.assign(n, 0); s.ships.assign(n, 0);
    string tag;
    while (cin >> tag) {
        if (tag == "turn") cin >> s.turn;
        else if (tag == "p") { int id, o; ll sh; cin >> id >> o >> sh;
            if (id >= 0 && id < n) { s.owner[id] = o; s.ships[id] = sh; } }
        else if (tag == "f") { Fleet f; ll sent;
            cin >> f.owner >> f.src >> f.dst >> sent >> f.arrive >> f.speed >> f.left;
            s.fleets.push_back(f); }
        else if (tag == "go") return true;
    }
    return false;
}

// 出发 sent 个兵、速度 v、距离 d，到达时剩几个
ll arriveF(const Game& G, ll sent, int v, int d) {
    ll x = (ll)v * d;
    if (G.decay == "exp") {
        double a = pow(1.0 - (double)G.k / 1000.0, (double)x);
        return (ll)((double)sent * a + 1e-9);
    }
    ll keep = 1000LL - (ll)G.k * x;
    if (keep < 0) keep = 0;
    return sent * keep / 1000LL;
}

// 送出不超过 maxSent 的兵，到达兵力至少达到 F 的最少出发兵力；做不到返回 -1
ll minSent(const Game& G, ll F, int v, int d, ll maxSent) {
    if (maxSent < 1) return -1;
    if (arriveF(G, maxSent, v, d) < F) return -1;
    ll lo = 1, hi = maxSent;
    while (lo < hi) {
        ll mid = (lo + hi) / 2;
        if (arriveF(G, mid, v, d) >= F) hi = mid; else lo = mid + 1;
    }
    return lo;
}

int flightTurn(int v, int d) { int t = (d + v - 1) / v; return t < 1 ? 1 : t; }

ll growShips(const Game& G, ll ships, int gr) {
    if (G.growthType == "linear") return gr;
    if (gr <= 0) return 0;
    ll K = (ll)G.capC * gr;
    if (ships >= K) return 0;
    ll val = (4LL * gr * ships * (K - ships)) / (K * K);
    return val < 1 ? 1 : val;
}

// 一次确定性推演。simShips = 当前驻军减去本回合已决定派出的兵。
// orders = 本回合已决定的指令（作为我方在飞舰队加入）。
// 输出 force/myBase/enemyMax/ownBefore，下标 idx(t,p)=t*N+p。
void simulate(const Game& G, const State& s, const vector<Order>& orders,
              const vector<ll>& simShips, int H,
              vector<array<ll, MO>>& force,
              vector<array<ll, MO>>& arr,
              vector<ll>& myBase, vector<ll>& enemyMax, vector<int>& ownBefore) {
    int N = G.n;
    fill(force.begin(), force.end(), array<ll, MO>{});
    fill(arr.begin(), arr.end(), array<ll, MO>{});

    for (const Fleet& f : s.fleets)
        if (f.left >= 1 && f.left <= H && f.owner >= 0 && f.owner < MO && f.dst >= 0 && f.dst < N)
            arr[(size_t)f.left * N + f.dst][f.owner] += f.arrive;
    for (const Order& o : orders) {
        int t = flightTurn(o.v, G.dist[o.src][o.dst]);
        if (t <= H) arr[(size_t)t * N + o.dst][1] += arriveF(G, o.sent, o.v, G.dist[o.src][o.dst]);
    }

    vector<int> curO = s.owner;
    vector<ll> curS = simShips;

    for (int t = 1; t <= H; t++) {
        for (int p = 0; p < N; p++)
            if (curO[p] != 0) curS[p] += growShips(G, curS[p], G.g[p]);

        for (int p = 0; p < N; p++) {
            size_t id = (size_t)t * N + p;
            int io = curO[p];
            ownBefore[id] = io;
            array<ll, MO>& F = force[id];
            array<ll, MO>& A = arr[id];
            F[io] += curS[p];                 // 原主驻军（已产兵）
            bool anyArr = false;
            for (int o = 0; o < MO; o++)
                if (A[o] != 0) { F[o] += A[o]; anyArr = true; }

            myBase[id] = F[1];
            ll em = 0;
            for (int o = 0; o < MO; o++) if (o != 1) em = max(em, F[o]);
            enemyMax[id] = em;

            if (anyArr) {
                // 收集参战各方兵力（含并列），按引擎规则结算
                ll top = 0;
                for (int o = 0; o < MO; o++) top = max(top, F[o]);
                vector<ll> vals;
                for (int o = 0; o < MO; o++)
                    if (o == io || A[o] != 0) vals.push_back(F[o]);
                sort(vals.begin(), vals.end(), greater<ll>());
                ll second = vals.size() > 1 ? vals[1] : 0;
                int tied = 0, minTied = MO, winner = -1; bool oldTied = false;
                for (int o = 0; o < MO; o++)
                    if ((o == io || A[o] != 0) && F[o] == top) {
                        tied++; minTied = min(minTied, o);
                        if (o == io) oldTied = true;
                    }
                if (tied == 1) winner = minTied;
                else winner = oldTied ? io : minTied;
                ll leftover = (tied == 1) ? (top - second) : 0;
                curO[p] = winner;
                curS[p] = leftover;
            }
        }
    }
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game G;
    if (!readInit(G)) return 0;

    int N = G.n;
    State s;
    while (readTurn(s, N)) {
        int H = max(60, 0);
        for (const Fleet& f : s.fleets) H = max(H, f.left + 2);
        H = max(H, G.maxDist + 2);
        H = min(H, G.maxTurns - s.turn + 1);
        H = min(H, 110);
        if (H < 1) H = 1;

        size_t SZ = (size_t)(H + 1) * N;
        vector<array<ll, MO>> force(SZ), arr(SZ);
        vector<ll> myBase(SZ, 0), enemyMax(SZ, 0);
        vector<int> ownBefore(SZ, 0);
        vector<double> worth(SZ, 0.0);
        vector<ll> need(SZ, 0);
        vector<ll> achievable(SZ, 0);

        // 对手目前占几颗星（判断是不是快要被打光）
        vector<int> enemyHoldings(G.players + 1, 0);
        for (int p = 0; p < N; p++)
            if (s.owner[p] >= 2 && s.owner[p] <= G.players) enemyHoldings[s.owner[p]]++;

        // 争夺区：离对手星不比我方更远的星，容易被对手抢，加余量、更求快
        vector<char> contested(N, 0);
        for (int p = 0; p < N; p++) {
            int myNear = 1 << 29, enNear = 1 << 29;
            for (int q = 0; q < N; q++) {
                if (s.owner[q] == 1) myNear = min(myNear, G.dist[q][p]);
                else if (s.owner[q] >= 2) enNear = min(enNear, G.dist[q][p]);
            }
            if (enNear <= myNear + 4) contested[p] = 1;
        }

        vector<Order> orders;
        vector<ll> simShips = s.ships;           // 起点驻军（后面按已派出的兵扣减）
        vector<int> chosenTurn(N, -1);           // 进攻目标锁定一个到达回合，避免同星用不同速度重复派兵
        vector<ll> reserve(N, 0);
        for (int p = 0; p < N; p++) reserve[p] = (ll)(RESERVE_PER_G * G.g[p]);
        double firstBest = -1.0;

        for (int iter = 0; iter < MAX_ITER; iter++) {
            simulate(G, s, orders, simShips, H, force, arr, myBase, enemyMax, ownBefore);

            // 每颗星本回合还能派出的兵（留足增长所需的驻军）
            vector<ll> spare(N, 0);
            for (int p = 0; p < N; p++)
                if (s.owner[p] == 1) spare[p] = max(0LL, simShips[p] - reserve[p]);

            // 每个 (t,p) 的所需兵力与收益
            for (int t = 1; t <= H; t++) {
                for (int p = 0; p < N; p++) {
                    size_t id = (size_t)t * N + p;
                    ll mb = myBase[id], em = enemyMax[id];
                    ll marg = MARGIN_MIN + (ll)(MARGIN_FRAC * em);
                    if (contested[p]) marg += 3 + (ll)(0.25 * em);
                    need[id] = em + marg + 1 - mb;
                    double remaining = (double)max(1, G.maxTurns - s.turn - t + 2);
                    int ob = ownBefore[id];
                    double base = (G.g[p] == 0 ? 1.0 : (G.g[p] + 0.5)) * remaining;
                    double mult = (ob == 0) ? 1.0 : (ob >= 2 ? W_ENEMY : W_DEFENSE);
                    double w = base * mult;
                    if (ob >= 2 && ob <= G.players && enemyHoldings[ob] <= 1) w *= ELIM_MULT;
                    worth[id] = w;
                }
            }

            // 防守：我目前占有的星，找出最早会被攻下的回合 Te，记录缺口与收益
            vector<int>   defTe(N, -1);
            vector<ll>    defNeed(N, 0);
            vector<double> defWorth(N, 0.0);
            for (int d = 0; d < N; d++) {
                if (s.owner[d] != 1) continue;
                for (int t = 1; t <= H; t++) {
                    size_t id = (size_t)t * N + d;
                    if (need[id] > 0) {
                        defTe[d] = t; defNeed[d] = need[id];
                        defWorth[d] = worth[id] * DEF_EXTRA;
                        break;
                    }
                }
            }

            double bestScore = 0.0;
            int bsrc = -1, bdst = -1, bv = -1, bt = -1;
            ll bsent = 0;
            bool bOffense = false;

            for (int src = 0; src < N; src++) {
                if (spare[src] < 1) continue;
                for (int d = 0; d < N; d++) {
                    if (d == src) continue;
                    bool mine = (s.owner[d] == 1);
                    int dd = G.dist[src][d];
                    for (int v : G.speeds) {
                        int t = flightTurn(v, dd);
                        if (t < 1 || t > H) continue;
                        if (!mine && chosenTurn[d] >= 0 && chosenTurn[d] != t) continue;
                        size_t id = (size_t)t * N + d;
                        ll nv; double w; bool offense;
                        if (mine && defTe[d] >= 0 && t <= defTe[d]) {
                            // 增援：可提前到达（成为驻军后再长兵），按 Te 处的缺口补
                            nv = defNeed[d]; w = defWorth[d]; offense = false;
                        } else {
                            nv = need[id]; w = worth[id]; offense = (ownBefore[id] != 1);
                        }
                        if (nv <= 0) continue;
                        ll maxForce = arriveF(G, spare[src], v, dd);
                        if (maxForce < 1) continue;
                        ll Ftarget = min(nv, maxForce);
                        ll sent = minSent(G, Ftarget, v, dd, spare[src]);
                        if (sent < 1) continue;
                        ll F = arriveF(G, sent, v, dd);
                        double frac = min(1.0, (double)F / (double)nv);
                        // 进攻必须能单独打赢，否则是送死的小股部队（"满天星"上尤其关键）；
                        // 防守增援允许部分抵达（削减对方余兵也有用）。
                        if (offense && frac < MIN_FRAC) continue;
                        double score = w * frac / (double)(sent + 1);
                        score /= (1.0 + (contested[d] ? TIME_DECAY_CONTEST : TIME_DECAY) * t);
                        if (myBase[id] > 0 || !offense) score *= INPROGRESS;
                        if (score > bestScore) {
                            bestScore = score; bsrc = src; bdst = d; bv = v; bt = t;
                            bsent = sent; bOffense = offense;
                        }
                    }
                }
            }

            if (bsrc < 0) break;
            if (firstBest < 0) firstBest = bestScore;
            else if (bestScore < firstBest * STOP_FRAC) break;

            orders.push_back({bsrc, bdst, bv, bsent});
            if (bOffense && chosenTurn[bdst] < 0) chosenTurn[bdst] = bt;
            simShips[bsrc] -= bsent;
            if (orders.size() > 400) break;
        }

        for (const Order& o : orders)
            cout << o.src << ' ' << o.dst << ' ' << o.sent << ' ' << o.v << '\n';
        cout << "go" << endl;
    }
    return 0;
}
