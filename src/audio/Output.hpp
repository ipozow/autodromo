#pragma once
#include "Synth.hpp"
#include <AudioToolbox/AudioToolbox.h>

namespace autodromo {
class Output {
public:
    Output() = default;
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;
    ~Output();
    bool start();
    void stop();
    unsigned callbacks() const {return callbacks_.load(std::memory_order_relaxed);}
    void publish(const Sound& sound) noexcept {controls_.publish(sound);}
private:
    AudioUnit unit_{};
    bool running_{};
    AudioControls controls_;
    Synth synth_;
    std::atomic<unsigned> callbacks_{};
    static OSStatus callback(void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*,
                             UInt32, UInt32, AudioBufferList*) noexcept;
};
}
