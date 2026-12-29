#include "Pipelines.hpp"
#include <string_view>
namespace autodromo {
Owned<Pipelines::Function> Pipelines::function(const char* entry) {
#ifdef AUTODROMO_METAL3
    return adopt(library->newFunction(label(entry)),entry);
#else
    auto fn=NS::TransferPtr(MTL4::LibraryFunctionDescriptor::alloc()->init());
    fn->setLibrary(library.get());
    fn->setName(label(entry));
    return fn;
#endif
}
Owned<Pipelines::Specialized> Pipelines::specialize(const char* entry,bool motion,bool coverage,Surface surface) {
    auto values=NS::TransferPtr(MTL::FunctionConstantValues::alloc()->init());
    values->setConstantValue(&motion,MTL::DataTypeBool,NS::UInteger(0));
    const std::string_view name=entry;
    if(name=="surfaceFragment" || name=="meshVertex") {
        bool vehicle=surface!=Surface::world;
        if(name=="surfaceFragment") values->setConstantValue(&coverage,MTL::DataTypeBool,NS::UInteger(1));
        values->setConstantValue(&vehicle,MTL::DataTypeBool,NS::UInteger(2));
    }
    // The world uses local surface transfer and the cabin uses its
    // openings. Exterior vehicles omit the interpolator in both stages.
    if(name!="skyFragment" && name!="resolveFragment") {
        bool cabin=surface==Surface::cabin;
        values->setConstantValue(&cabin,MTL::DataTypeBool,NS::UInteger(3));
        bool transfer=surface!=Surface::car;
        values->setConstantValue(&transfer,MTL::DataTypeBool,NS::UInteger(4));
    }
#ifdef AUTODROMO_METAL3
    NS::Error* err=nullptr;
    auto* fn=library->newFunction(label(entry),values.get(),&err);
    return adopt(fn,entry,err);
#else
    auto desc=NS::TransferPtr(MTL4::SpecializedFunctionDescriptor::alloc()->init());
    desc->setFunctionDescriptor(function(entry).get());
    desc->setConstantValues(values.get());
    return desc;
#endif
}
Owned<MTL::RenderPipelineState> Pipelines::render(const char* vs,const char* fs,MTL::PixelFormat format,
                                                  bool blend,unsigned samples,bool motion,bool coverage,Surface surface) {
    const std::string_view fragment=fs;
    bool mesh=std::string_view(vs)=="meshVertex" || std::string_view(vs)=="spectatorVertex";
    bool shader=fragment=="surfaceFragment" || fragment=="skyFragment" || fragment=="resolveFragment" ||
                fragment=="glassFragment" || fragment=="wireFragment" || fragment=="paneFragment" || fragment=="fritFragment";
#ifdef AUTODROMO_METAL3
    auto desc=NS::TransferPtr(MTL::RenderPipelineDescriptor::alloc()->init());
    if(format!=displayFormat) desc->setDepthAttachmentPixelFormat(depthFormat);
    desc->setVertexFunction(mesh?specialize(vs,motion,coverage,surface).get():function(vs).get());
    if(!fragment.empty()) desc->setFragmentFunction(shader?specialize(fs,motion,coverage,surface).get():function(fs).get());
    desc->setAlphaToCoverageEnabled(samples>1 && coverage);
#else
    auto desc=NS::TransferPtr(MTL4::RenderPipelineDescriptor::alloc()->init());
    if(mesh) desc->setVertexFunctionDescriptor(specialize(vs,motion,coverage,surface).get());
    else desc->setVertexFunctionDescriptor(function(vs).get());
    if(shader) desc->setFragmentFunctionDescriptor(specialize(fs,motion,coverage,surface).get());
    else if(!fragment.empty()) desc->setFragmentFunctionDescriptor(function(fs).get());
    if(samples>1 && coverage) desc->setAlphaToCoverageState(MTL4::AlphaToCoverageStateEnabled);
#endif
    const char* name=fragment.empty()?vs:fs;
    desc->setLabel(label(name));
    if(motion && format==hdrFormat) desc->colorAttachments()->object(1)->setPixelFormat(motionFormat);
    if(fragment=="ghostDepth") desc->colorAttachments()->object(0)->setWriteMask(MTL::ColorWriteMaskNone);
    if(motion && (fragment=="ghostDepth" || fragment=="ghostColor" || fragment=="wakeFragment" ||
                  fragment=="wireFragment" || fragment=="paneFragment" || fragment=="fritFragment"))
        desc->colorAttachments()->object(1)->setWriteMask(MTL::ColorWriteMaskNone);
    desc->setRasterSampleCount(samples);
    desc->setInputPrimitiveTopology(MTL::PrimitiveTopologyClassTriangle);
    if(format!=MTL::PixelFormatInvalid) {
        auto* target=desc->colorAttachments()->object(0);
        target->setPixelFormat(format);
        if(blend) {
#ifdef AUTODROMO_METAL3
            target->setBlendingEnabled(true);
#else
            target->setBlendingState(MTL4::BlendStateEnabled);
#endif
            target->setSourceRGBBlendFactor(fragment=="glassFragment"?MTL::BlendFactorOne:MTL::BlendFactorSourceAlpha);
            target->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
            target->setSourceAlphaBlendFactor(MTL::BlendFactorOne);
            target->setDestinationAlphaBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
            // The last transparent layer adds crack highlights and writes
            // droplet height to the otherwise unused HDR alpha channel.
            if(fragment=="paneFragment") {
                target->setSourceRGBBlendFactor(MTL::BlendFactorOne);
                target->setDestinationRGBBlendFactor(MTL::BlendFactorOne);
                target->setDestinationAlphaBlendFactor(MTL::BlendFactorZero);
            }
        }
    }
    NS::Error* error=nullptr;
#ifdef AUTODROMO_METAL3
    auto* state=compiler->newRenderPipelineState(desc.get(),&error);
#else
    auto* state=compiler->newRenderPipelineState(desc.get(),nullptr,&error);
#endif
    return adopt(state,name,error);
}
Pipelines::Pipelines(MTL::Device* device,const std::filesystem::path& path,unsigned samples) {
    NS::Error* err=nullptr;
    auto* lib=device->newLibrary(label(path.c_str()),&err);
    library=adopt(lib,"Race.metallib",err);
#ifdef AUTODROMO_METAL3
    compiler=NS::RetainPtr(device);
#else
    auto config=NS::TransferPtr(MTL4::CompilerDescriptor::alloc()->init());
    auto* comp=device->newCompiler(config.get(),&err);
    compiler=adopt(comp,"MTL4Compiler",err);
#endif
    landShadow=render("landShadowVertex","",MTL::PixelFormatInvalid);
    bodyShadow=render("shadowVertex","",MTL::PixelFormatInvalid);
    landProbe=render("terrainProbe","solidProbe",hdrFormat);
    shadow=render("shadowVertex","shadowFragment",MTL::PixelFormatInvalid);
    reflection=render("probeVertex","probeFragment",hdrFormat);
    backdrop=render("horizonVertex","horizonFragment",hdrFormat);
    venueReflection=render("wetVenueVertex","wetVenueFragment",hdrFormat);
    roadReflection=render("wetCarVertex","wetCarFragment",hdrFormat);
    dashboard=render("dashVertex","dashFragment",hdrFormat);
    world=render("meshVertex","surfaceFragment",hdrFormat,false,samples);
    sky=render("fullVertex","skyFragment",hdrFormat,false,samples);
    resolve=render("fullVertex","resolveFragment",displayFormat);
    present=render("fullVertex","presentFragment",displayFormat);
    worldMotion=render("meshVertex","surfaceFragment",hdrFormat,false,samples,true);
    skyMotion=render("fullVertex","skyFragment",hdrFormat,false,samples,true);
    resolveMotion=render("fullVertex","resolveFragment",displayFormat,false,1,true);
    for(int i=0;i<2;++i) {
        crowd[i]=render("spectatorVertex","surfaceFragment",hdrFormat,false,samples,i!=0);
        coupe[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,false,Surface::car);
        deck[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,true,Surface::car);
        onboard[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,false,Surface::cabin);
        masked[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,true);
        wire[i]=render("meshVertex","wireFragment",hdrFormat,true,samples,i!=0);
        trails[i]=render("wakeVertex","wakeFragment",hdrFormat,true,samples,i!=0);
        windows[i]=render("meshVertex","glassFragment",hdrFormat,true,samples,i!=0,false,Surface::car);
        pane[i]=render("meshVertex","paneFragment",hdrFormat,true,samples,i!=0,false,Surface::car);
        frit[i]=render("meshVertex","fritFragment",hdrFormat,true,samples,i!=0,false,Surface::car);
        ghostDepth[i]=render("ghostVertex","ghostDepth",hdrFormat,false,samples,i!=0);
        ghostColor[i]=render("ghostVertex","ghostColor",hdrFormat,true,samples,i!=0);
    }
    award=render("awardVertex","awardFragment",hdrFormat,false,samples);
    awardShadow=render("awardDepthVertex","awardDepthFragment",MTL::PixelFormatInvalid);
    studio=render("studioVertex","studioFinish",hdrFormat,false,samples);
    studioGlass=render("studioVertex","studioWindows",hdrFormat,true,samples);
    cyclorama=render("fullVertex","studioBackdrop",hdrFormat,false,samples);
    hud=render("overlayVertex","overlayFragment",displayFormat,true);
#ifdef AUTODROMO_METAL3
    auto kernel=[&](const char* name) {
        auto* pipeline=device->newComputePipelineState(function(name).get(),&err);
        return adopt(pipeline,name,err);
    };
#else
    auto compute=NS::TransferPtr(MTL4::ComputePipelineDescriptor::alloc()->init());
    auto kernel=[&](const char* name) {
        compute->setLabel(label(name));
        compute->setComputeFunctionDescriptor(function(name).get());
        auto* pipeline=compiler->newComputePipelineState(compute.get(),nullptr,&err);
        return adopt(pipeline,name,err);
    };
#endif
    visibility=kernel("visibility");
    gather=kernel("gather");
    mip=kernel("probeMips");
    reduce=kernel("reduceMaterial");
    oddRows=kernel("reduceOddRows");
    convolve=kernel("convolveProbe");
    cloudDeck=kernel("integrateSky");
    cloudDepth=kernel("trackClouds");
    expose=kernel("accumulateLens");
    highlights=kernel("highlights");
    bloomX=kernel("bloomX");
    bloomY=kernel("bloomY");
    auto depth=NS::TransferPtr(MTL::DepthStencilDescriptor::alloc()->init());
    depth->setDepthCompareFunction(MTL::CompareFunctionLessEqual);
    depth->setDepthWriteEnabled(true);
    depthWrite=adopt(device->newDepthStencilState(depth.get()),"Depth write");
    depth->setDepthCompareFunction(MTL::CompareFunctionGreaterEqual);
    sceneWrite=adopt(device->newDepthStencilState(depth.get()),"Reverse Z write");
    depth->setDepthWriteEnabled(false);
    sceneRead=adopt(device->newDepthStencilState(depth.get()),"Reverse Z sky");
    depth->setDepthCompareFunction(MTL::CompareFunctionEqual);
    frontSurface=adopt(device->newDepthStencilState(depth.get()),"Replay front surface");
}
}
