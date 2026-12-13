#pragma once
#include "Edit.hpp"

namespace spot {
// Stereo at the game's rate. The engine and the score never pass through
// a microphone or the system mixer. All musical events are original.
constexpr int rate=Synth::sampleRate, count=rate*end/fps, blocks=4, step=rate/(fps*blocks);
static_assert(rate==48000 && rate%(fps*blocks)==0);
using Bus=std::vector<float>;
inline double seconds(int frame) {return double(frame)/fps;}
inline void stats(const Bus& input,int a,int b,const char* name) {
    double energy=0,peak=0;
    int start=a*(rate/fps)*2,stop=b*(rate/fps)*2;
    for(int j=start;j<stop;++j) {
        double q=input[j];
        energy+=q*q;
        peak=std::max(peak,std::abs(q));
    }
    std::fprintf(stderr,"%s %04d-%04d  RMS %5.1f dBFS  peak %5.1f dBFS\n",name,a,b,
        10*std::log10(energy/(stop-start)+1e-16),20*std::log10(peak+1e-16));
}

inline Bus drive(const std::vector<Take>& shots) {
    Bus bus(count*2);
    // Keep the fixed trackside microphone through the camera cuts in the
    // aligned replay, including the away-going pitch and air absorption.
    constexpr std::array starts{hook,wheel,grid,mountain,pass,cockpit,live,sync,sprint,high,logo,end};
    constexpr float gain[]={.84f,.64f,.51f,.77f,.56f,1.f,.94f,1.61f,.46f,.65f,.69f};
    static_assert(std::size(gain)==starts.size()-1);
    for(size_t k=0;k+1<starts.size();++k) {
        int a=starts[k]*blocks,b=starts[k+1]*blocks;
        Synth motor;
        constexpr int fade=6;
        for(int block=a-17;block<b+fade;++block) {
            const auto& s=shots[std::clamp(block,a,b-1)];
            Sound source=starts[k]==sync?driveSound(s.frame):s.sound;
            if(starts[k]==hook || starts[k]==wheel) source.rate=.78f;
            std::array<float,step> left{},right{};
            motor.render(left.data(),right.data(),step,source);
            if(block<a-fade) continue;
            for(int j=0;j<step;++j) {
                int i=block*step+j;
                if(i<0 || i>=count) continue;
                double blendIn=starts[k]==hook?1.:ease(.5f+float(i-a*step)/(2*fade*step));
                double blendOut=ease(.5f+float(b*step-i)/(2*fade*step));
                float g=gain[k]*std::sqrt(blendIn*blendOut);
                bus[i*2]+=left[j]*g;
                bus[i*2+1]+=right[j]*g;
            }
        }
        stats(bus,starts[k],starts[k+1],"Motor");
    }
    return bus;
}
}
#include "Score.hpp"

namespace spot {
// Short edit. The audio perspective follows the image at each cut while
// the music keeps whole bars and the exact sync, apex and exit signals.
struct Segment {int first,frames,music;};
inline constexpr std::array<Segment,6> shortEdit{{
    {0,60,0},{115,45,75},{180,30,120},{233,45,150},{450,195,450},{735,75,720}
}};
inline constexpr int shortFrames=450;
inline Bus trim(const Bus& source,bool music) {
    constexpr int perFrame=rate/fps;
    Bus out(2*shortFrames*perFrame);
    int cursor=0;
    for(auto part:shortEdit) {
        int first=(music?part.music:part.first)*perFrame;
        int len=part.frames*perFrame,blend=music?rate/50:rate/30;
        for(int i=0;i<len;++i) {
            int where=(cursor+i)*2;
            float gain=(cursor && i<blend)?ease(float(i)/blend):1.f;
            // Finish the transition by the cut to preserve the drum attack.
            for(int channel=0;channel<2;++channel) {
                int at=(first+i)*2+channel;
                out[where+channel]=source[at];
                if(gain<1.f) {
                    int before=where-2*blend+channel;
                    out[before]=out[before]*std::sqrt(1-gain)+source[at-2*blend]*std::sqrt(gain);
                }
            }
        }
        cursor+=len;
    }
    if(cursor!=shortFrames*perFrame) throw std::runtime_error("Duración del corte corto");
    if(music) {
        Score hits;
        hits.air(2.02,.87,.94,1.);
        hits.air(4.54,.68,.73,-1.);
        hits.kick(6.005,.84,true);
        hits.air(5.99,.84,.94,.72);
        hits.air(12.475,.98,.88,-1.);
        for(size_t j=0;j<out.size();++j) out[j]+=hits.effects[j]+hits.drums[j];
    }
    return out;
}
inline Bus mix(const std::vector<Take>& shots,bool shortVersion) {
    Bus motor=drive(shots);
    Bus bed=Score{}.perform(shots);
    int frames=shortVersion?shortFrames:end;
    if(shortVersion) { motor=trim(motor,false);bed=trim(bed,true); }
    stats(bed,0,frames,"Score");
    // A broad cut about the first firing harmonics leaves room for the road
    // and the mechanical high end. Keep the transient of each gear change.
    double low[2]{},mid[2]{},rumble[2]{};
    for(int i=0;i<frames*(rate/fps);++i) {
        double t=double(i)/rate;
        double envelope=ease(120*t)*ease((seconds(frames)-t)*2.55);
        for(int k=0;k<2;++k) {
            int j=2*i+k;
            auto raw=motor[j];
            low[k]+=.020*(raw-low[k]);
            mid[k]+=.103*(raw-mid[k]);
            double engine=1.24*raw-.74*(mid[k]-low[k]);
            double song=bed[j];
            double signal=engine+song;
            rumble[k]+=.0021*(signal-rumble[k]);
            double out=std::tanh(1.69*(signal-rumble[k]))*.89*envelope;
            motor[j]=float(out);
        }
    }
    stats(motor,0,frames,"Master");
    return motor;
}
}
