// Standalone human-choice audit. Run with a table, the original validation
// records and a separately sampled test file. Never update either policy.
#include "../ChessAssistantPro/bulletdb.mm"
#include <fstream>
#include <iostream>
#include <iterator>
#include <unordered_set>
using namespace bullet;
using namespace bullet::learn;

namespace {
struct Sample {
    Skill skill;
    int cap;
    int n=0,before=0,after=0,sameTheme=0,selectedMates=0;
    std::unordered_set<uint64_t> seen{};
};
void run(const Table& table,const char* file,bool expanded,const Net& prior,std::ostream* trace){
    const auto net=snapshot();
    Sample groups[]={{Mate,100},{Fork,500},{Defense,5000},{Ending,5000}};
    std::ifstream in(file);
    if(!in)throw std::runtime_error("Cannot read records");
    std::string line;
    int games=0;
    while(std::getline(in,line)){
        Game game;
        if(!game.parse(line))throw std::runtime_error("Invalid human record");
        ++games;
        Board b=Game::start();
        Last last{};
        for(int t=0;t<game.count;++t){
            auto human=game.moves[t];
            auto child=b.makeMove(human);
            int pieces=int(std::count_if(b.sq,b.sq+64,[](Piece p){return p!=EMPTY;}));
            const Move* reply=t+1<game.count?&game.moves[t+1]:nullptr;
            auto mask=themes(b,human,child,pieces,reply,b.whiteToMove?game.white:1-game.white);
            if(trace){
                auto example=net.predict(b,human,child,pieces,last.known?last.move.to:-1);
                *trace << int(example.cues[MateNow]) << int(example.lesson[ForkContact])
                       << int(bool(mask&(1u<<Defense))) << int(bool(mask&(1u<<Ending))) << '\n';
            }
            bool score[4]{},needed=false;
            for(int i=0;i<4;++i){
                auto& s=groups[i];
                if(!(mask&(1u<<s.skill)))continue;
                if(expanded && (s.n>=s.cap || !s.seen.insert(b.hash()).second))continue;
                score[i]=needed=true;
            }
            if(needed){
                auto legal=b.generateLegalMoves();
                float base=-1e30f,plus=-1e30f;
                Move a{},z{};
                for(auto m:legal){
                    auto next=b.makeMove(m);
                    int to=last.known?last.move.to:-1;
                    auto old=prior.basePrediction(b,m,next,pieces,to);
                    auto cur=net.predict(b,m,next,pieces,to);
                    if(old.logit>base){base=old.logit;a=m;}
                    if(cur.logit>plus){plus=cur.logit;z=m;}
                }
                auto picked=b.makeMove(z);
                auto tags=themes(b,z,picked,pieces,nullptr,.5f);
                for(int i=0;i<4;++i)if(score[i]){
                    auto& s=groups[i];++s.n;
                    if(s.skill==Mate){
                        s.before+=mates(b.makeMove(a));s.after+=mates(picked);
                        auto choice=table.pick(b,last,60,2600,legal,73,nullptr,nullptr);
                        if(!choice.level)throw std::runtime_error("No mate candidate");
                        s.selectedMates+=mates(b.makeMove(choice.move));
                    }else{
                        s.before+=code(a)==code(human);s.after+=code(z)==code(human);
                        if(s.skill!=Ending)s.sameTheme+=(tags&(1u<<s.skill))!=0;
                    }
                }
            }
            last={human,victim(b,human)!=0,true};
            b=child;
        }
    }
    std::cout<<(expanded?"expanded":"legacy")<<" games "<<games<<"\n";
    for(auto& s:groups){
        if(expanded && s.n!=s.cap)throw std::runtime_error("Insufficient samples");
        std::cout<<labels[s.skill]<<" n="<<s.n<<" prior="<<s.before<<" new="<<s.after;
        if(s.skill==Mate)std::cout<<" selector="<<s.selectedMates;
        else if(s.skill!=Ending)std::cout<<" same-theme="<<s.sameTheme;
        std::cout<<"\n";
    }
}
}
int main(int argc,char** argv){
    if(argc<4 || argc>6)return 1;
    std::ifstream f(argv[1],std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(f)),{});
    Table table{reinterpret_cast<const Header*>(data.data())};
    if(!table.valid(data.size()))return 2;
    auto prior=snapshot();
    if(argc>=5 && std::string_view(argv[4])!="-"){
        std::ifstream model(argv[4],std::ios::binary);
        Net loaded{};
        model.read(reinterpret_cast<char*>(&loaded),sizeof(loaded));
        if(!model || model.peek()!=EOF || !loaded.valid())return 3;
        publish(loaded);
    }
    std::ofstream trace;
    if(argc==6){
        trace.open(argv[5]);
        if(!trace)return 4;
    }
    run(table,argv[2],false,prior,nullptr);
    run(table,argv[3],true,prior,argc==6?&trace:nullptr);
    if(argc==6 && !trace.flush())return 4;
}
