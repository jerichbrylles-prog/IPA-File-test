#include "BulletLearn.hpp"
#include <cstdio>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
// Private position journal. Only archive moves serve as training labels.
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
static NSUInteger capReviewIndex=0;
static bullet::learn::ReviewWindow capWindow;

static NSInteger capStage=-1,capPiece=0;
static bullet::learn::Topic capTopic=bullet::learn::Topic::Routine;
static NSString* capLastFen;
static NSUInteger capSegment=0,capUpdates=0;
struct CAPProgress {
    bullet::learn::Net trial;
    bullet::learn::Skills current,base,test;
    bullet::learn::ReviewWindow window;
    NSUInteger batch,eval,index;
    double baseline,cost;
    NSInteger stage,piece;
    bullet::learn::Topic topic;
};
static void CAPCheckpoint(){
    auto active=bullet::learn::snapshot();
    CAPProgress progress{capCandidate,capCurrent,capBaseStats,capTrialStats,capWindow,
        capBatch,capEval,capReviewIndex,capBaseline,capTrial,capStage,capPiece,capTopic};
    NSDictionary* state=@{@"weights":[NSData dataWithBytes:&active length:sizeof(active)],
        @"cursor":@(capCursor),@"epoch":@(capEpoch),@"fen":capLastFen?capLastFen:@"",
        @"segment":@(capSegment),@"accepted":@(capUpdates),
        @"progress1":[NSData dataWithBytes:&progress length:sizeof(progress)]};
    if(![state writeToURL:CAPStudyURL(@"model.plist") error:nil])CAPUILog(@"[Memory] Checkpoint failed");
}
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
    NSData* data=state[@"progress1"];
    if([data isKindOfClass:NSData.class] && data.length==sizeof(CAPProgress)){
        CAPProgress v{};
        std::memcpy(&v,data.bytes,sizeof(v));
        if(v.trial.valid() && v.batch<=64 && v.eval<=64 && (!v.eval || v.batch==64) &&
           v.window.next>=0 && v.window.next<16){
            capCandidate=v.trial;capCurrent=v.current;capBaseStats=v.base;capTrialStats=v.test;
            capWindow=v.window;capBatch=v.batch;capEval=v.eval;capReviewIndex=v.index;
            capBaseline=v.baseline;capTrial=v.cost;capStage=v.stage;capPiece=v.piece;capTopic=v.topic;
            capLastFen=state[@"fen"];capSegment=[state[@"segment"] unsignedIntegerValue];
            capUpdates=[state[@"accepted"] unsignedIntegerValue];
            CAPUILog([NSString stringWithFormat:@"[Memory] Restored segment %lu, training %lu/64, validation %lu/64, accepted %lu",
                (unsigned long)capSegment,(unsigned long)capBatch,(unsigned long)capEval,(unsigned long)capUpdates]);
        }
    }
    CAPUILog([NSString stringWithFormat:@"[Study] human archive cursor %lu",(unsigned long)capCursor]);
}
static void CAPTrainRecord(const bullet::learn::Game& game,float rate){
    using namespace bullet::learn;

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
    bool better=capCandidate.valid() && capTrial<capBaseline && capTrialStats.safe(capBaseStats) && capTrialStats.matesSolved>=capBaseStats.matesSolved;
    CAPUILog([NSString stringWithFormat:@"[Tactics] Policy mate-in-one solved %d -> %d of %d (current vs trial)",capBaseStats.matesSolved,capTrialStats.matesSolved,capBaseStats.n[Mate]]);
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
    if(better)++capUpdates;
    CAPUILog([NSString stringWithFormat:@"[Study] %@ loss %.2f -> %.2f. Accepted updates %lu",
        better?@"Accepted":@"Rejected",capBaseline,capTrial,(unsigned long)capUpdates]);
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
            if(!state){CAPStudyStep();CAPCheckpoint();}
            pending.store(false);
        }
    });
}
static void CAPRecordBoard(cap::Board board){
    dispatch_async(CAPStudyQueue(),^{
        @autoreleasepool {
            using namespace bullet::learn;
            CAPStudyInit();
            NSString* fen=[NSString stringWithUTF8String:board.toFEN().c_str()];
            if([fen isEqualToString:capLastFen])return;
            cap::Board parent{};
            cap::Move first{};
            bullet::Last last{};
            if(capLastFen.length && cap::Board::tryFromFEN(capLastFen.UTF8String,parent))
                last=inferReply(parent,board,0,&first);
            NSMutableString* line=[NSMutableString string];
            if(!last.known)++capSegment;
            [line appendFormat:@"%.3f %lu ",NSDate.date.timeIntervalSince1970,(unsigned long)capSegment];
            if(!last.known)[line appendString:@"start/gap "];
            else for(auto m:{first,last.move}){
                if(m.from==m.to)continue;
                m.toUCI();
                [line appendFormat:@"%s ",m.uci];
                auto topic=review(parent,m);
                if(topic!=Topic::Routine){
                    capStage=phase(parent);capPiece=cap::pieceType(parent.sq[m.from]);capTopic=topic;
                    CAPUILog([NSString stringWithFormat:@"[Review] %@ %s %@. Reviewing archive examples.",
                        parent.whiteToMove?@"White":@"Black",m.uci,topic==Topic::Material?@"material risk":
                        topic==Topic::Finish?@"possible missed finish":@"mate danger"]);
                }
                auto child=parent.makeMove(m);
                capWindow.observe(Situation::from(child,{m,parent.sq[m.to]!=cap::EMPTY ||
                    (cap::pieceType(parent.sq[m.from])==1 && m.to==parent.epSquare),true}));
                parent=child;
            }
            List legal;board.generateInto(legal);
            if(!legal.n){
                NSString* result=board.inCheck()?(board.whiteToMove?@"0-1":@"1-0"):@"stalemate";
                [line appendFormat:@"%@ ",result];
                CAPUILog([@"[Memory] Observed terminal board " stringByAppendingString:result]);
            }
            [line appendFormat:@"%@\n",fen];
            NSData* bytes=[line dataUsingEncoding:NSUTF8StringEncoding];
            FILE* file=std::fopen(CAPStudyURL(@"positions.log").fileSystemRepresentation,"ab");
            bool ok=file && std::fwrite(bytes.bytes,1,bytes.length,file)==bytes.length;
            if(file && std::fclose(file))ok=false;
            if(!ok)CAPUILog(@"[Memory] Position write failed");
            else capLastFen=fen;
            CAPCheckpoint();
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
                CAPStudyInit();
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
