#pragma once
#include "BulletPatterns.hpp"

namespace bullet::position {
// White minus Black. Inputs are measured on the board, without engine labels.
enum Feature {
  Pawns, Knights, Bishops, Rooks, Queens, Pair, KnightReach, BishopReach,
  RookReach, QueenReach, MinorCentre, Undeveloped, OpenRook, Seventh,
  KingCover, KingPressure, CentralControl, Doubled, Isolated, Connected,
  Passed, Advanced, Supported, Blocked, Escort, Blockade, Outside, ActiveKing,
  Loose, Attacked, SafeAttack, Tied, Check, LowPawn, LowKnight, LowBishop,
  LowRook, LowQueen, LowCentre, LowMobility, Wing, Threat, Count
};
using Vector=std::array<float,Count>;
inline Vector features(const Board& b){
  Vector f{};
  int kings[2]={-1,-1},files[2][10]{},front[2][10]{},list[64],n=0;
  int material=0,diagonals[2]{};
  constexpr int price[]={0,1,3,3,5,9,30};
  for(int i=0;i<64;++i)if(b.sq[i]){
    list[n++]=i;
    int side=isWhite(b.sq[i]),type=pieceType(b.sq[i]);
    if(type==6){kings[side]=i;continue;}
    f[type-1]+=side?1.f:-1.f;
    if(type==1){
      int file=i%8+1;
      ++files[side][file];
      front[side][file]=std::max(front[side][file],side?7-i/8:i/8);
    }else{
      material+=price[type];diagonals[side]+=type==3;
    }
  }
  if(kings[0]<0 || kings[1]<0)return {};
  const bool bare=material==0;
  const float late=float(std::clamp(32-material,0,24))/24.f;
  f[Pair]=float((diagonals[1]>1)-(diagonals[0]>1));
  for(int k=0;k<5;++k)f[LowPawn+k]=f[k]*late;
  int hits[2][64]{},cheapest[2][64]{};
  for(int j=0;j<n;++j){
    int i=list[j],side=isWhite(b.sq[i]),p=pieceType(b.sq[i]);
    int rank=side?i/8:7-i/8,x=i%8+1,own=kings[side],enemy=kings[!side];
    float s=side?1.f:-1.f;
    int space=0,zone=0;
    learn::contacts(b,i,[&](int to){
      int& cost=cheapest[side][to];
      if(!cost || price[p]<cost)cost=price[p];
      ++hits[side][to];
      space+=!isColor(b.sq[to],side!=0);
      zone+=dist(to,enemy)<=1;
    });
    if(p!=6)f[KingPressure]+=s*float(zone)*(1.f-late);
    if(p>=2 && p<=5){
      f[KnightReach+p-2]+=s*float(space);
      f[LowMobility]+=s*float(space)*late;
      if(p<=3){
        f[MinorCentre]+=s*float(std::min({rank,7-rank,x-1,8-x}));
        if(rank==0)f[Undeveloped]+=s*(1.f-late);
      }
      if(p==4){
        if(!files[side][x])f[OpenRook]+=s;
        if(rank==6)f[Seventh]+=s;
      }
    }else if(p==1){
      if(files[side][x]>1)f[Doubled]+=s;
      if(!files[side][x-1] && !files[side][x+1])f[Isolated]+=s;
      if(rank>=7)continue;
      int next=i+(side?8:-8);
      if(b.sq[next]!=EMPTY)f[Blocked]+=s;
      if(rank>=4)f[Wing]+=s*float(rank-3);
      if(std::max({front[!side][x-1],front[!side][x],front[!side][x+1]})<=rank){
        f[Passed]+=s;
        f[Advanced]+=s*float(std::max(0,rank-3));
        if(dist(own,next)<=1)f[Escort]+=s;
        if(dist(enemy,next)<=1)f[Blockade]+=s;
        if(bare){
          int steps=std::min(5,7-rank);
          bool clear=true;
          for(int r=rank+1;r<8;++r)if(b.sq[i+(side?8:-8)*(r-rank)]!=EMPTY)clear=false;
          if(clear && dist(enemy,(side?56:0)+x-1)>steps+int(side!=int(b.whiteToMove)))
            f[Outside]+=s;
        }
      }
    }else{
      f[KingCover]+=s*float(b.kingShelter(side!=0))*(1.f-late);
      f[ActiveKing]+=s*float(rank)*late;
      f[LowCentre]+=s*float(std::min({rank,7-rank,x-1,8-x}))*late;
    }
  }
  for(int i:{27,28,35,36})f[CentralControl]+=float(hits[1][i]-hits[0][i]);
  for(int j=0;j<n;++j){
    int i=list[j],side=isWhite(b.sq[i]),p=pieceType(b.sq[i]);
    float s=side?1.f:-1.f;
    int cost=cheapest[!side][i];
    if(p==6){if(cost)f[Check]-=s;continue;}
    if(p==1 && cheapest[side][i]==1){
      f[Connected]+=s;
      if((side?i/8:7-i/8)>=5)f[Supported]+=s;
    }
    if(!hits[side][i])f[Loose]-=s;
    if(cost){
      f[Attacked]-=s;
      bool vulnerable=!hits[side][i] || cost<price[p];
      if(vulnerable)f[SafeAttack]-=s;
      if(vulnerable && side!=int(b.whiteToMove))f[Threat]-=s*float(!hits[side][i]?price[p]:price[p]-cost);
      if(hits[side][i]==1)f[Tied]-=s;
    }
  }
  return f;
}
} // namespace bullet::position
