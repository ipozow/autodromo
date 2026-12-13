#pragma once
// Included after the stereo bus definition. The sequencer and voices below
// are used only to score the film. There are no samples or external music.
namespace spot {
struct Score {
    Bus tones=Bus(2*count),drums=Bus(2*count),effects=Bus(2*count);
    uint32_t seed=0x5b57e619;
    static double note(double n){return 440.*std::exp2((n-69)/12.);}
    static double sine(double phase){return std::sin(2.*std::numbers::pi*phase);}
    double noise() {
        seed=seed*1664525+1013904223;
        return double(seed)/2147483648.-1.;
    }
    template<typename F> void play(double t,double length,F fn) {
        int a=int(std::round(t*rate)),b=std::min(count,a+int(std::round(length*rate)));
        for(int i=std::max(a,0);i<b;++i) fn(i,double(i-a)/rate);
    }
    static void add(Bus& bus,int i,double mono,double pan=0.) {
        bus[2*i]+=float(mono*std::sqrt(1-pan));bus[2*i+1]+=float(mono*std::sqrt(1+pan));
    }
    // Tuned kick, short noise click and a separate, slow sub sweep.
    void kick(double t,double amount,bool deep=false) {
        double last=0;
        play(t,.49,[&](int i,double x) {
            double n=noise(),edge=(n-last)*std::exp(-x*230);
            last=n;
            double f=deep?46.25:55.;
            auto p=x*f+2.6*(1-std::exp(-41*x))+.34*(1-std::exp(-380*x));
            auto shape=std::tanh(1.7*(sine(p)+.19*sine(2*p)+.055*sine(4*p)));
            add(drums,i,amount*ease(x*1400)*(.32*shape*std::exp(-x*12)+.091*edge));
        });
        if(deep) play(t,1.6,[&](int i,double x) {
            auto p=34*x+9*(1-std::exp(-6*x));
            add(drums,i,.19*amount*(sine(p)+.24*sine(2*p))*std::exp(-3*x)*ease(9*x)*ease((1.6-x)*4));
        });
    }
    void rim(double time,double amount) {
        double slow=0,bright=0;
        play(time,.42,[&](int i,double t) {
            auto x=noise();
            slow+=.22*(x-slow);bright+=.77*(x-bright);
            double snap=bright-slow;
            double pat=std::exp(-t*32)+.65*std::exp(-std::abs(t-.013)*246)+.52*std::exp(-std::abs(t-.028)*260);
            double tone=sine(t*185+.46*(1-std::exp(-t*87)))+.49*sine(t*329);
            add(drums,i,amount*ease(2000*t)*(.135*std::exp(-t*30)*tone+.26*snap*pat+.06*slow*std::exp(-11*t)));
        });
    }
    void hat(double time,double gain,double pan,bool open=false) {
        double lp=0,hp=0;
        play(time,open?.42:.14,[&](int i,double t) {
            double n=noise();
            lp+=.68*(n-lp);hp+=.36*(n-lp-hp);
            double m=(n-lp-hp)*.86+.06*(sine(6590*t)+sine(8879*t)+sine(12180*t));
            add(drums,i,.144*gain*m*ease(1500*t)*std::exp(-(open?12:56)*t),pan);
        });
    }
    void bass(double time,double key,double durationSec,double vol) {
        double f=note(key);
        play(time,durationSec,[&](int i,double t) {
            double env=ease(t*110)*ease((durationSec-t)*32)*std::exp(-t*1.02);
            auto p=f*t+.08*(1-std::exp(-t*86));
            double bite=.28+.72*std::exp(-t*13);
            auto a=sine(p)+bite*(.49*sine(2*p)+.24*sine(3*p)+.16*sine(5*p)+.095*sine(7*p));
            add(tones,i,vol*env*.19*std::tanh(1.37*a));
        });
    }
    void pad(double time,double durationSec,std::initializer_list<int> notes,double volume) {
        int k=0;
        for(auto key:notes) {
            double f=note(key),phase=k*.23;
            double p=k%2?.52:-.52;
            ++k;
            for(int detune:{-1,1}) {
                double stereo=detune*p;
                play(time,durationSec,[&](int i,double x) {
                    auto t=x/durationSec;
                    double env=ease(6*t)*ease(3.45*(1-t))*(.75+.25*sine(.62*x+phase));
                    double q=f*x*(1+.0017*detune)+phase+.011*sine(x*2.7);
                    auto a=sine(q)+.338*sine(2*q)+.197*sine(3*q)+.076*sine(5*q)+.035*sine(7*q);
                    add(tones,i,.034*env*volume*a,stereo);
                });
            }
        }
    }
    void pluck(double time,int pitch,double vol,double pan=0,double tail=.55) {
        double f=note(pitch);
        play(time,tail,[&](int i,double t) {
            auto p=f*t;
            double env=ease(t*310)*ease((tail-t)*9)*std::exp(-4.1*t/tail);
            double bright=std::exp(-24*t);
            double signal=sine(p+.115*sine(p*2.002)*bright)+.21*sine(p*2.003)
                +bright*(.29*sine(3*p)+.095*sine(p*5.03)+.06*sine(p*8.08));
            add(tones,i,vol*.092*signal*env,pan);
        });
    }
    // A short tuned sound when a new split becomes available.
    void tick(double t,int key,double value) {
        pluck(t,key,value*.94,0,.63);
        pluck(t+.014,key+12,value*.34,.065,.42);
        hat(t,value*.91,.18);
        play(t,.09,[&](int i,double x) {
            add(effects,i,value*.096*sine(1422*x)*std::exp(-104*x)*ease(3000*x));
        });
    }
    void air(double at,double length,double amount,double direction) {
        double low[2]={},sub[2]={},fast[2]={};
        play(at-length*.64,length,[&](int i,double x) {
            double f=x/length,dx=f-.64;
            double energy=std::exp(-(dx<0?8:14)*std::abs(dx))*ease(f*7)*ease((1-f)*7);
            double pan=direction*.68*std::tanh(dx*6);
            for(int k=0;k<2;++k) {
                double n=noise();
                low[k]+=(.035+.12*energy)*(n-low[k]);
                sub[k]+=.023*(low[k]-sub[k]);
                fast[k]+=(.13+.42*energy)*(n-fast[k]);
                double e=.54*(low[k]-sub[k])+.12*(fast[k]-low[k])+.27*sub[k];
                effects[2*i+k]+=float(e*amount*energy*std::sqrt(1+(k?1:-1)*pan));
            }
        });
    }
    // Short stereo reflections plus a four-delay feedback diffuser.
    static void space(Bus& bus,double amount) {
        constexpr std::array<int,4> lengths={1499,1867,2099,2357};
        std::array<std::vector<float>,4> buffers;
        for(int k=0;k<4;++k) buffers[k].resize(lengths[k]);
        double tail[4]{};
        for(int i=0;i<count;++i) {
            double sum=0;
            for(int k=0;k<4;++k) {
                tail[k]+=.53*(buffers[k][i%lengths[k]]-tail[k]);
                sum+=tail[k];
            }
            for(int k=0;k<4;++k) {
                double dry=bus[2*i+(k%2)]*(k<2?.91:.75);
                buffers[k][i%lengths[k]]=float(dry+.78*(tail[k]-sum*.5));
            }
            bus[i*2]+=float(amount*(tail[0]+tail[3]*.65));
            bus[i*2+1]+=float(amount*(tail[1]+tail[2]*.65));
        }
    }
    Bus perform(const std::vector<Take>&);
};
}

namespace spot {
inline Bus Score::perform(const std::vector<Take>& shots) {
    // A two-note pickup, six bars in A minor, the isolated pass-by and a
    // last two-bar acceleration that resolves into the wordmark.
    kick(.012,1.12,true);
    pad(-.31,3.0,{45,52,59,60,64},.89);
    pluck(.015,76,1.28,-.12,1.41);
    pluck(.394,71,.88,.24,1.06);
    pluck(.765,72,.79,-.12,.91);
    bass(.06,33,1.27,.88);
    bass(1.50,33,.20,.85);
    bass(1.75,40,.23,.8);
    kick(1.51,.59);rim(2.015,.58);
    air(2.49,1.23,1.22,1.);
    for(int bar=0;bar<6;++bar) {
        double t=2.50+2*bar;
        int key=std::array{33,29,36,31,33,28}[bar];
        pad(t-.17,2.42,{key+12,key+19,key+24,key+(bar==0 || bar==4?27:28)},.58);
        kick(t,1.02,bar==0 || bar==3);
        kick(t+.756,.72);
        if(bar!=1 && bar!=5) kick(t+1.5,.89);
        rim(t+1.,.92);
        if(bar>=2) {
            kick(t+1.25,.63);
            rim(t+1.878,.26);
        }
        for(int j=0;j<8;++j) {
            if(j%2==0 && bar<2) continue;
            hat(t+j*.25+(j%2?.009:0),j%2?.64:.33,j%4==1?.41:-.36,j%4==3);
            if(bar>3 && j%2==1) hat(t+j*.25+.128,.39,-.42);
        }
        bass(t+.063,key,.398,1.);
        bass(t+.505,key+12,.163,.55);
        bass(t+.817,key,.305,.99);
        bass(t+1.255,key,.19,.75);
        bass(t+1.553,key,.275,.91);
        if(bar!=1) {
            int root=std::array{64,64,67,62,64,71}[bar];
            pluck(t+.247,root,.69,-.38);
            pluck(t+.625,root-5,.49,.38);
            pluck(t+1.,root+7,.66,.06);
            pluck(t+1.375,root,.47,-.18);
            pluck(t+1.762,root-5,.41,.46);
        }
    }
    air(3.50,.74,.85,-1);
    air(5.47,.87,.69,-1);
    air(7.51,.86,.77,1);
    air(8.32,1.23,1.10,-1);
    air(10.0,.60,.75,1);
    air(12.01,.59,.59,.7);
    air(14.47,1.13,1.34,-1);
    kick(14.5,1.12,true);
    pad(14.03,4.88,{45,52,59,64},.82);
    pad(17.79,4.34,{41,48,55,60,64},.78);
    bass(14.575,33,1.40,.93);
    for(int j=0;j<5;++j) {
        double t=15.5+j;
        kick(t,.58);
        kick(t+.21,.27);
        bass(t+.12,j<3?33:29,.46,.68);
        hat(t+.5,.28,j%2?.55:-.55);
    }
    // Use the actual first video frame through each point, including the
    // change to half speed beyond the exit. No manual timecode drift.
    int cue=0;
    for(int i=sync;i<sprint && cue<3;++i) {
        const auto& f=shots[i*blocks].frame;
        const auto& tr=f.clip.trace.value();
        if((cue==0 && f.clip.position>=f.clip.leadIn) ||
           (cue==1 && f.trial.distance>=tr.apex) ||
           (cue==2 && f.clip.position>=f.clip.leadIn+f.clip.turnTime)) {
            tick(seconds(i),std::array{76,79,81}[cue],cue==2?1.26:.94);
            if(cue==2) {
                kick(seconds(i),.98,true);
                pluck(seconds(i)+.25,76,.62,-.33,1.);
                pluck(seconds(i)+.508,72,.54,.43,.81);
            }
            std::fprintf(stderr,"Split %d @ %.3fs\n",cue,seconds(i));
            ++cue;
        }
    }
    if(cue!=3) throw std::runtime_error("Faltan señales de la comparación");
    air(16.5,.7,.57,1.);
    air(18.52,.9,.61,-1.);
    air(22.,1.61,1.36,.85);
    pad(21.49,2.66,{40,47,52,59,62},.71);
    for(int j=0;j<8;++j) {
        double t=22.+j*.25;
        if(j%2==0 || j==3) kick(t,j==0?1.14:.75);
        if(j%4==2) rim(t,.98);
        hat(t+.078,.69,j%2?.36:-.42,j%4==1);
        bass(t+.051,j>=6?40:28,.191,.97);
        pluck(t,std::array{64,67,71,74,76,79,83,86}[j],.42,-.4+.1*j);
    }
    air(23.02,.88,.77,-1.);
    air(24.01,.98,1.,1.);
    kick(24.01,1.26,true);
    bass(24.058,33,2.45,1.1);
    pad(23.78,3.23,{45,52,59,60,64,69},1.08);
    pluck(24.026,76,1.26,-.22,1.35);
    pluck(24.402,71,.95,.31,1.1);
    pluck(24.776,72,1.,-.27,1.18);
    pluck(25.026,69,1.18,.01,1.54);
    space(tones,.22);space(drums,.092);space(effects,.064);
    for(int j=0;j<2*count;++j)
        tones[j]+=drums[j]+.83f*effects[j];
    return std::move(tones);
}
}
