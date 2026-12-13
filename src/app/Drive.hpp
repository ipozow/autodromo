#pragma once
#include "Options.hpp"
#include "Input.hpp"
#include "Review.hpp"
#include "audio/Output.hpp"
#include "sim/Simulation.hpp"
#include "render/Renderer.hpp"

namespace autodromo {
class Drive {
public:
    Drive(MTL::Device* device,const Options& opts);
    void key(Key key,bool held);
    void button(Button button,bool down);
    void disconnect();
    Panel panel() const;
    const Request& view() const {return options_.view;}
    void suspend();
    bool frame(CA::MetalDrawable* drawable,Controls controller,double targetPresentation,double callbackTime,unsigned latency);
    bool paused() const { return options_.view.paused; }
    bool idle() const {
        return paused() && !(review_.playing && (!review_.still ||
               input_.pressed(Key::left) || input_.pressed(Key::right)));
    }
    const Options* change() const { return change_?&options_:nullptr; }
    bool finish();
    const Sample& latest() const {return renderer_.metrics().latest;}
private:
    struct Presentation;
    Options options_;
    Track track_;
    Renderer renderer_;
    Output audio_;
    Simulation simulation_;
    ReviewPanel review_;
    std::shared_ptr<Presentation> presented_;
    void activate(Key key);
    Input input_;
    bool reset_{},audioReady_{},change_{};
    unsigned frames_{};
    Clock::time_point last_{},showScaleUntil_{};
    float maxKmh_{};
};
}
