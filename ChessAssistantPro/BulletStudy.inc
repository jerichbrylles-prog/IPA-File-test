#include "BulletLearn.hpp"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
// Serial utility queue. No live FEN, engine prediction or host result enters study.
static dispatch_queue_t CAPStudyQueue(){
    static dispatch_queue_t q=dispatch_queue_create("cap.human.study",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,QOS_CLASS_UTILITY,0));
    return q;
}
static NSURL* CAPStudyURL(NSString* file){
    NSURL* base=[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
        inDomains:NSUserDomainMask].firstObject;
    NSURL* dir=[base URLByAppendingPathComponent:@"BulletStudy1" isDirectory:YES];
    [NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil];
    return [dir URLByAppendingPathComponent:file];
}
static NSArray<NSString*>* CAPStudyLines(NSURL* url){
    if(!url)return @[];
    NSString* text=[NSString stringWithContentsOfURL:url encoding:NSASCIIStringEncoding error:nil];
    if(!text.length)return @[];
    return [[text stringByReplacingOccurrencesOfString:@"\r" withString:@""]
        componentsSeparatedByString:@"\n"];
}
static NSArray<NSString*> *capGames,*capValidation;
static NSUInteger capCursor=0,capBatch=0,capEval=0;
static bullet::learn::Net capCandidate;
static bullet::learn::Skills capCurrent,capBaseStats,capTrialStats;
static NSUInteger capEpoch=0;
static double capBaseline=0,capTrial=0;
static void CAPStudyInit(){
    if(capGames)return;
    auto bundle=NSBundle.mainBundle;
    capValidation=CAPStudyLines([bundle URLForResource:@"bullet_validation" withExtension:@"txt"]);
    capGames=[CAPStudyLines([bundle URLForResource:@"bullet_study" withExtension:@"txt"])
        arrayByAddingObjectsFromArray:CAPStudyLines(CAPStudyURL(@"imports.txt"))];
    NSDictionary* state=[NSDictionary dictionaryWithContentsOfURL:CAPStudyURL(@"model.plist") error:nil];
    NSData* payload=state[@"weights"];
    if([payload isKindOfClass:NSData.class] && payload.length==sizeof(capCandidate)){
        std::memcpy(&capCandidate,payload.bytes,sizeof(capCandidate));
        if(capCandidate.valid()){
            bullet::learn::publish(capCandidate);
            capEpoch=[state[@"epoch"] unsignedIntegerValue];
            capCursor=std::min([state[@"cursor"] unsignedIntegerValue],capGames.count);
        }
    }
    capCandidate=bullet::learn::snapshot();
    CAPUILog([NSString stringWithFormat:@"[Study] human archive cursor %lu",(unsigned long)capCursor]);
}
static NSUInteger capReviewIndex=0;
static bullet::learn::ReviewWindow capWindow;
static uint64_t capSituationGen=0;
static void CAPTrainRecord(const bullet::learn::Game& game,float rate){
    using namespace bullet::learn;
    if(capSituationGen!=gSearchGen.load())capWindow={};
    auto m=study(capCandidate,game,rate,nullptr,&capCurrent,nullptr,&capWindow);
    capWindow.advance();
    ++capBatch;
    if(!m.n || !capCandidate.valid()){
        capCandidate=snapshot();capBatch=0;
        CAPUILog(@"[Study] Discarded invalid training batch.");
        return;
    }
    NSMutableString* line=[NSMutableString stringWithFormat:
        @"[Study] I replayed %d human moves. Predicted %d correctly. Training %lu/64.",
        m.n,m.hits,(unsigned long)capBatch];
    if(m.similar){
        m.example.toUCI();
        [line appendFormat:@" I emphasized %d replies. Archive ply %d played %s (%@).",
            m.similar,m.examplePly,m.example.uci,m.strongest==1?@"same position":
                m.strongest>.5f?@"similar pawn structure":@"similar move context"];
    }
    if(m.discounted)[line appendFormat:@" Reduced weight on %d loose pieces captured next.",m.discounted];
    CAPUILog(line);
}
static NSInteger capStage=-1,capPiece=0;
static bullet::learn::Topic capTopic=bullet::learn::Topic::Routine;
static void CAPStudyStep(){
    using namespace bullet::learn;
    CAPStudyInit();
    // Index each human record once per launch, including newly appended imports.
    // Repeated training epochs must never inflate opening statistics.
    static NSUInteger indexed=0;
    for(int i=0;i<6 && indexed<capGames.count;++i){
        NSString* row=capGames[indexed++];
        Game record;
        if(row.length && record.parse(row.UTF8String))repertoire.observe(record);
    }
    if(capValidation.count<64)return;
    Game game;
    if(!capEval && capBatch<64 && capBatch%2==1 && capStage>=0 && capGames.count){
        for(int i=0;i<8;i++){
            auto row=capGames[capReviewIndex++%capGames.count];
            if(row.length && game.parse(row.UTF8String) &&
               matches(game,int(capStage),int(capPiece),capTopic)){
                CAPTrainRecord(game,.00005f);
                capStage=-1;return;
            }
        }
        if(capTopic==Topic::Routine)capStage=-1;
    }
    if(!capEval && capBatch<64 && capGames.count){
        if(capCursor>=capGames.count){capCursor=0;++capEpoch;}
        NSString* row=capGames[capCursor++];
        if(row.length && game.parse(row.UTF8String)){
            CAPTrainRecord(game,capEpoch?.000025f:.0001f);
        }
        return;
    }
    if(!capBatch)return;
    if(capEval<64){
        if(!game.parse(capValidation[capEval].UTF8String))return;
        auto base=snapshot();
        capBaseline+=study(base,game,0,&capBaseStats).loss;
        capTrial+=study(capCandidate,game,0,&capTrialStats).loss;
        ++capEval;
        if(capEval==1 || capEval%4==0)CAPUILog([NSString stringWithFormat:
            @"[Study] I checked %lu/64 validation games. Loss %.2f current, %.2f trial. Lower is better.",
            (unsigned long)capEval,capBaseline,capTrial]);
        return;
    }
    bool better=capCandidate.valid() && capTrial<capBaseline && capTrialStats.safe(capBaseStats);
    if(!better)CAPUILog(!capCandidate.valid()?@"[Study] Invalid weights.":
        capTrial>=capBaseline?@"[Study] Prediction loss did not improve. Keeping current model.":
        @"[Study] A skill regressed beyond tolerance. Keeping current model.");
    if(better)publish(capCandidate);
    else capCandidate=snapshot();
    capCurrent=better?capTrialStats:capBaseStats;
    capTrialStats={};capBaseStats={};
    int weak=capCurrent.extreme(true),strong=capCurrent.extreme(false);
    if(weak>=0 && strong>=0){
        NSMutableString* report=[NSMutableString stringWithFormat:@"[Study] human matches, focus %s, best %s",labels[weak],labels[strong]];
        for(int i=0;i<SkillCount;i++)if(capCurrent.n[i])
            [report appendFormat:@" %s %d/%d",labels[i],capCurrent.hits[i],capCurrent.n[i]];
        CAPUILog(report);
    }
    NSData* weights=[NSData dataWithBytes:&capCandidate length:sizeof(capCandidate)];
    NSDictionary* state=@{@"weights":weights,@"cursor":@(capCursor),@"epoch":@(capEpoch)};
    BOOL saved=[state writeToURL:CAPStudyURL(@"model.plist") error:nil];
    CAPUILog([NSString stringWithFormat:@"[Study] %lu games %@ %.2f -> %.2f %@",
        (unsigned long)capBatch,better?@"accepted":@"rejected",capBaseline,capTrial,saved?@"saved":@"save failed"]);
    capEval=capBatch=0;capBaseline=capTrial=0;
}
static void CAPStudySchedule(){
    static std::atomic<bool> pending{false};
    if(mode()!=EngineMode::BulletDB || pending.exchange(true))return;
    dispatch_async(CAPStudyQueue(),^{
        @autoreleasepool {
            static int previous=-1;
            int state=mode()!=EngineMode::BulletDB || !capForeground.permits(capForeground.snapshot())?1:
                NSProcessInfo.processInfo.thermalState>=NSProcessInfoThermalStateSerious?2:
                NSProcessInfo.processInfo.lowPowerModeEnabled?3:0;
            if(state!=previous){
                previous=state;
                CAPUILog(state==1?@"[Study] Paused while inactive.":state==2?@"[Study] Paused for temperature.":
                    state==3?@"[Study] Paused for Low Power Mode.":@"[Study] Human archive study active.");
            }
            if(!state)CAPStudyStep();
            pending.store(false);
        }
    });
}
static void CAPReview(cap::Board board,cap::Move move,uint64_t gen,bullet::Last observed={}){
    using namespace bullet::learn;
    observed.history={};
    static std::atomic<bool> queued{false};
    if(queued.exchange(true))return;
    dispatch_async(CAPStudyQueue(),^{
        @autoreleasepool {
            if(gen==gSearchGen.load() && mode()==EngineMode::BulletDB &&
               capForeground.permits(capForeground.snapshot()) &&
               NSProcessInfo.processInfo.thermalState<NSProcessInfoThermalStateSerious &&
               !NSProcessInfo.processInfo.lowPowerModeEnabled){
                if(capSituationGen!=gen)capWindow={};
                capSituationGen=gen;
                capWindow.observe(Situation::from(board,observed));
                auto topic=review(board,move);
                if(topic!=Topic::Routine || capStage<0){
                    capTopic=topic;capStage=phase(board);capPiece=cap::pieceType(board.sq[move.from]);
                    if(topic!=Topic::Routine)CAPUILog([NSString stringWithFormat:
                        @"[Study] reviewing human examples: %@",topic==Topic::Material?@"material":topic==Topic::Finish?@"finish":@"mate threat"]);
                }
            }
            queued.store(false);
        }
    });
    CAPStudySchedule();
}
static void CAPStudyTimer(){
    static dispatch_source_t timer;
    if(timer)return;
    timer=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,CAPStudyQueue());
    dispatch_source_set_timer(timer,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),2*NSEC_PER_SEC,NSEC_PER_SEC/4);
    dispatch_source_set_event_handler(timer,^{CAPStudySchedule();});
    dispatch_resume(timer);
}
@interface CAPStudyPicker:NSObject<UIDocumentPickerDelegate>
@end
@implementation CAPStudyPicker
-(void)documentPicker:(UIDocumentPickerViewController*)picker didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    (void)picker;
    NSURL* url=urls.firstObject;
    if(!url)return;
    dispatch_async(CAPStudyQueue(),^{
        @autoreleasepool {
            CAPStudyInit();
            NSNumber* size=nil;
            if(![url getResourceValue:&size forKey:NSURLFileSizeKey error:nil] || !size || size.unsignedLongLongValue>2000000){
                CAPUILog(@"[Study] file unavailable or over 2 MB");return;
            }
            auto previous=CAPStudyLines(CAPStudyURL(@"imports.txt"));
            NSMutableOrderedSet* accepted=[NSMutableOrderedSet orderedSetWithArray:previous];
            [accepted removeObject:@""];
            NSMutableSet* known=[NSMutableSet setWithArray:capGames];
            [known addObjectsFromArray:capValidation];
            NSMutableArray* added=[NSMutableArray array];
            for(NSString* row in CAPStudyLines(url)){
                if(accepted.count>=10000)break;
                if(!row.length || row.length>2402 || [known containsObject:row])continue;
                bullet::learn::Game g;
                if(!g.parse(row.UTF8String))continue;
                [accepted addObject:row];[known addObject:row];[added addObject:row];
            }
            if(!added.count){CAPUILog(@"[Study] no new eligible records");return;}
            NSString* text=[accepted.array componentsJoinedByString:@"\n"];
            if(![text writeToURL:CAPStudyURL(@"imports.txt") atomically:YES encoding:NSASCIIStringEncoding error:nil]){
                CAPUILog(@"[Study] import failed");return;
            }
            capGames=[capGames arrayByAddingObjectsFromArray:added];
            CAPUILog([NSString stringWithFormat:@"[Study] queued %lu human games",(unsigned long)added.count]);
        }
    });
}
@end
static void CAPImportStudy(UIViewController* vc){
    UIAlertController* alert=[UIAlertController alertControllerWithTitle:@"Import human games"
        message:@"Choose a study text file converted with bullet_human.py. Only import unaided human games. Exclude bots and games played with suggestions."
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    __weak UIViewController* weak=vc;
    [alert addAction:[UIAlertAction actionWithTitle:@"Confirm human games" style:UIAlertActionStyleDefault handler:^(UIAlertAction*){
        static CAPStudyPicker* delegate=[CAPStudyPicker new];
        UIDocumentPickerViewController* picker=[[UIDocumentPickerViewController alloc]
            initForOpeningContentTypes:@[UTTypePlainText] asCopy:YES];
        picker.delegate=delegate;
        [weak presentViewController:picker animated:YES completion:nil];
    }]];
    [vc presentViewController:alert animated:YES completion:nil];
}
