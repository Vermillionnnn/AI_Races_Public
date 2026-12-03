// 星球争夺陪练。推演在飞舰队，估算反击，并安排分批出发、同时抵达的总攻。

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

    bool logistic() const { return logistic_; }
    int rate() const { return rate_; }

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

    Ships captureNeed(Ships counterReserve = 0, Ships concurrentAttack = 0) const {
        Ships wanted = std::max(reserveAfter, counterReserve);
        if (incumbent != self) wanted = std::max(wanted, Ships{1});
        Ships rival = std::max(forces[neutral], opponents(forces) + concurrentAttack);
        return std::max(Ships{0}, rival + wanted - forces[self]);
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
        auto i = eventAtOrAfter(eta);
        if (i != events_.end() && i->arrival.eta == eta) return i->after;
        return grown(i, eta);
    }

    Ships reserveAgainst(int eta, int response, Ships counter) const {
        if (counter == 0) return 0;
        if (growth_->logistic()) {
            auto previous = eventAtOrAfter(response);
            auto following = previous;
            Arrival wave{response};
            if (following != events_.end() && following->arrival.eta == response)
                wave = (following++)->arrival;
            Ships need = following == events_.end() ? 0 : reserveBefore(*following, response);
            int earlier = previous == events_.begin() ? eta : std::max(eta, (previous - 1)->arrival.eta);
            need = beforeWave(need, wave, response - earlier, counter);
            while (previous != events_.begin() && (previous - 1)->arrival.eta > eta) {
                const Arrival& known = (--previous)->arrival;
                earlier = previous == events_.begin() ? eta : std::max(eta, (previous - 1)->arrival.eta);
                need = beforeWave(need, known, known.eta - earlier);
            }
            return need;
        }
        Ships produced = Ships{growth_->rate()} * (response - eta);
        auto next = eventAtOrAfter(eta + 1);
        for (; next != events_.end() && next->arrival.eta <= response; ++next) {
            produced += next->arrival.ships[self] - opposition(next->arrival.ships);
        }
        Ships afterCounter = next == events_.end() ? 0 : reserveBefore(*next, response);
        return std::max(Ships{0}, afterCounter + counter - produced);
    }

    Ships reserveAt(int eta) const {
        auto next = eventAtOrAfter(eta);
        if (next == events_.end()) return 0;
        if (next->arrival.eta == eta) return next->reserveAfter;
        return reserveBefore(*next, eta);
    }

    // 把延迟出发时的库存要求，连同中间战斗，从发兵回合倒推到现在。
    Ships beforeDeparture(int eta, Ships wanted) const {
        auto event = eventAtOrAfter(eta + 1);
        int later = eta;
        while (event != events_.begin()) {
            const Arrival& wave = (--event)->arrival;
            wanted = growth_->minimum(wanted, later - wave.eta);
            int previous = event == events_.begin() ? 0 : (event - 1)->arrival.eta;
            wanted = beforeWave(wanted, wave, wave.eta - previous);
            later = previous;
        }
        return growth_->minimum(wanted, later);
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
    std::vector<Ships> free, promised;
    std::vector<Order> orders;

    Board(const Game& g, const Turn& turn)
        : game(g), remaining(g.maxTurns - turn.number + 1), current(turn.planets),
          forecast(g.count), free(g.count), promised(g.count) {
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
            free[id] = std::max(Ships{0}, current[id].ships
                                           - timeline.initialReserve() - promised[id]);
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
                      Ships survivors, Ships sent, Ships arrived, Ships enemyForce) {
    int productiveTurns = std::min(36, remaining - eta);
    double value = growth.estimatedIncome(survivors, productiveTurns) * (enemy ? 1.85 : 1.0);
    // 占中立星的守军和路损都是成本；打敌方同时会消耗对手的兵。
    double spent = sent;
    double cost = enemy ? spent - arrived - 0.25 * enemyForce : spent;
    if (value <= cost) return 0;
    return (value - cost) / ((eta + 5.0) * std::sqrt(15.0 + sent));
}

constexpr int planningWindow = 56;
constexpr int responseWindow = 4;
constexpr int departureWindow = 12;

struct Group {
    int eta;
    std::vector<Route> routes;
};

struct Launch {
    const Route* route;
    Ships sent;
};

struct ScheduledLaunch {
    const Route* route;
    int delay;
    Ships sent;
};

struct Strike {
    int target = -1;
    int arrivalTurn = 0;
};

class LookaheadBot {
public:
    LookaheadBot(const Game& game, const std::vector<int>& speeds)
        : game_(game), speeds_(speeds), groups_(game.count), hostileRoutes_(game.count) {
        for (int target = 0; target < game.count; ++target) {
            auto& hostile = hostileRoutes_[target];
            std::array<std::vector<Route>, planningWindow + 1> byEta;
            for (int source = 0; source < game.count; ++source) {
                if (source == target) continue;
                int lastEta = 0;
                for (int speed : game.speeds) {
                    Route route = makeRoute(game, source, target, speed);
                    if (route.fraction <= 0 || route.eta > planningWindow + responseWindow) continue;
                    hostile.push_back(route);
                    // 同一出发星、同一到达回合，按速度从低到高只保留损耗最小的档。
                    if (route.eta <= planningWindow && route.eta != lastEta
                        && std::binary_search(speeds.begin(), speeds.end(), speed)) {
                        byEta[route.eta].push_back(route);
                        lastEta = route.eta;
                    }
                }
            }
            for (int eta = 1; eta <= planningWindow; ++eta) {
                auto& routes = byEta[eta];
                if (routes.empty()) continue;
                std::sort(routes.begin(), routes.end(), [](const Route& a, const Route& b) {
                    if (a.fraction != b.fraction) return a.fraction > b.fraction;
                    if (a.source != b.source) return a.source < b.source;
                    return a.speed < b.speed;
                });
                groups_[target].push_back({eta, std::move(routes)});
            }
        }
    }

    std::vector<Order> decide(const Turn& turn) {
        Forces strength{};
        std::array<int, factions> colonies{};
        for (const Planet& planet : turn.planets) {
            strength[planet.owner] += planet.ships;
            ++colonies[planet.owner];
        }
        for (const Fleet& fleet : turn.fleets) {
            strength[fleet.owner] += fleet.ships;
            seenLaunch_[fleet.owner] = true;
        }
        Board board(game_, turn);
        defend(board);
        const auto pressure = enemyPressure(board, turn.number, colonies);
        std::vector<bool> abandoned(game_.count, false);
        for (int id = 0; id < game_.count; ++id) {
            if (board.forecast[id].firstLoss() > 0) {
                // 现有航线无法增援时，允许把这颗星的驻军用来夺取其他目标。
                abandoned[id] = true;
                board.free[id] = board.current[id].ships;
            }
        }
        resumeStrike(board, turn.number, pressure, abandoned);
        if (turn.number != 1 || !planOpening(board, pressure))
            expand(board, pressure, abandoned);
        if (strike_.target < 0)
            startStrike(board, turn.number, pressure, strength, colonies, abandoned);
        if (strike_.target < 0 && turn.number >= 25 && board.remaining >= 15
            && strength[self] >= 1.5 * opponents(strength))
            concentrate(board, abandoned);
        return board.orders;
    }

private:
    using Pressure = std::array<Ships, planningWindow + responseWindow + 1>;

    // 在同一到达回合内，先用保留率最高的航线，每颗星最多发一支。
    bool assemble(const Group& group, const Board& board, Ships need,
                  std::vector<Launch>& plan, Ships& total) const {
        plan.clear();
        total = 0;
        for (const Route& route : group.routes) {
            Ships free = board.free[route.source];
            if (free == 0) continue;
            Ships possible = route.arrival(free);
            if (possible == 0) continue;
            Ships sent = route.departure(std::min(need, possible), free);
            total += sent;
            plan.push_back({&route, sent});
            if (possible >= need) return true;
            need -= possible;
        }
        return false;
    }

    void commit(Board& board, const std::vector<Launch>& plan,
                const std::vector<bool>& abandoned) const {
        for (const Launch& launch : plan) {
            board.send(*launch.route, launch.sent);
            int source = launch.route->source;
            if (abandoned[source]) board.free[source] = board.current[source].ships;
        }
    }

    void defend(Board& board) const {
        std::vector<int> threatened;
        for (int id = 0; id < game_.count; ++id)
            if (board.forecast[id].firstLoss() > 0) threatened.push_back(id);
        std::sort(threatened.begin(), threatened.end(), [&](int a, int b) {
            if (game_.growth[a] != game_.growth[b]) return game_.growth[a] > game_.growth[b];
            return a < b;
        });
        std::vector<Launch> plan, best;
        for (int target : threatened) {
            int loss = board.forecast[target].firstLoss();
            if (loss == 0) continue;
            best.clear();
            double bestCost = std::numeric_limits<double>::infinity();
            for (const Group& group : groups_[target]) {
                if (group.eta > loss) break;
                Ships need = board.forecast[target].encounter(group.eta).captureNeed();
                Ships sent;
                if (need == 0 || !assemble(group, board, need, plan, sent)) continue;
                double cost = sent + 0.15 * group.eta;
                if (cost < bestCost) {
                    bestCost = cost;
                    best = plan;
                }
            }
            for (const auto& launch : best) board.send(*launch.route, launch.sent);
        }
    }

    std::vector<Pressure> enemyPressure(const Board& board, int turn,
                                        const std::array<int, factions>& colonies) const {
        const int limit = std::min(planningWindow + responseWindow, board.remaining);
        std::vector<std::vector<Planet>> future(limit, board.current);
        for (int t = 1; t < limit; ++t)
            for (int id = 0; id < game_.count; ++id)
                future[t][id] = board.forecast[id].after(t);

        std::vector<Pressure> pressure(game_.count);
        for (int target = 0; target < game_.count; ++target) {
            for (int t = 1; t <= limit; ++t) {
                Forces combined{}, largest{}, bySource{};
                int previousSource = -1;
                auto finishSource = [&] {
                    for (int owner = 2; owner < factions; ++owner) {
                        combined[owner] += bySource[owner];
                        largest[owner] = std::max(largest[owner], bySource[owner]);
                    }
                    bySource = {};
                };
                for (const Route& route : hostileRoutes_[target]) {
                    if (route.source != previousSource) {
                        finishSource();
                        previousSource = route.source;
                    }
                    int launch = t - route.eta;
                    if (launch < 0) continue;
                    Planet from = future[launch][route.source];
                    if (from.owner <= self) continue;
                    Ships available = std::max(Ships{0}, from.ships - 2LL * game_.growth[route.source]);
                    Ships arrived = route.arrival(available);
                    // 长期只守一颗星且没有出航迹象时，只估计一次小规模应急出击。
                    if (turn >= 14 && colonies[from.owner] == 1 && !seenLaunch_[from.owner])
                        arrived = std::min(arrived, 8LL + 2LL * game_.growth[route.source]);
                    bySource[from.owner] = std::max(bySource[from.owner], arrived);
                }
                finishSource();
                for (int owner = 2; owner < factions; ++owner) {
                    Ships wave = largest[owner] + (combined[owner] - largest[owner]) / 3;
                    pressure[target][t] = std::max(pressure[target][t], wave);
                }
            }
        }
        return pressure;
    }

    bool planOpening(Board& board, const std::vector<Pressure>& pressure) const {
        int home = -1;
        for (int id = 0; id < game_.count; ++id) {
            if (board.current[id].owner != self) continue;
            if (home >= 0) return false;
            home = id;
        }
        if (home < 0 || board.free[home] > 400) return false;
        int capacity = static_cast<int>(board.free[home]);
        constexpr int openingHorizon = 24;
        int horizon = std::min(openingHorizon, board.remaining);

        struct OpeningChoice {
            const Route* route;
            int ships;
            double value;
        };
        std::vector<std::vector<OpeningChoice>> options(game_.count);
        for (int target = 0; target < game_.count; ++target) {
            if (board.current[target].owner != neutral) continue;
            double branches = 0;
            for (int other = 0; other < game_.count; ++other) {
                if (target == other || board.current[other].owner != neutral) continue;
                int d = game_.distance[target][other];
                if (d < 13) branches += (13 - d) * game_.growth[other] / 13.0;
            }
            for (const Group& group : groups_[target]) {
                if (group.eta >= horizon) break;
                for (const Route& route : group.routes) {
                    if (route.source != home) continue;
                    Encounter encounter = board.forecast[target].encounter(route.eta);
                    Ships need = attackNeed(board, target, route.eta, encounter, pressure[target]);
                    if (need == 0 || route.arrival(capacity) < need) continue;
                    int sent = static_cast<int>(route.departure(need, capacity));
                    double value = game_.growth[target] * (horizon - route.eta)
                                 + 1.4 * branches - 0.85 * sent
                                 + 0.5 * (need - encounter.captureNeed());
                    if (value > 0) options[target].push_back({&route, sent, value});
                }
            }
        }

        // 初始只有一颗星。逐个目标选择航线，受同一个母星的驻军预算约束。
        std::vector<double> next(capacity + 1), best(capacity + 1);
        std::vector<std::vector<const OpeningChoice*>> selected(
            game_.count, std::vector<const OpeningChoice*>(capacity + 1, nullptr));
        for (int target = game_.count - 1; target >= 0; --target) {
            best = next;
            for (const OpeningChoice& choice : options[target]) {
                for (int budget = choice.ships; budget <= capacity; ++budget) {
                    double value = choice.value + next[budget - choice.ships];
                    if (value <= best[budget]) continue;
                    best[budget] = value;
                    selected[target][budget] = &choice;
                }
            }
            best.swap(next);
        }
        for (int target = 0; target < game_.count; ++target) {
            const OpeningChoice* choice = selected[target][capacity];
            if (choice == nullptr) continue;
            board.send(*choice->route, choice->ships);
            capacity -= choice->ships;
        }
        return !board.orders.empty();
    }

    void expand(Board& board, const std::vector<Pressure>& pressure,
                const std::vector<bool>& abandoned) const {
        std::vector<Launch> plan, best;
        for (int step = 0; step < 8; ++step) {
            double bestScore = 0;
            best.clear();
            for (int target = 0; target < game_.count; ++target) {
                if (board.current[target].owner == self) continue;
                for (const Group& group : groups_[target]) {
                    int eta = group.eta;
                    if (eta > board.remaining) break;
                    Encounter fight = board.forecast[target].encounter(eta);
                    if (fight.incumbent == self || fight.captureNeed() == 0) continue;
                    bool enemy = fight.incumbent > self;
                    Ships enemyForce = opponents(fight.forces);
                    Ships need = attackNeed(board, target, eta, fight, pressure[target]);
                    Ships sent;
                    if (!assemble(group, board, need, plan, sent)) continue;
                    Ships survivors = std::max(Ships{0}, need + fight.forces[self]
                                                              - opposition(fight.forces));
                    double score = expansionScore(game_.production(target), eta, board.remaining,
                                                  enemy, survivors, sent, need, enemyForce);
                    if (board.remaining <= 36) {
                        // 终局已按产量裁定。对能留到终局的据点，允许用富余兵力换产量。
                        double production = game_.growth[target] * (enemy ? 2.0 : 1.0);
                        score += production * (45 - board.remaining)
                               / ((eta + 4.0) * std::sqrt(16.0 + sent));
                    }
                    if (score > bestScore) {
                        bestScore = score;
                        best = plan;
                    }
                }
            }
            if (best.empty()) break;
            commit(board, best, abandoned);
        }
    }

    Ships attackNeed(const Board& board, int target, int eta, const Encounter& cell,
                     const Pressure& pressure) const {
        // 现有舰队照规则结算。logistic 下新占领星的低驻军恢复慢，
        // 从敌方夺星时给潜在增援留更厚的缓冲。
        int responseDivisor = game_.logistic && cell.incumbent > self ? 2 : 3;
        Ships reserve = 0;
        int latest = std::min(eta + responseWindow, board.remaining);
        for (int t = eta + 1; t <= latest; ++t) {
            Ships counter = pressure[t] / responseDivisor;
            reserve = std::max(reserve, board.forecast[target].reserveAgainst(eta, t, counter));
        }
        return cell.captureNeed(reserve, pressure[eta] / responseDivisor);
    }

    using Stock = std::vector<std::array<Ships, departureWindow + 1>>;

    Stock launchStock(const Board& board, const std::vector<bool>& abandoned) const {
        Stock stock(game_.count);
        for (int source = 0; source < game_.count; ++source) {
            if (board.current[source].owner != self) continue;
            stock[source][0] = board.free[source];
            if (abandoned[source]) continue;
            const Timeline& timeline = board.forecast[source];
            for (int delay = 1; delay <= departureWindow; ++delay) {
                Planet planet = timeline.after(delay);
                if (planet.owner != self) break;
                stock[source][delay] = std::max(Ships{0}, planet.ships - timeline.reserveAt(delay));
            }
        }
        return stock;
    }

    struct Contribution {
        const Route* route = nullptr;
        int delay = 0;
        Ships arrival = 0;
        double value = 0;
    };

    bool schedule(int target, int eta, Ships need, const Stock& stock,
                  std::vector<Contribution>& offers, std::vector<ScheduledLaunch>& plan,
                  Ships& cost) const {
        std::fill(offers.begin(), offers.end(), Contribution{});
        // 以到达时间倒推出发时间，每颗兵源只挑一条航线。
        for (const Route& route : hostileRoutes_[target]) {
            if (!std::binary_search(speeds_.begin(), speeds_.end(), route.speed)) continue;
            int delay = eta - route.eta;
            if (delay < 0 || delay > departureWindow) continue;
            Ships arrival = route.arrival(stock[route.source][delay]);
            if (arrival == 0) continue;
            double value = arrival * (0.7 + 0.3 * route.fraction) / (1.0 + 0.032 * delay);
            if (value > offers[route.source].value)
                offers[route.source] = {&route, delay, arrival, value};
        }
        std::sort(offers.begin(), offers.end(), [](const Contribution& a, const Contribution& b) {
            if (b.route == nullptr) return a.route != nullptr;
            if (a.route == nullptr) return false;
            if (a.route->fraction != b.route->fraction) return a.route->fraction > b.route->fraction;
            if (a.delay != b.delay) return a.delay < b.delay;
            return a.route->source < b.route->source;
        });

        cost = 0;
        plan.clear();
        for (const Contribution& offer : offers) {
            if (offer.route == nullptr) break;
            const Route& route = *offer.route;
            Ships delivered = std::min(need, offer.arrival);
            Ships sent = route.departure(delivered, stock[route.source][offer.delay]);
            cost += sent;
            plan.push_back({&route, offer.delay, sent});
            need -= delivered;
            if (need == 0) return true;
        }
        return false;
    }

    void launchDue(Board& board, const std::vector<ScheduledLaunch>& plan,
                   const std::vector<bool>& abandoned) {
        bool more = false;
        for (const auto& leg : plan) {
            int source = leg.route->source;
            if (leg.delay == 0) {
                board.send(*leg.route, leg.sent);
                if (abandoned[source]) board.free[source] = board.current[source].ships;
            } else {
                // 先留出预计产兵仍补不齐的份额，后续回合根据新局面重算。
                if (game_.logistic) {
                    const Timeline& timeline = board.forecast[source];
                    Ships atDeparture = leg.sent + timeline.reserveAt(leg.delay);
                    Ships now = timeline.beforeDeparture(leg.delay, atDeparture);
                    board.promised[source] = std::max(Ships{0}, now - timeline.initialReserve());
                } else {
                    Ships production = Ships{game_.growth[source]} * leg.delay;
                    board.promised[source] = std::max(Ships{0}, leg.sent - production);
                }
                board.refresh(source);
                more = true;
            }
        }
        if (!more) strike_ = {};
    }

    void resumeStrike(Board& board, int turn, const std::vector<Pressure>& pressure,
                      const std::vector<bool>& abandoned) {
        int target = strike_.target;
        if (target < 0) return;
        int eta = strike_.arrivalTurn - turn + 1;
        if (eta > 0 && eta <= board.remaining && board.current[target].owner != self) {
            Encounter encounter = board.forecast[target].encounter(eta);
            Ships need = attackNeed(board, target, eta, encounter, pressure[target]);
            std::vector<Contribution> offers(game_.count);
            std::vector<ScheduledLaunch> plan;
            Ships cost;
            if (encounter.incumbent != self && need > 0
                && schedule(target, eta, need, launchStock(board, abandoned), offers, plan, cost)) {
                launchDue(board, plan, abandoned);
                return;
            }
        }
        strike_ = {};
    }

    void startStrike(Board& board, int turn, const std::vector<Pressure>& pressure,
                     const Forces& strength, const std::array<int, factions>& colonies,
                     const std::vector<bool>& abandoned) {
        if (turn < 15 || strength[self] < 125) return;
        bool dominant = strength[self] >= 1.65 * opponents(strength);
        int horizon = std::min(board.remaining, dominant ? planningWindow : 14);

        Stock stock = launchStock(board, abandoned);
        std::vector<Contribution> offers(game_.count);
        std::vector<ScheduledLaunch> plan, best;
        int bestTarget = -1, bestEta = 0;
        double bestScore = 0;
        for (int target = 0; target < game_.count; ++target) {
            int owner = board.current[target].owner;
            if (owner <= self) continue;
            bool finalStronghold = colonies[owner] == 1;
            for (int eta = 2; eta <= horizon; ++eta) {
                Encounter encounter = board.forecast[target].encounter(eta);
                if (encounter.incumbent <= self || encounter.captureNeed() == 0) continue;
                Ships need = attackNeed(board, target, eta, encounter, pressure[target]);
                Ships sent;
                if (!schedule(target, eta, need, stock, offers, plan, sent)) continue;
                if (!std::any_of(plan.begin(), plan.end(), [](const ScheduledLaunch& leg) {
                        return leg.delay == 0;
                    })) continue;
                if ((!dominant || !finalStronghold) && plan.size() < 2) continue;
                if (!dominant && board.remaining > 36 && sent > 0.45 * strength[self]) continue;
                Ships defenders = opponents(encounter.forces);
                double value = 2.0 * game_.growth[target] * std::min(36, board.remaining - eta)
                             + 0.65 * defenders - (sent - need);
                if (board.remaining <= 36)
                    value += 3.5 * (45 - board.remaining) * game_.growth[target];
                if (dominant && finalStronghold) value += 80 + 0.75 * defenders;
                double score = value / ((eta + 6.0) * std::sqrt(24.0 + sent));
                if (score <= bestScore) continue;
                bestScore = score;
                bestTarget = target;
                bestEta = eta;
                best = plan;
            }
        }
        if (bestTarget >= 0) {
            strike_ = {bestTarget, turn + bestEta - 1};
            launchDue(board, best, abandoned);
        }
    }

    void concentrate(Board& board, const std::vector<bool>& abandoned) const {
        // 只向更接近敌方据点的己方星球调兵，避免远端星球一直各自屯兵。
        std::vector<int> enemyDistance(game_.count, std::numeric_limits<int>::max());
        std::vector<int> nearest(game_.count, -1);
        for (int source = 0; source < game_.count; ++source) {
            if (board.current[source].owner != self) continue;
            for (int target = 0; target < game_.count; ++target) {
                if (board.current[target].owner <= self) continue;
                if (board.forecast[target].after(12).owner == self) continue;
                int distance = game_.distance[source][target];
                if (distance >= enemyDistance[source]) continue;
                enemyDistance[source] = distance;
                nearest[source] = target;
            }
        }

        for (int step = 0; step < 3; ++step) {
            const Route* best = nullptr;
            Ships bestSent = 0;
            double bestScore = 0;
            for (int target = 0; target < game_.count; ++target) {
                if (nearest[target] < 0 || abandoned[target]) continue;
                Ships desired = 40LL + 8LL * game_.growth[target]
                              + board.current[nearest[target]].ships / 2;
                Ships deficit = desired - board.forecast[target].after(12).ships;
                if (deficit < 20) continue;
                for (const Group& group : groups_[target]) {
                    if (group.eta > 12) break;
                    for (const Route& route : group.routes) {
                        int source = route.source;
                        if (nearest[source] < 0 || abandoned[source] || route.fraction < 0.78) continue;
                        int approach = enemyDistance[source] - enemyDistance[target];
                        if (approach < 5) continue;
                        Ships floor = 20LL + 5LL * game_.growth[source];
                        Ships excess = board.free[source] - floor;
                        if (excess < 24) continue;
                        Ships delivery = std::min(deficit, route.arrival(excess));
                        double score = delivery * route.fraction * approach / (group.eta + 4.0);
                        if (score <= bestScore) continue;
                        bestScore = score;
                        best = &route;
                        bestSent = route.departure(delivery, excess);
                    }
                }
            }
            if (best == nullptr) break;
            board.send(*best, bestSent);
        }
    }

    const Game& game_;
    const std::vector<int> speeds_;
    std::array<bool, factions> seenLaunch_{};
    Strike strike_;
    std::vector<std::vector<Group>> groups_;
    std::vector<std::vector<Route>> hostileRoutes_;
};

}  // namespace

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    Game game;
    if (!readGame(game)) return 0;
    LookaheadBot bot(game, allowedSpeeds(game, argc, argv));
    Turn turn;
    while (readTurn(turn, game.count)) sendOrders(bot.decide(turn));
}
