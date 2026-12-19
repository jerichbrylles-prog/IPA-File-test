#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace cap::study {
using Trace=std::array<double,80>;
struct Observation {
    double days,reviews,mainline,skill,branchEntropy,transposed,pawnSimilarity,development;
    double bookPly,lineSuccess,fatigue,aggression,sharpness,seenRecently,recallErrors;
    double kingSteps,pawnSteps,tempo,keyDistance,kingRadius,passed,rookBehind,rankSeven;
    double cutOff,bridge,thirdRank,wrongColor,cornerDistance,openness,bishopPair,locked;
    double safeWaiting,fortress,materialEdge;
    double elapsed,previousInterval,intervalVariance,secondsLeft,increment,expectedMoves;
    double ambiguity,legalReplies,recapture,checks,danger,priorPressure,priorError;
    double rematches,lineLosses,linePlays,opponentChange,winRun,lossRun,oldFlow,oldTilt;
    double ratingGap,sessionHours,restHours,localHour,oldAccuracy,accuracy;
};
inline double sig(double t) {return 1/(1+std::exp(-std::clamp(t,-40.,40.)));}
inline double unit(double x) {return std::clamp(x,0.,1.);}
inline Trace assess(const Observation& o,int suppress=0) {
    Trace y{};
    auto record=[&](int id,double value) {
        y[id-201]=id==suppress?0:value;
        return y[id-201];
    };
    // Opening recall. Main lines and rare sidelines have separate retention times.
    const double exposure=record(201,std::log1p(o.reviews)); // Spaced exposure
    const double stability=record(202,(2+3*exposure)*(1+.9*o.mainline+.4*o.skill)); // Trace lifetime in days
    const double retention=record(203,std::exp(-o.days/std::max(.01,stability))); // Recall decay
    const double interference=record(204,1-std::exp(-o.branchEntropy*(1.5-o.skill))); // Branch interference
    const double recognition=record(205,sig(5*(o.pawnSimilarity-.6)+2*o.skill-o.transposed)); // Structure recognition
    const double transfer=record(206,o.transposed*recognition*(.4+.6*o.development)); // Transposition transfer
    const double memory=record(207,1-(1-retention)*(1-transfer)); // Union of retrieval cues
    const double fidelity=record(208,memory*(1-.45*interference)*(1-.3*o.fatigue)); // Recall fidelity
    const double depth=record(209,(5+13*o.skill)*(.6+.4*fidelity)); // Expected theory depth
    const double departure=record(210,sig((o.bookPly-depth)/2)); // Leaving theory
    const double hesitation=record(211,4*departure*(1-departure)*(.5+.5*interference)); // Boundary hesitation
    const double affinity=record(212,std::exp(-3*std::pow(o.aggression-o.sharpness,2))); // Style compatibility
    const double comfort=record(213,std::sqrt(fidelity*o.lineSuccess)); // Experience confidence
    const double saturation=record(214,1-std::exp(-o.seenRecently/3.)); // Recent practice saturation
    const double novelty=record(215,(1-saturation)*(.25+.75*affinity)); // Repertoire breadth benefit
    const double lapse=record(216,(1+o.recallErrors)/(2+o.reviews+o.recallErrors)); // Smoothed lapse frequency
    const double fragility=record(217,1-(1-lapse)*(1-.5*hesitation)); // Retrieval fragility
    const double urgency=record(218,fragility*(1-.5*comfort)); // Review urgency
    const double spacing=record(219,1-std::exp(-o.days/(1+.35*stability))); // Spacing eligibility
    const double opening=record(220,unit(.5*urgency+.3*novelty+.2*spacing)); // Opening adaptation demand
    // Endgame geometry. Distances use king moves. Positive tempo favors the pawn.
    const double margin=record(221,o.kingSteps-o.pawnSteps+o.tempo); // Square race margin
    const double escape=record(222,sig((1+3*o.skill)*margin)); // Perceived square escape
    const double uncertainty=record(223,4*escape*(1-escape)); // Race ambiguity
    const double keys=record(224,std::exp(-o.keyDistance/(1+o.skill))); // Key square accessibility
    const double opposition=record(225,keys*sig(-2*o.tempo)); // Opposition leverage
    const double central=record(226,unit(1-o.kingRadius/4)); // Central king coverage
    const double escort=record(227,o.passed*(1-(1-escape)*(1-central*keys))); // Escort support
    const double rear=record(228,o.rookBehind*o.passed*(1-.5*escape)); // Rear rook leverage
    const double invasion=record(229,o.rankSeven*(.5+.5*o.cutOff)); // Seventh rank pressure
    const double lucena=record(230,o.bridge*keys*o.cutOff*o.passed); // Bridge potential
    const double philidor=record(231,o.thirdRank*(1-o.cutOff)*(1-escape)); // Defensive rank potential
    const double drawCorner=record(232,o.wrongColor*std::exp(-o.cornerDistance)); // Wrong bishop draw access
    const double bishop=record(233,o.openness*(.6+.4*o.bishopPair)); // Bishop range
    const double knight=record(234,o.locked*(1-.6*o.openness)); // Knight maneuver advantage
    const double minor=record(235,.5+.5*(bishop-knight)); // Relative minor preference
    const double zug=record(236,(1-o.safeWaiting)*(.4+.6*opposition)); // Zugzwang exposure
    const double hold=record(237,1-(1-o.fortress)*(1-philidor)*(1-drawCorner)); // Defensive resources
    const double progress=record(238,.35*escort+.2*rear+.15*invasion+.2*lucena+.1*minor); // Progress potential
    const double tension=record(239,std::abs(o.materialEdge-progress*(1-hold))); // Material versus technique gap
    const double ending=record(240,unit(.4*tension+.3*zug+.3*uncertainty)); // Endgame adaptation demand
    // Clock diagnostics from recorded seconds. Never sleeps or controls move timing.
    const double delta=record(241,o.elapsed-o.previousInterval); // Interval innovation
    const double pace=record(242,o.previousInterval+.2*delta); // Pace expectation
    const double variance=record(243,.8*(o.intervalVariance+.2*delta*delta)); // Interval dispersion
    const double irregular=record(244,std::sqrt(variance)/(.25+pace)); // Relative variability
    const double reserve=record(245,o.secondsLeft/(1+o.expectedMoves)); // Reserve per move
    const double budget=record(246,reserve+.85*o.increment); // Sustainable pace
    const double deficit=record(247,std::log((pace+.25)/(budget+.25))); // Clock strain
    const double pressure=record(248,sig(2*deficit)); // Time pressure
    const double adrenaline=record(249,std::exp(-12*std::pow(pressure-.58,2))); // Arousal peak
    const double panic=record(250,sig(12*(pressure-.8)+1.5*o.fatigue)); // Panic transition
    const double relief=record(251,std::max(0.,o.priorPressure-pressure)); // Pressure release
    const double lapseAfter=record(252,relief*(1-o.danger)*(.5+.5*o.fatigue)); // Post-scramble lapse
    const double forced=record(253,1/std::max(1.,o.legalReplies)); // Choice scarcity
    const double reflex=record(254,1-(1-forced)*(1-o.recapture*(1-o.ambiguity))); // Recapture familiarity
    const double complexity=record(255,(1-reflex)*(.6*o.ambiguity+.4*o.checks)); // Clock complexity
    const double focus=record(256,adrenaline*(1-panic)*(.5+.5*o.skill)); // Useful alertness
    const double shortage=record(257,sig((complexity+.2)*(1+irregular)-focus-1)); // Attention shortage
    const double residue=record(258,o.priorError*pressure/(1+o.increment)); // Error carryover
    const double rushed=record(259,1-(1-shortage)*(1-residue)*(1-lapseAfter)); // Scramble burden
    const double rhythm=record(260,unit(rushed*(.6+.4*panic))); // Clock adaptation demand
    // Repeated games. Signed rating gap is opponent minus player.
    const double familiarity=record(261,1-std::exp(-o.rematches/4)); // Rematch familiarity
    const double posterior=record(262,(o.lineLosses+1)/(o.linePlays+2)); // Loss posterior
    const double reliability=record(263,o.linePlays/(o.linePlays+6)); // Evidence reliability
    const double adaptation=record(264,familiarity*reliability*(1-o.opponentChange)); // Transferable rematch evidence
    const double vulnerability=record(265,.5+adaptation*(posterior-.5)); // Shrunk vulnerability
    const double streak=record(266,std::tanh(o.winRun/3)); // Positive streak saturation
    const double skid=record(267,1-std::exp(-o.lossRun/2)); // Negative streak saturation
    const double confidence=record(268,unit(.78*o.oldFlow+.22*streak-.16*skid)); // Confidence hysteresis
    const double frustration=record(269,unit(.85*o.oldTilt+.32*skid-.12*streak)); // Frustration hysteresis
    const double respect=record(270,std::tanh(std::max(0.,o.ratingGap)/400)); // Rating anxiety
    const double underestimate=record(271,std::tanh(std::max(0.,-o.ratingGap)/350)*confidence); // Complacency
    const double debt=record(272,1-std::exp(-o.sessionHours/2.5)); // Session load
    const double residual=record(273,debt*std::exp(-std::sqrt(o.restHours/2))); // Residual fatigue
    const double circadian=record(274,.5+.5*std::cos((o.localHour-15)*.2617993877991494)); // Daily alertness
    const double energy=record(275,(1-residual)*(.7+.3*circadian)); // Recovery reserve
    const double surprise=record(276,o.accuracy-o.oldAccuracy); // Accuracy innovation
    const double update=record(277,o.oldAccuracy+(.08+.24*energy)*surprise); // Adaptive accuracy estimate
    const double mismatch=record(278,std::abs(vulnerability-(1-update))); // Line performance mismatch
    const double regulation=record(279,unit(.35*frustration+.2*respect+.25*underestimate+.2*(1-energy))); // Recovery need
    record(280,unit(.24*opening+.24*ending+.22*rhythm+.15*mismatch+.15*regulation)); // Combined adaptation demand
    return y;
}
}

// Rolling summaries of observed moves. Bin 5 is the entire rank-six-or-worse tail.
namespace cap::study {
struct Sample {
    int rank=0,style=0;
    double loss=0,complexity=0,force=0;
    std::array<double,6> target{};
};
struct Window {
    std::array<Sample,24> recent{};
    int count=0;
    void push(Sample m) {
        if(count==24) {std::rotate(recent.begin(),recent.begin()+1,recent.end());--count;}
        recent[count++]=m;
    }
    using Measures=std::array<double,20>;
    Measures assess(const Sample& proposed,double skill,int suppress=0) const {
        Measures result{};
        auto record=[&](int id,double v){return result[id-281]=suppress==id?0:v;};
        std::array<double,6> chosen{},target{};
        std::array<int,12> styles{};
        const int start=count==24?1:0;
        const double n=count+1-start;
        double sum=0,sum2=0,sum3=0,lag=0,left=0,right=0,ll=0,rr=0,errors=0;
        double tactical=0,quiet=0,nt=0,nq=0,prior=0,continuity=0;
        for(int i=start;i<=count;++i) {
            const auto& m=i==count?proposed:recent[i];
            const double rank=m.rank;
            ++chosen[m.rank];++styles[m.style];
            for(int j=0;j<6;++j) target[j]+=m.target[j];
            if(i>start) {
                lag+=prior*rank;left+=prior;right+=rank;ll+=prior*prior;rr+=rank*rank;
                continuity+=std::abs(m.force-recent[i-1].force);
            }
            prior=rank;
            // EV loss converted to a capped logistic centipawn proxy, never engine CPL.
            const double loss=std::min(600.,400*std::log10((.5+m.loss)/std::max(.001,.5-m.loss)));
            sum+=loss;sum2+=loss*loss;sum3+=loss*loss*loss;
            errors+=loss>25+60*m.complexity;
            if(m.force>.4) {tactical+=loss;++nt;} else {quiet+=loss;++nq;}
        }
        const double pairs=std::max(1.,n-1);
        const double cov=record(281,lag/pairs-left*right/(pairs*pairs)); // Adjacent rank covariance
        const double spread=record(282,std::sqrt(std::max(0.,(ll-left*left/pairs)*(rr-right*right/pairs)))/pairs); // Lag normalization
        const double corr=record(283,std::clamp(cov/(spread+1e-8),-1.,1.)); // Rank persistence
        const double mean=record(284,sum/n); // Loss mean
        const double variance=record(285,std::max(0.,sum2/n-mean*mean)); // Loss variance
        const double skew=record(286,std::tanh((sum3/n-3*mean*sum2/n+2*mean*mean*mean)/std::pow(25+variance,1.5))); // Robust loss asymmetry
        const double error=record(287,errors/n); // Complexity-adjusted miss rate
        const double tactics=record(288,tactical/(1+nt)); // Tactical loss
        const double positional=record(289,quiet/(1+nq)); // Quiet loss
        const double balance=record(290,std::abs(tactics-positional)/600); // Conditional loss imbalance
        double cumulative=0,area=0,peak=0,js=0,entropy=0;
        for(int i=0;i<6;++i) {
            double p=chosen[i]/n,q=target[i]/n,mid=(p+q)/2;
            cumulative+=p-q;
            if(i<5) area+=std::abs(cumulative);
            peak=std::max(peak,std::abs(cumulative));
            if(p>0) js+=.5*p*std::log(p/mid);
            if(q>0) js+=.5*q*std::log(q/mid);
        }
        for(int k:styles) if(k) entropy-=k/n*std::log(k/n); // E156
        const double w1=record(291,area); // Wasserstein distance in truncated rank units
        const double ks=record(292,peak); // Maximum rank CDF discrepancy
        const double divergence=record(293,js); // Rolling JS
        const double diversity=record(294,entropy/std::log(12.)); // Normalized archetype diversity
        const double flow=record(295,1-continuity/pairs); // Forcing continuity
        const double scale=record(296,20+80*(1-skill)); // Rating loss scale hypothesis
        const double quality=record(297,std::exp(-(mean+.2*std::sqrt(variance))/std::max(1.,scale))); // Loss utility
        const double fit=record(298,std::exp(-w1/5-ks-divergence)); // Rank distribution affinity
        const double consistency=record(299,unit(1-.3*balance-.2*std::abs(corr)-.2*error-.1*std::abs(skew))); // Sequence consistency
        record(300,100*(.3*quality+.3*fit+.2*consistency+.1*flow+.1*diversity)); // SRS heuristic
        return result;
    }
};
}
