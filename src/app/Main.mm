#import <AppKit/AppKit.h>
#include "Gamepad.hpp"
#include "SessionCheck.hpp"
#include "Pacing.hpp"
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CAMetalDisplayLink.h>
#include "Drive.hpp"
#include "render/Device.hpp"
#include <optional>
#include <cstdio>

using namespace autodromo;
namespace {
std::optional<Key> keyFor(unsigned code) {
    switch(code) {
        case 13:case 126:return Key::up;
        case 1:case 125:return Key::down;
        case 0:case 123:return Key::left;
        case 2:case 124:return Key::right;
        case 7:return Key::reverse;
        case 49:return Key::handbrake;
        case 8:return Key::camera;
        case 9:return Key::lookBack;
        case 15:return Key::reset;
        case 35:case 53:return Key::pause;
        case 4:return Key::hud;
        case 17:return Key::details;
        case 46:return Key::mute;
        case 18:return Key::low;
        case 19:return Key::medium;
        case 20:return Key::high;
        case 21:return Key::efficient;
        case 5:return Key::ghost;
        case 34:return Key::inset;
        case 3:return Key::times;
        case 14:return Key::replay;
        case 48:return Key::track;
        case 37:return Key::mode;
        case 40:return Key::light;
        case 36:case 76:return Key::confirm;
        default:return std::nullopt;
    }
}
void menu() {
    NSMenu* bar=[[NSMenu alloc] init];
    auto appItem=[bar addItemWithTitle:@"Autódromo" action:nil keyEquivalent:@""];
    NSMenu* appMenu=[[NSMenu alloc] initWithTitle:@"Autódromo"];
    [appMenu addItemWithTitle:@"Ocultar Autódromo" action:@selector(hide:) keyEquivalent:@"h"];
    [appMenu addItemWithTitle:@"Salir de Autódromo" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu=appMenu;
    auto viewItem=[bar addItemWithTitle:@"Visualización" action:nil keyEquivalent:@""];
    NSMenu* viewMenu=[[NSMenu alloc] initWithTitle:@"Visualización"];
    auto full=[viewMenu addItemWithTitle:@"Pantalla completa" action:@selector(toggleFullScreen:) keyEquivalent:@"f"];
    full.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagControl;
    [viewMenu addItemWithTitle:@"Cerrar ventana" action:@selector(performClose:) keyEquivalent:@"w"];
    viewItem.submenu=viewMenu;
    NSApp.mainMenu=bar;
}
}

@interface CircuitWindow : NSWindow
@end
@implementation CircuitWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
@end

@interface CircuitView : NSView
@property(nonatomic,assign) Drive* drive;
@property(nonatomic,weak) CAMetalDisplayLink* displayLink;
@end
@implementation CircuitView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isOpaque { return YES; }
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }
- (void)keyDown:(NSEvent*)event {
    if(event.modifierFlags & NSEventModifierFlagCommand) { [super keyDown:event]; return; }
    if(auto k=keyFor(event.keyCode);k && self.drive) {
        if(!event.isARepeat) {
            self.drive->key(*k,true);
            self.displayLink.paused=NO;
        }
    } else [super keyDown:event];
}
- (void)keyUp:(NSEvent*)event {
    if(auto k=keyFor(event.keyCode);k && self.drive) self.drive->key(*k,false);
    else [super keyUp:event];
}
@end

// Exercise the same NSWindow -> first responder -> C++ mapping as a real key.
// Events stay inside this window, without global event posting or accessibility access.
static void smokeInput(NSWindow* window,unsigned frame,bool trial=false) {
    auto send=[&](unsigned short code,NSString* text,bool down) {
        auto event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp
              location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
              windowNumber:window.windowNumber context:nil characters:text charactersIgnoringModifiers:text
              isARepeat:NO keyCode:code];
        if(!event) throw std::runtime_error("AppKit no pudo construir el evento de prueba");
        [window sendEvent:event];
    };
    auto tap=[&](unsigned short code,NSString* text){ send(code,text,true); send(code,text,false); };
    if(trial) {
        switch(frame) {
            case 16:tap(3,@"f");break;
            case 17:case 18:tap(48,@"\t");break;
            case 19:tap(13,@"w");break;
            case 20:tap(1,@"s");break;
            case 21:case 106:case 117:tap(49,@" ");break;
            case 43:case 53:case 61:tap(5,@"g");break;
            case 70:case 84:tap(8,@"c");break;
            case 107:send(2,@"d",true);break;
            case 116:send(2,@"d",false);break;
            case 135:tap(3,@"f");break;
            case 136:case 162:tap(35,@"p");break;
            case 147:tap(14,@"e");break;
            case 149:tap(17,@"t");break;
        }
        return;
    }
    switch(frame) {
        case 0:send(13,@"w",true);break;
        case 12:send(9,@"v",true);break;
        case 23:send(9,@"v",false);break;
        case 34:tap(8,@"c");tap(17,@"t");break;
        case 47:send(124,@"\uF703",true);break;
        case 56:send(124,@"\uF703",false);break;
        case 68:tap(8,@"c");tap(18,@"1");break;
        case 83:send(13,@"w",false);break;
        case 84:tap(35,@"p");break;
        case 85:tap(19,@"2");break;
        case 102:tap(8,@"c");send(1,@"s",true);break;
        case 122:send(1,@"s",false);tap(15,@"r");tap(20,@"3");break;
        case 130:tap(8,@"c");send(7,@"x",true);break;
        case 149:send(7,@"x",false);break;
        case 160:tap(35,@"p");break; // resumed by the pause timer
    }
}

@interface RaceDelegate : NSObject<NSApplicationDelegate,NSWindowDelegate,CAMetalDisplayLinkDelegate> {
    Options settings;
    NSWindow* window;
    CircuitView* view;
    CAMetalLayer* metal;
    CAMetalDisplayLink* link;
    std::unique_ptr<Drive> drive;
    NS::SharedPtr<MTL::Device> device;
    BOOL ending;
    BOOL finishing;
    BOOL transitioning;
    unsigned checks,submitted,missing;
    GCController* controller;
    SessionCheck sessionCheck;
    Pacing pacing;
}
@property(nonatomic) int result;
- (instancetype)initWithOptions:(const Options&)options;
- (void)updateExtent;
- (void)startSession;
@end

@implementation RaceDelegate
- (void)bindController:(GCController*)next {
    if(next==controller) return;
    if(controller && drive) {
        drive->disconnect();
        if(!next) drive->suspend();
        link.paused=NO;
    }
    buttons(controller,nil);
    controller=next;
    if(!next) return;
    __weak RaceDelegate* weakSelf=self;
    __weak GCController* source=next;
    buttons(controller,^(Button button,bool down) {
        RaceDelegate* owner=weakSelf;
        if(!owner || owner->ending || !owner->drive || owner->controller!=source) return;
        if(!owner->window.keyWindow && !owner->settings.sessionSmoke) return;
        owner->drive->button(button,down);
        if(owner->settings.sessionSmoke) {
            if(down) ++owner->sessionCheck.presses;
            else ++owner->sessionCheck.releases;
        }
        owner->link.paused=NO;
    });
}
- (void)selectController {
    GCController* activePad=GCController.current;
    if(!activePad.extendedGamepad) {
        activePad=nil;
        for(GCController* candidate in GCController.controllers)
            if(candidate.extendedGamepad) {activePad=candidate;break;}
    }
    [self bindController:activePad];
}
- (void)controllerEvent:(NSNotification*)note {
    (void)note;
    dispatch_async(dispatch_get_main_queue(),^{
        if(!self->ending) [self selectController];
    });
}
- (void)startSession {
    if(drive) {
        view.drive=nullptr;
        drive->finish();
        drive.reset();
    }
    window.title=[NSString stringWithFormat:@"Autódromo  ·  %@  ·  %@",
                  settings.circuit==Circuit::panorama?@"Mount Panorama":@"Bahía Clara",
                  settings.timed?@"Contrarreloj":@"Práctica"];
    Options config=settings;
    if(settings.sessionSmoke) {
        // Only the first session uses a prerecorded approach. Subsequent
        // sessions exercise the same stationary grid as interactive driving.
        config.scripted=!submitted;
        config.lap=submitted?0:2;
        config.leadSeconds=submitted?0:118.5f;
        config.follow=!submitted;
    }
    drive=std::make_unique<Drive>(device.get(),config);
    view.drive=drive.get();
}
- (instancetype)initWithOptions:(const Options&)options {
    self=[super init];
    if(self) settings=options;
    return self;
}
- (void)stopWithCode:(int)code {
    if(ending) return;
    ending=YES;
    [NSNotificationCenter.defaultCenter removeObserver:self];
    buttons(controller,nil);
    controller=nil;
    [link invalidate];
    link=nil;
    view.drive=nullptr;
    if(drive) {
        try {
            if(!drive->finish() && code==0) code=3;
        } catch(const std::exception& e) {std::fprintf(stderr,"Cierre: %s\n",e.what());code=4;}
        drive.reset();
    }
    self.result=code;
    if(settings.panel) NSApp.presentationOptions=NSApplicationPresentationDefault;
    [window orderOut:nil];
    [NSApp stop:nil];
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
                            modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0]
                            atStart:NO];
}
- (void)applicationDidFinishLaunching:(NSNotification*)note {
    (void)note;
    try {
        device=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
        queryDevice(device.get()).print();
        menu();
        NSScreen* screen=NSScreen.mainScreen;
        if(!screen) throw std::runtime_error("Se necesita una pantalla para el modo interactivo");
        CGFloat scale=screen.backingScaleFactor;
        CGFloat w=settings.view.width/scale,h=settings.view.height/scale;
        if(settings.smoke) {w=880; h=550;}
        if(!settings.frames && !settings.explicitSize) {
            w=std::min<CGFloat>(screen.visibleFrame.size.width*.88,1344);
            h=std::min<CGFloat>(screen.visibleFrame.size.height*.86,w*.625);
        }
        NSRect bounds=NSMakeRect(0,0,w,h);
        auto style=NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable;
        if(settings.panel) {
            bounds=screen.frame;
            style=NSWindowStyleMaskBorderless;
            NSApp.presentationOptions=NSApplicationPresentationAutoHideDock|NSApplicationPresentationAutoHideMenuBar;
        }
        window=[[CircuitWindow alloc] initWithContentRect:bounds styleMask:style backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed=NO;
        window.contentMinSize=NSMakeSize(640,400);
        window.collectionBehavior=settings.panel?NSWindowCollectionBehaviorFullScreenNone:NSWindowCollectionBehaviorFullScreenPrimary;
        window.delegate=self;
        window.backgroundColor=NSColor.blackColor;
        view=[[CircuitView alloc] initWithFrame:NSMakeRect(0,0,bounds.size.width,bounds.size.height)];
        view.wantsLayer=YES;
        view.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
        window.contentView=view;
        metal=(CAMetalLayer*)view.layer;
        metal.device=(__bridge id<MTLDevice>)device.get();
        metal.pixelFormat=MTLPixelFormatBGRA8Unorm;
        metal.maximumDrawableCount=3;
        metal.displaySyncEnabled=YES;
        metal.framebufferOnly=YES;
        auto srgb=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        metal.colorspace=srgb;
        CGColorSpaceRelease(srgb);
        if(!settings.panel) [window center];
        [self startSession];
        [window makeKeyAndOrderFront:nil];
        [window makeFirstResponder:view];
        [NSApp activate];
        if(settings.fullscreen) {
            transitioning=YES;
            [window toggleFullScreen:nil];
        }
        [self updateExtent];
        link=[[CAMetalDisplayLink alloc] initWithMetalLayer:metal];
        link.delegate=self;
        view.displayLink=link;
        link.preferredFrameLatency=settings.latency>0?float(settings.latency):1.f;
        link.preferredFrameRateRange=CAFrameRateRangeMake(60,60,60);
        if(settings.frames) std::printf("CAMetalDisplayLink | preferred latency %.2f\n",link.preferredFrameLatency);
        [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        if(settings.sessionSmoke) {
            [self bindController:[GCController controllerWithExtendedGamepad]];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                if(!self->ending) {
                    std::fprintf(stderr,"Sesión detenida en la acción %u (%u pulsadas, %u liberadas)\n",
                                 self->sessionCheck.step,self->sessionCheck.presses,self->sessionCheck.releases);
                    [self stopWithCode:8];
                }
            });
        } else if(!settings.frames) {
            for(NSNotificationName name in @[GCControllerDidConnectNotification,GCControllerDidDisconnectNotification,
                                            GCControllerDidBecomeCurrentNotification,GCControllerDidStopBeingCurrentNotification])
                [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(controllerEvent:) name:name object:nil];
            [self selectController];
        }
        if(settings.frames) {
            NSTimeInterval limit=std::max(15.,double(settings.frames+settings.warmup)/24+7);
            [NSTimer scheduledTimerWithTimeInterval:limit repeats:NO block:^(NSTimer* timer){
                (void)timer;
                if(!self->ending) {
                    std::fprintf(stderr,"Se agotó el plazo de la prueba en ventana. Revise la visibilidad de la aplicación.\n");
                    [self stopWithCode:5];
                }
            }];
        }
    } catch(const std::exception& e) {
        std::fprintf(stderr,"Inicio: %s\n",e.what());
        if(!settings.frames) {
            NSAlert* alert=[[NSAlert alloc] init];
            alert.messageText=@"No se pudo iniciar Autódromo";
            alert.informativeText=[NSString stringWithUTF8String:e.what()];
            [alert runModal];
        }
        [self stopWithCode:2];
    }
}
- (void)windowDidEnterFullScreen:(NSNotification*)note {
    (void)note;
    [self updateExtent];
    transitioning=NO;
}
- (void)windowDidFailToEnterFullScreen:(NSWindow*)failed {
    (void)failed;
    transitioning=NO;
    if(settings.frames) [self stopWithCode:5];
}
- (void)updateExtent {
    if(!metal || !view) return;
    auto extent=[view convertSizeToBacking:view.bounds.size];
    extent.width=std::round(extent.width);
    extent.height=std::round(extent.height);
    if(extent.width<2 || extent.height<2) return;
    metal.contentsScale=window.backingScaleFactor;
    if(!CGSizeEqualToSize(extent,metal.drawableSize)) {
        metal.drawableSize=extent;
        link.paused=NO;
    }
}
- (void)windowDidResize:(NSNotification*)note {
    (void)note;
    [self updateExtent];
}
- (void)windowDidChangeBackingProperties:(NSNotification*)note {
    (void)note;
    [self updateExtent];
}
- (void)metalDisplayLink:(CAMetalDisplayLink*)sender needsUpdate:(CAMetalDisplayLinkUpdate*)update {
    (void)sender;
    if(ending || finishing || transitioning || !drive || window.miniaturized) return;
    @autoreleasepool {
        double callbackTime=CACurrentMediaTime();
        auto drawable=update.drawable;
        if(settings.frames && (checks++ % 600)==0) {
            std::printf("Window status | visible=%d active=%d key=%d occluded=%d asleep=%d screen=%.0fx%.0f scale=%.1f\n",
                int(window.visible),int(NSApp.active),int(window.keyWindow),int(!(window.occlusionState & NSWindowOcclusionStateVisible)),
                int(CGDisplayIsAsleep(CGMainDisplayID())),window.screen.frame.size.width,window.screen.frame.size.height,window.backingScaleFactor);
            std::fflush(stdout);
        }
        if(!drawable) {
            if(settings.frames && ++missing>48) {
                std::fprintf(stderr,"Sin drawable durante 49 actualizaciones tras %u envíos\n",submitted);
                [self stopWithCode:5];
            }
            return;
        }
        missing=0;
        ++submitted;
        try {
            auto* target=(__bridge CA::MetalDrawable*)drawable;
            bool finished;
            @try {
                if(settings.smoke || settings.trialSmoke) smokeInput(window,submitted-1,settings.trialSmoke);
                if(auto next=drive->change()) {
                    settings=*next;
                    [self startSession];
                }
                finished=drive->frame(target,settings.frames?Controls{}:axes(controller.extendedGamepad),
                                      update.targetPresentationTimestamp,callbackTime,unsigned(link.preferredFrameLatency));
                if(!settings.latency) {
                    unsigned next=pacing.after(drive->view());
                    if(next!=unsigned(link.preferredFrameLatency)) {
                        link.preferredFrameLatency=float(next);
                        if(settings.frames) {
                            std::printf("CAMetalDisplayLink | frame %u preferred latency %.2f\n",
                                        submitted,link.preferredFrameLatency);
                            std::fflush(stdout);
                        }
                    }
                }
            } @catch(NSException* issue) {
                std::fprintf(stderr,"Error de presentación: %s\n",issue.reason.UTF8String);
                [self stopWithCode:2];
                return;
            }
            if(settings.sessionSmoke) finished=sessionCheck.next(*drive,settings,controller.extendedGamepad);
            if(finished) {
                // Presentation notifications can trail the last submitted frame.
                finishing=YES;
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,200*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                    [self stopWithCode:0];
                });
            } else if(drive->idle() && (!settings.scripted || settings.trialSmoke || settings.sessionSmoke)) {
                // The paused scene is static. An input or a resize asks for a new image.
                link.paused=YES;
                if(settings.smoke) {
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,140*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                        if(!self->ending && self->drive && self->drive->paused()) smokeInput(self->window,160);
                    });
                } else if(settings.trialSmoke) {
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,40*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                        if(!self->ending && self->link) self->link.paused=NO;
                    });
                }
            }
        } catch(const std::exception& e) {
            std::fprintf(stderr,"Fotograma: %s\n",e.what());
            [self stopWithCode:2];
        }
    }
}
- (void)windowDidResignKey:(NSNotification*)note {
    (void)note;
    if(drive) drive->suspend();
}
- (void)windowWillClose:(NSNotification*)note {
    (void)note;
    [self stopWithCode:0];
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)app {
    (void)app;
    [self stopWithCode:0];
    return NSTerminateCancel;
}
@end

int autodromo::interactive(const Options& opts) {
    NSApplication* app=[NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    auto delegate=[[RaceDelegate alloc] initWithOptions:opts];
    app.delegate=delegate;
    [app run];
    return delegate.result;
}

int main(int argc,char** argv) {
    @autoreleasepool {
        try {
            auto opts=arguments(argc,argv);
            if(opts.help){usage();return 0;}
            opts.resources=NSBundle.mainBundle.resourcePath.fileSystemRepresentation;
            if(!opts.offscreen && !opts.frames && !opts.sessionSmoke) {
                NSURL* support=[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                      inDomains:NSUserDomainMask].firstObject;
                if(support) opts.records=std::filesystem::path(support.fileSystemRepresentation)/"Autodromo"/"Records";
            }
            return opts.offscreen?offscreen(opts):interactive(opts);
        } catch(const std::exception& e) {
            std::fprintf(stderr,"Autódromo: %s\n",e.what());
            return 1;
        }
    }
}
