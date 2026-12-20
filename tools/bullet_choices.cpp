#include "../ChessAssistantPro/BulletLearn.hpp"
#include "../ChessAssistantPro/BulletResponse.hpp"
#include <fstream>
#include <iostream>
using namespace bullet::learn;
namespace bullet::learn {
#include "../ChessAssistantPro/BulletWeights.inc"
}
int main(int argc,char** argv){
    if(argc!=3)return 1;
    std::ifstream archive(argv[1]);
    std::ofstream out(argv[2],std::ios::binary);
    std::string row;
    int games=0,samples=0;
    while(std::getline(archive,row)){
        Game g;
        if(!g.parse(row))return 2;
        auto b=Game::start();
        for(int t=0;t<g.count;++t){
            auto actual=g.moves[t];
            if((games+t)%4==0){
                List l;b.generateInto(l);
                int target=-1;
                for(int i=0;i<l.n;++i)if(bullet::code(l.items[i])==bullet::code(actual))target=i;
                if(target<0)return 3;
                int last=t?g.moves[t-1].to:-1;
                int pieces=int(std::count_if(b.sq,b.sq+64,[](auto x){return x!=cap::EMPTY;}));
                if(l.n>1 && l.n<=64){
                    out.put(char(l.n));out.put(char(target));
                    for(auto m:l){
                        auto child=b.makeMove(m);
                        auto e=initial.basePrediction(b,m,child,pieces,last);
                        auto v=response(b,m,child,e,last);
                        out.write(reinterpret_cast<const char*>(&e.logit),sizeof(float));
                        char packed[inputs];
                        for(int j=0;j<inputs;++j)packed[j]=char(std::clamp(int(std::round(v[j]*120)), -120,120));
                        out.write(packed,inputs);
                    }
                    ++samples;
                }
            }
            b=b.makeMove(actual);
        }
        if(++games%5000==0)std::cout<<games<<" games\n"<<std::flush;
    }
    std::cout<<games<<" games, "<<samples<<" samples, "<<inputs<<" features\n";
    return samples && out?0:4;
}
