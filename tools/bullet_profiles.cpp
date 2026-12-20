#include "../ChessAssistantPro/bulletdb.hpp"
#include <fstream>
#include <iostream>
using namespace bullet;
// Each row: sample count, 384 mover/destination counts, 96 mover/victim/check counts,
// then 42 transitions between consecutive own piece types (including start).
static unsigned rows[3][23][523];
int main(int argc,char** argv){
 if(argc!=3 && argc!=4)return 1;
 int count=argc==4?std::atoi(argv[3]):20;
 if(count!=20 && count!=23)return 1;
 std::ifstream in(argv[1],std::ios::binary);
 if(!in)return 2;
 while(in.peek()!=EOF){
   uint16_t n; unsigned char meta[6];
   in.read(reinterpret_cast<char*>(&n),2);
   in.read(reinterpret_cast<char*>(meta),6);
   if(!in)return 3;
   auto b=Board::fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
   int pieces=32, previous[2]{};
   for(int j=0;j<n;++j){
     uint16_t x;in.read(reinterpret_cast<char*>(&x),2);in.get();
     if(!in)return 4;
     Move m=unpack(x);
     int p=pieceType(b.sq[m.from])-1, v=pieceType(b.sq[m.to]);
     if(p<0||p>5||v>5)return 5;
     if(!p&&m.to==b.epSquare)v=1;
     auto child=b.makeMove(m);
     int id=meta[j%2];
     if(id<count){
       auto& a=rows[pieces<=12?2:j<16?0:1][id];
       ++a[481+6*previous[j%2]+p];
       ++a[0];++a[1+64*p+(m.to^(b.whiteToMove?0:56))];
       ++a[385+16*p+2*(m.promo?6:v)+child.inCheck()];
     }
     previous[j%2]=p+1;
     pieces-=v!=0;
     b=child;
   }
 }
 std::ofstream out(argv[2]);
 out<<"// Generated from moves.dat by tools/bullet_profiles.cpp\nstatic constexpr unsigned profiles[3]["<<count<<"][523]={\n";
 for(auto& phase:rows){
   out<<"{\n";
   for(int i=0;i<count;i++){
     auto& row=phase[i];
     if(!row[0])return 6;
     out<<"{";
     for(auto x:row)out<<x<<",";
     out<<"},\n";
   }
   out<<"},\n";
 }
 out<<"};\n";
 return out?0:7;
}
