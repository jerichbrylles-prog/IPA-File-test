#include "../ChessAssistantPro/bulletdb.hpp"
#include <fstream>
#include <iostream>
#include <queue>
using namespace bullet;
using namespace std;
struct Obs {
  uint64_t key;
  uint16_t move;
  uint8_t level, context;
  float weight;
};
struct Sample {
  Board b;
  Last last;
};
template <int N> struct Scored {
  double sum;
  Row<N> row;
  bool operator<(const Scored &v) const { return sum > v.sum; }
};
template <int N> struct Best {
  size_t limit;
  priority_queue<Scored<N>> q;
  explicit Best(size_t l) : limit(l) {}
  void add(Row<N> row, double sum) {
    if (q.size() == limit && q.top().sum >= sum)
      return;
    q.push({sum, row});
    if (q.size() > limit)
      q.pop();
  }
  void write(ofstream &f) {
    vector<Row<N>> v;
    while (!q.empty()) {
      v.push_back(q.top().row);
      q.pop();
    }
    sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.key < b.key; });
    f.write((char *)v.data(), v.size() * sizeof(Row<N>));
  }
};
template <int N> void reduce(Obs *p, Obs *end, Best<N> &best) {
  Row<N> row{};
  row.key = p->key;
  double w[N]{}, total = 0;
  while (p < end) {
    const auto move = p->move;
    double sum = 0;
    uint16_t mask = 0;
    do {
      sum += p->weight;
      mask |= uint16_t(1 << p->context);
      ++p;
    } while (p < end && p->move == move);
    int j = N - 1;
    if (sum <= w[j])
      continue;
    while (j && sum > w[j - 1]) {
      row.top[j] = row.top[j - 1];
      w[j] = w[j - 1];
      --j;
    }
    row.top[j] = {move, 0, mask};
    w[j] = sum;
  }
  for (double x : w)
    total += x;
  for (int i = 0; i < N && w[i] > 0; i++)
    row.top[i].weight = uint16_t(max(1., round(65535 * w[i] / total)));
  best.add(row, total);
}
template <class T> void readval(ifstream &f, T &t) {
  f.read((char *)&t, sizeof(t));
}
int main() {
  ifstream f("moves.dat", ios::binary), params("params", ios::binary);
  uint64_t z[781];
  float weights[24]{};
  readval(params, z);
  params.read(reinterpret_cast<char*>(weights), sizeof(weights));
  const auto bytes=params.gcount();
  if(bytes!=21*sizeof(float) && bytes!=sizeof(weights))return 1;
  const auto dimension=bytes/sizeof(float);
  params.clear();
  if (!params || !f)
    return 1;
  ofstream train("sample.dat", ios::binary);
  ofstream parts[64];
  for (int i = 0; i < 64; i++)
    parts[i].open("part" + to_string(i), ios::binary);
  vector<double> map(heatSize);
  uint64_t idx = 0;
  while (f.peek() != EOF) {
    uint16_t n, e[2];
    uint8_t id[2];
    readval(f, n);
    readval(f, id);
    readval(f, e);
    auto b = Board::fromFEN(
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    Last last{};
    int pieces = 32;
    for (int ply = 0; ply < n; ply++) {
      uint16_t x;
      uint8_t clock;
      readval(f, x);
      readval(f, clock);
      if (!f)
        return 2;
      auto m = unpack(x);
      m.whiteToMove = b.whiteToMove;
      int side = ply % 2;
      bool capture = b.sq[m.to] != EMPTY ||
                     (pieceType(b.sq[m.from]) == 1 && m.to == b.epSquare);
      if (e[side] && clock < 3) {
        if(id[side]>=dimension)return 5;
        float w = weights[id[side]];
        auto emit = [&](int level, uint64_t key, uint16_t move) {
          Obs o{key, move, uint8_t(level), uint8_t(bucket(e[side]) * 3 + clock),
                w};
          parts[key % 64].write((char *)&o, sizeof(o));
        };
        emit(0, exact(b, z), x);
        if (last.known)
          for (int role = 0; role < 3; role++) {
            int center = role == 0   ? last.move.from
                         : role == 1 ? last.move.to
                                     : b.findKing(b.whiteToMove);
            for (int r : {1, 2})
              emit(1, patch(b, last, center, r, role),
                   r == 1 ? relative(m, center) : x);
          }
        if (ply >= 12 && pieces > 12)
          emit(2, skeleton(b), plan(b, m));
        if (pieces <= 12)
          map[heat(b, m, clock)] += w;
        if (mix(++idx) % 48 == 0) {
          uint8_t a[68]{};
          for (int i = 0; i < 64; i++)
            if (b.sq[i])
              a[i ^ (side * 56)] = uint8_t(
                  pieceType(b.sq[i]) + 6 * !isColor(b.sq[i], b.whiteToMove));
          a[64] = last.known ? uint8_t(last.move.from ^ (side * 56)) : 64;
          a[65] = last.known ? uint8_t(last.move.to ^ (side * 56)) : 64;
          a[66] = clock;
          a[67] = id[side];
          int label = Board::moveToIndex(m);
          train.write((char *)a, 68);
          train.write((char *)&label, 4);
        }
      }
      pieces -= capture;
      last = {m, capture, true};
      b = b.makeMove(m);
    }
  }
  train.close();
  for (auto &p : parts) {
    p.close();
    if (!p)
      return 3;
  }
  cout << "observations " << idx << endl;
  Best<4> a(510000), b(475000);
  Best<6> c(155000);
  for (int i = 0; i < 64; i++) {
    string name = "part" + to_string(i);
    ifstream in(name, ios::binary | ios::ate);
    vector<Obs> v(size_t(in.tellg()) / sizeof(Obs));
    in.seekg(0);
    in.read((char *)v.data(), v.size() * sizeof(Obs));
    if (!in)
      return 4;
    sort(v.begin(), v.end(), [](const Obs &x, const Obs &y) {
      if (x.level != y.level)
        return x.level < y.level;
      if (x.key != y.key)
        return x.key < y.key;
      return x.move < y.move;
    });
    for (auto p = v.data(), end = p + v.size(); p < end;) {
      auto q = p + 1;
      while (q < end && q->key == p->key && q->level == p->level)
        ++q;
      if (!p->level && q - p >= 3)
        reduce(p, q, a);
      if (p->level == 1 && q - p >= 5)
        reduce(p, q, b);
      if (p->level == 2 && q - p >= 8)
        reduce(p, q, c);
      p = q;
    }
    in.close();
    remove(name.c_str());
  }
  Header h{{'B', 'L', 'D', 'B'}, 1, 0, 0, {}, {}, {}};
  ofstream out("db.tmp", ios::binary);
  out.write((char *)&h, 64);
  auto section = [&](int i, size_t count) {
    while (uint64_t(out.tellp()) % 64)
      out.put(0);
    h.offset[i] = uint32_t(out.tellp());
    h.count[i] = uint32_t(count);
  };
  section(0, a.q.size());
  a.write(out);
  section(1, b.q.size());
  b.write(out);
  section(2, c.q.size());
  c.write(out);
  section(3, map.size());
  for (double x : map) {
    float y = float(x);
    out.write((char *)&y, 4);
  }
  section(4, 781);
  out.write((char *)z, sizeof(z));
  h.bytes = uint32_t(out.tellp());
  out.seekp(0);
  out.write((char *)&h, 64);
  return !out;
}
