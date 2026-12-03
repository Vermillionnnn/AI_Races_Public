#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
using namespace std;

struct Game {
    int players=0,n=0,maxTurns=0; long long seed=0;
    string decay; int k=0,cap=20; bool logistic=true;
    vector<int> speeds,growth; vector<double> x,y; vector<vector<int>> dist;
};
struct Fleet {int owner,src,dst,sent,arrive,speed,left;};
struct State {int turn=0;vector<int> owner,ships;vector<Fleet> fleets;};
struct Order {int src,dst,ships,speed;};
static bool readInit(Game& g) {
    string tag;
    while(cin>>tag) {
        if(tag=="init") cin>>g.players>>g.n>>g.maxTurns>>g.seed;
        else if(tag=="rules") {cin>>g.decay>>g.k;string rest;getline(cin,rest);istringstream ss(rest);for(int v;ss>>v;)g.speeds.push_back(v);}
        else if(tag=="growth") {string mode;cin>>mode>>g.cap;g.logistic=(mode=="logistic");}
        else if(tag=="planet") {int id,gr;double xx,yy;cin>>id>>xx>>yy>>gr;g.x.push_back(xx);g.y.push_back(yy);g.growth.push_back(gr);}
        else if(tag=="dist") {int id;cin>>id;vector<int> row(g.n);for(int& d:row)cin>>d;g.dist.push_back(row);}
        else if(tag=="end") return true;
    }
    return false;
}
static bool readTurn(State& s) {
    s=State();string tag;
    while(cin>>tag) {
        if(tag=="turn")cin>>s.turn;
        else if(tag=="p"){int id,o,sh;cin>>id>>o>>sh;s.owner.push_back(o);s.ships.push_back(sh);}
        else if(tag=="f"){Fleet f;cin>>f.owner>>f.src>>f.dst>>f.sent>>f.arrive>>f.speed>>f.left;s.fleets.push_back(f);}
        else if(tag=="go")return true;
    }
    return false;
}
static int arrive(const Game& g,int sent,int speed,int d) {
    long long x=1LL*speed*d;
    if(g.decay=="linear")return (int)(1LL*sent*max(0LL,1000LL-1LL*g.k*x)/1000);
    return (int)(sent*pow(1.0-g.k/1000.0,(double)x)+1e-9);
}
static int flightTurns(int speed,int d){return max(1,(d+speed-1)/speed);}

struct Engine {
    const Game& g;const State& s;int n,P;
    vector<vector<int>> in;
    vector<vector<long long>> imminent;
    vector<int> live,home;
    Engine(const Game& gg,const State& ss):g(gg),s(ss),n(gg.n),P(gg.players),in(n,vector<int>(P+1)),imminent(n,vector<long long>(P+1)),live(P+1),home(P+1,-1) {
        for(int p=0;p<n;p++) {
            if(s.owner[p]>0){live[s.owner[p]]+=g.growth[p];if(g.growth[p]==5&&s.ships[p]>=95)home[s.owner[p]]=p;}
            for(auto& f:s.fleets)if(f.dst==p){if(f.left==1)imminent[p][f.owner]+=f.arrive;else in[p][f.owner]+=f.arrive;}
        }
    }
    int ownerAfter(int p)const{
        long long best=imminent[p][s.owner[p]]+s.ships[p];int win=s.owner[p];bool tie=best>0;
        for(int o=1;o<=P;o++)if(o!=s.owner[p]&&imminent[p][o]>0){
            if(imminent[p][o]>best){best=imminent[p][o];win=o;tie=false;}else if(imminent[p][o]==best)tie=true;
        }
        return tie?s.owner[p]:win;
    }
    int needed(const State& a,int src,int dst,int speed,bool attack)const{
        int T=flightTurns(speed,g.dist[src][dst]);
        long long base=a.ships[dst]+1LL*a.owner[dst]*g.growth[dst]*T;
        long long mine=in[dst][1]+imminent[dst][1]+(a.owner[dst]==1?a.ships[dst]:0);
        long long other=0;for(int o=2;o<=P;o++)other=max(other,imminent[dst][o]);
        if(!attack)other=max(other,imminent[dst][a.owner[dst]]);
        long long need=max(0LL,base+1-mine);if(other>0)need=max(need,other+1-mine);
        if(attack&&other>0){long long counter=base;for(int o=2;o<=P;o++)if(o!=a.owner[dst])counter=max(counter,imminent[dst][o]);need=max(need,counter+1-mine);}
        return (int)need;
    }
    int sentFor(const State& a,int src,int dst,int speed,int need)const{
        need=max(1,need);int d=g.dist[src][dst];if(arrive(g,need,speed,d)>=need)return need;
        int lo=1,hi=a.ships[src];while(lo<hi){int m=(lo+hi)/2;if(arrive(g,m,speed,d)>=need)hi=m;else lo=m+1;}return lo;
    }
};

struct Bot {
    const Game& g;const State& s;Engine e;
    vector<int> avail,assignment,my,enemy,targets;
    vector<char> assigned;
    map<int,vector<int>> hostileSenders;
    vector<int> turnIn;
    int expansionCap=6;
    int reserveLevel=2;
    double costPower=0.96;
    void refreshIn(){
        turnIn.assign(g.n,0);
        for(auto& f:s.fleets)if(f.owner==1)turnIn[f.dst]+=f.arrive;
    }
    void setup(){
        avail=s.ships;assignment.assign(g.n,-1);assigned.assign(g.n,0);
        my.clear();enemy.clear();targets.clear();hostileSenders.clear();refreshIn();
        for(auto& f:s.fleets)if(f.owner>1)hostileSenders[f.dst].push_back(f.src);
        for(int p=0;p<g.n;p++){
            if(s.owner[p]==1)my.push_back(p);
            else if(s.owner[p]>1)enemy.push_back(p);
            if(s.owner[p]==0)targets.push_back(p);
            else if(s.owner[p]>1)for(int a:my)if(g.dist[a][p]<=10){targets.push_back(p);break;}
        }
        sort(targets.begin(),targets.end(),[&](int a,int b){
            if(s.owner[a]==0&&s.owner[b]!=0)return true;if(s.owner[b]==0&&s.owner[a]!=0)return false;
            if(g.growth[a]!=g.growth[b])return g.growth[a]>g.growth[b];return s.ships[a]<s.ships[b];
        });targets.erase(unique(targets.begin(),targets.end()),targets.end());
    }
    long long hostile(int p)const{long long v=0;for(int o=2;o<=g.players;o++)v+=e.imminent[p][o]+e.in[p][o];return v;}
    int nearest(const vector<int>& a,int dst)const{int b=-1,bd=100000;for(int x:a)if(g.dist[x][dst]<bd)bd=g.dist[x][dst],b=x;return b;}
    int freeSources(int need)const{int c=0;for(int p:my)if(!assigned[p]&&avail[p]>=need)c++;return c;}
    bool sourceSafe(int p,int send)const{
        int after=avail[p]-send;
        long long h=hostile(p);
        if(h<=after+e.imminent[p][1]+reserveLevel)return true;
        return after>=max(3,2*g.growth[p]);
    }
    bool canIntercept(int dst)const{
        for(int src:my)if(src!=dst&&avail[src]>=2){
            int d=g.dist[src][dst];
            for(int sp:g.speeds){int T=flightTurns(sp,d);if(T<=4){int need=e.needed(s,src,dst,sp,true),send=e.sentFor(s,src,dst,sp,need);if(send<=avail[src]&&arrive(g,send,sp,d)>=need)return true;}}
        }
        return false;
    }
    int battlePressure(int dst)const{
        long long threat=hostile(dst);
        if(threat<=s.ships[dst])return 0;
        int pressure=0;
        for(auto& f:s.fleets)if(f.owner>1&&f.dst==dst&&f.left<=6)pressure+=f.arrive;
        return pressure;
    }
    bool attackWorth(int src,int dst,int send,int speed)const{
        int need=e.needed(s,src,dst,speed,true),def=s.ships[dst]+e.in[dst][s.owner[dst]];
        long long totalHostile=hostile(dst);
        if(totalHostile>0&&totalHostile>=s.ships[dst]+arrive(g,send,speed,g.dist[src][dst])&&!canIntercept(dst))return false;
        auto it=hostileSenders.find(dst);
        if(it!=hostileSenders.end()&&totalHostile>s.ships[dst]+4){
            for(int q:it->second)for(int a:my)if(a!=dst&&avail[a]>=2&&g.dist[a][q]<=g.dist[a][dst]+3)return false;
        }
        int margin=need-def;
        if(margin<3)return false;
        long long h=hostile(dst),arr=arrive(g,send,speed,g.dist[src][dst]);
        if(s.owner[dst]>1&&s.ships[dst]<=3&&h<arr)return true;
        int T=flightTurns(speed,g.dist[src][dst]);
        long long base=s.ships[dst]+1LL*s.owner[dst]*g.growth[dst]*T;
        int arrivalMargin=arr-(int)base;
        if(arrivalMargin<3)return false;
        long long counter=0;for(int o=2;o<=g.players;o++)if(o!=s.owner[dst])counter=max(counter,e.imminent[dst][o]);
        if(counter>arr-1)return false;
        if(s.owner[dst]==0)return s.ships[dst]>=6&&g.growth[dst]>=2;
        return arrivalMargin>=4;
    }
    void add(int src,int dst,int send,int speed){
        if(src<0||send<1||send>avail[src])return;
        avail[src]-=send;assigned[src]=1;assignment[src]=dst;orders.push_back({src,dst,send,speed});
    }
    void defend(){
        for(int dst:my){
            long long h=hostile(dst);if(h<=s.ships[dst]+e.imminent[dst][1]+reserveLevel)continue;
            if(freeSources(2)==0)continue;
            int best=-1,bs=0,bsp=1;double score=1e100;
            for(int a:my)if(a!=dst&&!assigned[a]){
                int d=g.dist[a][dst];
                for(int sp:g.speeds){int T=flightTurns(sp,d),need=e.needed(s,a,dst,sp,false),send=e.sentFor(s,a,dst,sp,need);
                    if(send>avail[a])continue;double sc=send+0.10*d+0.6*T;if(sc<score)score=sc,best=a,bs=send,bsp=sp;}
            }
            if(best>=0&&sourceSafe(best,bs))add(best,dst,bs,bsp);
        }
    }
    void reinforce(){
        int count=0;
        vector<int> dsts=my;
        sort(dsts.begin(),dsts.end(),[&](int a,int b){
            int pa=battlePressure(a),pb=battlePressure(b);
            if(pa!=pb)return pa>pb;
            double ha=hostile(a),hb=hostile(b);
            if((ha>0)!=(hb>0))return ha>0;
            if(ha!=hb)return ha>hb;
            return s.ships[a]<s.ships[b];
        });
        for(int dst:dsts){
            if(assigned[dst]||e.home[s.owner[dst]]==dst)continue;
            int want=max(12,3*g.growth[dst]);
            int pressure=battlePressure(dst);
            if(pressure>0)want=max(want,s.ships[dst]+pressure+5);
            if(turnIn[dst]>0&&turnIn[dst]+s.ships[dst]>=want)continue;
            if(s.ships[dst]+e.in[dst][1]>=want)continue;
            int best=-1,bs=0,bsp=1;double bscore=-1;
            for(int src:my)if(src!=dst&&!assigned[src]){
                int spare=avail[src]-max(4,g.growth[src]);if(spare<2)continue;int d=g.dist[src][dst];
                for(int sp:g.speeds){int T=flightTurns(sp,d);if(T>10)continue;int need=max(2,want-s.ships[dst]-e.in[dst][1]);int send=e.sentFor(s,src,dst,sp,need);
                    if(send>spare||!sourceSafe(src,send))continue;double sc=(g.growth[dst]+2.0)/(send+0.15*d+0.3*T);if(hostile(dst)>0)sc*=2;if(sc>bscore)bscore=sc,best=src,bs=send,bsp=sp;}
            }
            if(best>=0){add(best,dst,bs,bsp);if(++count>=2)break;}
        }
    }
    bool endgameCapture(int dst,const State& after,int& bestSrc,int& bestSend,int& bestSpeed){
        if(s.turn<g.maxTurns-10||s.owner[dst]==1||s.ships[dst]<=0)return false;
        long long bestScore=-1;
        for(int src:my)if(!assigned[src]){
            for(int sp:g.speeds){
                int T=flightTurns(sp,g.dist[src][dst]);if(T>5)continue;
                int need=e.needed(after,src,dst,sp,false),send=e.sentFor(after,src,dst,sp,need);
                if(send>avail[src])continue;
                int arr=arrive(g,send,sp,g.dist[src][dst]);long long h=hostile(dst);
                if(h>arr)continue;
                double sc=(g.growth[dst]+2.0)/(send+0.1*g.dist[src][dst]+0.2*T);
                if(sc>bestScore)bestScore=sc,bestSrc=src,bestSend=send,bestSpeed=sp;
            }
        }
        return bestScore>=0;
    }
    void attackIdle(const State& after){
        for(int dst:e.home){
            if(dst<0||s.owner[dst]==0||s.owner[dst]==1)continue;
            int src=nearest(my,dst);
            if(src<0)continue;
            int sp=g.speeds.back(),d=g.dist[src][dst],T=flightTurns(sp,d);
            int need=e.needed(after,src,dst,sp,true),send=e.sentFor(after,src,dst,sp,need);
            if(send>avail[src]||!sourceSafe(src,send)||!attackWorth(src,dst,send,sp))continue;
            int arr=arrive(g,send,sp,d);
            if(s.ships[dst]+s.owner[dst]*g.growth[dst]*T<arr-2)add(src,dst,send,sp);
        }
        if((int)my.size()>=3&&s.turn<=40){
            int weakest=-1;
            for(int o=2;o<=g.players;o++){
                int land=e.live[o];if(land==0)continue;
                if(weakest<0||land<e.live[weakest])weakest=o;
            }
            if(weakest>1){
                int target=-1,targetLand=100000;
                for(int p:enemy)if(s.owner[p]==weakest&&g.growth[p]<targetLand)targetLand=g.growth[p],target=p;
                if(target>=0){
                    int src=nearest(my,target),sp=g.speeds.back(),d=g.dist[src][target],T=flightTurns(sp,d);
                    int need=e.needed(after,src,target,sp,true),send=e.sentFor(after,src,target,sp,need);
                    if(send<=avail[src]&&send>=3&&attackWorth(src,target,send,sp)){
                        int arr=arrive(g,send,sp,d);
                        if(arr>s.ships[target]+weakest*g.growth[target]*T+1)add(src,target,send,sp);
                    }
                }
            }
        }
        if(s.turn>=g.maxTurns-8){
            vector<int> endTargets=targets;
            sort(endTargets.begin(),endTargets.end(),[&](int a,int b){return g.growth[a]>g.growth[b];});
            for(int dst:endTargets){
                int best=-1,bs=0,bsp=1;
                if(endgameCapture(dst,after,best,bs,bsp)){add(best,dst,bs,bsp);break;}
            }
        }
    }
    void expand(const State& after){
        struct Opt{int src,dst,send,speed;double score;};vector<Opt> opts;
        vector<int> committed(g.n,0),arrival(g.n,0);
        for(auto& f:s.fleets)if(f.owner==1)committed[f.dst]+=f.arrive,arrival[f.dst]=max(arrival[f.dst],f.left);
        for(int src:my){
            if(assigned[src])continue;int available=avail[src];if(available<3)continue;
            double bscore=-1e100;Opt best{src,-1,0,1,0};
            for(int dst:targets){
                if(dst==src)continue;int d=g.dist[src][dst];long long h=hostile(dst);
                if(s.owner[dst]==0&&committed[dst]>=s.ships[dst]+1)continue;
                for(int sp:g.speeds){
                    int T=flightTurns(sp,d);
                    if(s.owner[dst]==0&&arrival[dst]>0&&arrival[dst]<=T+2)continue;
                    int need=e.needed(after,src,dst,sp,false),send=e.sentFor(after,src,dst,sp,need);
                    if(send>available)continue;int arr=arrive(g,send,sp,d);if(h>arr&&s.owner[dst]==0)continue;
                    if(s.owner[dst]>1&&!attackWorth(src,dst,send,sp))continue;
                    if(s.owner[dst]==0&&h>0&&h>=arr&&!canIntercept(dst))continue;
                    if(s.turn<=10&&s.owner[dst]==0&&s.ships[dst]>=8&&send<14&&(int)my.size()<=2)continue;
                    if(s.owner[dst]==0&&s.ships[dst]>=15&&send<22&&(int)my.size()<=2)continue;
                    double gr=g.growth[dst],value=(gr+0.35)/(1+0.06*d+0.025*T),sc=value/pow((double)send,costPower);
                    if(s.owner[dst]>1&&s.ships[dst]<5&&send>=6&&(int)my.size()<=2)sc*=1.2;
                    int ownedNeighbours=0;
                    if(s.owner[dst]==0)for(int q:my)if(g.dist[q][dst]<=3)ownedNeighbours++;
                    if(ownedNeighbours>0)sc*=1.0+0.35*ownedNeighbours;
                    if(s.turn<=12&&d<=5)sc*=1.25;
                    if(h>arr)sc*=0.35;
                    if(s.owner[dst]==0&&s.ships[dst]==0)sc*=1.9;
                    if(s.owner[dst]>1&&s.ships[dst]<=3&&h<arr)sc*=2.2;
                    if(dst==0)sc*=1.12;
                    if(dst==e.home[s.owner[dst]]&&s.ships[dst]<20)sc*=1.3;
                    if(sc>bscore)bscore=sc,best={src,dst,send,sp,sc};
                }
            }
            if(best.dst>=0&&sourceSafe(best.src,best.send))opts.push_back(best);
        }
        sort(opts.begin(),opts.end(),[](auto& a,auto& b){return a.score>b.score;});
        int count=0;vector<char> usedTarget(g.n,0);
        for(auto&o:opts){
            if(count>=expansionCap||o.send>avail[o.src]||usedTarget[o.dst])continue;
            if(s.owner[o.dst]==0&&committed[o.dst]>=s.ships[o.dst]+1)continue;
            usedTarget[o.dst]=1;
            committed[o.dst]+=arrive(g,o.send,o.speed,g.dist[o.src][o.dst]);
            add(o.src,o.dst,o.send,o.speed);count++;
        }
    }
    void retake(const State& after){
        vector<int> lost;
        for(int p=0;p<g.n;p++)if(after.owner[p]>1&&after.owner[p]!=s.owner[p]&&e.imminent[p][1]>0)lost.push_back(p);
        sort(lost.begin(),lost.end(),[&](int a,int b){return s.owner[a]<s.owner[b];});
        int n=0;
        for(int dst:lost){
            int best=-1,bs=0,bsp=1;double bscore=-1;
            for(int src:my)if(!assigned[src]&&src!=dst){
                int d=g.dist[src][dst];if(d>12)continue;
                for(int sp:g.speeds){int T=flightTurns(sp,d);if(T>6)continue;
                    int need=e.needed(after,src,dst,sp,true),send=e.sentFor(after,src,dst,sp,need);
                    if(send>avail[src]||send<2)continue;
                    int arr=arrive(g,send,sp,d);long long h=hostile(dst);if(h>arr)continue;
                    double sc=(g.growth[dst]+2.0)/(send+0.12*d+0.2*T);if(sc>bscore)bscore=sc,best=src,bs=send,bsp=sp;
                }
            }
            if(best>=0){add(best,dst,bs,bsp);if(++n>=2)break;}
        }
    }
    void attack(const State& after){
        struct Opt{int src,dst,send,speed;double score;};vector<Opt> opts;
        for(int src:my){
            if(assigned[src])continue;
            for(int dst:enemy){
                if(dst==src)continue;int d=g.dist[src][dst];if(d>17)continue;
                for(int sp:g.speeds){int T=flightTurns(sp,d);if(T>8)continue;
                    int need=e.needed(after,src,dst,sp,true),send=e.sentFor(after,src,dst,sp,need);if(send<4||send>avail[src])continue;
                    if(send<8&&s.ships[dst]>=5)continue;
                    if(!attackWorth(src,dst,send,sp))continue;
                    int arr=arrive(g,send,sp,d);long long h=hostile(dst);if(h>arr*1.25)continue;
                    double gr=g.growth[dst]*(s.ships[dst]<5?1.8:1.0)+1.0,sc=gr/(pow((double)send,0.80)*(1+0.08*d+0.05*T));
                    if(dst==e.home[s.owner[dst]])sc*=1.3;opts.push_back({src,dst,send,sp,sc});
                }
            }
        }
        sort(opts.begin(),opts.end(),[](auto&a,auto&b){return a.score>b.score;});
        int count=0;for(auto&o:opts){if(count>=2||o.send>avail[o.src]||assigned[o.src])continue;if(!sourceSafe(o.src,o.send))continue;add(o.src,o.dst,o.send,o.speed);count++;}
    }
public:
    vector<Order> orders;
    Bot(const Game& gg,const State& ss):g(gg),s(ss),e(gg,ss){setup();}
    vector<Order> run(){
        State after=s;for(int p=0;p<g.n;p++){int w=e.ownerAfter(p);if(w!=s.owner[p])after.owner[p]=w,after.ships[p]=0;}
        defend();reinforce();attackIdle(after);retake(after);expand(after);attack(after);return orders;
    }
};
#ifndef PROFILE
int main(){
    ios::sync_with_stdio(false);cin.tie(nullptr);Game g;if(!readInit(g))return 0;sort(g.speeds.begin(),g.speeds.end());State s;
    while(readTurn(s)){Bot b(g,s);auto o=b.run();for(auto&x:o)cout<<x.src<<' '<<x.dst<<' '<<x.ships<<' '<<x.speed<<'\n';cout<<"go"<<endl;}
}
#endif
