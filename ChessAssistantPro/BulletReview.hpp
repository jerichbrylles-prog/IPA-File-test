#pragma once
#include "BulletLearn.hpp"

namespace bullet::learn {
// Paired policy games, separate from training. Stop unresolved games at the cap.
struct Duel {
    static constexpr int limit=128;
    Board start{},board{};
    uint64_t history[limit+1]{};
    int ply=0,last=-1,games=0,wins=0,losses=0,draws=0,capped=0;
    bool ready=false;
    void begin(const Game& game){
        *this={};
        start=Game::start();
        for(int t=0;t<std::min(8,game.count-1);++t)start=start.makeMove(game.moves[t]);
        board=start;ready=true;
    }
    bool valid()const{
        return games>=0 && games<=2 && ply>=0 && ply<=limit && last>=-1 && last<64 &&
            (!ready || (start.validPosition() && board.validPosition()));
    }
    void step(const Net& current,const Net& trial){
        if(!ready || games>=2)return;
        auto hash=board.repetitionHash();
        int repeats=1+int(std::count(history,history+ply,hash));
        history[ply]=hash;
        auto moves=board.generateLegalMoves();
        auto result=board.terminal(repeats,moves);
        bool candidate=board.whiteToMove==(games==0);
        if(result!=Terminal::None || ply==limit){
            if(result==Terminal::Checkmate){if(candidate)++losses;else ++wins;}
            else if(result==Terminal::None)++capped;
            else ++draws;
            ++games;board=start;ply=0;last=-1;
            return;
        }
        auto& model=candidate?trial:current;
        float best=-1e30f;
        Move pick=moves.front();
        int pieces=int(std::count_if(board.sq,board.sq+64,[](Piece p){return p!=EMPTY;}));
        for(auto m:moves){
            auto child=board.makeMove(m);
            auto e=model.eval(encode(board,m,child,pieces,last));
            float score=e.logit+e.outcome;
            if(score>best){best=score;pick=m;}
        }
        last=pick.to;board=board.makeMove(pick);++ply;
    }
};

// Reassess the choices actually observed. A capture may be intentional, so
// this is a review priority and never a target to imitate or a proved error.
struct Priorities {
    ReviewWindow hard{};
    Situation pending{};
    int risks[3]{},positions[3]{};
    void observe(const Board& b,Topic topic,Situation next){
        int stage=phase(b);
        if(positions[stage]>=10000){positions[stage]/=2;risks[stage]/=2;}
        ++positions[stage];
        if(topic!=Topic::Routine){
            ++risks[stage];
            // The board BEFORE the flagged decision, not the engine suggestion.
            if(pending.position==b.hash())hard.observe(pending);
        }
        pending=next;
    }
    int weakest()const{
        int result=-1;
        for(int i=0;i<3;i++)if(positions[i]>=8 && risks[i] &&
            (result<0 || risks[i]*positions[result]>risks[result]*positions[i]))result=i;
        return result;
    }
};
struct Match {
    struct Side {
        int moves=0,checks=0,captures=0,risks=0,misses=0;
        int activity()const{return moves>=5?(checks+captures)*100/moves:-1;}
    } side[2]{};
    uint64_t history[256]{};
    int length=0;
    int record(const Board& before,Move m,const Board& after,Topic topic){
        auto& s=side[before.whiteToMove?0:1];
        ++s.moves;s.checks+=after.inCheck();
        s.captures+=before.sq[m.to]!=EMPTY || (pieceType(before.sq[m.from])==1 && m.to==before.epSquare);
        s.risks+=topic==Topic::Material || topic==Topic::Defeat;
        s.misses+=topic==Topic::Finish;
        if(!length)history[length++]=before.repetitionHash();
        if(!after.halfmove)length=0;
        if(length==256){std::move(history+1,history+256,history);--length;}
        history[length++]=after.repetitionHash();
        return int(std::count(history,history+length,history[length-1]));
    }
};
}
