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
 if(argc<2)return 0;
 std::ifstream input(std::string(argv[1])+"/study.txt");
 std::ifstream valid(std::string(argv[1])+"/validation.txt");
 std::vector<Game> hold;
 std::string row;
 while(std::getline(valid,row)){assert(g.parse(row));hold.push_back(g);}
 assert(hold.size()==64);
 auto evaluate=[&](Net& model){
  double sum=0;
  for(auto& game:hold)sum+=study(model,game,0).loss;
  return sum;
 };
 Net base=initial,trial=base;
 double best=evaluate(base);
 std::cout<<"before "<<best<<"\n";
 int count=0,updates=0,batches=0;
 while(std::getline(input,row)){
  assert(g.parse(row));study(trial,g,.0008f);++count;
  if(count%64==0||input.peek()==EOF){
   ++batches;double loss=evaluate(trial);
   if(trial.valid()&&loss<best){best=loss;base=trial;++updates;}
   else trial=base;
  }
 }
 std::cout<<count<<" games "<<updates<<"/"<<batches<<" accepted, loss "<<best<<"\n";
 assert(count>0 && updates>0);
}
