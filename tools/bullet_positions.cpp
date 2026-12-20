#include "../ChessAssistantPro/BulletLearn.hpp"
#include "../ChessAssistantPro/BulletPosition.hpp"
#include <fstream>
#include <iostream>
using namespace bullet;
int main(int argc,char** argv){
    if(argc!=3)return 1;
    std::ifstream in(argv[1]);std::ofstream out(argv[2],std::ios::binary);
    if(!in || !out)return 2;
    std::string row;
    int games=0,positions=0;
    while(std::getline(in,row)){
        learn::Game game{};
        if(!game.parse(row))return 3;
        Board b=learn::Game::start();
        for(int t=0;t<game.count;t++){
            // Vary parity, drop the final two plies and very early openings.
            if(t>=12 && t+2<game.count && (t+games)%5==0){
                auto features=position::features(b);
                out.write(reinterpret_cast<const char*>(features.data()),sizeof(features));
                out.write(reinterpret_cast<const char*>(&game.white),sizeof(game.white));
                ++positions;
            }
            b=b.makeMove(game.moves[t]);
        }
        ++games;
    }
    std::cout<<games<<" games, "<<positions<<" observations, "<<position::Count<<" features\n";
    return positions>0 && out?0:4;
}
