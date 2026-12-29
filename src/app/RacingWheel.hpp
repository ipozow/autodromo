#pragma once
#import <GameController/GameController.h>
#import <ForceFeedback/ForceFeedback.h>
#import <IOKit/hid/IOHIDLib.h>
#include "WheelFeedback.hpp"
#include "sim/SteeringWheel.hpp"
#include <cstdio>
#include <utility>

namespace autodromo {
// AppKit thread only. Acquire on explicit opt-in and relinquish on blur.
// The physical profile and the legacy ForceFeedback driver are independent.
// Never address a different joystick when a wheel has no force driver.
class RacingWheel {
    GCRacingWheel* wheel_{};
    FFDeviceObjectReference device_{};
    FFEffectObjectReference effect_{};
    FFCONSTANTFORCE force_{};
    FFEFFECT params_{};
    DWORD axis_{FFJOFS_X};
    LONG direction_{10000};
    SteeringFeel feel_;
    bool running_{};
    float gain_{},launchGain_{};
    double shiftTimestamp_{};
    bool attempted_{};
    NSString* preferenceKey() const {
        auto name=wheel_.vendorName;
        return [@"WheelProfile.v1." stringByAppendingString:name.length?name:@"Generic"];
    }
    void readProfile() {
        WheelProfile::Saved data;
        NSArray* values=[NSUserDefaults.standardUserDefaults arrayForKey:preferenceKey()];
        if(values.count!=data.size()) return;
        for(unsigned i=0;i<data.size();++i) {
            if(![values[i] isKindOfClass:NSNumber.class]) return;
            data[i]=[values[i] floatValue];
        }
        state.profile.load(data);
    }
    void saveProfile() {
        if(!state.dirty || !wheel_ || !state.profile.valid()) return;
        auto values=state.profile.pack();
        auto data=[NSMutableArray arrayWithCapacity:values.size()];
        for(float n:values) [data addObject:@(n)];
        [NSUserDefaults.standardUserDefaults setObject:data forKey:preferenceKey()];
        state.dirty=false;
    }

    void connectMotor() {
        if(GCRacingWheel.connectedRacingWheels.count!=1) return;
        io_iterator_t iter=IO_OBJECT_NULL;
        if(IOServiceGetMatchingServices(kIOMainPortDefault,IOServiceMatching("IOHIDDevice"),&iter)!=KERN_SUCCESS) return;
        while(auto service=IOIteratorNext(iter)) {
            auto hid=IOHIDDeviceCreate(kCFAllocatorDefault,service);
            bool matches=false;
            if(hid) {
                auto name=IOHIDDeviceGetProperty(hid,CFSTR(kIOHIDProductKey));
                bool same=name && CFGetTypeID(name)==CFStringGetTypeID() &&
                          [wheel_.vendorName caseInsensitiveCompare:(__bridge NSString*)name]==NSOrderedSame && wheel_.vendorName.length;
                matches=same && (IOHIDDeviceConformsTo(hid,kHIDPage_Simulation,kHIDUsage_Sim_AutomobileSimulationDevice) ||
                    IOHIDDeviceConformsTo(hid,kHIDPage_GenericDesktop,kHIDUsage_GD_Joystick) ||
                    IOHIDDeviceConformsTo(hid,kHIDPage_GenericDesktop,kHIDUsage_GD_GamePad));
                CFRelease(hid);
            }
            if(matches && FFIsForceFeedback(service)==FF_OK) FFCreateDevice(service,&device_);
            IOObjectRelease(service);
            if(device_) break;
        }
        IOObjectRelease(iter);
        FFCAPABILITIES caps{};
        if(!device_ || FFDeviceGetForceFeedbackCapabilities(device_,&caps)!=FF_OK ||
           !caps.numFfAxes || !(caps.supportedEffects&FFCAP_ET_CONSTANTFORCE)) return;
        axis_=caps.ffAxes[0];
        params_.dwSize=sizeof(params_);
        params_.dwFlags=FFEFF_CARTESIAN|FFEFF_OBJECTOFFSETS;
        params_.dwDuration=70000; // 70 ms, including loss of display callbacks
        params_.dwGain=FF_FFNOMINALMAX;
        params_.dwTriggerButton=FFEB_NOTRIGGER;
        params_.cAxes=1;
        params_.rgdwAxes=&axis_;
        params_.rglDirection=&direction_;
        params_.cbTypeSpecificParams=sizeof(force_);
        params_.lpvTypeSpecificParams=&force_;
        FFDeviceCreateEffect(device_,kFFEffectType_ConstantForce_ID,&params_,&effect_);
    }
public:
    SteeringWheel state;
    RacingWheel()=default;
    RacingWheel(const RacingWheel&)=delete;
    RacingWheel& operator=(const RacingWheel&)=delete;
    ~RacingWheel(){release();}
    void setup(bool enabled,float commandLineGain) {
        state.enabled=enabled;
        launchGain_=std::clamp(commandLineGain,0.f,.30f);
    }
    void acquire() {
        if(wheel_.acquired || !state.enabled) return;
        release();
        attempted_=true;
        for(GCRacingWheel* candidate in GCRacingWheel.connectedRacingWheels) {
            if(![candidate acquireDeviceWithError:nil]) continue;
            wheel_=candidate;
            state.feedback=std::exchange(launchGain_,0.f);
            auto name=wheel_.vendorName.UTF8String;
            state.product=name?name:"Volante";
            state.connected=true;
            auto input=wheel_.wheelInput;
            state.degrees=input.wheel.maximumDegreesOfRotation;
            shiftTimestamp_=input.shifter.sequentialInput.lastDeltaTimestamp;
            readProfile();
            std::fprintf(stderr,"Volante %s conectado\n",state.product.c_str());
            return;
        }
    }
    void stop() {
        if(effect_ && running_) FFEffectStop(effect_);
        running_=false;
        force_.lMagnitude=0;
        feel_.stop();
    }
    void disconnectMotor() {
        stop();
        gain_=0;
        state.motor=false;
        if(effect_) FFDeviceReleaseEffect(device_,effect_);
        if(device_) FFReleaseDevice(device_);
        device_=nullptr;
        effect_=nullptr;
    }
    void release() {
        disconnectMotor();
        saveProfile();
        state.unplug();
        attempted_=false;
        [wheel_ relinquishDevice];
        wheel_=nil;
    }
    Controls sample(Controls fallback,bool focused) {
        if(!state.enabled) launchGain_=0;
        if(!focused || !state.enabled) {
            if(wheel_ || attempted_) release();
            return fallback;
        }
        if(!attempted_) acquire();
        if(!wheel_.acquired) {
            if(state.connected) release();
            return fallback;
        }
        saveProfile();
        // Capture every axis from the same device event, including the
        // clutch and paddle when the driver changes gear quickly.
        auto input=[wheel_.wheelInput capture];
        if(!input || !input.wheel) {
            state.validSignal=false;
            stop();
            return fallback;
        }
        state.installed={input.acceleratorPedal!=nil,input.brakePedal!=nil,input.clutchPedal!=nil};
        state.pattern=input.shifter.patternInput!=nil;
        WheelReading raw;
        raw.steer=input.wheel.absoluteInput.value;
        raw.pedals={input.acceleratorPedal.pressedInput.value,input.brakePedal.pressedInput.value,
                    input.clutchPedal.pressedInput.value};
        raw.paddle=int(input.buttons[GCInputRightPaddle].pressedInput.pressed)-
                   int(input.buttons[GCInputLeftPaddle].pressedInput.pressed);
        if(auto sequential=input.shifter.sequentialInput) {
            double stamp=sequential.lastDeltaTimestamp;
            if(stamp>shiftTimestamp_) raw.paddle=(sequential.delta>0)-(sequential.delta<0);
            shiftTimestamp_=stamp;
        }
        if(state.pattern) raw.slot=int(input.shifter.patternInput.position);
        raw.handbrake=input.buttons[GCInputButtonA].pressedInput.pressed;
        raw.reverse=input.buttons[GCInputButtonB].pressedInput.pressed;
        raw.pit=input.buttons[GCInputButtonX].pressedInput.pressed;
        auto mapped=state.poll(raw,fallback);
        if(state.feedback!=gain_ && (state.validSignal || !state.feedback)) {
            if(!state.feedback) disconnectMotor();
            else {
                if(!gain_) connectMotor();
                gain_=std::clamp(state.feedback,0.f,.30f);
                state.motor=effect_!=nullptr;
            }
        }
        mapped.cycleTires=input.buttons[GCInputButtonY].pressedInput.pressed;
        return mapped;
    }
    void update(const Pose& car,double interval,bool live) {
        if(!effect_) return;
        if(!live || !wheel_.acquired || !state.validSignal || state.learning || car.tumble.active)
            return stop();
        float effort=feel_.sample(car,gain_,float(interval*.001));
        if(std::abs(effort)<.002f) return stop();
        force_.lMagnitude=LONG(std::lround(effort*FF_FFNOMINALMAX));
        if(FFEffectSetParameters(effect_,&params_,FFEP_TYPESPECIFICPARAMS|FFEP_START)!=FF_OK) {
            stop();
            FFDeviceReleaseEffect(device_,effect_);
            effect_=nullptr;
            state.motor=false;
        } else running_=true;
    }
};
}
