#include "../ChessAssistantPro/CAPArrowRoute.hpp"
#include <cassert>
#include <cstdio>
int main(){
 using namespace bullet;
 using M=EngineMode;
 constexpr M modes[]={M::Stockfish,M::Maia,M::BulletDB};
 assert(resolve(false,false,true)==M::Stockfish);
 assert(resolve(false,true,true)==M::Maia);
 assert(resolve(true,false,true)==M::BulletDB);
 assert(resolve(true,true,true)==M::BulletDB);
 assert(resolve(true,false,false)==M::Stockfish);
 int n=0;
 for(auto old:modes)for(auto now:modes)for(int g:{1,2})for(int p:{11,12}){
   Request r{old,1,11};
   const bool fresh=r.current(now,g,p);
   assert(fresh==(old==now&&g==1&&p==11));
   assert(allowPaint(now,true,fresh)==(now==M::BulletDB&&old==now&&g==1&&p==11));
   assert(allowPaint(now,false,fresh)==(now!=M::BulletDB));
   ++n;
 }
 std::printf("5 toggle cases and %d generation/position combinations passed\n",n);
}
