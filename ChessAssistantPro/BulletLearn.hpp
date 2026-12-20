#pragma once
#include "bulletdb.hpp"
#include <string_view>
namespace bullet::learn {
constexpr int N=36,H=12;
using Features=std::array<float,N>;
struct Example {
    Features x{};
    float h[H]{},logit=0, outcome=0;
};
inline Features encode(const Board& b,Move m,const Board& child,int pieces,int lastTo){
    Features x{};
    int p=pieceType(b.sq[m.from]),v=pieceType(b.sq[m.to]);
    if(p==1 && m.to==b.epSquare)v=1;
    x[p]=1;x[7+v]=1;x[0]=1;
    int dst=b.whiteToMove?m.to:m.to^56,src=b.whiteToMove?m.from:m.from^56;
    x[13]=float(dst/8)/7;x[14]=float(src/8)/7;
    x[15]=float(std::abs(2*(dst%8)-7))/7;
    x[16]=float(dist(src,dst))/7;
    x[17]=child.inCheck();x[18]=m.to==lastTo;x[19]=b.inCheck();
    x[20]=float(pieces)/32;x[21]=pieces<=12;x[22]=b.fullmove<=8;
    x[23]=m.promo==5;x[24]=p==6 && dist(src,dst)==2;
    x[25]=b.isAttacked(m.from,!b.whiteToMove);
    x[26]=child.isAttacked(m.to,!b.whiteToMove);
    x[27]=child.isAttacked(m.to,b.whiteToMove);
    x[28]=float(dist(m.to,child.findKing(!b.whiteToMove)))/7;
    x[29]=float(dist(m.to,child.findKing(b.whiteToMove)))/7;
    x[30]=p==1 && b.isPassedPawn(m.from);
    x[31]=float((dst/8)-(src/8))/7;
    x[32]=float(dst%8)/7;x[33]=float(src%8)/7;
    x[34]=v!=0;x[35]=m.promo!=0;
    return x;
}
struct Net {
    float w[H][N]{}, policy[H]{}, result[H]{};
    void init(){
        unsigned seed=123;
        auto randWeight=[&](){seed=1664525u*seed+1013904223u;return (float(seed>>8)/16777216.f-.5f)*.48f;};
        for(int i=0;i<H;i++){
            for(auto &v:w[i])v=randWeight();
            policy[i]=randWeight();result[i]=randWeight();
        }
    }
    Example eval(Features x)const{
        Example e;e.x=x;
        for(int i=0;i<H;i++){
            float z=0;
            for(int j=0;j<N;j++)z+=x[j]*w[i][j];
            e.h[i]=z/(1+std::abs(z));
            e.logit+=e.h[i]*policy[i];e.outcome+=e.h[i]*result[i];
        }
        e.outcome=1.f/(1.f+std::exp(-e.outcome));
        return e;
    }
    bool valid()const{
        for(int i=0;i<H;i++){
            for(float v:w[i])if(!(std::abs(v)<=12))return false;
            if(!(std::abs(policy[i])<=12 && std::abs(result[i])<=12))return false;
        }
        return true;
    }
};
Net snapshot();
void publish(const Net&);
struct List{
    Move items[256];int n=0;
    Move* begin(){return items;} Move* end(){return items+n;}
    void push_back(Move m){if(n<256)items[n++]=m;}
};
struct Game{
    Move moves[400];int count=0;float white=.5f;
    static Board start(){return Board::fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");}
    bool parse(std::string_view row){
        count=0;
        if(row.size()<3||row.size()>2402||row[1]!=' '||std::string_view("WBD").find(row[0])==row.npos)return false;
        white=row[0]=='W'?1.f:row[0]=='B'?0.f:.5f;
        row.remove_prefix(2);Board b=start();
        while(!row.empty()){
            auto k=row.find(' ');auto token=row.substr(0,k);
            if(count>=400||token.size()<4||token.size()>5)return false;
            List l;b.generateInto(l);bool ok=false;
            for(int j=0;j<l.n;j++){
                auto m=l.items[j];m.toUCI();
                if(token==m.uci){moves[count++]=m;b=b.makeMove(m);ok=true;break;}
            }
            if(!ok)return false;
            if(k==row.npos)break;
            row.remove_prefix(k+1);
        }
        return count>=8;
    }
};
enum class Topic { Routine, Material, Finish, Defeat };
Topic review(const Board&,Move);
inline int phase(const Board& b){
    int n=int(std::count_if(b.sq,b.sq+64,[](Piece p){return p!=EMPTY;}));
    return n<=12?2:b.fullmove<=8?0:1;
}
// Extract only a theme from a live board. The examples come from human records.
inline bool matches(const Game& game,int stage,int piece,Topic topic){
    auto b=Game::start();
    if(game.white==.5f)return false;
    for(int t=0;t<game.count;t++){
        auto m=game.moves[t];
        auto child=b.makeMove(m);
        if((game.white==1)==b.whiteToMove && phase(b)==stage){
            if(topic==Topic::Finish || topic==Topic::Defeat){
                if(child.inCheck() && t+5>=game.count)return true;
            }else if(pieceType(b.sq[m.from])==piece &&
                     (topic!=Topic::Material || b.isAttacked(m.from,!b.whiteToMove)) &&
                     (!child.isAttacked(m.to,child.whiteToMove)||child.isAttacked(m.to,b.whiteToMove)))return true;
        }
        b=child;
    }
    return false;
}
// Overlapping labels on recorded moves only. None of this runs in live scoring.
enum Skill {Pawn,Knight,Bishop,Rook,Queen,King,Attack,Defense,Center,Fork,Line,
            Exposed,Trapped,Offer,Mate,Stalemate,Draw,Ending,SkillCount};
inline constexpr const char* labels[]={"pawn","knight","bishop","rook","queen","king",
    "attack","defense","center","fork","pin/skewer","loose","trapped","winning offer",
    "mate","stalemate","draw","ending"};
static_assert(std::size(labels)==SkillCount);
inline unsigned themes(const Board& b,Move m,const Board& child,int pieces,const Move* reply,float y){
    const bool us=b.whiteToMove;
    const int p=pieceType(b.sq[m.from]);
    const auto flags=child.motifs(m.to,us);
    unsigned mask=1u<<(p-1);
    auto tag=[&](Skill k,bool yes){if(yes)mask|=1u<<k;};
    tag(Attack,child.inCheck()||dist(m.to,child.findKing(!us))<=2);
    tag(Defense,b.inCheck()||(b.isAttacked(m.from,!us)&&!child.isAttacked(m.to,!us)));
    for(int i:{27,28,35,36})
        if(m.to==i||child.attackCount(i,us)>b.attackCount(i,us)){tag(Center,true);break;}
    tag(Fork,flags&Board::Fork);tag(Line,flags&(Board::Pin|Board::Skewer));
    tag(Exposed,flags&Board::Hanging);tag(Trapped,flags&Board::Trapped);
    tag(Ending,pieces<=12);tag(Draw,y==.5f);
    if(reply){
        constexpr int value[]={0,1,3,3,5,9,0};
        tag(Offer,y==1 && reply->to==m.to && value[p]>value[pieceType(b.sq[m.to])]);
    }else{
        List moves;child.generateInto(moves);
        if(!moves.n)tag(child.inCheck()?Mate:Stalemate,true);
    }
    return mask;
}
struct Skills {
    int n[SkillCount]{},hits[SkillCount]{};
    double loss[SkillCount]{};
    void record(unsigned mask,bool hit,double cost){
        for(int i=0;i<SkillCount;i++)if(mask&(1u<<i)){
            ++n[i];hits[i]+=hit;loss[i]+=cost;
        }
    }
    int extreme(bool weak)const{
        int k=-1;
        for(int i=0;i<SkillCount;i++)if(n[i]>=16 &&
            (k<0 || (weak?hits[i]*n[k]<hits[k]*n[i]:hits[i]*n[k]>hits[k]*n[i])))k=i;
        return k;
    }
    bool safe(const Skills& base)const{
        for(int i=0;i<SkillCount;i++)if(n[i]!=base.n[i] ||
            (n[i]>=16 && loss[i]>base.loss[i]+.04*n[i]))return false;
        return true;
    }
};
struct Metrics {double loss=0;int n=0,hits=0;};
inline Metrics study(Net& model,const Game& game,float rate,Skills* stats=nullptr,const Skills* focus=nullptr){
    const int weak=focus?focus->extreme(true):-1;
    Metrics metric;Board b=Game::start();int last=-1;
    for(int t=0;t<game.count;t++){
        Move played=game.moves[t];List l;b.generateInto(l);
        Example a[256];int target=-1,best=0;
        int pieces=int(std::count_if(b.sq,b.sq+64,[](Piece p){return p!=EMPTY;}));
        for(int k=0;k<l.n;k++){
            auto m=l.items[k];
            if(code(m)==code(played))target=k;
            a[k]=model.eval(encode(b,m,b.makeMove(m),pieces,last));
            if(a[k].logit>a[best].logit)best=k;
        }
        if(target<0)return {};
        float sum=0,peak=a[best].logit;
        for(int k=0;k<l.n;k++){a[k].logit=std::exp(a[k].logit-peak);sum+=a[k].logit;}
        float y=b.whiteToMove?game.white:1-game.white;
        float delta=y-a[target].outcome;
        double cost=-std::log(std::max(1e-20f,a[target].logit/sum))+.1*delta*delta;
        metric.loss+=cost;
        auto child=b.makeMove(played);
        const auto* reply=t+1<game.count?&game.moves[t+1]:nullptr;
        unsigned mask=(stats||focus)?themes(b,played,child,pieces,reply,y):0;
        if(stats)stats->record(mask,best==target,cost);
        ++metric.n;metric.hits+=best==target;
        if(rate>0){
            // Reduce imitation of punished loose pieces, retain the actual outcome target.
            bool punished=reply && reply->to==played.to && (mask&(1u<<Exposed)) && y==0;
            float emphasis=weak>=0 && (mask&(1u<<weak)) && y>=.5f?1.35f:1.f;
            Net grad{};
            for(int k=0;k<l.n;k++){
                auto& e=a[k];float err=(float(k==target)-e.logit/sum)*(punished?.25f:emphasis);
                float outcome=k==target?.15f*delta:0.f;
                for(int i=0;i<H;i++){
                    float d=1-std::abs(e.h[i]);
                    float dz=(err*model.policy[i]+outcome*model.result[i])*d*d;
                    for(int j=0;j<N;j++)grad.w[i][j]+=dz*e.x[j];
                    grad.policy[i]+=err*e.h[i];grad.result[i]+=outcome*e.h[i];
                }
            }
            auto step=[&](float& v,float g){v=std::clamp(v+rate*g,-12.f,12.f);};
            for(int i=0;i<H;i++){
                step(model.policy[i],grad.policy[i]);step(model.result[i],grad.result[i]);
                for(int j=0;j<N;j++)step(model.w[i][j],grad.w[i][j]);
            }
        }
        last=played.to;b=child;
    }
    return metric;
}
}
