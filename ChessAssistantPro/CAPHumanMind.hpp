#pragma once
#include "CAPPosition.hpp"
#include <array>

namespace cap {
inline double clip(double v) {return std::clamp(v,0.,1.);}
struct Calibration { int elo; double temp,width,guard,rho; int horizon; };
inline constexpr Calibration slider[]={
    {400,1.04,.145,500,.30,1},{600,.98,.130,450,.35,1},{800,.92,.110,350,.40,1},
    {1000,.85,.088,250,.45,2},{1200,.78,.068,200,.50,2},{1400,.70,.052,160,.56,2},
    {1600,.62,.040,150,.62,2},{1800,.54,.030,150,.68,3},{2000,.47,.024,140,.74,3},
    {2200,.42,.018,130,.80,4},{2400,.37,.016,120,.85,4},{2800,.33,.014,110,.90,4},
    {3200,.30,.013,100,.93,4},{3500,.28,.012,100,.95,4}
};
// E020 Continuous interpolation for the real-valued controls.
inline Calibration calibrate(int e) {
    auto a=slider[0];
    if(e<=a.elo) return a;
    for(auto b:slider) {
        if(e<=b.elo) {
            const double t=double(e-a.elo)/(b.elo-a.elo);
            auto mix=[t](double x,double y){return x+t*(y-x);};
            return {e,mix(a.temp,b.temp),mix(a.width,b.width),mix(a.guard,b.guard),
                    mix(a.rho,b.rho),e==b.elo?b.horizon:a.horizon};
        }
        a=b;
    }
    return a;
}
inline double floorWidth(int e) {return calibrate(e).width;}
inline double ceiling(int e) {return calibrate(e).temp;}
namespace perception {
inline double radius(int elo) { // E026 Earlier complete specification.
    return 1.65+4.85/(1+std::exp((1400.-std::clamp(elo,400,3500))/420.));
}
inline double fixation(int sq,int last,double sigma) { // E021
    if(last<0 || last>=64) return 0;
    const int dx=sq%8-last%8,dy=sq/8-last/8;
    return std::exp(-(dx*dx+dy*dy)/(2*sigma*sigma));
}
inline double kings(int sq,int a,int b) { // E022
    auto dist=[sq](int k){return std::max(std::abs(sq%8-k%8),std::abs(sq/8-k/8));};
    return std::exp(-std::min(dist(a),dist(b))/1.8);
}
inline double center(int sq) { // E023
    const double dx=sq%8-3.5,dy=sq/8-3.5;
    return std::exp(-.35*(dx*dx+dy*dy));
}
// Lazy per-position map. An absent last move contributes no fixation.
struct Map {
    const Board& board;
    int last,white,black;
    double sigma;
    std::array<double,64> cache{};
    Map(const Board& b,int previous,int elo):board(b),last(previous),
        white(b.findKing(true)),black(b.findKing(false)),sigma(radius(elo)) {cache.fill(-1);}
    double at(int sq) { // E024
        if(cache[sq]>=0) return cache[sq];
        const int w=board.attackCount(sq,true),b=board.attackCount(sq,false);
        const bool loose=(isWhite(board.sq[sq]) && b && !w) ||
                         (isBlack(board.sq[sq]) && w && !b);
        return cache[sq]=.30*fixation(sq,last,sigma)+.25*kings(sq,white,black)+
            .15*center(sq)+.15*(w && b)+.15*loose;
    }
    double attention(const Move& m) { // E025
        return .45*at(m.from)+.55*at(m.to);
    }
};
}
namespace policy {
constexpr double epsilon=1e-15;
inline double anchor(double prob) {return std::log(std::max(prob,epsilon));} // E001
inline double ambiguity(double h,size_t count) { // E007
    return clip(h/std::log(double(std::max<size_t>(count,2))));
}
inline double envelope(double delta,double limit) { // E003
    return limit*std::tanh(delta/limit);
}
inline double lossPenalty(double loss,double soft,double lambda) { // E012
    return lambda*std::pow(std::max(0.,loss-soft),1.35);
}
inline double shrinkage(double kl,double limit) { // E015
    return std::clamp((kl-limit)/(kl+epsilon),0.,.85);
}
}
inline double utility(double d,int e,double tilt) {
    return d>=0?std::pow(d,.82):-(1.5+.45*(1-strength(e)+tilt))*std::pow(-d,.86);
}
struct Psyche {
    double confidence=.5,tilt=0,flow=0,fatigue=0,anxiety=0,momentum=.5,pride=0,grit=0,ema=.5;
    double distraction=0,boredom=0,revenge=0,doubt=0;
    double intuition=.5,peak=.5;
    int quiet=0;
    int lead=0,sector=-1;
    void evolve(int e,double prev,double v,double h,bool accurate,bool surprise,
                double danger,unsigned games,int file,double aggression,double accuracy,bool alarm=false,double pressure=0,bool recentLoss=false) {
        const double rho=calibrate(e).rho, d=v-prev;
        const auto old=*this;
        confidence=clip(.92*confidence+.04+.18*std::tanh(4*d)-.12*tilt+.08*flow); // E101
        tilt=clip((1-.32*rho)*tilt+.55*std::max(0.,-d-.06)*(1+(prev>.60))+.10*surprise); // E102
        flow=clip(.88*flow+.14*(accurate && h>1.05)-.18*old.tilt-.15*fatigue-.2*distraction); // E103
        fatigue=clip(fatigue+.006*(.35+.65*h/2.2)*(1+.1*games)/(1+.55*rho)); // E104
        anxiety=clip(.7*anxiety+.35*danger+.30*std::abs(d)+.20*pressure); // E105
        momentum=clip(.76*momentum+.24/(1+std::exp(-6*d))); // E106
        lead=v>.72?std::min(4,lead+1):0;
        pride=clip(.87*pride+.1*(v>.72)+.06*old.confidence-.28*(d<-.05)-.20*old.anxiety); // E107
        grit=clip(.8*grit+.22*(v<.42)+.12*revenge-.14*old.fatigue); // E108
        quiet=h<.85 && !alarm?std::min(100,quiet+1):0;
        distraction=clip(.83*distraction+.09*old.fatigue+.07*boredom-.45*alarm-.30*surprise); // E109
        boredom=clip(.91*boredom+.09*(h<.85 && std::abs(d)<.02)-.4*alarm); // E110
        revenge=clip((1-.22*rho)*revenge+.25*recentLoss+.15*(surprise && aggression>.5)); // E111
        intuition=clip(.84*intuition+.12*old.flow+.08*old.confidence-.2*old.anxiety-.18*surprise); // E112
        const double arousal=.45*anxiety+.30*tilt+.25*revenge;
        const double alert=std::exp(-2.8*(arousal-.42)*(arousal-.42)); // E113
        // E114 Each row has absolute sum at most .04, bounding the spectral radius.
        doubt=clip(.61*doubt+.19*anxiety+.24*surprise+.22*std::abs(d)-.12*flow+.04*old.distraction);
        confidence=clip(confidence+.03*(accuracy-.5)*alert-.01*old.doubt);
        ema=.7*ema+.3*v; // E081
        peak=std::max(peak,v);
        if(sector<0 || std::abs(d)>.09 || danger>.65 || accurate) sector=file/3;
    }
    double temperature(int e,double h,bool fast,double form) const {
        const double cap=ceiling(e);
        const double mood=.05*tilt-.11*flow+.03*fatigue+.02*distraction-.04*form-.03*fast+.07*clip(h)-.05; // E005
        return std::clamp(cap*(.96+mood),.22,cap);
    }
};
inline double nextForm(double previous,uint64_t seed) {
    // E181 Exact OU transition with unit step and stationary sigma 0.18, clipped at boundaries.
    const double a=std::exp(-.12);
    const double normal=std::sqrt(-2*std::log(std::max(1e-15,uniform64(seed))))*
                        std::cos(6.283185307179586*uniform64(seed+1));
    return std::clamp(a*previous+.18*std::sqrt(1-a*a)*normal,-1.,1.);
}

struct LocalMoves {
    Move list[256];
    int n=0;
    Move* begin(){return list;}
    Move* end(){return list+n;}
    void push_back(Move m){if(n<256) list[n++]=m;}
};
inline int cp(Piece p) {
    constexpr int cost[]={0,100,320,330,500,900,20000};
    return cost[pieceType(p)];
}
inline int gain(const Board& b,Move m) {
    return cp(b.sq[m.to])+(m.promo?cp(static_cast<Piece>(m.promo))-100:0)+
        100*(pieceType(b.sq[m.from])==1 && m.to==b.epSquare);
}
// Enumerate legal recaptures only, allowing either player to stop exchanging.
inline int exchange(const Board& b,int square) {
    if(!b.isAttacked(square,b.whiteToMove)) return 0;
    // Exchange targets are occupied. Generate just captures of that square,
    // including all promotion choices. The ordinary legality test handles pins.
    int best=0;
    const bool us=b.whiteToMove;
    if(!isColor(b.sq[square],!us)) return 0;
    for(int from=0;from<64;++from) {
        if(!isColor(b.sq[from],us)) continue;
        const int kind=pieceType(b.sq[from]);
        const int dx=square%8-from%8,dy=square/8-from/8;
        if(kind==1) {
            if(std::abs(dx)!=1 || dy!=(us?1:-1)) continue;
        } else if(kind==2) {
            if(std::abs(dx*dy)!=2) continue;
        } else if(kind==6) {
            if(std::max(std::abs(dx),std::abs(dy))!=1) continue;
        } else {
            const bool diagonal=std::abs(dx)==std::abs(dy);
            if((kind==3 && !diagonal) || (kind==4 && diagonal) || (!diagonal && dx && dy)) continue;
            const int step=(dx>0)-(dx<0)+8*((dy>0)-(dy<0));
            int k=from+step;
            while(k!=square && b.sq[k]==EMPTY) k+=step;
            if(k!=square) continue;
        }
        const bool promotes=kind==1 && square/8==(us?7:0);
        for(int promo=promotes?5:0;promo>=(promotes?2:0);--promo) {
            Move r{static_cast<uint8_t>(from),static_cast<uint8_t>(square),static_cast<uint8_t>(promo)};
            const int worth=gain(b,r);
            if(worth>best && b.isLegalAfterMove(r))
                best=std::max(best,worth-exchange(b.makeMove(r),square));
        }
    }
    return best;
}
struct Vision {
    int see=0,risk=0;
    bool mate=false,trap=false,stale=false,mated=false;
};
inline Vision scan(const Board& b,Move m,int elo,int rejectAt=30001,bool counterplay=false) {
    Vision v;
    auto c=b.makeMove(m);
    LocalMoves replies;
    c.generateInto(replies);
    if(!replies.n) {
        v.mate=c.inCheck();
        v.stale=!v.mate;
        return v;
    }
    const int won=gain(b,m);
    v.see=won-exchange(c,m.to);
    // A recapture can expose a different piece. Credit only a legal,
    // exchange-safe countercapture, independently for every damaging reply.
    auto loss=[&](const Board& d,Move r) {
        int debt=gain(c,r)-won-exchange(d,r.to);
        if(counterplay && debt>=150 && !d.inCheck()) {
            LocalMoves answers;
            d.generateInto(answers);
            for(auto a:answers) {
                if(a.to==r.to || gain(d,a)<gain(c,r)-won) continue;
                if(gain(d,a)-exchange(d.makeMove(a),a.to)>=gain(c,r)-won) return 0;
            }
        }
        return debt;
    };
    if(counterplay && v.see<=-150) {
        int worst=0;
        for(auto r:replies) if(r.to==m.to)
            worst=std::max(worst,loss(c.makeMove(r),r));
        v.see=-worst;
    }
    v.risk=std::max(0,-v.see);
    int count=0;
    std::array<int,16> pieces{};
    if(elo>=1400 && won<300) for(int i=0;i<64 && count<16;++i)
        if(isColor(c.sq[i],b.whiteToMove) && cp(c.sq[i])>=300) pieces[count++]=i;
    bool allDraw=true;
    for(auto r:replies) {
        if(v.risk>=rejectAt) return v; // No improvement possible for this discarded escape.
        const auto d=c.makeMove(r);
        const bool check=d.inCheck();
        if(check || (allDraw && replies.n<=3)) {
            LocalMoves next;
            d.generateInto(next);
            if(!next.n && check) {v.mated=true;v.risk=30000;return v;}
            if(next.n) allDraw=false;
        } else allDraw=false;
        if(gain(c,r)>won && (gain(c,r)>=300 || r.promo))
            v.risk=std::max(v.risk,loss(d,r));
        if(elo<1400 || won>=300 || pieceType(c.sq[r.from])==6) continue;

        // Test the moving piece directly. Avoid two full attack counts per target.
        const int kind=pieceType(d.sq[r.to]);
        int targets=0;
        std::array<int,8> squares{};
        for(int n=0;n<count && targets<8;++n) {
            const int i=pieces[n];
            if(i==r.to) continue;
            const int dx=i%8-r.to%8,dy=i/8-r.to/8;
            if(kind==1) {if(std::abs(dx)!=1 || dy!=(c.whiteToMove?1:-1)) continue;}
            else if(kind==2) {if(std::abs(dx*dy)!=2) continue;}
            else {
                const bool diagonal=std::abs(dx)==std::abs(dy);
                if((!diagonal && dx && dy) || (kind==3 && !diagonal) || (kind==4 && diagonal)) continue;
                const int step=(dx>0)-(dx<0)+8*((dy>0)-(dy<0));
                int j=r.to+step;
                while(j!=i && d.sq[j]==EMPTY) j+=step;
                if(j!=i) continue;
            }
            if(cp(d.sq[i])>cp(d.sq[r.to]) || !d.isAttacked(i,b.whiteToMove)) squares[targets++]=i;
        }
        if(targets>=2) {
            if(d.isAttacked(r.to,b.whiteToMove) && !d.isAttacked(r.to,c.whiteToMove)) continue;
            // A fork is harmless if a legal recapture, interposition or
            // countercheck saves both targets without losing material.
            LocalMoves answers;
            d.generateInto(answers);
            bool saved=false;
            for(auto a:answers) {
                const Board next=d.makeMove(a);
                if(a.to==r.to && gain(d,a)>=exchange(next,a.to)) {saved=true;break;}
                if(next.inCheck() && gain(d,a)>=exchange(next,a.to)) {saved=true;break;}
                bool exposed=false;
                for(int j=0;j<targets;++j) {
                    const int sq=a.from==squares[j]?a.to:squares[j];
                    if(pieceType(next.sq[sq])!=6 && exchange(next,sq)>=150+gain(d,a)) {
                        exposed=true;break;
                    }
                }
                if(!exposed) {saved=true;break;}
            }
            if(!saved) v.risk=std::max(150,v.risk);
        }
    }
    v.trap=allDraw;
    return v;
}
} // namespace cap
