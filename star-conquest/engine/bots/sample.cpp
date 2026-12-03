// 示例选手：演示协议怎么读写，策略很简单，不是陪练。
//
// 每回合：对每颗自己的星，挑一个"产量 ÷ (要派的兵 + 距离)"最划算、派得起的目标，
// 用中档速度派刚好够占领的兵。不防守、不看敌方舰队。
//
// 读协议的部分（Game、State、readInit、readTurn、arrive、flightTurns）可以直接拿去用。
//
// 编译：g++ -O2 -std=c++17 -o temp/star-conquest/bin/sample star-conquest/engine/bots/sample.cpp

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

// 读一回合，输入结束返回 false。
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

int arrive(const Game& g, int sent, int speed, int dist) {
    long long x = (long long)speed * dist;
    if (g.decay == "linear") {
        long long keep = max(0LL, 1000 - (long long)g.k * x);
        return (int)(sent * keep / 1000);
    }
    return (int)(sent * pow(1 - g.k / 1000.0, (double)x) + 1e-9);
}

int flightTurns(int speed, int dist) { return max(1, (dist + speed - 1) / speed); }

struct Order {
    int src, dst, ships, speed;
};

vector<Order> decide(const Game& g, const State& s) {
    vector<int> sp = g.speeds;
    sort(sp.begin(), sp.end());
    int speed = sp[sp.size() / 2];
    vector<int> coming(g.n, 0), left = s.ships;
    for (const Fleet& f : s.fleets)
        if (f.owner == 1) coming[f.dst] += f.arrive;
    vector<Order> orders;
    for (int src = 0; src < g.n; src++) {
        if (s.owner[src] != 1) continue;
        double bestScore = -1;
        int bestDst = -1, bestSent = 0;
        for (int dst = 0; dst < g.n; dst++) {
            if (s.owner[dst] == 1 || dst == src) continue;
            int d = g.dist[src][dst];
            int need = s.ships[dst] + 1 - coming[dst];
            if (s.owner[dst] != 0) need += g.growth[dst] * flightTurns(speed, d);
            if (need <= 0) continue;
            int sent = need;
            while (sent <= left[src] && arrive(g, sent, speed, d) < need) sent++;
            if (sent > left[src]) continue;
            double score = (double)g.growth[dst] / (sent + d);
            if (score > bestScore) bestScore = score, bestDst = dst, bestSent = sent;
        }
        if (bestDst >= 0) {
            orders.push_back({src, bestDst, bestSent, speed});
            left[src] -= bestSent;
            coming[bestDst] += arrive(g, bestSent, speed, g.dist[src][bestDst]);
        }
    }
    return orders;
}

int main() {
    ios::sync_with_stdio(false);
    Game g;
    if (!readInit(g)) return 0;
    State s;
    while (readTurn(s)) {
        for (const Order& o : decide(g, s))
            cout << o.src << ' ' << o.dst << ' ' << o.ships << ' ' << o.speed << '\n';
        cout << "go" << endl;  // endl 会 flush
    }
    return 0;
}
