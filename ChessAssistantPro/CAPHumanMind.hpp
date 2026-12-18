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
inline double utility(double d,int e,double tilt) {
    return d>=0?std::pow(d,.82):-(1.5+.45*(1-strength(e)+tilt))*std::pow(-d,.86);
}
struct Psyche {
    double confidence=.5,tilt=0,flow=0,fatigue=0,anxiety=0,momentum=.5,pride=0,grit=0,ema=.5;
    double distraction=0,boredom=0,revenge=0,doubt=0;
    int quiet=0;
    int lead=0,sector=-1;
    void evolve(int e,double prev,double v,double h,bool accurate,bool surprise,
                double danger,unsigned games,int file,double aggression,double accuracy,bool alarm=false) {
        const double rho=calibrate(e).rho, d=v-prev;
        const double oldTilt=tilt;
        confidence=clip(.92*confidence+.08*(.48+.12*rho)+.16*std::tanh(4*d)-.04*tilt);
        tilt=clip((1-.32*rho)*tilt+.7*std::max(0.,-d-.06)*(1+(prev>.6))+.10*surprise);
        flow=clip(.88*flow+.14*(accurate && h>1.1)-.14*oldTilt-.08*fatigue+.04*(accuracy-.5));
        fatigue=clip(fatigue+.006*(.35+.65*h/2.2)*(1+.12*std::min(16u,games))/(1+.5*rho));
        anxiety=clip(.7*anxiety+.3*clip(danger+.2*aggression-std::min(0.,d)));
        momentum=clip(.8*momentum+.1*(1+std::tanh(6*d)));
        lead=v>.72?std::min(4,lead+1):0;
        pride=clip(.87*pride+.13*(lead>=4));
        grit=clip(.8*grit+.2*clip((.42-v)*4));
        quiet=h<.85 && !alarm?std::min(100,quiet+1):0;
        boredom=clip(.91*boredom+.085*(quiet>=5)+.012*fatigue-.21*alarm);
        distraction=clip((alarm?.15:.83)*distraction+.08*boredom+.065*fatigue-.1*alarm);
        revenge=clip((.92-.12*rho)*revenge+.35*std::max(0.,-d)+.08*surprise);
        doubt=clip(.61*doubt+.19*anxiety+.24*surprise+.22*std::abs(d)-.12*flow);
        ema=.8*ema+.2*v;
        if(sector<0 || std::abs(d)>.09 || danger>.65 || accurate) sector=file/3;
    }
    double temperature(int e,double h,bool fast,double form) const {
        const double cap=ceiling(e);
        const double mood=.05*tilt-.11*flow+.03*fatigue-.04*form-.03*fast+.025*(h-2);
        return std::clamp(cap*(.96+mood),.22,cap);
    }
};
inline double nextForm(double previous,uint64_t seed) {
    // Exact OU transition with unit step and stationary sigma 0.18, clipped at boundaries.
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
    LocalMoves moves;
    b.generateInto(moves);
    int best=0;
    for(auto r:moves) if(r.to==square && gain(b,r)>best)
        best=std::max(best,gain(b,r)-exchange(b.makeMove(r),square));
    return best;
}
struct Vision {
    int see=0,risk=0;
    bool mate=false,trap=false,stale=false,mated=false;
};
inline Vision scan(const Board& b,Move m,int elo) {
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
    v.risk=std::max(0,-v.see);
    int count=0;
    std::array<int,16> pieces{};
    if(elo>=1400 && won<300) for(int i=0;i<64 && count<16;++i)
        if(isColor(c.sq[i],b.whiteToMove) && cp(c.sq[i])>=300) pieces[count++]=i;
    bool allDraw=true;
    for(auto r:replies) {
        const auto d=c.makeMove(r);
        const bool check=d.inCheck();
        if(check || (allDraw && replies.n<=3)) {
            LocalMoves next;
            d.generateInto(next);
            if(!next.n && check) {v.mated=true;v.risk=30000;return v;}
            if(next.n) allDraw=false;
        } else allDraw=false;
        if(gain(c,r)>won && (gain(c,r)>=300 || r.promo))
            v.risk=std::max(v.risk,gain(c,r)-won-exchange(d,r.to));
        if(elo<1400 || won>=300 || pieceType(c.sq[r.from])==6) continue;
        if(d.isAttacked(r.to,b.whiteToMove) && !d.isAttacked(r.to,c.whiteToMove)) continue;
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
