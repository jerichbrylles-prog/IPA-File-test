#pragma once
#include "CAPHumanMind.hpp"

namespace cap {
// Aggression, tactics, patience, risk, trades, shelter, prevention, improvisation.
using Traits=std::array<double,8>;
// E141 Eight coordinates per archetype.
inline constexpr Traits archetypes[]={
    {.35,.47,.86,.21,.78,.75,.71,.25}, // Classical technician
    {.97,.92,.18,.84,.12,.24,.20,.80}, // Romantic attacker
    {.69,.88,.59,.59,.32,.62,.55,.74}, // Dynamic counter-puncher
    {.29,.32,.97,.15,.54,.78,.89,.19}, // Positional grinder
    {.26,.49,.92,.21,.96,.69,.79,.28}, // Endgame squeeze
    {.61,.68,.68,.48,.50,.64,.67,.64}, // Universal
    {.93,.95,.14,.98,.08,.15,.11,.94}, // Gambiteer
    {.10,.28,.88,.06,.77,.99,.94,.13}, // Fortress defender
    {.76,.83,.33,.85,.19,.41,.34,.98}, // Swindler
    {.53,.55,.77,.62,.23,.54,.78,.86}, // Hypermodern
    {.23,.41,.92,.12,.52,.92,.99,.23}, // Prophylactic
    {.82,.87,.21,.71,.35,.36,.16,.96}  // Blitz
};
enum class Goal { Initiative, Storm, Queenside, Center, Counter, Trade, Complicate, Fortress };
struct Persona {
    int id=0;
    Traits traits{};
    Goal goal=Goal::Center;
    double fit(double force,double active,double load,bool capture,double shelter,
               double prevent,double center,int file) const {
        // E143 Move features.
        const Traits features={active,force,1-load,load,double(capture),shelter,prevent,1-center};
        double score=0;
        double norm=0,length=0;
        for(int i=0;i<8;++i) {
            score+=traits[i]*features[i];norm+=traits[i]*traits[i];length+=features[i]*features[i];
        }
        score=score/(std::sqrt(norm*length)+1e-12)-.5; // E144
        const Traits alignment={active,active*(file>=5),active*(file<=2),center,
            .5*(force+shelter),double(capture),load,.5*(prevent+shelter)};
        return .16*score+.13*(alignment[int(goal)]-.5);
    }
};
inline Persona identity(uint64_t seed,unsigned games,bool white,double v,bool ending,
                        const Psyche& p,int overrideId=-1) {
    Persona a;
    const auto slow=mix64(games/30+19)%12;
    a.id=overrideId>=0 && overrideId<12?overrideId:int(mix64(seed+white)%12);
    for(int i=0;i<8;++i) {
        const double session=.5+.3*(archetypes[slow][i]-.5); // E184 Norm <= .15 sqrt(8).
        a.traits[i]=clip(.35*archetypes[a.id][i]+.65*session+ // E142
        .08*(uniform64(seed+i)-.5)+.04*(i==0)*(p.revenge-p.fatigue));
    }
    a.goal=v<.42?(ending || a.traits[5]>.8?Goal::Fortress:Goal::Complicate):
        v>=.68 || (ending && a.traits[4]>.6)?Goal::Trade:
        a.traits[0]>.78?Goal::Storm:!white && a.traits[5]>.53?Goal::Counter:
        a.traits[2]>.75?Goal::Queenside:a.traits[0]>.54?Goal::Initiative:Goal::Center;
    return a;
}
inline double openingFit(const Persona& a,const Psyche& p,int family,Move m,bool white) {
    int f=m.to%8;
    double sharp=family==1 || family==4 || family==18 || family==13?1.:
        family==5 || family==7 || family==8 || family==3?0.:
        (white?f==4:f==2)?.75:.4;
    double preference=a.traits[0]-a.traits[2]+.35*(p.flow-p.fatigue)+
        .25*((a.goal==Goal::Storm)-(a.goal==Goal::Counter));
    // E148 Opening family preference.
    return std::exp(1.8*preference*(sharp-.5));
}
using Chunks=std::array<double,10>;
inline Chunks spatial(const Board& c,Move m,bool us) {
    const int other=c.findKing(!us),f=m.to%8,t=pieceType(c.sq[m.to]);
    const int rank=Board::relativeSquare(m.to,us)/8;
    int pieces=0,harmony=0,bad=0,pawns=0,pressure=0,overload=0;
    uint64_t own=0,enemy=0;
    for(int i=0;i<64;++i) {
        if(!c.sq[i]) continue;
        bool ours=isColor(c.sq[i],us);
        int kind=pieceType(c.sq[i]);
        if(kind==1) {
            (ours?own:enemy)|=uint64_t(1)<<i;
            if(ours) {++pawns;bad+=((i%8+i/8+m.to%8+m.to/8)%2==0);}
        } else if(ours && kind!=6) {
            ++pieces;
            harmony+=c.isAttacked(i,us);
            pressure+=range(i,other)<=3;
        } else if(!ours && kind!=6 && c.attackCount(i,us)>1 && c.attackCount(i,!us)==1) ++overload;
    }
    const auto file=0x0101010101010101ULL<<f;
    const auto adjacent=(f?file>>1:0)|(f<7?file<<1:0);
    const bool minor=t==2 || t==3;
    const bool defended=c.isAttacked(m.to,us);
    return {double(harmony)/std::max(1,pieces),double(minor && defended && rank>=4 && !(enemy&adjacent)),
        clip(.25*pressure),double(t==1 && f>=2 && f<=5 && rank>=3),
        t==3?1.-double(bad)/std::max(1,pawns):double(t==2 && defended),
        t==4 && !(own&file)?(enemy&file?.5:1.):0.,double(t==4 && rank==6),
        double(defended && c.isAttacked(m.to,!us)),clip(.5*overload),clip(1.-.24*range(m.to,27))};
}
inline double cohesion(const Chunks& q,int e) {
    constexpr Chunks weights={.15,.16,.1,.09,.08,.08,.1,.08,.1,.06};
    double sum=0;
    for(int i=0;i<10;++i) sum+=weights[i]*q[i];
    return (.08+.32*strength(e))*sum;
}
// Evidence accumulates synchronously within the certified pool.
template<class Pool,class Lookup>
size_t race(Pool& moves,Lookup lookup,int e,const Psyche& p,uint64_t seed,double ambiguity,
            double pressure,bool critical,bool error,double surprise,double cadence) {
    std::array<double,6> evidence{},drift{};
    const auto n=moves.size();
    const double rho=calibrate(e).rho;
    const int steps=4+int(6*strength(e));
    const double sigma=(.21+.72*ceiling(e))*(1+.35*p.anxiety+.30*p.tilt+.25*p.distraction-.30*p.flow); // E064
    const double inhibition=.08+.06*rho; // E066
    const double leak=.05+.12*p.fatigue+.10*p.distraction; // E067
    const double social=.12*std::max(0.,cadence)*(1-.5*rho); // E170
    const double extra=.28*(surprise>3.2); // E171
    const double urgency=.15+.45*pressure+.25*p.boredom+.20*p.tilt; // E070
    const double base=1+.85*rho+.30*p.anxiety-.25*p.pride; // E071
    const double barrier=base*(1+.22*error)+extra; // E077
    double peak=-1e9;
    for(size_t i=0;i<n;++i) {
        const auto& c=lookup(moves[i]);
        evidence[i]=(.3+.4*p.intuition)*c.prior*barrier; // E068
        drift[i]=c.drift+.3*moves[i].logit;
        peak=std::max(peak,drift[i]);
    }
    int time=0;
    double threshold=barrier;
    for(;time<steps;) {
        double total=0,best=0;
        for(double y:evidence) total+=y;
        ++time;
        threshold=barrier*std::exp(-(urgency+social)*time/steps); // E069
        for(size_t i=0;i<n;++i) {
            const double noise=2*(uniform64(seed+12*time+i)+uniform64(seed+12*time+i+6)-1);
            const double old=evidence[i];
            evidence[i]=std::max(0.,(1-leak)*old+.6+drift[i]-peak-.1*lookup(moves[i]).obstacle-
                                     inhibition*(total-old)+sigma*noise); // E065
            best=std::max(best,evidence[i]);
        }
        if(best>=threshold) break; // E072
    }
    double first=0,second=0,mean=0,squares=0;
    for(size_t i=0;i<n;++i) {
        const double y=evidence[i];mean+=y;squares+=y*y;
        if(y>first){second=first;first=y;}else second=std::max(second,y);
    }
    mean/=n;
    const double margin=first-second; // E073
    const double confidence=1/(1+std::exp(-2.4*margin/(threshold+1e-12))); // E074
    const double delay=.35+.25*(1-rho); // E076
    const double duration=delay+.12*time*(1+.4*ambiguity); // E075
    const double speed=.015*pressure*(1-.65*rho); // E078
    const bool recheck=confidence<.56 && critical; // E080
    double mass=0;
    for(size_t i=0;i<n;++i) {
        const double dx=(evidence[i]-mean)/(std::sqrt(std::max(0.,squares/n-mean*mean))+.25); // E079
        const auto& c=lookup(moves[i]);
        const double shift=.14*dx-.06*duration*c.effort-15*(1+recheck)*std::max(0.,c.loss-speed);
        moves[i].probability*=std::exp(shift);
        mass+=moves[i].probability;
    }
    double draw=uniform64(seed+137)*mass; // E200 Conditional draw on safe moves.
    for(size_t i=0;i<n;++i) if((draw-=moves[i].probability)<=0) return i;
    return n-1;
}
} // namespace cap
