#pragma once
#include "BulletPatterns.hpp"

namespace bullet::learn {
// Conditional human move features. All are computed before learning which
// move the player actually made. Never read the future continuation.
constexpr int inputs=36+PatternCount+12;
using Response=std::array<float,inputs>;
template<class Sample>
inline Response response(const Board& b,Move m,const Board& child,const Sample& e,int last){
    Response row{};
    std::copy(e.x.begin(),e.x.end(),row.begin());
    std::copy(e.cues.begin(),e.cues.end(),row.begin()+36);
    int from=m.from,to=m.to,p=pieceType(b.sq[from]);
    constexpr int price[]={0,1,3,3,5,9,20};
    const bool us=b.whiteToMove;
    float* a=row.data()+36+PatternCount;
    a[0]=b.isAttacked(from,us);
    a[1]=float(std::min(3,b.attackCount(from,!us)))/3;
    a[2]=float(std::min(3,child.attackCount(to,!us)))/3;
    a[3]=float(std::min(3,child.attackCount(to,us)))/3;
    a[4]=price[p]>price[pieceType(b.sq[to])] && b.sq[to]!=EMPTY;
    a[5]=float(b.kingShelter(us))/6;
    a[6]=float(b.kingShelter(!us))/6;
    a[7]=float(std::min(b.fullmove,60))/60;
    if(last>=0 && last<64 && isColor(b.sq[last],!us)){
        a[8]=float(dist(last,to))/7;
        a[9]=float(dist(last,from))/7;
        contacts(b,last,[&](int square){
            if(square==from)a[10]=1;
            if(square==to)a[11]=1;
        });
    }
    return row;
}
#include "BulletResponses.inc"
inline float responseAdjustment(const Response& row){
    static_assert(std::size(responseWeight)==inputs*32 && std::size(responseHead)==32 &&
                  std::size(responseBias)==32);
    float adjustment=0;
    for(int i=0;i<32;++i){
        float z=responseBias[i];
        for(int j=0;j<inputs;++j)z+=responseWeight[i*inputs+j]*row[j];
        adjustment+=responseHead[i]*std::max(0.f,z);
    }
    return std::clamp(adjustment,-8.f,8.f);
}
// Fast on-device corrections. Count direct contacts only, so moving off a
// discovered line cannot turn another piece's attack into a phantom fork.
enum Lesson { ForkContact, RoyalFork, ProtectedFork, ForcingEscape, MinorFork,
              RunnerFork, EndFork, MatingMove, LessonCount };
using Lessons=std::array<float,LessonCount>;
inline Lessons lessons(const Board& child,Move m,bool check,bool defended,
                       bool escaping,bool ending,bool mate){
    int targets=0;
    bool king=false;
    contacts(child,m.to,[&](int square){
        Piece p=child.sq[square];
        if(!isColor(p,child.whiteToMove) || pieceType(p)<2)return;
        ++targets;
        king|=pieceType(p)==6;
    });
    const bool fork=targets>=2;
    const int piece=pieceType(child.sq[m.to]);
    Lessons l{};
    l[ForkContact]=fork;
    l[RoyalFork]=fork && king;
    l[ProtectedFork]=fork && defended;
    l[ForcingEscape]=escaping && (fork || check);
    l[MinorFork]=fork && (piece==2 || piece==3);
    l[RunnerFork]=fork && piece==1;
    l[EndFork]=fork && ending;
    l[MatingMove]=mate;
    return l;
}
} // namespace bullet::learn
