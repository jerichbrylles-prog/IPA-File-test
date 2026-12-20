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
    float points=320.f*score+58.f*material;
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
    static constexpr int mate=30000,limit=14;
    std::span<const uint64_t> history;
    std::chrono::steady_clock::time_point deadline;
    int remaining;
    bool stopped=false;
    uint64_t path[limit+1]{};
    int reply(const Board& b,int depth,int ply,int alpha,int beta){
        if(--remaining<0 || ((remaining&127)==0 && std::chrono::steady_clock::now()>=deadline)){
            stopped=true;return 0;
        }
        path[ply]=b.hash();
        if(b.halfmove>=4){
            int seen=0;
            for(int i=ply-2;i>=1 && i>=ply-b.halfmove;i-=2)seen+=path[i]==path[ply];
            if(b.halfmove>=ply)seen+=int(std::count(history.begin(),history.end(),path[ply]));
            if(seen>=2)return 0;
        }
        Moves moves;
        b.generateInto(moves);
        bool check=b.inCheck();
        if(!moves.n)return check?ply-mate:0;
        if(b.insufficientMaterial() || b.halfmove>=100)return 0;
        if(ply>=limit || depth<=-6)return utility(b);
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
            int key=taken?100+16*taken-value[kind]:0;
            if(depth>0){
                if(b.makeMove(m).inCheck())key+=60;
                if(kind==1)key+=(b.whiteToMove?m.to/8:7-m.to/8)*2;
            }
            keys[n]=key;moves.a[n++]=m;
        }
        for(unsigned i=0;i<n;++i){
            unsigned top=i;
            for(unsigned j=i+1;j<n;++j)if(keys[j]>keys[top])top=j;
            std::swap(keys[i],keys[top]);std::swap(moves.a[i],moves.a[top]);
            auto next=b.makeMove(moves.a[i]);
            int v=-reply(next,depth-1,ply+1,-beta,-alpha);
            if(stopped)return 0;
            best=std::max(best,v);
            if(best>=beta)break;
            alpha=std::max(alpha,best);
        }
        return best;
    }
};
struct Candidate {
    Choice choice{};
    double human=0;
    int ordering=0;
};
inline Choice compare(const Board& b,const Last& last,Candidate* options,int n,
                      Choice fallback,int pieces,bool opening){
    if(n<2)return fallback;
    auto order=[](const Candidate& x,const Candidate& y){return x.ordering>y.ordering;};
    std::sort(options,options+n,order);
    const int depth=pieces<=7?5:pieces<=12?4:3;
    const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(last.uiThread?3:20);
    Continuations lines{last.history,until,pieces<=12?6800:4400};
    Choice picked=fallback;
    for(int d=2;d<=depth;++d){
        int top=-40000;
        int chosen=0;
        for(int i=0;i<n;++i){
            const auto& c=options[i];
            Board child=b.makeMove(c.choice.move);
            int preference=int(std::clamp(c.human,-14.,14.)*(pieces<=12?2.0:4.0));
            if(opening && code(c.choice.move)==code(fallback.move))preference+=58;
            if(child.halfmove && std::find(last.history.begin(),last.history.end(),child.hash())!=last.history.end())
                preference-=35;
            int result=-lines.reply(child,d-1,1,-32000,std::max(-29000,-top+preference));
            if(lines.stopped)return picked; // never select from a partial pass
            if(std::abs(result)<29000)result+=preference;
            if(result>top){top=result;chosen=i;}
        }
        picked=options[chosen].choice;
        if(top>29000)break;
        std::swap(options[0],options[chosen]);
    }
    return picked;
}
} // namespace position
