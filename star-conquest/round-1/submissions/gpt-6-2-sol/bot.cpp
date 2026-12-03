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

using namespace std;

namespace {

constexpr int Us = 1;
constexpr int Owners = 5;
constexpr int Lookahead = 72;
constexpr int ResponseHorizon = 24;
constexpr int Inf = numeric_limits<int>::max() / 8;

struct Route {
    int speed, eta, keep;
    double factor;

    int delivered(int sent) const {
        if (keep >= 0) return int(int64_t(sent) * keep / 1000);
        return int(min(double(Inf), sent * factor + 1e-9));
    }

    int sendFor(int amount) const {
        if (amount <= 0) return 0;
        if (factor * Inf < amount - 1e-9) return Inf;
        if (keep > 0) return int((1000LL * amount + keep - 1) / keep);
        int sent = max(1, int(ceil((amount - 1e-9) / factor)));
        while (delivered(sent) < amount) ++sent;
        return sent;
    }
};

struct Game {
    int players = 0, n = 0, maxTurns = 0, capacity = 0, loss = 0;
    uint64_t seed = 0;
    bool linearLoss = true, logistic = false;
    vector<int> speeds, growth, cap, distance;
    vector<vector<Route>> routes;
    vector<vector<int>> growthStep;
    vector<float> reach;
    vector<int> quick, home;

    int edge(int a, int b) const { return a * n + b; }

    int exactGrowth(int i, int count) const {
        if (!logistic) return growth[i];
        const int k = cap[i];
        if (count >= k) return 0;
        return max(1, int(4LL * growth[i] * count * (k - count) / (int64_t(k) * k)));
    }

    int grow(int i, int count) const {
        if (!logistic) return count + growth[i];
        if (count >= cap[i]) return count;
        if (!growthStep[i].empty()) return growthStep[i][count];
        return count + exactGrowth(i, count);
    }

    void prepare() {
        const int nn = n * n;
        routes.resize(nn);
        reach.assign(nn, 0);
        quick.assign(nn, Inf);
        cap.resize(n);
        growthStep.resize(n);
        sort(speeds.begin(), speeds.end());
        speeds.erase(unique(speeds.begin(), speeds.end()), speeds.end());
        for (int i = 0; i < n; ++i) {
            cap[i] = logistic ? capacity * growth[i] : 20 * growth[i];
            if (logistic && cap[i] <= 5000) {
                growthStep[i].resize(cap[i]);
                for (int s = 0; s < cap[i]; ++s) growthStep[i][s] = s + exactGrowth(i, s);
            }
            for (int j = 0; j < n; ++j) {
                if (i == j) continue;
                const int e = edge(i, j), d = distance[e];
                for (int speed : speeds) {
                    const int eta = max(1, (d + speed - 1) / speed);
                    if (eta > Lookahead) continue;
                    const int64_t x = int64_t(d) * speed;
                    const int keep = linearLoss ? int(max(0LL, 1000LL - loss * x)) : -1;
                    const double f = linearLoss ? keep / 1000.0 : pow(1.0 - loss / 1000.0, double(x));
                    if (f <= 1e-9) continue;
                    if (any_of(routes[e].begin(), routes[e].end(), [&](const Route& r) {
                        return r.eta <= eta && r.factor >= f;
                    })) continue;
                    routes[e].push_back({speed, eta, keep, f});
                    reach[e] = max(reach[e], float(f * exp(-eta / 10.0)));
                    if (f >= 0.18) quick[e] = min(quick[e], eta);
                }
                if (quick[e] == Inf) for (const Route& r : routes[e]) quick[e] = min(quick[e], r.eta);
            }
        }
    }

    bool read() {
        string tag, kind;
        while (cin >> tag) {
            if (tag == "init") {
                string seedText;
                cin >> players >> n >> maxTurns >> seedText;
                for (char ch : seedText) {
                    if (ch >= '0' && ch <= '9') seed = seed * 10 + unsigned(ch - '0');
                }
                if (!seedText.empty() && seedText.front() == '-') seed = uint64_t(0) - seed;
                growth.resize(n);
                distance.resize(n * n);
            } else if (tag == "rules") {
                cin >> kind >> loss;
                linearLoss = kind == "linear";
                string rest;
                getline(cin, rest);
                istringstream line(rest);
                for (int speed; line >> speed;) if (speed > 0) speeds.push_back(speed);
            } else if (tag == "growth") {
                cin >> kind >> capacity;
                logistic = kind == "logistic";
            } else if (tag == "planet") {
                int i;
                double x, y;
                cin >> i >> x >> y;
                cin >> growth[i];
            } else if (tag == "dist") {
                int i;
                cin >> i;
                for (int j = 0; j < n; ++j) cin >> distance[edge(i, j)];
            } else if (tag == "end") {
                prepare();
                return bool(cin);
            }
        }
        return false;
    }
};

struct Fleet {
    int owner, dst, ships, eta;
};

struct Position {
    int turn;
    vector<int> owner, ships;
    vector<Fleet> fleets;

    explicit Position(int n) : owner(n), ships(n) {}

    bool read() {
        fleets.clear();
        string tag;
        while (cin >> tag) {
            if (tag == "turn") {
                cin >> turn;
            } else if (tag == "p") {
                int i;
                cin >> i;
                cin >> owner[i] >> ships[i];
            } else if (tag == "f") {
                int src, sent, speed;
                Fleet f;
                cin >> f.owner >> src >> f.dst >> sent >> f.ships >> speed >> f.eta;
                fleets.push_back(f);
            } else if (tag == "go") {
                return bool(cin);
            }
        }
        return false;
    }
};

struct Arrival {
    array<int, Owners> force{};
    unsigned mask = 0;

    void add(int owner, int ships) {
        mask |= 1U << owner;
        force[owner] += ships;
    }
};

struct Star {
    // Claim measures the ships needed to tie the strongest opposing force.
    int owner = 0, ships = 0, claim = 0;
};

struct Order {
    int src, dst, sent;
    const Route* route;
    int delay = 0;
};

struct Packet {
    int target = -1, eta = 0, sent = 0, delivered = 0;
    float price = 0, score = 0;
    vector<Order> orders;
};

struct Geography {
    array<float, Owners> support{};
    array<int, Owners> nearest{};
    float enemy = 0, threat = 0, cover = 0, gateway = 0;
    float snap = 0;
    int hostileEta = Inf, friendlyEta = Inf;
};

struct Response {
    float combined = 0, strongest = 0;
    void add(float power) {
        combined += power;
        strongest = max(strongest, power);
    }
    float credible() const { return 0.27f * combined + 0.73f * strongest; }
};

struct Offer {
    int src, maxSend, maxArrive;
    const Route* route;
    float unitCost;
    int delay = 0;
};

struct Style {
    float pace = 1.0f, starters = 1.0f, reserve = 1.0f, frontier = 0.0f;
    int firstTarget = -1;
    float aggression = 1.0f;
    float finalTiming = 0.0f;
};

struct Campaign {
    int target = -1, impactTurn = 0;
};

class Planner {
    const Game& g;
    const Position& pos;
    const Style style;
    Campaign* campaign;
    const bool fastModel;
    const int remain, horizon, stride;
    vector<int> ships, mine, hard, soft, scheduled, firstOurs, firstLoss, lastHostile, projectedOwner;
    vector<Arrival> inbound;
    vector<Star> forecast;
    vector<Geography> area;
    vector<array<Response, Owners>> reactions;
    vector<float> urgency;
    vector<bool> reinforced;
    array<int, Owners> production{}, finalProduction{}, army{}, numStars{};
    array<float, Owners> priority{};
    vector<Order> orders;
    int totalProduction = 0;
    int friendlyCommitted = 0;
    float armyLead = 1.0f;

    int index(int planet, int t) const { return planet * stride + t; }
    const Star& at(int planet, int t) const { return forecast[index(planet, t)]; }

    Star step(int planet, Star s, const Arrival& arrival, int extra = 0) const {
        if (s.owner != 0) s.ships = g.grow(planet, s.ships);
        if (arrival.mask == 0 && extra == 0) {
            s.claim = s.owner == Us ? -s.ships : s.ships;
            return s;
        }
        auto force = arrival.force;
        force[s.owner] += s.ships;
        force[Us] += extra;
        const unsigned mask = arrival.mask | (1U << s.owner) | (extra > 0 ? 1U << Us : 0U);
        int winner = s.owner, first = force[winner], second = 0, other = 0;
        for (int q = 0; q <= g.players; ++q) {
            if (!(mask & (1U << q))) continue;
            const int f = force[q];
            if (q != Us) other = max(other, f);
            if (q == s.owner) continue;
            if (f > first) {
                second = first;
                first = f;
                winner = q;
            } else {
                second = max(second, f);
            }
        }
        // A tied challenger does not count as a guaranteed capture.
        if (winner == Us && second == first && s.owner != Us) {
            for (int q = 0; q <= g.players; ++q) {
                if (q != Us && (mask & (1U << q)) && force[q] == first) {
                    winner = q;
                    break;
                }
            }
        }
        return {winner, first - second, other - force[Us]};
    }

    void refresh(int i) {
        Star s{pos.owner[i], ships[i], 0};
        forecast[index(i, 0)] = s;
        firstOurs[i] = s.owner == Us ? 0 : Inf;
        firstLoss[i] = Inf;
        for (int t = 1; t <= horizon; ++t) {
            s = step(i, s, inbound[index(i, t)]);
            forecast[index(i, t)] = s;
            if (s.owner == Us) firstOurs[i] = min(firstOurs[i], t);
            else if (firstOurs[i] < t) firstLoss[i] = min(firstLoss[i], t);
        }
        if (remain <= 32) {
            if (projectedOwner[i] >= 0) finalProduction[projectedOwner[i]] -= g.growth[i];
            projectedOwner[i] = s.owner;
            finalProduction[s.owner] += g.growth[i];
        }
    }

    bool holds(int i, int left) const {
        Star s{Us, left, 0};
        for (int t = 1; t <= lastHostile[i]; ++t) {
            s = step(i, s, inbound[index(i, t)]);
            if (s.owner != Us) return false;
        }
        return true;
    }

    void reserve(int i) {
        if (pos.owner[i] != Us || lastHostile[i] == 0) return;
        if (firstLoss[i] != Inf) {
            hard[i] = ships[i];
            return;
        }
        int lo = 0, hi = ships[i];
        // Leave the minimum garrison that survives every visible arrival.
        while (lo < hi) {
            const int m = (lo + hi) / 2;
            if (holds(i, m)) hi = m;
            else lo = m + 1;
        }
        hard[i] = lo;
    }

    int available(int src, float safety = 1.0f) const {
        return max(0, ships[src] - max(hard[src], int(soft[src] * safety)) - scheduled[src]);
    }

    void commit(const Packet& p) {
        for (const Order& o : p.orders) {
            orders.push_back(o);
            ships[o.src] -= o.sent;
            const int arrives = o.route->delivered(o.sent);
            inbound[index(o.dst, o.route->eta)].add(Us, arrives);
            refresh(o.src);
            reserve(o.src);
        }
        refresh(p.target);
        reserve(p.target);
    }

    void survey() {
        array<int, Owners> attackingUs{}, fightingOthers{};
        for (int j = 0; j < g.n; ++j) {
            const int q = pos.owner[j];
            production[q] += g.growth[j];
            if (q == 0) continue;
            ++numStars[q];
            army[q] += ships[j];
            if (q == Us) mine.push_back(j);
        }
        for (const Fleet& f : pos.fleets) {
            army[f.owner] += f.ships;
            if (f.owner == Us) {
                friendlyCommitted += f.ships;
                continue;
            }
            const int victim = pos.owner[f.dst];
            if (victim == Us) attackingUs[f.owner] += f.ships;
            else if (victim != 0 && victim != f.owner) fightingOthers[f.owner] += f.ships;
        }
        armyLead = float(army[Us]) / (20.0f + *max_element(army.begin() + 2, army.end()));
        totalProduction = 0;
        for (int q = 0; q <= g.players; ++q) totalProduction += production[q];
        for (int i = 0; i < g.n; ++i) {
            Geography& a = area[i];
            a.nearest.fill(Inf);
            array<float, Owners> attack{}, peak{}, snap{};
            for (int j = 0; j < g.n; ++j) {
                if (j == i) continue;
                const int e = g.edge(j, i), q = pos.owner[j];
                const float w = g.reach[e];
                if (q == 0) {
                    const float opportunity = float(g.growth[j]) / (1.0f + ships[j] * 0.08f);
                    a.gateway += w * w * opportunity;
                    continue;
                }
                a.nearest[q] = min(a.nearest[q], g.quick[e]);
                a.support[q] += w * (ships[j] * 0.65f + 3.5f * g.growth[j] + 4);
                if (q == Us) {
                    a.cover += w * min(ships[j], 30) * 0.37f;
                } else {
                    float strongest = 0, instant = 0;
                    for (const Route& r : g.routes[e]) {
                        const float potential = float(r.factor) * (ships[j] - min(14, ships[j] / 3));
                        const float discounted = potential / (1.0f + 0.20f * r.eta + 0.012f * r.eta * r.eta);
                        strongest = max(strongest, discounted);
                        if (r.eta == 1) instant = max(instant, float(r.delivered(ships[j])));
                    }
                    attack[q] += strongest;
                    peak[q] = max(peak[q], strongest);
                    snap[q] += instant;
                }
            }
            for (int q = 2; q <= g.players; ++q) {
                a.enemy = max(a.enemy, a.support[q]);
                a.threat = max(a.threat, peak[q] + 0.26f * (attack[q] - peak[q]));
                a.snap = max(a.snap, snap[q]);
                a.hostileEta = min(a.hostileEta, a.nearest[q]);
            }
            a.friendlyEta = a.nearest[Us];
            if (pos.owner[i] == Us) {
                const bool fourPlayers = g.players == 4;
                float economic = fourPlayers ? 0.34f : 0.31f;
                if (g.growth[i] >= 4) economic += fourPlayers ? 0.056f : 0.055f;
                if (pos.turn < 21) economic -= 0.075f;
                const float guard = g.players == 2 ? 1.16f : (fourPlayers ? 1.54f : 1.32f);
                const float contact = max(0.0f, a.threat - a.cover * 0.55f - 3.0f);
                float buffer = g.cap[i] * economic + 1 + contact * guard;
                if (pos.turn <= 4) buffer = min(buffer, 25.0f + contact * 0.57f);
                if (remain <= 16) buffer *= min(1.0f, 0.19f + (remain - 1) * 0.065f);
                const float instant = a.snap * (remain <= 2 ? 0.92f : 0.72f) - g.growth[i];
                buffer = max(buffer, instant);
                soft[i] = int(buffer * style.reserve);
            }
        }
        for (int q = 2; q <= g.players; ++q) {
            priority[q] = 1.0f;
            if (g.players == 2) continue;
            const float relative = (production[Us] + 9.0f) / (production[q] + 9.0f);
            const float diversion = fightingOthers[q] / (42.0f + 0.23f * army[q]);
            const float aggression = attackingUs[q] / (32.0f + 0.21f * army[q]);
            priority[q] += 0.17f * clamp(relative - 1.0f, -0.8f, 1.5f);
            priority[q] += 0.21f * min(1.0f, diversion) + 0.14f * min(1.0f, aggression);
            if (numStars[q] <= 2 && pos.turn > 26) priority[q] += 0.24f;
            if (remain <= 26 && production[q] >= production[Us]) priority[q] += 0.10f;
        }
    }

    void forecastResponses() {
        if (fastModel || g.n > 112) return;
        reactions.resize(g.n * (ResponseHorizon + 1));
        const int limit = min(horizon, ResponseHorizon);
        for (int i = 0; i < g.n; ++i) {
            if (pos.owner[i] == Us) continue;
            for (int j = 0; j < g.n; ++j) {
                const int q = pos.owner[j];
                if (i == j || q <= Us || g.quick[g.edge(j, i)] >= limit) continue;
                const float underPressure = area[j].support[Us] * 0.13f;
                const int available = ships[j] - min(ships[j] / 2, int(4 + g.cap[j] * 0.20f + underPressure));
                if (available < 4) continue;
                array<float, ResponseHorizon + 1> byTime{};
                int earliest = limit + 1;
                for (const Route& r : g.routes[g.edge(j, i)]) {
                    const int arrive = r.eta + 1;
                    if (arrive > limit || r.factor < 0.25) continue;
                    const float power = r.delivered(available) * float(0.45 + 0.55 * r.factor);
                    byTime[arrive] = max(byTime[arrive], power);
                    earliest = min(earliest, arrive);
                }
                float power = 0;
                for (int t = earliest; t <= limit; ++t) {
                    power = max(power, byTime[t]);
                    reactions[i * (ResponseHorizon + 1) + t][q].add(power);
                }
            }
        }
    }

    float responseAt(int dst, int t, int enemy) const {
        if (reactions.empty() || t <= 1 || enemy <= Us) return 0.0f;
        return reactions[dst * (ResponseHorizon + 1) + min(t, ResponseHorizon)][enemy].credible();
    }

    float finalPriority(int i, bool protective = false) const {
        if (remain > 32) return 1.0f;
        const int incumbent = projectedOwner[i];
        const float gain = g.growth[i];
        if (gain <= 0) return 0.78f;
        const float window = 6.0f + remain * 0.30f;
        float swing = 0;
        for (int q = 2; q <= g.players; ++q) {
            if (numStars[q] == 0 && army[q] == 0) continue;
            const float diff = finalProduction[Us] - finalProduction[q];
            const float change = gain * (incumbent == q ? 2 : 1);
            const bool holding = incumbent == Us && protective;
            const float before = holding ? diff - change : diff;
            const float after = holding ? diff : diff + change;
            const float middle = (before + after) * 0.5f;
            float importance = 1.0f / (1.0f + abs(middle) / window);
            if (before <= 0 && after >= 0 && remain <= 13) importance += 0.32f;
            if (q == incumbent) importance *= 1.18f;
            swing = max(swing, importance);
        }
        float result = 0.68f + 0.65f * swing;
        if (protective || incumbent != Us) return result;
        return result * (remain <= 13 ? 0.43f : 0.71f);
    }

    float donorPrice(int src, const Route& r, int free, bool defense) const {
        const float safetyCost = min(0.31f, area[src].threat / (44.0f + area[src].cover + ships[src]));
        const float scarcity = max(0.0f, (soft[src] + 10.0f - (ships[src] - free)) / (free + 35.0f));
        const float capRelief = min(0.23f, max(0.0f, (ships[src] - g.cap[src] * 0.46f) / (35.0f + 1.7f * g.cap[src])));
        return (1.0f + safetyCost + 0.11f * scarcity - capRelief) / float(r.factor) + (defense ? 0.001f : 0.004f) * r.eta;
    }

    static bool cheaper(const Offer& a, const Offer& b) {
        if (a.unitCost != b.unitCost) return a.unitCost < b.unitCost;
        if (a.maxArrive != b.maxArrive) return a.maxArrive > b.maxArrive;
        return a.src < b.src;
    }

    Packet fill(int dst, int eta, int desired, const vector<Offer>& offers) const {
        Packet p;
        p.target = dst;
        p.eta = eta;
        for (const auto& offer : offers) {
            const int still = desired - p.delivered;
            if (still <= 0) break;
            const int sent = still >= offer.maxArrive ? min(offer.maxSend, offer.route->sendFor(offer.maxArrive))
                                                      : offer.route->sendFor(still);
            const int arrives = offer.route->delivered(sent);
            p.orders.push_back({offer.src, dst, sent, offer.route, offer.delay});
            p.sent += sent;
            p.price += arrives * offer.unitCost + 0.30f;
            p.delivered += arrives;
        }
        return p;
    }

    int verify(const Packet& packet, int end, int start, bool continuous) const {
        array<int, Lookahead + 1> extra{};
        for (const Order& o : packet.orders) {
            const int eta = o.route->eta + o.delay;
            extra[eta] += o.route->delivered(o.sent);
            start = min(start, eta);
        }
        const int dst = packet.target;
        Star s = at(dst, start - 1);
        for (int t = start; t <= end; ++t) {
            s = step(dst, s, inbound[index(dst, t)], extra[t]);
            if (continuous && t >= packet.eta && s.owner != Us) return -1;
        }
        return s.owner == Us ? s.ships : -1;
    }

    void defend() {
        vector<int> threatened;
        for (int i = 0; i < g.n; ++i) {
            if (firstLoss[i] == Inf) continue;
            threatened.push_back(i);
            urgency[i] = (8.0f + 4.0f * g.growth[i] + min(ships[i], 60) * 0.25f) / (2.0f + firstLoss[i]);
            if (i == g.home[Us]) urgency[i] *= 1.45f;
            urgency[i] *= finalPriority(i, true);
        }
        stable_sort(threatened.begin(), threatened.end(), [&](int a, int b) { return urgency[a] > urgency[b]; });
        vector<Offer> offers;
        offers.reserve(mine.size());
        for (const int dst : threatened) {
            for (int attempt = 0; attempt < 2; ++attempt) {
                const int eta = firstLoss[dst];
                if (eta == Inf) break;
                const int want = max(1, at(dst, eta).claim);
                int total = 0;
                offers.clear();
                for (const int src : mine) {
                    if (src == dst) continue;
                    const int free = available(src, g.players == 4 ? 0.41f : 0.48f);
                    if (free <= 1) continue;
                    const Route* route = nullptr;
                    float cost = 1e9f;
                    for (const Route& r : g.routes[g.edge(src, dst)]) {
                        if (r.eta > eta || r.eta < firstOurs[dst]) continue;
                        if (r.delivered(free) == 0) continue;
                        const float c = donorPrice(src, r, free, true) + 0.016f * (eta - r.eta);
                        if (c < cost) {
                            cost = c;
                            route = &r;
                        }
                    }
                    if (!route) continue;
                    const int maxArrive = route->delivered(free);
                    total += maxArrive;
                    offers.push_back({src, free, maxArrive, route, cost});
                }
                if (total < want) break;
                sort(offers.begin(), offers.end(), cheaper);
                const int usefulExtra = min(13, 2 + g.growth[dst] + want / 13);
                Packet p = fill(dst, eta, want + usefulExtra, offers);
                if (verify(p, eta, eta, false) < 0) {
                    p = fill(dst, eta, want + 2 * usefulExtra + eta / 2, offers);
                    if (verify(p, eta, eta, false) < 0) break;
                }
                if (p.orders.size() > 1 && p.delivered > want + 2) {
                    const int cushion = min(7, 1 + g.growth[dst]);
                    const Packet smaller = fill(dst, eta, max(want, p.delivered - (usefulExtra + 2)), offers);
                    if (p.sent - smaller.sent >= 5 && verify(smaller, eta, eta, false) >= cushion) p = smaller;
                }
                const int budget = 10 + 4 * g.growth[dst] + max(ships[dst], want) * 2 +
                                   (numStars[Us] <= 2 ? 55 : 0);
                if (p.sent > budget && iLoseCheaply(dst)) break;
                commit(p);
            }
        }
    }

    void guardFinish() {
        if (remain > 6 || style.finalTiming > -0.40f || mine.size() < 2) return;
        vector<pair<float, int>> objectives;
        vector<int> requirements(g.n, 0);
        for (int dst : mine) {
            if (firstLoss[dst] <= remain || g.growth[dst] < 2) continue;
            array<Response, Owners> striking;
            for (int src = 0; src < g.n; ++src) {
                const int q = pos.owner[src];
                if (q <= Us || at(src, remain - 1).owner != q) continue;
                int reach = 0;
                for (const Route& r : g.routes[g.edge(src, dst)]) {
                    if (r.eta > remain || r.factor < 0.45) continue;
                    const int count = at(src, remain - r.eta).ships;
                    reach = max(reach, r.delivered(max(0, count - g.cap[src] / 7 - 2)));
                }
                if (reach > 0) striking[q].add(float(reach));
            }
            float potential = 0;
            for (int q = 2; q <= g.players; ++q) potential = max(potential, striking[q].credible());
            const int need = int(potential * 0.84f) + at(dst, remain).claim;
            if (need < 4) continue;
            requirements[dst] = need + 1;
            const float payoff = (4.0f + g.growth[dst] * 4.0f) * finalPriority(dst, true);
            objectives.emplace_back(-payoff / (8.0f + need), dst);
        }
        sort(objectives.begin(), objectives.end());
        vector<Offer> offers;
        int issued = 0;
        for (const auto& item : objectives) {
            const int dst = item.second;
            offers.clear();
            for (const int src : mine) {
                if (src == dst) continue;
                const int free = available(src, 0.90f);
                const Route* selected = nullptr;
                float price = 1e9f;
                for (const Route& r : g.routes[g.edge(src, dst)]) {
                    if (r.eta > remain || r.delivered(free) < 2) continue;
                    const float cost = donorPrice(src, r, free, true);
                    if (price > cost) { price = cost; selected = &r; }
                }
                if (selected) offers.push_back({src, free, selected->delivered(free), selected, price});
            }
            sort(offers.begin(), offers.end(), cheaper);
            const Packet p = fill(dst, remain, requirements[dst], offers);
            if (p.delivered * 4 < requirements[dst] * 3 || p.sent > 38 + 7 * g.growth[dst]) continue;
            commit(p);
            if (++issued >= 2) break;
        }
    }

    bool iLoseCheaply(int i) const {
        if (i == g.home[Us] || numStars[Us] <= 1 || remain < 9) return false;
        return area[i].enemy > area[i].support[Us] * 1.15f || firstLoss[i] < 5;
    }

    float valueOf(int i, int eta, int incumbent) const {
        const Geography& a = area[i];
        const float gr = float(g.growth[i]);
        const bool neutral = incumbent == 0 && pos.owner[i] == 0;
        float value = (neutral ? 7.0f : 10.0f) + gr * (neutral ? 7.6f : 9.4f);
        value += min(10.0f, a.gateway * (pos.turn <= 22 ? 2.3f : 0.8f));
        if (!neutral && incumbent > Us) value *= priority[incumbent];
        if (neutral) {
            const float danger = a.enemy / (32.0f + a.support[Us]);
            const float contest = eta - a.hostileEta;
            value *= 1.0f - min(0.30f, 0.11f * max(0.0f, danger - 0.58f));
            if (contest <= 2 && danger >= 0.6f) value *= 1.10f;
            if (pos.turn <= 6 && a.hostileEta <= eta + 2) value *= 0.91f;
            if (style.frontier != 0.0f && a.hostileEta < Inf) {
                const float contestable = 1.0f - min(1.0f, abs(float(a.hostileEta - eta)) / 10.0f);
                value *= max(0.50f, 1.0f + style.frontier * contestable);
            }
        } else {
            const float danger = a.enemy / (26.0f + a.support[Us]);
            value *= 1.0f - min(0.28f, max(0.0f, danger - 0.83f) * 0.125f);
        }
        if (remain <= 30) {
            const float timeLeft = float(remain - eta);
            const float finish = clamp((30.0f - timeLeft) / 30.0f, 0.0f, 1.0f);
            const float rankGain = incumbent > Us ? 1.24f : 0.97f;
            value = value * (1.0f - 0.50f * finish) + finish * (2.0f + 5.2f * gr * rankGain);
            value *= finalPriority(i);
        }
        if (pos.turn == 1 && i == style.firstTarget) value *= 2.35f;
        return value;
    }

    int seedFor(int i, int t, int enemy) const {
        const Geography& a = area[i];
        const int gr = g.growth[i];
        int seed = 1 + max(0, gr - 1) * 2;
        if (g.logistic && gr >= 4 && remain - t > 27) seed += (gr - 3) * 2;
        if (enemy != 0 || a.hostileEta <= t + 2) {
            const float danger = max(0.0f, a.threat - 0.20f * a.support[Us] - 4.0f);
            seed += min(17, int(danger * (enemy != 0 ? 0.73f : 0.45f)));
        }
        if (enemy > Us && t >= 2) seed += min(27, int(responseAt(i, t, enemy) * 0.29f));
        if (remain - t <= 12) seed = max(1, seed * (remain - t + 2) / 14);
        return max(1, int(seed * style.starters));
    }

    Packet bestAttack() const {
        Packet best;
        if (mine.empty()) return best;
        const int timeLimit = min(horizon, pos.turn < 9 ? 25 : 37);
        vector<Offer> offers;
        offers.reserve(mine.size());
        vector<int> budget(g.n);
        vector<Offer> unique;
        vector<unsigned char> seen(g.n, 0);
        array<vector<Offer>, Lookahead + 1> bins;
        for (int src : mine) budget[src] = available(src, armyLead > 1.47f ? 0.87f : 1.0f);
        for (int dst = 0; dst < g.n; ++dst) {
            if (pos.owner[dst] == Us || (firstOurs[dst] <= horizon && firstLoss[dst] == Inf)) continue;
            if (campaign && dst == campaign->target) continue;
            for (int t = 1; t <= timeLimit; ++t) bins[t].clear();
            array<int, Lookahead + 1> delivered{};
            for (int src : mine) {
                const int free = budget[src];
                if (free <= 1) continue;
                for (const Route& r : g.routes[g.edge(src, dst)]) {
                    if (r.eta > timeLimit || r.factor < 0.145) continue;
                    const int arrived = r.delivered(free);
                    if (arrived <= 0) continue;
                    bins[r.eta].push_back({src, free, arrived, &r, donorPrice(src, r, free, false)});
                    delivered[r.eta] += arrived;
                }
            }
            for (int t = 1; t <= timeLimit; ++t) {
                if (bins[t].empty() || at(dst, t).owner == Us) continue;
                const int incumbent = at(dst, t).owner;
                const int gap = max(1, at(dst, t).claim + 1);
                const int back = t <= 5 ? 0 : (t < 12 ? 1 : 2);
                int upper = delivered[t];
                for (int d = 1; d <= back; ++d) upper += delivered[t - d];
                if (upper < gap) continue;
                const int desired = gap + seedFor(dst, t, incumbent) - 1;
                const float value = valueOf(dst, t, incumbent);
                const float damage = incumbent == 0 ? 0.0f : min(45.0f, gap * 0.14f);
                const float timing = remain <= 16
                    ? 1.0f + style.finalTiming * (remain - t) * 0.036f : 1.0f;
                const float timePrice = timing * style.pace * t * (1.1f + 0.36f * g.growth[dst]);
                if ((value + damage) / (8.0f + gap * 0.65f + timePrice) <= best.score) continue;
                offers.clear();
                for (int e = t; e >= t - back; --e) {
                    for (Offer option : bins[e]) {
                        option.unitCost += 0.11f * (t - e);
                        offers.push_back(option);
                    }
                }
                sort(offers.begin(), offers.end(), cheaper);
                unique.clear();
                unique.reserve(offers.size());
                std::fill(seen.begin(), seen.end(), 0);
                for (const Offer& option : offers) {
                    if (seen[option.src]) continue;
                    seen[option.src] = 1;
                    unique.push_back(option);
                }
                Packet p = fill(dst, t, desired, unique);
                if (p.delivered < gap) continue;
                const int holdUntil = min(horizon, t + (remain - t <= 14 ? 14 : 5));
                int result = verify(p, holdUntil, t, true);
                if (result < 0 && lastHostile[dst] >= t) {
                    p = fill(dst, t, desired + 3 + max(5, seedFor(dst, t, incumbent)) * 2, unique);
                    result = verify(p, holdUntil, t, true);
                }
                if (result < 0) continue;
                const float seed = max(0, p.delivered - gap);
                const float net = max(1.0f, p.price - 0.62f * seed);
                float score = (value + damage) / (8.0f + net + timePrice);
                if (p.delivered < desired && incumbent > Us) score *= 0.95f;
                if (incumbent > Us && t >= 4 && remain > 16) {
                    const float resistance = max(0.0f, area[dst].support[incumbent] - 0.55f * area[dst].support[Us]);
                    score /= 1.0f + min(0.5f, resistance * 0.0045f * (t - 2) / (3.0f + t));
                }
                if (incumbent > Us && t >= 2 && !reactions.empty()) {
                    const float response = max(0.0f, responseAt(dst, t, incumbent) - seed * 0.9f);
                    score /= 1.0f + min(1.20f, response * (0.46f + (remain <= 15 ? 0.15f : 0.0f)) /
                        (20.0f + gap * 0.53f + area[dst].support[Us] * 0.14f));
                }
                if (remain <= 15 && style.finalTiming > 0) {
                    score *= 1.0f + style.finalTiming * (t + 1 >= remain ? 0.23f : 0.025f * (t - remain));
                }
                if (score > best.score) {
                    p.score = score;
                    best = std::move(p);
                }
            }
        }
        const float threshold = remain <= 20 ? 0.14f :
            (armyLead > 1.65f ? 0.19f : (g.players == 4 ? 0.285f : 0.26f));
        if (best.score * style.aggression < threshold) return Packet{};
        return best;
    }

    void attack() {
        if (style.aggression <= 0.0f) return;
        const int maxPackets = min(fastModel ? 5 : 11, 4 + int(mine.size()) / 2);
        for (int k = 0; k < maxPackets; ++k) {
            const Packet p = bestAttack();
            if (p.target < 0) break;
            commit(p);
        }
    }

    Packet synchronizedPacket(int dst, int t, bool ongoing, vector<Offer>& offers) const {
        const int enemy = at(dst, t).owner, gap = max(1, at(dst, t).claim + 1);
        const int holdUntil = min(horizon, t + 4);
        if (enemy == Us && firstLoss[dst] > holdUntil) return Packet{};
        offers.clear();
        int maximum = 0;
        const float safety = ongoing ? 0.88f : 0.99f;
        for (int src : mine) {
            if (src == dst) continue;
            Offer best{src, 0, 0, nullptr, 1e9f};
            for (const Route& r : g.routes[g.edge(src, dst)]) {
                const int delay = t - r.eta;
                if (delay < 0 || delay > 7 || r.factor < 0.37 || firstLoss[src] <= delay) continue;
                const int free = at(src, delay).ships - max(hard[src], int(soft[src] * safety));
                if (free < 4) continue;
                const int arrive = r.delivered(free);
                if (arrive < 3) continue;
                const float price = donorPrice(src, r, free, false) + delay * 0.030f;
                if (price < best.unitCost) best = {src, free, arrive, &r, price, delay};
            }
            if (!best.route) continue;
            maximum += best.maxArrive;
            offers.push_back(best);
        }
        if (maximum < gap || (!ongoing && offers.size() < 2)) return Packet{};
        sort(offers.begin(), offers.end(), cheaper);
        const int cushion = seedFor(dst, t, enemy);
        Packet p = fill(dst, t, gap + cushion - 1, offers);
        if (verify(p, holdUntil, t, true) < 0) {
            p = fill(dst, t, gap + cushion * 2 + 6, offers);
            if (verify(p, holdUntil, t, true) < 0) return Packet{};
        }
        int due = 0, later = 0;
        for (const Order& o : p.orders) (o.delay == 0 ? due : later) += o.sent;
        if (!ongoing && (due < 6 || later < 6 || due * 10 < p.sent)) return Packet{};
        const float extra = max(0, p.delivered - gap);
        const float damage = enemy == 0 ? 0 : min(35.0f, gap * 0.14f);
        p.score = (valueOf(dst, t, enemy) + damage) /
            (10.0f + p.price - 0.53f * extra + t * (1.5f + 0.38f * g.growth[dst]));
        if (enemy > Us && t > 4 && remain > 18) {
            const float reinforcement = max(0.0f, area[dst].support[enemy] - 0.46f * area[dst].support[Us]);
            p.score /= 1.0f + min(0.36f, reinforcement * 0.0029f);
        }
        if (enemy > Us && !reactions.empty()) {
            const float response = max(0.0f, responseAt(dst, t, enemy) - extra);
            p.score /= 1.0f + min(1.05f, response * 0.52f / (22.0f + gap * 0.52f));
        }
        return p;
    }

    void sendScheduled(const Packet& p) {
        // Recompute future departures when the next position is available.
        Packet due;
        due.target = p.target;
        bool future = false;
        for (const Order& o : p.orders) {
            if (o.delay == 0) {
                due.orders.push_back(o);
            } else {
                const int growth = max(0, at(o.src, o.delay).ships - ships[o.src]);
                scheduled[o.src] += max(0, o.sent - growth);
                future = true;
            }
        }
        if (!due.orders.empty()) commit(due);
        if (future) {
            campaign->target = p.target;
            campaign->impactTurn = pos.turn + p.eta - 1;
        } else campaign->target = -1;
    }

    void resumeCampaign() {
        if (!campaign || campaign->target < 0) return;
        const int t = campaign->impactTurn - pos.turn + 1;
        const int dst = campaign->target;
        if (t < 1 || t > horizon) {
            campaign->target = -1;
            return;
        }
        vector<Offer> offers;
        offers.reserve(mine.size());
        const Packet p = synchronizedPacket(dst, t, true, offers);
        if (p.target < 0) campaign->target = -1;
        else sendScheduled(p);
    }

    void startCampaign() {
        if (!campaign || campaign->target >= 0 || mine.size() < 2 || pos.turn < 12 || remain < 5) return;
        vector<Offer> offers;
        offers.reserve(mine.size());
        if (armyLead < 0.95f && remain > 20) return;
        float threshold = armyLead > 1.45f ? 0.185f : 0.245f;
        if (remain <= 20) threshold *= 0.73f;
        Packet best;
        const int limit = min(horizon, g.n <= 50 ? 19 : 15);
        for (int dst = 0; dst < g.n; ++dst) {
            if (pos.owner[dst] == Us || firstOurs[dst] <= limit || area[dst].friendlyEta > limit - 2) continue;
            for (int t = max(4, area[dst].friendlyEta); t <= limit; ++t) {
                if (at(dst, t).owner == Us) continue;
                const float upper = (valueOf(dst, t, at(dst, t).owner) + 0.14f * max(0, at(dst, t).claim)) /
                    (10.0f + 0.79f * max(0, at(dst, t).claim) + 1.50f * t);
                if (upper <= max(threshold, best.score)) continue;
                Packet p = synchronizedPacket(dst, t, false, offers);
                if (p.score > max(threshold, best.score)) best = std::move(p);
            }
        }
        if (best.target >= 0) sendScheduled(best);
    }

    void supply() {
        if (remain <= 4 || mine.size() < 2) return;
        const bool plentyNeutral = production[0] * 4 > totalProduction;
        vector<float> front(g.n, 0);
        vector<int> need(g.n, 0);
        for (int i : mine) {
            const Geography& a = area[i];
            const float hostile = a.hostileEta >= Inf ? 0.0f : 9.0f / (4.0f + a.hostileEta);
            front[i] = hostile * (1.0f + 0.011f * min(70.0f, a.enemy));
            if (plentyNeutral) front[i] += min(0.56f, a.gateway * 0.2f);
            const int target = int(g.cap[i] * (front[i] > 0.85f ? 0.59f : 0.40f)) + int(a.threat * 0.34f);
            need[i] = firstLoss[i] <= 8 ? 0 : max(0, target - at(i, min(horizon, 7)).ships);
        }
        int issued = 0;
        for (int src : mine) {
            if (reinforced[src] || firstLoss[src] <= 8 || issued >= 10) continue;
            const int keep = max(soft[src], int(g.cap[src] * (plentyNeutral ? 0.58f : 0.48f)));
            const int free = max(0, ships[src] - max(keep, hard[src]) - scheduled[src]);
            if (free < (pos.turn < 20 ? 14 : 9)) continue;
            float best = 0.0f;
            int dst = -1, send = 0;
            const Route* route = nullptr;
            for (int i : mine) {
                if (i == src || firstLoss[i] <= 12 || front[i] < front[src] + 0.12f) continue;
                const int lowReserve = max(0, 12 + g.growth[i] - ships[i]);
                const float direction = front[i] - front[src];
                for (const Route& r : g.routes[g.edge(src, i)]) {
                    if (r.eta > min(remain - 3, 21) || r.factor < 0.53) continue;
                    const int full = r.delivered(free);
                    const int future = at(i, r.eta).ships;
                    const int usable = max(need[i], lowReserve + int(direction * 17.0f));
                    if (full < 7 || usable < 7) continue;
                    const int delivered = min(full, usable);
                    const float load = 1.0f + future / (18.0f + 0.7f * g.cap[i]);
                    const float score = (0.5f + direction) * (delivered + min(need[i], delivered) * 0.85f)
                                     * float(r.factor) / (load * (5.0f + r.eta));
                    if (score > best) {
                        best = score;
                        dst = i;
                        route = &r;
                        send = r.sendFor(delivered);
                    }
                }
            }
            if (dst < 0 || best < 0.72f) continue;
            Packet p;
            p.target = dst;
            p.orders.push_back({src, dst, send, route});
            need[dst] = max(0, need[dst] - route->delivered(send));
            reinforced[dst] = true;
            commit(p);
            ++issued;
        }
    }

    void escape() {
        if (numStars[Us] != 1 || remain <= 1 || friendlyCommitted > 0) return;
        const int src = mine.front();
        if (firstLoss[src] > 2 || ships[src] <= 1) return;
        const Route* best = nullptr;
        int dst = -1;
        int bestTime = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == src) continue;
            for (const Route& r : g.routes[g.edge(src, j)]) {
                const int delivered = r.delivered(ships[src]);
                if (delivered <= 0) continue;
                const int time = r.eta > remain ? min(remain + 1, r.eta) : r.eta;
                if (time <= bestTime) continue;
                bestTime = time;
                best = &r;
                dst = j;
            }
        }
        if (best && bestTime > firstLoss[src] + 2) orders.push_back({src, dst, ships[src], best});
    }

public:
    Planner(const Game& g, const Position& pos, Style style = {}, Campaign* campaign = nullptr, bool fastModel = false) :
        g(g), pos(pos), style(style), campaign(campaign), fastModel(fastModel),
        remain(g.maxTurns - pos.turn + 1),
        horizon(min(Lookahead, remain)), stride(horizon + 1), ships(pos.ships), hard(g.n), soft(g.n),
        scheduled(g.n), firstOurs(g.n), firstLoss(g.n), lastHostile(g.n), projectedOwner(g.n, -1),
        inbound(g.n * stride), forecast(g.n * stride),
        area(g.n), urgency(g.n), reinforced(g.n) {
        for (const Fleet& f : pos.fleets) {
            if (f.eta > horizon) continue;
            inbound[index(f.dst, f.eta)].add(f.owner, f.ships);
            if (f.owner > Us) lastHostile[f.dst] = max(lastHostile[f.dst], f.eta);
        }
        for (int i = 0; i < g.n; ++i) {
            refresh(i);
            reserve(i);
        }
        survey();
        forecastResponses();
    }

    vector<Order> decide() {
        defend();
        guardFinish();
        resumeCampaign();
        attack();
        startCampaign();
        supply();
        escape();
        return std::move(orders);
    }
};

struct Rehearsal {
    const Game& g;
    const int center, sector;
    Position state;
    array<vector<int>, Owners> world;
    array<int, Owners> eliminated{};
    vector<Arrival> arrivals;
    vector<Fleet> flying;
    uint64_t random;

    Rehearsal(const Game& g, const Position& position, uint64_t seed) : g(g),
        center(g.n % g.players), sector(g.n / g.players), state(position), arrivals(g.n), random(seed) {
        for (int seat = 0; seat < g.players; ++seat) {
            world[seat].resize(g.n);
            for (int i = 0; i < g.n; ++i) {
                world[seat][i] = i < center ? i : center + ((i - center + seat * sector) % (g.n - center));
            }
        }
    }

    uint64_t draw() {
        random += 0x9e3779b97f4a7c15ULL;
        uint64_t v = random;
        v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9ULL;
        v = (v ^ (v >> 27)) * 0x94d049bb133111ebULL;
        return v ^ (v >> 31);
    }

    Position fromSeat(int seat) const {
        Position view(g.n);
        view.turn = state.turn;
        const auto relative = [&](int q) { return q == 0 ? 0 : 1 + (q - 1 + g.players - seat) % g.players; };
        for (int i = 0; i < g.n; ++i) {
            const int global = world[seat][i];
            view.owner[i] = relative(state.owner[global]);
            view.ships[i] = state.ships[global];
        }
        const int inverse = (g.players - seat) % g.players;
        view.fleets.reserve(state.fleets.size());
        for (const Fleet& f : state.fleets) view.fleets.push_back({relative(f.owner), world[inverse][f.dst], f.ships, f.eta});
        return view;
    }

    void apply(const array<vector<Order>, Owners>& choices) {
        for (int seat = 0; seat < g.players; ++seat) {
            for (const Order& o : choices[seat]) {
                const int src = world[seat][o.src], dst = world[seat][o.dst];
                state.ships[src] -= o.sent;
                state.fleets.push_back({seat + 1, dst, o.route->delivered(o.sent), o.route->eta});
            }
        }
        fill(arrivals.begin(), arrivals.end(), Arrival{});
        flying.clear();
        for (Fleet f : state.fleets) {
            if (--f.eta == 0) arrivals[f.dst].add(f.owner, f.ships);
            else flying.push_back(f);
        }
        state.fleets.swap(flying);
        for (int i = 0; i < g.n; ++i) {
            int& q = state.owner[i];
            int& count = state.ships[i];
            if (q != 0) count = g.grow(i, count);
            if (arrivals[i].mask == 0) continue;
            Arrival& a = arrivals[i];
            a.add(q, count);
            array<int, Owners> winners{};
            int size = 0, best = -1, second = 0;
            for (int p = 0; p <= g.players; ++p) {
                if (!(a.mask & (1U << p))) continue;
                if (a.force[p] > best) {
                    second = max(0, best);
                    best = a.force[p];
                    size = 0;
                    winners[size++] = p;
                } else if (a.force[p] == best) {
                    second = best;
                    winners[size++] = p;
                } else second = max(second, a.force[p]);
            }
            if (a.force[q] != best) q = winners[size == 1 ? 0 : draw() % size];
            count = best - second;
        }
        unsigned present = 0;
        for (int q : state.owner) present |= 1U << q;
        for (const Fleet& f : state.fleets) present |= 1U << f.owner;
        for (int q = 1; q <= g.players; ++q) {
            if (eliminated[q] == 0 && !(present & (1U << q))) eliminated[q] = state.turn;
        }
        ++state.turn;
    }

    float evaluation() const {
        array<float, Owners> worth{};
        for (int i = 0; i < g.n; ++i) {
            const int q = state.owner[i];
            if (q == 0) continue;
            const int count = state.ships[i], gr = g.growth[i];
            float landing = g.logistic ? min(0.13f * g.cap[i], count * 0.25f) : 0.0f;
            worth[q] += 2.8f + 6.5f * gr + 0.73f * count + landing;
            if (i == world[q - 1][g.home[Us]]) worth[q] += 7.0f;
        }
        for (const Fleet& f : state.fleets) worth[f.owner] += f.ships * (0.66f - 0.012f * min(35, f.eta));
        const float largest = *max_element(worth.begin() + 2, worth.begin() + g.players + 1);
        float others = 0;
        for (int p = 2; p <= g.players; ++p) others += worth[p];
        return worth[Us] - 0.68f * largest - 0.32f * others / (g.players - 1);
    }

    float tacticalValue() const {
        array<float, Owners> production{}, units{}, flow{};
        const int left = g.maxTurns - state.turn + 1;
        for (int i = 0; i < g.n; ++i) {
            const int q = state.owner[i];
            if (q == 0) continue;
            const int count = state.ships[i];
            production[q] += g.growth[i];
            units[q] += count;
            flow[q] += g.grow(i, count) - count;
        }
        for (const Fleet& f : state.fleets) {
            const float usable = f.eta > left ? 0.16f : (0.85f - 0.016f * min(35, f.eta));
            units[f.owner] += f.ships * usable;
        }
        if (left <= 0) {
            float score = 0.0f;
            for (int q = 2; q <= g.players; ++q) {
                if (eliminated[Us] || eliminated[q]) {
                    const int a = eliminated[Us] == 0 ? Inf : eliminated[Us];
                    const int b = eliminated[q] == 0 ? Inf : eliminated[q];
                    score += a == b ? 0.0f : (a > b ? 130.0f : -130.0f);
                } else {
                    const float diff = production[Us] - production[q];
                    score += diff == 0 ? 0.0f : (diff > 0 ? 68.0f : -68.0f);
                    score += diff / (3.0f + abs(diff)) * 11.0f;
                }
            }
            return score;
        }
        const float timeToFinish = min(1.0f, left / 34.0f);
        const float economic = 8 + (1.0f - timeToFinish) * 4.0f;
        array<float, Owners> worth{};
        for (int q = 1; q <= g.players; ++q) {
            worth[q] = economic * production[q] + (0.76f * timeToFinish + 0.14f) * units[q]
                     + 2.9f * timeToFinish * flow[q];
        }
        float score = 0;
        for (int q = 2; q <= g.players; ++q) {
            if (eliminated[Us] || eliminated[q]) {
                const int a = eliminated[Us] == 0 ? Inf : eliminated[Us];
                const int b = eliminated[q] == 0 ? Inf : eliminated[q];
                score += a == b ? 0.0f : (a > b ? 135.0f : -135.0f);
                continue;
            }
            const float diff = worth[Us] - worth[q];
            const float scale = 52.0f + 1.1f * min(worth[Us], worth[q]) * timeToFinish / 5.0f;
            score += 110.0f * diff / (scale + abs(diff));
        }
        return score;
    }
};

vector<Order> chooseOpening(const Game& g, const Position& pos, Style& use) {
    if (g.n > 76 || g.maxTurns < 14 || g.home[Us] < 0 || g.n % g.players > 1) {
        return Planner(g, pos).decide();
    }
    const int home = g.home[Us];
    vector<pair<float, int>> targets;
    for (int i = 0; i < g.n; ++i) {
        if (pos.owner[i] != 0) continue;
        float best = 0;
        for (const Route& r : g.routes[g.edge(home, i)]) {
            const int sent = r.sendFor(pos.ships[i] + 1);
            if (sent > pos.ships[home] - 10) continue;
            const float raw = (6.0f + 7.0f * g.growth[i]) / (12.0f + sent + r.eta * (1.9f + 0.5f * g.growth[i]));
            best = max(best, raw);
        }
        if (best > 0) targets.emplace_back(-best, i);
    }
    sort(targets.begin(), targets.end());
    vector<Style> styles{
        {}, {1.55f, 0.67f, 0.61f, 0.12f}, {1.18f, 0.83f, 0.70f, 0.39f},
        {0.72f, 1.14f, 0.76f, -0.17f}, {1.42f, 0.74f, 0.81f, -0.30f},
        {1.06f, 1.34f, 0.76f, 0.22f}, {0.81f, 0.58f, 1.05f, 0.03f}
    };
    const int forced = g.n <= 42 ? 5 : 3;
    for (int j = 0; j < int(targets.size()) && j < forced; ++j) {
        styles.push_back({1.22f, 0.80f, 0.77f, 0.08f, targets[j].second});
    }
    const int end = min(g.maxTurns - 1, g.n <= 37 ? 26 : (g.n <= 52 ? 23 : 20));
    vector<Order> bestOrders;
    float bestValue = -1e9f;
    vector<vector<array<int, 3>>> tried;
    for (const Style& style : styles) {
        const vector<Order> chosen = Planner(g, pos, style).decide();
        vector<array<int, 3>> signature;
        for (const Order& o : chosen) signature.push_back({o.dst, o.sent, o.route->speed});
        sort(signature.begin(), signature.end());
        if (find(tried.begin(), tried.end(), signature) != tried.end()) continue;
        tried.push_back(std::move(signature));
        array<float, 2> score{};
        const int scenarios = g.n <= 46 ? 2 : 1;
        for (int mode = 0; mode < scenarios; ++mode) {
            Rehearsal sim(g, pos, g.seed + uint64_t(mode) * 0x123456789abcdefULL);
            for (int t = 1; t <= end; ++t) {
                array<vector<Order>, Owners> turn;
                for (int seat = 0; seat < g.players; ++seat) {
                    if (seat == 0 && t == 1) {
                        turn[seat] = chosen;
                        continue;
                    }
                    Style agent;
                    if (t <= 9) {
                        if (seat == 0) agent = style;
                        else if (mode == 1) agent = styles[(seat % 2) + 1];
                    }
                    Position view = sim.fromSeat(seat);
                    turn[seat] = Planner(g, view, agent).decide();
                }
                sim.apply(turn);
                if (t == 11) score[mode] += 0.18f * sim.evaluation();
                if (t == 18 && t < end) score[mode] += 0.24f * sim.evaluation();
            }
            score[mode] += 0.58f * sim.evaluation();
        }
        const float value = scenarios == 1 ? score[0] : 0.34f * max(score[0], score[1]) + 0.66f * min(score[0], score[1]);
        if (value > bestValue) {
            bestValue = value;
            bestOrders = chosen;
            use = style;
        }
    }
    return bestOrders;
}

struct Alternative {
    vector<Order> orders;
    vector<array<int, 4>> signature;
    Campaign campaign;
};

Alternative alternative(vector<Order> orders, Campaign campaign) {
    Alternative a{std::move(orders), {}, campaign};
    a.signature.reserve(a.orders.size());
    for (const Order& o : a.orders) a.signature.push_back({o.src, o.dst, o.sent, o.route->speed});
    sort(a.signature.begin(), a.signature.end());
    return a;
}

float scoreAlternative(const Game& g, const Position& pos, const Alternative& option, int depth, int mode) {
    Rehearsal sim(g, pos, g.seed + uint64_t(pos.turn) * 0x19795720a6cb508bULL + mode);
    float intermediate = 0;
    for (int t = 0; t < depth; ++t) {
        array<vector<Order>, Owners> turn;
        for (int seat = 0; seat < g.players; ++seat) {
            if (sim.eliminated[seat + 1]) continue;
            if (seat == 0 && t == 0) {
                turn[seat] = option.orders;
                continue;
            }
            Style policy;
            if (seat != 0) {
                if (mode == 0) {
                    policy.reserve = 1.065f;
                    policy.aggression = 0.98f;
                } else {
                    policy.reserve = 0.88f;
                    policy.pace = 1.34f;
                    policy.aggression = 1.24f;
                }
            }
            Position view = sim.fromSeat(seat);
            turn[seat] = Planner(g, view, policy, nullptr, true).decide();
        }
        sim.apply(turn);
        if (t == depth / 2 - 1) intermediate = sim.tacticalValue();
    }
    const float final = sim.tacticalValue();
    return sim.state.turn > g.maxTurns ? final + 0.045f * intermediate : 0.24f * intermediate + 0.76f * final;
}

vector<Order> chooseTactical(const Game& g, const Position& pos, Campaign& campaign, const Style& style) {
    const Campaign prior = campaign;
    Campaign next = prior;
    vector<Order> normal = Planner(g, pos, style, &next).decide();
    const int remain = g.maxTurns - pos.turn + 1;
    const bool ending = remain <= 13;
    if (g.n > 53 || pos.turn < 10 || prior.target >= 0 || next.target >= 0 ||
        (!ending && pos.turn % (g.players >= 3 ? 3 : 2) != 0) || remain < 1) {
        campaign = next;
        return normal;
    }
    int attacks = 0, units = 0, controlled = 0, hostile = 0;
    for (int q : pos.owner) {
        controlled += q == Us;
        hostile += q > Us;
    }
    for (const Order& o : normal) {
        units += o.sent;
        if (pos.owner[o.dst] > Us) attacks += o.sent;
    }
    if ((hostile == 0 || controlled == 0 || (!ending && attacks < 14 && units < 25 && pos.turn % 6 != 0))) {
        campaign = next;
        return normal;
    }
    vector<Alternative> options;
    options.push_back(alternative(std::move(normal), next));
    vector<Style> styles{
        {1.06f, 0.91f, 1.19f, -0.10f, -1, 0.64f},
        {1.46f, 0.89f, 0.86f, 0.12f, -1, 1.24f},
        {0.66f, 0.84f, 0.94f, 0.06f, -1, 1.07f},
        {1.08f, 0.92f, 1.12f, 0.0f, -1, 0.0f}
    };
    if (ending) {
        if (g.n <= 43) {
            styles.push_back({0.69f, 0.80f, 0.79f, 0.0f, -1, 1.48f, 1.0f});
            styles.push_back({0.92f, 0.88f, 1.19f, 0.0f, -1, 0.78f, -0.95f});
        } else {
            styles[2] = {0.69f, 0.80f, 0.82f, 0.0f, -1, 1.42f, 1.0f};
        }
    }
    const int limit = g.n <= 35 ? int(styles.size()) : int(styles.size()) - 1;
    for (int j = 0; j < limit; ++j) {
        if (j == 3 && attacks < 25) continue;
        Alternative a = alternative(Planner(g, pos, styles[j]).decide(), Campaign{});
        const bool distinct = none_of(options.begin(), options.end(), [&](const Alternative& b) { return b.signature == a.signature; });
        if (distinct) options.push_back(std::move(a));
    }
    if (options.size() == 1) {
        campaign = next;
        return std::move(options[0].orders);
    }
    // Board size and phase bound the number of simulated turns deterministically.
    const bool playTwo = (g.n <= 29 && g.players <= 3) || (remain <= 7 && g.n <= 44);
    const int depth = min(remain, ending ? (g.n <= 42 ? 13 : 9) : (g.n <= 29 ? 10 : (g.n <= 39 ? 8 : 6)));
    vector<float> nominal;
    nominal.reserve(options.size());
    for (const Alternative& a : options) nominal.push_back(scoreAlternative(g, pos, a, depth, 0));
    const float margin = ending ? 2.0f : 1.4f;
    float best = nominal[0] + margin;
    int selected = 0;
    if (playTwo) {
        const float other = scoreAlternative(g, pos, options[0], depth, 1);
        best = 0.62f * min(nominal[0], other) + 0.38f * max(nominal[0], other) + margin;
    }
    for (int i = 1; i < int(options.size()); ++i) {
        float value = nominal[i];
        if (playTwo) {
            if (value + 9.0f < nominal[0]) continue;
            const float other = scoreAlternative(g, pos, options[i], depth, 1);
            value = 0.62f * min(value, other) + 0.38f * max(value, other);
        }
        if (value > best) {
            best = value;
            selected = i;
        }
    }
    campaign = options[selected].campaign;
    return std::move(options[selected].orders);
}

}  // namespace

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    Game game;
    if (!game.read()) return 0;
    Position pos(game.n);
    Style opening;
    Campaign campaign;
    while (pos.read()) {
        if (game.home.empty()) {
            game.home.assign(game.players + 1, -1);
            for (int i = 0; i < game.n; ++i) if (pos.owner[i] != 0) game.home[pos.owner[i]] = i;
        }
        const vector<Order> orders = (pos.turn == 1)
            ? chooseOpening(game, pos, opening)
            : chooseTactical(game, pos, campaign, pos.turn <= 9 ? opening : Style{});
        for (const Order& o : orders)
            cout << o.src << ' ' << o.dst << ' ' << o.sent << ' ' << o.route->speed << '\n';
        cout << "go\n" << flush;
    }
}
