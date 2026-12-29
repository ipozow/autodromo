#pragma once
#include "Vehicle.hpp"
#include <array>
#include <string>

namespace autodromo {
// State shared with the garage on the UI thread. The 240 Hz worker only
// sees the resulting normalized Controls. Motor strength is never persisted.
struct WheelReading {
    float steer{};
    std::array<float,3> pedals{};
    int paddle{},slot{Controls::noPattern};
    bool handbrake{},reverse{},pit{};
    bool valid() const {
        if(!(steer>=-1 && steer<=1)) return false;
        for(float p:pedals) if(!(p>=0 && p<=1)) return false;
        return true;
    }
};
struct WheelRange {
    float released{},pressed{1};
    bool valid() const {return released>=0 && released<=.24f && pressed<=1 && pressed-released>=.32f;}
    float map(float p) const {
        return saturate(((p-released)/(pressed-released)-.018f)/.964f);
    }
};
struct WheelProfile {
    float left{-1},center{},right{1};
    std::array<WheelRange,3> limits{};
    unsigned deadZone{1},travel{100},brakeResponse{100};
    bool pattern{};
    bool valid() const {
        for(auto axis:limits) if(!axis.valid()) return false;
        return left>=-1 && right<=1 && std::abs(center)<=.24f &&
            center-left>=.32f && right-center>=.32f &&
            deadZone<=12 && travel>=55 && travel<=100 &&
            brakeResponse>=70 && brakeResponse<=160;
    }
    // Stable, explicitly versioned preference representation. Always validate
    // values before committing a profile loaded from a previous run.
    using Saved=std::array<float,14>;
    Saved pack() const {
        return {1,left,center,right,limits[0].released,limits[0].pressed,limits[1].released,limits[1].pressed,
                limits[2].released,limits[2].pressed,float(deadZone),float(travel),float(brakeResponse),float(pattern)};
    }
    bool load(const Saved& values) {
        if(values[0]!=1 || !(values[13]==0 || values[13]==1)) return false;
        for(unsigned i=10;i<13;++i) {
            float n=values[i];
            if(!(n>=0 && n<=160 && n==std::floor(n))) return false;
        }
        WheelProfile trial;
        trial.left=values[1];trial.center=values[2];trial.right=values[3];
        for(unsigned i=0;i<3;++i) trial.limits[i]={values[4+2*i],values[5+2*i]};
        trial.deadZone=unsigned(values[10]);trial.travel=unsigned(values[11]);
        trial.brakeResponse=unsigned(values[12]);trial.pattern=bool(values[13]);
        if(!trial.valid()) return false;
        *this=trial;
        return true;
    }
    Controls apply(const WheelReading& raw) const {
        if(!valid() || !raw.valid()) return {};
        float range=raw.steer>=center?right-center:center-left;
        float dz=deadZone*.01f;
        float turn=saturate((std::abs(raw.steer-center)/range-dz)/(.01f*travel-dz));
        Controls out;
        out.rack=true;
        out.steer=std::copysign(turn,raw.steer-center);
        out.throttle=limits[0].map(raw.pedals[0]);
        out.brake=std::pow(limits[1].map(raw.pedals[1]),brakeResponse*.01f);
        out.clutch=limits[2].map(raw.pedals[2]);
        out.slot=pattern?raw.slot:Controls::noPattern;
        out.shift=std::clamp(raw.paddle,-1,1);
        out.handbrake=raw.handbrake;
        out.reverse=raw.reverse;
        out.pit=raw.pit;
        return out;
    }
};
struct SteeringWheel {
    enum Row : unsigned {connect,calibrate,lock,deadZone,brakeCurve,gearbox,returnForce,restore,rowCount};
    bool enabled{},connected{},motor{},pattern{},learning{},dirty{},validSignal{};
    float feedback{},degrees{};
    std::array<bool,3> installed{};
    WheelReading raw{};
    WheelProfile profile{},learned{};
    Controls output{};
    std::string product;
    const char* note{};
    void unplug() {
        auto remember=enabled;
        *this={};
        enabled=remember;
    }
    Controls poll(WheelReading reading,Controls fallback={}) {
        validSignal=connected && reading.valid();
        if(!validSignal) {
            raw={};output={};
            return fallback;
        }
        raw=reading;
        if(learning) {
            learned.left=std::min(learned.left,raw.steer);
            learned.right=std::max(learned.right,raw.steer);
            for(unsigned i=0;i<3;++i) if(installed[i])
                learned.limits[i].pressed=std::max(learned.limits[i].pressed,raw.pedals[i]);
        }
        output=profile.apply(raw);
        // Support a bare rim paired with pedals on another controller.
        if(!installed[0]) output.throttle=fallback.throttle;
        if(!installed[1]) output.brake=fallback.brake;
        if(!installed[2]) output.clutch=fallback.clutch;
        return output;
    }
    void cancel() {learning=false;note=nullptr;}
    void adjust(unsigned row,int step) {
        if(row>=rowCount || !step) return;
        note=nullptr;
        if(row==connect) {
            enabled=!enabled;
            feedback=0;
            learning=false;
            return;
        }
        if(row==returnForce) {
            if(step>0 && (!enabled || !connected || !validSignal || learning)) {
                note=learning?"Confirma los recorridos antes de activar el retorno.":"Conecta el volante y comprueba la señal.";
                return;
            }
            // Session only. Never restore an applied force with another
            // driver's calibration, or after yielding control of a device.
            int amount=int(std::lround(100*feedback))+(step>0?5:-5);
            feedback=.01f*std::clamp(amount,0,30);
            note=feedback>0?"Solo en pista. Se desactiva al salir de la ventana o desconectar.":"Retorno de fuerza desactivado.";
            return;
        }
        if(!connected || !validSignal) {note="Conecta un volante para ajustar la respuesta.";return;}
        if(row==calibrate) {
            if(!learning) {
                if(std::abs(raw.steer)>.24f) {note="Centra el volante antes de comenzar.";return;}
                learned=profile;
                learned.left=learned.center=learned.right=raw.steer;
                for(unsigned i=0;i<3;++i) if(installed[i]) {
                    if(raw.pedals[i]>.24f) {note="Suelta todos los pedales antes de comenzar.";return;}
                    learned.limits[i]={raw.pedals[i],raw.pedals[i]};
                }
                learning=true;
                return;
            }
            if(!learned.valid()) {note="Falta recorrido en el volante o algún pedal.";return;}
            profile=learned;
            learning=false;
            note="Centro y recorridos confirmados.";
        } else if(row==restore) {
            cancel();profile={};feedback=0;
            note="Valores de fábrica restaurados.";
        } else if(learning) {
            note="Completa el recorrido o cancela con Volver.";
            return;
        } else if(row==lock) profile.travel=unsigned(std::clamp(int(profile.travel)+step*5,55,100));
        else if(row==deadZone) profile.deadZone=unsigned(std::clamp(int(profile.deadZone)+step,0,12));
        else if(row==brakeCurve) profile.brakeResponse=unsigned(std::clamp(int(profile.brakeResponse)+step*5,70,160));
        else if(row==gearbox) {
            if(!pattern) {note="Sin palanca en H. Usa las levas o el teclado.";return;}
            profile.pattern=!profile.pattern;
        }
        dirty=true;
    }
};
}
