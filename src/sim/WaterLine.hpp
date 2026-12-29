#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>

namespace autodromo {
// The wet race surface in circuit coordinates. Each cell is the fraction
// of standing water that has been swept aside. Rain refills the entire
// circuit with one clock. Wheel crossings are the only writers.
//
// A race tape holds copies of this root, including the clock. Detach only
// the tree path to a crossed row. Neither the GPU nor another thread
// observes a mutable buffer. Timed laps never use this map.
class WaterLine {
public:
    static constexpr int width=128,depth=256,maxRows=4096;
    static constexpr float perMetre=6.4f;
    using Samples=std::array<std::uint8_t,width>;
    using Window=std::array<Samples,depth>;
    struct Pass { float distance{},offset{},strength{}; };
private:
    struct Row {
        Samples cleared{};
        unsigned clock{};
    };
    template<class T> using Level=std::array<std::shared_ptr<T>,16>;
    using Root=Level<Level<Level<Row>>>;
    std::shared_ptr<Root> root_;
    float length_{},density_{};
    int count_{};
    double refill_{};
    template<class T> static T& edit(std::shared_ptr<T>& page) {
        if(!page) page=std::make_shared<T>();
        else if(page.use_count()>1) page=std::make_shared<T>(*page);
        return *page;
    }
    int wrap(int i) const {
        i%=count_;
        return i<0?i+count_:i;
    }
    const Row* read(int i) const {
        int j=wrap(i);
        auto& group=(*root_)[j>>8];
        if(!group) return nullptr;
        auto& leaf=(*group)[(j>>4)&15];
        return leaf?(*leaf)[j&15].get():nullptr;
    }
    int age(const Row& row) const {
        return int(std::min(255u,unsigned(refill_)-row.clock));
    }
    void cross(int i,float x,float strength) {
        int j=wrap(i);
        auto& group=edit(edit(root_)[j>>8]);
        auto& leaf=edit(group[(j>>4)&15]);
        auto& row=edit(leaf[j&15]);
        int loss=age(row);
        if(loss) {
            for(auto& cell:row.cleared) cell=std::uint8_t(std::max(0,cell-loss));
            row.clock=unsigned(refill_);
        }
        float centre=x*perMetre+width*.5f;
        int middle=int(std::floor(centre));
        // A tyre clears a narrow strip. Some of the water immediately
        // drains back in from both shoulders of the contact patch.
        for(int k=std::max(0,middle-2);k<=std::min(width-1,middle+3);++k) {
            float u=std::clamp((.302f-std::abs(k-centre)/perMetre)/.236f,0.f,1.f);
            float dose=u*u*(3-2*u)*strength;
            auto& cell=row.cleared[k];
            cell+=std::uint8_t((255-cell)*dose+.5f);
        }
    }
public:
    WaterLine()=default;
    explicit WaterLine(float length):length_(length) {
        count_=std::clamp(int(std::round(length/1.5f)),depth,maxRows);
        density_=count_/length;
    }
    explicit operator bool() const {return bool(root_);}
    float length() const {return length_;}
    float density() const {return density_;}
    void refill(float rain,float seconds) {
        // A strong shower closes an isolated rut in roughly 7 s. With
        // no further rainfall, a line can survive most of the drying lap.
        refill_+=255.*(.003+.041*rain)*seconds;
    }
    void reset() {root_.reset();refill_=0;}
    // Report the combined pass of the front and rear wheels at the
    // trailing contact. Interpolate in metres, independent of speed and
    // whether a sample fell on the timing line. Reject teleports.
    void sweep(Pass a,Pass b) {
        if(a.strength<=0 || b.strength<=0 || !count_ ||
           std::max(std::abs(a.offset),std::abs(b.offset))>=9.6f) return;
        float step=std::remainder(b.distance-a.distance,length_);
        if(std::abs(step)>6.f || std::abs(b.offset-a.offset)>3.f || std::abs(step)<.00001f) return;
        float start=a.distance*density_;
        float end=b.distance*density_;
        if(b.distance-a.distance>length_*.5f) end-=count_;
        if(b.distance-a.distance<-length_*.5f) end+=count_;
        int dir=step>0?1:-1;
        int first=int(std::floor(dir*start))+1,last=int(std::floor(dir*end));
        for(int k=first;k<=last;++k) {
            float t=std::clamp((k*dir-start)/(end-start),0.f,1.f);
            cross(k*dir,std::lerp(a.offset,b.offset,t),std::clamp(std::lerp(a.strength,b.strength,t),0.f,1.f));
        }
    }
    float at(float s,float x) const {
        float lateral=x*perMetre+width*.5f;
        if(!root_ || lateral<0 || lateral>=width-1) return 0;
        int col=int(lateral);
        float y=s*density_;
        int i=int(std::floor(y));
        auto atRow=[&](int index) {
            auto row=read(index);
            if(!row) return 0.f;
            int loss=age(*row);
            int a=std::max(0,row->cleared[col]-loss);
            int b=std::max(0,row->cleared[col+1]-loss);
            return std::lerp(float(a),float(b),lateral-col);
        };
        return std::lerp(atRow(i),atRow(i+1),y-i)*(1.f/255.f);
    }
    // Only send the 32 KiB neighbourhood seen by this lens. Keep its
    // texel centres locked to the circuit as the camera moves.
    int extract(float s,Window& output) const {
        int centre=int(std::floor(s*density_));
        for(int k=0;k<depth;++k) {
            auto row=root_?read(centre+k-depth/2):nullptr;
            auto& dst=output[k];
            int loss=row?age(*row):255;
            if(loss==255) dst.fill(0);
            else for(int j=0;j<width;++j) dst[j]=std::uint8_t(std::max(0,row->cleared[j]-loss));
        }
        return centre;
    }
};
}
