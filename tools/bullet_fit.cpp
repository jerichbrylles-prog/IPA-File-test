#include "../ChessAssistantPro/BulletLearn.hpp"
#include <fstream>
#include <iostream>
#include <iomanip>
using namespace bullet::learn;
int main(int argc,char** argv){
 if(argc!=2)return 1;
 std::ifstream src(argv[1]);std::ofstream more("study.txt"),check("validation.txt");
 Net net;net.init();int n=0,plies=0;std::string s;
 while(std::getline(src,s)){
   Game g;if(!g.parse(s))return 2;
   ++n;
   if(n<=6000)plies+=study(net,g,n<=3000?.005f:.0015f).n;
   else if(n<=6064)check<<s<<"\n";
   else more<<s<<"\n";
 }
 if(n<6100||!net.valid())return 3;
 std::ofstream out("BulletWeights.inc");out<<std::scientific<<std::setprecision(9)<<"static constexpr Net initial={ {\n";
 for(auto& row:net.w){out<<"{";for(float v:row)out<<v<<"f,";out<<"},\n";}
 out<<"},{";for(float v:net.policy)out<<v<<"f,";
 out<<"},{";for(float v:net.result)out<<v<<"f,";
 out<<"}};\n";std::cout<<n<<" "<<plies<<"\n";
}
