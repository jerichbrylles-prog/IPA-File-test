#include "bulletdb.hpp"
namespace bullet {
bool Table::valid(size_t size) const {
  if (!h || size < 64 || size > 35000000 || std::memcmp(h->magic, "BLDB", 4) ||
      h->version != 1 || h->bytes != size || h->count[4] != 781 ||
      h->count[3] != heatSize)
    return false;
  const unsigned width[] = {32, 32, 48, 4, 8};
  size_t end = 64;
  for (int i = 0; i < 5; i++) {
    if (h->offset[i] < end || h->offset[i] % 64)
      return false;
    end = h->offset[i] + size_t(h->count[i]) * width[i];
  }
  if (end != size)
    return false;
  uint32_t crc = ~0u;
  uint32_t lut[256];
  for (unsigned i = 0; i < 256; i++) {
    uint32_t v = i;
    for (int j = 0; j < 8; j++)
      v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
    lut[i] = v;
  }
  for (size_t i = 0; i < size; i++) {
    unsigned x =
        i >= 12 && i < 16 ? 0 : reinterpret_cast<const unsigned char *>(h)[i];
    crc = lut[(crc ^ x) & 255] ^ (crc >> 8);
  }
  return ~crc == h->crc;
}
struct Moves {
  Move a[256];
  unsigned n = 0;
  void push_back(Move m) {
    if (n < 256)
      a[n++] = m;
  }
  Move *begin() { return a; }
  Move *end() { return a + n; }
};
static bool safe(const Board &b, Move m) {
  auto child = b.makeMove(m);
  const bool exposed = child.isAttacked(m.to, child.whiteToMove) &&
                       !child.isAttacked(m.to, b.whiteToMove);
  if (exposed &&
      (!b.sq[m.to] || pieceType(b.sq[m.to]) < pieceType(b.sq[m.from])))
    return false;
  Moves replies;
  child.generateInto(replies);
  for (auto r : replies) {
    auto after = child.makeMove(r);
    if (!after.inCheck())
      continue;
    Moves escapes;
    after.generateInto(escapes);
    if (!escapes.n)
      return false;
  }
  return true;
}
Choice Table::pick(const Board &b, Last last, double seconds, int elo,
                   std::span<const Move> legal, uint64_t seed, Policy predict,
                   void *context) const {
  if (!h || legal.empty() || legal.size() > 256 ||
      (last.known && (last.move.from >= 64 || last.move.to >= 64)))
    return {};
  for (auto m : legal)
    if (m.from >= 64 || m.to >= 64 || !isColor(b.sq[m.from], b.whiteToMove) ||
        Board::moveToIndex(m, b.whiteToMove) < 0)
      return {};
  double score[256]{};
  int8_t safety[256]{};
  const int time = band(seconds);
  const int mask = time == 3 ? 0 : 1 << (3 * bucket(elo) + time);
  auto lookup = [&]<int N>(int section, uint64_t key, int center) {
    auto p = data<Row<N>>(section), end = p + h->count[section];
    auto it = std::lower_bound(
        p, end, key, [](const Row<N> &row, uint64_t k) { return row.key < k; });
    if (it == end || it->key != key)
      return;
    for (auto s : it->top)
      if (s.weight)
        for (size_t i = 0; i < legal.size(); i++) {
          auto m = legal[i];
          auto id = section == 2       ? plan(b, m)
                    : (s.code & 32768) ? relative(m, center)
                                       : code(m);
          if (id == s.code)
            score[i] += s.weight * ((s.mask & mask) ? 1.5 : 1.);
        }
  };
  auto draw = [&](int level) -> Choice {
    double sum = 0;
    size_t best = 0;
    for (size_t i = 0; i < legal.size(); i++)
      if (score[i] > 0) {
        if (level > 1) {
          if (!safety[i])
            safety[i] = safe(b, legal[i]) ? 1 : -1;
          if (safety[i] < 0) {
            score[i] = 0;
            continue;
          }
        }
        sum += score[i];
        best = i;
      }
    if (sum == 0)
      return {};
    double x = double(mix(seed + level) >> 11) * 0x1p-53 * sum;
    for (size_t i = 0; i < legal.size(); i++)
      if ((x -= score[i]) < 0)
        return {legal[i], level};
    return {legal[best], level};
  };
  lookup.template operator()<4>(0, exact(b, data<uint64_t>(4)), 0);
  if (auto c = draw(1); c.level)
    return c;
  if (last.known) {
    for (int role = 0; role < 3; role++) {
      int center = role == 0   ? last.move.from
                   : role == 1 ? last.move.to
                               : b.findKing(b.whiteToMove);
      for (int r : {1, 2})
        lookup.template operator()<4>(1, patch(b, last, center, r, role),
                                      center);
    }
    if (auto c = draw(2); c.level)
      return c;
  }
  lookup.template operator()<6>(2, skeleton(b), 0);
  if (auto c = draw(3); c.level)
    return c;
  if (std::count_if(b.sq, b.sq + 64, [](Piece p) { return p != EMPTY; }) <=
      12) {
    for (size_t i = 0; i < legal.size(); i++)
      for (int k = 0; k < 3; k++)
        if (time == 3 || time == k)
          score[i] += data<float>(3)[heat(b, legal[i], k)];
    if (auto c = draw(4); c.level)
      return c;
  }
  float logits[4352]{};
  if (!predict || !predict(context, b, last, time, logits))
    return {};
  double peak = -INFINITY;
  size_t best = 0;
  for (size_t i = 0; i < legal.size(); i++) {
    score[i] = logits[Board::moveToIndex(legal[i], b.whiteToMove)];
    if (score[i] > peak) {
      peak = score[i];
      best = i;
    }
  }
  if (!std::isfinite(peak))
    return {};
  for (size_t i = 0; i < legal.size(); i++)
    score[i] = std::exp((score[i] - peak) / (time == 2 ? 1. : .8));
  if (auto c = draw(5); c.level)
    return c;
  return {legal[best], 5}; // All legal options fail the veto.
}
} // namespace bullet
#ifdef __OBJC__
#import <CoreML/CoreML.h>
#import <Foundation/Foundation.h>
#include <fcntl.h>
#include <mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
namespace bullet {
static std::mutex gate;
static Table db;
static size_t mapped;
static MLModel *network;
static NSURL *folder;
static MLMultiArray *input;
static id<MLFeatureProvider> provider;
static bool load() {
  if (db.h)
    return true;
  for (NSString *path in @[
         NSBundle.mainBundle.resourcePath,
         @"/Library/Application Support/ChessAssistantPro",
         @"/var/jb/Library/Application Support/ChessAssistantPro"
       ]) {
    NSURL *dir = [NSURL fileURLWithPath:path isDirectory:YES];
    NSURL *file = [dir URLByAppendingPathComponent:@"bullet_db.bin"];
    int fd = open(file.fileSystemRepresentation, O_RDONLY);
    if (fd < 0)
      continue;
    struct stat st{};
    if (fstat(fd, &st) || st.st_size < 64 || st.st_size > 35000000) {
      close(fd);
      continue;
    }
    void *mem =
        mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (mem == MAP_FAILED)
      continue;
    Table t{static_cast<const Header *>(mem)};
    if (!t.valid(st.st_size)) {
      munmap(mem, st.st_size);
      continue;
    }
    db = t;
    mapped = st.st_size;
    folder = dir;
    return true;
  }
  return false;
}
bool openDB() {
  std::lock_guard<std::mutex> lock(gate);
  return load();
}
void closeDB() {
  std::lock_guard<std::mutex> lock(gate);
  if (db.h)
    munmap(const_cast<Header *>(db.h), mapped);
  db = {};
  mapped = 0;
  network = nil;
  folder = nil;
  input = nil;
  provider = nil;
}
static bool neural(void *, const Board &b, Last last, int clock, float *out) {
  NSError *error = nil;
  if (!network) {
    NSURL *url = [folder URLByAppendingPathComponent:@"bullet_l5.mlmodelc"];
    if (![NSFileManager.defaultManager fileExistsAtPath:url.path])
      url = [MLModel compileModelAtURL:[folder URLByAppendingPathComponent:
                                                   @"bullet_l5.mlpackage"]
                                 error:&error];
    if (!url)
      return false;
    MLModelConfiguration *cfg = [MLModelConfiguration new];
    cfg.computeUnits = MLComputeUnitsAll;
    network = [MLModel modelWithContentsOfURL:url
                                configuration:cfg
                                        error:&error];
    if (!network)
      return false;
    input = [[MLMultiArray alloc] initWithShape:@[ @1, @897 ]
                                       dataType:MLMultiArrayDataTypeFloat32
                                          error:&error];
    if (!input) {
      network = nil;
      return false;
    }
    provider = [[MLDictionaryFeatureProvider alloc]
        initWithDictionary:@{@"board" : input}
                     error:&error];
    if (!provider) {
      network = nil;
      return false;
    }
  }
  const int flip = b.whiteToMove ? 0 : 56;
  [input getMutableBytesWithHandler:^(void *ptr, NSInteger,
                                      NSArray<NSNumber *> *) {
    auto a = static_cast<float *>(ptr);
    std::fill_n(a, 897, 0.f);
    for (int i = 0; i < 64; i++)
      if (auto p = b.sq[i])
        a[(i ^ flip) * 12 + pieceType(p) - 1 + 6 * !isColor(p, b.whiteToMove)] =
            1;
    if (last.known) {
      a[768 + (last.move.from ^ flip)] = 1;
      a[832 + (last.move.to ^ flip)] = 1;
    }
    a[896] = clock == 3 ? .5f : clock * .5f;
  }];
  id<MLFeatureProvider> p = [network predictionFromFeatures:provider
                                                      error:&error];
  MLMultiArray *logits = [p featureValueForName:@"policy"].multiArrayValue;
  if (logits.count != 4352 || logits.dataType != MLMultiArrayDataTypeFloat32 ||
      logits.strides.lastObject.intValue != 1)
    return false;
  __block bool ok = false;
  [logits getBytesWithHandler:^(const void *data, NSInteger n) {
    if (n >= 17408) {
      std::memcpy(out, data, 17408);
      ok = true;
    }
  }];
  return ok;
}
Choice select(const Board &b, Last last, double clock, int elo,
              std::span<const Move> moves, uint64_t seed) {
  std::lock_guard<std::mutex> lock(gate);
  if (!load())
    return {};
  return db.pick(b, last, clock, elo, moves, seed, neural, nullptr);
}
} // namespace bullet
#endif
