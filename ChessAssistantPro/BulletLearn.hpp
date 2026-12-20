#pragma once
#include "bulletdb.hpp"
#include "BulletResponse.hpp"
#include <string_view>
namespace bullet::learn {
constexpr int N=36,H=12,D=8;
using Features=std::array<float,N>;
struct Example {
    Features x{};
    Patterns cues{};
    Lessons lesson{};
    float h[H]{},deep[D]{},logit=0, outcome=0;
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
// Residual softsign layer. Zero readouts preserve the old policy before learning.
struct Adapter {
    float hidden[D][H]{},actor[D]{},critic[D]{};
    constexpr Adapter(){
        for(int i=0;i<D;i++)for(int j=0;j<H;j++)
            hidden[i][j]=float((i*31+j*13+i*j*3)%29-14)/48.f;
    }
};
struct Net {
    float w[H][N]{}, policy[H]{}, result[H]{};
    Adapter residual{};
    Patterns pattern{};
    Lessons correction{};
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
        for(int i=0;i<D;i++){
            float z=0;
            for(int j=0;j<H;j++)z+=residual.hidden[i][j]*e.h[j];
            e.deep[i]=z/(1+std::abs(z));
            e.logit+=residual.actor[i]*e.deep[i];
            e.outcome+=residual.critic[i]*e.deep[i];
        }
        e.outcome=1.f/(1.f+std::exp(-e.outcome));
        return e;
    }
    Example basePrediction(const Board& b,Move m,const Board& child,int pieces,int lastTo,int replies=-1)const{
        auto e=eval(encode(b,m,child,pieces,lastTo));
        e.cues=patterns(b,m,child,pieces,e.x[17]!=0,e.x[26]!=0,e.x[27]!=0,replies);
        for(int i=0;i<PatternCount;++i)e.logit+=pattern[i]*e.cues[i];
        return e;
    }
    Example predict(const Board& b,Move m,const Board& child,int pieces,int lastTo,int replies=-1)const{
        auto e=basePrediction(b,m,child,pieces,lastTo,replies);
        e.logit+=responseAdjustment(response(b,m,child,e,lastTo));
        e.lesson=lessons(child,m,e.x[17]!=0,e.x[27]!=0,e.cues[RetreatToSafety]!=0,
                         pieces<=12,e.cues[MateNow]!=0);
        for(int i=0;i<LessonCount;++i)e.logit+=correction[i]*e.lesson[i];
        return e;
    }
    bool valid()const{
        for(float v:correction)if(!(std::abs(v)<=2))return false;
        for(float v:pattern)if(!(std::abs(v)<=6))return false;
        for(int i=0;i<D;i++){
            for(float v:residual.hidden[i])if(!(std::abs(v)<=12))return false;
            if(!(std::abs(residual.actor[i])<=12 && std::abs(residual.critic[i])<=12))return false;
        }
        for(int i=0;i<H;i++){
            for(float v:w[i])if(!(std::abs(v)<=12))return false;
            if(!(std::abs(policy[i])<=12 && std::abs(result[i])<=12))return false;
        }
        return true;
    }
};
Net snapshot();
void publish(const Net&);
// Accepted models from both earlier layouts are prefixes of this one. Do
// not carry partial gradients or validation scores across a format change.
inline bool restorePolicy(Net& output,const void* bytes,size_t n,const Patterns& seed={}){
    if(!bytes || (n!=sizeof(Net) && n!=offsetof(Net,correction) &&
       n!=offsetof(Net,pattern) && n!=offsetof(Net,residual)))return false;
    Net candidate{};
    candidate.pattern=seed;
    std::memcpy(&candidate,bytes,n);
    if(!candidate.valid())return false;
    output=candidate;
    return true;
}
// A skipped board is accepted only if a legal two-ply replay reproduces the FEN.
inline Last inferReply(const Board& before,const Board& now,int prior,Move* first=nullptr){
    if(first)*first={};
    Last result{};
    auto match=[&](const Board& parent,int piece){
        List replies;parent.generateInto(replies);
        for(auto m:replies){
            if(now.sq[m.from]!=EMPTY || !isColor(now.sq[m.to],parent.whiteToMove))continue;
            if(parent.makeMove(m).hash()!=now.hash())continue;
            result={m,parent.sq[m.to]!=EMPTY ||
                (pieceType(parent.sq[m.from])==1 && m.to==parent.epSquare),true};
            result.previousPiece=piece;
            return true;
        }
        return false;
    };
    if(before.whiteToMove!=now.whiteToMove)match(before,prior);
    else if(now.fullmove==before.fullmove+1){
        List moves;before.generateInto(moves);
        for(auto m:moves)if(now.sq[m.from]!=before.sq[m.from] &&
            match(before.makeMove(m),pieceType(before.sq[m.from]))){if(first)*first=m;break;}
    }
    return result;
}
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
// Single study writer. Each atomic entry packs a 32-bit fingerprint, count
// and twice the points scored. Skip saturated buckets instead of blocking play.
struct Repertoire {
    std::array<std::atomic<uint64_t>,65536> slots{};
    uint64_t sample(uint64_t key,unsigned points=3){
        const uint64_t tag=key&0xffffffff00000000ULL;
        for(unsigned j=0;j<4;j++){
            auto& cell=slots[(key+j)&65535];
            uint64_t row=cell.load(std::memory_order_relaxed);
            if(row && (row>>32)!=(tag>>32))continue;
            if(points<=2 && (row&65535)<32767){
                row=(row|tag)+1+(uint64_t(points)<<16);
                cell.store(row,std::memory_order_relaxed);
            }
            return row;
        }
        return 0;
    }
    static uint64_t replyKey(const Board& b,Move m,Last last){
        return mix(b.hash() ^ code(m) ^ (last.known?uint64_t(code(last.move))<<32:0));
    }
    static uint64_t structureKey(const Board& b,Move m){
        return mix(skeleton(b)^plan(b,m)^0xa71c5935ULL);
    }
    void observe(const Game& game){
        Board b=Game::start();Last last{};
        for(int i=0;i<std::min(game.count,20);++i){
            Move m=game.moves[i];
            unsigned points=unsigned(2*(b.whiteToMove?game.white:1-game.white));
            sample(replyKey(b,m,last),points);
            sample(structureKey(b,m),points);
            last.move=m;last.known=true;b=b.makeMove(m);
        }
    }
    double bias(const Board& b,Move m,Last last){
        auto quality=[](uint64_t row){
            double n=double(row&65535),points=double((row>>16)&65535);
            return (points-n)/(n+16.);
        };
        return quality(sample(replyKey(b,m,last)))+.6*quality(sample(structureKey(b,m)));
    }
};
inline Repertoire repertoire;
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
    int matesSolved=0;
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
// Short-lived situation signature. Only observed context, never a move label.
struct Situation {
    uint64_t position=0,pawns=0;
    int stage=0,piece=0,dest=0;
    bool white=false,check=false,capture=false;
    static Situation from(const Board& b,Last last){
        if(!last.known || last.move.to>=64 || !isColor(b.sq[last.move.to],!b.whiteToMove))return {};
        return {b.hash(),skeleton(b),phase(b),pieceType(b.sq[last.move.to]),last.move.to,
                b.whiteToMove,b.inCheck(),last.capture};
    }
    float similarity(const Board& b,Move previous,bool took)const{
        if(!piece || white!=b.whiteToMove || dest!=previous.to ||
           piece!=pieceType(b.sq[dest]) || capture!=took || check!=b.inCheck() || stage!=phase(b))return 0;
        if(position==b.hash())return 1;
        return pawns==skeleton(b)?.65f:.2f;
    }
};
// Utility-queue only. Retain a bounded window of situations, never live labels.
struct ReviewWindow {
    Situation entries[16]{};
    int age[16]{},next=0;
    void observe(Situation s){
        if(!s.piece)return;
        entries[next]=s;age[next]=64;next=(next+1)%16;
    }
    void advance(){for(int& n:age)if(n>0)--n;}
    float match(const Board& b,Move previous,bool took)const{
        float strength=0;
        for(int i=0;i<16;i++)if(age[i])
            strength=std::max(strength,entries[i].similarity(b,previous,took));
        return strength;
    }
};
// Advantage-weighted regression on archived actions. Discount distant results
// and shrink the effect of a single Bullet outcome (including time losses).
inline float reinforcement(float outcome,float baseline,int remaining){
    return std::clamp(std::exp(.38f*(outcome-baseline)/(1.f+.04f*remaining)),.72f,1.40f);
}
struct Metrics {
    double loss=0;
    int n=0,hits=0,similar=0,discounted=0,examplePly=0;
    float strongest=0;
    Move example{};
    int tactical=0,endings=0,mates=0;
};
inline Metrics study(Net& model,const Game& game,float rate,Skills* stats=nullptr,const Skills* focus=nullptr,const Situation* context=nullptr,const ReviewWindow* window=nullptr,const ReviewWindow* hard=nullptr){
    const int weak=focus?focus->extreme(true):-1;
    Metrics metric;Board b=Game::start();int last=-1;bool took=false;
    for(int t=0;t<game.count;t++){
        Move played=game.moves[t];List l;b.generateInto(l);
        Example a[256];int target=-1,best=0;
        int pieces=int(std::count_if(b.sq,b.sq+64,[](Piece p){return p!=EMPTY;}));
        for(int k=0;k<l.n;k++){
            auto m=l.items[k];
            if(code(m)==code(played))target=k;
            a[k]=model.predict(b,m,b.makeMove(m),pieces,last);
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
        unsigned mask=(stats||focus||rate>0)?themes(b,played,child,pieces,reply,y):0;
        if(stats){
            stats->record(mask,best==target,cost);
            if(mask&(1u<<Mate)){
                auto prediction=b.makeMove(l.items[best]);
                List escapes;prediction.generateInto(escapes);
                stats->matesSolved+=prediction.inCheck() && !escapes.n;
            }
        }
        ++metric.n;metric.hits+=best==target;
        if(rate>0){
            // Reduce imitation of punished loose pieces, retain the actual outcome target.
            bool punished=reply && reply->to==played.to && (mask&(1u<<Exposed)) && y==0;
            float emphasis=weak>=0 && (mask&(1u<<weak)) && y>=.5f?1.35f:1.f;
            // Only amplify recorded human responses, never a live prediction.
            metric.discounted+=punished;
            if((context || window || hard) && t>0 && y>=.5f && !punished){
                float similarity=window?window->match(b,game.moves[t-1],took):
                    context?context->similarity(b,game.moves[t-1],took):0.f;
                float priority=hard?hard->match(b,game.moves[t-1],took):0.f;
                similarity=std::max(similarity,priority);
                if(priority>0)emphasis+=.2f*priority;
                emphasis=std::min(1.65f,emphasis+.55f*similarity);
                if(similarity>0)++metric.similar;
                if(similarity>metric.strongest){
                    metric.strongest=similarity;metric.example=played;metric.examplePly=t+1;
                }
            }
            float baseline=0;
            for(int k=0;k<l.n;k++)baseline+=a[k].logit/sum*a[k].outcome;
            emphasis*=reinforcement(y,baseline,game.count-t-1);
            // A mistake selects a human lesson, never a label from our own move.
            // A rare finish or fork should survive a batch of routine opening plies.
            const bool mate=mask&(1u<<Mate);
            const bool tactic=mask&((1u<<Fork)|(1u<<Line)|(1u<<Defense));
            const bool ending=mask&(1u<<Ending);
            metric.tactical+=tactic;metric.endings+=ending;metric.mates+=mate;
            float focusGain=1.f;
            if(y>=.5f && !punished){
                if(mate)focusGain=2.f;
                else if(tactic || ending)focusGain=1.15f;
                if(hard && (tactic || ending || mate)){
                    for(int i=0;i<16;++i)if(hard->age[i] &&
                        hard->entries[i].stage==(ending?2:b.fullmove<=8?0:1)){
                        focusGain+=.25f;break;
                    }
                }
            }
            Net grad{};
            for(auto& row:grad.residual.hidden)for(float& v:row)v=0;
            for(int k=0;k<l.n;k++){
                auto& e=a[k];float err=(float(k==target)-e.logit/sum)*(punished?.25f:emphasis);
                for(int i=0;i<LessonCount;++i)grad.correction[i]+=err*e.lesson[i];
                for(int i=0;i<PatternCount;++i)grad.pattern[i]+=err*e.cues[i];
                float outcome=k==target?.15f*delta:0.f;
                float back[H]{};
                for(int r=0;r<D;r++){
                    const auto& layer=model.residual;
                    float ds=1-std::abs(e.deep[r]);
                    float dz=(err*layer.actor[r]+outcome*layer.critic[r])*ds*ds;
                    grad.residual.actor[r]+=err*e.deep[r];
                    grad.residual.critic[r]+=outcome*e.deep[r];
                    for(int j=0;j<H;j++){
                        grad.residual.hidden[r][j]+=dz*e.h[j];
                        back[j]+=dz*layer.hidden[r][j];
                    }
                }
                for(int i=0;i<H;i++){
                    float d=1-std::abs(e.h[i]);
                    float dz=(err*model.policy[i]+outcome*model.result[i]+back[i])*d*d;
                    for(int j=0;j<N;j++)grad.w[i][j]+=dz*e.x[j];
                    grad.policy[i]+=err*e.h[i];grad.result[i]+=outcome*e.h[i];
                }
            }
            // The archive response layer already accounts for correlated
            // contacts. Keep frequent features on a much smaller step than
            // rare, conclusive finishes to avoid amplifying the same check
            // through multiple overlapping signals in one 64-game trial.
            for(int i=0;i<PatternCount;++i){
                float lr=std::min(.015f,rate*(i==MateNow?150.f:.6f));
                model.pattern[i]=std::clamp(model.pattern[i]+lr*focusGain*grad.pattern[i],-6.f,6.f);
            }
            // An overlooked, successful human tactic gets extra practice in the
            // small correction layer only. Unchosen alternatives supply the
            // opposing gradients, including attractive but unsound checks.
            bool missed=best!=target && y>=.5f && !punished;
            for(int i=0;i<LessonCount;++i){
                float boost=missed && a[target].lesson[i] ? 1.4f : 1.f;
                float lr=std::min(.02f,rate*(i==MatingMove?180.f:1.2f));
                model.correction[i]=std::clamp(model.correction[i]+boost*lr*grad.correction[i],-2.f,2.f);
            }
            auto step=[&](float& v,float g){v=std::clamp(v+.01f*rate*g,-12.f,12.f);};
            for(int r=0;r<D;r++){
                step(model.residual.actor[r],grad.residual.actor[r]);
                step(model.residual.critic[r],grad.residual.critic[r]);
                for(int j=0;j<H;j++)step(model.residual.hidden[r][j],grad.residual.hidden[r][j]);
            }
            for(int i=0;i<H;i++){
                step(model.policy[i],grad.policy[i]);step(model.result[i],grad.result[i]);
                for(int j=0;j<N;j++)step(model.w[i][j],grad.w[i][j]);
            }
        }
        took=b.sq[played.to]!=EMPTY || (pieceType(b.sq[played.from])==1 && played.to==b.epSquare);
        last=played.to;b=child;
    }
    return metric;
}
}
