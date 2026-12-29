#pragma once
#include "Vehicle.hpp"
#include "Records.hpp"
#include <array>
#include <bit>
#include <cstring>
#include <memory>
#include <type_traits>
#include <span>
#include <vector>

namespace autodromo {
// A time trial starts with an approach from one known grid mark.
// The league receives only the exact inputs consumed by that physics run.
// Timing gates, poses, tire state and vehicle tuning are never uploaded.
class RunInputs {
public:
    static constexpr unsigned generation=1;
    static constexpr unsigned limit=3600*FixedClock::hz;
    static constexpr float start=-43.f;
private:
    struct Header {
        std::array<char,8> magic{'A','D','S','T','E','P','0','1'};
        std::uint32_t model{generation},circuit{},car{},weather{},assists{},transmission{},ticks{};
    };
    struct Frame {
        float gas,brake,steer,centering,clutch;
        std::uint16_t flags,repeat;
        static Frame encode(Controls c,bool reset) {
            const auto bits=unsigned(c.reverse) | (unsigned(c.handbrake)<<1) | (unsigned(c.rack)<<2) |
                            (unsigned(reset)<<3) | (unsigned(c.shift+1)<<4) | (unsigned(c.slot+2)<<6);
            return {c.throttle,c.brake,c.steer,c.centering,c.clutch,std::uint16_t(bits),1};
        }
        bool valid() const {
            auto unit=[](float v){return v>=0 && v<=1;};
            return unit(gas) && unit(brake) && steer>=-1 && steer<=1 && unit(centering) && unit(clutch)
                && ((flags>>4)&3)<3 && (flags>>6)<=8 && repeat && (!recover() || repeat==1);
        }
        bool recover() const {return flags&8;}
        Controls controls() const {
            return {gas,brake,steer,bool(flags&1),bool(flags&2),centering,int((flags>>4)&3)-1,
                    clutch,false,bool(flags&4),false,false,int(flags>>6)-2};
        }
        bool extend(const Frame& next) {
            if(recover() || repeat==UINT16_MAX || std::memcmp(this,&next,offsetof(Frame,repeat))) return false;
            ++repeat;
            return true;
        }
    };
    static_assert(sizeof(Header)==36 && sizeof(Frame)==24 && std::endian::native==std::endian::little);
    static_assert(std::is_trivially_copyable_v<Frame> && std::is_trivially_copyable_v<Header>);
    // A crossing seals the tail page. The writer can serialize past pages
    // off the physics thread while the next lap starts in a fresh page.
    struct Page {
        std::array<Frame,512> frames;
        unsigned used{};
    };
    Header header_;
    std::vector<std::shared_ptr<Page>> pages_;
    unsigned frames_{};
    bool sealed_{},recover_{},ended_{};
public:
    RunInputs(RecordKey key,Transmission box) {
        header_.circuit=unsigned(key.circuit);
        header_.car=unsigned(key.car);
        header_.weather=unsigned(key.weather);
        header_.assists=key.aids.mask();
        header_.transmission=unsigned(box);
    }
    void recover() {recover_=true;}
    void finish() {ended_=true;pages_.clear();}
    void append(Controls c) {
        if(ended_) return;
        if(header_.ticks>=limit || c.pitAssist || c.slot<Controls::noPattern || c.slot>6 || c.shift<-1 || c.shift>1)
            return finish();
        auto item=Frame::encode(c,recover_);
        if(!item.valid()) return finish();
        recover_=false;
        ++header_.ticks;
        if(!sealed_ && !pages_.empty()) {
            auto& last=*pages_.back();
            if(last.frames[last.used-1].extend(item)) return;
        }
        if(sealed_ || pages_.empty() || pages_.back()->used==pages_.back()->frames.size()) {
            pages_.push_back(std::make_shared<Page>());
            sealed_=false;
        }
        auto& page=*pages_.back();
        page.frames[page.used++]=item;
        ++frames_;
    }
    std::shared_ptr<const RunInputs> snapshot() {
        if(ended_ || !frames_) return {};
        sealed_=true;
        return std::make_shared<const RunInputs>(*this);
    }
    std::vector<std::byte> bytes() const {
        if(ended_ || !frames_) return {};
        std::vector<std::byte> data(sizeof(Header)+sizeof(Frame)*frames_);
        std::memcpy(data.data(),&header_,sizeof(header_));
        auto target=data.data()+sizeof(Header);
        for(auto& page:pages_) {
            auto size=page->used*sizeof(Frame);
            std::memcpy(target,page->frames.data(),size);
            target+=size;
        }
        return data;
    }
    static constexpr std::size_t maxSize=sizeof(Header)+limit*sizeof(Frame);
    // Validate the entire expansion before asking the host to simulate it.
    // All reads use memcpy, even for an unaligned HTTP body or SQLite blob.
    template<typename Start,typename Step>
    static bool replay(std::span<const std::byte> data,RecordKey key,Start&& begin,Step&& step) {
        if(data.size()<=sizeof(Header) || data.size()>maxSize) return false;
        Header h;
        std::memcpy(&h,data.data(),sizeof(Header));
        data=data.subspan(sizeof(Header));
        if(h.magic!=Header{}.magic || h.model!=generation || h.circuit!=unsigned(key.circuit) ||
           h.car!=unsigned(key.car) || h.weather!=unsigned(key.weather) || h.transmission>unsigned(Transmission::clutch) ||
           h.assists>15 || DrivingAids::unpack(h.assists).active()!=key.aids.active() || !h.ticks || h.ticks>limit ||
           data.size()%sizeof(Frame) || data.size()/sizeof(Frame)>h.ticks) return false;
        auto read=[](const std::byte* at){Frame frame;std::memcpy(&frame,at,sizeof(frame));return frame;};
        unsigned left=h.ticks;
        for(std::size_t at=0;at<data.size();at+=sizeof(Frame)) {
            auto f=read(data.data()+at);
            if(!f.valid() || f.repeat>left) return false;
            left-=f.repeat;
        }
        if(left) return false;
        begin(DrivingAids::unpack(h.assists),Transmission(h.transmission));
        left=h.ticks;
        for(std::size_t at=0;at<data.size();at+=sizeof(Frame)) {
            auto f=read(data.data()+at);
            for(unsigned i=0;i<f.repeat;++i) if(!step(f.controls(),f.recover(),--left==0)) return false;
        }
        return true;
    }
};
}
