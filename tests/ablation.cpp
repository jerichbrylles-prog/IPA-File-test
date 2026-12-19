// Offline adapter. Compile as a shared library, see ablation.py.
#include "../ChessAssistantPro/CAPMaiaEngine.hpp"
#include <cstdio>

using Infer = int (*)(const float*,int,int,float*,float*);
extern "C"
#ifdef _WIN32
__declspec(dllexport)
#endif
int replay(const char* before, const char* previous, const char* fen, int elo, Infer infer, char* text, int capacity, int mode) {
    using namespace cap;
    Settings settings;
    settings.budget=std::chrono::seconds(30); // NumPy replay is much slower than native execution.
    if(mode==1) settings.initial.tilt=.9;
    if(mode==2) settings.initial.fatigue=.9;
    if(mode==3) settings.initial.flow=.9;
    if(mode==4) settings.initial.anxiety=.9;
    if(mode==5) settings.initial.distraction=.9;
    if(mode==6) settings.initial.revenge=.9;
    if(mode==8) settings.initial.boredom=.9;
    if(mode==9) settings.initial.tilt=settings.initial.fatigue=settings.initial.distraction=settings.initial.boredom=1.;
    if(mode==7) {
        auto& p=settings.initial;
        p.tilt=p.fatigue=p.anxiety=p.distraction=p.revenge=.9;
    }
    if(mode>=11) settings.suppress=mode;
    Clock::time_point clock{};
    MaiaEngine engine(settings,[&clock] {return clock;});
    Board b;
    if(!Board::tryFromFEN(fen,b)) return 0;
    const EvalFn eval=[&](const Tokens& t,int a,int o) {
        auto p=std::make_unique<Prediction>();
        if(!infer(t.data(),a,o,p->moveLogits.data(),p->valueLogits.data())) p.reset();
        return p;
    };
    for(const char* f:{before,previous}) if(f) {
        Board observed;
        if(!Board::tryFromFEN(f,observed)) return 0;
        clock+=std::chrono::seconds(5);
        const auto step=engine.analyze(observed,elo,elo,eval);
        if(!step.output || step.failed || step.expired) return 0;
    }
    clock+=std::chrono::seconds(5);
    auto r=engine.analyze(b,elo,elo,eval);
    if(!r.output || r.failed || r.expired || r.output->ranked.empty()) return 0;
    const auto& out=*r.output;
    auto poll=engine.analyze(b,elo,elo,eval);
    if(!poll.hit || poll.output!=r.output || engine.plyCount()!=(before?2u:0u)) return 0;
    const auto& x=out.mind;
    const auto& first=out.ranked[0];
    double h=0, sum=0, maximum=0;
    for(const auto& m:out.ranked) {
        sum+=m.probability;
        if(m.probability>0) h-=m.probability*std::log(m.probability);
    }
    for(const auto& c:out.lines) {
        maximum=std::max(maximum,std::abs(c.bonus));
        if((!x.book && !c.forcedWin && !c.rescue && c.prior<.012) || maximum>.45 ||
           std::abs(sum-1)>1e-6 || (!x.sharp && c.brilliant)) return 0;
    }
    for(const auto& c:out.lines) if(Board::moveToIndex(c.move)==Board::moveToIndex(first.move)) {
        const int n=std::snprintf(text,size_t(capacity),
            "%s,%s/%s,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%s%s%s%s%s,%d/%d/%d/%d,%.4f,%.4f,%.4f,%d,%.6f,%.6f,%d,%d,%d,%d,%d,%.5f,%.9f",
            first.move.uci,x.map.band,x.map.name(),out.expected,c.score().value_or(out.expected),
            c.prior,first.probability,h,x.divergence,r.calls[3]?3:r.calls[2]?2:r.calls[1]?1:0,
            x.state(),c.forcedWin?"+MATE":c.rescue?"+SAVE":"",c.brilliant?"+BRILL!":"",c.trick?"+TRICK":"",c.miss?"+MISS":"",
            r.calls[0],r.calls[1],r.calls[2],r.calls[3],x.temperature,c.loss,maximum,x.book,x.kl,x.klLimit,int(x.forced),int(x.emergency),c.vision.risk,int(c.safe),x.flagged,x.anomaly,x.js);
        if(n<=0 || n>=capacity) return 0;
        double digest=0;
        for(const auto& m:out.ranked) digest+=(1+Board::moveToIndex(m.move))*m.probability;
        const int extra=std::snprintf(text+n,size_t(capacity-n),",%.9f,%.9f,%.9f,%.9f,%.17g",
                                     x.w1,x.ks,x.hri,x.srs,digest);
        return extra>0 && extra<capacity-n;
    }
    return 0;
}
