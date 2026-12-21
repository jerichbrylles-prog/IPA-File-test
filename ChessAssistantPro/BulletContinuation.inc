// Included inside namespace bullet, after the legal capture/mate screens.
namespace position {
#include "BulletOutcomes.inc"

// Express the archive's result log odds on the same scale as exchanges.
// Shrink material towards the existing piece prices (time losses and
// games played at unequal ratings make raw outcome labels noisy).
inline int utility(const Board& b){
    auto f=features(b);
    float score=0;
    for(int k=0;k<Count;++k)score+=weights[k]*f[k];
    float material=f[Pawns]+3.f*(f[Knights]+f[Bishops])+5.f*f[Rooks]+9.f*f[Queens];
    // An attack on the queen is not a won queen. Limit the influence of
    // unplayed threats at the horizon. Give an exposed king extra weight
    // when the archive features also show pressure around it.
    score+=weights[Threat]*(std::clamp(f[Threat],-2.f,2.f)-f[Threat]);
    const float pressure=std::clamp(f[KingPressure],-6.f,6.f);
    float points=320.f*score+66.f*material+3.f*pressure*std::abs(pressure)
                 +12.f*f[KingCover]+9.f*f[Supported]+10.f*f[Advanced];
    // A lone king has no winning play. Prefer the smaller box and a
    // supporting king, even when dragging the ending out wins the same material.
    if(std::abs(material)>=5){
        bool ahead=material>0;
        bool lone=true;
        for(auto pc:b.sq)if(isColor(pc,!ahead) && pieceType(pc)!=6){lone=false;break;}
        if(lone){
            int weak=b.findKing(!ahead),strong=b.findKing(ahead);
            int edge=std::min({weak/8,7-weak/8,weak%8,7-weak%8});
            points=105.f*material+(ahead?1.f:-1.f)*float(360-50*edge-22*dist(strong,weak));
        }
    }
    return int((b.whiteToMove?1.f:-1.f)*points);
}

// Evaluate a human candidate against legal counterplay. In tactically
// unsettled positions finish exchanges rather than evaluating one side
// of a trade. All storage is local, with a hard ply and node limit.
struct Continuations {
    static constexpr int mate=30000,limit=18;
    std::span<const uint64_t> history;
    std::chrono::steady_clock::time_point deadline;
    int remaining;
    bool stopped=false;
    uint64_t path[limit+1]{};
    // Private to a single decision. Retain ordering across depth passes,
    // never reuse a score from a different clock or repetition history.
    struct Hint { uint64_t key; int move; int depth; };
    Hint hints[4096]{};
    int killers[limit+1][2]{};
    int16_t success[2][64][64]{};
    int reply(const Board& b,int depth,int ply,int alpha,int beta,int extensions=2){
        if(--remaining<0 || ((remaining&63)==0 && std::chrono::steady_clock::now()>=deadline)){
            stopped=true;return 0;
        }
        Moves moves;
        b.generateInto(moves);
        path[ply]=b.hash();
        if(b.epSquare>=0 && std::none_of(moves.begin(),moves.end(),[&](Move m){
            return m.to==b.epSquare && pieceType(b.sq[m.from])==1;
        })){
            auto canonical=b;canonical.epSquare=-1;path[ply]=canonical.hash();
        }
        if(b.halfmove>=4){
            int seen=0;
            for(int i=ply-2;i>=1 && i>=ply-b.halfmove;i-=2)seen+=path[i]==path[ply];
            if(b.halfmove>=ply)seen+=int(std::count(history.begin(),history.end(),path[ply]));
            if(seen>=2)return 0;
        }
        bool check=b.inCheck();
        if(!moves.n)return check?ply-mate:0;
        if(b.insufficientMaterial() || b.halfmove>=100)return 0;
        if(ply>=limit || depth<=-7)return utility(b);
        if(check && extensions && depth>=0){++depth;--extensions;}
        auto& hint=hints[path[ply]%std::size(hints)];
        const int previous=hint.key==path[ply]?hint.move:0;
        int best=-mate;
        if(depth<=0 && !check){
            best=utility(b);
            if(best>=beta)return best;
            alpha=std::max(alpha,best);
        }
        // Order captures before quiet moves. At a checked leaf every
        // legal escape has to be considered, including quiet blocks.
        int keys[256];
        unsigned n=0;
        for(auto m:moves){
            const int taken=gain(b,m);
            if(depth<=0 && !check && !taken)continue;
            const int kind=pieceType(b.sq[m.from]);
            int id=code(m);
            int key=taken?8000+32*taken-value[kind]:0;
            if(id==previous)key=20000;
            else if(depth>0 && !taken){
                if(id==killers[ply][0])key=6000;
                else if(id==killers[ply][1])key=5000;
                else{
                    key=success[b.whiteToMove][m.from][m.to];
                    if(kind==1)key+=(b.whiteToMove?m.to/8:7-m.to/8)*2;
                    if(depth>=2 && b.makeMove(m).inCheck())key+=3500;
                }
            }
            keys[n]=key;moves.a[n++]=m;
        }
        int bestMove=0;
        for(unsigned i=0;i<n;++i){
            unsigned top=i;
            for(unsigned j=i+1;j<n;++j)if(keys[j]>keys[top])top=j;
            std::swap(keys[i],keys[top]);std::swap(moves.a[i],moves.a[top]);
            const auto m=moves.a[i];
            auto next=b.makeMove(m);
            const bool quiet=!gain(b,m);
            // Investigate late quiet moves with a smaller budget first.
            // Never reduce a check, promotion, capture or check evasion.
            int v;
            if(i && depth>0){
                const bool reduce=i>=5 && depth>=3 && !check && quiet &&
                    keys[i]<3500 && !next.inCheck() && pieceType(b.sq[m.from])!=1;
                v=-reply(next,depth-1-int(reduce),ply+1,-alpha-1,-alpha,extensions);
                if(!stopped && reduce && v>alpha)
                    v=-reply(next,depth-1,ply+1,-alpha-1,-alpha,extensions);
                if(!stopped && v>alpha && v<beta)
                    v=-reply(next,depth-1,ply+1,-beta,-alpha,extensions);
            }else v=-reply(next,depth-1,ply+1,-beta,-alpha,extensions);
            if(stopped)return 0;
            if(v>best){best=v;bestMove=code(m);}
            if(best>=beta){
                if(quiet && !check && depth>0){
                    if(killers[ply][0]!=bestMove){
                        killers[ply][1]=killers[ply][0];killers[ply][0]=bestMove;
                    }
                    auto& weight=success[b.whiteToMove][m.from][m.to];
                    weight=int16_t(std::min(3000,int(weight)+depth*depth));
                }
                break;
            }
            alpha=std::max(alpha,best);
        }
        if(depth>0 && bestMove && (hint.key!=path[ply] || depth>=hint.depth))
            hint={path[ply],bestMove,depth};
        return best;
    }
};
struct Candidate {
    Choice choice{};
    double human=0;
    int ordering=0;
};
inline Choice compare(const Board& b,const Last& last,Candidate* options,int n,
                      Choice fallback,int pieces,bool opening,double seconds){
    if(n<2)return fallback;
    auto order=[](const Candidate& x,const Candidate& y){return x.ordering>y.ordering;};
    std::sort(options,options+n,order);
    const int depth=pieces<=7?10:pieces<=12?8:6;
    const int ms=last.uiThread?3:seconds<0?120:int(std::clamp(seconds*10.,3.,210.));
    const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(ms);
    Continuations lines{last.history,until,pieces<=12?160000:110000};
    Choice picked=fallback;
    for(int d=2;d<=depth;++d){
        int top=-40000;
        int chosen=0;
        for(int i=0;i<n;++i){
            const auto& c=options[i];
            Board child=b.makeMove(c.choice.move);
            int preference=int(std::clamp(c.human,-14.,14.)*(pieces<=12?1.25:2.5));
            if(opening && code(c.choice.move)==code(fallback.move))preference+=48;
            if(child.halfmove && std::find(last.history.begin(),last.history.end(),child.hash())!=last.history.end())
                preference-=35;
            const int bound=std::abs(top)>=29000?top:top-preference;
            int result=-lines.reply(child,d-1,1,-32000,-bound);
            if(lines.stopped)return picked; // never select from a partial pass
            if(std::abs(result)<29000)result+=preference;
            if(result>top){top=result;chosen=i;}
            options[i].ordering=result;
        }
        picked=options[chosen].choice;
        if(top>29000)break;
        std::sort(options,options+n,order);
    }
    return picked;
}
} // namespace position
