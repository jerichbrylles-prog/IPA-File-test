#include "../ChessAssistantPro/bulletdb.hpp"
#include <chrono>
#include <cstdlib>
#include <new>
static thread_local bool measuring;
static thread_local size_t allocations;
void *operator new(size_t n) {
  if (measuring)
    ++allocations;
  if (auto p = std::malloc(n ? n : 1))
    return p;
  throw std::bad_alloc();
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, size_t) noexcept { std::free(p); }

using namespace bullet;
extern "C" __declspec(dllexport) bool valid(const Header *ptr, size_t n) {
  return Table{ptr}.valid(n);
}
extern "C" __declspec(dllexport) uint64_t run(const Header *ptr,
                                              const char *fen, int prev,
                                              int capture, double time, int elo,
                                              float *policy, int *results,
                                              double *ms) {
  auto b = Board::fromFEN(fen);
  auto moves = b.generateLegalMoves();
  Last last{unpack(unsigned(prev)), bool(capture), prev >= 0};
  allocations = 0;
  measuring = true;
  auto start = std::chrono::steady_clock::now();
  Table t{ptr};
  auto c = t.pick(
      b, last, time, elo, moves, 7523,
      [](void *p, const Board &, Last, int, float *logits) {
        if (!p)
          return false;
        std::memcpy(logits, p, sizeof(float) * 4352);
        return true;
      },
      policy);
  *ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start)
            .count();
  measuring = false;
  results[2] = int(allocations);
  results[0] = c.level;
  results[1] = code(c.move);
  return exact(b, t.data<uint64_t>(4));
}
