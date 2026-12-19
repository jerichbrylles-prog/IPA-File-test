#pragma once
#include "CAPDecision.hpp"
#include "CAPOpeningBook.hpp"
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>

namespace cap {
constexpr bool routePrediction(uintptr_t offset,bool enabled) {
    return offset==0x642cc && enabled;
}
using Tokens = std::array<float, Board::tokenCount>;
using Policy = std::array<float, Board::moveCount>;
using WDL = std::array<float, 3>;  // Loss, draw, win for the side to move.
using Clock = std::chrono::steady_clock;

struct Prediction {
    Policy moveLogits{};
    WDL valueLogits{};
};
using EvalFn = std::function<std::unique_ptr<Prediction>(const Tokens&, int, int)>;
using NowFn = std::function<Clock::time_point()>;
// A bridge may cross the deadline while preparing an input provider.
// Signal this before dispatch so the partial search and counts stay valid.
struct BudgetReached {};
struct InputRejected {};

using Batch = std::vector<std::unique_ptr<Prediction>>;
using BatchFn = std::function<Batch(const std::vector<Board>&,int,int)>;
struct Settings {
    std::chrono::milliseconds budget{125};
    int candidates = 6;
    bool openings=true;
    double* latency=nullptr;
    Psyche initial{};
    int deepCandidates = 2;
    uint64_t seed = 1;
    int persona=-1;
};

inline std::optional<double> expectedScore(const WDL& logits) {
    for (float x : logits) if (!std::isfinite(x)) return std::nullopt;
    const double peak = *std::max_element(logits.begin(), logits.end());
    const double l = std::exp(logits[0] - peak);
    const double d = std::exp(logits[1] - peak);
    const double w = std::exp(logits[2] - peak);
    return (w + 0.5 * d) / (l + d + w);
}

// The host repeats the same 12 channels eight times. Hash the full bit
// representation, then verify equality to guard against collisions.
inline uint64_t placementHash(const Tokens& tokens) {
    uint64_t h = 14695981039346656037ULL;
    for (const float& x : tokens) {
        uint32_t bits;
        std::memcpy(&bits, &x, sizeof(bits));
        h = (h ^ bits) * 1099511628211ULL;
    }
    return h;
}

struct RankedMove {
    Move move{};
    double probability = 0;
    double logit = 0;
};

enum class Style { Attacker, Solid, Gambit, Chameleon, Grinder };
enum class Profile { Aggressive, Solid, Sharp, Erratic };
struct SessionStats {
    double meanLoss=0, form=0;
    unsigned games=0;
    double wave=0;
    std::array<int,4> recent{};
    double fatigue=0,tilt=0;
    int lastStart[2]{-1,-1};
    double confidence=.5,revenge=0;
    std::array<uint64_t,8> history{};
    void rest(double seconds) {
        const double hours=std::clamp(seconds,0.,604800.)/3600.;
        // E115 Rest in minutes.
        tilt*=std::exp(-60*hours/22);
        fatigue*=std::exp(-60*hours/38);
        revenge*=std::exp(-hours/2);
    }
    void complete(double loss) {
        form=std::clamp(.75*form+.25*(meanLoss-loss),-.2,.2);
        meanLoss=games?.85*meanLoss+.15*loss:loss;
        wave=nextForm(wave,mix64(games));
        ++games;
    }
};
struct Side {
    Psyche psi;
    double accuracy=.5, pressure=0, checks=0, unusual=0;
    int samples=0, shock=0, focus=0, misses=0;
    std::optional<double> previous, predicted;
    bool surprise=false;
    Move last{64,64,0};
    std::vector<RankedMove> forecast;
    Profile profile() const {
        return unusual>.32 ? Profile::Erratic : checks>.2 && accuracy>.48 ? Profile::Sharp :
               pressure>.38 ? Profile::Aggressive : Profile::Solid;
    }
    void read(Move played,bool capture,bool check) {
        surprise=false;
        ++samples;
        const double a=1.0/std::min(8,samples);
        pressure+=a*(double(capture||check)-pressure);
        checks+=a*(double(check)-checks);
        for(const auto& m:forecast) if(Board::moveToIndex(m.move)==Board::moveToIndex(played)) {
            // E161 Opponent surprisal.
            surprise=-std::log(std::max(.0001,m.probability))>3.2;
            if(surprise) {psi.anxiety=clip(psi.anxiety+.09);psi.distraction*=.25;}
            const double relative=m.probability/std::max(1e-12,forecast.front().probability);
            accuracy+=.15*(relative-accuracy);
            unusual+=a*(double(surprise)-unusual);
            break;
        }
        forecast.clear();
    }
};
struct Mind {
    Psyche psi;
    Persona persona{};
    double anomaly=0;
    int flagged=0;
    int book=0;
    bool emergency=false,forced=false,rootOnly=false;
    double js=0,kl=0,ratio=1,klLimit=0;
    Map map;
    Style style{};
    Profile opponent{};
    int elo=0, effective=0, depth=0, limit=0, focus=0, shock=0, ply=0;
    double entropy=0, temperature=1, delta=0, lambda=0, cutoff=0, divergence=0;
    bool refute=false, reflex=false, convert=false, sharp=false, opening=false, defending=false, squeezing=false;
    bool canMiss(double v,int misses) const {
        return elo>=1800 && ply>=14 && map.ending==Ending::None && v>=.46 && v<=.64 &&
               !refute && !focus && !reflex && misses<(elo>=2200?1:2);
    }
    const char* phase() const {
        return map.ending!=Ending::None ? "END" : opening ? "OPN" : defending ? "DEF" :
               map.opposite || map.exposed ? "ATK" : squeezing ? "SQUEEZE" : "MID";
    }
    const char* state() const {
        return refute?"REFUTE":reflex?"REFLEX":convert?"CONVERT":focus?"FOCUS":shock?"SHOCK":"NORMAL";
    }
};
inline int opponentElo(int elo,double accuracy) {
    return std::clamp(static_cast<int>(std::lround(elo+(accuracy-.5)*320)),400,3500);
}
inline Mind context(const Board& b,const Side& s,const SessionStats& stats,double interval,
                    uint64_t salt,int elo,double value,double entropy,double top) {
    Mind x;
    x.map=classify(b);
    x.elo=elo;
    x.ply=2*(std::min(1000,b.fullmove)-1)+!b.whiteToMove;
    x.style=static_cast<Style>(salt%5);
    x.opponent=s.profile();
    x.effective=opponentElo(elo,s.accuracy);
    const double scale=strength(elo);
    x.entropy=entropy;
    x.depth=elo<1200?1:elo<1800?2:3;
    x.refute=s.predicted && value-*s.predicted>=.09+.09*(1-scale);
    x.reflex=top>=.72 && !x.refute;
    x.sharp=x.map.tension>=5 || b.inCheck() || (x.map.opposite && x.map.exposed);
    x.limit=6;
    x.psi=s.psi;
    x.opening=x.ply<=14 && x.map.ending==Ending::None &&
        !(x.refute && (x.map.plan!=Plan::Develop || x.map.tension>=3));
    x.focus=((s.previous && *s.previous-value>=.04) || (value>=.38 && value<=.49))?3:s.focus;
    x.shock=(s.surprise && s.predicted && std::abs(value-*s.predicted)<.09)?2:s.shock;
    x.convert=value>=.68;
    x.defending=value<.44;
    x.squeezing=value>=.5 && value<=.67;
    x.delta=x.convert?.032:std::max(.025,.145-.09*scale-.015*(x.focus>0)-.022*x.refute);
    x.lambda=x.convert?12.5:3+6*scale+(x.focus>0?1:0)+(x.refute?2:0);
    x.temperature=std::clamp(1.08-.24*scale+.035*(entropy-2)+.11*(x.shock>0)+
        .07*(interval<2.2)-.06*(x.focus>0)-.06*x.convert+std::clamp(-stats.form*.2,-.04,.04),.7,1.35);
    x.cutoff=.96-.08*scale;
    return x;
}


struct Candidate {
    double prior=0, lift=1, worst=1, loss=0, bonus=0;
    int times=0;
    std::optional<double> naturalReply;
    bool verified=false, brilliant=false, trick=false, miss=false;
    Vision vision{};
    int mateDistance=0;
    double anomaly=0;
    double bookWeight=0,forcing=0,effort=0;
    std::optional<double> calibrated;
    int family=0;
    bool safe=false,rescue=false;
    std::array<double,43> nudges{};
    void clampBonus() {
        double sum=0;
        for(double n:nudges) sum+=n;
        bonus=std::clamp(sum,-.45,.45);
    }

    Move move{};
    std::optional<double> one, two, three; // All values in root perspective.
    double entropy = 0;
    std::vector<RankedMove> opponent;
    Terminal terminal = Terminal::None;
    bool forcedLoss = false;
    bool forcedWin = false;
    std::optional<double> score() const {
        if(calibrated) return calibrated;
        return three ? three : two ? two : one;
    }
};

struct Analysis {
    Mind mind{};
    Move raw{};
    double best=0;
    Terminal terminal = Terminal::None;
    double expected = 0;
    Prediction prediction;
    std::vector<RankedMove> ranked;
    std::vector<Candidate> lines;
};
struct Result {
    std::shared_ptr<const Analysis> output;
    std::array<int, 4> calls{};  // Root passes, then depths 1, 2 and 3.
    bool hit = false;
    bool expired = false;
    bool failed = false;
    double milliseconds = 0;
};

inline void shape(const Board& b,const Analysis& out,Candidate& c,double meanH,
          const Side& s,int visits,uint64_t salt) {
    auto& n=c.nudges;
    const auto& x=out.mind;
    const int self=x.elo;
    const auto m=c.move;
    const Board child=b.makeMove(m);
    const bool us=b.whiteToMove, capture=b.sq[m.to]!=EMPTY, check=child.inCheck();
    const int t=pieceType(b.sq[m.from]), to=Board::relativeSquare(m.to,us);
    const double v=out.expected, scale=strength(self);
    if(!c.opponent.empty()) {
        const double pressure=std::clamp((c.entropy-meanH)*.10,-.06,.08);
        n[4]=pressure;
        const bool volatilePlayer=x.opponent==Profile::Erratic || x.opponent==Profile::Aggressive;
        if(s.samples) n[19]=pressure*(volatilePlayer?.12:-.08);
        const auto& r=c.opponent.front();
        const Board response=child.makeMove(r.move);
        const bool forcing=response.inCheck() || child.sq[r.move.to] ||
            (response.motifs(r.move.to,!us)&Board::Fork);
        const bool sac=child.isAttacked(m.to,!us) && r.move.to==m.to && t>=2 &&
            pieceType(b.sq[m.to])<t && (!child.isAttacked(m.to,us) || pieceType(child.sq[r.move.from])<t);
        if(self>=1600 && x.sharp && v>.35 && v<.68 && c.verified && c.three &&
           c.prior>=(self>=2000?.025:.04) && c.loss<=.012 && forcing &&
           ((sac && check) || (c.lift>=1.65 && (check || capture)))) {
            n[12]=.10*scale;
            c.brilliant=true;
        }
        if(!x.convert && (x.sharp || v<=.35) && c.prior>=.06 && c.naturalReply && c.two &&
            c.worst>=out.best-.03 && r.probability>=.25 && *c.naturalReply-v>=.12) {
            n[13]=std::min(.09,(v<=.35?.085:.06)*scale*(volatilePlayer?1.06:1));
            c.trick=true;
        }
        if(!c.brilliant && r.probability>=.35 && forcing && c.one && *c.one<v-.08)
            n[17]=-.06*scale;
    }
    const bool safe=!child.isAttacked(m.to,!us) || child.isAttacked(m.to,us);
    if(x.map.tension>=2 && capture && safe)
        n[5]=(v>=.62 || x.map.ending!=Ending::None)?.02:v<=.42?-.015:0;
    if(x.style==Style::Gambit && x.sharp && !capture && safe && c.entropy>meanH) n[5]+=.006;
    if(x.style==Style::Grinder && capture && safe) n[5]+=.009;
    if(x.style==Style::Solid && safe && !check) n[5]+=.008;
    if((x.style==Style::Attacker || x.style==Style::Gambit) && x.sharp && check && safe)
        n[5]+=.009;
    if(x.convert && safe && (capture || (c.entropy<meanH && c.one))) n[10]=.024;
    if(x.opening) {
        if((t==2 || t==3) && Board::relativeSquare(m.from,us)<8) n[15]=.02;
        if(us && (to==27 || to==28) && t==1) n[15]+=.012;
    } else if(x.map.ending==Ending::None) {
        if(v<.44 && child.kingShelter(us)>b.kingShelter(us)) n[15]=.026;
        else if((x.map.opposite || x.map.exposed) && safe && range(m.to,b.findKing(!us))<=2)
            n[15]=.018;
        else if(v>=.50 && v<=.67 && safe && child.attackCount(Board::relativeSquare(35,us),us)>b.attackCount(Board::relativeSquare(35,us),us))
            n[15]=.015;
    }
    if(x.style==Style::Chameleon) n[15]*=1.12;
    c.times=visits;
    if(c.times>=2) n[16]=v>=.6?-.14:v<=.25?.14:0;
    else if(v>=.48 && s.last.to==m.from && s.last.from==m.to) n[16]=-.08;
    n[18]=positional(b,child,m,v);
    const unsigned flags=child.motifs(m.to,us);
    if(!c.brilliant && (flags & (Board::Hanging|Board::Trapped))) n[21]=-.05*scale;
    else if(x.sharp && safe && (flags&(Board::Fork|Board::Pin|Board::Skewer|Board::Discovered|
               Board::DoubleCheck|Board::BackRank|Board::FFile|Board::Exposed))) n[21]=.025*scale;
    n[23]=technique(b,child,m,x.map.ending,self,v);
    n[24]=planNudge(b,x.map,m,self,x.opening?x.ply:15,static_cast<int>((salt>>8)%4));
}



// One engine per stream of observed positions. The owner serializes access.
// Polls and hypothetical moves never add occurrences to the played history.
class MaiaEngine {
    Settings cfg;
    NowFn now;
    std::optional<Board> current;
    std::unordered_map<uint64_t, int> visits;
    size_t plies = 0;
    SessionStats stats;
    Side sides[2];
    uint64_t salt=0;
    std::optional<Clock::time_point> lastMove;
    double interval=5, gameLoss=0;
    unsigned samples=0;
    bool completed=false;
    std::shared_ptr<const Analysis> observation;
    const char* observed="-";

    void complete() {
        if (!completed && plies) stats.complete(samples?gameLoss/samples:stats.meanLoss);
        completed=true;
    }
    void played(const Board& before,Move move,const Board& after,Clock::time_point time) {
        auto& us=sides[before.whiteToMove];
        auto& them=sides[after.whiteToMove];
        const bool capture=before.sq[move.to]!=EMPTY ||
            (pieceType(before.sq[move.from])==1 && move.to==before.epSquare);
        them.read(move,capture,after.inCheck());
        if(lastMove && time>*lastMove)
            interval+=.3*(std::chrono::duration<double>(time-*lastMove).count()-interval);
        lastMove=time;
        observed="-";
        us.last=move;
        us.predicted.reset();
        us.forecast.clear();
        if(observation && observation->terminal==Terminal::None) {
            const auto& out=*observation;
            us.psi.doubt=out.mind.psi.doubt;
            const double prior=us.previous.value_or(out.expected);
            us.previous=out.expected;
            us.focus=std::max(0,out.mind.focus-1);
            us.shock=std::max(0,out.mind.shock-1);
            for(const auto& c:out.lines) if(Board::moveToIndex(c.move)==Board::moveToIndex(move)) {
                us.psi.evolve(out.mind.elo,prior,out.expected,out.mind.entropy,c.score() && c.loss<.02,
                    us.surprise,.2*(before.kingShelter(before.whiteToMove)<2)+.25*(interval<2.2)+
                    std::abs(out.expected-c.worst),stats.games,move.to,us.pressure,us.accuracy,capture || after.inCheck() || out.mind.sharp);
                stats.confidence=us.psi.confidence;
                stats.revenge=us.psi.revenge;
                if(!c.family && !out.mind.forced) stats.history[stats.games%8]=out.mind.map.zobrist^uint64_t(Board::moveToIndex(move));
                stats.fatigue=us.psi.fatigue;
                stats.tilt=us.psi.tilt;
                if(c.family && out.mind.ply<=1) {
                    stats.lastStart[before.whiteToMove]=Board::moveToIndex(move);
                    std::rotate(stats.recent.begin(),stats.recent.begin()+1,stats.recent.end());
                    stats.recent.back()=c.family;
                }
                us.forecast=c.opponent;
                us.predicted=c.one;
                if(c.score()) {
                    observed=c.brilliant?"Brilliant":c.loss>.20?"Blunder":c.loss>.07?"Miss":
                        out.mind.opening?"Book":c.loss<.001?"Best":c.loss<.025?"Excellent":"Good";
                    gameLoss+=c.loss;
                    ++samples;
                }
                if(c.miss && !out.ranked.empty() &&
                    Board::moveToIndex(out.ranked.front().move)==Board::moveToIndex(move)) {
                    ++us.misses;
                    us.focus=3;
                }
                break;
            }
        }
        observation.reset();
        ++plies;
        ++visits[after.repetitionHash()];
    }

    struct Entry {
        uint64_t hash;
        int self, opponent;
        std::shared_ptr<const Analysis> output;
    };
    std::vector<Entry> cache; // Bounded to the current observed history.

    static bool same(const Board& a, const Board& b) {
        return a.whiteToMove == b.whiteToMove && a.castling == b.castling &&
            a.epSquare == b.epSquare && a.halfmove == b.halfmove &&
            a.fullmove == b.fullmove && std::equal(a.sq, a.sq + 64, b.sq);
    }

    void observe(const Board& board,Clock::time_point time) {
        if (current && same(*current, board)) return;
        bool successor = false;
        if (current) {
            for (const auto& move : current->generateLegalMoves()) {
                const Board after = current->makeMove(move);
                // Some FEN writers omit a non-capturable double-push target.
                if (same(after, board) ||
                    (board.epSquare < 0 && after.epSquare >= 0 &&
                     after.fullmove == board.fullmove && after.halfmove == board.halfmove &&
                     after.repetitionHash() == board.repetitionHash())) {
                    played(*current,move,board,time);
                    successor = true;
                    break;
                }
            }
        }
        if (!successor) {
            // Only a return to the initial setup or observed terminal is
            // evidence of a completed game. Never score arbitrary FEN jumps.
            if(current && board.castling==15 && board.fullmove<=2 &&
               (board.fullmove<current->fullmove || (board.fullmove==1 && board.whiteToMove))) complete();
            reset();
            ++visits[board.repetitionHash()];
        }
        current = board;
        cache.clear();
    }

    static std::vector<RankedMove> rank(const std::vector<Move>& legal, const Policy& p) {
        std::vector<RankedMove> moves;
        moves.reserve(legal.size());
        for (const auto& m : legal) moves.push_back({m, 0, p[Board::moveToIndex(m)]});
        normalize(moves);
        return moves;
    }
    static void normalize(std::vector<RankedMove>& moves) {
        if (moves.empty()) return;
        std::sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) {
            if (a.logit != b.logit) return a.logit > b.logit;
            return Board::moveToIndex(a.move) < Board::moveToIndex(b.move);
        });
        const double peak = moves.front().logit;
        double total = 0;
        for (auto& m : moves) {
            m.probability = std::exp(m.logit - peak);
            total += m.probability;
        }
        for (auto& m : moves) m.probability /= total;
    }

    struct Search {
        const MaiaEngine& engine;
        const EvalFn& evaluate;
        const Clock::time_point deadline;
        const int self, opponent;
        Result& result;
        const BatchFn& batch;
        std::unique_ptr<Tokens> buffer = std::make_unique<Tokens>();

        bool stop() {
            if (engine.now() >= deadline) result.expired = true;
            return result.failed || result.expired;
        }
        std::unique_ptr<Prediction> predict(const Board& board, int depth, int a, int b) {
            Board::encodeTokens(board, buffer->data());
            if (stop()) return nullptr;
            if (!evaluate) {
                result.failed = true;
                return nullptr;
            }
            ++result.calls[depth];
            std::unique_ptr<Prediction> p;
            try {
                p = evaluate(*buffer, a, b);
            } catch (const BudgetReached&) {
                --result.calls[depth];
                result.expired = true;
                return nullptr;
            } catch (const InputRejected&) {
                --result.calls[depth];
                result.failed = true;
                return nullptr;
            }
            if (!p || !expectedScore(p->valueLogits) ||
                !std::all_of(p->moveLogits.begin(), p->moveLogits.end(),
                             [](float v) { return std::isfinite(v); })) {
                result.failed = true;
                return nullptr;
            }
            return p;
        }
        // Only ancestors along this branch can contribute hypothetical repeats.
        Terminal terminal(const Board& b, const std::vector<Move>& legal,
                          std::initializer_list<const Board*> ancestors) const {
            const auto hash = b.repetitionHash();
            int n = engine.occurrences(hash) + 1;
            for (const auto* a : ancestors) if (a->repetitionHash() == hash) ++n;
            return b.terminal(n, legal);
        }
        static double outcome(Terminal t) {
            return t == Terminal::Checkmate ? 0.0 : 0.5;
        }

        // Verify forcing checks from Maia candidates within the node limit.
        unsigned nodes=0;
        bool net(const Board& child,int remaining) {
            if(stop() || ++nodes>500 || !child.inCheck()) return false;
            const auto replies=child.generateLegalMoves();
            if(replies.empty()) return true;
            if(remaining<2 || child.halfmove>=100 || child.insufficientMaterial() ||
               engine.occurrences(child.repetitionHash())>=2) return false;
            for(auto r:replies) {
                if(stop() || nodes>500) return false;
                const auto next=child.makeMove(r);
                if(next.halfmove>=100 || engine.occurrences(next.repetitionHash())>=2) return false;
                bool found=false;
                for(auto m:next.generateLegalMoves()) {
                    if(stop() || nodes>500) return false;
                    const Board c=next.makeMove(m);
                    if(c.inCheck() && net(c,remaining-1)) {found=true;break;}
                }
                if(!found) return false;
            }
            return true;
        }
        void first(const Board& root, Analysis& out) {
            const auto& x=out.mind;
            Batch children;
            if(batch && !stop() && !x.reflex) {
                std::vector<Board> boards;
                for(const auto& c:out.lines) boards.push_back(root.makeMove(c.move));
                children=batch(boards,opponent,self);
                if(children.size()!=boards.size()) children.clear();
                else ++result.calls[1];
            }
            for(auto& c:out.lines) {
                if(stop() && children.empty()) break;
                const Board child=root.makeMove(c.move);
                const auto legal=child.generateLegalMoves();
                c.terminal=terminal(child,legal,{});
                if(c.terminal!=Terminal::None) {
                    c.one=1-outcome(c.terminal);
                    c.forcedWin=c.terminal==Terminal::Checkmate;
                    c.worst=*c.one;
                    continue;
                }
                // Visible immediate mate threat is also checked for reflex moves.
                if(x.reflex || self>=1200) for(const auto& r:legal) {
                    if(stop() && children.empty()) break;
                    const auto reply=child.makeMove(r);
                    if(reply.inCheck() && reply.generateLegalMoves().empty()) {
                        c.forcedLoss=true;
                        c.two=0;
                        c.worst=0;
                        break;
                    }
                }
                if(c.forcedLoss) continue;
                auto p=children.empty()?predict(child,1,opponent,self):
                    std::move(children[size_t(&c-out.lines.data())]);
                if(!p) break;
                if(!expectedScore(p->valueLogits) || !std::all_of(p->moveLogits.begin(),p->moveLogits.end(),
                    [](float v){return std::isfinite(v);})) {result.failed=true;return;}
                c.one=1-*expectedScore(p->valueLogits);
                c.worst=*c.one;
                c.opponent=rank(legal,p->moveLogits);
                for(const auto& r:c.opponent)
                    if(r.probability>0) c.entropy-=r.probability*std::log(r.probability);
                if(x.reflex && &c==&out.lines.front() && *c.one>=out.expected-.12 &&
                    scan(root,c.move,self).risk==0 && engine.cfg.latency) return;
            }
        }

        struct Reply {
            Board board;
            double weight, value;
            std::optional<Move> continuation;
        };
        void deepen(const Board& root, Candidate& c,int depth) {
            if (c.opponent.empty()) return;
            const Board child = root.makeMove(c.move);
            std::vector<Reply> replies;
            const size_t limit = std::min<size_t>(2, c.opponent.size());
            double sum = 0, weight = 0;
            for (size_t i = 0; i < limit; ++i) {
                if (stop()) break;
                const auto& r = c.opponent[i];
                const Board second = child.makeMove(r.move);
                const auto legal = second.generateLegalMoves();
                const auto t = terminal(second, legal, {&child});
                Reply reply{second, r.probability, outcome(t), std::nullopt};
                if (t == Terminal::None) {
                    const auto p = predict(second, 2, self, opponent);
                    if (!p) break;
                    reply.value = *expectedScore(p->valueLogits);
                    reply.continuation = rank(legal, p->moveLogits).front().move;
                }
                if(i==0) c.naturalReply=c.worst=reply.value;
                c.worst=std::min(c.worst,reply.value);
                replies.push_back(reply);
                sum += reply.weight * reply.value;
                weight += reply.weight;
            }
            if (weight == 0) return;
            c.two = sum / weight;
            if (depth<3 || replies.size() != limit) return;
            bool allMate = replies.size() == c.opponent.size();
            for (const auto& reply : replies) {
                if (!reply.continuation) { allMate = false; continue; }
                if (stop()) return;
                const Board third = reply.board.makeMove(*reply.continuation);
                const auto legal = third.generateLegalMoves();
                const auto t = terminal(third, legal, {&child, &reply.board});
                double v = 1.0 - outcome(t);
                if (t != Terminal::Checkmate) allMate = false;
                if (t == Terminal::None) {
                    const auto p = predict(third, 3, opponent, self);
                    if (!p) return;
                    v = 1.0 - *expectedScore(p->valueLogits);
                }
                // A partial third ply retains completed second-ply values
                // for replies that could not be extended before the deadline.
                c.worst=std::min(c.worst,v);
                sum += reply.weight * (v - reply.value);
                c.three = std::clamp(sum / weight, 0.0, 1.0);
            }
            c.verified = std::all_of(replies.begin(),replies.end(),[](const Reply& r) {
                return r.continuation.has_value();
            });
            c.forcedWin = allMate;
        }

        void finish(const Board& b,Analysis& out,const std::vector<RankedMove>& raw) const {
            auto& x=out.mind;
            const auto& side=engine.sides[b.whiteToMove];
            const auto& p=x.psi;
            const uint64_t key=x.map.zobrist^engine.salt;
            const bool fast=engine.interval<2.2;
            const double scale=strength(self);
            x.temperature=std::max(.22,p.temperature(self,x.entropy,fast,engine.stats.wave)-
                .03*x.convert-.02*(x.focus>0));
            x.lambda=10+8*scale;
            x.delta=.025-.013*scale;
            bool win=false,save=false;
            const double threshold=calibrate(self).guard;
            int shortest=99;
            double mean=0;
            int count=0;
            for(auto& c:out.lines) {
                const auto child=b.makeMove(c.move);
                if(!x.book) c.vision=scan(b,c.move,self);
                if(c.vision.mate) {c.forcedWin=true;c.one=1;c.mateDistance=1;}
                if(c.vision.mated) c.forcedLoss=true;
                const int deficit=(b.blackMaterial()-b.whiteMaterial())*(b.whiteToMove?1:-1);
                c.rescue=(out.expected<=.30 || (x.map.pieces<=12 && deficit>=2 && out.expected<.5)) && (c.vision.trap || c.vision.stale ||
                    child.insufficientMaterial() || engine.occurrences(child.repetitionHash())>=2);
                if(c.rescue) {c.one=.5;c.two.reset();c.three.reset();}
                // A comparable one-ply value exists across the shortlist.
                // Deeper selective replies only refine that common horizon.
                if(c.one && c.two && !c.forcedLoss && !c.forcedWin && !c.rescue)
                    c.calibrated=c.three?.85 * *c.one + .15 * *c.score():.75 * *c.one + .25 * *c.two;
                if(c.forcedWin) {
                    if(!c.three) c.one=1;
                    c.calibrated=1;
                    if(!c.mateDistance) c.mateDistance=2;
                    shortest=std::min(shortest,c.mateDistance);
                }
                win|=c.forcedWin;
                save|=c.rescue;
                // Illegal tactical choices cannot define the safe EV optimum.
                if(c.score() && (c.forcedWin || c.rescue || (!c.forcedLoss && c.vision.risk<threshold &&
                   !(c.vision.stale && out.expected>=.62)))) out.best=std::max(out.best,*c.score());
                if(!c.opponent.empty()) {mean+=c.entropy;++count;}
            }
            if(count) mean/=count;
            // Stage 1. Freeze membership before style, temperature or sampling.
            double highest=-1,second=-1;
            int least=INT_MAX;
            for(auto& c:out.lines) {
                if(c.score()) c.loss=std::max(0.,out.best-*c.score());
                const bool stale=c.vision.stale && out.expected>=.62;
                const int risk=c.forcedLoss?30000:stale?20000:c.vision.risk;
                least=std::min(least,risk);
                c.safe=win?(c.forcedWin && c.mateDistance==shortest):save?c.rescue:risk<threshold &&
                    (x.book || (!c.score()?out.best==0:c.loss<=floorWidth(self)));
                if(c.safe && c.score()) {
                    double ev=*c.score();
                    if(ev>highest){second=highest;highest=ev;}
                    else second=std::max(second,ev);
                }
            }
            // Before accepting damage on the single-call path, scan the
            // remaining eligible Maia moves for a tactical escape.
            if(x.rootOnly && !x.book && !win && !save && self>=1400 &&
               std::none_of(out.lines.begin(),out.lines.end(),[](const Candidate& c){return c.safe;})) {
                // Prefer forcing replies and limit extra work in very open positions.
                int examined=0;
                for(int pass=0;pass<2 && examined<6;++pass) for(const auto& r:out.ranked) {
                    if(r.probability<.012) break;
                    if((gain(b,r.move)>0)!=(pass==0)) continue;
                    if(std::any_of(out.lines.begin(),out.lines.end(),[&](const Candidate& c){
                        return Board::moveToIndex(c.move)==Board::moveToIndex(r.move);
                    })) continue;
                    if(++examined>6) break;
                    const auto v=scan(b,r.move,self);
                    if(v.risk>=threshold || v.mated || (v.stale && out.expected>=.62)) continue;
                    Candidate escape;
                    escape.move=r.move;
                    escape.prior=r.probability;
                    escape.vision=v;
                    escape.safe=true;
                    out.lines.push_back(std::move(escape));
                    examined=6;
                    break;
                }
            }
            if(std::none_of(out.lines.begin(),out.lines.end(),[](const Candidate& c){return c.safe;})) {
                // No certified option. Mark the exception and minimize forced damage.
                x.emergency=true;
                double best=-1;
                for(auto& c:out.lines) {
                    const int risk=c.forcedLoss?30000:c.vision.stale && out.expected>=.62?20000:c.vision.risk;
                    if(risk==least) best=std::max(best,c.score().value_or(0));
                }
                for(auto& c:out.lines) c.safe=(c.forcedLoss?30000:c.vision.stale && out.expected>=.62?20000:c.vision.risk)==least &&
                    c.score().value_or(0)==best;
            }
            if(!x.emergency && !x.book && self>=1600 && second>=0 && highest-second>=.055)
                for(auto& c:out.lines) if(c.safe && c.score()!=highest) c.safe=false;
            std::vector<RankedMove> pool;
            const auto& last=engine.sides[!b.whiteToMove].last;
            for(auto& c:out.lines) if(c.safe) {
                auto it=std::find_if(out.ranked.begin(),out.ranked.end(),[&](const RankedMove& r){
                    return Board::moveToIndex(r.move)==Board::moveToIndex(c.move);
                });
                auto r=*it;
                const auto m=c.move;
                const auto child=b.makeMove(m);
                const bool us=b.whiteToMove;
                const bool capture=gain(b,m)>0, check=child.inCheck();
                const double force=check?1.:capture?.65:.0;
                const double active=clip(.5+(Board::relativeSquare(m.to,us)/8-Board::relativeSquare(m.from,us)/8)*.16);
                const double load=clip(.18*x.map.tension+.12*c.entropy+std::abs(c.worst-c.one.value_or(c.worst))+.24*force);
                c.forcing=force+.2*active;
                c.effort=load;
                const double attention=clip(1.-.15*std::min({range(m.to,b.findKing(!us)),range(m.to,27),
                    last.to<64?range(m.to,last.to):8}));
                auto& n=c.nudges;
                shape(b,out,c,mean,side,engine.occurrences(child.repetitionHash()),engine.salt);
                const double v=out.expected,ref=.7*p.ema+.3*v;
                const double ev=c.score().value_or(v);
                if(v<.42 || (us?b.whiteMaterial()-b.blackMaterial():b.blackMaterial()-b.whiteMaterial())<0)
                    n[25]=c.rescue?.35:(.5+p.grit)*(.05*force+.025*(c.entropy-mean)-.04*(capture&&!check)+
                        .05*child.isPassedPawn(m.to)+.05*(capture && pieceType(b.sq[m.to])==1));
                if(v<=.30) {
                    if(check && c.times) n[25]+=.12;
                    if(x.map.ending==Ending::Bishop && !capture && child.kingShelter(us)>=b.kingShelter(us))
                        n[25]+=.025;
                    if(x.map.plan==Plan::Wing && !capture && !check) n[25]+=.015;
                }
                n[26]=(.16+.2*scale)*(utility(ev-ref,self,p.tilt)-utility(v-ref,self,p.tilt));
                n[27]=.16*p.tilt*force+.05*(p.confidence+p.momentum)*active+
                    .06*p.anxiety*(child.kingShelter(us)-b.kingShelter(us));
                n[28]=-.2*p.fatigue*load;
                n[29]=.06*(1-scale)*attention;
                n[30]=p.sector==(m.to&7)/3 && !x.refute && !b.inCheck()?.035+.015*p.flow:0;
                n[31]=fast?.035*(force-load):0;
                n[32]=.035*((1-scale)*(attention+c.one.value_or(ev)-ev)+(p.pride+p.tilt)*active);
                n[33]=us?.024*active*(x.ply<30):.025*(x.refute?force:1-load);
                n[34]=.04*engine.stats.wave*(force-load);
                n[35]=.04*(side.unusual*(1-load)+side.accuracy*active);
                const double wave=std::sin(.37*x.ply+6.28*uniform64(engine.salt));
                if(x.canMiss(v,side.misses) && !win && !save && v<.62 && wave>.66 &&
                   c.vision.see>=0 && c.loss>.004 && c.loss<=floorWidth(self)) {
                    c.miss=true;n[9]=.035*wave;
                }
                const auto chunks=spatial(child,m,us);
                n[36]=cohesion(chunks,self);
                n[37]=x.persona.fit(force,active,load,capture,clip(.5+.25*(child.kingShelter(us)-
                    b.kingShelter(us))),chunks[7],chunks[9],m.to%8);
                n[38]=.08*p.boredom*(chunks[3]+active)+.06*p.revenge*force;
                n[39]=.065*p.distraction*(attention-load)-p.doubt*c.loss;
                n[40]=.04*c.trick*(1-p.doubt);
                n[41]=-.06*side.surprise*load;
                c.clampBonus();
                // Heuristic review signals. A low score does not prove human origin.
                if(!x.book && !win && !save && !x.emergency) {
                    const bool quiet=!check && !capture;
                    const auto hash=x.map.zobrist^uint64_t(Board::moveToIndex(m));
                    const bool repeat=std::find(engine.stats.history.begin(),engine.stats.history.end(),hash)!=engine.stats.history.end();
                    const bool retreat=active<.5 || ((m.to%8==0 || m.to%8==7) && pieceType(b.sq[m.from])==1);
                    const bool reversal=side.last.from==m.to && side.last.to==m.from;
                    const double minimum=.013+.005*scale;
                    const bool unusual=c.prior<minimum && std::any_of(out.lines.begin(),out.lines.end(),
                        [&](const Candidate& other){return other.safe && other.prior>=minimum;});
                    c.anomaly=clip(.45*unusual+
                        .35*(quiet && retreat && it-out.ranked.begin()>=3 && attention<.35)+
                        .50*(c.vision.see<=-150 && c.prior<.08 && !c.verified)+
                        .30*(quiet && attention<.15 && c.prior<.04)+.25*repeat+.20*(quiet && reversal));
                }
                r.logit+=c.bonus-x.lambda*std::max(0.,c.loss-x.delta);
                if(x.book) r.logit=std::log(c.bookWeight)+c.bonus;
                // Prefer verified gains, while keeping style expressive for close calls.
                if(c.one && !save && !win && !c.miss) r.logit-=125*std::max(0.,out.best-*c.one-.002);
                pool.push_back(r);
            }
            x.forced=pool.size()==1 || win || save;
            auto candidate=[&](const RankedMove& r)->const Candidate& {
                return *std::find_if(out.lines.begin(),out.lines.end(),[&](const Candidate& c){
                    return Board::moveToIndex(c.move)==Board::moveToIndex(r.move);
                });
            };
            if(pool.size()>1 && !x.book && !win && !save && !x.emergency) {
                const bool clean=std::any_of(pool.begin(),pool.end(),[&](const auto& r){return candidate(r).anomaly<.30;});
                if(clean) pool.erase(std::remove_if(pool.begin(),pool.end(),[&](const auto& r){
                    return candidate(r).anomaly>=.45;
                }),pool.end());
            }
            x.klLimit=.45+.35*scale;
            // Minimum KL needed to make this move top-ranked, before sampling.
            // Pool the leading logits until the geometric mean dominates the rest.
            auto feasible=[&](const RankedMove& r) {
                const auto id=Board::moveToIndex(r.move);
                const auto it=std::find_if(raw.begin(),raw.end(),[&](const auto& a){return Board::moveToIndex(a.move)==id;});
                double logMean=std::log(std::max(1e-300,it->probability)),mass=1-it->probability;
                int n=1;
                for(auto a=raw.begin();a!=it && a->probability>std::exp(logMean);++a) {
                    logMean+=(std::log(a->probability)-logMean)/(++n);
                    mass-=a->probability;
                }
                return mass+n*std::exp(logMean)>std::exp(-x.klLimit+.0002);
            };
            if(!x.book && !win && !save && pool.size()>1 && std::any_of(pool.begin(),pool.end(),feasible))
                pool.erase(std::remove_if(pool.begin(),pool.end(),[&](auto& r){return !feasible(r);}),pool.end());
            normalize(pool);
            if(pool.size()>1) {
                const double gap=pool[0].logit-pool[1].logit;
                x.temperature=std::max(.22,x.temperature-.04*std::tanh(gap));
            }
            for(auto& r:pool) r.logit/=x.temperature;
            normalize(pool);
            size_t pick=0;
            if(x.book) {
                double draw=uniform64(key);
                while(pick+1<pool.size() && (draw-=pool[pick].probability)>0) ++pick;
            } else if(!x.forced && !x.reflex && !result.expired) {
                const size_t k=size_t(std::clamp(int(std::lround(3+3*scale-p.fatigue-p.anxiety)),2,6));
                if(pool.size()>k) pool.resize(k);
                std::array<double,6> costs{};
                for(size_t i=0;i<pool.size();++i) costs[i]=candidate(pool[i]).effort;
                pick=race(pool,costs,self,p,key);
            }
            // The host uses argmax. Project the displayed distribution toward
            // raw Maia while retaining that argmax. Measure after float rounding.
            auto& moves=out.ranked;
            int index=Board::moveToIndex(pool[pick].move);
            if(!x.reflex && !x.forced && !x.book && !win && !save && !x.emergency && !result.expired) {
                // Narrow further to sound alternatives before applying extreme styles.
                double preference=-1e9;
                const int sampled=index;
                for(const auto& r:pool) {
                    const auto& c=candidate(r);
                    if(!c.score() || c.loss>(c.miss?.015:.009)) continue;
                    const int id=Board::moveToIndex(c.move);
                    const double style=(p.fatigue>=.85?-c.effort:p.tilt>=.85?c.forcing:double(id==sampled))-12*c.loss;
                    if(style>preference) {preference=style;index=id;}
                }
            }
            // Reuse the immutable reply scans during the final blunder check.
            if(!x.forced && !x.emergency && !x.book && (self>=1400 || p.doubt>.5)) {
                auto sound=[&](const RankedMove& r) {
                    const auto& c=candidate(r);
                    return c.safe && !c.vision.mated && c.vision.risk<threshold &&
                        !(c.vision.stale && out.expected>=.62) && c.anomaly<.45;
                };
                const auto selected=std::find_if(pool.begin(),pool.end(),[&](const RankedMove& r){
                    return Board::moveToIndex(r.move)==index;
                });
                if(selected!=pool.end() && !sound(*selected)) {
                    auto next=std::find_if(pool.begin(),pool.end(),sound);
                    if(next!=pool.end()) {
                        index=Board::moveToIndex(next->move);
                        x.psi.doubt=clip(x.psi.doubt+.08);
                    }
                }
            }
            for(const auto& c:out.lines) if(Board::moveToIndex(c.move)==index) {
                x.book=c.family;
                x.anomaly=c.anomaly;
            }
            auto& logits=out.prediction.moveLogits;
            logits.fill(-std::numeric_limits<float>::infinity());
            for(double weight:{1.,.5,.25,0.}) {
                if(result.expired && !count && weight>0) continue;
                moves=raw;
                for(auto& m:moves) {
                    for(const auto& a:pool) if(Board::moveToIndex(a.move)==Board::moveToIndex(m.move))
                        m.logit+=weight*(a.logit*x.temperature-m.logit);
                    m.logit=(m.logit-raw.front().logit)/(1-weight*(1-x.temperature));
                }
                normalize(moves);
                size_t chosen=0;
                while(Board::moveToIndex(moves[chosen].move)!=index) ++chosen;
                double combined=moves[chosen].probability;
                size_t above=0;
                while(above<chosen && moves[above].probability>combined/(above+1))
                    combined+=moves[above++].probability;
                double level=std::log(std::max(1e-300,combined/(above+1)));
                if(weight==0.) {
                    // Minimum forward KL for a prescribed argmax pools log probabilities.
                    level=std::log(std::max(1e-300,moves[chosen].probability));
                    above=0;
                    while(above<chosen && std::log(moves[above].probability)>level) {
                        level+=(std::log(moves[above].probability)-level)/(above+2);
                        ++above;
                    }
                }
                for(size_t i=0;i<moves.size();++i) {
                    auto& m=moves[i];
                    double relative=i<above?0:std::log(std::max(1e-300,m.probability))-level;
                    const float z=i==chosen?0.f:static_cast<float>(std::clamp(relative,-65504.,-.0001));
                    logits[Board::moveToIndex(m.move)]=z;
                    m.logit=z;
                }
                normalize(moves);
                x.divergence=x.kl=x.js=0;
                double h=0,h0=0;
                for(const auto& r:raw) for(const auto& m:moves)
                    if(Board::moveToIndex(r.move)==Board::moveToIndex(m.move)) {
                        // E014 Jensen-Shannon divergence in nats with zero-mass limits.
                        const auto mid=.5*(r.probability+m.probability);
                        if(r.probability>0) x.js+=.5*r.probability*std::log(r.probability/mid);
                        if(m.probability>0) x.js+=.5*m.probability*std::log(m.probability/mid);
                        x.divergence+=.5*std::abs(m.probability-r.probability);
                        if(r.probability>0) h0-=r.probability*std::log(r.probability);
                        if(m.probability>0) {
                            h-=m.probability*std::log(m.probability);
                            // E013 KL using raw logits for tiny probabilities.
                            x.kl+=m.probability*(std::log(m.probability)-std::log(raw.front().probability)
                                -(r.logit-raw.front().logit));
                        }
                    }
                // E016 Entropy ratio, with a separate forced-zero convention.
                x.ratio=h0>0?h/h0:1;
                // Temperature controls the draw. Do not turn a strong prior
                // into near certainty on the host arrows just by sharpening it.
                const bool spike=moves.front().probability>std::max(.985,raw.front().probability+1e-7);
                if(!spike && (x.forced || x.book || (x.kl<=x.klLimit && x.ratio>=.65))) break;
            }
            if(!x.forced && !x.book) {
                x.anomaly=clip(x.anomaly+.40*(x.kl>x.klLimit));
                x.flagged=int(x.anomaly>=.45 || x.kl>x.klLimit);
            }
        }

        std::shared_ptr<Analysis> run(const Board& b) {
            auto out = std::make_shared<Analysis>();
            const auto legal = b.generateLegalMoves();
            out->terminal = b.terminal(engine.occurrences(b.repetitionHash()), legal);
            if (out->terminal != Terminal::None) {
                out->expected = outcome(out->terminal);
                return out;
            }
            auto base = predict(b, 0, self, opponent);
            if (!base) return {};
            out->expected = *expectedScore(base->valueLogits);
            out->prediction.valueLogits = base->valueLogits;
            const auto raw=rank(legal,base->moveLogits);
            out->raw=raw.front().move;
            const auto& side=engine.sides[b.whiteToMove];
            const auto mode=context(b,side,engine.stats,engine.interval,engine.salt,self,out->expected,0,0);
            const int lift=self>=1400?(mode.convert || mode.refute || side.psi.flow>.65?250:150):
                static_cast<int>(40+100*strength(self));
            const int lifted=std::min(2600,self+lift);
            const auto speed=[&]{return engine.cfg.latency?*engine.cfg.latency:0.;};
            auto high=lifted<=self || speed()>18?nullptr:predict(b,0,lifted,opponent);
            if(result.failed) return {};
            if(high) for(const auto& m:legal) {
                const int i=Board::moveToIndex(m);
                base->moveLogits[i]=static_cast<float>(.65*base->moveLogits[i]+.35*high->moveLogits[i]);
            }
            const auto stronger=high?rank(legal,high->moveLogits):raw;
            out->ranked=rank(legal,base->moveLogits);
            double h=0;
            for(const auto& r:out->ranked) if(r.probability>0) h-=r.probability*std::log(r.probability);
            auto& x=out->mind;
            x=context(b,engine.sides[b.whiteToMove],engine.stats,engine.interval,engine.salt,
                      self,out->expected,h,out->ranked.front().probability);
            x.persona=identity(engine.salt,engine.stats.games,b.whiteToMove,out->expected,
                x.map.ending!=Ending::None,x.psi,engine.cfg.persona);
            if(engine.cfg.latency) x.depth=std::min(x.depth,2);
            if(speed()>15) x.depth=1;
            x.rootOnly=speed()>45;
            if(engine.cfg.latency) x.limit=speed()>45?6:speed()>15?3:4;
            const bool early=engine.cfg.openings && x.ply<=(self<1400?6:15) && x.map.pieces>=20;
            const auto* entries=early?lookup(x.map.zobrist):std::end(book);
            if(early && x.ply<=5 && !gain(b,out->ranked.front().move)) x.reflex=false;
            for(const auto& m:out->ranked) {
                int family=0;
                double weight=0;
                for(auto a=entries;a!=std::end(book) && a->key==x.map.zobrist;++a) {
                    if(a->from!=m.move.from || a->to!=m.move.to) continue;
                    if(a->role=='C') continue;
                    const auto& prev=engine.stats.recent;
                    const bool seen=std::find(prev.begin(),prev.end(),a->family)!=prev.end();
                    const double mood=1+.25*(side.psi.flow-side.psi.fatigue)*(a->family%2?1:-1);
                    const double w=openingFit(x.persona,x.psi,a->family,m.move,b.whiteToMove)*mood*(a->role=='B'?5.:1.)*(seen?.08:1.)*(.5+uniform64(engine.salt^a->family));
                    if(w>weight){weight=w;family=a->family;}
                }
                const bool eligible=m.probability>=.012 && int(out->lines.size())<std::min(engine.cfg.candidates,x.limit);
                if(!eligible && !family) {
                    const auto child=b.makeMove(m.move);
                    // A checking move can fall just outside the short list. Verify a
                    // one-reply mate before spending effort on longer lines.
                    const bool mate=child.inCheck() && child.generateLegalMoves().empty();
                    if(!mate && self>=1400 && m.probability>=.012 && child.inCheck() &&
                       child.generateLegalMoves().size()==1 && net(child,2)) {
                        Candidate forced;
                        forced.move=m.move;
                        forced.prior=m.probability;
                        forced.forcedWin=true;
                        forced.mateDistance=2;
                        forced.one=forced.worst=1;
                        out->lines.push_back(std::move(forced));
                        continue;
                    }
                    const bool rescue=x.map.pieces<=12 && out->expected<.5 &&
                        (engine.occurrences(child.repetitionHash())>=2 || child.insufficientMaterial() ||
                         scan(b,m.move,self).trap);
                    if(!mate && !rescue) continue;
                }
                Candidate c;
                c.move=m.move;
                c.prior=m.probability;
                c.family=family;
                c.bookWeight=weight*(.2+std::sqrt(c.prior));
                auto prob=[&](const auto& sorted) {
                    for(const auto& r:sorted)
                        if(Board::moveToIndex(m.move)==Board::moveToIndex(r.move)) return r.probability;
                    return 0.;
                };
                c.lift=prob(stronger)/std::max(.01,prob(raw));
                out->lines.push_back(std::move(c));
            }
            if(out->lines.empty()) return {};
            if(std::any_of(out->lines.begin(),out->lines.end(),[](auto& c){return c.family!=0;})) {
                for(auto& c:out->lines) if(!c.family) {
                    const auto child=b.makeMove(c.move);
                    if(child.inCheck() && child.generateLegalMoves().empty()) c.bookWeight=1;
                }
                for(auto& c:out->lines) if(c.bookWeight) {
                    const auto v=scan(b,c.move,self);
                    c.vision=v;
                    if(!v.mate && (v.risk>=150 || v.stale)) c.bookWeight=0;
                }
                auto& lines=out->lines;
                if(std::none_of(lines.begin(),lines.end(),[](auto& c){return c.bookWeight>0;})) {
                    for(auto& c:lines) c.family=0;
                    lines.erase(std::remove_if(lines.begin(),lines.end(),[](auto& c){return c.prior<.012;}),lines.end());
                    if(lines.empty()) return {};
                } else {
                lines.erase(std::remove_if(lines.begin(),lines.end(),[](auto& c){return !c.bookWeight;}),lines.end());
                if(x.ply<2 && lines.size()>1) {
                    const int prior=engine.stats.lastStart[b.whiteToMove];
                    lines.erase(std::remove_if(lines.begin(),lines.end(),[&](const auto& c){
                        return Board::moveToIndex(c.move)==prior;
                    }),lines.end());
                }
                x.book=lines.front().family;
                }
                x.reflex=false;
            }
            if(!x.rootOnly && std::none_of(out->lines.begin(),out->lines.end(),[](auto& c){return c.forcedWin;}) && (!x.book || (x.ply>=2 && out->lines.size()>1 && speed()<=15))) first(b,*out);
            auto& top=out->lines.front();
            if(top.forcedLoss || (top.one && *top.one<out->expected-.12)) x.reflex=false;
            // Investigate strong policy/value disagreements instead of accepting a reflex.
            if(x.reflex && top.one && std::any_of(out->lines.begin(),out->lines.end(),
                [&](const auto& c){return c.one && *c.one>*top.one+.025;})) x.reflex=false;
            if(!x.book && self>=1200) {
                bool solved=false;
                const int maxMate=self>=2200?4:self>=1800?3:2;
                for(int depth=2;depth<=maxMate && !solved;++depth) {
                    for(auto& c:out->lines) {
                        if(stop()) break;
                        if(c.terminal!=Terminal::None || c.forcedLoss) continue;
                        const auto child=b.makeMove(c.move);
                        if(child.inCheck() && net(child,depth)) {
                            c.forcedWin=true;
                            c.mateDistance=depth;
                            c.one=c.worst=1;
                            solved=true;
                            break;
                        }
                    }
                }
                for(size_t i=0;x.depth>=2 && i<out->lines.size() && i<size_t(engine.cfg.deepCandidates);++i) {
                    if(x.reflex || stop() || out->lines[i].forcedWin) break;
                    deepen(b,out->lines[i],x.depth);
                }
            }
            if(result.failed) return {};
            finish(b,*out,raw);
            return out;
        }
    };

public:
    explicit MaiaEngine(Settings settings = {}, NowFn clock = Clock::now)
        : cfg(settings), now(std::move(clock)) {
        cfg.candidates = std::clamp(cfg.candidates, 1, 64);
        cfg.deepCandidates = std::clamp(cfg.deepCandidates, 0, cfg.candidates);
        cfg.budget = std::clamp(cfg.budget, std::chrono::milliseconds(0),
                                std::chrono::milliseconds(60000));
    }
    void reset() {
        sides[0]=sides[1]=Side{};
        for(auto& s:sides) {
            s.psi=cfg.initial;
            if(stats.games) {s.psi.confidence=stats.confidence;s.psi.revenge=stats.revenge*.7;}
            s.psi.fatigue=std::max(s.psi.fatigue,stats.fatigue*.55);
            s.psi.tilt=std::max(s.psi.tilt,stats.tilt*.5);
        }
        lastMove.reset();
        interval=5;
        gameLoss=0;
        samples=0;
        completed=false;
        observation.reset();
        observed="-";
        salt=mix64(cfg.seed ^ stats.games);
        current.reset();
        plies = 0;
        visits.clear();
        cache.clear();
    }
    const Side& side(bool white) const { return sides[white]; }
    SessionStats session() const { return stats; }
    void restore(SessionStats s) { stats=s; reset(); }
    const char* observedQuality() const { return observed; }
    size_t plyCount() const { return plies; }
    int occurrences(uint64_t hash) const {
        const auto it = visits.find(hash);
        return it == visits.end() ? 0 : it->second;
    }
    std::chrono::milliseconds budget() const { return cfg.budget; }

    // A captured FEN must match this request exactly. With no capture, only a
    // unique match among current and its legal successors is admissible.
    std::optional<Board> reconcile(const Tokens& tokens, const Board* snapshot,
                                   bool clocksProvided = true) const {
        const auto requested = placementHash(tokens);
        auto encoded = std::make_unique<Tokens>();
        auto matches = [&](const Board& b) {
            Board::encodeTokens(b, encoded->data());
            return placementHash(*encoded) == requested &&
                std::memcmp(encoded->data(), tokens.data(), sizeof(float) * tokens.size()) == 0;
        };
        if (snapshot) {
            if (!snapshot->validPosition() || !matches(*snapshot)) return std::nullopt;
            if (clocksProvided || !current) return *snapshot;
            // Four-field FEN has no clocks. Only carry forward counters from
            // an observed poll or a proven one-move continuation.
            auto withClocks = [&](const Board& known) -> std::optional<Board> {
                Board restored = *snapshot;
                restored.fullmove = known.fullmove;
                restored.halfmove = known.halfmove;
                Board comparable = known;
                if (restored.epSquare < 0 && known.epSquare >= 0 &&
                    known.repetitionHash() == restored.repetitionHash()) comparable.epSquare = -1;
                if (same(restored, comparable)) return restored;
                return std::nullopt;
            };
            if (auto poll = withClocks(*current)) return poll;
            for (const auto& m : current->generateLegalMoves())
                if (auto next = withClocks(current->makeMove(m))) return next;
            return *snapshot;
        }
        if (!current) return std::nullopt;
        std::optional<Board> match;
        if (matches(*current)) match = current;
        for (const auto& m : current->generateLegalMoves()) {
            const auto next = current->makeMove(m);
            if (matches(next)) {
                if (match) return std::nullopt;
                match = next;
            }
        }
        return match;
    }

    Result analyze(const Board& board, int self, int opponent, const EvalFn& evaluate,
                   std::optional<Clock::time_point> start = std::nullopt,const BatchFn& batch={}) {
        Result result;
        const auto began = start ? *start : now();
        const auto deadline = began + cfg.budget;
        if (!board.validPosition() || self < 0 || self > 5000 || opponent < 0 || opponent > 5000) {
            result.failed = true;
            return result;
        }
        observe(board,began);
        for (const auto& cached : cache) {
            if (cached.hash == board.hash() && cached.self == self && cached.opponent == opponent) {
                result.hit = true;
                result.output = cached.output;
                break;
            }
        }
        if (!result.hit) {
            try {
                Search search{*this, evaluate, deadline, self, opponentElo(self,sides[board.whiteToMove].accuracy), result,batch};
                result.output = search.run(board);
            } catch (...) {
                result.failed = true;
                result.output.reset();
            }
            if (result.output) {
                if (cache.size() == 14) cache.erase(cache.begin());
                cache.push_back({board.hash(), self, opponent, result.output});
            }
        }
        observation=result.output;
        if(observation && observation->terminal!=Terminal::None) {
            if(!completed && observation->terminal==Terminal::Checkmate)
                stats.revenge=clip(stats.revenge+.18);
            complete();
        }
        const auto end = now();
        result.expired |= end >= deadline;
        result.milliseconds = std::chrono::duration<double, std::milli>(end - began).count();
        return result;
    }
};
} // namespace cap
