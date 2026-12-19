// Offline, one real model call per ply. Observe the move before starting the next game.
#include "../ChessAssistantPro/CAPMaiaEngine.hpp"
#include <cstdio>
using Infer = int (*)(const float*,int,int,float*,float*);
extern "C"
#ifdef _WIN32
__declspec(dllexport)
#endif
int openingReplay(Infer infer,int length,int games,int seed,int* totals) {
    using namespace cap;
    double slow=60;
    Settings cfg;cfg.latency=&slow;cfg.budget=std::chrono::seconds(30);
    SessionStats session;
    int prev[2]={-1,-1};
    unsigned seen=0;
    cfg.seed=uint64_t(seed);
    int unavoidable=0,finished=0,flags=0,outliers=0;
    int repeats=0,emergencies=0,calls=0,plies=0;
    auto eval=[&](const Tokens& t,int a,int b) {
        ++calls;
        auto p=std::make_unique<Prediction>();
        if(!infer(t.data(),a,b,p->moveLogits.data(),p->valueLogits.data())) p.reset();
        return p;
    };
    for(int i=1;i<=games;++i) {
        Clock::time_point clock{};
        MaiaEngine engine(cfg,[&clock]{return clock;});
        engine.restore(session);
        Board b=Board::fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        for(int ply=0;ply<length;++ply) {
            clock+=std::chrono::seconds(3);
            auto r=engine.analyze(b,2200,2200,eval);
            if(!r.output || r.failed || r.expired) return 2;
            if(r.output->ranked.empty()) {++finished;break;}
            if(r.calls!=std::array<int,4>{1,0,0,0}) return 3;
            const auto& x=r.output->mind;
            const auto move=r.output->ranked.front().move;
            if(ply<2) {
                int id=Board::moveToIndex(move);
                repeats+=id==prev[b.whiteToMove];
                prev[b.whiteToMove]=id;
                seen|=1u<<x.persona.id;
            }
            unavoidable+=x.unavoidable;
            if(x.flagged) std::fprintf(stderr,"seed %d game %d ply %d out %.3f kl %.4f limit %.4f ratio %.4f\n",
                                      seed,i,ply,x.anomaly,x.kl,x.klLimit,x.ratio);
            if(x.flagged) {
                std::fprintf(stderr,"%s\n",b.toFEN().c_str());
                for(const auto& c:r.output->lines) std::fprintf(stderr,"%s %.6f risk %d safe %d\n",
                    c.move.uci,c.prior,c.vision.risk,int(c.safe));
            }
            outliers+=!x.forced && x.anomaly>=.42;
            flags+=x.flagged;
            emergencies+=x.emergency;
            ++plies;
            b=b.makeMove(move);
        }
        auto next=engine.session();
        if(next.games==session.games) next.complete(next.meanLoss);
        session=next;
        if(i%2==0) {
            std::printf("sessions %d plies %d calls %d repeats %d emergencies %d styles %03x\n",
                        i,plies,calls,repeats,emergencies,seen);
            std::fflush(stdout);
        }
    }
    std::printf("terminal %d flags %d\n",finished,flags);
    int counts[]={finished,repeats,emergencies,flags,plies,calls,int(seen),unavoidable,outliers};
    std::copy_n(counts,9,totals);
    return 0;
}
