#include "../ChessAssistantPro/bulletdb.mm"
#include <fstream>
#include <map>
#include <iostream>
using namespace bullet;
int main(int argc,char** argv){
 if(argc!=3)return 1;
 std::ifstream f(argv[1],std::ios::binary);
 std::vector<char> data((std::istreambuf_iterator<char>(f)),{});
 Table db{reinterpret_cast<const Header*>(data.data())};
 if(data.empty() || !db.valid(data.size()))return 2;
 std::ifstream games(argv[2]);std::string row;learn::Game g;
 while(std::getline(games,row))if(g.parse(row))learn::repertoire.observe(g);
 for(auto first:{"","e2e4","d2d4","c2c4","g1f3"}){
 auto b=learn::Game::start();Last last{};
 if(*first){last=readLast(first,false);b=b.makeMove(last.move);}
 auto moves=b.generateLegalMoves();std::map<std::string,int> tally;
 for(int i=0;i<100;i++){
 last.profile=i%int(std::size(profiles[0]));
 auto m=db.pick(b,last,-1,2000,moves,mix(i+1),nullptr,nullptr).move;
 if(code(m)==last.avoidOpening)return 3;
 last.avoidOpening=code(m);
 m.toUCI();tally[m.uci]++;
 }
 if(tally.size()<2)return 4;
 std::cout<<first<<" ";for(auto [s,n]:tally)std::cout<<s<<"="<<n<<" ";std::cout<<"\n";
 }
}
