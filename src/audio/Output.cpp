#include "Output.hpp"
#include <TargetConditionals.h>
#include <cstdio>

namespace autodromo {
OSStatus Output::callback(void* context, AudioUnitRenderActionFlags*, const AudioTimeStamp*,
                          UInt32, UInt32 frames, AudioBufferList* buffers) noexcept {
    if(!frames) return noErr;
    if(!context || !buffers || buffers->mNumberBuffers!=2) return kAudio_ParamError;
    auto& self=*static_cast<Output*>(context);
    auto* l = static_cast<float*>(buffers->mBuffers[0].mData);
    auto* r = static_cast<float*>(buffers->mBuffers[1].mData);
    if(!l || !r || buffers->mBuffers[0].mDataByteSize < frames*sizeof(float)
                || buffers->mBuffers[1].mDataByteSize < frames*sizeof(float)) return kAudio_ParamError;
    self.callbacks_.fetch_add(1,std::memory_order_relaxed);
    self.synth_.render(l,r,frames,self.controls_.sample());
    return noErr;
}
Output::~Output() { stop(); }
void Output::stop() {
    if (!unit_) return;
    if (running_) AudioOutputUnitStop(unit_);
    AudioUnitUninitialize(unit_);
    AudioComponentInstanceDispose(unit_);
    unit_=nullptr;
    running_=false;
    controls_.publish({.gain=0});
    synth_=Synth{};
}
bool Output::start() {
    if (running_) return true;
#if TARGET_OS_IOS
    constexpr auto subtype=kAudioUnitSubType_RemoteIO;
#else
    constexpr auto subtype=kAudioUnitSubType_DefaultOutput;
#endif
    AudioComponentDescription desc{kAudioUnitType_Output,subtype,
                                   kAudioUnitManufacturer_Apple,0,0};
    auto component = AudioComponentFindNext(nullptr,&desc);
    auto success = [&](OSStatus result, const char* stage) {
        if (result==noErr) return true;
        std::fprintf(stderr,"Core Audio %s (%d)\n",stage,int(result));
        stop();
        return false;
    };
    if (!component || !success(AudioComponentInstanceNew(component,&unit_),"create")) return false;
    AudioStreamBasicDescription format{Synth::sampleRate,kAudioFormatLinearPCM,
        UInt32(kAudioFormatFlagsNativeFloatPacked) | UInt32(kAudioFormatFlagIsNonInterleaved),
        4,1,4,2,32,0};
    AURenderCallbackStruct cb{callback,this};
    if(!success(AudioUnitSetProperty(unit_,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Input,
                                      0,&format,sizeof(format)),"format")
       || !success(AudioUnitSetProperty(unit_,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,
                                        0,&cb,sizeof(cb)),"callback")
       || !success(AudioUnitInitialize(unit_),"init")
       || !success(AudioOutputUnitStart(unit_),"start")) return false;
    running_=true;
    return true;
}
}
