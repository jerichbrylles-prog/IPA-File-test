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
