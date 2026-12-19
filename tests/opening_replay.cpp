// Offline, one real model call per ply. Observe the move before starting the next game.
#include "../ChessAssistantPro/CAPMaiaEngine.hpp"
#include <cstdio>
using Infer = int (*)(const float*,int,int,float*,float*);
extern "C"
#ifdef _WIN32
__declspec(dllexport)
#endif
int openingReplay(Infer infer,int length) {
    using namespace cap;
    double slow=60;
    Settings cfg;cfg.latency=&slow;cfg.budget=std::chrono::seconds(30);
    SessionStats session;
    int prev[2]={-1,-1};
    unsigned seen=0;
    int repeats=0,emergencies=0,calls=0,plies=0;
    auto eval=[&](const Tokens& t,int a,int b) {
        ++calls;
        auto p=std::make_unique<Prediction>();
        if(!infer(t.data(),a,b,p->moveLogits.data(),p->valueLogits.data())) p.reset();
        return p;
    };
    for(int i=1;i<=100;++i) {
        MaiaEngine engine(cfg);
        engine.restore(session);
        Board b=Board::fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        for(int ply=0;ply<length;++ply) {
            auto r=engine.analyze(b,2200,2200,eval);
            if(!r.output || r.failed || r.expired) return 2;
            if(r.output->ranked.empty()) break;
            if(r.calls!=std::array<int,4>{1,0,0,0}) return 3;
            const auto& x=r.output->mind;
            const auto move=r.output->ranked.front().move;
            if(ply<2) {
                int id=Board::moveToIndex(move);
                repeats+=id==prev[b.whiteToMove];
                prev[b.whiteToMove]=id;
                seen|=1u<<x.persona.id;
            }
            emergencies+=x.emergency;
            ++plies;
            b=b.makeMove(move);
        }
        auto next=engine.session();
        if(next.games==session.games) next.complete(next.meanLoss);
        session=next;
        if(i%10==0) {
            std::printf("sessions %d plies %d calls %d repeats %d emergencies %d styles %03x\n",
                        i,plies,calls,repeats,emergencies,seen);
            std::fflush(stdout);
        }
    }
    return repeats || seen!=4095 || emergencies;
}
