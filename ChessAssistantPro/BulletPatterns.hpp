#pragma once
#include "bulletdb.hpp"

namespace bullet::learn {
struct List{
    Move items[256];int n=0;
    Move* begin(){return items;} Move* end(){return items+n;}
    void push_back(Move m){if(n<256)items[n++]=m;}
};
// A residual conditional-choice model. All coefficients start at zero. The
// board supplies observations, never a move label or a game result.
enum Pattern {
    MateNow, SingleReply, ShortCheck, DefendedCheck, LooseCheck,
    KingZone, ZoneCheck, LooseAttack, UpAttack, MajorAttack, DoubleAttack,
    NewContact, Mobility, CentreReach, GuardPiece, HangingMove, CheapAttack,
    RetreatToSafety, EscapeWithTempo, EqualTrade, LowerTakesHigher, FreeTake,
    LoseCover, Outpost, Development, Castles, Shelter, CentralKing, KingApproach,
    Blockade, Escort, RookSeventh, Runner, OutsideSquare, SixthOrSeventh,
    Promotion, EndCheck, EndCapture, EndDefended, EndActivity, PatternCount
};
using Patterns=std::array<float,PatternCount>;

// Trace only the moved piece, including its first blocker on each ray.
template<class Visit> inline void contacts(const Board& b,int from,Visit visit){
    const int kind=pieceType(b.sq[from]),x=from%8,y=from/8;
    auto inside=[](int col,int row){return unsigned(col)<8 && unsigned(row)<8;};
    if(kind==1){
        int r=y+(isWhite(b.sq[from])?1:-1);
        for(int f:{x-1,x+1})if(inside(f,r))visit(r*8+f);
    }else if(kind==2){
        for(int dx:{-2,-1,1,2}){
            int step=3-std::abs(dx);
            for(int dy:{-step,step})if(inside(x+dx,y+dy))visit(from+8*dy+dx);
        }
    }else{
        for(int dx=-1;dx<=1;++dx)for(int dy=-1;dy<=1;++dy){
            if((!dx && !dy) || (kind==3 && !(dx && dy)) || (kind==4 && dx && dy))continue;
            for(int f=x+dx,r=y+dy;inside(f,r);f+=dx,r+=dy){
                int to=f+8*r;visit(to);
                if(kind==6 || b.sq[to]!=EMPTY)break;
            }
        }
    }
}

inline Patterns patterns(const Board& b,Move m,const Board& child,int pieces,
                         bool check,bool attacked,bool defended,int replies=-1){
    Patterns f{};
    constexpr int price[]={0,1,3,3,5,9,30};
    const bool us=b.whiteToMove,ending=pieces<=12;
    const int enemy=child.findKing(!us),p=pieceType(child.sq[m.to]);
    const int taken=m.to==b.epSquare && pieceType(b.sq[m.from])==1?1:pieceType(b.sq[m.to]);
    const int rank=us?m.to/8:7-m.to/8;
    if(check){
        if(replies<0){
            List counter;
            child.generateInto(counter);replies=counter.n;
        }
        f[MateNow]=replies==0;f[SingleReply]=replies==1;f[ShortCheck]=replies<=3;
        f[DefendedCheck]=defended;f[LooseCheck]=attacked && !defended;
    }
    int targets=0,zone=0,space=0,central=0,guards=0;
    contacts(child,m.to,[&](int to){
        auto pc=child.sq[to];
        zone+=dist(to,enemy)<=1;
        central+=to==27 || to==28 || to==35 || to==36;
        if(isColor(pc,us)){guards+=pieceType(pc)>1;return;}
        ++space;
        if(pc==EMPTY || pieceType(pc)==6)return;
        int v=price[pieceType(pc)];
        bool loose=!child.isAttacked(to,!us);
        targets+=loose || v>price[p];
        if(loose)f[LooseAttack]=1;
        if(v>price[p])f[UpAttack]=1;
        if(v>=5)f[MajorAttack]=1;
        if(v>=3)f[NewContact]=1;
    });
    f[KingZone]=float(std::min(zone,4))*.25f;
    f[ZoneCheck]=check?f[KingZone]:0;
    f[DoubleAttack]=targets+int(check)>=2;
    f[Mobility]=float(std::min(space,12))/12;
    f[CentreReach]=float(std::min(central,2))*.5f;
    f[GuardPiece]=guards>0;
    f[HangingMove]=attacked && !defended;
    const int pawnRow=m.to/8+(us?1:-1);
    if(attacked && p>1 && unsigned(pawnRow)<8)
        for(int file:{m.to%8-1,m.to%8+1})
            if(unsigned(file)<8 && child.sq[8*pawnRow+file]==(us?B_PAWN:W_PAWN))f[CheapAttack]=1;
    f[RetreatToSafety]=p!=6 && !attacked && b.isAttacked(m.from,!us);
    f[EscapeWithTempo]=f[RetreatToSafety] && (targets || check);
    f[EqualTrade]=taken && attacked && price[taken]==price[p];
    f[LowerTakesHigher]=price[taken]>price[p];
    f[FreeTake]=taken && !attacked;
    if(!ending){
        f[Outpost]=(p==2 || p==3) && defended && !attacked && rank>=3;
        f[Development]=(p==2 || p==3) && m.from/8==(us?0:7) && rank>0;
        f[Castles]=p==6 && dist(m.from,m.to)==2;
        if(p==1 || p==6){
            int delta=child.kingShelter(us)-b.kingShelter(us);
            f[LoseCover]=delta<0;f[Shelter]=delta>0;
        }
    }else{
        f[EndCheck]=check;f[EndCapture]=taken!=0;f[EndDefended]=defended;
        f[EndActivity]=f[Mobility];
        if(p==6){
            f[CentralKing]=float(std::min({m.to%8,7-m.to%8,rank,7-rank}))/3;
            f[KingApproach]=float(dist(m.from,enemy)-dist(m.to,enemy));
            for(int i=0;i<64;++i)if(pieceType(child.sq[i])==1 && child.isPassedPawn(i)){
                if(isColor(child.sq[i],us) && dist(i,m.to)<dist(i,m.from))f[Escort]=1;
                if(!isColor(child.sq[i],us) && dist(i+(us?-8:8),m.to)<=1)f[Blockade]=1;
            }
        }
    }
    f[RookSeventh]=p==4 && rank==6;
    f[Promotion]=m.promo==5;
    if(p==1 && child.isPassedPawn(m.to)){
        f[Runner]=float(rank)/7;
        f[SixthOrSeventh]=rank>=5;
        f[OutsideSquare]=dist(enemy,m.to%8+(us?56:0))>7-rank;
    }
    return f;
}
} // namespace bullet::learn
