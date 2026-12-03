// 星球争夺陪练。逐条选取单星进攻，兵力占优时集中一次常规出兵收尾。

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using Ships = long long;
constexpr int neutral = 0;
constexpr int self = 1;
constexpr int factions = 5;

// 结算顺序为先扣出发兵，再按这一刻的驻军产兵。
// 小状态空间用倍增表精确跳过连续的产兵回合。
class GrowthCurve {
public:
    GrowthCurve(int rate, bool logistic, Ships capacity)
        : rate_(rate), logistic_(logistic), cap_(capacity * rate) {
        if (!logistic_ || cap_ <= 0 || cap_ > 8192) return;
        int size = static_cast<int>(cap_) + 1;
        Step base{std::vector<int>(size), std::vector<int>(size)};
        for (int n = 0; n < size; ++n) {
            base.forward[n] = static_cast<int>(next(n));
            // 对所有较大的驻军也必须成立，才可以安全地把剩余兵派出去。
            if (base.forward[n] < cap_) base.inverse[base.forward[n] + 1] = n + 1;
        }
        for (int wanted = 1; wanted < size; ++wanted)
            base.inverse[wanted] = std::max(base.inverse[wanted], base.inverse[wanted - 1]);
        steps_.push_back(std::move(base));
        for (Ships span = 1; span < cap_; span *= 2) {
            const Step& shorter = steps_.back();
            Step longer{std::vector<int>(size), std::vector<int>(size)};
            for (int n = 0; n < size; ++n) {
                int supplied = shorter.forward[n];
                longer.forward[n] = supplied >= cap_ ? supplied : shorter.forward[supplied];
                longer.inverse[n] = shorter.inverse[shorter.inverse[n]];
            }
            steps_.push_back(std::move(longer));
        }
    }

    Ships next(Ships ships) const {
        if (!logistic_) return ships + rate_;
        if (ships >= cap_) return ships;
        if (!steps_.empty()) return steps_.front().forward[ships];
        return ships + std::max(Ships{1}, 4LL * rate_ * ships * (cap_ - ships) / (cap_ * cap_));
    }

    Ships advance(Ships ships, int turns) const {
        if (!logistic_) return ships + Ships{rate_} * turns;
        if (ships >= cap_ || turns == 0) return ships;
        if (!steps_.empty()) {
            std::size_t bit = 0;
            for (; bit < steps_.size() && turns != 0 && ships < cap_; ++bit, turns >>= 1)
                if (turns & 1) ships = steps_[bit].forward[ships];
            // 每回合至少增长 1，最后一层已经覆盖任何低于上限的驻军。
            if (turns > 0 && ships < cap_) ships = steps_.back().forward[ships];
            return ships;
        }
        for (; turns > 0 && ships < cap_; --turns) ships = next(ships);
        return ships;
    }

    Ships minimum(Ships wanted, int turns) const {
        if (wanted <= 0) return 0;
        if (!logistic_) return std::max(Ships{0}, wanted - Ships{rate_} * turns);
        if (wanted > cap_ || turns == 0) return wanted;
        if (!steps_.empty()) {
            std::size_t bit = 0;
            for (; bit < steps_.size() && turns != 0; ++bit, turns >>= 1)
                if (turns & 1) wanted = steps_[bit].inverse[wanted];
            return turns > 0 ? steps_.back().inverse[wanted] : wanted;
        }

        // 大容量走同样的逐回合公式。c >= 4 时增长后的驻军对增长前的驻军单调。
        if (rate_ * 4LL > cap_) return wanted;
        Ships low = 0, high = wanted;
        while (low != high) {
            Ships mid = low + (high - low) / 2;
            if (advance(mid, turns) >= wanted) high = mid;
            else low = mid + 1;
        }
        return low;
    }


    double estimatedIncome(Ships ships, int turns) const {
        double renewable = rate_ * static_cast<double>(turns);
        if (!logistic_) return renewable;
        // 推演当前驻军的增长，并保留部分产量价值，因为能靠出兵重新释放增长空间。
        return 0.55 * renewable + 0.45 * (advance(ships, turns) - ships);
    }

private:
    struct Step {
        std::vector<int> forward, inverse;
    };

    int rate_;
    bool logistic_;
    Ships cap_;
    std::vector<Step> steps_;
};

struct Game {
    int count = 0, maxTurns = 0, k = 0;
    std::int64_t seed = 0;
    bool linear = true;  // 飞行损耗形式
    std::vector<int> speeds, growth;
    std::vector<std::vector<int>> distance;

    bool logistic = false;  // 星球增长形式
    Ships capacity = 0;
    std::vector<GrowthCurve> growthCurves;
    std::vector<int> growthIndex;

    void prepareGrowth() {
        auto rates = growth;
        std::sort(rates.begin(), rates.end());
        rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
        for (int rate : rates) growthCurves.emplace_back(rate, logistic, capacity);
        for (int rate : growth)
            growthIndex.push_back(static_cast<int>(std::lower_bound(rates.begin(), rates.end(), rate)
                                                 - rates.begin()));
    }

    const GrowthCurve& production(int planet) const {
        return growthCurves[growthIndex[planet]];
    }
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
        } else if (tag == "growth") {
            std::string form;
            std::cin >> form >> game.capacity;
            game.logistic = form == "logistic";
        } else if (tag == "planet") {
            int id;
            double x, y;
            std::cin >> id >> x >> y >> game.growth[id];
        } else if (tag == "dist") {
            int id;
            std::cin >> id;
            for (int& d : game.distance[id]) std::cin >> d;
        } else if (tag == "end") {
            game.prepareGrowth();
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

std::vector<int> allowedSpeeds(Game& game, int argc, char** argv) {
    std::sort(game.speeds.begin(), game.speeds.end());
    game.speeds.erase(std::unique(game.speeds.begin(), game.speeds.end()), game.speeds.end());
    if (argc == 1) return game.speeds;
    int speed;
    char extra;
    if (argc == 3 && std::string(argv[1]) == "--fixed-speed") {
        std::istringstream input(argv[2]);
        if (input >> speed && !(input >> extra)
            && std::binary_search(game.speeds.begin(), game.speeds.end(), speed))
            return {speed};
    }
    return {};
}

struct Route {
    int source, target, speed, eta, keep;
    double fraction;
    bool linear;

    Ships arrival(Ships sent) const {
        if (linear) return (sent / 1000) * keep + (sent % 1000) * keep / 1000;
        return static_cast<Ships>(sent * fraction + 1e-9);
    }

    Ships departure(Ships needed, Ships available) const {
        // 调用者已查过 available 能送到 needed，且 needed 大于 0。
        if (linear) {
            Ships whole = needed / keep;
            return whole * 1000 + ((needed % keep) * 1000 + keep - 1) / keep;
        }
        double estimate = (needed - 1e-9) / fraction;
        Ships guess = estimate >= available ? available
                                           : std::max(Ships{1}, static_cast<Ships>(std::ceil(estimate)));
        bool enough = arrival(guess) >= needed;
        if (enough && (guess == 1 || arrival(guess - 1) < needed)) return guess;
        // 反算和正算的舍入可能不同，用到达公式确认最小合法出发量。
        Ships low = enough ? 1 : guess + 1;
        Ships high = enough ? guess - 1 : available;
        while (low < high) {
            Ships mid = low + (high - low) / 2;
            if (arrival(mid) < needed) low = mid + 1;
            else high = mid;
        }
        return low;
    }
};

Route makeRoute(const Game& game, int source, int target, int speed) {
    int distance = game.distance[source][target];
    Ships x = Ships{speed} * distance;
    int eta = 1 + (distance - 1) / speed;
    if (game.linear) {
        int keep = static_cast<int>(std::max(Ships{0}, 1000 - game.k * x));
        return {source, target, speed, eta, keep, keep / 1000.0, true};
    }
    double fraction = std::pow(1 - game.k / 1000.0, static_cast<double>(x));
    return {source, target, speed, eta, 0, fraction, false};
}

using Forces = std::array<Ships, factions>;

Ships opponents(const Forces& forces) {
    return *std::max_element(forces.begin() + 2, forces.end());
}

Ships opposition(const Forces& forces) {
    return std::max(forces[neutral], opponents(forces));
}

struct Arrival {
    int eta;
    Forces ships{};
    unsigned present = 0;
};

Planet fight(int incumbent, const Forces& forces, unsigned present) {
    int winner = incumbent;
    Ships second = 0;
    for (int owner = 0; owner < factions; ++owner) {
        if (owner == incumbent || !(present & (1U << owner))) continue;
        Ships power = forces[owner];
        if (power > forces[winner]
            || (power == forces[winner] && winner == self && winner != incumbent)) {
            second = forces[winner];
            winner = owner;
        } else {
            second = std::max(second, power);
        }
    }
    // 原主并列时留守。其他并列保守地按一个非己方胜者处理。
    return {winner, forces[winner] - second};
}

struct Event {
    Arrival arrival;
    Planet after;
    Ships reserveAfter;
};

struct Encounter {
    int incumbent;
    Forces forces;
    Ships reserveAfter;

    Ships captureNeed() const {
        Ships wanted = reserveAfter;
        if (incumbent != self) wanted = std::max(wanted, Ships{1});
        return std::max(Ships{0}, opposition(forces) + wanted - forces[self]);
    }
};

// 所有在飞舰队按星球和到达回合汇总。两次到达之间直接推进增长。
class Timeline {
public:
    void rebuild(Planet start, const GrowthCurve& growth) {
        start_ = start;
        growth_ = &growth;
        events_.clear();
        int previous = 0;
        Planet planet = start;
        firstLoss_ = 0;
        for (const auto& wave : waves_) {
            if (planet.owner != neutral) planet.ships = growth_->advance(planet.ships, wave.eta - previous);
            auto forces = wave.ships;
            forces[planet.owner] += planet.ships;
            planet = fight(planet.owner, forces, wave.present);
            if (start.owner == self && planet.owner != self && firstLoss_ == 0)
                firstLoss_ = wave.eta;
            events_.push_back({wave, planet, 0});
            previous = wave.eta;
        }
        for (std::size_t i = events_.size(); i > 1; --i) {
            Event& earlier = events_[i - 2];
            earlier.reserveAfter = reserveBefore(events_[i - 1], earlier.arrival.eta);
        }
    }

    void load(std::vector<Arrival>& incoming) {
        std::sort(incoming.begin(), incoming.end(), [](const Arrival& a, const Arrival& b) {
            return a.eta < b.eta;
        });
        for (const auto& item : incoming) {
            if (waves_.empty() || waves_.back().eta != item.eta) waves_.push_back(item);
            else {
                Arrival& wave = waves_.back();
                for (int owner = 0; owner < factions; ++owner)
                    wave.ships[owner] += item.ships[owner];
                wave.present |= item.present;
            }
        }
    }

    void reinforce(int eta, Ships ships) {
        auto i = std::lower_bound(waves_.begin(), waves_.end(), eta,
                                  [](const Arrival& f, int t) { return f.eta < t; });
        if (i == waves_.end() || i->eta != eta) i = waves_.insert(i, Arrival{eta});
        i->ships[self] += ships;
        i->present |= 1U << self;
    }

    Encounter encounter(int eta) const {
        auto i = eventAtOrAfter(eta);
        Planet p = grown(i, eta);
        if (i == events_.end()) {
            Encounter result{p.owner, {}, 0};
            result.forces[p.owner] = p.ships;
            return result;
        }
        if (i->arrival.eta == eta) {
            Encounter result{p.owner, i->arrival.ships, i->reserveAfter};
            result.forces[p.owner] += p.ships;
            return result;
        }
        Encounter result{p.owner, {}, reserveBefore(*i, eta)};
        result.forces[p.owner] = p.ships;
        return result;
    }

    Planet after(int eta) const {
        auto next = eventAtOrAfter(eta);
        if (next != events_.end() && next->arrival.eta == eta) return next->after;
        return grown(next, eta);
    }

    Ships initialReserve() const {
        return events_.empty() ? 0 : reserveBefore(events_.front(), 0);
    }

    int firstLoss() const { return firstLoss_; }

private:
    using EventIterator = std::vector<Event>::const_iterator;

    EventIterator eventAtOrAfter(int eta) const {
        return std::lower_bound(events_.begin(), events_.end(), eta,
                                [](const Event& event, int t) { return event.arrival.eta < t; });
    }

    Planet grown(EventIterator next, int eta) const {
        Planet p = start_;
        int previous = 0;
        if (next != events_.begin()) {
            p = (next - 1)->after;
            previous = (next - 1)->arrival.eta;
        }
        if (p.owner != neutral) p.ships = growth_->advance(p.ships, eta - previous);
        return p;
    }

    Ships reserveBefore(const Event& next, int eta) const {
        return beforeWave(next.reserveAfter, next.arrival, next.arrival.eta - eta);
    }

    Ships beforeWave(Ships after, const Arrival& wave, int elapsed, Ships counter = 0) const {
        Ships need = after + opposition(wave.ships) + counter - wave.ships[self];
        return growth_->minimum(need, elapsed);
    }

    Planet start_{neutral, 0};
    const GrowthCurve* growth_ = nullptr;
    int firstLoss_ = 0;
    std::vector<Arrival> waves_;
    std::vector<Event> events_;
};

struct Board {
    const Game& game;
    int remaining;
    std::vector<Planet> current;
    std::vector<Timeline> forecast;
    std::vector<Ships> free;
    std::vector<Order> orders;

    Board(const Game& g, const Turn& turn)
        : game(g), remaining(g.maxTurns - turn.number + 1), current(turn.planets),
          forecast(g.count), free(g.count) {
        std::vector<std::vector<Arrival>> incoming(g.count);
        for (const Fleet& fleet : turn.fleets) {
            if (fleet.eta > remaining) continue;
            Arrival item{fleet.eta};
            item.ships[fleet.owner] = fleet.ships;
            item.present = 1U << fleet.owner;
            incoming[fleet.target].push_back(item);
        }
        for (int id = 0; id < g.count; ++id) {
            forecast[id].load(incoming[id]);
            refresh(id);
        }
    }

    void refresh(int id) {
        auto& timeline = forecast[id];
        timeline.rebuild(current[id], game.production(id));
        if (current[id].owner == self)
            free[id] = std::max(Ships{0}, current[id].ships - timeline.initialReserve());
    }

    void send(const Route& route, Ships sent) {
        orders.push_back({route.source, route.target, sent, route.speed});
        current[route.source].ships -= sent;
        refresh(route.source);
        forecast[route.target].reinforce(route.eta, route.arrival(sent));
        refresh(route.target);
    }
};

double expansionScore(const GrowthCurve& growth, int eta, int remaining, bool enemy,
                      Ships sent, Ships arrived, Ships enemyForce, Ships survivors) {
    int productiveTurns = std::min(36, remaining - eta);
    double value = growth.estimatedIncome(survivors, productiveTurns) * (enemy ? 1.85 : 1.0);
    // 占中立星的守军和路损都是成本；打敌方同时会消耗对手的兵。
    double spent = sent;
    double cost = enemy ? spent - arrived - 0.25 * enemyForce : spent;
    if (value <= cost) return 0;
    return (value - cost) / ((eta + 5.0) * std::sqrt(15.0 + sent));
}

struct Choice {
    const Route* route = nullptr;
    Ships sent = 0;
};

class GreedyBot {
public:
    GreedyBot(const Game& game, const std::vector<int>& speeds)
        : game_(game), incoming_(game.count) {
        for (int target = 0; target < game.count; ++target) {
            for (int source = 0; source < game.count; ++source) {
                if (source == target) continue;
                for (int speed : speeds) {
                    Route route = makeRoute(game, source, target, speed);
                    if (route.fraction > 0) incoming_[target].push_back(route);
                }
            }
        }
    }

    std::vector<Order> decide(const Turn& turn) const {
        Board board(game_, turn);
        defend(board);
        for (int step = 0; step < 8; ++step) {
            Choice best;
            double bestScore = 0;
            for (int target = 0; target < game_.count; ++target) {
                if (board.current[target].owner == self) continue;
                for (const Route& route : incoming_[target]) {
                    Ships free = board.free[route.source];
                    if (free == 0 || route.eta >= board.remaining) continue;
                    Encounter fight = board.forecast[target].encounter(route.eta);
                    if (fight.incumbent == self) continue;
                    Ships need = fight.captureNeed();
                    if (need == 0 || route.arrival(free) < need) continue;
                    Ships sent = route.departure(need, free);
                    bool enemy = fight.incumbent > self;
                    Ships survivors = std::max(Ships{0}, need + fight.forces[self] - opposition(fight.forces));
                    double score = expansionScore(game_.production(target), route.eta, board.remaining,
                                                  enemy, sent, need, opponents(fight.forces), survivors);
                    if (score > bestScore) {
                        bestScore = score;
                        best = {&route, sent};
                    }
                }
            }
            if (best.route == nullptr) break;
            board.send(*best.route, best.sent);
        }
        closeOut(board, turn);
        return board.orders;
    }

private:
    void defend(Board& board) const {
        for (int target = 0; target < game_.count; ++target) {
            int loss = board.forecast[target].firstLoss();
            if (loss == 0) continue;
            Choice best;
            double bestCost = std::numeric_limits<double>::infinity();
            for (const Route& route : incoming_[target]) {
                Ships free = board.free[route.source];
                if (free == 0 || route.eta > loss) continue;
                Ships need = board.forecast[target].encounter(route.eta).captureNeed();
                if (need == 0 || route.arrival(free) < need) continue;
                Ships sent = route.departure(need, free);
                double cost = sent + 0.2 * route.eta;
                if (cost < bestCost) {
                    bestCost = cost;
                    best = {&route, sent};
                }
            }
            if (best.route != nullptr) board.send(*best.route, best.sent);
        }
    }

    void closeOut(Board& board, const Turn& turn) const {
        Forces strength{};
        for (const Planet& planet : turn.planets) strength[planet.owner] += planet.ships;
        for (const Fleet& fleet : turn.fleets) strength[fleet.owner] += fleet.ships;
        if (strength[self] < 140 || strength[self] < 1.85 * opponents(strength)) return;

        // 兵力明显领先时，逐星比较一轮常规出发能集中的兵力。各舰队现在就走。
        std::vector<const Route*> routes(game_.count), best;
        double bestScore = 0;
        Ships bestNeed = 0;
        for (int target = 0; target < game_.count; ++target) {
            if (board.current[target].owner <= self) continue;
            std::fill(routes.begin(), routes.end(), nullptr);
            for (const Route& route : incoming_[target]) {
                Ships available = board.free[route.source];
                if (available == 0 || route.eta > board.remaining || route.arrival(available) == 0)
                    continue;
                const Route*& choice = routes[route.source];
                auto merit = [available](const Route& candidate) {
                    return candidate.arrival(available) / (1.0 + 0.018 * candidate.eta);
                };
                if (choice == nullptr || merit(route) > merit(*choice)) choice = &route;
            }

            Ships force = 0;
            int last = 0;
            for (const Route* route : routes) {
                if (route == nullptr) continue;
                force += route->arrival(board.free[route->source]);
                last = std::max(last, route->eta);
            }
            if (last == 0) continue;
            Planet targetAtArrival = board.forecast[target].after(last);
            if (targetAtArrival.owner == self) continue;
            Ships needed = targetAtArrival.ships + targetAtArrival.ships / 5 + 8;
            if (force < needed) continue;
            double score = (game_.growth[target] + 4.0) / (last + 4.0)
                         * (1.0 - 0.5 * needed / force);
            if (score <= bestScore) continue;
            bestScore = score;
            best = routes;
            bestNeed = needed;
        }

        if (best.empty()) return;
        best.erase(std::remove(best.begin(), best.end(), nullptr), best.end());
        std::stable_sort(best.begin(), best.end(), [](const Route* a, const Route* b) {
            return a->eta < b->eta;
        });
        for (const Route* route : best) {
            Ships available = board.free[route->source];
            Ships arrives = std::min(bestNeed, route->arrival(available));
            if (arrives <= 0) continue;
            board.send(*route, route->departure(arrives, available));
            bestNeed -= arrives;
            if (bestNeed == 0) break;
        }
    }

    const Game& game_;
    std::vector<std::vector<Route>> incoming_;
};

}  // namespace

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    Game game;
    if (!readGame(game)) return 0;
    GreedyBot bot(game, allowedSpeeds(game, argc, argv));
    Turn turn;
    while (readTurn(turn, game.count)) sendOrders(bot.decide(turn));
}
