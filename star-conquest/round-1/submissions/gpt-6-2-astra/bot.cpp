#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

namespace {
constexpr int sides = 5;
constexpr int horizon = 52;
constexpr int inf = 10000000;
struct State { int owner = 0, units = 0; };
struct Path {
    int speed, eta;
    int batch;
    double keep;
    int permille=-1;
    int arrives(int sent) const {
        if(permille>=0) return int(1LL*sent*permille/1000);
        return int(floor(sent*keep+1e-9));
    }
    int required(int landed) const {
        if(permille>=0) return permille?int(min<long long>(inf,(1000LL*landed+permille-1)/permille)):inf;
        return min<double>(inf, ceil((landed - 1e-9) / max(1e-15, keep)));
    }
};
struct Node {
    int g = 0, cap = 0;
    vector<int> growth;
    vector<double> shortfall;
    State now;
    array<State,horizon+1> future;
    array<array<int,sides>,horizon+1> arrivals{};
    int lastEvent = 0, hostileEvent = 0, nearestEnemy = inf, nearestFriend = inf;
    int available = 0, lostAt = 0;
    double pressure = 0;
    bool targeted = false;
    array<array<double,sides>,horizon+1> response{};
};
struct Order { int src, dst, number, path, wait=0, hold=0; };
struct Plan {
    double score = 0;
    int target = -1;
    vector<Order> orders;
};
struct Supply {
    int src, path, landed;
    double quality;
};
int n, players, turnLimit, turn, capacity, k, H;
bool logistic, linearDecay;
vector<int> speeds;
vector<Node> nodes;
vector<vector<int>> dista, nearby, neighborhood;
vector<vector<vector<Path>>> paths;
array<double,sides> production, power;
vector<Order> orders;
int aliveEnemies;

int grow(int i, int u) {
    const Node& p = nodes[i];
    if (!logistic) return p.g;
    return u < p.cap ? p.growth[u] : 0;
}
State tick(int i, State st, int h) {
    if (st.owner) st.units += grow(i,st.units);
    const auto &arr = nodes[i].arrivals[h];
    if (h > nodes[i].lastEvent) return st;
    int best = st.units + arr[st.owner], next = 0, owner = st.owner;
    for (int p = 0; p <= players; ++p) if (p != st.owner && arr[p]) {
        if (arr[p] > best) {
            next = best; best = arr[p]; owner = p;
        } else next = max(next, arr[p]);
    }
    return {owner, best-next};
}
void project(int i) {
    auto &p = nodes[i];
    p.future[0] = p.now;
    p.lostAt = 0;
    for (int h = 1; h <= H; ++h) {
        p.future[h] = tick(i,p.future[h-1],h);
        if (!p.lostAt && p.future[h].owner != 1 && p.future[h-1].owner == 1) p.lostAt = h;
    }
}
int economicReserve(const Node &p) {
    if (!logistic || p.g <= 2) return 0;
    return int(p.cap * (aliveEnemies>1 ? (turn<18?.20:.35) : (turn<18?.14:.31)));
}
void neighborhoods() {
    for(int j=0;j<n;++j) {
        auto &v=neighborhood[j];
        v.clear();
        array<int,sides> count{};
        int limit=n>160?12:22;
        for(int i:nearby[j]) {
            int owner=nodes[i].now.owner;
            if(i==j || !owner) continue;
            if(n<=88 || count[owner]++<limit) v.push_back(i);
        }
    }
}
void potential(int dst) {
    Node &p=nodes[dst];
    p.response={};
    for(int j:neighborhood[dst]) {
        const Node &q=nodes[j];
        if(j==dst || q.now.owner==0) continue;
        // Only a fraction of a garrison can leave without opening its own planet.
        double budget=max(0.,q.now.units-.22*q.cap);
        double distanceFactor=exp(-dista[j][dst]/40.);
        for(int h=1;h<=H;++h) {
            double v=0;
            for(const auto &route:paths[j][dst]) if(route.eta<h) {
                int waiting=min(9,h-route.eta-1);
                double grown=min<double>(max(0,q.cap-q.now.units),waiting*grow(j,q.now.units));
                v=max(v,route.keep*(budget+grown*.65));
            }
            p.response[h][q.now.owner]+=v*distanceFactor;
        }
    }
}
double response(const Node &p,int h) {
    return *max_element(p.response[min(H,h)].begin()+2,p.response[min(H,h)].begin()+players+1);
}
void prepare() {
    production.fill(0); power.fill(0);
    H = min(horizon,turnLimit-turn+1);
    for (int i=0;i<n;++i) {
        Node &p = nodes[i];
        project(i);
        production[p.now.owner] += p.g;
        power[p.now.owner] += p.now.units;
        for(int h=1;h<=H;++h)
            for(int q=1;q<=players;++q) power[q] += p.arrivals[h][q];
        p.targeted=false;
    }
    neighborhoods();
    aliveEnemies=0;
    for(int q=2;q<=players;++q) aliveEnemies += (power[q]>0 || production[q]>0);
    for (int i=0;i<n;++i) {
        Node &p=nodes[i];
        potential(i);
        p.nearestEnemy=p.nearestFriend=inf;
        p.pressure=0;
        for(int j=0;j<n;++j) if(j!=i) {
            const Node &q=nodes[j];
            if(q.now.owner>1) {
                p.nearestEnemy=min(p.nearestEnemy,dista[i][j]);
                p.pressure=max(p.pressure,(q.now.units+q.g*2)*exp(-dista[i][j]/8.0));
            } else if(q.now.owner==1) p.nearestFriend=min(p.nearestFriend,dista[i][j]);
        }
        if(p.now.owner!=1) {p.available=0;continue;}
        int reserve=economicReserve(p);
        if(H<14) reserve=int(reserve*(H/14.0));
        reserve=max(reserve,int(min(.60*p.cap, .74*p.pressure)));
        if(p.hostileEvent && !p.lostAt) {
            int lo=0,hi=p.now.units;
            while(lo<hi) {
                int mid=(lo+hi)/2;
                State st{1,mid};
                bool safe=true;
                for(int h=1;h<=min(H,p.hostileEvent);++h) {
                    st=tick(i,st,h);
                    if(st.owner!=1) {safe=false;break;}
                }
                if(safe) hi=mid; else lo=mid+1;
            }
            reserve=max(reserve,lo);
        }
        if(p.lostAt) reserve=p.now.units;
        p.available=max(0,p.now.units-reserve);
    }
}
void issue(Order o) {
    auto &p=nodes[o.src];
    const auto &path=paths[o.src][o.dst][o.path];
    o.number=min(o.number,p.now.units);
    if(o.number<=0 || p.now.owner!=1) return;
    p.now.units-=o.number;
    p.available=max(0,p.available-o.number);
    nodes[o.dst].arrivals[path.eta][1]+=path.arrives(o.number);
    nodes[o.dst].lastEvent=max(nodes[o.dst].lastEvent,path.eta);
    orders.push_back(o);
    project(o.src);
}
double enemyWeight(int owner) {
    if (owner<2 || aliveEnemies<2) return 1.;
    double big=1;
    for(int q=2;q<=players;++q) big=max(big,production[q]);
    return .8+.35*production[owner]/big;
}
Plan choose(int dst) {
    const Node &p=nodes[dst];
    Plan best;
    best.target=dst;
    if(p.targeted) return best;
    // Reinforce by the first projected loss, or attack after the battle.
    int first=1, last=H;
    bool defense=false;
    if(p.future[H].owner==1 && !p.lostAt) return best;
    if(p.lostAt && p.future[H].owner==1 && p.future[H].units>0) return best;
    if(p.lostAt) {defense=true; last=p.lostAt;}
    array<bool,horizon+1> candidate{};
    vector<int> sources;
    for(int i:neighborhood[dst]) if(nodes[i].available>0) {
        sources.push_back(i);
        for(const auto &r:paths[i][dst]) if(r.eta<=H && r.arrives(nodes[i].available)>0) candidate[r.eta]=true;
    }
    if(sources.empty()) return best;
    if(defense) candidate[last]=true;
    for(int t=first;t<=H;++t) if(candidate[t]) {
        bool saving=defense && t<=last;
        int by=saving?last:t;
        if(saving && t!=last) continue;
        int owner=p.future[by].owner;
        if(owner==1) continue;
        int since=1;
        // Let large incoming fleets fight each other before hitting the survivor.
        for(int h=by;h>1;--h) if(p.future[h-1].owner!=p.future[h-2].owner) {since=h;break;}
        if(saving) since=1;
        int required=p.future[by].units+1;
        if(!saving && p.future[t-1].owner!=owner) {
            // At a simultaneous battle our own force must exceed the largest side.
            const auto prev=p.future[t-1];
            required=max(prev.units+(prev.owner?grow(dst,prev.units):0)+p.arrivals[t][prev.owner],
                         p.arrivals[t][owner])+1-p.arrivals[t][1];
        }
        int nextEnemy=0;
        for(int h=by+1;h<=min(H,by+9);++h)
            for(int q=2;q<=players;++q) nextEnemy=max(nextEnemy,p.arrivals[h][q]-(h-by));
        int base=max(1,required);
        int minimum=base+max(0,nextEnemy);
        int extra=owner==0 ? max(0,p.g*2-3) : 2+p.g*2;
        if(!saving && H>18 && logistic && p.g>=3)
            extra+=int(p.cap*(owner==0?.18:.14));
        if(saving) extra=2;
        if(H<=12) extra=0;
        double reply=response(p,t);
        double after=response(p,t+5);
        double friendly=p.response[min(H,t+5)][1];
        double riskArmy=(saving?.16:owner==0?.22:.65)*reply;
        if(owner==0 && p.nearestEnemy<12) riskArmy+=.24*after;
        if(owner>1 && p.future[0].owner==0) riskArmy*=.75;
        minimum+=int(riskArmy);
        if(H>10) extra+=int((owner==0?.17:.35)*after+.12*max(0.,after-friendly));
        if(owner && !saving) extra+=int(.12*p.cap);
        vector<Supply> pool;
        int total=0;
        for(int src:sources) {
            const auto &routes=paths[src][dst];
            int idx=-1;
            for(int v=0;v<(int)routes.size();++v) {
                auto &r=routes[v];
                if(r.eta<=by && r.eta>=since && r.keep>0 && (idx==-1 || r.keep>routes[idx].keep)) idx=v;
            }
            if(idx<0) continue;
            const auto &r=routes[idx];
            int landed=r.arrives(nodes[src].available);
            if(landed<1) continue;
            // Sending over-capacity garrisons costs less future production.
            double rich=nodes[src].now.units/double(max(1,nodes[src].cap));
            double qual=r.keep*(1+.23*min(2.,rich))/(1+.013*(by-r.eta));
            pool.push_back({src,idx,landed,qual});
            total+=landed;
        }
        if(total<minimum) continue;
        sort(pool.begin(),pool.end(),[](const Supply &a,const Supply &b){return a.quality>b.quality;});
        int goal=min(total,minimum+extra);
        int left=goal;
        double cost=0;
        vector<Order> send;
        for(const auto &s:pool) {
            int take=min(left,s.landed);
            const Path &r=paths[s.src][dst][s.path];
            int sent=r.required(take);
            send.push_back({s.src,dst,sent,s.path});
            double rich=nodes[s.src].now.units/double(max(1,nodes[s.src].cap));
            const Node &source=nodes[s.src];
            double growthCost=source.shortfall[min(source.cap,source.now.units-sent)]
                              -source.shortfall[min(source.cap,source.now.units)];
            cost+=(sent-.56*take+growthCost)/(1+.32*min(3.,rich));
            left-=take;
            if(!left) break;
        }
        // Validate the wave against simultaneous multi-party battles and growth.
        State st=p.now;
        array<int,horizon+1> reinforcement{};
        for(const auto &o:send) {
            const auto &r=paths[o.src][dst][o.path];
            reinforcement[r.eta]+=r.arrives(o.number);
        }
        int claimed=0;
        for(int h=1;h<=min(H,by+9);++h) {
            nodes[dst].arrivals[h][1]+=reinforcement[h];
            int old=nodes[dst].lastEvent;
            if(reinforcement[h]) nodes[dst].lastEvent=max(old,h);
            st=tick(dst,st,h);
            nodes[dst].lastEvent=old;
            nodes[dst].arrivals[h][1]-=reinforcement[h];
            if(st.owner==1) { if(!claimed) claimed=h; } else claimed=0;
        }
        if(!claimed) continue;
        double value=(p.g+.45)*(owner==0 ? 1.15 : 1.60*enemyWeight(owner));
        if(saving) value*=1.75;
        if(owner && p.now.owner==0) value*=1.38;
        double relative=p.nearestEnemy-p.nearestFriend;
        if(owner==0) value*=clamp(1.+relative*.029,.40,1.45);
        if(owner && p.now.owner==owner && H>20) value*=.92;
        if(owner==0 && H>20) {
            // Overall launch cost includes the neutral defenders consumed.
            cost+=.35*p.future[by].units;
            value*=1.18;
        }
        double risk=reply/(18.+goal);
        double score=value/((9+cost)*pow(1+.062*claimed,1.38)*(1+(saving?.06:owner==0?.18:.30)*risk));
        if(owner>1 && !saving && score<((power[1]>2.0*power[owner] && production[1]>2.0*production[owner])?.004:aliveEnemies>1?.055:.015) && H>18) continue;
        if(score>best.score) {best.score=score; best.orders=std::move(send);}
    }
    return best;
}
struct TimedSupply {
    int src, path, wait, sentMax, landMax, growth;
    double quality;
};
Plan timedAttack(int dst, Plan best) {
    const Node &p=nodes[dst];
    if(p.targeted || (p.future[H].owner==1 && !p.lostAt)) return best;
    vector<int> sources;
    for(int i:neighborhood[dst]) if(nodes[i].now.owner==1 && !nodes[i].lostAt) sources.push_back(i);
    if(sources.empty()) return best;
    vector<TimedSupply> pool;
    pool.reserve(sources.size());
    for(int t=1;t<=min(H,36);++t) {
        bool saving=p.lostAt==t;
        State before=p.future[t-1];
        if(p.future[t].owner==1) continue;
        auto force=p.arrivals[t];
        force[before.owner]+=before.units+(before.owner?grow(dst,before.units):0);
        int base=force[0];
        for(int q=2;q<=players;++q) base=max(base,force[q]);
        base+=1-force[1];
        int owner=p.future[t].owner;
        int revenge=0;
        for(int h=t+1;h<=min(H,t+9);++h) {
            for(int q=2;q<=players;++q) revenge=max(revenge,p.arrivals[h][q]-(h-t));
        }
        double reply=response(p,t), after=response(p,t+5);
        double reaction=(saving?.10:owner==0?.22:.63)*reply;
        if(owner==0 && p.nearestEnemy<12) reaction+=.24*after;
        if(p.now.owner==0 && owner>1) reaction*=.75;
        int need=max(1,base+revenge+int(reaction));
        int desired=need+(saving?2:owner==0?2:5)+int((saving?.12:owner==0?.17:.35)*after);
        if(!saving && t+8<H) desired+=p.g*(p.g>2?6:1);
        pool.clear();
        int total=0;
        for(int i:sources) {
            const Node &source=nodes[i];
            TimedSupply leg{};
            for(int v=0;v<(int)paths[i][dst].size();++v) {
                const auto &r=paths[i][dst][v];
                int wait=t-r.eta;
                if(wait<0 || wait>(p.lastEvent||H<20?14:6) || r.keep<.08) continue;
                int growth=wait?source.future[wait].units-source.now.units:0;
                int avail=min(source.future[wait].units,source.available+growth);
                if(avail<=0) continue;
                int landed=r.arrives(avail);
                if(landed<=0) continue;
                double rich=source.future[wait].units/double(max(1,source.cap));
                double quality=r.keep*(1+.24*min(2.,rich))/(1+.026*wait);
                if(quality>leg.quality)
                    leg={i,v,wait,avail,landed,growth,quality};
            }
            if(leg.quality>0) {pool.push_back(leg);total+=leg.landMax;}
        }
        if(total<need) continue;
        sort(pool.begin(),pool.end(),[](const auto &a,const auto &b){return a.quality>b.quality;});
        int goal=min(total,desired), left=goal, maxWait=0;
        double cost=0, delay=0;
        vector<Order> manifest;
        for(auto &leg:pool) {
            const Path &r=paths[leg.src][dst][leg.path];
            int take=min(left,leg.landMax), sent=r.required(take);
            int hold=clamp(sent-leg.growth,0,nodes[leg.src].available);
            manifest.push_back({leg.src,dst,sent,leg.path,leg.wait,hold});
            maxWait=max(maxWait,leg.wait);
            const Node &source=nodes[leg.src];
            int stock=source.future[leg.wait].units;
            double growthCost=source.shortfall[min(source.cap,stock-sent)]-source.shortfall[min(source.cap,stock)];
            cost+=(sent-.56*take+growthCost)/(1+.32*min(3.,stock/double(max(1,source.cap))));
            delay+=take*leg.wait;
            left-=take;
            if(!left) break;
        }
        if(!maxWait) continue;
        double value=(p.g+.45)*(owner==0?1.15:1.60*enemyWeight(owner));
        if(saving) value*=1.75;
        if(owner && p.now.owner==0) value*=1.38;
        if(owner==0) {
            value*=clamp(1.+(p.nearestEnemy-p.nearestFriend)*.029,.40,1.45);
            if(H>20) {cost+=.35*p.future[t].units;value*=1.18;}
        }
        if(owner && p.now.owner==owner && H>20) value*=.92;
        double score=value/((9+cost)*pow(1+.062*t,1.38)*(1+(saving?.06:owner==0?.18:.30)*reply/(18.+goal)));
        score/=(1.05+.035*delay/goal);
        if(t==H && H<=20) score*=1.6;
        if(owner>1 && !saving && score<((power[1]>2.0*power[owner] && production[1]>2.0*production[owner])?.004:aliveEnemies>1?.055:.015) && H>18) continue;
        if(score>best.score) {best.score=score; best.orders=std::move(manifest);}
    }
    return best;
}
// Put surplus population where it buys the most additional production.
void develop() {
    struct Grant { Order order; double gain; };
    vector<Grant> grants;
    for(int j=0;j<n;++j) {
        const Node &dst=nodes[j];
        if(!logistic || dst.g<3 || dst.future[min(H,15)].owner!=1 || dst.lostAt) continue;
        Grant best{{},1.8};
        for(int i=0;i<n;++i) if(i!=j && nodes[i].available>=4) {
            const Node &src=nodes[i];
            for(int v=0;v<int(paths[i][j].size());++v) {
                const Path &r=paths[i][j][v];
                if(r.eta>min(H,13) || r.keep<.45) continue;
                const State site=dst.future[r.eta];
                if(site.owner!=1 || site.units>=dst.cap*.3) continue;
                for(double fraction:{.15,.25,.38}) {
                    int want=int(dst.cap*fraction)-site.units;
                    if(want<=0) continue;
                    int sent=min(src.available,r.required(want)),land=r.arrives(sent);
                    if(land<3) continue;
                    double gain=dst.shortfall[site.units]-dst.shortfall[min(dst.cap,site.units+land)];
                    double loss=src.shortfall[min(src.cap,src.now.units-sent)]-src.shortfall[min(src.cap,src.now.units)];
                    double backward=clamp((dst.nearestEnemy-src.nearestEnemy)*.022,0.,.50);
                    gain=gain/(1+.04*r.eta)-loss-(sent-land)-(.15+backward)*sent;
                    if(gain>best.gain) best={{i,j,sent,v},gain};
                }
            }
        }
        if(best.gain>1.8) grants.push_back(best);
    }
    sort(grants.begin(),grants.end(),[](auto &a,auto &b){return a.gain>b.gain;});
    for(const auto &grant:grants) {
        auto o=grant.order;
        if(nodes[o.src].available>=o.number) {issue(o);project(o.dst);}
    }
}
void logistics() {
    vector<double> front(n,1000.), importance(n), goal(n);
    vector<bool> friendly(n);
    const int preview=min(H,14);
    for(int i=0;i<n;++i) {
        auto &p=nodes[i];
        friendly[i]=p.future[preview].owner==1 || p.now.owner==1;
        if(!friendly[i]) continue;
        for(int j=0;j<n;++j) if(i!=j && nodes[j].future[preview].owner!=1) {
            auto &q=nodes[j];
            double d=dista[i][j]+(q.future[preview].owner==0?4:0)-min(3.,q.g*.40);
            front[i]=min(front[i],d);
            importance[i]+=(q.g+.8)*exp(-d*.12);
        }
        front[i]-=min(4.,log1p(importance[i]));
        double threat=response(p,min(H,12));
        goal[i]=.48*p.cap+min(.85*p.cap+12.,.35*threat);
    }
    for(int i=0;i<n;++i) {
        Node &p=nodes[i];
        if(p.now.owner!=1 || p.available<3) continue;
        int surplus=min(p.available,max(0,p.now.units-p.cap/2));
        if(surplus<2) continue;
        int dst=-1,speed=0,amount=0;
        double best=0;
        for(int j=0;j<n;++j) if(i!=j && friendly[j]) {
            auto &dest=nodes[j];
            double advance=front[i]-front[j];
            for(int v=0;v<int(paths[i][j].size());++v) {
                const Path &r=paths[i][j][v];
                if(r.eta>H || r.keep<.18 || dest.future[r.eta].owner!=1) continue;
                int pop=dest.future[r.eta].units;
                double shortage=clamp((goal[j]-pop)/max(10.,goal[j]),0.,1.);
                double load=max(0.,(pop-goal[j])/max(15.,goal[j]));
                double seed=dest.g>2?clamp((dest.cap*.34-pop)/max(1.,dest.cap*.34),0.,1.):0.;
                double benefit=advance+shortage*3.+seed*5.-1.;
                int count=surplus;
                if(advance<1.5) {
                    if(p.now.units<goal[i]+5 || shortage<.30 || front[j]>front[i]+4) continue;
                    count=min({count,int(p.now.units-goal[i]),r.required(max(1,int(goal[j]-pop)))});
                }
                if(count<r.batch || r.arrives(count)<1) continue;
                double score=benefit*pow(r.keep,2.5)/((3+r.eta)*(1+.3*load));
                if(score>best) {best=score;dst=j;speed=v;amount=count;}
            }
        }
        if(dst>=0) {issue({i,dst,amount,speed});project(dst);}
    }
}
constexpr int openSlots=15, openTurns=32;
struct OpeningState {
    array<int,openSlots> ready{}, count{}, captured{};
    array<Order,openSlots> initial{};
    int initialCount=0, mask=1, lastTurn=0;
    double score=0;
};
struct Colony {
    int id;
    double scale, territory;
    vector<array<int,openTurns+1>> mature;
    int stock(int units,int turns) const {
        return units<int(mature.size()) ? mature[units][turns] : units;
    }
    double value(int arrived,int ready,int units) const {
        int final=stock(units,openTurns-ready);
        return scale*(final+territory*(1+.023*(openTurns-arrived)));
    }
};
vector<Order> book;
int openingGuard(int home) {
    int reserve=0;
    for(int j=0;j<n;++j) if(nodes[j].now.owner>1 && dista[home][j]<=18) {
        for(const Path &r:paths[j][home]) if(r.eta<=9) {
            int attack=r.arrives(int(.82*nodes[j].now.units));
            int lo=0,hi=attack;
            while(lo<hi) {
                int mid=(lo+hi)/2,u=mid;
                for(int h=0;h<r.eta;++h) u+=grow(home,u);
                if(u>=attack) hi=mid;else lo=mid+1;
            }
            reserve=max(reserve,lo);
        }
    }
    return reserve;
}
vector<Order> opening() {
    int home=-1;
    for(int i=0;i<n;++i) if(nodes[i].now.owner==1) home=i;
    if(home<0 || !logistic || turnLimit<openTurns) return {};
    int reserve=openingGuard(home);
    vector<pair<double,int>> rank;
    for(int j=0;j<n;++j) if(!nodes[j].now.owner && nodes[j].g>0) {
        double d=dista[home][j], opp=nodes[j].nearestEnemy;
        if(d>opp+11 || d>44) continue;
        double worth=(nodes[j].g+.4)*clamp(1+(opp-d)*.035,.35,1.6)
                      /((12+nodes[j].now.units)*(1+d*.08));
        rank.emplace_back(-worth,j);
    }
    sort(rank.begin(),rank.end());
    if(rank.empty()) return {};
    vector<int> ids{home};
    for(auto entry:rank) if(int(ids.size())<openSlots) ids.push_back(entry.second);
    int m=ids.size();
    vector<Colony> col(m);
    for(int i=0;i<m;++i) {
        Colony &c=col[i]; c.id=ids[i];
        const Node &p=nodes[c.id];
        double delta=p.nearestEnemy-dista[home][c.id];
        c.scale=i==0?1.:clamp(.90+.026*delta,.32,1.05);
        c.territory=(9*p.g+4)*(i>0 && abs(delta)<6 ? 1.25 : 1.);
        c.mature.resize(p.cap+1);
        for(int u=0;u<=p.cap;++u) {
            c.mature[u][0]=u;
            for(int t=1;t<=openTurns;++t) {
                int prev=c.mature[u][t-1];
                c.mature[u][t]=prev+grow(c.id,prev);
            }
        }
    }
    OpeningState root;
    root.count[0]=nodes[home].now.units;
    root.score=col[0].value(0,0,root.count[0]);
    vector<OpeningState> beam{root};
    OpeningState best=root;
    // At each depth add one capture. State holds each colony's last dispatch,
    // so buying a planet with troops generated by an earlier colony is legal.
    for(int depth=1;depth<m && !beam.empty();++depth) {
        vector<OpeningState> next;
        for(const auto &state:beam) {
            vector<OpeningState> local;
            double cutoff=-1e20;
            for(int i=0;i<m;++i) if(state.mask&(1<<i)) {
                const Colony &src=col[i]; int a=src.id;
                double before=src.value(state.captured[i],state.ready[i],state.count[i]);
                for(int j=1;j<m;++j) if(!(state.mask&(1<<j))) {
                    const Colony &dst=col[j]; int b=dst.id;
                    for(int v=0;v<int(paths[a][b].size());++v) {
                        const Path &r=paths[a][b][v];
                        if(r.keep<.23 || r.eta>openTurns) continue;
                        int room=openTurns-r.eta-state.ready[i];
                        if(room<0) continue;
                        for(int mode=0;mode<(nodes[b].g>=3?3:1);++mode) {
                            int seed=mode==0?1:int(nodes[b].cap*(mode==1?.14:.32));
                            int need=r.required(nodes[b].now.units+seed);
                            for(int policy=0;policy<2;++policy) {
                                int leave=nodes[a].g<3?0:int(nodes[a].cap*(policy?.29:.07));
                                if(policy && !leave) continue;
                                if(src.stock(state.count[i],room)<need+leave) continue;
                                int lo=max(0,state.lastTurn-state.ready[i]), hi=room;
                                if(lo>hi) continue;
                                while(lo<hi) {
                                    int mid=(lo+hi)/2;
                                    if(src.stock(state.count[i],mid)>=need+leave) hi=mid;
                                    else lo=mid+1;
                                }
                                int wait=lo, t=state.ready[i]+wait, arr=t+r.eta;
                                int pop=src.stock(state.count[i],wait)-need;
                                if(i==0 && t==0 && pop<reserve) continue;
                                int garrison=r.arrives(need)-nodes[b].now.units;
                                double gain=src.value(state.captured[i],t,pop)-before
                                    +dst.value(arr,arr,garrison);
                                double score=state.score+gain;
                                if(score<=cutoff) continue;
                                OpeningState child=state;
                                child.mask|=1<<j; child.ready[i]=t; child.count[i]=pop;
                                child.captured[j]=child.ready[j]=arr; child.count[j]=garrison;
                                child.lastTurn=t; child.score=score;
                                child.initial[child.initialCount++]={a,b,need,v,t};
                                local.push_back(child);
                                if(local.size()>=24) {
                                    nth_element(local.begin(),local.begin()+10,local.end(),
                                        [](auto &x,auto &y){return x.score>y.score;});
                                    cutoff=local[10].score; local.resize(10);
                                }
                            }
                        }
                    }
                }
            }
            next.insert(next.end(),local.begin(),local.end());
        }
        sort(next.begin(),next.end(),[](auto &a,auto &b){return a.score>b.score;});
        beam.clear();
        for(auto &x:next) {
            bool dup=false;
            for(auto &other:beam) if(x.mask==other.mask && abs(x.score-other.score)<.5 && x.lastTurn==other.lastTurn) {dup=true;break;}
            if(dup) continue;
            if(x.score>best.score) best=x;
            beam.push_back(x);
            if(beam.size()==32) break;
        }
    }
    book.assign(best.initial.begin(),best.initial.begin()+best.initialCount);
    vector<Order> out;
    for(auto o:book) if(!o.wait) out.push_back(o);
    return out;
}
// A short counterfactual tests whether a visible raid is likely to be reinforced
// or to expose a more valuable source. All sides use the same cheap reply policy.
struct TrialPlanet {
    State live;
    array<array<int,sides>,horizon+1> arrivals;
    array<State,17> projected;
};
struct Trial {
    vector<TrialPlanet> board;
    int end=min(24,H);
    State advance(int j,State s,int h) const {
        if(s.owner) s.units+=grow(j,s.units);
        const auto &arr=board[j].arrivals[h];
        int most=s.units+arr[s.owner],second=0,who=s.owner;
        for(int q=0;q<=players;++q) if(q!=s.owner && arr[q]) {
            if(arr[q]>most) {second=most;most=arr[q];who=q;}
            else second=max(second,arr[q]);
        }
        return {who,most-second};
    }
    void launch(int q,int i,int j,int v,int sent,int h) {
        const auto &r=paths[i][j][v];
        board[i].live.units-=sent;
        board[j].arrivals[h+r.eta][q]+=r.arrives(sent);
    }
    void respond(int h,bool opponentOnly=false) {
        int span=min(16,H-h);
        if(span<=0) return;
        vector<int> avail(n),loss(n);
        for(int j=0;j<n;++j) {
            auto &p=board[j];
            p.projected[0]=p.live;
            for(int off=1;off<=span;++off) {
                p.projected[off]=advance(j,p.projected[off-1],h+off);
                if(!loss[j] && p.projected[off].owner!=p.projected[0].owner) loss[j]=off;
            }
            if(p.live.owner && (!opponentOnly || p.live.owner!=1) && !loss[j]) avail[j]=max(0,p.live.units-int(.24*nodes[j].cap));
        }
        // Accumulate feasible reinforcements from several planets.
        for(int j=0;j<n;++j) if(loss[j] && board[j].live.owner) {
            int q=board[j].live.owner, by=loss[j];
            int need=board[j].projected[by].units+2;
            vector<Supply> pool;
            int total=0;
            for(int i=0;i<n;++i) if(i!=j && avail[i]>0 && board[i].live.owner==q) {
                int v=-1;
                for(int k=0;k<int(paths[i][j].size());++k) {
                    auto &r=paths[i][j][k];
                    if(r.eta<=by && r.keep>0 && (v<0 || r.keep>paths[i][j][v].keep)) v=k;
                }
                if(v<0) continue;
                const auto &r=paths[i][j][v]; int landed=r.arrives(avail[i]);
                if(!landed) continue;
                pool.push_back({i,v,landed,r.keep});total+=landed;
            }
            if(total<need) continue;
            sort(pool.begin(),pool.end(),[](auto &a,auto &b){return a.quality>b.quality;});
            int left=min(total,need+nodes[j].g*2);
            for(auto &s:pool) {
                int take=min(left,s.landed);
                int sent=paths[s.src][j][s.path].required(take);
                launch(q,s.src,j,s.path,sent,h);
                avail[s.src]-=sent;left-=take;
                if(!left) break;
            }
        }
        struct Option {Order o; double priority; int owner;};
        vector<Option> opts;
        for(int i=0;i<n;++i) if(avail[i]>=4) {
            int q=board[i].live.owner;
            for(int j=0;j<n;++j) if(i!=j && board[j].projected[span].owner!=q) {
                Option best{{},0,q};
                for(int v=0;v<int(paths[i][j].size());++v) {
                    auto &r=paths[i][j][v];
                    if(r.eta>span || r.keep<.24) continue;
                    auto st=board[j].projected[r.eta];
                    if(st.owner==q || (loss[j]==r.eta && board[j].live.owner==0)) continue;
                    int need=st.units+1;
                    int maxLand=r.arrives(avail[i]);
                    if(maxLand<need) continue;
                    int sent=r.required(min(maxLand,need+2+nodes[j].g*2));
                    double score=(nodes[j].g+.5)*(st.owner?1.55:1.)/((sent+6.)*(1+.08*r.eta));
                    if(score>best.priority) best={{i,j,sent,v},score,q};
                }
                if(best.priority) opts.push_back(best);
            }
        }
        sort(opts.begin(),opts.end(),[](auto &a,auto &b){return a.priority>b.priority;});
        vector<int> claimed(n);
        for(auto &b:opts) {
            auto o=b.o;
            if((claimed[o.dst]&(1<<b.owner)) || avail[o.src]<o.number) continue;
            claimed[o.dst]|=1<<b.owner;
            launch(b.owner,o.src,o.dst,o.path,o.number,h);
            avail[o.src]-=o.number;
        }
    }
    double value(int h) const {
        array<double,sides> money{};
        for(int j=0;j<n;++j) {
            auto s=board[j].live;
            if(s.owner) {
                double area=(H<25?32.:15.)*(nodes[j].g+.25);
                money[s.owner]+=area+s.units+.9*grow(j,s.units);
            }
            for(int a=h+1;a<=min(H,h+28);++a) for(int q=1;q<=players;++q)
                money[q]+=.78*board[j].arrivals[a][q];
        }
        if(h==H) {
            array<int,sides> area{};
            array<bool,sides> survives{};
            for(int i=0;i<n;++i) {
                int owner=board[i].live.owner;
                area[owner]+=nodes[i].g;
                survives[owner]=true;
                for(int t=h+1;t<=horizon;++t)
                    for(int q=1;q<=players;++q) if(board[i].arrivals[t][q]) survives[q]=true;
            }
            double standing=0;
            for(int q=2;q<=players;++q) {
                int diff=area[1]-area[q];
                standing+=200*tanh(diff*.13)+(diff>0?35:diff<0?-35:0);
                if(!survives[q] && survives[1]) standing+=70;
                if(!survives[1] && survives[q]) standing-=70;
            }
            return standing/max(1,players-1)+.015*money[1];
        }
        double largest=0,total=0;
        for(int q=2;q<=players;++q) {largest=max(largest,money[q]);total+=money[q];}
        return money[1]-.60*largest-.40*total/max(1,aliveEnemies);
    }
    double evaluate(const vector<Order> &moves) {
        if(H<=20) respond(0,true);
        for(auto &o:moves) launch(1,o.src,o.dst,o.path,o.number,0);
        double score=0;
        for(int h=1;h<=end;++h) {
            for(int j=0;j<n;++j) board[j].live=advance(j,board[j].live,h);
            if(h%4==1 && h+1<end) respond(h);
            if(h==end) score+=(end==H?.98:.70)*value(h);
            if(h==end/2) score+=(end==H?.02:.30)*value(h);
        }
        return score;
    }
};
struct FinalLeg {
    int src, path, available, wait;
    double quality;
};
struct FinalMission {
    int dst=-1;
    double score=0;
    vector<Order> manifest;
};
void finishGame() {
    vector<vector<int>> freeAt(n,vector<int>(H));
    vector<int> locked(n);
    for(int i=0;i<n;++i) {
        const Node &p=nodes[i];
        for(int wait=0;wait<H;++wait) {
            const State st=p.future[wait];
            if(st.owner!=1) continue;
            int lo=0,hi=st.units;
            // Find how many ships are committed to fending off visible waves.
            if(p.hostileEvent>wait && p.future[H].owner==1) {
                while(lo<hi) {
                    int mid=(lo+hi)/2;
                    State test{1,mid};
                    for(int h=wait+1;h<=min(H,p.hostileEvent);++h) test=tick(i,test,h);
                    if(test.owner==1) hi=mid; else lo=mid+1;
                }
            }
            double threat=response(p,H+1);
            double reserve=lo+min(1.0*p.cap,.55*threat);
            if(wait==0 && p.nearestEnemy>H*speeds.back()) reserve=lo;
            if(st.owner==1 && p.future[H].owner!=1) reserve=0;
            freeAt[i][wait]=max(0,st.units-int(reserve));
        }
    }
    vector<bool> used(n);
    vector<vector<Order>> assigned(n);
    vector<int> finalNeed(n);
    for(int j=0;j<n;++j) {
        Node &p=nodes[j];
        State before=p.future[H-1];
        auto forces=p.arrivals[H];
        forces[before.owner]+=before.units+(before.owner?grow(j,before.units):0);
        int opposing=forces[0];
        for(int q=2;q<=players;++q) opposing=max(opposing,forces[q]);
        finalNeed[j]=opposing+(before.owner!=1)-forces[1];
    }
    auto route=[&](int i,int j) {
        FinalLeg best{i,-1,0,0,0.};
        for(int v=0;v<int(paths[i][j].size());++v) {
            const Path &r=paths[i][j][v];
            int wait=H-r.eta;
            if(wait<0 || r.keep<=0) continue;
            int avail=max(0,freeAt[i][wait]-locked[i]);
            if(r.arrives(avail)<=0) continue;
            // Large distant waves give away the target while a short flight can surprise.
            double qual=r.keep/(1+.031*r.eta);
            double eff=qual*sqrt(double(avail));
            if(best.path<0 || eff>best.quality*sqrt(double(best.available))) best={i,v,avail,wait,qual};
        }
        return best;
    };
    for(int pass=0;pass<n;++pass) {
        FinalMission best;
        for(int j=0;j<n;++j) if(!used[j] && finalNeed[j]>0) {
            const Node &p=nodes[j];
            vector<FinalLeg> supply;
            int total=0;
            for(int i=0;i<n;++i) if(i!=j) {
                FinalLeg leg=route(i,j);
                if(leg.path>=0) {
                    supply.push_back(leg);
                    total+=paths[i][j][leg.path].arrives(leg.available);
                }
            }
            if(total<finalNeed[j]) continue;
            sort(supply.begin(),supply.end(),[](const FinalLeg&a,const FinalLeg&b){return a.quality>b.quality;});
            double reinforcements=response(p,H);
            int desired=finalNeed[j]+int(.65*reinforcements)+3;
            int left=min(total,desired);
            double cost=0;
            vector<Order> send;
            for(auto &leg:supply) {
                auto &r=paths[leg.src][j][leg.path];
                int count=min(left,r.arrives(leg.available));
                send.push_back({leg.src,j,r.required(count),leg.path});
                cost+=count/leg.quality;
                left-=count;
                if(!left) break;
            }
            double value=(.15+p.g)*(p.future[H].owner>1?1.35:1.);
            if(p.now.owner==1) value*=1.12;
            if(p.arrivals[H][1]>0) value*=1.12;
            double score=value/(8+cost)*min(1.,total/double(desired));
            if(score>best.score) best={j,score,std::move(send)};
        }
        if(best.dst<0) break;
        used[best.dst]=true;
        assigned[best.dst]=std::move(best.manifest);
        for(const auto &o:assigned[best.dst]) locked[o.src]+=o.number;
    }
    // Use spare capacity on feasible attacks, protecting against last-minute replies.
    for(int j=0;j<n;++j) if(used[j]) {
        for(int i=0;i<n;++i) if(i!=j) {
            auto leg=route(i,j);
            if(leg.path<0 || leg.wait!=0 || leg.available<=0 || nodes[i].nearestEnemy<=H*speeds.back()) continue;
            assigned[j].push_back({i,j,leg.available,leg.path});
            locked[i]+=leg.available;
        }
    }
    for(int j=0;j<n;++j) for(auto &o:assigned[j])
        if(paths[o.src][j][o.path].eta==H && nodes[o.src].now.owner==1) issue(o);
}
void reviewOrders(const vector<Order> &lastStrike,bool hasFinal) {
    if(turn<=12 || n>60 || (orders.empty() && !hasFinal)) return;
    Trial start;
    start.board.resize(n);
    for(int i=0;i<n;++i) {
        start.board[i].live=nodes[i].now;
        start.board[i].arrivals=nodes[i].arrivals;
    }
    for(auto &o:orders) {
        const auto &r=paths[o.src][o.dst][o.path];
        start.board[o.src].live.units+=o.number;
        start.board[o.dst].arrivals[r.eta][1]-=r.arrives(o.number);
    }
    vector<bool> raid(n);
    int ships=0;
    for(auto &o:orders) {
        bool hostile=start.board[o.dst].live.owner>1;
        if(!hostile && start.board[o.dst].live.owner==0)
            hostile=nodes[o.dst].nearestEnemy+2<nodes[o.dst].nearestFriend;
        if(hostile) {raid[o.dst]=true;ships+=o.number;}
    }
    if(ships<8 && !hasFinal) return;
    vector<Order> baseline=orders;
    Trial sim=start;
    double best=sim.evaluate(orders);
    if(hasFinal) {
        sim=start;
        double score=sim.evaluate(lastStrike)-1.;
        if(score>best) {best=score;orders=lastStrike;}
    }
    for(int style=0;style<3 && ships>=8;++style) {
        vector<Order> alt;
        vector<int> spare(n);
        for(int i=0;i<n;++i) spare[i]=nodes[i].available;
        for(auto o:baseline) {
            if(raid[o.dst]) {
                if(style==0) continue;
                if(style==1) o.number=max(1,int(.70*o.number));
                if(style==2) {
                    int add=min(spare[o.src],o.number/2+6);
                    o.number+=add;spare[o.src]-=add;
                }
            }
            alt.push_back(o);
        }
        sim=start;
        double score=sim.evaluate(alt)-2.-.04*ships;
        if(score>best) {best=score;orders=std::move(alt);}
    }
}
void lastFoothold() {
    bool endangered=false;
    for(auto &p:nodes) {
        if(p.future[H].owner==1) return;
        if(p.now.owner==1 && p.lostAt && p.lostAt<=2) endangered=true;
    }
    if(!endangered) return;
    Order best{};
    double highest=0;
    for(int i=0;i<n;++i) {
        auto &p=nodes[i];
        if(p.now.owner!=1 || p.now.units<2 || !p.lostAt || p.lostAt>2) continue;
        for(int j=0;j<n;++j) if(i!=j) {
            for(int v=0;v<int(paths[i][j].size());++v) {
                const Path &r=paths[i][j][v];
                int landed=r.arrives(p.now.units);
                if(landed<1 || r.eta>horizon) continue;
                State site=nodes[j].future[min(H,r.eta)];
                int sent=r.required(1);
                double score=min(r.eta,H)*.1;
                if(r.eta<=H && site.owner!=1 && landed>site.units+1) {
                    sent=p.now.units;
                    score+=15+nodes[j].g+.06*(landed-site.units)-.07*r.eta;
                }
                if(score>highest) {highest=score; best={i,j,sent,v};}
            }
        }
    }
    if(highest>0) issue(best);
}
void play() {
    orders.clear(); prepare();
    if(turn==1) {
        for(int i=0;i<n;++i) if(nodes[i].now.owner==1)
            nodes[i].available=min(nodes[i].available,max(0,nodes[i].now.units-openingGuard(i)));
        auto moves=opening();
        for(const auto &o:moves) {issue(o); project(o.dst);}
        if(!moves.empty()) for(auto &p:nodes) p.available=0;
    }
    if(turn>1 && turn<=24) {
        for(auto &o:book) {
            int wait=o.wait+1-turn;
            if(wait<0 || wait>4) continue;
            Node &src=nodes[o.src], &dst=nodes[o.dst];
            if(src.now.owner!=1 || src.hostileEvent || dst.now.owner!=0 || dst.lastEvent) continue;
            const auto &r=paths[o.src][o.dst][o.path];
            if(response(dst,r.eta+1)>o.number*.75+8) continue;
            if(wait==0 && src.now.units>=o.number) {
                issue(o); project(o.dst);
                dst.targeted=true;
            } else if(wait>0 && src.future[wait].units>=o.number) {
                src.available=max(0,src.available-max(0,o.number-(src.future[wait].units-src.now.units)));
                dst.targeted=true;
            }
        }
    }
    bool hasFinal=turn>12 && H<=20 && n<=52;
    vector<Order> lastStrike;
    if(hasFinal) {
        auto snapshot=nodes;
        auto issued=orders;
        finishGame();
        lastStrike=std::move(orders);
        orders=std::move(issued);
        nodes=std::move(snapshot);
    }
    vector<Plan> list;
    for(int j=0;j<n;++j) {
        Plan p=timedAttack(j,choose(j));
        if(p.score>0) list.push_back(std::move(p));
    }
    while(!list.empty()) {
        auto at=max_element(list.begin(),list.end(),[](const Plan &a,const Plan &b){return a.score<b.score;});
        bool ok=true;
        for(const auto &o:at->orders) if((o.wait?o.hold:o.number)>nodes[o.src].available) ok=false;
        if(!ok) {
            *at=timedAttack(at->target,choose(at->target));
            if(at->score>0) continue;
        } else {
            for(const auto &o:at->orders) {
                if(o.wait) nodes[o.src].available-=o.hold;
                else issue(o);
            }
            nodes[at->target].targeted=true;
            project(at->target);
        }
        if(at!=list.end()-1) *at=std::move(list.back());
        list.pop_back();
    }
    if(H>18) develop();
    logistics();
    lastFoothold();
    reviewOrders(lastStrike,hasFinal);
    for(const auto &o:orders) cout<<o.src<<' '<<o.dst<<' '<<o.number<<' '<<paths[o.src][o.dst][o.path].speed<<'\n';
    cout<<"go\n"<<flush;
}
bool init() {
    string tag,decay,growth,line;
    unsigned long long seed;
    if(!(cin>>tag>>players>>n>>turnLimit>>seed)) return false;
    cin>>tag>>decay>>k;
    getline(cin,line); istringstream sp(line);
    for(int v;sp>>v;) speeds.push_back(v);
    sort(speeds.begin(),speeds.end());
    linearDecay=decay=="linear";
    cin>>tag>>growth>>capacity;
    logistic=growth=="logistic";
    nodes.resize(n); dista.assign(n,vector<int>(n));
    paths.assign(n,vector<vector<Path>>(n));
    for(int i=0;i<n;++i) {
        int id;double x,y;cin>>tag>>id>>x>>y;
        auto &p=nodes[id]; cin>>p.g; p.cap=max(1,p.g*capacity);
        p.growth.resize(p.cap);
        for(int u=0;u<p.cap;++u) p.growth[u]=p.g==0?0:max(1LL,4LL*p.g*u*(p.cap-u)/(1LL*p.cap*p.cap));
        p.shortfall.assign(p.cap+1,0.);
        for(int u=0;u<p.cap/2;++u) {
            int garrison=u;
            for(int step=0;step<15 && garrison<p.cap/2;++step) {
                int gain=grow(id,garrison);
                p.shortfall[u]+=(1.-step/20.)*max(0.,p.g-.6-gain);
                garrison+=gain;
            }
        }
    }
    for(int i=0;i<n;++i) {
        int id;cin>>tag>>id;
        for(int j=0;j<n;++j) {
            int d;cin>>d;dista[id][j]=d;
            for(int v:speeds) {
                int x=v*d;
                double keep=linearDecay ? max(0,1000-k*x)*.001 : pow(1-k*.001,x);
                Path r{v,max(1,(d+v-1)/v),2,keep,linearDecay?max(0,1000-k*x):-1};
                int units=nodes[id].cap/2;
                double best=-1;
                for(int ticks=1;ticks<=10;++ticks) {
                    units+=grow(id,units);
                    int extra=units-nodes[id].cap/2;
                    double flow=r.arrives(extra)/double(ticks);
                    if(flow>best) {best=flow;r.batch=extra;}
                }
                paths[id][j].push_back(r);
            }
        }
    }
    nearby.resize(n);neighborhood.resize(n);
    for(int j=0;j<n;++j) {
        for(int i=0;i<n;++i) nearby[j].push_back(i);
        if(n>88) stable_sort(nearby[j].begin(),nearby[j].end(),[&](int a,int b){return dista[j][a]<dista[j][b];});
    }
    return bool(cin>>tag);
}
}
int main() {
    ios::sync_with_stdio(false); cin.tie(nullptr);
    if(!init()) return 0;
    string tag;
    while(cin>>tag>>turn) {
        for(auto &p:nodes) {p.lastEvent=p.hostileEvent=0; p.arrivals={};}
        while(cin>>tag && tag!="go") {
            if(tag=="p") {int i;cin>>i; cin>>nodes[i].now.owner>>nodes[i].now.units;}
            else if(tag=="f") {
                int q,i,j,s,a,v,t;cin>>q>>i>>j>>s>>a>>v>>t;
                if(a && t>=1 && t<=horizon) {
                    nodes[j].arrivals[t][q]+=a;
                    nodes[j].lastEvent=max(nodes[j].lastEvent,t);
                    if(q>1) nodes[j].hostileEvent=max(nodes[j].hostileEvent,t);
                }
            } else return 0;
        }
        if(!cin) break;
        play();
    }
}
