#include <memory>
// Optional local scoreboard reader. Only inspect visible labels, never text fields,
// account tokens, web views or network traffic. Ambiguous player pairs are ignored.
static NSString* const CAPPracticeName=@"CAPPracticeName";
static void CAPConfigurePlayer(UIViewController* vc){
    UIAlertController* alert=[UIAlertController alertControllerWithTitle:@"Practice scoreboard"
        message:@"Enter your displayed username to recognize visible player names, ratings and results locally in Debug Log. Clear it to disable."
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field){
        field.text=[NSUserDefaults.standardUserDefaults stringForKey:CAPPracticeName];
        field.placeholder=@"Your username";
        field.autocorrectionType=UITextAutocorrectionTypeNo;
        field.autocapitalizationType=UITextAutocapitalizationTypeNone;
    }];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    __weak UIAlertController* weak=alert;
    [alert addAction:[UIAlertAction actionWithTitle:@"Save" style:UIAlertActionStyleDefault handler:^(UIAlertAction*){
        NSString* name=[weak.textFields.firstObject.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if(name.length && [name rangeOfString:@"^[A-Za-z0-9_-]{2,32}$" options:NSRegularExpressionSearch].location==NSNotFound){
            CAPUILog(@"[Match] Invalid username. Setting unchanged.");return;
        }
        [NSUserDefaults.standardUserDefaults setObject:name forKey:CAPPracticeName];
        CAPUILog(name.length?@"[Match] Looking for two visible player labels.":@"[Match] Player recognition off.");
    }]];
    [vc presentViewController:alert animated:YES completion:nil];
}
static void CAPScanScoreboard(){
    static NSString *previous;
    static NSTimeInterval lastScore=0;
    if(mode()!=EngineMode::BulletDB || UIApplication.sharedApplication.applicationState!=UIApplicationStateActive){
        previous=nil;lastScore=0;return;
    }
    NSString* me=[NSUserDefaults.standardUserDefaults stringForKey:CAPPracticeName].lowercaseString;
    if(!me.length){previous=nil;lastScore=0;return;}
    UIWindow* window=nil;
    for(UIScene* scene in UIApplication.sharedApplication.connectedScenes){
        if(scene.activationState!=UISceneActivationStateForegroundActive || ![scene isKindOfClass:UIWindowScene.class])continue;
        window=((UIWindowScene*)scene).keyWindow;
        if(window)break;
    }
    if(!window)return;
    static NSRegularExpression* player=[NSRegularExpression regularExpressionWithPattern:
        @"^(?:(?:GM|IM|FM|CM|WGM|WIM|WFM|WCM) +)?([a-zA-Z0-9_-]{2,32})\\s*\\(([0-9]{3,4})\\)$" options:0 error:nil];
    NSMutableArray<UIView*>* views=[NSMutableArray arrayWithObject:window];
    NSMutableDictionary<NSString*,NSString*>* players=[NSMutableDictionary new];
    NSString* status=nil;
    for(NSUInteger i=0;i<views.count && i<600;++i){
        UIView* v=views[i];
        if(v.hidden || v.alpha<.05 || [v isKindOfClass:UITextField.class] || [v isKindOfClass:UITextView.class])continue;
        if(![v isKindOfClass:UILabel.class]){
            if(views.count<600)[views addObjectsFromArray:v.subviews];
            continue;
        }
        NSString* label=((UILabel*)v).text;
        if(!label.length || label.length>72)continue;
        CGRect frame=[v convertRect:v.bounds toView:window];
        if(frame.size.width<=0 || frame.size.height<=0 || frame.origin.x+frame.size.width<=0 ||
           frame.origin.y+frame.size.height<=0 || frame.origin.x>=window.bounds.size.width ||
           frame.origin.y>=window.bounds.size.height)continue;
        label=[label stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSString* key=label.lowercaseString;
        if([@[@"finding opponent",@"searching for opponent",@"finding a match",@"you won",@"you lost",
              @"white won",@"black won",@"game drawn",@"draw by agreement",@"draw by stalemate",
              @"white won by checkmate",@"black won by checkmate",@"you won by checkmate",@"you lost by checkmate"] containsObject:key])status=key;
        NSTextCheckingResult* m=[player firstMatchInString:label options:0 range:NSMakeRange(0,label.length)];
        if(!m && label.length<=32 && v.superview.subviews.count<=6 &&
           [label rangeOfString:@"^[A-Za-z][A-Za-z0-9_-]{1,31}$" options:NSRegularExpressionSearch].location!=NSNotFound){
            NSString* rating=nil;
            for(UIView* other in v.superview.subviews){
                if(other==v || other.hidden || ![other isKindOfClass:UILabel.class])continue;
                NSString* text=((UILabel*)other).text;
                if(!text.length || text.length>6)continue;
                if([text rangeOfString:@"^[(]?[0-9]{3,4}[)]?$" options:NSRegularExpressionSearch].location!=NSNotFound){
                    if(rating){rating=nil;break;}
                    rating=[text stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"()"]];
                }
            }
            if(rating)players[key]=[NSString stringWithFormat:@"%@ (%@)",label,rating];
        }
        if(m){
            NSString* user=[label substringWithRange:[m rangeAtIndex:1]];
            players[user.lowercaseString]=[NSString stringWithFormat:@"%@ (%@)",user,[label substringWithRange:[m rangeAtIndex:2]]];
        }
    }
    NSString* message=nil;
    auto now=NSProcessInfo.processInfo.systemUptime;
    BOOL searching=[status hasPrefix:@"finding"] || [status hasPrefix:@"searching"];
    if(searching){message=status;lastScore=0;}
    else if(players.count==2 && players[me]){
        lastScore=now;
        for(NSString* key in players)if(![key isEqualToString:me])
            message=[NSString stringWithFormat:@"You %@ | opponent %@ | %@",players[me],players[key],status?status:@"players visible"];
    }
    else if(status && lastScore>0 && now-lastScore<=20)message=status;
    if(message && ![previous isEqualToString:message]){
        if(status && !searching)capPostGame.store(capReviewSteps);
        previous=message;
        CAPUILog([@"[Match] Visible UI - " stringByAppendingString:message]);
    }
}
static void CAPPracticeObservers(){
    [NSTimer scheduledTimerWithTimeInterval:2 repeats:YES block:^(NSTimer*){CAPScanScoreboard();}];
    // Complete pending archive work during a granted transition. Never spin
    // after expiration or replace the host's existing background fetch capability.
    [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidEnterBackgroundNotification
        object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*){
        if(mode()!=EngineMode::BulletDB)return;
        UIApplication* app=UIApplication.sharedApplication;
        __block UIBackgroundTaskIdentifier task=UIBackgroundTaskInvalid;
        auto expired=std::make_shared<std::atomic<bool>>(false);
        void (^finish)(void)=^{
            expired->store(true);
            if(task!=UIBackgroundTaskInvalid){[app endBackgroundTask:task];task=UIBackgroundTaskInvalid;}
        };
        task=[app beginBackgroundTaskWithName:@"Finish human study checkpoint" expirationHandler:finish];
        if(task==UIBackgroundTaskInvalid)return;
        dispatch_async(CAPStudyQueue(),^{
            @autoreleasepool {
                auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
                int steps=0;
                while(!expired->load() && steps<32 && mode()==EngineMode::BulletDB &&
                      !capForeground.permits(capForeground.snapshot()) &&
                      !NSProcessInfo.processInfo.lowPowerModeEnabled &&
                      NSProcessInfo.processInfo.thermalState<NSProcessInfoThermalStateSerious &&
                      std::chrono::steady_clock::now()<until){
                    CAPStudyStep();++steps;
                    if(steps%4==0)CAPCheckpoint();
                }
                if(steps && !expired->load()){
                    CAPCheckpoint();
                    CAPUILog([NSString stringWithFormat:@"[Study] Saved after %d background steps.",steps]);
                }
                dispatch_async(dispatch_get_main_queue(),finish);
            }
        });
    }];
}
