#include "../ChessAssistantPro/BulletReview.hpp"
#include "../ChessAssistantPro/bulletdb.mm"
#include <cassert>
#include <cstdio>
using namespace bullet;

static Move legal(const Board &b, const char *uci) {
  for (auto m : b.generateLegalMoves()) {
    m.toUCI();
    if (std::strcmp(m.uci, uci) == 0) return m;
  }
  std::abort();
}
static bool forcesTwo(const Board &b, const char *uci) {
  auto child = b.makeMove(legal(b, uci));
  Moves replies;
  child.generateInto(replies);
  int budget = 1000000;
  return finish(child, replies, 2, budget);
}
int main() {
  assert(learn::reinforcement(1,.5f,0)>learn::reinforcement(1,.5f,30));
  assert(learn::reinforcement(0,.5f,0)<1);
  auto start=learn::Game::start();
  auto e4=start.makeMove(legal(start,"e2e4"));
  auto sicilian=e4.makeMove(legal(e4,"c7c5"));
  for(auto parent:{start,e4}){
    Move first{};
    auto reply=learn::inferReply(parent,sicilian,1,&first);
    if(parent.whiteToMove)assert(code(first)==code(legal(start,"e2e4")));
    else assert(first.from==first.to);
    assert(reply.known && code(reply.move)==code(legal(e4,"c7c5")));
  }
  assert(!learn::inferReply(start,start,0).known);
  learn::Game game;
  assert(game.parse("B e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4 g8f6"));
  auto last=readLast("e2e4",false);
  auto context=learn::Situation::from(e4,last);
  assert(context.similarity(e4,last.move,false)==1);
  assert(context.similarity(sicilian,last.move,false)==0);
  assert(learn::Situation::from(e4,{}).piece==0);
  auto normal=learn::snapshot(),focused=normal;
  learn::study(normal,game,.0001f);
  learn::study(focused,game,.0001f,nullptr,nullptr,&context);
  assert(focused.valid() && normal.policy[0]!=focused.policy[0]);
  learn::ReviewWindow recent;
  recent.observe(context);
  recent.observe(learn::Situation::from(sicilian,readLast("c7c5",false)));
  auto trial=learn::snapshot();
  auto stats=learn::study(trial,game,.0001f,nullptr,nullptr,nullptr,&recent);
  assert(trial.residual.actor[0]!=0 && trial.residual.critic[0]!=0);
  assert(stats.n==8 && stats.similar==1 && stats.examplePly==2 && stats.strongest==1);
  assert(code(stats.example)==code(legal(e4,"c7c5")));
  for(int t=0;t<64;t++)recent.advance();
  assert(recent.match(e4,last.move,false)==0);
  for(int t=0;t<17;t++)recent.observe(context);
  assert(recent.match(e4,last.move,false)==1);
  learn::Game loose;
  assert(loose.parse("B e2e4 e7e5 g1f3 b8c6 f1c4 g8f6 c4f7 e8f7"));
  learn::Skills checkSkills;
  auto penalty=learn::study(trial,loose,.0001f,nullptr,&checkSkills);
  assert(penalty.discounted==1);
  learn::Priorities priorities;
  priorities.observe(start,learn::Topic::Routine,context);
  priorities.observe(e4,learn::Topic::Material,{});
  assert(priorities.hard.match(e4,last.move,false)==1);
  assert(priorities.weakest()==-1);
  for(int k=0;k<6;k++)priorities.observe(start,learn::Topic::Routine,{});
  assert(priorities.weakest()==0);
  learn::Duel duel;
  duel.begin(game);
  for(int i=0;i<260 && duel.games<2;i++)duel.step(normal,normal);
  assert(duel.games==2 && duel.wins==duel.losses && duel.wins+duel.losses+duel.draws+duel.capped==2);
  learn::Match match;
  auto parent=start;
  int repeats=0;
  for(int i=0;i<2;i++)for(auto uci:{"g1f3","g8f6","f3g1","f6g8"}){
    auto m=legal(parent,uci);auto next=parent.makeMove(m);
    repeats=match.record(parent,m,next,learn::Topic::Routine);parent=next;
  }
  assert(repeats==3 && match.side[1].moves==4);
  learn::repertoire.observe(game);
  assert(learn::repertoire.bias(e4,legal(e4,"c7c5"),last)>0);
  assert(learn::repertoire.bias(e4,legal(e4,"e7e5"),last)==0);
  assert(learn::repertoire.bias(start,legal(start,"e2e4"),{})<0);
  auto b = Board::fromFEN("5QQQ/8/2p5/1kP1Q3/4K3/p3B3/8/8 w - - 15 61");
  assert(forcesTwo(b, "g8b3"));
  assert(!forcesTwo(b, "e4d3"));
  assert(learn::review(b,legal(b,"e4d3"))==learn::Topic::Finish);
  assert(learn::review(b,legal(b,"g8b3"))==learn::Topic::Routine);
  auto hanging=Board::fromFEN("4k3/8/8/4n3/8/8/8/3QK3 w - - 0 1");
  assert(learn::review(hanging,legal(hanging,"d1d3"))==learn::Topic::Material);
  b = Board::fromFEN("rn6/1pp3p1/3b1Npk/p6r/3P1P1Q/7P/PP3KP1/R1B1R3 w - - 0 24");
  assert(forcesTwo(b, "h4g5"));
  b = Board::fromFEN("8/8/8/8/3N1k2/1K6/8/2q5 w - - 0 1");
  auto m = legal(b, "d4e2");
  assert(forkValue(b.makeMove(m),m) == 6);
  auto fork=normal.predict(b,m,b.makeMove(m),4,-1);
  assert(fork.cues[learn::DoubleAttack] && fork.cues[learn::MajorAttack]);
  assert(fork.lesson[learn::ForkContact] && fork.lesson[learn::RoyalFork]);
  assert(fork.lesson[learn::MinorFork] && fork.lesson[learn::EndFork]);
  auto trained=normal;
  trained.correction[learn::RoyalFork]=.5f;
  assert(std::abs(trained.predict(b,m,b.makeMove(m),4,-1).logit-fork.logit-.5f)<1e-5f);
  auto mirror=Board::fromFEN("2Q5/8/1k6/3n1K2/8/8/8/8 b - - 0 1");
  auto left=position::features(b),right=position::features(mirror);
  for(int i=0;i<position::Count;i++)assert(std::abs(left[i]+right[i])<1e-5f);
  assert(position::utility(b)==position::utility(mirror));
  auto now=std::chrono::steady_clock::now();
  position::Continuations limited{{},now,0};
  assert(limited.reply(b,2,1,-32000,32000)==0 && limited.stopped);
  position::Continuations test{{},now+std::chrono::seconds(1),500};
  auto mated=Board::fromFEN("7k/6Q1/5K2/8/8/8/8/8 b - - 0 1");
  assert(test.reply(mated,1,1,-32000,32000)==1-position::Continuations::mate);
  auto stale=Board::fromFEN("7k/5K2/6Q1/8/8/8/8/8 b - - 0 1");
  assert(test.reply(stale,1,1,-32000,32000)==0);
  // Two harmless knight cycles end in a draw even though a double pawn
  // push left a nominal en-passant target in the first snapshot.
  auto pushed=start.makeMove(legal(start,"e2e4"));
  assert(pushed.epSquare>=0);
  uint64_t repeated[]={pushed.repetitionHash(),pushed.repetitionHash()};
  // A fresh pawn push resets the reversible window.
  test.history=repeated;
  assert(test.reply(pushed,0,1,-32000,32000)==position::utility(pushed));
  assert(test.path[1]==repeated[0]);
  auto cycled=pushed;
  for(auto uci:{"g8f6","g1f3","f6g8","f3g1","g8f6","g1f3","f6g8","f3g1"})
    cycled=cycled.makeMove(legal(cycled,uci));
  assert(test.reply(cycled,2,1,-32000,32000)==0);
  test.history={};
  // The best checking move here mates. Verify the search itself
  // without relying on an opening entry or a trained score.
  auto finishNow=Board::fromFEN("7k/8/5KQ1/8/8/8/8/8 w - - 0 1");
  test.remaining=20000;
  assert(test.reply(finishNow,1,1,-32000,32000)==position::Continuations::mate-2);
  assert(!test.stopped);
  auto promoted=normal;
  promoted.pattern[learn::DoubleAttack]+=1;
  auto predicted=promoted.predict(b,m,b.makeMove(m),4,-1);
  assert(std::abs(predicted.logit-fork.logit-1.f)<1e-5f);
  auto pinned=Board::fromFEN("4r2k/8/8/8/8/8/4R1b1/4K3 w - - 0 1");
  int budget=24;
  assert(pinned.isAttacked(14,true) && recapture(pinned,14,4,budget)==0);
  auto unpinned=Board::fromFEN("7k/8/8/8/8/8/4R1b1/4K3 w - - 0 1");
  assert(recapture(unpinned,14,4,budget)==3);
  auto finishBoard=Board::fromFEN("rn6/1pp3p1/3b1Npk/p6r/3P1P1Q/7P/PP3KP1/R1B1R3 w - - 0 24");
  auto forced=finishBoard.makeMove(legal(finishBoard,"h4g5"));
  assert(forced.inCheck());
  budget=0;assert(forcingLoss(forced,0,budget)==0);
  budget=4800;assert(forcingLoss(forced,0,budget)==90);
  for(auto fen:{"7k/8/P7/8/8/8/8/1K6 w - - 0 1","1k6/8/8/8/8/p7/8/7K b - - 0 1"}){
    auto race=Board::fromFEN(fen);
    auto push=legal(race,race.whiteToMove?"a6a7":"a3a2");
    auto features=normal.predict(race,push,race.makeMove(push),3,-1);
    assert(features.cues[learn::OutsideSquare] && features.cues[learn::SixthOrSeventh]);
    auto passed=position::features(race.makeMove(push));
    assert(passed[position::Outside]==(race.whiteToMove?1.f:-1.f));
  }
  for (auto &phase : profiles)
    for (auto &row : phase) {
      unsigned transitions = 0;
      for (int j=481;j<523;++j) transitions += row[j];
      assert(transitions && transitions == row[0]);
    }
  std::printf("BulletDB mate, fork and %zu profile checks passed\n",3*std::size(profiles[0]));
}
