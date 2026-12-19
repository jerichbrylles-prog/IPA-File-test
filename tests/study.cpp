#include "study.hpp"
#include <iostream>
#include <random>
#include <stdexcept>
using namespace study;
int main() {
    std::mt19937 rng(4);
    const auto u=[&](){return double(rng())/rng.max();};
    std::array<bool,80> effect{};
    for(int i=0;i<512;++i) {
        Observation o{
            30*u(),16*u(),u(),u(),u(),u(),u(),u(),
            20*u(),u(),u(),u(),u(),6*u(),3*u(),
            7*u(),6*u(),2*u()-1,7*u(),4*u(),u(),u(),u(),
            u(),u(),u(),u(),7*u(),u(),u(),u(),
            u(),u(),u(),
            60*u(),60*u(),900*u(),300*u(),5*u(),40*u(),
            u(),32*u(),u(),u(),u(),u(),u(),
            20*u(),5*u(),5+10*u(),u(),6*u(),6*u(),u(),u(),
            1600*u()-800,6*u(),12*u(),24*u(),u(),u()
        };
        const auto base=assess(o);
        for(int j=0;j<80;++j) {
            int id=201+j;
            const bool signedTerm=id==221 || id==241 || id==247 || id==276;
            const double upper=id==201?3:id==202?24:id==209?18:id==221?8:
                id==241 || id==242?60:id==243?1296:id==244?144:id==245?300:
                id==246?305:id==247?8:1;
            if(!std::isfinite(base[j]) || base[j]>upper || base[j]<(signedTerm?-upper:0))
                throw std::runtime_error("study bounds");
            // Intervene on each intermediate node and observe the final study score.
            const auto other=assess(o,id);
            for(double v:other) if(!std::isfinite(v)) throw std::runtime_error("nonfinite intervention");
            effect[j]=effect[j] || std::abs(other.back()-base.back())>1e-12;
        }
    }
    for(int j=0;j<80;++j) if(!effect[j]) {
        std::cerr<<"No downstream effect from E"<<201+j<<"\n";return 1;
    }
    Window history;
    std::array<bool,20> changed{};
    constexpr double caps[]={25,25,1,600,360000,1,1,600,600,1,5,1,.694,1,1,100,1,1,1,100};
    for(int step=0;step<512;++step) {
        Sample x;
        x.rank=step%6;x.style=step%12;x.loss=.3*u();x.complexity=u();x.force=u();
        x.target={.55,.2,.1,.08,.05,.02};
        const double skill=u();
        const auto base=history.assess(x,skill);
        for(int j=0;j<20;++j) {
            if(!std::isfinite(base[j]) || base[j]>caps[j]+1e-10 ||
               base[j]<-1e-10-((j==0||j==2||j==5)?caps[j]:0)) throw std::runtime_error("window bounds");
            const auto alt=history.assess(x,skill,j+281);
            changed[j]|=std::abs(alt.back()-base.back())>1e-12;
        }
        history.push(x);
    }
    for(bool hit:changed) if(!hit) throw std::runtime_error("no SRS effect");
    std::cout<<"E201-E300, 512 fixtures, 51200 bounds and interventions passed\n";
}
