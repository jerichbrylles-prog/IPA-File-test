#include "../ChessAssistantPro/BulletLearn.hpp"
#include <cassert>
#include <iostream>
#include <fstream>
namespace bullet::learn {
#include "../ChessAssistantPro/BulletWeights.inc"
}
using namespace bullet::learn;
int main(int argc,char**argv){
 Game g;
 assert(!g.parse("W a1a8 a1a8"));
 assert(!g.parse("Z e2e4"));
 assert(g.parse("W e2e4 e7e5 g1f3 b8c6 f1c4 f8c5 c2c3 g8f6"));
 auto n=initial;
 auto orig=study(n,g,0);
 assert(orig.n==8 && n.valid());
 for(int i=0;i<5;++i)study(n,g,.001f);
 assert(n.valid() && study(n,g,0).loss<orig.loss);
 auto b=cap::Board::fromFEN("7k/5K2/8/6Q1/8/8/8/8 w - - 0 1");
 List choices;b.generateInto(choices);
 bool found=false;
 for(auto m:choices){
  m.toUCI();
  if(std::string_view(m.uci)=="g5g6"){
   found=true;
   auto mask=themes(b,m,b.makeMove(m),3,nullptr,.5f);
   assert((mask&(1u<<Stalemate)) && !(mask&(1u<<Mate)));
  }
 }
 assert(found);
 Skills check,regress;
 assert(g.parse("W e2e4 e7e5 g1f3 b8c6 f1c4 d7d6 b1c3 c8g4 f3e5 g4d1 c4f7 e8e7 c3d5"));
 study(n,g,0,&check);
 assert(check.n[Mate]==1 && check.n[Center]>=2);
 assert(g.parse("W e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 c4f7 e8f7"));
 study(n,g,0,&check);
 assert(check.n[Offer]>=1);
 for(int i=0;i<16;i++)regress.record(1u<<Fork,false,1);
 auto worse=regress;worse.loss[Fork]+=1;
 assert(!worse.safe(regress) && regress.extreme(true)==Fork);
 if(argc<2)return 0;
 std::ifstream input(std::string(argv[1])+"/study.txt");
 std::ifstream valid(std::string(argv[1])+"/validation.txt");
 std::vector<Game> hold;
 std::string row;
 while(std::getline(valid,row)){assert(g.parse(row));hold.push_back(g);}
 assert(hold.size()==64);
 Skills current,candidate;
 auto evaluate=[&](Net& model,Skills& stats){
  stats={};
  double sum=0;
  for(auto& game:hold)sum+=study(model,game,0,&stats).loss;
  return sum;
 };
 Net base=initial,trial=base;
 double best=evaluate(base,current);
 std::cout<<"mates before "<<current.matesSolved<<"/"<<current.n[Mate]<<" before "<<best<<"\n";
 int count=0,updates=0,batches=0;
 while(std::getline(input,row)){
  assert(g.parse(row));study(trial,g,.0001f,nullptr,&current);++count;
  if(count%64==0||input.peek()==EOF){
   ++batches;double loss=evaluate(trial,candidate);
   if(trial.valid()&&loss<best && candidate.safe(current)&&candidate.matesSolved>=current.matesSolved){current=candidate;best=loss;base=trial;++updates;}
   else trial=base;
  }
 }
 std::cout<<"mates after "<<current.matesSolved<<" "<<count<<" games "<<updates<<"/"<<batches<<" accepted, loss "<<best<<"\n";
 for(int i=0;i<SkillCount;i++)std::cout<<labels[i]<<" "<<current.hits[i]<<"/"<<current.n[i]<<" ";
 std::cout<<std::endl;
 assert(count>0 && updates>0);
}
