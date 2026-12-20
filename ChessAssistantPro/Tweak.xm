#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <CoreML/CoreML.h>
#import <objc/runtime.h>
#import <mach-o/dyld.h>
#import <mach-o/loader.h>
// The host provides this CydiaSubstrate symbol. Keep the link contract
// minimal so the build does not require a second copy of the framework.
extern "C" void MSHookMessageEx(Class, SEL, IMP, IMP *);
#include <atomic>
#include <mutex>
#include "CAPMaiaEngine.hpp"
#include "CAPForeground.hpp"

// All host entry points are specific to the verified 4.10.22 image.
// All other Objective-C messages keep their original behavior.
static uintptr_t capImage;
static constexpr uintptr_t capTextSize = 0x78000;
static_assert(std::atomic<bool>::is_always_lock_free);
#include "CAPArrowRoute.hpp"
using bullet::EngineMode;
static std::atomic<int> gEngineMode{0};
static EngineMode mode(){return EngineMode(gEngineMode.load());}
static std::atomic<uint64_t> gSearchGen{1};
static thread_local bool capInMaiaHook = false;
static NSMutableArray<NSString *> *capInAppLogEntries;

static uint64_t capLogRevision=0;
static void CAPUILog(NSString *line) {
    @synchronized (capInAppLogEntries) {
        if (capInAppLogEntries.count >= 200) [capInAppLogEntries removeObjectAtIndex:0];
        [capInAppLogEntries addObject:line];
        ++capLogRevision;
    }
}

static uintptr_t CAPVerifiedImage() {
    static constexpr unsigned char uuid[] = {
        0xaa,0xe9,0xf8,0xd8,0x6b,0xb7,0x3c,0x68,0x81,0x8e,0xf7,0xe1,0x1b,0xaf,0xac,0xb4
    };
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char *path = _dyld_get_image_name(i);
        if (!path || !strrchr(path, '/') || (strcmp(strrchr(path, '/'), "/Chess.dylib") && strcmp(strrchr(path, '/'), "/ChessHost.dylib"))) continue;
        const auto *h = reinterpret_cast<const mach_header_64 *>(_dyld_get_image_header(i));
        if (!h || h->magic != MH_MAGIC_64 || h->cputype != CPU_TYPE_ARM64) continue;
        const auto *p = reinterpret_cast<const uint8_t *>(h + 1);
        bool text = false, identity = false;
        size_t remaining = h->sizeofcmds;
        for (uint32_t j = 0; j < h->ncmds && remaining >= sizeof(load_command); ++j) {
            const auto *cmd = reinterpret_cast<const load_command *>(p);
            if (cmd->cmdsize < sizeof(load_command) || cmd->cmdsize > remaining) break;
            if (cmd->cmd == LC_SEGMENT_64 && cmd->cmdsize >= sizeof(segment_command_64)) {
                const auto *seg = reinterpret_cast<const segment_command_64 *>(p);
                if (!strncmp(seg->segname, "__TEXT", 16) && seg->vmaddr == 0 &&
                    seg->vmsize == capTextSize && seg->filesize >= 0x642cc) text = true;
            }
            if (cmd->cmd == LC_UUID && cmd->cmdsize >= sizeof(uuid_command) &&
                !memcmp(reinterpret_cast<const uuid_command *>(p)->uuid, uuid, sizeof(uuid)))
                identity = true;
            p += cmd->cmdsize;
            remaining -= cmd->cmdsize;
        }
        if (identity && text) {
            const auto *code = reinterpret_cast<const uint8_t *>(h);
            uint32_t fen, predict;
            memcpy(&fen, code + 0x5d364, 4);
            memcpy(&predict, code + 0x642c8, 4);
            if (fen == 0x94002e3f && predict == 0x9400165e) return reinterpret_cast<uintptr_t>(h);
        }
    }
    return 0;
}

struct CAPSnapshot {
    char fen[129]{};
    const char *className = nullptr;
    uint64_t generation = 0;
    cap::Clock::time_point at{};
};
static thread_local CAPSnapshot capPending;

// NSString is a class cluster. Keep each installed implementation's original
// IMP separate and copy the borrowed UTF8 bytes before the worker proceeds.
template<int Slot> struct CAPStringHook {
    static inline IMP original = nullptr;
    static const char *read(id object, SEL sel) {
        const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
        const auto forward = reinterpret_cast<const char *(*)(id, SEL)>(original);
        const uintptr_t offset = caller - capImage;
        if (offset >= capTextSize || offset != 0x5d368 ||
            mode()==EngineMode::Stockfish || capInMaiaHook)
            return forward(object, sel);
        const auto bytes = forward(object, sel);
        capPending = {};
        if (bytes) {
                capPending.className = object_getClassName(object);
                capPending.generation = gSearchGen.load();
                capPending.at = cap::Clock::now();
                const size_t n = strnlen(bytes, sizeof(capPending.fen));
                if (n < sizeof(capPending.fen)) memcpy(capPending.fen, bytes, n + 1);
        }
        return bytes;
    }
    static void install(Class cls) {
        MSHookMessageEx(cls, @selector(UTF8String), reinterpret_cast<IMP>(&read), &original);
    }
};

static void CAPInstallCapture() {
    // Use runtime samples rather than assuming a private Foundation class name.
    NSArray<NSString *> *samples = @[
        [NSString stringWithUTF8String:"4k3/8/8/8/8/8/8/4K3 w - - 0 1"],
        [NSMutableString stringWithString:@"4k3/8/8/8/8/8/8/4K3 w - - 0 1"],
        [NSString stringWithFormat:@"%@ %@ %@ - 0 1", @"4k3/8/8/8/8/8/8/4K3", @"b", @"-"],
        @"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"
    ];
    Class seen[4]{};
    int count = 0;
    for (NSString *s in samples) {
        Class cls = object_getClass(s);
        if (!cls || std::find(seen, seen + count, cls) != seen + count) continue;
        seen[count] = cls;
        switch (count++) {
            case 0: CAPStringHook<0>::install(cls); break;
            case 1: CAPStringHook<1>::install(cls); break;
            case 2: CAPStringHook<2>::install(cls); break;
            case 3: CAPStringHook<3>::install(cls); break;
        }
    }
}

using Provider = id<MLFeatureProvider>;
using Predict = Provider (*)(id, SEL, Provider, NSError **);
static IMP capPrediction;

static MLMultiArray *CAPArray(Provider features, NSString *key, NSArray<NSNumber *> *shape,
                              bool integer = false) {
    MLFeatureValue *v = [features featureValueForName:key];
    if (!v || v.type != MLFeatureTypeMultiArray) return nil;
    MLMultiArray *a = v.multiArrayValue;
    if (!a || ![a.shape isEqualToArray:shape] || a.strides.count != shape.count) return nil;
    if (integer ? a.dataType != MLMultiArrayDataTypeInt32 :
        (a.dataType != MLMultiArrayDataTypeFloat32 && a.dataType != MLMultiArrayDataTypeFloat16))
        return nil;
    NSInteger stride = 1;
    for (NSInteger i = (NSInteger)shape.count - 1; i >= 0; --i) {
        if (a.strides[i].integerValue != stride) return nil;
        stride *= shape[i].integerValue;
    }
    return a.count == stride ? a : nil;
}

template<size_t N> static bool CAPRead(MLMultiArray *a, std::array<float, N>& out) {
    if (!a || a.count != (NSInteger)N) return false;
    __block bool ok = false;
    const bool half = a.dataType == MLMultiArrayDataTypeFloat16;
    [a getBytesWithHandler:^(const void *bytes, NSInteger length) {
        if (!bytes || length < (NSInteger)(N * (half ? 2 : 4))) return;
        if (half) {
            const auto *src = static_cast<const __fp16 *>(bytes);
            for (size_t i = 0; i < N; ++i) out[i] = src[i];
        } else {
            std::memcpy(out.data(), bytes, N * sizeof(float));
        }
        ok = true;
    }];
    return ok;
}

template<size_t N> static MLMultiArray *CAPWrite(const std::array<float, N>& values,
                                                NSArray<NSNumber *> *shape,
                                                MLMultiArrayDataType type) {
    NSError *error = nil;
    MLMultiArray *a = [[MLMultiArray alloc] initWithShape:shape dataType:type error:&error];
    if (!a || error || a.count != (NSInteger)N) return nil;
    __block bool ok = false;
    const bool half = type == MLMultiArrayDataTypeFloat16;
    [a getMutableBytesWithHandler:^(void *bytes, NSInteger length, NSArray<NSNumber *> *strides) {
        if (!bytes || length < (NSInteger)(N * (half ? 2 : 4)) || strides.count != shape.count) return;
        NSInteger stride = 1;
        for (NSInteger i = (NSInteger)shape.count - 1; i >= 0; --i) {
            if (strides[i].integerValue != stride) return;
            stride *= shape[i].integerValue;
        }
        if (half) {
            auto *dst = static_cast<__fp16 *>(bytes);
            for (size_t i = 0; i < N; ++i) dst[i] = static_cast<__fp16>(values[i]);
        } else {
            std::memcpy(bytes, values.data(), N * sizeof(float));
        }
        ok = true;
    }];
    return ok ? a : nil;
}

static MLMultiArray *CAPRating(int elo) {
    NSError *error = nil;
    MLMultiArray *a = [[MLMultiArray alloc] initWithShape:@[@1] dataType:MLMultiArrayDataTypeInt32
                                                    error:&error];
    if (!a || error) return nil;
    a[0] = @(elo);
    return a;
}

static Provider CAPInput(const cap::Tokens& tokens, int selfElo, int oppoElo,
                         MLMultiArrayDataType type) {
    MLMultiArray *t = CAPWrite(tokens, @[@1,@64,@96], type);
    MLMultiArray *s = CAPRating(selfElo), *o = CAPRating(oppoElo);
    if (!t || !s || !o) return nil;
    NSError *err = nil;
    Provider fp = [[MLDictionaryFeatureProvider alloc] initWithDictionary:@{
        @"tokens": [MLFeatureValue featureValueWithMultiArray:t],
        @"self_elo": [MLFeatureValue featureValueWithMultiArray:s],
        @"oppo_elo": [MLFeatureValue featureValueWithMultiArray:o]
    } error:&err];
    return err ? nil : fp;
}

static Provider CAPOutput(const cap::Prediction& p, MLMultiArrayDataType policyType,
                          MLMultiArrayDataType valueType) {
    MLMultiArray *moves = CAPWrite(p.moveLogits, @[@1,@4352], policyType);
    MLMultiArray *wdl = CAPWrite(p.valueLogits, @[@1,@3], valueType);
    if (!moves || !wdl) return nil;
    NSError *err = nil;
    Provider fp = [[MLDictionaryFeatureProvider alloc] initWithDictionary:@{
        @"move_logits": [MLFeatureValue featureValueWithMultiArray:moves],
        @"value_logits": [MLFeatureValue featureValueWithMultiArray:wdl]
    } error:&err];
    return err ? nil : fp;
}

// Verified host BL at 0x63d18 to the model factory stub.
using LoadModel = MLModel *(*)(id, SEL, NSURL *, MLModelConfiguration *, NSError **);
static IMP capFactory;
static char capSource,capCPU;
static std::atomic<uint64_t> capTicket{0};
static cap::Foreground capForeground;

// UIKit is read only on the main thread. Fail closed until initialized.
static void CAPObserveForeground() {
    NSNotificationCenter *center=NSNotificationCenter.defaultCenter;
    for(NSString *name in @[UIApplicationWillResignActiveNotification,
                            UIApplicationDidEnterBackgroundNotification,
                            UIApplicationWillTerminateNotification]) {
        [center addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *) {
            capForeground.transition(false);
            ++capTicket;
        }];
    }
    [center addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil
        usingBlock:^(NSNotification *) {
            capForeground.transition(UIApplication.sharedApplication.applicationState==UIApplicationStateActive);
        }];
    capForeground.transition(UIApplication.sharedApplication.applicationState==UIApplicationStateActive);
}
static MLModel *CAPLoad(id cls,SEL sel,NSURL *url,MLModelConfiguration *cfg,NSError **err) {
    const auto load=reinterpret_cast<LoadModel>(capFactory);
    if(reinterpret_cast<uintptr_t>(__builtin_return_address(0))!=capImage+0x63d1c ||
       mode()!=EngineMode::Maia || !cfg || cfg.computeUnits!=MLComputeUnitsCPUOnly)
        return load(cls,sel,url,cfg,err);
    @try {
        MLModelConfiguration *fast=[cfg copy];
        fast.computeUnits=MLComputeUnitsAll;
        NSError *error=nil;
        MLModel *model=load(cls,sel,url,fast,&error);
        if(model && !error) {
            objc_setAssociatedObject(model,&capSource,@[url,[cfg copy]],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            return model;
        }
    } @catch(NSException *exception) { (void)exception; }
    return load(cls,sel,url,cfg,err);
}

static std::unique_ptr<cap::Prediction> CAPDecode(Provider raw,MLMultiArrayDataType policy,
                                                  MLMultiArrayDataType value) {
    MLMultiArray *moves=CAPArray(raw,@"move_logits",@[@1,@4352]);
    MLMultiArray *wdl=CAPArray(raw,@"value_logits",@[@1,@3]);
    if(!moves || !wdl || moves.dataType!=policy || wdl.dataType!=value) return {};
    auto p=std::make_unique<cap::Prediction>();
    if(!CAPRead(moves,p->moveLogits) || !CAPRead(wdl,p->valueLogits) ||
       !cap::expectedScore(p->valueLogits) || !std::all_of(p->moveLogits.begin(),p->moveLogits.end(),
            [](float v){return std::isfinite(v);})) return {};
    return p;
}

struct CAPStream {
    double latency=0,last=0;
    int a=0,b=0;
    std::unique_ptr<cap::Tokens> future;
    std::unique_ptr<cap::Prediction> prefetch;
    uint64_t prefetchEpoch=0;
    dispatch_queue_t queue=dispatch_queue_create("cap.ponder",dispatch_queue_attr_make_with_qos_class(
        DISPATCH_QUEUE_SERIAL,QOS_CLASS_UTILITY,0));
    void record(cap::Clock::time_point began) {
        last=std::chrono::duration<double,std::milli>(cap::Clock::now()-began).count();
        latency=latency?.75*latency+.25*last:last;
    }
    std::mutex mutex;
    cap::MaiaEngine engine;
    unsigned saved = 0;
    std::array<int,4> written{};
    CAPStream() {
        cap::Settings cfg;
        cfg.budget=std::chrono::milliseconds(85);
        cfg.latency=&latency;
        cfg.localHour=double([NSCalendar.currentCalendar component:NSCalendarUnitHour fromDate:NSDate.date]);
        arc4random_buf(&cfg.seed, sizeof(cfg.seed));
        engine = cap::MaiaEngine(cfg);
        NSDictionary *d = [NSUserDefaults.standardUserDefaults dictionaryForKey:@"CAP.Session.v1"];
        cap::SessionStats stats{[d[@"mean"] doubleValue], [d[@"form"] doubleValue], [d[@"games"] unsignedIntValue]};
        if (stats.meanLoss >= 0 && stats.meanLoss <= 1 && std::abs(stats.form) <= .2) {
            stats.wave=std::clamp([d[@"wave"] doubleValue],-1.,1.);
            stats.tilt=cap::clip([d[@"tilt"] doubleValue]);
            stats.fatigue=cap::clip([d[@"fatigue"] doubleValue]);
            NSArray *recent=d[@"recent"];
            if(recent.count==4) for(unsigned i=0;i<4;++i) stats.recent[i]=[recent[i] intValue];
            stats.lastStart[0]=[d[@"black"] intValue];
            stats.lastStart[1]=[d[@"white"] intValue];
            if(d[@"confidence"]) stats.confidence=cap::clip([d[@"confidence"] doubleValue]);
            stats.revenge=cap::clip([d[@"revenge"] doubleValue]);
            NSArray *history=d[@"history"];
            if(history.count==8) for(unsigned i=0;i<8;++i) stats.history[i]=[history[i] unsignedLongLongValue];
            if(d[@"time"]) stats.rest(NSDate.date.timeIntervalSince1970-[d[@"time"] doubleValue]);
            written=stats.recent;
            engine.restore(stats);
            saved = stats.games;
        }
    }
    void persist() {
        const auto s = engine.session();
        if (saved == s.games && written==s.recent) return;
        written=s.recent;
        NSMutableArray *history=[NSMutableArray arrayWithCapacity:8];
        for(auto key:s.history) [history addObject:@(key)];
        [NSUserDefaults.standardUserDefaults setObject:@{
            @"history":history, @"confidence":@(s.confidence), @"revenge":@(s.revenge), @"time":@(NSDate.date.timeIntervalSince1970),
            @"mean": @(s.meanLoss), @"form": @(s.form), @"games": @(s.games), @"wave": @(s.wave), @"tilt": @(s.tilt), @"fatigue": @(s.fatigue),
            @"black": @(s.lastStart[0]), @"white": @(s.lastStart[1]), @"recent": @[@(s.recent[0]),@(s.recent[1]),@(s.recent[2]),@(s.recent[3])]
        } forKey:@"CAP.Session.v1"];
        saved = s.games;
    }
    uint64_t generation = 0;
    __weak MLModel *model = nil;
};

struct CAPFallback {
    bool attempted = false;
    Provider original = nil;
    NSError *error = nil;
};

static void CAPReport(const cap::Result& r, const char *source, const char *observed, double callMs, const char *units,
                      cap::Clock::time_point start) {
    if (r.hit || !r.output) return;
    const auto& out = *r.output;
    if (out.ranked.empty()) {
        CAPUILog([NSString stringWithFormat:@"[MAIA-300E] terminal=%d last=%s", int(out.terminal), observed]);
        return;
    }
    const auto& x = out.mind;
    static const char *styles[] = {"CLASSICAL","ROMANTIC","COUNTER","GRINDER","ENDGAME","UNIVERSAL","GAMBIT","SOLID","SWINDLER","HYPERMODERN","PREVENT","BLITZ"};
    static const char *profiles[] = {"AGGR","SOLID","SHARP","ERRATIC"};
    const auto& pick = out.ranked.front();
    for (const auto& c : out.lines) {
        if (cap::Board::moveToIndex(c.move) != cap::Board::moveToIndex(pick.move)) continue;
        const double ms = std::chrono::duration<double,std::milli>(cap::Clock::now()-start).count();
        CAPUILog([NSString stringWithFormat:
            @"[MAIA-300E] E=%d/%d cu=%s call=%.2f op=%d psi=%.2f/%.2f/%.2f/%.2f/%.2f/%.2f kl=%.3f js=%.3f w1=%.3f ks=%.3f out=%.3f hri=%.2f srs=%.2f emergency=%d V=%.3f H=%.2f T=%.2f st=%s ph=%s sty=%s goal=%d anomaly=%.3f flags=%d opp=%s eco=%s/%s "
             "p=%d/%d/%d/%d raw=%s -> pick=%s(dEV=%.3f%s%s%s%s) tot=%.2fms%s TV=%.3f last=%s fen=%s",
            x.elo,x.effective,units,callMs,x.book,x.psi.confidence,x.psi.tilt,x.psi.flow,x.psi.fatigue,x.psi.distraction,x.psi.anxiety,x.kl,x.js,x.w1,x.ks,x.anomaly,x.hri,x.srs,int(x.emergency),out.expected,x.entropy,x.temperature,x.state(),x.phase(),
            styles[x.persona.id],int(x.persona.goal),x.anomaly,x.flagged,profiles[int(x.opponent)],x.map.band,x.map.name(),
            r.calls[0],r.calls[1],r.calls[2],r.calls[3],out.raw.uci,pick.move.uci,c.loss,
            c.brilliant?" BRILL!":"",c.trick?" TRICK":"",c.miss?" MISS":"",c.forcedWin?" MATE":"",
            ms,r.expired?" deadline":"",x.divergence,observed,source ? source : "reconciled"]);
        break;
    }
}

static Provider CAPAnalyze(MLModel *model, SEL selector, Provider input,
                           const CAPSnapshot& snapshot, CAPFallback& fallback) {
    const auto requestTicket=capTicket.load();
    const auto epoch=capForeground.snapshot();
    const auto start = cap::Clock::now();
    const auto generation = gSearchGen.load();
    const auto original = reinterpret_cast<Predict>(capPrediction);
    MLModelDescription *desc = model.modelDescription;
    NSDictionary<NSString *, MLFeatureDescription *> *outputs = desc.outputDescriptionsByName;
    if (desc.inputDescriptionsByName.count != 3 || outputs.count != 2 ||
        input.featureNames.count != 3) return nil;
    MLMultiArrayConstraint *policy = outputs[@"move_logits"].multiArrayConstraint;
    MLMultiArrayConstraint *value = outputs[@"value_logits"].multiArrayConstraint;
    const auto floating = [](MLMultiArrayDataType type) {
        return type == MLMultiArrayDataTypeFloat32 || type == MLMultiArrayDataTypeFloat16;
    };
    if (![policy.shape isEqualToArray:@[@1,@4352]] || ![value.shape isEqualToArray:@[@1,@3]] ||
        !floating(policy.dataType) || !floating(value.dataType)) return nil;
    MLMultiArray *tokens = CAPArray(input, @"tokens", @[@1,@64,@96]);
    MLMultiArray *s = CAPArray(input, @"self_elo", @[@1], true);
    MLMultiArray *o = CAPArray(input, @"oppo_elo", @[@1], true);
    if (!tokens || !s || !o || !s[0] || !o[0]) return nil;
    const int selfElo = s[0].intValue, oppoElo = o[0].intValue;
    auto data = std::make_unique<cap::Tokens>();
    if (!CAPRead(tokens, *data)) return nil;

    static CAPStream stream;
    std::unique_lock<std::mutex> lock(stream.mutex);

    if (stream.generation != generation || stream.model != model) {
        stream.prefetch.reset();
        stream.engine.reset();
        stream.generation = generation;
        stream.model = model;
    }
    cap::Board fen{};
    const bool captured = snapshot.generation != 0;
    if (captured && (snapshot.generation != generation ||
        start - snapshot.at > stream.engine.budget() ||
        !cap::Board::tryFromFEN(snapshot.fen, fen))) return nil;
    const bool clocksProvided = captured &&
        std::count(snapshot.fen, snapshot.fen + sizeof(snapshot.fen), ' ') == 5;
    auto board = stream.engine.reconcile(*data, captured ? &fen : nullptr, clocksProvided);
    if (!board) return nil;
    const auto deadline = start + stream.engine.budget();
    const auto active = [&] { return mode()==EngineMode::Maia && gSearchGen.load() == generation; };
    bool firstCall = true;
    auto predict = [&](const cap::Tokens& t, int a, int b) -> std::unique_ptr<cap::Prediction> {
        @autoreleasepool {
            if(!active()) throw cap::InputRejected{};
            if(firstCall && stream.prefetch && capForeground.permits(stream.prefetchEpoch) &&
               stream.a==a && stream.b==b && *stream.future==t) {
                firstCall=false;
                return std::move(stream.prefetch);
            }
            const bool root=firstCall && a==selfElo && b==oppoElo;
            firstCall=false;
            Provider features=root?input:CAPInput(t,a,b,tokens.dataType);
            if(!features) throw cap::InputRejected{};
            for(int attempt=0;attempt<2;++attempt) {
                MLModel *target=static_cast<MLModel *>(objc_getAssociatedObject(model,&capCPU));
                if(!target) target=model;
                NSError *error=nil;
                Provider raw=nil;
                const auto began=cap::Clock::now();
                if(!attempt && began>=deadline) throw cap::BudgetReached{};
                @try { raw=original(target,selector,features,&error); }
                @catch(NSException *exception) { (void)exception; }
                stream.record(began);
                auto decoded=raw && !error?CAPDecode(raw,policy.dataType,value.dataType):nullptr;
                // A lifecycle interruption is not evidence of permanent hardware failure.
                if(!decoded && !attempt && active() && capForeground.permits(epoch)) {
                    NSArray *source=objc_getAssociatedObject(model,&capSource);
                    if(source) {
                        objc_setAssociatedObject(model,&capSource,nil,OBJC_ASSOCIATION_ASSIGN);
                        auto load=reinterpret_cast<LoadModel>(capFactory);
                        MLModel *cpu=load(MLModel.class,@selector(modelWithContentsOfURL:configuration:error:),
                                          source[0],source[1],nullptr);
                        if(cpu) {
                            objc_setAssociatedObject(model,&capCPU,cpu,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                            continue;
                        }
                    }
                }
                if(root) {
                    fallback.original=decoded?raw:nil;
                    fallback.error=error;
                    fallback.attempted=true;
                }
                if(!active()) return {};
                return decoded;
            }
            return {};
        }
    };
    auto batch=[&](const std::vector<cap::Board>& boards,int a,int b)->cap::Batch {
        @autoreleasepool {
            if(stream.latency>45 || !active()) return {};
            @try {
                NSMutableArray *requests=[NSMutableArray array];
                auto buffer=std::make_unique<cap::Tokens>();
                for(const auto& child:boards) {
                    cap::Board::encodeTokens(child,buffer->data());
                    Provider fp=CAPInput(*buffer,a,b,tokens.dataType);
                    if(!fp) return {};
                    [requests addObject:fp];
                }
                MLArrayBatchProvider *inputs=[[MLArrayBatchProvider alloc] initWithFeatureProviderArray:requests];
                NSError *err=nil;
                MLModel *target=objc_getAssociatedObject(model,&capCPU);
                if(!target) target=model;
                if(!active() || cap::Clock::now()>=deadline) return {};
                id<MLBatchProvider> results=[target predictionsFromBatch:inputs options:[MLPredictionOptions new] error:&err];
                if(err || !results || size_t(results.count)!=boards.size()) return {};
                cap::Batch values;
                for(NSInteger i=0;i<results.count;++i) {
                    auto v=CAPDecode([results featuresAtIndex:i],policy.dataType,value.dataType);
                    if(!v) return {};
                    values.push_back(std::move(v));
                }
                return values;
            } @catch(NSException *exception) { (void)exception;return {}; }
        }
    };
    const auto r=stream.engine.analyze(*board,selfElo,oppoElo,predict,start,batch);
    if (!active()) return nil;
    if (r.output && r.output->terminal != cap::Terminal::None) {
        // At 0x642E8 the host treats nil as no move. Do not invent a policy
        // or issue a model call after the draw/mate adjudication.
        fallback.attempted = true;
        fallback.error = [NSError errorWithDomain:@"CAP.Terminal" code:(NSInteger)r.output->terminal
            userInfo:@{NSLocalizedDescriptionKey: @"Terminal chess position"}];
    }
    Provider output = r.output && r.output->terminal == cap::Terminal::None
        ? CAPOutput(r.output->prediction, policy.dataType, value.dataType) : nil;
    if (!active()) return nil;
    if (!r.hit) stream.persist();
    CAPReport(r, snapshot.className, stream.engine.observedQuality(), stream.last, objc_getAssociatedObject(model,&capSource)?"ALL":"CPU", start);
    if(output && !r.hit && !r.expired && stream.latency<=15 && !r.output->ranked.empty() &&
       capForeground.permits(epoch) && capTicket.load()==requestTicket) {
        for(const auto& line:r.output->lines) {
            if(line.opponent.empty() || cap::Board::moveToIndex(line.move)!=
                cap::Board::moveToIndex(r.output->ranked.front().move)) continue;
            const auto next=board->makeMove(line.move).makeMove(line.opponent.front().move);
            const auto ticket=requestTicket;
            const int opponent=cap::opponentElo(selfElo,stream.engine.side(next.whiteToMove).accuracy);
            const auto dtype=tokens.dataType,pt=policy.dataType,vt=value.dataType;
            dispatch_async(stream.queue,^{
                @autoreleasepool {
                    std::unique_lock<std::mutex> guard(stream.mutex,std::try_to_lock);
                    if(!guard.owns_lock() || !capForeground.permits(epoch) || ticket!=capTicket.load() || mode()!=EngineMode::Maia ||
                       gSearchGen.load()!=generation || model!=stream.model) return;
                    @try {
                        try {
                            auto buffer=std::make_unique<cap::Tokens>();
                            cap::Board::encodeTokens(next,buffer->data());
                            Provider fp=CAPInput(*buffer,selfElo,opponent,dtype);
                            if(!fp || ticket!=capTicket.load()) return;
                            MLModel *cpu=objc_getAssociatedObject(model,&capCPU);
                            NSError *err=nil;
                            if(!capForeground.permits(epoch) || mode()!=EngineMode::Maia ||
                               gSearchGen.load()!=generation || capTicket.load()!=ticket) return;
                            Provider prediction=original(cpu?cpu:model,selector,fp,&err);
                            if(!err && prediction && ticket==capTicket.load() && capForeground.permits(epoch) &&
                               mode()==EngineMode::Maia && gSearchGen.load()==generation) {
                                stream.prefetchEpoch=epoch;
                                stream.prefetch=CAPDecode(prediction,pt,vt);
                                stream.future=std::move(buffer);
                                stream.a=selfElo;stream.b=opponent;
                            }
                        } catch(...) {}
                    } @catch(NSException *exception) { (void)exception; }
                }
            });
            break;
        }
    }
    return output;
}

#include "BulletStudy.inc"
#include "BulletScoreboard.inc"
static std::mutex capRouteGate;
static dispatch_queue_t CAPResources(){
    static dispatch_queue_t queue=dispatch_queue_create("cap.db.resources",DISPATCH_QUEUE_SERIAL);
    return queue;
}
static void CAPReleaseInactive(){
    dispatch_async(CAPResources(),^{
        if(mode()!=EngineMode::BulletDB)bullet::closeDB();
    });
}
static bullet::Choice CAPBullet(const cap::Board& b,int elo,uint64_t gen){
    std::unique_lock<std::mutex> lock(capRouteGate,std::defer_lock);
    if(NSThread.isMainThread){
        if(!lock.try_lock())return {};
    }else lock.lock();
    if(gen!=gSearchGen.load() || mode()!=EngineMode::BulletDB || !b.validPosition())return {};
    static bullet::Choice cached{};
    static cap::Board previous{};
    static uint64_t epoch=0;
    static int lastElo=0;
    if(epoch==gen && cached.level && elo==lastElo && previous.hash()==b.hash() &&
       previous.halfmove==b.halfmove && previous.fullmove==b.fullmove)return cached;
    struct List {
        cap::Move items[256];size_t n=0;
        void push_back(cap::Move m){if(n<256)items[n++]=m;}
        cap::Move* begin(){return items;}cap::Move* end(){return items+n;}
    } legal;
    b.generateInto(legal);
    if(!legal.n){if(b.inCheck())CAPReview(b,{},gen);return {};}
    static bullet::Last last{};
    static std::array<uint64_t,128> history{};
    static size_t used=0;
    static int profile=-1;
    if(epoch!=gen){last={};used=0;}
    else if(previous.hash()!=b.hash()){
        const int prior=last.known?pieceType(previous.sq[last.move.to]):0;
        last=bullet::learn::inferReply(previous,b,prior);
    }
    if(epoch!=gen || previous.hash()!=b.hash()){
        if(!last.known){used=0;profile=static_cast<int>(arc4random_uniform(23));}
        if(!b.halfmove)used=0;
        if(used==history.size()){
            std::move(history.begin()+1,history.end(),history.begin());
            --used;
        }
        history[used++]=b.repetitionHash();
        last.history={history.data(),used};
        last.profile=profile;
    }
    previous=b;epoch=gen;lastElo=elo;cached={};
    // Serialized by capRouteGate. Refreshing the same board returns the cached arrow.
    struct Opening {uint64_t hash;uint16_t move;};
    static Opening recent[256]{};
    auto& priorOpening=recent[bullet::mix(b.hash())%256];
    last.avoidOpening=b.fullmove<=3 && priorOpening.hash==b.hash()?priorOpening.move:0;
    const uint64_t position=b.hash();
    last.pressure=last.known?capStylePressure[b.whiteToMove?1:0].load():-1;
    uint64_t seed=position;
    if(b.fullmove<=10)arc4random_buf(&seed,sizeof(seed));
    cached=bullet::select(b,last,-1,elo,{legal.items,legal.n},seed);
    if(b.fullmove<=3 && cached.level==1)priorOpening={b.hash(),bullet::code(cached.move)};
    if(cached.level)CAPReview(b,cached.move,gen,last);
    return cached;
}

static Provider CAPHookedPrediction(MLModel *model, SEL sel, Provider features, NSError **error) {
    const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const auto original = reinterpret_cast<Predict>(capPrediction);
    const auto myGen=gSearchGen.load();
    const auto requested=mode();
    if (!cap::routePrediction(caller - capImage, requested!=EngineMode::Stockfish) ||
        capInMaiaHook) return original(model, sel, features, error);
    if(gSearchGen.load()!=myGen)return nil;
    ++capTicket;
    const CAPSnapshot snapshot = capPending;
    capPending = {};

    struct Guard {
        Guard() { capInMaiaHook = true; }
        ~Guard() { capInMaiaHook = false; }
    } guard;
    CAPFallback fallback;
    @autoreleasepool {
        @try {
            try {
                if(requested==EngineMode::BulletDB){
                    cap::Board board{};
                    if(snapshot.generation!=myGen || !snapshot.fen[0] ||
                       !cap::Board::tryFromFEN(snapshot.fen,board)){
                        CAPUILog(@"[BulletDB] bridge missing current FEN");return nil;
                    }
                    MLMultiArray* rating=CAPArray(features,@"self_elo",@[@1],true);
                    const auto started=cap::Clock::now();
                    CAPRecordBoard(board);
                    auto choice=CAPBullet(board,rating[0].intValue,myGen);
                    const double elapsed=std::chrono::duration<double,std::milli>(cap::Clock::now()-started).count();
                    if(!choice.level && myGen==gSearchGen.load())
                        CAPUILog(@"[BulletDB] no move, busy or terminal");
                    if(!choice.level||myGen!=gSearchGen.load())return nil;
                    auto out=std::make_unique<cap::Prediction>();
                    out->moveLogits.fill(-100.f);
                    const auto index=cap::Board::moveToIndex(choice.move,board.whiteToMove);
                    if(static_cast<size_t>(index)>=out->moveLogits.size())return nil;
                    out->moveLogits[index]=0;
                    auto desc=model.modelDescription.outputDescriptionsByName;
                    Provider result=CAPOutput(*out,desc[@"move_logits"].multiArrayConstraint.dataType,
                        desc[@"value_logits"].multiArrayConstraint.dataType);
                    if(myGen!=gSearchGen.load()||mode()!=EngineMode::BulletDB)return nil;
                    choice.move.toUCI();
                    CAPUILog([NSString stringWithFormat:@"[BulletDB] L%d %s %.2fms %@",choice.level,choice.move.uci,elapsed,NSThread.isMainThread?@"UI":@"worker"]);
                    return result;
                }
                Provider output = CAPAnalyze(model, sel, features, snapshot, fallback);
                if(myGen!=gSearchGen.load())return nil;
                if (output) return output;
            } catch (...) {
                // Unwind temporary buffers, lock and engine callback safely.
            }
        } @catch (NSException *exception) {
            (void)exception;
        }
        if(myGen!=gSearchGen.load()||mode()!=EngineMode::Maia)return nil;
        if (fallback.attempted) {
            if (error) *error = fallback.error;
            return fallback.original;
        }
        Provider raw=original(model,sel,features,error);
        return myGen==gSearchGen.load()?raw:nil;
    }
}

static char kCAPDebugLogBtnKey;

// One pending refresh, no retained viewer. Leave the text still while reading older lines.
static void CAPFollowLog(UITextView* viewer,uint64_t revision){
    __weak UITextView* weakViewer=viewer;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),dispatch_get_main_queue(),^{
        UITextView* tv=weakViewer;
        if(!tv.window)return;
        uint64_t next=revision;
        if(!tv.tracking && !tv.decelerating && !tv.selectedRange.length &&
           tv.contentOffset.y+tv.bounds.size.height>=tv.contentSize.height+tv.adjustedContentInset.bottom-40){
            NSArray<NSString*>* entries=nil;
            @synchronized(capInAppLogEntries){
                next=capLogRevision;
                if(next!=revision)entries=[capInAppLogEntries copy];
            }
            if(entries){
                NSString* text=[entries componentsJoinedByString:@"\n"];
                tv.text=text;
                if(text.length)[tv scrollRangeToVisible:NSMakeRange(text.length-1,1)];
            }
        }
        CAPFollowLog(tv,next);
    });
}
static void CAPShowDebugLog(UIView *fromView) {
    UIViewController *presenter = fromView.window.rootViewController;
    while (presenter.presentedViewController) presenter = presenter.presentedViewController;
    if (!presenter || presenter.isBeingDismissed) return;
    NSString *text;
    uint64_t revision;
    @synchronized(capInAppLogEntries) {
        revision=capLogRevision;
        text = capInAppLogEntries.count > 0
            ? [capInAppLogEntries componentsJoinedByString:@"\n"]
            : @"(no log entries yet)";
    }
    UIViewController *logVC = [[UIViewController alloc] init];
    logVC.title = @"CAP Debug Log";
    logVC.view.backgroundColor = [UIColor blackColor];
    UITextView *tv = [[UITextView alloc] initWithFrame:logVC.view.bounds];
    tv.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    tv.backgroundColor = [UIColor blackColor];
    tv.textColor = [UIColor greenColor];
    tv.font = [UIFont fontWithName:@"Menlo" size:11];
    tv.editable = NO;
    tv.selectable = YES;
    tv.alwaysBounceVertical = YES;
    tv.frame = logVC.view.bounds;
    tv.text = text;
    [logVC.view addSubview:tv];
    __weak UIViewController *weakVC = logVC;
    UIAction *close = [UIAction actionWithHandler:^(UIAction *) {
        [weakVC dismissViewControllerAnimated:YES completion:nil];
    }];
    logVC.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"Import"
        style:UIBarButtonItemStylePlain target:nil action:nil];
    logVC.navigationItem.leftBarButtonItem.primaryAction=[UIAction actionWithTitle:@"Import" image:nil identifier:nil
        handler:^(UIAction*){CAPImportStudy(weakVC);}];
    UIBarButtonItem* player=[[UIBarButtonItem alloc] initWithTitle:@"Me" style:UIBarButtonItemStylePlain target:nil action:nil];
    player.primaryAction=[UIAction actionWithTitle:@"Me" image:nil identifier:nil handler:^(UIAction*){CAPConfigurePlayer(weakVC);}];
    logVC.navigationItem.leftBarButtonItems=@[logVC.navigationItem.leftBarButtonItem,player];
    logVC.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemClose primaryAction:close];
    UINavigationController *nav = [[UINavigationController alloc] initWithRootViewController:logVC];
    nav.modalPresentationStyle = UIModalPresentationPageSheet;
    [presenter presentViewController:nav animated:YES completion:^{
        if (tv.text.length) [tv scrollRangeToVisible:NSMakeRange(tv.text.length - 1, 1)];
        CAPFollowLog(tv,revision);
    }];
}

static UIButton *CAPFindPauseButton(UIView *root) {
    if ([root isKindOfClass:UIButton.class]) {
        UIButton *b = (UIButton *)root;
        NSString *t = [b titleForState:UIControlStateNormal];
        if ([t containsString:@"ause"] || [t containsString:@"esume"] || [t containsString:@"ettings"])
            return b;
    }
    for (UIView *sub in root.subviews) {
        UIButton *found = CAPFindPauseButton(sub);
        if (found) return found;
    }
    return nil;
}

static void CAPInsertDebugLogButton(id panel) {
    if (![panel isKindOfClass:UIView.class]) return;
    UIButton *existing = objc_getAssociatedObject(panel, &kCAPDebugLogBtnKey);
    if ([existing isDescendantOfView:(UIView *)panel]) return;
    UIButton *pause = CAPFindPauseButton((UIView *)panel);
    if (!pause) return;
    UIView *child = pause;
    UIStackView *stack = nil;
    while (child.superview) {
        UIView *parent = child.superview;
        if ([parent isKindOfClass:UIStackView.class] &&
            [((UIStackView *)parent).arrangedSubviews containsObject:child]) {
            stack = (UIStackView *)parent;
            break;
        }
        child = parent;
    }
    if (!stack) return;
    NSUInteger idx = [stack.arrangedSubviews indexOfObject:child];
    if (idx == NSNotFound) return;
    UIButton *btn = [UIButton buttonWithType:UIButtonTypeSystem];
    [btn setTitle:@"Debug Log" forState:UIControlStateNormal];
    __weak UIView *weakPanel = panel;
    [btn addAction:[UIAction actionWithHandler:^(UIAction *) {
        CAPShowDebugLog(weakPanel);
    }] forControlEvents:UIControlEventTouchUpInside];
    [stack insertArrangedSubview:btn atIndex:idx + 1];
    objc_setAssociatedObject(panel, &kCAPDebugLogBtnKey, btn, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static IMP capMaiaSwitch;
static char capBulletKey;
static void CAPTransition(EngineMode next){
    if(mode()==next)return;
    gEngineMode.store(int(next));
    ++gSearchGen;++capTicket;
    if(next!=EngineMode::BulletDB)CAPReleaseInactive();
    else dispatch_async(CAPResources(),^{
        if(mode()==EngineMode::BulletDB && !bullet::openDB())CAPUILog(@"[BulletDB] open failed");
    });
}
static void CAPRefreshToggle(){
    NSUserDefaults* d=NSUserDefaults.standardUserDefaults;
    const bool host=[d boolForKey:@"ChessAssist_UseMaia"];
    const auto next=bullet::resolve([d boolForKey:@"CAPBulletDB"],host,capPrediction!=nullptr);
    if(next!=mode())CAPTransition(next);
}
static void CAPSwitchMaia(id panel,SEL sel,UISwitch* sw){
    [NSUserDefaults.standardUserDefaults setBool:NO forKey:@"CAPBulletDB"];
    UISwitch* db=objc_getAssociatedObject(panel,&capBulletKey);
    db.on=NO;
    CAPTransition(sw.on?EngineMode::Maia:EngineMode::Stockfish);
    reinterpret_cast<void(*)(id,SEL,id)>(capMaiaSwitch)(panel,sel,sw);
    CAPRefreshToggle();
}
static UISwitch* CAPFindMaia(UIView* v,id panel){
    if([v isKindOfClass:UISwitch.class]&&
        [[(UISwitch*)v actionsForTarget:panel forControlEvent:UIControlEventValueChanged] containsObject:@"swMaia:"])
        return (UISwitch*)v;
    for(UIView* child in v.subviews)if(UISwitch* s=CAPFindMaia(child,panel))return s;
    return nil;
}
static void CAPAddBullet(id panel){
    if(![panel isKindOfClass:UIView.class])return;
    UISwitch* maia=CAPFindMaia(panel,panel);
    UISwitch* old=objc_getAssociatedObject(panel,&capBulletKey);
    if(mode()==EngineMode::BulletDB)maia.on=NO;
    if([old isDescendantOfView:panel]){
        if(!old.userInteractionEnabled)return;
        if(old.enabled || !maia || !capMaiaSwitch){
            old.on=old.enabled && mode()==EngineMode::BulletDB;
            return;
        }
        [old.superview removeFromSuperview];
    }
    UIView* row=CAPFindPauseButton(panel);
    UIStackView* stack=nil;
    while(row.superview){
        UIView* parent=row.superview;
        if([parent isKindOfClass:UIStackView.class]){
            UIStackView* candidate=(UIStackView*)parent;
            if(candidate.axis==UILayoutConstraintAxisVertical &&
               [candidate.arrangedSubviews containsObject:row]){
                stack=candidate;break;
            }
        }
        row=parent;
    }
    if(!stack){CAPUILog(@"[BulletDB] Pause stack missing");return;}
    NSUInteger pos=[stack.arrangedSubviews indexOfObject:row];
    NSString* reason=!capPrediction ? @"Prediction bridge unavailable" :
        !capMaiaSwitch ? @"Maia handler unavailable" : !maia ? @"Maia switch missing" : nil;
    UILabel* label=[UILabel new];
    label.text=reason ? [@"Bullet DB - " stringByAppendingString:reason] : @"Bullet DB (Pure Database)";
    label.textColor=UIColor.whiteColor;label.adjustsFontSizeToFitWidth=YES;
    if(reason)CAPUILog([@"[BulletDB] " stringByAppendingString:reason]);
    UISwitch* db=[UISwitch new];db.enabled=!reason;
    db.on=db.enabled && mode()==EngineMode::BulletDB;
    db.accessibilityLabel=@"Bullet DB";
    __weak id weakPanel=panel;__weak UISwitch* native=maia;
    __weak UISwitch* weakDB=db;
    [db addAction:[UIAction actionWithHandler:^(UIAction* action){
        UISwitch* sender=(UISwitch*)action.sender;
        const BOOL enable=sender.on;
        const auto token=gSearchGen.load();
        void (^apply)(BOOL)=^(BOOL ok){
            UISwitch* control=weakDB;
            UISwitch* host=native;
            id owner=weakPanel;
            if(!control)return;
            control.userInteractionEnabled=YES;
            if(!owner || !host || objc_getAssociatedObject(owner,&capBulletKey)!=control ||
               token!=gSearchGen.load() || control.on!=enable){
                control.on=mode()==EngineMode::BulletDB;
                CAPReleaseInactive();
                return;
            }
            if(!ok){
                control.on=NO;label.text=@"Bullet DB - missing or invalid database";
                CAPUILog(label.text);return;
            }
            label.text=@"Bullet DB (Pure Database)";
            host.on=NO;
            [NSUserDefaults.standardUserDefaults setBool:enable forKey:@"CAPBulletDB"];
            CAPTransition(enable?EngineMode::BulletDB:EngineMode::Stockfish);
            reinterpret_cast<void(*)(id,SEL,id)>(capMaiaSwitch)(owner,sel_registerName("swMaia:"),control);
            host.on=NO;
            CAPRefreshToggle();
        };
        if(!enable){apply(YES);return;}
        sender.userInteractionEnabled=NO;
        dispatch_async(CAPResources(),^{
            @autoreleasepool {
                BOOL ready=bullet::openDB();
                dispatch_async(dispatch_get_main_queue(),^{apply(ready);});
            }
        });
    }] forControlEvents:UIControlEventValueChanged];
    UIStackView* line=[[UIStackView alloc] initWithArrangedSubviews:@[label,db]];
    line.spacing=8;line.alignment=UIStackViewAlignmentCenter;
    [stack insertArrangedSubview:line atIndex:pos];
    objc_setAssociatedObject(panel,&capBulletKey,db,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static IMP capBuild, capPopulate;
static void CAPBuildPanel(id panel, SEL sel) {
    reinterpret_cast<void (*)(id, SEL)>(capBuild)(panel, sel);
    CAPInsertDebugLogButton(panel);CAPAddBullet(panel);
}
static void CAPPopulatePanel(id panel, SEL sel) {
    reinterpret_cast<void (*)(id, SEL)>(capPopulate)(panel, sel);
    CAPInsertDebugLogButton(panel);CAPAddBullet(panel);
}

// Explicit initialization for every message hook, including the debug UI.
// Use only Objective-C dispatch on the verified host.
__attribute__((constructor)) static void CAPStart() {
    @autoreleasepool {
        capImage = CAPVerifiedImage();
        if (!capImage) return;
        capInAppLogEntries = [NSMutableArray new];
        dispatch_async(dispatch_get_main_queue(), ^{ CAPObserveForeground();CAPStudyTimer();CAPPracticeObservers(); });
        Class model = [MLModel class];
        SEL predict = @selector(predictionFromFeatures:error:);
        if (!class_getInstanceMethod(model, predict)) return;
        SEL factory=@selector(modelWithContentsOfURL:configuration:error:);
        if(class_getClassMethod(model,factory))
            MSHookMessageEx(object_getClass(model),factory,reinterpret_cast<IMP>(CAPLoad),&capFactory);
        CAPInstallCapture();
        MSHookMessageEx(model, predict, reinterpret_cast<IMP>(CAPHookedPrediction), &capPrediction);
        CAPUILog(@"[BulletDB] using prediction bridge");
        CAPRefreshToggle();
        [NSNotificationCenter.defaultCenter addObserverForName:NSUserDefaultsDidChangeNotification
            object:nil queue:nil usingBlock:^(NSNotification *) {
                static std::atomic<bool> scheduled{false};
                if(!scheduled.exchange(true))dispatch_async(dispatch_get_main_queue(),^{
                    scheduled.store(false);CAPRefreshToggle();
                });
            }];
        Class panel = objc_getClass("CHSettingsPanel");
        SEL sw=sel_registerName("swMaia:");
        if(panel&&class_getInstanceMethod(panel,sw))
            MSHookMessageEx(panel,sw,reinterpret_cast<IMP>(CAPSwitchMaia),&capMaiaSwitch);
        [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
            object:nil queue:nil usingBlock:^(NSNotification*){
                dispatch_async(CAPResources(),^{bullet::trimDB();});
            }];
        SEL build = sel_registerName("build"), populate = sel_registerName("populate");
        if (panel && class_getInstanceMethod(panel, build))
            MSHookMessageEx(panel, build, reinterpret_cast<IMP>(CAPBuildPanel), &capBuild);
        if (panel && class_getInstanceMethod(panel, populate))
            MSHookMessageEx(panel, populate, reinterpret_cast<IMP>(CAPPopulatePanel), &capPopulate);
        CAPUILog(@"Maia bridge initialized for Chess 4.10.22");
    }
}
