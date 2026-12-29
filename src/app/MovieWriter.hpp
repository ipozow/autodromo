#pragma once
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#include "audio/Synth.hpp"
#include "render/Renderer.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace autodromo::movie {
constexpr int width=1920,height=1080,fps=60,samples=Synth::sampleRate/fps;
static_assert(Synth::sampleRate%fps==0 && FixedClock::hz%fps==0);

inline void check(bool ok,AVAssetWriter* writer,const char* stage) {
    if(!ok) throw std::runtime_error(std::string(stage)+(writer.error?writer.error.localizedDescription.UTF8String:""));
}
template<class T> struct Reference {
    T ref=nullptr;
    ~Reference(){ if(ref) CFRelease(ref); }
};
struct Movie {
    AVAssetWriter* writer;
    AVAssetWriterInput* video;
    AVAssetWriterInput* audio;
    AVAssetWriterInputPixelBufferAdaptor* frames;
    Reference<CMAudioFormatDescriptionRef> pcm;
    const std::atomic_bool* cancel{};
    Movie(const Movie&)=delete;
    Movie& operator=(const Movie&)=delete;
    ~Movie() {
        if(writer.status==AVAssetWriterStatusWriting) [writer cancelWriting];
    }
    explicit Movie(const char* path,bool stereo=true,const std::atomic_bool* interrupted=nullptr):cancel(interrupted) {
        NSError* error=nil;
        auto url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        writer=[[AVAssetWriter alloc] initWithURL:url fileType:AVFileTypeMPEG4 error:&error];
        if(!writer) throw std::runtime_error(error.localizedDescription.UTF8String);
        // The final Metal pass has already applied the sRGB display curve.
        // Identify the primaries, transfer and Y'CbCr conversion in the file
        // so decoders do not have to guess from its frame dimensions.
        NSDictionary* color=@{AVVideoColorPrimariesKey:AVVideoColorPrimaries_ITU_R_709_2,
                              AVVideoTransferFunctionKey:AVVideoTransferFunction_IEC_sRGB,
                              AVVideoYCbCrMatrixKey:AVVideoYCbCrMatrix_ITU_R_709_2};
        NSDictionary* videoFormat=@{AVVideoCodecKey:AVVideoCodecTypeH264,AVVideoColorPropertiesKey:color,
            AVVideoWidthKey:@(width),AVVideoHeightKey:@(height),
            AVVideoCompressionPropertiesKey:@{AVVideoAverageBitRateKey:@(27'000'000),
                AVVideoExpectedSourceFrameRateKey:@(fps),AVVideoMaxKeyFrameIntervalKey:@(fps*2),
                AVVideoProfileLevelKey:AVVideoProfileLevelH264HighAutoLevel}};
        video=[AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:videoFormat];
        auto source=@{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA),
                      (id)kCVPixelBufferWidthKey:@(width),(id)kCVPixelBufferHeightKey:@(height),
                      (id)kCVPixelBufferIOSurfacePropertiesKey:@{}};
        frames=[AVAssetWriterInputPixelBufferAdaptor assetWriterInputPixelBufferAdaptorWithAssetWriterInput:video
                                                                                sourcePixelBufferAttributes:source];
        check([writer canAddInput:video],writer,"Configuración de video. ");
        [writer addInput:video];
        if(stereo) {
            auto channels=@{AVFormatIDKey:@(kAudioFormatMPEG4AAC),AVSampleRateKey:@(Synth::sampleRate),
                AVNumberOfChannelsKey:@2,AVEncoderBitRateKey:@192000};
            AudioStreamBasicDescription format{Synth::sampleRate,kAudioFormatLinearPCM,kAudioFormatFlagsNativeFloatPacked,
                                               8,1,8,2,32,0};
            check(CMAudioFormatDescriptionCreate(nullptr,&format,0,nullptr,0,nullptr,nullptr,&pcm.ref)==noErr,
                  writer,"Formato PCM. ");
            audio=[AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio outputSettings:channels
                                                   sourceFormatHint:pcm.ref];
            check([writer canAddInput:audio],writer,"Configuración de audio. ");
            [writer addInput:audio];
        }
        writer.shouldOptimizeForNetworkUse=YES;
        check([writer startWriting],writer,"Inicio de grabación. ");
        [writer startSessionAtSourceTime:kCMTimeZero];
    }
    void waitFor(AVAssetWriterInput* stream,int index) {
        auto deadline=Clock::now()+std::chrono::seconds(10);
        while(!stream.readyForMoreMediaData) {
            if(cancel && cancel->load()) throw std::runtime_error("Exportación interrumpida");
            if(writer.status!=AVAssetWriterStatusWriting || Clock::now()>=deadline) {
                std::fprintf(stderr,"Secuencia %s, fotograma %d\n",stream==video?"video":"audio",index);
                check(false,writer,"Codificación bloqueada. ");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    template<class Copy> void picture(int i,Copy copy) {
        waitFor(video,i);
        Reference<CVPixelBufferRef> pixel;
        check(frames.pixelBufferPool && CVPixelBufferPoolCreatePixelBuffer(nullptr,frames.pixelBufferPool,&pixel.ref)==kCVReturnSuccess,
              writer,"Reserva de píxeles. ");
        check(CVPixelBufferLockBaseAddress(pixel.ref,0)==kCVReturnSuccess,writer,"Acceso a píxeles. ");
        auto base=static_cast<std::byte*>(CVPixelBufferGetBaseAddress(pixel.ref));
        auto stride=CVPixelBufferGetBytesPerRow(pixel.ref);
        try { copy(base,stride); }
        catch (...) {CVPixelBufferUnlockBaseAddress(pixel.ref,0);throw;}
        CVPixelBufferUnlockBaseAddress(pixel.ref,0);
        check([frames appendPixelBuffer:pixel.ref withPresentationTime:CMTimeMake(i,fps)],writer,"Fotograma. ");
    }
    void frame(Renderer& renderer,int i) {
        picture(i,[&](std::byte* base,size_t stride) {renderer.copyFrame({base,stride*height},stride);});
    }
    void sound(const std::array<float,samples*2>& input,int i) {
        waitFor(audio,i);
        Reference<CMBlockBufferRef> buffer;
        check(CMBlockBufferCreateWithMemoryBlock(nullptr,nullptr,sizeof(input),nullptr,nullptr,0,sizeof(input),0,&buffer.ref)==noErr,
              writer,"Carga de audio. ");
        check(CMBlockBufferReplaceDataBytes(input.data(),buffer.ref,0,sizeof(input))==noErr,writer,"Copia de audio. ");
        CMSampleTimingInfo timing{CMTimeMake(1,Synth::sampleRate),CMTimeMake(i*samples,Synth::sampleRate),kCMTimeInvalid};
        Reference<CMSampleBufferRef> block;
        size_t bytesPerFrame=sizeof(float)*2;
        check(CMSampleBufferCreateReady(nullptr,buffer.ref,pcm.ref,samples,1,&timing,1,&bytesPerFrame,&block.ref)==noErr,
              writer,"Conversión de audio. ");
        check([audio appendSampleBuffer:block.ref],writer,"Audio. ");
    }
    void finish(int count) {
        [writer endSessionAtSourceTime:CMTimeMake(count,fps)];
        auto done=dispatch_semaphore_create(0);
        [writer finishWritingWithCompletionHandler:^{dispatch_semaphore_signal(done);}];
        check(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC))==0 &&
              writer.status==AVAssetWriterStatusCompleted,writer,"Final de grabación. ");
    }
};
}
