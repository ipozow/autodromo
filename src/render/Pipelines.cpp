#include "Pipelines.hpp"
#include <string_view>
namespace autodromo {
Owned<MTL4::LibraryFunctionDescriptor> Pipelines::function(const char* entry) {
    auto fn=NS::TransferPtr(MTL4::LibraryFunctionDescriptor::alloc()->init());
    fn->setLibrary(library.get());
    fn->setName(label(entry));
    return fn;
}
Owned<MTL4::SpecializedFunctionDescriptor> Pipelines::specialize(const char* entry,bool motion,bool coverage,bool vehicle) {
    auto values=NS::TransferPtr(MTL::FunctionConstantValues::alloc()->init());
    values->setConstantValue(&motion,MTL::DataTypeBool,NS::UInteger(0));
    if(std::string_view(entry)=="surfaceFragment") {
        values->setConstantValue(&coverage,MTL::DataTypeBool,NS::UInteger(1));
        values->setConstantValue(&vehicle,MTL::DataTypeBool,NS::UInteger(2));
    }
    auto desc=NS::TransferPtr(MTL4::SpecializedFunctionDescriptor::alloc()->init());
    desc->setFunctionDescriptor(function(entry).get());
    desc->setConstantValues(values.get());
    return desc;
}
Owned<MTL::RenderPipelineState> Pipelines::render(const char* vs,const char* fs,MTL::PixelFormat format,
                                                  bool blend,unsigned samples,bool motion,bool coverage,bool vehicle) {
    auto desc=NS::TransferPtr(MTL4::RenderPipelineDescriptor::alloc()->init());
    desc->setLabel(label(fs));
    const std::string_view fragment=fs;
    if(std::string_view(vs)=="meshVertex" || std::string_view(vs)=="spectatorVertex")
        desc->setVertexFunctionDescriptor(specialize(vs,motion).get());
    else desc->setVertexFunctionDescriptor(function(vs).get());
    if(fragment=="surfaceFragment" || fragment=="skyFragment" || fragment=="resolveFragment" ||
       fragment=="glassFragment" || fragment=="wireFragment")
        desc->setFragmentFunctionDescriptor(specialize(fs,motion,coverage,vehicle).get());
    else desc->setFragmentFunctionDescriptor(function(fs).get());
    if(motion && format==hdrFormat) desc->colorAttachments()->object(1)->setPixelFormat(motionFormat);
    if(fragment=="ghostDepth") desc->colorAttachments()->object(0)->setWriteMask(MTL::ColorWriteMaskNone);
    if(motion && (fragment=="ghostDepth" || fragment=="ghostColor" || fragment=="wakeFragment" || fragment=="wireFragment"))
        desc->colorAttachments()->object(1)->setWriteMask(MTL::ColorWriteMaskNone);
    desc->setRasterSampleCount(samples);
    if(samples>1 && coverage)
        desc->setAlphaToCoverageState(MTL4::AlphaToCoverageStateEnabled);
    desc->setInputPrimitiveTopology(MTL::PrimitiveTopologyClassTriangle);
    if(format!=MTL::PixelFormatInvalid) {
        auto* target=desc->colorAttachments()->object(0);
        target->setPixelFormat(format);
        if(blend) {
            target->setBlendingState(MTL4::BlendStateEnabled);
            target->setSourceRGBBlendFactor(fragment=="glassFragment"?MTL::BlendFactorOne:MTL::BlendFactorSourceAlpha);
            target->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
            target->setSourceAlphaBlendFactor(MTL::BlendFactorOne);
            target->setDestinationAlphaBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
        }
    }
    NS::Error* error=nullptr;
    auto* state=compiler->newRenderPipelineState(desc.get(),nullptr,&error);
    return adopt(state,fs,error);
}
Pipelines::Pipelines(MTL::Device* device,const std::filesystem::path& path,unsigned samples) {
    NS::Error* err=nullptr;
    auto* lib=device->newLibrary(label(path.c_str()),&err);
    library=adopt(lib,"Race.metallib",err);
    auto config=NS::TransferPtr(MTL4::CompilerDescriptor::alloc()->init());
    auto* comp=device->newCompiler(config.get(),&err);
    compiler=adopt(comp,"MTL4Compiler",err);
    shadow=render("shadowVertex","shadowFragment",MTL::PixelFormatInvalid);
    reflection=render("probeVertex","probeFragment",hdrFormat);
    world=render("meshVertex","surfaceFragment",hdrFormat,false,samples);
    sky=render("fullVertex","skyFragment",hdrFormat,false,samples);
    resolve=render("fullVertex","resolveFragment",displayFormat);
    present=render("fullVertex","presentFragment",displayFormat);
    worldMotion=render("meshVertex","surfaceFragment",hdrFormat,false,samples,true);
    skyMotion=render("fullVertex","skyFragment",hdrFormat,false,samples,true);
    resolveMotion=render("fullVertex","resolveFragment",displayFormat,false,1,true);
    for(int i=0;i<2;++i) {
        crowd[i]=render("spectatorVertex","surfaceFragment",hdrFormat,false,samples,i!=0);
        coupe[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,false,true);
        deck[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,true,true);
        masked[i]=render("meshVertex","surfaceFragment",hdrFormat,false,samples,i!=0,true);
        wire[i]=render("meshVertex","wireFragment",hdrFormat,true,samples,i!=0);
        trails[i]=render("wakeVertex","wakeFragment",hdrFormat,true,samples,i!=0);
        windows[i]=render("meshVertex","glassFragment",hdrFormat,true,samples,i!=0);
        ghostDepth[i]=render("ghostVertex","ghostDepth",hdrFormat,false,samples,i!=0);
        ghostColor[i]=render("ghostVertex","ghostColor",hdrFormat,true,samples,i!=0);
    }
    studio=render("studioVertex","studioFinish",hdrFormat,false,samples);
    studioGlass=render("studioVertex","studioWindows",hdrFormat,true,samples);
    cyclorama=render("fullVertex","studioBackdrop",hdrFormat,false,samples);
    hud=render("overlayVertex","overlayFragment",displayFormat,true);
    auto compute=NS::TransferPtr(MTL4::ComputePipelineDescriptor::alloc()->init());
    auto kernel=[&](const char* name) {
        compute->setLabel(label(name));
        compute->setComputeFunctionDescriptor(function(name).get());
        auto* pipeline=compiler->newComputePipelineState(compute.get(),nullptr,&err);
        return adopt(pipeline,name,err);
    };
    visibility=kernel("visibility");
    gather=kernel("gather");
    convolve=kernel("convolveProbe");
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
