// 星球争夺陪练。各回合从有兵的己方星球中随机出兵，目标、兵力和速度由开局种子决定。

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

using Ships = long long;
constexpr int self = 1;

struct Game {
    int count = 0, maxTurns = 0, k = 0;
    std::int64_t seed = 0;
    bool linear = true;
    std::vector<int> speeds, growth;
    std::vector<std::vector<int>> distance;
};

struct Planet {
    int owner;
    Ships ships;
};

struct Fleet {
    int owner, target, eta;
    Ships ships;
};

struct Turn {
    int number = 0;
    std::vector<Planet> planets;
    std::vector<Fleet> fleets;
};

struct Order {
    int source, target;
    Ships ships;
    int speed;
};

bool readGame(Game& game) {
    std::string tag;
    while (std::cin >> tag) {
        if (tag == "init") {
            int players;
            std::cin >> players >> game.count >> game.maxTurns >> game.seed;
            game.growth.resize(game.count);
            game.distance.assign(game.count, std::vector<int>(game.count));
        } else if (tag == "rules") {
            std::string decay, rest;
            std::cin >> decay >> game.k;
            game.linear = decay == "linear";
            std::getline(std::cin, rest);
            std::istringstream speeds(rest);
            for (int speed; speeds >> speed;) game.speeds.push_back(speed);
        } else if (tag == "planet") {
            int id;
            double x, y;
            std::cin >> id >> x >> y >> game.growth[id];
        } else if (tag == "dist") {
            int id;
            std::cin >> id;
            for (int& d : game.distance[id]) std::cin >> d;
        } else if (tag == "end") {
            return true;
        }
    }
    return false;
}

bool readTurn(Turn& turn, int count) {
    turn.planets.resize(count);
    turn.fleets.clear();
    std::string tag;
    while (std::cin >> tag) {
        if (tag == "turn") {
            std::cin >> turn.number;
        } else if (tag == "p") {
            int id;
            std::cin >> id >> turn.planets[id].owner >> turn.planets[id].ships;
        } else if (tag == "f") {
            Fleet fleet;
            int source, speed;
            Ships sent;
            std::cin >> fleet.owner >> source >> fleet.target >> sent
                     >> fleet.ships >> speed >> fleet.eta;
            turn.fleets.push_back(fleet);
        } else if (tag == "go") {
            return true;
        }
    }
    return false;
}

void sendOrders(const std::vector<Order>& orders) {
    for (const Order& o : orders)
        std::cout << o.source << ' ' << o.target << ' ' << o.ships << ' ' << o.speed << '\n';
    std::cout << "go" << std::endl;
}

class RandomBot {
public:
    explicit RandomBot(const Game& game) : game_(game), rng_(game.seed) {}

    std::vector<Order> decide(const Turn& turn) {
        std::vector<Order> orders;
        if (game_.count < 2 || game_.speeds.empty()) return orders;
        std::vector<int> sources;
        for (int id = 0; id < game_.count; ++id) {
            if (turn.planets[id].owner == self && turn.planets[id].ships > 0)
                sources.push_back(id);
        }
        if (sources.empty()) return orders;
        int count = 1 + draw(std::min<std::size_t>(3, sources.size()));
        for (int i = 0; i < count; ++i) {
            int j = i + draw(sources.size() - i);
            std::swap(sources[i], sources[j]);
            int source = sources[i];
            int target = draw(game_.count - 1);
            if (target >= source) ++target;
            Ships sent = 1 + draw(turn.planets[source].ships);
            int speed = game_.speeds[draw(game_.speeds.size())];
            orders.push_back({source, target, sent, speed});
        }
        return orders;
    }

private:
    std::uint64_t draw(std::uint64_t size) {
        // 拒绝会造成取模偏差的区间，随机序列不依赖标准库的分布实现。
        const std::uint64_t cutoff = (std::uint64_t{0} - size) % size;
        std::uint64_t value;
        do {
            value = rng_();
        } while (value < cutoff);
        return value % size;
    }

    const Game& game_;
    std::mt19937_64 rng_;
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    Game game;
    if (!readGame(game)) return 0;
    RandomBot bot(game);
    Turn turn;
    while (readTurn(turn, game.count)) sendOrders(bot.decide(turn));
}
