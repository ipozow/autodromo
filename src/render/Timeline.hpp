#pragma once
#include "View.hpp"

namespace autodromo {
// Marks are in the original simulation clock. Only the output clock is retimed.
struct MovieEdit {
    enum Control : unsigned {start,end,angle,subject,rate,graphics,sound,controls};
    enum Result : unsigned {ready,encoding,stopping,saved,cancelled,error,noSpace};
    Playback take{};
    unsigned selected{},drivers{1};
    double in{},out{},hold{};
    bool overlay{true},stereo{true};
    Result result{};
    unsigned progress{};
    std::string file;
    static constexpr int fps=60;
    bool busy() const {return result==encoding || result==stopping;}
    bool preview() const {return take.active && !take.still && !busy();}
    double seconds() const {return (out-in)/take.speed();}
    int frames() const {return std::max(1,int(std::lround(seconds()*fps)));}
    double estimateMB() const {return frames()*(27.+(stereo?.192:0))/(8*fps);}
    Playback frame(int i) const {
        Playback at=take;
        at.still=false;
        at.cursor=std::clamp(in+double(i)*take.speed()/fps,in,out);
        return at;
    }
    void begin(Playback source,unsigned count,bool audio) {
        *this={};
        take=source;
        take.still=true;
        drivers=std::clamp(count,1u,fieldSize);
        if(take.subject>=drivers) take.subject=0;
        stereo=audio;
        in=source.duration-source.cursor<.5?std::max(0.,source.duration-16.):source.cursor;
        out=std::min(in+16.,source.duration);
        take.cursor=in;
    }
    void cue() {
        take.still=true;
        hold=0;
        if(selected==start || selected==end) take.cursor=selected==start?in:out;
    }
    void mark(double at) {
        double span=std::min(take.duration,.1);
        if(selected==start) in=std::clamp(at,0.,std::max(0.,out-span));
        else out=std::clamp(at,std::min(take.duration,in+span),take.duration);
        take.cursor=selected==start?in:out;
        take.still=true;
        result=ready;
    }
    void change(int step) {
        result=ready;
        take.still=true;
        hold=0;
        switch(selected) {
            case start:mark(in+step*.1);break;
            case end:mark(out+step*.1);break;
            case angle:take.lens=Lens((int(take.lens)+step+6)%6);break;
            case subject:take.subject=(int(take.subject)+step+int(drivers))%int(drivers);break;
            case rate:take.rate=(int(take.rate)+step+int(Playback::rates.size()))%int(Playback::rates.size());break;
            case graphics:overlay=!overlay;break;
            case sound:stereo=!stereo;break;
        }
    }
    void advance(double dt,int step) {
        if(busy()) return;
        dt=std::clamp(dt,0.,.09);
        if(preview()) {
            take.cursor=std::min(out,take.cursor+dt*take.speed());
            if(take.cursor>=out) take.still=true;
        } else if(step && selected<=end) {
            hold+=dt;
            if(hold>.32) {
                double scale=hold>2.5?24.:hold>1.?6.:1.;
                mark((selected==start?in:out)+step*dt*scale);
            }
        } else hold=0;
    }
};

struct Timeline {
    float scale,w,h;
    static constexpr float x=32,y=32,width=286,first=y+69,row=39;
    static constexpr float info=first+MovieEdit::controls*row;
    static constexpr float play=info+52,save=play+48;
    Timeline(unsigned pixels,unsigned lines)
        :scale(hudScale(pixels,lines)),w(pixels/scale),h(lines/scale){}
    bool button(float px,float py) const {
        return px>=w-184 && px<=w-32 && py>=170 && py<=208;
    }
    float rail() const {return h-77;}
    float span() const {return std::max(1.f,w-2*x);}
    float at(double time,double duration) const {return x+span()*float(time/duration);}
    double time(float px,double duration) const {return saturate((px-x)/span())*duration;}
};
}
