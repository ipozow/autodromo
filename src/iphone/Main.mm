#import <UIKit/UIKit.h>
#import <CoreMotion/CoreMotion.h>
#import <AVFAudio/AVFAudio.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CAMetalDisplayLink.h>
#include "app/Drive.hpp"
#include "app/Pacing.hpp"
#include "render/Device.hpp"
#include <memory>

using namespace autodromo;
using phone::Action;

namespace {
phone::Page page(Panel panel) {
    switch(panel) {
        case Panel::manual:case Panel::driving:return phone::Page::drive;
        case Panel::garage: // Garage touches use GarageLayout, never the driving pad.
        case Panel::pause:return phone::Page::pause;
        case Panel::times:return phone::Page::times;
        case Panel::photo:case Panel::film: // Editors pause playback and must never enable pedals.
        case Panel::replay:return phone::Page::replay;
    }
}
Key button(Action a) {
    switch(a) {
        case Action::camera:return Key::camera;
        case Action::pause:return Key::pause;
        case Action::times:return Key::times;
        case Action::replay:return Key::replay;
        case Action::reset:return Key::reset;
        case Action::mute:return Key::mute;
        case Action::track:return Key::track;
        case Action::mode:return Key::mode;
        case Action::light:return Key::light;
        case Action::ghost:return Key::ghost;
        case Action::confirm:return Key::garage;
        case Action::practiceTurn:return Key::confirm;
        case Action::previous:return Key::up;
        case Action::next:return Key::down;
        case Action::play:return Key::handbrake;
        case Action::switchLap:return Key::track;
        case Action::gain:case Action::back:return Key::left;
        case Action::loss:case Action::forward:return Key::right;
        case Action::charts:return Key::details;
        case Action::inset:return Key::inset;
        default:return Key::count;
    }
}
std::uintptr_t identity(UITouch* touch) {
    return reinterpret_cast<std::uintptr_t>((__bridge void*)touch);
}
}

@interface RoadView : UIView
@end
@implementation RoadView
+ (Class)layerClass {return CAMetalLayer.class;}
@end

@interface RaceController : UIViewController<CAMetalDisplayLinkDelegate> {
    std::unique_ptr<Drive> drive;
    phone::Contacts contacts;
    std::uintptr_t menuTouch;
    phone::State touchState;
    phone::Wheel wheel;
    Pacing pacing;
    CAMetalDisplayLink* link;
    CMMotionManager* motion;
    UIImpactFeedbackGenerator* haptic;
    CFTimeInterval lastPulse;
    BOOL active,failed;
    bool touchingKerb,sliding;
}
- (void)activate;
- (void)deactivate;
@end

@implementation RaceController
- (BOOL)prefersStatusBarHidden {return YES;}
- (BOOL)prefersHomeIndicatorAutoHidden {return YES;}
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures {return UIRectEdgeBottom;}
- (void)loadView {
    self.view=[[RoadView alloc] initWithFrame:CGRectZero];
    self.view.multipleTouchEnabled=YES;
    self.view.backgroundColor=UIColor.blackColor;
}
- (void)clearTouches {
    menuTouch=0;
    if(drive) drive->release();
    contacts.clear();
    if(drive) {
        drive->key(Key::left,false);
        drive->key(Key::right,false);
    }
}
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    CGSize size=self.view.bounds.size;
    UIEdgeInsets safe=self.view.safeAreaInsets;
    if(size.width<=0 || size.height<=0) return;
    auto& screen=touchState.screen;
    if(screen.width!=size.width || screen.height!=size.height || screen.left!=safe.left || screen.right!=safe.right) {
        [self clearTouches];
        wheel.reset();
    }
    screen={float(size.width),float(size.height),float(safe.left),float(safe.top),float(safe.right),float(safe.bottom)};
    auto* layer=(CAMetalLayer*)self.view.layer;
    CGFloat scale=self.traitCollection.displayScale;
    layer.contentsScale=scale;
    layer.drawableSize=CGSizeMake(std::round(size.width*scale),std::round(size.height*scale));
    if(link) link.paused=NO;
}
- (void)fail:(NSString*)reason {
    failed=YES;
    [link invalidate];
    link=nil;
    [motion stopDeviceMotionUpdates];
    UIApplication.sharedApplication.idleTimerDisabled=NO;
    if(drive) drive->suspend();
    auto* alert=[UIAlertController alertControllerWithTitle:@"Autódromo" message:reason
        preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cerrar" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}
- (void)loadSession:(const Options&)settings {
    [self clearTouches];
    if(drive) {
        drive->finish();
        drive.reset();
    }
    auto* layer=(CAMetalLayer*)self.view.layer;
    drive=std::make_unique<Drive>((__bridge MTL::Device*)layer.device,settings);
    pacing=Pacing{};
    wheel.reset();
    touchingKerb=sliding=false;
}
- (void)activate {
    if(active || failed) return;
    active=YES;
    [self.view layoutIfNeeded];
    @try {
        try {
            AVAudioSession* audio=AVAudioSession.sharedInstance;
            [audio setCategory:AVAudioSessionCategoryAmbient error:nil];
            [audio setActive:YES error:nil];
            auto* layer=(CAMetalLayer*)self.view.layer;
            if(!drive) {
                id<MTLDevice> hardware=MTLCreateSystemDefaultDevice();
                if(!hardware || !queryDevice((__bridge MTL::Device*)hardware).ready()) {
                    [self fail:@"Se necesita un iPhone compatible con Metal 4."];
                    return;
                }
                layer.device=hardware;
                layer.pixelFormat=MTLPixelFormatBGRA8Unorm;
                layer.framebufferOnly=YES;
                layer.maximumDrawableCount=3;
                auto srgb=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
                layer.colorspace=srgb;
                CGColorSpaceRelease(srgb);
                Options config;
                config.resources=NSBundle.mainBundle.resourcePath.fileSystemRepresentation;
                NSURL* support=[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                            inDomains:NSUserDomainMask].firstObject;
                if(support) config.records=std::filesystem::path(support.fileSystemRepresentation)/"Records";
                config.samples=1;
                config.view.scale=phone::renderScale(touchState.quality,false);
                config.view.hints=config.view.performance=false;
                config.view.preferMSL=true;
                Garage::prepare(config);
                [self loadSession:config];
                motion=[CMMotionManager new];
                motion.deviceMotionUpdateInterval=.01;
                haptic=[UIImpactFeedbackGenerator feedbackGeneratorWithStyle:UIImpactFeedbackStyleRigid forView:self.view];
            } else drive->restoreAudio();
            wheel.reset();
            if(motion.deviceMotionAvailable) [motion startDeviceMotionUpdates];
            UIApplication.sharedApplication.idleTimerDisabled=YES;
            link=[[CAMetalDisplayLink alloc] initWithMetalLayer:layer];
            link.delegate=self;
            link.preferredFrameLatency=1;
            float target=touchState.limited?30.f:60.f;
            link.preferredFrameRateRange=CAFrameRateRangeMake(target,target,target);
            [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        } catch(const std::exception& e) {[self fail:[NSString stringWithUTF8String:e.what()]];}
    } @catch(NSException* e) {[self fail:e.reason];}
}
- (void)deactivate {
    if(!active) return;
    active=NO;
    [link invalidate];
    link=nil;
    [self clearTouches];
    [motion stopDeviceMotionUpdates];
    UIApplication.sharedApplication.idleTimerDisabled=NO;
    if(drive) {
        try { drive->deactivate(); }
        catch(const std::exception& e) {NSLog(@"Metal: %s",e.what());failed=YES;}
    }
    [AVAudioSession.sharedInstance setActive:NO error:nil];
}
- (void)press:(Action)a {
    if(!drive || a==Action::none) return;
    link.paused=NO;
    if(a==Action::center) {wheel.reset();return;}
    if(a==Action::stats) {touchState.stats=!touchState.stats;return;}
    if(a==Action::quality) {touchState.quality=(touchState.quality+1)%4;return;}
    auto old=drive->panel();
    if(a==Action::reset && old==Panel::pause) {
        drive->key(Key::pause,true);
        drive->key(Key::pause,false);
    }
    Key key=button(a);
    if(key==Key::count) return;
    drive->key(key,true);
    if(a!=Action::back && a!=Action::forward) drive->key(key,false);
    if(drive->panel()!=old) [self clearTouches];
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    if(!active || !drive || failed || drive->change()) return;
    auto& view=drive->view();
    if(!drive->broadcasting() && (drive->garage() || view.finished() || view.race.pending() || view.duel.dialog())) {
        if(menuTouch || !touchState.screen) return;
        UITouch* touch=touches.anyObject;
        auto p=[touch locationInView:self.view];
        menuTouch=identity(touch);
        drive->press(float(p.x)/touchState.screen.width,float(p.y)/touchState.screen.height);
        if(!drive->garage()) {
            [self clearTouches];
            wheel.reset();
        }
        link.paused=NO;
        return;
    }
    auto before=drive->panel();
    bool tv=drive->broadcasting();
    phone::Layout layout(touchState.screen,tv?phone::Page::broadcast:page(before),view.mobileControls());
    for(UITouch* touch in touches) {
        CGPoint p=[touch locationInView:self.view];
        auto id=identity(touch);
        auto action=contacts.begin(id,layout,float(p.x),float(p.y));
        if(action==Action::timeline) {
            menuTouch=id;
            drive->scrub((float(p.x)-layout.left)/layout.w);
            link.paused=NO;
        } else if(action==Action::times && before==Panel::pause &&
                  (view.trial.phase==TrialPhase::practice || view.race.active())) [self press:Action::replay];
        else [self press:action];
        if(before!=drive->panel() || tv!=drive->broadcasting()) break;
    }
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    for(UITouch* touch in touches) {
        CGPoint p=[touch locationInView:self.view];
        if(drive && drive->broadcasting() && identity(touch)==menuTouch) {
            phone::Layout layout(touchState.screen);
            drive->scrub((float(p.x)-layout.left)/layout.w);
            link.paused=NO;
            continue;
        }
        if(drive && drive->garage()) {
            if(identity(touch)==menuTouch && drive->rotating() && touchState.screen) {
                auto previous=[touch previousLocationInView:self.view];
                drive->rotate(float(p.x-previous.x)/touchState.screen.width);
                link.paused=NO;
            }
            continue;
        }
        contacts.move(identity(touch),float(p.x),float(p.y));
    }
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;
    for(UITouch* touch in touches) {
        if(identity(touch)==menuTouch) {
            if(drive) drive->release();
            menuTouch=0;
        }
        auto a=contacts.end(identity(touch));
        if(drive && (a==Action::back || a==Action::forward)) {
            drive->key(button(a),false);
            link.paused=NO;
        }
    }
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self touchesEnded:touches withEvent:event];
}
- (void)feedback:(double)now {
    if(drive->paused()) return;
    const auto& pose=drive->view().pose;
    bool kerb=false;
    for(const auto& tire:pose.wheels) kerb|=tire.surface==Surface::kerb;
    bool slip=pose.slip>.65f;
    if(pose.kmh()>8 && now-lastPulse>.15 &&
       (pose.impact>.18f || (kerb && !touchingKerb) || (slip && !sliding))) {
        [haptic impactOccurredWithIntensity:pose.impact>.18f?.9:(kerb?.52:.3)];
        lastPulse=now;
    }
    touchingKerb=kerb;
    sliding=slip;
}
- (void)metalDisplayLink:(CAMetalDisplayLink*)sender needsUpdate:(CAMetalDisplayLinkUpdate*)update {
    if(!active || sender!=link || !drive || !touchState.screen || !update.drawable ||
       touchState.screen.width<touchState.screen.height) return;
    @autoreleasepool {
        @try {
            try {
                double now=CACurrentMediaTime();
                if(auto next=drive->change()) {
                    Options settings=*next;
                    [self loadSession:settings];
                    return;
                }
                auto sample=motion.deviceMotion;
                auto g=sample.gravity;
                bool available=sample && wheel.update(g.x,g.y,sample.timestamp,now);
                auto& s=touchState;
                s.motion=available;
                s.manual=contacts.held(Action::steer);
                s.steer=s.manual?contacts.value(Action::steer):(available?wheel.value():0);
                auto pulse=contacts.poll();
                s.clutch=pulse.clutch;
                s.shift=pulse.shift;
                s.brake=contacts.value(Action::brake);
                s.throttle=contacts.value(Action::throttle);
                bool low=NSProcessInfo.processInfo.thermalState>=NSProcessInfoThermalStateSerious;
                if(s.limited!=low) {
                    s.limited=low;
                    float hz=low?30.f:60.f;
                    link.preferredFrameRateRange=CAFrameRateRangeMake(hz,hz,hz);
                }
                drive->touchState(s);
                Controls controls{s.throttle,s.brake,s.steer,contacts.held(Action::reverse),
                                  contacts.held(Action::handbrake)};
                controls.pit=pulse.pit;
                controls.shift=s.shift;
                controls.clutch=s.clutch;
                drive->frame((__bridge CA::MetalDrawable*)update.drawable,controls,
                             update.targetPresentationTimestamp,now,unsigned(link.preferredFrameLatency));
                [self feedback:now];
                auto next=pacing.after(drive->view());
                if(next!=unsigned(link.preferredFrameLatency)) link.preferredFrameLatency=next;
                if(drive->idle()) link.paused=YES;
            } catch(const std::exception& e) {[self fail:[NSString stringWithUTF8String:e.what()]];}
        } @catch(NSException* e) {[self fail:e.reason];}
    }
}
@end

@interface RaceScene : UIResponder<UIWindowSceneDelegate>
@property(nonatomic,strong) UIWindow* window;
@end
@implementation RaceScene
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    (void)session;
    (void)options;
    self.window=[[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
    self.window.rootViewController=[RaceController new];
    [self.window makeKeyAndVisible];
}
- (void)sceneDidBecomeActive:(UIScene*)scene {
    (void)scene;
    [(RaceController*)self.window.rootViewController activate];
}
- (void)sceneWillResignActive:(UIScene*)scene {
    (void)scene;
    [(RaceController*)self.window.rootViewController deactivate];
}
- (void)sceneDidDisconnect:(UIScene*)scene {
    [self sceneWillResignActive:scene];
    self.window=nil;
}
@end

@interface RaceApplication : UIResponder<UIApplicationDelegate>
@end
@implementation RaceApplication
@end

int main(int argc,char** argv) {
    @autoreleasepool {return UIApplicationMain(argc,argv,nil,NSStringFromClass(RaceApplication.class));}
}
