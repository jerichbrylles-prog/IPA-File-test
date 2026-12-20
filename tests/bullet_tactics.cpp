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
  for (auto &phase : profiles)
    for (auto &row : phase) {
      unsigned transitions = 0;
      for (int j=481;j<523;++j) transitions += row[j];
      assert(transitions && transitions == row[0]);
    }
  std::puts("BulletDB mate, fork and 60 profile checks passed");
}
