#import <AppKit/AppKit.h>
#include "Gamepad.hpp"
#include "RacingWheel.hpp"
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
KeySource keySource(unsigned code) {
    return code>=123 && code<=126?KeySource::arrows:KeySource::standard;
}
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
        case 33:return Key::downshift;
        case 30:return Key::upshift;
        case 12:return Key::clutch;
        case 6:return Key::pit;
        case 16:return Key::career;
        case 29:return Key::adaptive;
        case 18:return Key::low;
        case 19:return Key::medium;
        case 20:return Key::high;
        case 21:return Key::efficient;
        case 5:return Key::ghost;
        case 11:return Key::garage;
        case 32:return Key::drivers;
        case 45:return Key::add;
        case 51:case 117:return Key::erase;
        case 34:return Key::inset;
        case 3:return Key::times;
        case 14:return Key::replay;
        case 48:return Key::track;
        case 37:return Key::mode;
        case 40:return Key::light;
        case 31:return Key::settings;
        case 38:return Key::inspect;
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
    auto editItem=[bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
    NSMenu* editMenu=[[NSMenu alloc] initWithTitle:@"Edición"];
    [editMenu addItemWithTitle:@"Pegar" action:@selector(paste:) keyEquivalent:@"v"];
    editItem.submenu=editMenu;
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
- (void)sendEvent:(NSEvent*)event {
    // A different responder can have focus by the time the driver lets go.
    if(event.type==NSEventTypeKeyUp && self.firstResponder!=self.contentView) {
        auto key=keyFor(event.keyCode);
        if(key && drivingKey(*key,keySource(event.keyCode))!=DriveKey::count) {
            [self.contentView keyUp:event];
            return;
        }
    }
    [super sendEvent:event];
}
@end

@interface CircuitView : NSView
@property(nonatomic,assign) Drive* drive;
@property(nonatomic,weak) CAMetalDisplayLink* displayLink;
@end
@implementation CircuitView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { (void)event;return self.drive && self.drive->garage(); }
- (BOOL)isOpaque { return YES; }
- (CALayer*)makeBackingLayer { return [CAMetalLayer layer]; }
- (NSPoint)gamePoint:(NSEvent*)event {
    auto location=[self convertPoint:event.locationInWindow fromView:nil];
    return NSMakePoint(location.x/std::max(1.,self.bounds.size.width),1.-location.y/std::max(1.,self.bounds.size.height));
}
- (void)mouseDown:(NSEvent*)event {
    if(!self.drive || (!self.drive->paused() && !self.drive->view().duel.dialog())) return;
    auto p=[self gamePoint:event];
    self.drive->press(float(p.x),float(p.y));
    self.displayLink.paused=NO;
}
- (void)mouseMoved:(NSEvent*)event {
    if(!self.drive || !self.drive->garage()) return;
    auto p=[self gamePoint:event];
    if(self.drive->hover(float(p.x),float(p.y))) self.displayLink.paused=NO;
}
- (void)mouseDragged:(NSEvent*)event {
    if(!self.drive || !self.drive->rotating()) return;
    self.drive->rotate(float(event.deltaX/std::max(1.,self.bounds.size.width)));
    self.displayLink.paused=NO;
}
- (void)mouseUp:(NSEvent*)event {
    (void)event;
    if(self.drive) self.drive->release();
}
- (void)paste:(id)sender {
    (void)sender;
    auto* game=self.drive;
    if(!game || !game->garage() || !game->garage()->editing()) return;
    NSString* value=[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    if(!value) return;
    auto text=[value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSString* raw=text.precomposedStringWithCanonicalMapping;
    if(raw.length && raw.UTF8String) {
        game->type(std::string_view(raw.UTF8String,[raw lengthOfBytesUsingEncoding:NSUTF8StringEncoding]));
        self.displayLink.paused=NO;
    }
}
- (void)keyDown:(NSEvent*)event {
    if(event.modifierFlags & NSEventModifierFlagCommand) { [super keyDown:event]; return; }
    auto* game=self.drive;
    if(game && game->garage() && game->garage()->editing()) {
        unsigned code=event.keyCode;
        if(code==51 || code==117) {
            game->key(Key::erase,true);
            game->key(Key::erase,false);
            self.displayLink.paused=NO;
            return;
        }
        if(code!=36 && code!=76 && code!=53 && code<123) {
            NSString* raw=event.characters.precomposedStringWithCanonicalMapping;
            if(raw.length) game->type(raw.UTF8String);
            self.displayLink.paused=NO;
            return;
        }
    }
    if(auto k=keyFor(event.keyCode);k && self.drive) {
        if(!event.isARepeat) {
            self.drive->key(*k,true,keySource(event.keyCode));
            self.displayLink.paused=NO;
        }
    } else [super keyDown:event];
}
- (void)keyUp:(NSEvent*)event {
    if(auto k=keyFor(event.keyCode);k && self.drive) self.drive->key(*k,false,keySource(event.keyCode));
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
        case 6:tap(123,@"\uF702");break; // both edges before the same display callback
        case 12:send(9,@"v",true);break;
        case 23:send(9,@"v",false);break;
        case 34:tap(8,@"c");tap(17,@"t");break;
        case 47:send(124,@"\uF703",true);break;
        case 55:send(123,@"\uF702",true);break; // keep right down when changing direction
        case 65:send(124,@"\uF703",false);break;
        case 66:
            [window makeFirstResponder:nil];
            send(123,@"\uF702",false);
            [window makeFirstResponder:window.contentView];
            break;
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

// Optional window test. Events never leave this app and the driver store
// belongs to a disposable test directory. Each transition draws one frame.
static bool garageSmoke(NSWindow* window,NSView* view,const Drive& game,unsigned frame,bool noPresent) {
    using A=GarageAction;
    using P=GaragePage;
    auto check=[&](bool ok) {
        if(!ok) throw std::runtime_error("Fallo en la ventana del garaje, paso "+std::to_string(frame));
    };
    auto* m=game.garage();
    // AppKit discards events addressed to a hidden window. In a private
    // check exercise the same view handlers, without testing focus routing.
    auto send=[&](NSEvent* event) {
        check(event!=nil);
        if(!noPresent) {[window sendEvent:event];return;}
        switch(event.type) {
            case NSEventTypeKeyDown: [view keyDown:event];break;
            case NSEventTypeKeyUp: [view keyUp:event];break;
            case NSEventTypeLeftMouseDown: [view mouseDown:event];break;
            case NSEventTypeLeftMouseUp: [view mouseUp:event];break;
            default:check(false);
        }
    };
    auto tap=[&](unsigned short code,NSString* name) {
        for(auto type:{NSEventTypeKeyDown,NSEventTypeKeyUp}) {
            auto event=[NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
                context:nil characters:name charactersIgnoringModifiers:name isARepeat:NO keyCode:code];
            send(event);
        }
    };
    auto click=[&](A action,unsigned index=0) {
        check(m);
        auto& req=game.view();
        GarageLayout layout(*m,req.width,req.height);
        auto box=layout.box(action,index);
        check(box.h>0 && box.w>0);
        auto size=view.bounds.size;
        NSPoint p{size.width*(box.x+box.w*.5f)*layout.scale/req.width,
                  size.height*(1.f-(box.y+box.h*.5f)*layout.scale/req.height)};
        auto position=[view convertPoint:p toView:nil];
        for(auto type:{NSEventTypeLeftMouseDown,NSEventTypeLeftMouseUp}) {
            auto event=[NSEvent mouseEventWithType:type location:position modifierFlags:0
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
                context:nil eventNumber:NSInteger(frame) clickCount:1 pressure:1];
            send(event);
        }
    };
    switch(frame) {
        case 1: check(m && m->driver.id==1 && m->storage);click(A::drivers);break;
        case 2: check(m && m->page==P::drivers);tap(45,@"n");break;
        case 3: check(m && m->editing());tap(34,@"I");tap(45,@"n");tap(14,@"é");tap(1,@"s");break;
        case 4: check(m && m->input=="Inés");tap(36,@"\r");break;
        case 5: check(m && m->driver.id==2);click(A::nextCar);break;
        case 6: check(m && m->driver.car==Car::filo);click(A::start);break;
        case 7: check(!m && !game.paused() && game.view().car==Car::filo);tap(11,@"b");break;
        case 8: check(m && m->canResume && m->driver.name=="Inés");tap(3,@"f");break;
        case 9: check(m && m->page==P::history && !m->history.total);click(A::home);break;
        case 10: click(A::track);break;
        case 11: check(m && m->page==P::routes);click(A::route,2);break;
        case 12: check(m && m->driver.circuit==Circuit::spa);click(A::mode);break;
        case 13: check(m && m->page==P::format);click(A::rule,1);break;
        case 14: check(m && m->session.racing());click(A::lapCount);break;
        case 15: check(m && m->session.laps==5);click(A::difficulty);break;
        case 16: check(m && m->session.level==2);click(A::lineup);break;
        case 17: check(m && m->session.mixed);click(A::done);break;
        case 18: check(m && m->page==P::cars);click(A::nextCar);break;
        case 19: check(m && m->driver.car==Car::arco);tap(31,@"o");break;
        case 20: check(m && m->page==P::settings);click(A::weather,2);break;
        case 21: check(m && m->session.weather==Weather::storm);click(A::aid,0);break;
        case 22: check(m && m->session.aids.mask()==1);click(A::aid,1);break;
        case 23: check(m && m->session.aids.mask()==3);click(A::aid,2);break;
        case 24: check(m && m->session.aids.mask()==7);click(A::aid,3);break;
        case 25: check(m && m->session.aids.mask()==15);click(A::done);break;
        case 26: check(m && m->page==P::cars);click(A::start);break;
        case 27: {
            const auto& v=game.view();
            check(!m && v.selected==Circuit::spa && v.race.active() && v.race.mixed &&
                  v.race.laps==5 && v.session.level==2 && v.car==Car::arco &&
                  v.session.weather==Weather::storm && v.session.aids.mask()==15);
            tap(35,@"p");break;
        }
        case 28: check(game.panel()==Panel::pause);tap(38,@"j");break;
        case 29: check(game.view().inspecting);tap(38,@"j");break;
        case 30: check(!game.view().inspecting && game.paused());tap(11,@"b");break;
        case 31: check(m && m->driver.id==2 && m->driver.car==Car::arco);tap(38,@"j");break;
        case 32: check(m && m->page==P::awards && !m->awards.total);click(A::drivers);break;
        case 33: check(m && m->profiles.size()==2);click(A::driver);break;
        case 34:
            check(m && !m->canResume && m->driver.id==1 && m->driver.car==Car::bruma &&
                  m->session.weather==Weather::dry && !m->session.aids.mask() && m->page==P::awards);
            click(A::drivers);break;
        case 35: click(A::driver,1);break;
        case 36:
            check(m && m->canResume && m->driver.id==2 && m->driver.car==Car::arco &&
                  m->session.weather==Weather::storm && m->session.aids.mask()==15);
            click(A::done);break;
        // Stage an edit for the next race. Resuming must restore the running event.
        case 37: click(A::settings);break;
        case 38: click(A::weather,0);break;
        case 39: click(A::aid,2);break;
        case 40: check(m && m->session.weather==Weather::dry && m->session.aids.mask()==11);click(A::done);break;
        case 41: click(A::handbook);break;
        case 42: check(m && m->guide==HubTab::school);click(A::chapter,unsigned(HubTab::workshop));break;
        case 43: check(m && m->guide==HubTab::workshop);click(A::visit);break;
        case 44: check(m && !m->guide && m->page==P::hub && m->hub.tab==HubTab::workshop);
                 tap(4,@"h");break;
        case 45: check(m && m->guide==HubTab::workshop);click(A::back);break;
        case 46: check(m && m->page==P::hub && !m->guide);click(A::home);break;
        case 47: check(m && m->canResume);click(A::resume);break;
        case 48:
            check(!m && !game.paused() && game.view().race.active() && game.view().car==Car::arco &&
                  game.view().session.weather==Weather::storm && game.view().session.aids.mask()==15);
            std::puts("AppKit | garage / UTF-8 / drivers / history / Spa / Arco E / storm / aids / inspection / awards / handbook / resume | PASS");
            return true;
    }
    return false;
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
    GCKeyboard* keyboard;
    dispatch_queue_t keyQueue;
    SessionCheck sessionCheck;
    Pacing pacing;
    RacingWheel wheel;
}
@property(nonatomic) int result;
- (instancetype)initWithOptions:(const Options&)options;
- (void)updateExtent;
- (void)startSession;
- (void)drawFrame:(CA::MetalDrawable*)target expected:(double)expected callback:(double)callbackTime;
@end

@implementation RaceDelegate
- (void)bindKeyboard {
    if(settings.frames || settings.sessionSmoke || settings.garageSmoke || ending || !drive) return;
    auto* next=window.keyWindow?GCKeyboard.coalescedKeyboard:nil;
    if(next!=keyboard) {
        keyboardReleases(keyboard,{});
        if(keyboard) {
            if(auto state=drive->keyboard().lock()) state->clear();
        }
        keyboard=next;
    }
    if(!keyboard) return;
    if(!keyQueue) keyQueue=dispatch_queue_create("Autodromo.keyboard",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL,QOS_CLASS_USER_INTERACTIVE,0));
    keyboard.handlerQueue=keyQueue;
    keyboardReleases(keyboard,drive->keyboard());
}
- (void)keyboardEvent:(NSNotification*)note {
    (void)note;
    dispatch_async(dispatch_get_main_queue(),^{[self bindKeyboard];});
}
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
    window.title=settings.profiles?@"Autódromo":[NSString stringWithFormat:@"Autódromo  ·  %@  ·  %@",
                  @(circuitInfo(settings.circuit).title),@(settings.session.title())];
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
    // Renderer sample IDs restart at one on a track change. Never wait
    // for the new session to reach the previous race's last frame ID.
    pacing={};
    if(link && !settings.latency) link.preferredFrameLatency=float(defaultLatency(drive->view()));
    view.drive=drive.get();
    [self bindKeyboard];
}
- (instancetype)initWithOptions:(const Options&)options {
    self=[super init];
    if(self) {
        settings=options;
        if(!options.frames && !options.sessionSmoke && !options.garageSmoke) {
            wheel.setup(settings.wheel,settings.feedback);
            settings.rig=&wheel.state;
        }
    }
    return self;
}
- (void)stopWithCode:(int)code {
    if(ending) return;
    if((settings.sessionSmoke || settings.garageSmoke) && !finishing && !code) code=8;
    ending=YES;
    wheel.release();
    [NSNotificationCenter.defaultCenter removeObserver:self];
    keyboardReleases(keyboard,{});
    keyboard=nil;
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
        if(settings.rig) {
            auto center=NSNotificationCenter.defaultCenter;
            [center addObserver:self selector:@selector(wheelEvent:) name:GCRacingWheelDidConnectNotification object:nil];
            [center addObserver:self selector:@selector(wheelEvent:) name:GCRacingWheelDidDisconnectNotification object:nil];
        }
        NSScreen* screen=NSScreen.mainScreen;
        if(!screen) throw std::runtime_error("Se necesita una pantalla para el modo interactivo");
        settings.view.targetHz=displayTarget(unsigned(screen.maximumFramesPerSecond));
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
        window.acceptsMouseMovedEvents=settings.profiles;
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
        if(!settings.noPresent) [window makeKeyAndOrderFront:nil];
        [window makeFirstResponder:view];
        if(!settings.noPresent) [NSApp activate];
        if(settings.fullscreen) {
            transitioning=YES;
            [window toggleFullScreen:nil];
        }
        [self updateExtent];
        if(settings.noPresent) {
            // AppKit still dispatches events through this window. A timer drives
            // private Metal targets when there is no on-screen drawable.
            std::puts("Private event check | no display, audio device or presentation timing");
            [NSTimer scheduledTimerWithTimeInterval:1./60. repeats:YES block:^(NSTimer* timer) {
                if(self->ending || self->finishing) {[timer invalidate];return;}
                [self drawFrame:nullptr expected:0 callback:0];
            }];
        } else {
            link=[[CAMetalDisplayLink alloc] initWithMetalLayer:metal];
            link.delegate=self;
            view.displayLink=link;
            link.preferredFrameLatency=settings.latency>0?float(settings.latency):float(defaultLatency(settings.view));
            float targetHz=float(settings.view.targetHz);
            link.preferredFrameRateRange=CAFrameRateRangeMake(60,targetHz,targetHz);
            if(settings.frames) std::printf("Display | native %ld Hz | target %.0f Hz\n",long(screen.maximumFramesPerSecond),targetHz);
            if(settings.frames) std::printf("CAMetalDisplayLink | preferred latency %.2f\n",link.preferredFrameLatency);
            [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        }
        if(settings.garageSmoke) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                if(!self->ending) {
                    std::fprintf(stderr,"Prueba de garaje detenida en el fotograma %u. Pantalla en reposo: %d\n",
                                 self->submitted,int(CGDisplayIsAsleep(CGMainDisplayID())));
                    [self stopWithCode:8];
                }
            });
        } else if(settings.sessionSmoke) {
            [self bindController:[GCController controllerWithExtendedGamepad]];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                if(!self->ending) {
                    std::fprintf(stderr,"Sesión detenida en la acción %u (%u pulsadas, %u liberadas)\n",
                                 self->sessionCheck.step,self->sessionCheck.presses,self->sessionCheck.releases);
                    [self stopWithCode:8];
                }
            });
        } else if(!settings.frames) {
            for(NSNotificationName name in @[GCKeyboardDidConnectNotification,GCKeyboardDidDisconnectNotification])
                [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(keyboardEvent:) name:name object:nil];
            [self bindKeyboard];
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
        if(!settings.frames && !settings.garageSmoke && !settings.sessionSmoke) {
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
- (void)windowDidChangeScreen:(NSNotification*)note {
    (void)note;
    if(!window.screen || ending) return;
    unsigned hz=displayTarget(unsigned(window.screen.maximumFramesPerSecond));
    if(hz!=settings.view.targetHz) {
        settings.view.targetHz=hz;
        if(drive) drive->setDisplayTarget(hz);
        if(link) {
            link.preferredFrameRateRange=CAFrameRateRangeMake(60,float(hz),float(hz));
            if(!settings.latency) link.preferredFrameLatency=float(defaultLatency(drive?drive->view():settings.view));
            link.paused=NO;
        }
    }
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
        [self drawFrame:(__bridge CA::MetalDrawable*)drawable
               expected:update.targetPresentationTimestamp callback:callbackTime];
    }
}
- (void)drawFrame:(CA::MetalDrawable*)target expected:(double)expected callback:(double)callbackTime {
    @autoreleasepool {
        ++submitted;
        try {
            bool finished;
            @try {
                if(settings.smoke || settings.trialSmoke) smokeInput(window,submitted-1,settings.trialSmoke);
                if(auto next=drive->change()) {
                    settings=*next;
                    [self startSession];
                }
                Controls pedals=settings.frames?Controls{}:axes(controller.extendedGamepad);
                if(settings.rig) pedals=wheel.sample(pedals,window.keyWindow);
                finished=drive->frame(target,pedals,expected,callbackTime,link?unsigned(link.preferredFrameLatency):0);
                if(settings.rig) {
                    const auto& state=drive->view();
                    wheel.update(state.pose,state.intervalMs,window.keyWindow && drive->steeringLive());
                }
                if(link && !settings.latency) {
                    unsigned next=pacing.after(drive->view(),&drive->latest());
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
            if(settings.garageSmoke) finished=garageSmoke(window,view,*drive,submitted,settings.noPresent);
            if(settings.sessionSmoke) finished=sessionCheck.next(*drive,settings,controller.extendedGamepad);
            if(finished) {
                // Presentation notifications can trail the last submitted frame.
                finishing=YES;
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,200*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                    [self stopWithCode:0];
                });
            } else if(link && !settings.garageSmoke && drive->idle() && (!settings.scripted || settings.trialSmoke || settings.sessionSmoke)) {
                // Poll delayed results and movie exports at low frequency
                // while the scene is still.
                link.paused=YES;
                if(drive->needsRefresh()) {
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,160*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                        if(!self->ending && self->link && self->drive
                           && self->drive->needsRefresh()) self->link.paused=NO;
                    });
                } else if(settings.smoke) {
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
- (void)wheelEvent:(NSNotification*)note {
    bool removed=[note.name isEqualToString:GCRacingWheelDidDisconnectNotification];
    dispatch_async(dispatch_get_main_queue(),^{
        if(self->ending || !self->window.keyWindow || !self->wheel.state.enabled) return;
        self->wheel.release();
        if(removed && self->drive) {
            self->drive->suspend();
            self->link.paused=NO;
        }
        self->wheel.acquire();
        self->link.paused=NO;
    });
}
- (void)windowDidBecomeKey:(NSNotification*)note {
    if(settings.rig && !ending) wheel.acquire();
    (void)note;
    [self bindKeyboard];
}
- (void)windowDidResignKey:(NSNotification*)note {
    wheel.release();
    (void)note;
    [self bindKeyboard];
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
    [app setActivationPolicy:opts.noPresent?NSApplicationActivationPolicyAccessory:NSApplicationActivationPolicyRegular];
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
            if(opts.garageSmoke) {
                auto path=std::filesystem::temp_directory_path()/NSUUID.UUID.UUIDString.UTF8String;
                if(!std::filesystem::create_directory(path)) throw std::runtime_error("Falta la carpeta de prueba");
                struct Temporary {
                    std::filesystem::path path;
                    ~Temporary() {
                        std::error_code ignored;
                        std::filesystem::remove_all(path,ignored);
                    }
                } temp{path};
                opts.records=path;
                Garage::prepare(opts);
                return interactive(opts);
            }
            if(!opts.offscreen && !opts.frames && !opts.sessionSmoke) {
                NSURL* support=[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                      inDomains:NSUserDomainMask].firstObject;
                if(support) opts.records=std::filesystem::path(support.fileSystemRepresentation)/"Autodromo"/"Records";
                NSURL* photos=[NSFileManager.defaultManager URLsForDirectory:NSPicturesDirectory
                                      inDomains:NSUserDomainMask].firstObject;
                if(photos) opts.photos=std::filesystem::path(photos.fileSystemRepresentation)/"Autodromo";
                NSURL* movies=[NSFileManager.defaultManager URLsForDirectory:NSMoviesDirectory
                                      inDomains:NSUserDomainMask].firstObject;
                if(movies) opts.movies=std::filesystem::path(movies.fileSystemRepresentation)/"Autodromo";
                Garage::prepare(opts);
            }
            return opts.offscreen?offscreen(opts):interactive(opts);
        } catch(const std::exception& e) {
            std::fprintf(stderr,"Autódromo: %s\n",e.what());
            return 1;
        }
    }
}
