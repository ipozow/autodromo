#pragma once
#include "render/Timeline.hpp"
#include <functional>
#include <memory>

namespace autodromo {
struct Options;
// The job borrows the track and the paused replay source. Destruction joins
// the encoder before the driving session can release either one.
struct ClipExport {
    using Read=std::function<bool(const Playback&,VideoFrame&)>;
    static std::unique_ptr<ClipExport> start(const Options&,const Track&,const MovieEdit&,Read);
    virtual void cancel()=0;
    virtual bool poll(MovieEdit&)=0;
    virtual ~ClipExport()=default;
};
}
