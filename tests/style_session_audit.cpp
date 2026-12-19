// Deterministic policy doubles isolate session, style and board behavior from MIL.
#include "../ChessAssistantPro/CAPMaiaEngine.hpp"
#include <iostream>
#include <set>
#include <stdexcept>
#include <fstream>
using namespace cap;
static void require(bool ok,const char* label) { if(!ok) throw std::runtime_error(label); }
static const Board initial=Board::fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
static auto uniformPolicy(const Tokens&,int,int) {return std::make_unique<Prediction>();}
// Check one non-saturated loss trajectory against independent closed forms.
// 14 calibrations x 12 scalar expectations. These are 12 update rules.
static void trajectory(Calibration v) {
    Psyche p;
    p.tilt=.2;p.fatigue=.1;p.anxiety=.4;p.flow=.5;p.momentum=.5;
    p.grit=.2;p.pride=.3;p.quiet=4;p.boredom=.2;p.revenge=.3;p.doubt=.4;p.distraction=.3;
    p.evolve(v.elo,.55,.35,.6,false,true,.2,2,4,.5,.5);
    const double f=.1+.006*(.35+.39/2.2)*1.2/(1+.55*v.rho);
    const double flow=.44-.036-.015-.06;
    const std::array<double,12> want={
        .50-.18*std::tanh(.8)-.024+.04-.004,
        .2-.064*v.rho+.077+.10,flow,f,.41,.38+.24/(1+std::exp(1.2)),0.,.402,
        0.,.182,.30-.066*v.rho,.244+.19*.41+.24+.044-.12*flow+.012
    };
    const std::array<double,12> got={p.confidence,p.tilt,p.flow,p.fatigue,p.anxiety,p.momentum,
        p.pride,p.grit,p.distraction,p.boredom,p.revenge,p.doubt};
    for(size_t i=0;i<got.size();++i) require(std::abs(want[i]-got[i])<1e-12,"one-step affect");
    p.distraction=.6;const double before=p.distraction;
    p.evolve(v.elo,.35,.4,.6,false,false,.2,2,4,.5,.5,true);
    require(p.quiet==0 && p.distraction<before,"alarm");
}
static void calibration() {
    auto prev=calibrate(400);
    for(int e=401;e<=3500;++e) {
        auto v=calibrate(e);
        require(v.temp<prev.temp && v.width<prev.width && v.guard<=prev.guard &&
                v.rho>prev.rho && prev.temp-v.temp<.00041,"calibration slope");
        prev=v;
    }
    double last=2;
    for(auto v:slider) {
        trajectory(v);
        auto a=calibrate(v.elo);
        const double t=Psyche{}.temperature(v.elo,2,false,0);
        require(t<last && t<=a.temp && std::abs(a.guard-v.guard)<1e-8 &&
            std::abs(a.temp-v.temp)<1e-8 && std::abs(a.rho-v.rho)<1e-8,"slider");
        std::cout<<v.elo<<" "<<a.temp<<" "<<a.width<<" "<<a.guard<<" "<<a.rho<<" neutral "<<t<<"\n";
        last=t;
    }
}
static void styles() {
    double slow=60;
    std::set<Traits> traits;
    std::set<std::vector<int>> books,plans;
    for(int id=0;id<12;++id) {
        const auto style=identity(1,0,true,.5,false,{},id);
        for(auto value:style.traits) require(value>=0 && value<=1,"trait bounds");
        traits.insert(style.traits);
        std::vector<int> openings,choices;
        for(int n=0;n<48;++n) for(bool early:{true,false}) {
            Settings cfg;cfg.seed=1+n;cfg.persona=id;cfg.latency=&slow;cfg.openings=early;
            auto b=initial;
            if(!early) b.fullmove=12;
            MaiaEngine engine(cfg);
            auto r=engine.analyze(b,2200,2200,uniformPolicy);
            require(r.output && !r.output->mind.emergency && r.output->mind.persona.id==id,"persona");
            const auto m=r.output->ranked.front().move;
            require(scan(b,m,2200).risk==0 && !r.output->mind.flagged,"style choice");
            (early?openings:choices).push_back(Board::moveToIndex(m));
        }
        books.insert(openings);plans.insert(choices);
        std::cout<<"persona "<<id<<" book e4 "<<std::count(openings.begin(),openings.end(),796)
                 <<" nonbook first "<<choices[0]<<"\n";
    }
    std::cout<<"distinct 48-seed book traces "<<books.size()<<" nonbook "<<plans.size()<<"\n";
    require(traits.size()==12 && books.size()>1 && plans.size()>1,"style collapsed");
}
static void sessions() {
    double slow=60;
    Settings cfg;cfg.latency=&slow;
    SessionStats stats;
    std::set<int> stylesSeen,families;
    int previous[2]={-1,-1},repeats=0,flags=0,emergencies=0,plies=0,finished=0;
    for(int game=1;game<=100;++game) {
        MaiaEngine engine(cfg);
        engine.restore(stats);
        Board b=initial;
        for(int ply=0;ply<=200;++ply) {
            auto r=engine.analyze(b,2200,2200,uniformPolicy);
            require(r.output && !r.failed,"session output");
            if(r.output->ranked.empty()) {++finished;break;}
            if(ply==200) break;
            auto m=r.output->ranked.front().move;
            const auto& x=r.output->mind;
            if(ply<2) {
                int id=Board::moveToIndex(m);
                require(x.book!=0,"opening");
                repeats+=previous[b.whiteToMove]==id;
                previous[b.whiteToMove]=id;
                stylesSeen.insert(x.persona.id);
                families.insert(x.book);
            }
            if(x.flagged) std::cerr<<"game "<<game<<" ply "<<ply<<" "<<m.uci<<" anomaly "<<x.anomaly
                <<" KL "<<x.kl<<" emergency "<<x.emergency<<" lines "<<r.output->lines.size()<<"\n";
            flags+=x.flagged;emergencies+=x.emergency;
            ++plies;
            b=b.makeMove(m);
        }
        auto next=engine.session();
        if(next.games==stats.games) next.complete(next.meanLoss);
        stats=next;
        if(game==10 || game==20 || game==30 || game==50 || game==100)
            std::cout<<"games "<<game<<" terminal "<<finished<<" plies "<<plies<<" styles "<<stylesSeen.size()
                     <<" families "<<families.size()<<" repeats "<<repeats<<" flags "<<flags
                     <<" emergency "<<emergencies<<"\n";
    }
    require(!repeats && !flags && stylesSeen.size()==12,"session audit");
}
static void stability() {
    SessionStats stats;
    for(unsigned game=0;game<100000;++game) {
        Psyche p;
        p.tilt=.5*stats.tilt;p.fatigue=.55*stats.fatigue;p.revenge=.7*stats.revenge;p.confidence=stats.confidence;
        double v=.5;
        for(int ply=0;ply<40;++ply) {
            auto key=uint64_t(game)*40+ply;
            double next=clip(v+.35*(uniform64(key)-.5));
            p.evolve(slider[game%14].elo,v,next,2*uniform64(key+9),std::abs(next-v)<.08,
                     uniform64(key+5)<.07,.3,game,ply%8,.4,.6,uniform64(key+2)<.2);
            for(double x:{p.confidence,p.tilt,p.flow,p.fatigue,p.anxiety,p.momentum,p.pride,p.grit,
                          p.distraction,p.boredom,p.revenge,p.doubt}) require(x>=0 && x<=1,"state drift");
            v=next;
        }
        stats.fatigue=p.fatigue;stats.tilt=p.tilt;stats.revenge=p.revenge;stats.confidence=p.confidence;
        stats.complete(.03*uniform64(game));
        stats.rest(game%20?30:28800);
        require(stats.fatigue<=p.fatigue && stats.tilt<=p.tilt && std::abs(stats.wave)<=1,"recovery");
    }
    std::cout<<"100000 state trajectories, 4000000 updates, all 12 components bounded\n";
}
static void timing(const char* path) {
    std::ifstream input(path);std::string fen;
    std::vector<double> ms;
    double slow=60,total=0;
    Settings cfg;cfg.latency=&slow;
    while(std::getline(input,fen)) for(int i=0;i<10;++i) {
        auto board=Board::fromFEN(fen.c_str());
        MaiaEngine engine(cfg);
        auto r=engine.analyze(board,2200,2200,uniformPolicy);
        require(r.output && r.calls==std::array<int,4>{1,0,0,0},"slow call budget");
        ms.push_back(r.milliseconds);total+=r.milliseconds;
    }
    require(!ms.empty(),"missing timing data");
    std::sort(ms.begin(),ms.end());
    auto p99=ms[(99*ms.size()-1)/100];
    std::cout<<"CPU mock n "<<ms.size()<<" mean "<<total/ms.size()<<" p99 "<<p99<<" max "<<ms.back()<<" ms\n";
    require(total/ms.size()<.5 && p99<1.2 && ms.back()<1.5,"latency");
}
int main(int argc,char** argv) {
    try {
        if(argc==2) timing(argv[1]);
        else {calibration();styles();stability();sessions();}
    } catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
    return 0;
}
