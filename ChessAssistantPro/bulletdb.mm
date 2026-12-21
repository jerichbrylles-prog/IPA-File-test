#include "bulletdb.hpp"
#include <chrono>
#include <mutex>
#include "BulletLearn.hpp"
#include "BulletPosition.hpp"
namespace bullet::learn {
#include "BulletWeights.inc"
static std::mutex lock;
static Net current=initial;
Net snapshot(){std::lock_guard<std::mutex> guard(lock);return current;}
void publish(const Net& n){if(n.valid()){std::lock_guard<std::mutex> guard(lock);current=n;}}
}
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
#include "BulletProfiles.inc"
static constexpr int value[] = {0, 1, 3, 3, 5, 9, 0};
static int victim(const Board &b, Move m) {
  return m.to == b.epSquare && pieceType(b.sq[m.from]) == 1
             ? 1 : pieceType(b.sq[m.to]);
}
static int gain(const Board &b, Move m) {
  return value[victim(b,m)] + (m.promo ? value[m.promo]-1 : 0);
}
static bool mates(const Board &after) {
  if (!after.inCheck()) return false;
  Moves escapes;
  after.generateInto(escapes);
  return !escapes.n;
}
// Prove a finish against every defense. For three moves, restrict the
// attacking side to checks and bound the total work per position.
static bool finish(const Board &child, const Moves &replies, int depth, int &budget) {
  if (!replies.n || child.halfmove>=100 || child.insufficientMaterial()) return false;
  for (unsigned i=0;i<replies.n;++i) {
    auto next=child.makeMove(replies.a[i]);
    if (next.halfmove>=100) return false;
    Moves attacks;
    next.generateInto(attacks);
    bool won=false;
    for (auto a:attacks) {
      if (--budget<0) return false;
      auto after=next.makeMove(a);
      if (!after.inCheck()) continue;
      Moves escapes;
      after.generateInto(escapes);
      if (!escapes.n || (depth>2 && finish(after,escapes,depth-1,budget))) {
        won=true;
        break;
      }
    }
    if (!won) return false;
  }
  return true;
}
// A checking fork counts only if every legal escape leaves a major piece
// available to the same attacker.
static int forkValue(const Board &b, Move m) {
  int type=pieceType(b.sq[m.to]);
  if ((type!=2 && type!=1) || !b.inCheck()) return 0;
  Board without=b;
  without.sq[m.to]=EMPTY;
  for (int i=0;i<64;++i) {
    if (!isColor(b.sq[i],b.whiteToMove)) continue;
    int target=pieceType(b.sq[i]);
    if (target!=4 && target!=5) continue;
    if (b.attackCount(i,!b.whiteToMove)<=without.attackCount(i,!b.whiteToMove)) continue;
    Moves escapes;
    b.generateInto(escapes);
    bool forced=escapes.n!=0;
    for (auto r:escapes) {
      if (r.to==m.to || r.from==i) {forced=false;break;}
      auto next=b.makeMove(r);
      Moves answers;
      next.generateInto(answers);
      bool takes=false;
      for (auto a:answers) if (a.from==m.to && a.to==i) {takes=true;break;}
      if (!takes) {forced=false;break;}
    }
    if (forced) return value[target]-value[type];
  }
  return 0;
}
// Blend the whole cohort with one stable player and their own move transitions.
static double prior(int phase, int p, int dest, int target, bool check, const Last &last) {
  double total = 0;
  constexpr int profileCount=int(std::size(profiles[0]));
  for (int id=0;id<profileCount;++id) {
    auto &row=profiles[phase][id];
    double square = (row[1+64*p+dest]+1.)/(row[0]+384.);
    double tactic = (row[385+16*p+2*target+check]+1.)/(row[0]+96.);
    double transition=1.;
    if (last.previousPiece>0 && last.previousPiece<=6) {
      const auto *hist=row+481+6*last.previousPiece;
      double count=6.;
      for (int j=0;j<6;++j) count+=hist[j];
      transition=(hist[p]+1.)*6./count;
    }
    total += ((last.profile==id ? 5. : 0.) + (id>=20 ? 2. : 1.))*std::sqrt(square*tactic*transition);
  }
  return std::log(total/(profileCount+std::max(0,profileCount-20)+(last.profile>=0?5.:0.)));
}
// Only legal recaptures count. A pinned defender cannot refund a lost piece.
// Stop at the fourth recapture, or when the other side declines the trade.
static int recapture(const Board& b,int square,int remaining,int& budget) {
  if (!remaining || budget<=0 || !b.isAttacked(square,b.whiteToMove)) return 0;
  --budget;
  Moves answers;
  b.generateInto(answers);
  int refund=0;
  for (auto a:answers) if (a.to==square) {
    int taken=gain(b,a);
    if (taken>refund)
      refund=std::max(refund,taken-recapture(b.makeMove(a),square,remaining-1,budget));
  }
  return refund;
}
// Check a forcing reply against every escape. Never report a forced line
// with incomplete evidence. The shared allowance limits work on dense boards.
static int forcingLoss(const Board& checked,int taken,int& budget) {
  Moves escapes;
  checked.generateInto(escapes);
  if (!escapes.n) return 100;
  if (checked.halfmove>=100 || budget<=0) return 0;
  int worst=90;
  for(auto escape:escapes) {
    auto after=checked.makeMove(escape);
    if (after.halfmove>=100) return 0;
    Moves threats;
    after.generateInto(threats);
    int cost=0;
    for(auto m:threats) {
      if (--budget<0) return 0;
      const auto next=after.makeMove(m);
      if (mates(next)) {cost=90;break;}
      // Ignore a defended capture unless the immediate exchange wins material.
      int win=gain(after,m);
      if (win>cost && next.isAttacked(m.to,next.whiteToMove))
        win-=value[pieceType(next.sq[m.to])];
      cost=std::max(cost,win);
    }
    if (cost<90) worst=std::min(worst,taken+cost-gain(checked,escape));
    if (worst<=0) return 0;
  }
  return worst;
}
static int danger(const Board &child, const Moves &replies,int& budget) {
  int loss = 0;
  for (unsigned i=0; i<replies.n; ++i) {
    Move r = replies.a[i];
    auto next = child.makeMove(r);
    int cost = gain(child,r);
    if (next.inCheck()) {
      loss=std::max(loss,forcingLoss(next,cost,budget));
      if (loss==100) return 100;
      loss=std::max(loss,forkValue(next,r));
    }
    if (cost<=loss) continue;
    int exchanges=24;
    loss=std::max(loss,cost-recapture(next,r.to,4,exchanges));
  }
  return loss;
}
#include "BulletContinuation.inc"
Choice Table::pick(const Board &b, Last last, double seconds, int elo,
                   std::span<const Move> legal, uint64_t seed, Policy,
                   void *) const {
  if (!h || legal.empty() || legal.size() > 256 ||
      (last.known && (last.move.from >= 64 || last.move.to >= 64)))
    return {};
  for (auto m : legal)
    if (m.from >= 64 || m.to >= 64 || !isColor(b.sq[m.from], b.whiteToMove) ||
        Board::moveToIndex(m, b.whiteToMove) < 0)
      return {};
  const auto model=learn::snapshot();
  double evidence[4][256]{};
  const int time = band(seconds);
  const int mask = time == 3 ? 0 : 1 << (3 * bucket(elo) + time);
  auto lookup = [&]<int N>(int section, uint64_t key, int center, double confidence) {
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
            evidence[section][i] += confidence * s.weight * ((s.mask & mask) ? 1.5 : 1.);
        }
  };
  lookup.template operator()<4>(0, exact(b, data<uint64_t>(4)), 0, 1.);
  if (last.known) {
    for (int role=0; role<3; ++role) {
      int center = role==0 ? last.move.from : role==1 ? last.move.to
                                                        : b.findKing(b.whiteToMove);
      for (int r : {1,2})
        lookup.template operator()<4>(1,patch(b,last,center,r,role),
                                      center,r==1 ? .12 : 1.);
    }
  }
  lookup.template operator()<6>(2,skeleton(b),0,1.);
  int pieces=0, balance=0, enemy=0;
  for (auto p : b.sq) if (p) {
    ++pieces;
    bool ours=isColor(p,b.whiteToMove);
    balance += (ours ? 1 : -1)*value[pieceType(p)];
    enemy += !ours;
  }
  const bool ending=pieces<=12;
  if (ending)
    for (size_t i=0; i<legal.size(); ++i)
      for (int k=0;k<3;++k)
        if (time==3 || time==k)
          evidence[3][i]+=data<float>(3)[heat(b,legal[i],k)];
  double peak[4]{};
  for (int k=0;k<4;++k)
    for (size_t i=0;i<legal.size();++i)
      peak[k]=std::max(peak[k],evidence[k][i]);
  double best=-1e9;
  const bool opening=b.fullmove<=10 && !ending && peak[0]>0 && !b.inCheck();
  double lottery=-1e9,repeat=-1e9;
  Choice alternate{},previous{};
  bool bestQuiet=false;
  Choice pick{};
  position::Candidate options[256];
  int optionCount=0;
  // One budget per board. Never skip the immediate mate and material screens.
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(4);
  int threeBudget=2400, twoBudget=24000, defenseBudget=4800;
  // Examine forcing moves first so quiet candidates cannot starve a mating check.
  std::array<unsigned char,256> order{};
  size_t front=0, back=legal.size();
  for(size_t k=0;k<legal.size();++k)
    order[b.makeMove(legal[k]).inCheck()?front++:--back]=static_cast<unsigned char>(k);
  for (size_t j=0;j<legal.size();++j) {
    const size_t i=order[j];
    auto m=legal[i];
    auto child=b.makeMove(m);
    Moves replies;
    child.generateInto(replies);
    const bool check=child.inCheck();
    int p=pieceType(b.sq[m.from])-1;
    double score=prior(ending?2:b.fullmove<=8?0:1,p,
                       m.to^(b.whiteToMove?0:56),m.promo?6:victim(b,m),check,last);
    auto estimate=model.predict(b,m,child,pieces,last.known?last.move.to:-1,int(replies.n));
    score+=std::clamp(1.35*estimate.logit+1.5*(estimate.outcome-.5),-8.,8.);
    // Small tie-break inside human-supported choices. Never change the tactical screens.
    if(last.pressure>=0 && !ending && (evidence[0][i]>0 || evidence[2][i]>0)){
      if(last.pressure>=42)
        score+=.35*estimate.x[27]-.45*estimate.x[26]+.20*estimate.x[24];
      else if(!victim(b,m))
        score+=.25*(1.-estimate.x[15])+.20*((p==1 || p==2) && estimate.x[14]==0);
    }
    // Levels identify the strongest supporting table, not an early exit.
    constexpr double weights[]={13.,2.6,3.,4.};
    double strongest=0;
    int level=5;
    for (int k=0;k<4;++k) if (peak[k]>0) {
      double support=weights[k]*evidence[k][i]/peak[k];
      if (k==1) support*=std::min(1.,peak[k]/1000.);
      score+=support;
      if (support>strongest) { strongest=support; level=k+1; }
    }
    if (!replies.n && check) return {m,level};
    if (best>=900000) continue;
    if (std::chrono::steady_clock::now()>=deadline) threeBudget=defenseBudget=0;
    int repeats=child.halfmove?int(std::count(last.history.begin(),last.history.end(),child.hash())):0;
    bool draw=!replies.n || child.insufficientMaterial() || child.halfmove>=100 || repeats>=2;
    if (!draw && twoBudget>0 && finish(child,replies,2,twoBudget)) {
      if (best<900000) {best=900000;pick={m,level};}
      continue;
    }
    if (!draw && check && threeBudget>0 && finish(child,replies,3,threeBudget)) {
      best=800000;pick={m,level};continue;
    }
    if (best>=800000) continue;
    double human=score;
    int risk=draw?0:danger(child,replies,defenseBudget);
    int net=gain(b,m)-risk;
    if (risk>=90) score-=risk==100?100000:90000;
    else if (draw) score+=balance>0 ? -500 : balance<0 ? 500 : -4;
    else {
      score+=net<0 ? 45.*net : 12.*net;
      if (check) score+=1.6+10.*forkValue(child,m);
      // Pawn moves and captures are irreversible. Other moves clear en passant,
      // so their ordinary hash is already canonical without generating replies.
      if (balance>=0 && repeats) score-=9.;
      if (victim(b,m)) score+=balance>1 ? 4. : 1.8;
      if (ending) {
        if (p==0 && b.isPassedPawn(m.from))
          score+=4.+(b.whiteToMove ? m.to/8 : 7-m.to/8);
        if (p==5) {
          int king=b.findKing(!b.whiteToMove);
          score+=2.*(dist(m.from,king)-dist(m.to,king));
        }
        if (enemy==1 && balance>=5) {
          // Prefer positions where even the defender's most central escape
          // stays near the edge. Bring our king up behind the box.
          int center=0;
          for (auto r:replies) {
            int x=r.to%8,y=r.to/8;
            center=std::max(center,std::min({x,7-x,y,7-y}));
          }
          score-=6.*center+3.*replies.n;
          score-=4.*dist(child.findKing(true),child.findKing(false));
        }
      }
    }
    // Only vary quiet moves with exact human support and no immediate loss.
    // Tactical wins, forced finishes and positions outside the book retain precedence.
    bool quiet=opening && !risk && !draw && !check && !victim(b,m) && !m.promo;
    if(quiet && evidence[0][i]>0 && evidence[0][i]>=peak[0]*.015 &&
       (!child.halfmove || std::find(last.history.begin(),last.history.end(),child.hash())==last.history.end())){
      double frequency=evidence[0][i]/peak[0];
      double context=std::clamp(score-13.*frequency,-16.,16.);
      double u=(double(mix(seed^mix(code(m)))>>12)+.5)*0x1p-52;
      double drawScore=.64*std::log(frequency)+.16*context+
          learn::repertoire.bias(b,m,last)-std::log(-std::log(u));
      if(code(m)==last.avoidOpening){repeat=drawScore;previous={m,1};}
      else if(drawScore>lottery){lottery=drawScore;alternate={m,1};}
    }
    score+=.65*double(mix(seed+code(m))>>11)*0x1p-53;
    if(risk<90 && !(opening && code(m)==last.avoidOpening && quiet))
      options[optionCount++]={{m,level},human,int(score*100.)};
    if (score>best) { bestQuiet=quiet;best=score; pick={m,level}; }
  }
  if(bestQuiet && best<800000){
    if(alternate.level)pick=alternate;
    else if(repeat>-1e9)pick=previous;
  }
  if(best>=800000)return pick;
  return position::compare(b,last,options,optionCount,pick,pieces,opening && bestQuiet,seconds);
}
learn::Topic learn::review(const Board& b,Move m){
    if(m.from==m.to)return Topic::Defeat;
    auto child=b.makeMove(m);
    Moves replies;child.generateInto(replies);
    if(!replies.n)return child.inCheck()?Topic::Routine:Topic::Finish;
    int threats=4800;
    int cost=danger(child,replies,threats);
    if(cost>=90)return Topic::Defeat;
    if(cost>gain(b,m))return Topic::Material;
    int budget=6000;
    if(finish(child,replies,2,budget))return Topic::Routine;
    Moves legal;b.generateInto(legal);
    for(auto other:legal){
        if(budget<=0)break;
        auto alt=b.makeMove(other);
        if(!alt.inCheck())continue;
        Moves moves;alt.generateInto(moves);
        if(!moves.n||finish(alt,moves,2,budget))return Topic::Finish;
    }
    return Topic::Routine;
}
} // namespace bullet
#ifdef __OBJC__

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

    return true;
  }
  return false;
}
bool openDB() {
  std::lock_guard<std::mutex> lock(gate);
  return load();
}
void trimDB() {
  std::lock_guard<std::mutex> lock(gate);
  // The mapping is read-only and file-backed. Release resident pages without
  // forcing another whole-file checksum on the next prediction.
  if (db.h) madvise(const_cast<Header *>(db.h), mapped, MADV_DONTNEED);
}
void closeDB() {
  std::lock_guard<std::mutex> lock(gate);
  if (db.h)
    munmap(const_cast<Header *>(db.h), mapped);
  db = {};
  mapped = 0;
}
Choice select(const Board &b, Last last, double clock, int elo,
              std::span<const Move> moves, uint64_t seed) {
  std::unique_lock<std::mutex> lock(gate,std::defer_lock);
  if (NSThread.isMainThread) {
    if (!lock.try_lock() || !db.h) return {};
  } else lock.lock();
  if (!load())
    return {};
  last.uiThread=NSThread.isMainThread;
  return db.pick(b, last, clock, elo, moves, seed, nullptr, nullptr);
}
} // namespace bullet
#endif
