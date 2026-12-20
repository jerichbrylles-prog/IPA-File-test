#pragma once
#include "CAPChessBoard.hpp"
#include <array>
#include <atomic>
#include <span>
namespace bullet {
using namespace cap;
struct Header {
  char magic[4];
  uint32_t version, bytes, crc, offset[5], count[5], reserved[2];
};
struct Slot {
  uint16_t code, weight, mask;
};
template <int N> struct Row {
  uint64_t key;
  Slot top[N];
};
static_assert(sizeof(Header) == 64 && sizeof(Row<4>) == 32 &&
              sizeof(Row<6>) == 48);
constexpr unsigned heatSize = 6 * 8 * 8 * 9 * 3 * 64;
inline uint64_t mix(uint64_t x) {
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}
inline int band(double s) { return s < 0 ? 3 : s > 45 ? 0 : s >= 15 ? 1 : 2; }
inline int bucket(int e) { return e < 2000 ? 0 : e < 2500 ? 1 : 2; }
inline uint16_t code(Move m) {
  return uint16_t(m.from + 64 * m.to + 4096 * m.promo);
}
inline Move unpack(unsigned x) {
  return {uint8_t(x & 63), uint8_t(x >> 6 & 63), uint8_t(x >> 12 & 7)};
}
inline uint64_t exact(const Board &b, const uint64_t *z) {
  uint64_t h = b.whiteToMove ? z[780] : 0;
  for (int i = 0; i < 64; i++)
    if (auto p = b.sq[i])
      h ^= z[64 * (2 * (pieceType(p) - 1) + isWhite(p)) + i];
  for (int i = 0; i < 4; i++)
    if (b.castling & (1 << i))
      h ^= z[768 + i];
  if (b.epSquare >= 0)
    for (int dx : {-1, 1}) {
      int i = b.epSquare + (b.whiteToMove ? -8 : 8) + dx;
      if (i >= 0 && i < 64 && std::abs(i % 8 - b.epSquare % 8) == 1 &&
          b.sq[i] == (b.whiteToMove ? W_PAWN : B_PAWN)) {
        h ^= z[772 + b.epSquare % 8];
        break;
      }
    }
  return h;
}
struct Last {
  Move move{};
  bool capture = false, known = false;
  int previousPiece = 0;
  int profile = -1;
  int pressure=-1;
  uint16_t avoidOpening = 0;
  std::span<const uint64_t> history{};
  bool uiThread=false;
};
inline uint64_t patch(const Board &b, Last l, int center, int r, int role) {
  uint64_t h = 1 + pieceType(b.sq[l.move.to]) + 8 * l.capture +
               16 * b.inCheck() + 32 * role + 128 * r + 512 * b.whiteToMove;
  for (int y = center / 8 - r; y <= center / 8 + r; y++)
    for (int x = center % 8 - r; x <= center % 8 + r; x++)
      h = h * 1099511628211ULL +
          ((unsigned(x) < 8 && unsigned(y) < 8) ? int(b.sq[y * 8 + x]) : 16);
  return mix(h);
}
inline uint64_t skeleton(const Board &b) {
  uint64_t w = 0, k = 0;
  int bal = 0;
  for (int i = 0; i < 64; i++) {
    if (b.sq[i] == W_PAWN)
      w |= 1ULL << i;
    if (b.sq[i] == B_PAWN)
      k |= 1ULL << i;
    bal += isWhite(b.sq[i]) - isBlack(b.sq[i]);
  }
  auto q = [](int i) { return (i % 8 >= 4) + 2 * (i >= 32); };
  return mix(mix(w) ^ mix(k + 1) ^
             uint64_t(q(b.findKing(true)) + 4 * q(b.findKing(false)) +
                      16 * (3 + std::clamp(bal, -3, 3)) + 128 * b.whiteToMove));
}
inline int dist(int a, int b) {
  return std::max(std::abs(a % 8 - b % 8), std::abs(a / 8 - b / 8));
}
inline int heat(const Board &b, Move m, int clock) {
  int delta = 8;
  const bool us = b.whiteToMove;
  for (int i = 0; i < 64; i++)
    if (b.sq[i] == (us ? W_PAWN : B_PAWN) && b.isPassedPawn(i))
      delta = std::min(delta, std::abs(m.to % 8 - i % 8));
  int n = (pieceType(b.sq[m.from]) - 1) * 8 + dist(m.to, b.findKing(us));
  n = n * 8 + dist(m.to, b.findKing(!us));
  return ((n * 9 + delta) * 3 + clock) * 64 + (us ? m.to : m.to ^ 56);
}
inline uint16_t relative(Move m, int center) {
  int dx = m.from % 8 - center % 8, dy = m.from / 8 - center / 8;
  if (std::abs(dx) > 2 || std::abs(dy) > 2 || m.promo)
    return code(m);
  return uint16_t(
      32768 + dx + 2 + 5 * (dy + 2) +
      25 * (7 + m.to % 8 - m.from % 8 + 15 * (7 + m.to / 8 - m.from / 8)));
}
inline uint16_t plan(const Board &b, Move m) {
  return uint16_t(pieceType(b.sq[m.from]) * 64 + m.to + 512 * m.promo);
}
struct Choice {
  Move move{};
  int level = 0;
};
using Policy = bool (*)(void *, const Board &, Last, int, float *);
// The host can also supply raw UCI plus capture metadata from its preceding
// board.
inline Last readLast(const char *uci, bool captured) {
  if (!uci)
    return {};
  auto square = [](const char *p) { return p[0] - 'a' + 8 * (p[1] - '1'); };
  for (int i : {0, 2})
    if (uci[i] < 'a' || uci[i] > 'h' || uci[i + 1] < '1' || uci[i + 1] > '8')
      return {};
  if (uci[4] && (uci[5] || !std::strchr("qrbn", uci[4])))
    return {};
  return {{uint8_t(square(uci)), uint8_t(square(uci + 2)), 0}, captured, true};
}
struct Table {
  const Header *h = nullptr;
  template <class T> const T *data(int i) const {
    return reinterpret_cast<const T *>(reinterpret_cast<const char *>(h) +
                                       h->offset[i]);
  }
  bool valid(size_t size) const;
  Choice fromFEN(const char *fen, const char *lastMoveUCI, bool captured,
                 double remainingClockSec, int elo,
                 std::span<const Move> legalMoves, uint64_t seed, Policy policy,
                 void *context) const {
    if (!fen || std::strlen(fen) > 128)
      return {};
    const Board b = Board::fromFEN(fen);
    if (!b.validPosition())
      return {};
    return pick(b, readLast(lastMoveUCI, captured), remainingClockSec, elo,
                legalMoves, seed, policy, context);
  }
  Choice pick(const Board &, Last, double, int, std::span<const Move>, uint64_t,
              Policy, void *) const;
};
enum class EngineMode : int { Stockfish, Maia, BulletDB };
#ifdef __OBJC__
bool openDB();
void closeDB();
void trimDB();
Choice select(const Board &, Last, double, int, std::span<const Move>,
              uint64_t);
#endif
} // namespace bullet
