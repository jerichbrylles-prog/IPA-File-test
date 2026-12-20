// Included once by Tweak.xm. Offsets are image-relative for the UUID checked by CAPVerifiedImage.
extern "C" void MSHookFunction(void*,void*,void**);
static bool capNativeReady=false;
static void (*capPosition)(NSString*);
static void (*capPaint)(const void*);
static void (*capResult)(NSString*,NSArray*,int,int,id,double);
static dispatch_queue_t capDBQueue;
static NSString* capCurrentFEN;
static std::atomic<uint64_t> capPositionID{0};
static char capOrigin;
static bool CAPIsCurrent(bullet::Request r){
    return r.current(mode(),gSearchGen.load(),capPositionID.load());
}
static bool CAPBoardEnabled(){
    return *reinterpret_cast<const volatile uint8_t*>(capImage+0x26c0ed1)==1;
}
static void CAPClearLines(){
    reinterpret_cast<void(*)()>(capImage+0x53454)();
}
// The draw block at 0x5ea70 captures the array at +32. Its first dictionary
// retains the primary move under "move". Tag a unique string, never a shared literal.
static void CAPDrawBlock(const void* block){
    if(!capNativeReady){capPaint(block);return;}
    void* payload=nullptr;
    memcpy(&payload,static_cast<const char*>(block)+32,sizeof(payload));
    NSArray* list=(__bridge NSArray*)payload;
    id first=[list isKindOfClass:NSArray.class]?list.firstObject:nil;
    id uci=[first isKindOfClass:NSDictionary.class]?first[@"move"]:nil;
    NSArray* tag=uci?objc_getAssociatedObject(uci,&capOrigin):nil;
    bool fresh=tag && CAPIsCurrent({EngineMode::BulletDB,[tag[0] unsignedLongLongValue],
                                     [tag[1] unsignedLongLongValue]}) && CAPBoardEnabled();
    if(bullet::allowPaint(mode(),tag!=nil,fresh))capPaint(block);
}
// Both stock and Maia completions converge here. Only the direct DB path
// below can call the original result formatter while BulletDB is active.
static void CAPNativeResult(NSString* uci,NSArray* lines,int mate,int distance,id view,double score){
    if(!capNativeReady||mode()!=EngineMode::BulletDB)capResult(uci,lines,mate,distance,view,score);
}
static void CAPRequestDB(NSString* fen){
    const bullet::Request r{EngineMode::BulletDB,gSearchGen.load(),++capPositionID};
    if(!CAPIsCurrent(r))return;
    CAPClearLines();
    if(!CAPBoardEnabled()||!fen.length)return;
    const int elo=*reinterpret_cast<const int*>(capImage+0x26c0ed8);
    dispatch_async(capDBQueue,^{
        @autoreleasepool {
            if(!CAPIsCurrent(r))return;
            @try {
                cap::Board b{};
                if(!cap::Board::tryFromFEN(fen.UTF8String,b)){
                    CAPUILog(@"[BulletDB] rejected invalid FEN");return;
                }
                auto choice=CAPBullet(b,elo,r.generation);
                if(!CAPIsCurrent(r))return;
                if(!choice.level){CAPUILog(@"[BulletDB] no move or missing resources");return;}
                choice.move.toUCI();
                NSMutableString* uci=[NSMutableString stringWithUTF8String:choice.move.uci];
                objc_setAssociatedObject(uci,&capOrigin,@[@(r.generation),@(r.position)],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                dispatch_async(dispatch_get_main_queue(),^{
                    if(!CAPIsCurrent(r)||!CAPBoardEnabled())return;
                    // Same register layout as 0x5d7a4. A nil target makes the
                    // formatter resolve the current board through its weak references.
                    capResult(uci,@[],0,0,nil,0.);
                    CAPUILog([NSString stringWithFormat:@"[BulletDB] L%d submitted %@",choice.level,uci]);
                });
            } @catch(NSException* exception){
                CAPUILog([NSString stringWithFormat:@"[BulletDB] %@",exception.name]);
            }
        }
    });
}
static void CAPOnPosition(NSString* fen){
    if(!capNativeReady){capPosition(fen);return;}
    if(!NSThread.isMainThread){
        const auto gen=gSearchGen.load();
        dispatch_async(dispatch_get_main_queue(),^{if(gen==gSearchGen.load())CAPOnPosition(fen);});
        return;
    }
    bool changed=![capCurrentFEN isEqualToString:fen];
    capCurrentFEN=[fen copy];
    if(mode()!=EngineMode::BulletDB){capPosition(fen);return;}
    if(changed)CAPRequestDB(capCurrentFEN);
}
static void CAPRefreshBoard(){
    if(!capNativeReady)return;
    ++capPositionID;
    if(mode()==EngineMode::BulletDB)CAPRequestDB(capCurrentFEN);
    else{
        CAPClearLines();
        if(capCurrentFEN.length&&CAPBoardEnabled())capPosition(capCurrentFEN);
    }
}
// Secondary native analysis can be requested by old callbacks. Complete
// without a line so the host can retire its busy state without a new search.
struct CAPLine {char uci[8];bool valid,mate;int score;};
struct CAPMaiaReply {char uci[8];double value,win;bool valid;int count;char moves[4][8];double probabilities[4];};
static_assert(sizeof(CAPLine)==16 && sizeof(CAPMaiaReply)==96);
using CAPLineReply=void(^)(const CAPLine*,int);
using CAPPolicyReply=void(^)(CAPMaiaReply);
static void (*capGo)(const char*,intptr_t,intptr_t,intptr_t,CAPLineReply);
static void (*capMaiaGo)(const char*,intptr_t,intptr_t,CAPPolicyReply);
static void CAPGo(const char* fen,intptr_t depth,intptr_t elo,intptr_t lines,CAPLineReply done){
    const auto gen=gSearchGen.load();
    if(mode()==EngineMode::BulletDB){if(done)done(nullptr,0);return;}
    if(!done){capGo(fen,depth,elo,lines,nil);return;}
    capGo(fen,depth,elo,lines,^(const CAPLine* data,int count){
        if(gen!=gSearchGen.load()||mode()==EngineMode::BulletDB)done(nullptr,0);
        else done(data,count);
    });
}
static void CAPMaiaGo(const char* fen,intptr_t elo,intptr_t opponent,CAPPolicyReply done){
    const auto gen=gSearchGen.load();
    if(!capNativeReady){capMaiaGo(fen,elo,opponent,done);return;}
    if(mode()==EngineMode::BulletDB){if(done)done({});return;}
    if(!done){capMaiaGo(fen,elo,opponent,nil);return;}
    capMaiaGo(fen,elo,opponent,^(CAPMaiaReply result){
        if(gen!=gSearchGen.load()||mode()==EngineMode::BulletDB)done({});
        else done(result);
    });
}
template<class F>static bool CAPBind(uintptr_t offset,F replacement,F& original){
    void* next=nullptr;
    MSHookFunction(reinterpret_cast<void*>(capImage+offset),reinterpret_cast<void*>(replacement),&next);
    original=reinterpret_cast<F>(next);
    return original!=nullptr;
}
static void CAPInstallNative(){
    const auto word=[](uintptr_t offset){return *reinterpret_cast<const uint32_t*>(capImage+offset);};
    if(word(0x5bd24)!=0xd10483ff||word(0x5d7e0)!=0x6db923e9||word(0x5ea70)!=0xd102c3ff||
       word(0x53454)!=0xd10443ff||word(0x5fe10)!=0xd10283ff||word(0x63ef0)!=0x6db82beb)return;
    capDBQueue=dispatch_queue_create("cap.bulletdb",DISPATCH_QUEUE_SERIAL);
    capNativeReady=CAPBind(0x5ea70,CAPDrawBlock,capPaint)&&CAPBind(0x5d7e0,CAPNativeResult,capResult)&&
        CAPBind(0x5fe10,CAPGo,capGo)&&CAPBind(0x63ef0,CAPMaiaGo,capMaiaGo)&&CAPBind(0x5bd24,CAPOnPosition,capPosition);
    if(!capNativeReady)CAPUILog(@"[BulletDB] native routing unavailable");
}
