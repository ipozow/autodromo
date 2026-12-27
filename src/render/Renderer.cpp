#include "Renderer.hpp"
#include "world/Ambient.hpp"
#include "Pipelines.hpp"
#include "Filtering.hpp"
#include "PassTimer.hpp"
#include "Coverage.hpp"
#include "Guidance.hpp"
#include "Hud.hpp"
#include "Capture.hpp"
#include "Spatial.hpp"
#include "core/Jobs.hpp"
#include "world/Scenery.hpp"
#include "world/RivalGeometry.hpp"
#include "world/Textures.hpp"
#include "world/Specular.hpp"
#include "world/Foliage.hpp"
#include <MetalFX/MetalFX.hpp>
#include <dispatch/dispatch.h>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <tuple>
#include <cstring>

namespace autodromo {
namespace {
constexpr unsigned ringSize=3,shadowSize=SunPixels;
constexpr auto targetRead=MTL::TextureUsageRenderTarget|MTL::TextureUsageShaderRead;
constexpr auto both=MTL::RenderStageVertex|MTL::RenderStageFragment;
using Indirect=MTL::DrawIndexedPrimitivesIndirectArguments;
struct DrawGroup { Indirect args; U32 visible; };
struct CopyRun { U32 first,count,dest; };
static_assert(sizeof(DrawGroup)==24 && sizeof(CopyRun)==12 && sizeof(CoverageLayout)==28);
using Texture=Owned<MTL::Texture>;
using Buffer=Owned<MTL::Buffer>;
using Encoder=MTL4::RenderCommandEncoder;

struct GpuMesh {
    Buffer vertices,indices;
    U32 count{};
    void upload(MTL::Device* gpu,MTL::ResidencySet* set,const Mesh& mesh) {
        count=U32(mesh.indices.size());
        vertices=adopt(gpu->newBuffer(mesh.vertices.data(),mesh.vertices.size()*sizeof(Vertex),MTL::ResourceStorageModeShared),"Vertices");
        indices=adopt(gpu->newBuffer(mesh.indices.data(),mesh.indices.size()*sizeof(U32),MTL::ResourceStorageModeShared),"Indices");
        set->addAllocation(vertices.get());
        set->addAllocation(indices.get());
    }
};
struct Feedback {
    dispatch_semaphore_t semaphore=dispatch_semaphore_create(0);
    double duration{};
    std::string error;
    ~Feedback() {dispatch_release(semaphore);}
};
// A different uniform range per car, camera and in-flight frame. The cars
// share the resident body and material assets; no vertex data is copied.
constexpr size_t rivalStride=(sizeof(FrameData)+255)&~size_t(255);
struct Viewport {
    Buffer uniform,draws,runs,ghost,traffic;
    std::array<bool,rivals> visible{},casts{};
    std::array<IndexRange,rivals> detail{};
    std::array<Car,rivals> models{};
    bool fullGrid{};
    auto address(unsigned i) const {return traffic->gpuAddress()+rivalStride*i;}
    const FrameData& opponent(unsigned i) const {
        return *reinterpret_cast<const FrameData*>(static_cast<const std::byte*>(traffic->contents())+rivalStride*i);
    }
    Texture color,multisample,depth;
    bool active{},showGhost{};
};
struct CarMesh {
    GpuMesh mesh;
    U32 exteriorCount{},glassCount{},deckStart{};
    RivalGeometry lod;
    IndexRange frit;
};
struct VehicleAsset {
    Mesh data;
    U32 total{},exterior{},deck{};
    RivalGeometry lod;
    IndexRange frit;
    explicit VehicleAsset(const std::filesystem::path& path):data(Mesh::load(path)) {
        total=U32(data.indices.size());
        exterior=data.cabinFirst?data.cabinFirst:total;
        // Reuse the rows of glazing touching the enamel band (v=.305-.34).
        // The glass is baked in row order. No duplicate indices or vertices.
        for(U32 i=0;i<data.glassCount;i+=3) {
            auto v=[&](U32 j){return data.vertices[data.indices[i+j]].v;};
            if(std::max({v(0),v(1),v(2)})<.30f || std::min({v(0),v(1),v(2)})>.34f) continue;
            if(!frit.count) frit.first=i;
            frit.count=i+3-frit.first;
        }
        deck=splitCoverage(data,data.glassCount,exterior-data.glassCount);
        lod=RivalGeometry::append(data);
    }
};
struct Slot {
    Car model{Car::bruma};
    Owned<MTL4::CommandAllocator> allocator;
    Owned<MTL4::ArgumentTable> args;
    Owned<MTL4::CommitOptions> options;
    Owned<MTL::ResidencySet> targetSet;
    std::shared_ptr<Feedback> feedback;
    Viewport main,rear,inset;
    std::array<Viewport,2> door;
    bool wing(const Viewport& v) const {return &v==&door[0] || &v==&door[1];}
    bool mirror(const Viewport& v) const {return &v==&rear || wing(v);}
    Buffer overlay,trails,irradiance;
    unsigned segmentCount{};
    Texture shadow,carShadow,reflection,reflectionDepth,perceptual,upscaled,offscreen;
    Texture velocity,velocityMSAA,highlights,scratch;
    Texture wetCars,wetDepth;
    CubeLevels reflectionLevels;
    Texture dashboard,dashboardDepth;
    Owned<MTL4FX::SpatialScaler> fx;
    Owned<MTL::Fence> fxFence;
    Owned<MTL4::RenderPassDescriptor> pass;
    Sample sample;
    PassTimer timer;
    V3 probe{0,-10000,0};
    V4 openings{}; // Approximate chassis angles and whether the cabin is in use.
    unsigned reflected{},lamps{};
    Car reflectedCar{};
    Weather reflectedWeather{Weather::dry};
    float reflectedTime{};
    bool reflectedMixed{};
    std::array<V4,rivals> nearby{}; // centre in world space, heading
    std::array<Damage,rivals> dents{};
    bool pending{},cabin{},blur{};
    unsigned iw{},ih{},ow{},oh{};
};
// Each in-flight frame owns its local cube. A pass, a car braking or a
// restart can change it even while the player is standing still.
bool refreshProbe(Slot& slot,const Request& req,V3 position) {
    if(req.showroom()) return false;
    bool refresh=simd_distance_squared(slot.probe,position)>square(.22f) || slot.reflectedWeather!=req.session.weather;
    // A stationary driver can enter the car, or turn in a slide. The
    // incoming field is in world space but the three openings rotate.
    const auto& pose=req.pose;
    V4 openings=req.camera==Camera::cabin?
        V4{pose.heading,pose.roadRoll+pose.roll,pose.roadPitch+pose.pitch,1}:V4{};
    refresh|=simd_distance_squared(openings,slot.openings)>square(.015f);
    slot.reflectedWeather=req.session.weather;
    // Cloud advection follows simulation time, even in a stationary car.
    if(req.session.weather!=Weather::dry) refresh|=req.time!=slot.reflectedTime;
    slot.reflectedTime=req.time;
    unsigned mask=0,lamps=0;
    static_assert(rivals*2<=32);
    std::array<V4,rivals> current{};
    if(req.race.active()) for(unsigned i=0;i<rivals;++i) {
        const auto& p=req.race.opponents[i];
        auto center=xz(p.position,p.height+.68f);
        if(simd_distance_squared(center,position)>square(32.f)) continue;
        mask|=1u<<i;
        if(brakeLampsOn(p.brake)) lamps|=1u<<i;
        if(p.gear<0) lamps|=1u<<(i+rivals);
        if(slot.dents[i]!=p.damage) {
            slot.dents[i]=p.damage;
            refresh=true;
        }
        current[i]=vec4(center,p.heading);
        refresh|=simd_distance_squared(xyz(slot.nearby[i]),center)>square(.16f) ||
                 std::abs(p.heading-slot.nearby[i].w)>.045f;
    }
    if(!refresh && slot.reflected==mask && slot.lamps==lamps &&
        (!mask || (slot.reflectedCar==req.car && slot.reflectedMixed==req.race.mixed))) return false;
    slot.probe=position;
    slot.openings=openings;
    slot.reflected=mask;
    slot.lamps=lamps;
    slot.nearby=current;
    slot.reflectedCar=req.car;
    slot.reflectedMixed=req.race.mixed;
    return true;
}
Owned<MTL::ResidencySet> residency(MTL::Device* gpu,const char* name) {
    auto d=NS::TransferPtr(MTL::ResidencySetDescriptor::alloc()->init());
    d->setLabel(label(name));
    NS::Error* error=nullptr;
    auto* set=gpu->newResidencySet(d.get(),&error);
    return adopt(set,name,error);
}
Texture texture(MTL::Device* gpu,MTL::ResidencySet* set,unsigned width,unsigned height,
                MTL::PixelFormat format,MTL::TextureUsage usage,const char* name,
                MTL::StorageMode storage=MTL::StorageModePrivate,
                MTL::TextureType type=MTL::TextureType2D,unsigned levels=1,unsigned samples=1) {
    auto d=NS::TransferPtr(MTL::TextureDescriptor::alloc()->init());
    d->setTextureType(samples>1?MTL::TextureType2DMultisample:type);
    d->setSampleCount(samples);
    d->setPixelFormat(format);
    d->setWidth(width);
    d->setHeight(height);
    d->setStorageMode(storage);
    d->setUsage(usage);
    d->setMipmapLevelCount(levels);
    if (type==MTL::TextureType2DArray) d->setArrayLength(6);
    auto result=adopt(gpu->newTexture(d.get()),name);
    result->setLabel(label(name));
    if(storage!=MTL::StorageModeMemoryless) set->addAllocation(result.get());
    return result;
}
void fill(MTL::Texture* tex,const void* data,unsigned pixelSize) {
    auto size=MTL::Region::Make2D(0,0,tex->width(),tex->height());
    tex->replaceRegion(size,0,data,tex->width()*pixelSize);
}
void waitEvent(MTL::SharedEvent* event,std::uint64_t id) {
    if(!event->waitUntilSignaledValue(id,15000)) throw std::runtime_error("Metal 4 no completó el evento en 15 s");
}
Encoder* begin(MTL4::CommandBuffer* cmd,Slot& slot,MTL::Texture* target,MTL::Texture* depth,
               unsigned layers=1,bool keepDepth=false,MTL::Texture* resolve=nullptr,bool blur=false,bool reverse=false) {
    auto* pass=slot.pass.get();
    auto* attachment=pass->colorAttachments()->object(0);
    attachment->setTexture(target);
    attachment->setResolveTexture(resolve);
    attachment->setLoadAction(target ? MTL::LoadActionClear : MTL::LoadActionDontCare);
    attachment->setClearColor(MTL::ClearColor::Make(0,0,0,0));
    attachment->setStoreAction(resolve?MTL::StoreActionMultisampleResolve:(target?MTL::StoreActionStore:MTL::StoreActionDontCare));
    auto* motion=pass->colorAttachments()->object(1);
    motion->setTexture(blur?(resolve?slot.velocityMSAA:slot.velocity).get():nullptr);
    motion->setResolveTexture(blur && resolve ? slot.velocity.get():nullptr);
    motion->setLoadAction(blur?MTL::LoadActionClear:MTL::LoadActionDontCare);
    motion->setClearColor(MTL::ClearColor::Make(0,0,0,0));
    motion->setStoreAction(blur?(resolve?MTL::StoreActionMultisampleResolve:MTL::StoreActionStore):MTL::StoreActionDontCare);
    pass->depthAttachment()->setTexture(depth);
    pass->depthAttachment()->setClearDepth(reverse?0.:1.);
    pass->depthAttachment()->setLoadAction(depth ? MTL::LoadActionClear : MTL::LoadActionDontCare);
    pass->depthAttachment()->setStoreAction(keepDepth ? MTL::StoreActionStore : MTL::StoreActionDontCare);
    pass->setRenderTargetArrayLength(layers);
    auto* tex=target?target:depth;
    pass->setRenderTargetWidth(tex->width());
    pass->setRenderTargetHeight(tex->height());
    auto* encoder=cmd->renderCommandEncoder(pass);
    if (!encoder) throw std::runtime_error("No se pudo comenzar el pase de Metal 4");
    encoder->setViewport(MTL::Viewport{0,0,double(tex->width()),double(tex->height()),0,1});
    return encoder;
}
void bind(Encoder* enc,Slot& slot,MTL::Buffer* vertices) {
    slot.args->setAddress(vertices->gpuAddress(),0);
    enc->setArgumentTable(slot.args.get(),both);
}
void drawRange(Encoder* enc,Slot& slot,const GpuMesh& mesh,U32 first,U32 count,U32 instances=1,U32 firstInstance=0) {
    auto offset=std::size_t(first)*sizeof(U32);
    enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,count,MTL::IndexTypeUInt32,
                              mesh.indices->gpuAddress()+offset,mesh.indices->length()-offset,instances,0,firstInstance);
    ++slot.sample.draws;
    slot.sample.triangles+=count/3*instances;
}
M4 fitLight(V3 sun,const Track& track) {
    auto light=lookAt(sun*3500.f,V3{0,0,0});
    auto lo=V2{9999,9999},hi=-lo;
    for(auto& st:track.stations()) {
        auto p=light*vec4(st.world(),1);
        V2 uv{p.x,p.y};
        lo=simd_min(lo,uv); hi=simd_max(hi,uv);
    }
    V2 origin=(lo+hi)*.5f,width=(hi-lo)*.5f+(track.elevated()?370.f:215.f);
    light.columns[3].x-=origin.x;
    light.columns[3].y-=origin.y;
    return ortho(width.x,width.y,1,7000)*light;
}
}

struct Renderer::Impl {
    Owned<MTL::Device> gpu;
    Capabilities caps;
    const Track& track;
    Owned<MTL4::CommandQueue> queue;
    Owned<MTL4::CommandBuffer> commands;
    Owned<MTL::SharedEvent> event;
    Owned<MTL::ResidencySet> resources;
    std::unique_ptr<Pipelines> pipes;
    Atmosphere atmosphere;
    Light lighting{};
    Atlas fonts;
    GpuMesh world,person;
    Buffer spectators;
    std::vector<SeatingBlock> stands;
    std::array<CrowdMesh::Range,3> audienceMesh{};
    std::array<CarMesh,cars.size()> vehicles;
    std::array<Texture,cars.size()> banners;
    CoverageLayout groups{};
    CoverageLayout cameraGroups{};
    std::vector<Batch> batches;
    LocalLightRanges lightRanges;
    Buffer batchBuffer,layout,compact,terrain;
    V4 terrainLimits{};
    Texture sky,noise,atlas,lcd,trees,mountains,staticShadow,land,response;
    M4 staticLight{};
    std::array<Texture,RoadTextures::count> surfaces;
    std::array<Slot,ringSize> slots;
    SpatialCache<ringSize> scalers;
    Metrics perf;
    std::uint64_t counter{};
    unsigned thermal{},samples{};
    bool allowSpatial{},checkGather{};
    double footprint{},gpuMiB{};
    int lastSegment{-1};
    std::optional<Guidance> guidance;
    Impl(MTL::Device* d,const Track& t,const std::filesystem::path& path,unsigned capacity,unsigned sampleCount,Light light);
    void setup(Slot& slot);
    void resize(Slot& slot,const Request& req,bool offscreen);
    void finish(Slot& slot);
    void drain();
    void draw(const Request& req,CA::MetalDrawable* drawable);
    void illumination(Slot& slot,const FrameData& frame,bool updateProbe);
    void studioShadows(Slot& slot);
    void wetVehicles(Slot& slot);
    void dashReflection(Slot& slot);
    void scene(Slot& slot,Viewport& view);
    void showroom(Slot& slot);
    void bloom(Slot& slot);
    void composite(Slot& slot,MTL::Texture* target,unsigned uiCount);
};
Renderer::Impl::Impl(MTL::Device* d,const Track& t,const std::filesystem::path& path,unsigned capacity,unsigned sampleCount,Light light)
:gpu(NS::RetainPtr(d)),caps(queryDevice(d)),track(t) {
    if(!caps.ready()) throw std::runtime_error("La aplicación requiere Apple Silicon con Metal 4");
    // On macOS 26.6.2 the debug encoder can throw an Objective-C exception in
    // MTL4FXSpatialScaler (globalTraceObjectID). Keep the validation path usable.
    const char* debug=std::getenv("MTL_DEBUG_LAYER");
    checkGather=debug && std::strcmp(debug,"1")==0;
    allowSpatial=caps.spatial && !checkGather;
    if(caps.spatial && !allowSpatial)
        std::fprintf(stderr,"Validación de Metal activa. Escalado MSL en lugar de MetalFX.\n");
    samples=d->supportsTextureSampleCount(sampleCount)?sampleCount:1;
    std::printf("World MSAA %ux | memoryless depth\n",samples);
    perf.record(capacity);
    std::array<std::future<VehicleAsset>,cars.size()> models;
    for(auto id:cars)
        models[unsigned(id)]=assetJob([file=path/spec(id).asset]{return VehicleAsset(file);});
    auto surroundings=assetJob([circuit=t,path]{
        auto scene=buildScenery(circuit,path);
        if(circuit.elevated()) loadAmbient(path/(circuit.spa()?belgianAmbient:ambientAsset),scene.mesh);
        return scene;
    });
    auto sun=assetJob([path,light]{return skyFor(path,light);});
    auto factors=assetJob([]{return &SpecularTable::shared();});
    auto maps=assetJob([path]{return RoadTextures::load(path);});
    auto forest=assetJob([]{return Foliage::grow();});
    auto asphalt=assetJob([]{return buildNoise();});
    auto typography=assetJob([mount=t.mountain(),spa=t.spa()]{
        auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
        std::array<Mask,cars.size()> signs;
        for(auto id:cars) signs[unsigned(id)]=Atlas::banner(mount,id,spa);
        return std::tuple{Atlas::build(),std::move(signs),Atlas::instruments()};
    });
    queue=adopt(d->newMTL4CommandQueue(),"Queue");
    commands=adopt(d->newCommandBuffer(),"Commands");
    event=adopt(d->newSharedEvent(),"SharedEvent");
    resources=residency(d,"Autodromo permanent resources");
    pipes=std::make_unique<Pipelines>(d,path/"Race.metallib",samples);
    for(auto id:cars) {
        auto& [car,exteriorCount,glassCount,deckStart,lod,frit]=vehicles[unsigned(id)];
        auto model=models[unsigned(id)].get();
        glassCount=model.data.glassCount;
        exteriorCount=model.exterior;
        deckStart=model.deck;
        lod=model.lod;
        frit=model.frit;
        car.upload(d,resources.get(),model.data);
        car.count=model.total;
    }
    U32 ridgeFirst,ridgeCount;
    {
        auto trackData=surroundings.get();
        ridgeFirst=trackData.firstRidge;
        ridgeCount=trackData.ridgeIndices;
        if(!trackData.reflectance.empty()) {
            land=texture(d,resources.get(),fieldWidth,fieldHeight,MTL::PixelFormatRGBA8Unorm,
                         MTL::TextureUsageShaderRead|MTL::TextureUsageShaderWrite,"Bathurst reflectance / NDVI",MTL::StorageModeShared,
                         MTL::TextureType2D,11);
            fill(land.get(),trackData.reflectance.data(),4);
        }
        const auto& cover=trackData.terrain;
        if(!cover.cells.empty()) {
            terrainLimits=cover.limits;
            terrain=adopt(d->newBuffer(cover.cells.data(),cover.cells.size()*sizeof(V4),
                                       MTL::ResourceStorageModeShared),"Terrain visibility");
            resources->addAllocation(terrain.get());
        }
        groups=groupCoverage(trackData);
        CameraBounds culling(trackData,groups);
        cameraGroups=culling.layout;
        world.upload(d,resources.get(),trackData.mesh);
        if(!trackData.audience.seats.empty()) {
            CrowdMesh figure;
            person.upload(d,resources.get(),figure.mesh);
            audienceMesh=figure.level;
            stands=std::move(trackData.audience.blocks);
            auto& chairs=trackData.audience.seats;
            spectators=adopt(d->newBuffer(chairs.data(),chairs.size()*sizeof(Spectator),
                                        MTL::ResourceStorageModeShared),"Grandstand seats");
            resources->addAllocation(spectators.get());
        }
        batches=std::move(trackData.batches);
        lightRanges.bind(std::span(batches).first(groups.first[WireWorld]));
        batchBuffer=adopt(d->newBuffer(culling.ranges.data(),culling.ranges.size()*sizeof(VisibilityRange),
                                       MTL::ResourceStorageModeShared),"Camera bounds");
        resources->addAllocation(batchBuffer.get());
        layout=adopt(d->newBuffer(&cameraGroups,sizeof(cameraGroups),MTL::ResourceStorageModeShared),"Coverage split");
        resources->addAllocation(layout.get());
        // Transient GPU-only stream. The queue barriers in scene() protect
        // reuse across views and frame slots on this single Metal 4 queue.
        compact=adopt(d->newBuffer(world.indices->length(),MTL::ResourceStorageModePrivate),"Visible world");
        resources->addAllocation(compact.get());
    }
    atmosphere=sun.get();
    lighting=light;
    auto upload=[&](unsigned w,unsigned h,const char* name,MTL::PixelFormat fmt,
                    const void* data,unsigned stride,unsigned mips=1){
        MTL::TextureUsage usage=MTL::TextureUsageShaderRead;
        if(mips>1) usage|=MTL::TextureUsageShaderWrite;
        auto tex=texture(d,resources.get(),w,h,fmt,usage,name,
                         MTL::StorageModeShared,MTL::TextureType2D,mips);
        fill(tex.get(),data,stride);
        return tex;
    };
    response=upload(SpecularTable::side,SpecularTable::side,"GGX directional albedo",
                    MTL::PixelFormatRG16Float,factors.get()->texels.data(),sizeof(simd_half2));
    sky=upload(atmosphere.imageWidth,atmosphere.imageHeight,"Daylight",hdrFormat,atmosphere.sky.data(),8);
    atmosphere.sky={};
    trees=upload(Foliage::width,Foliage::height,"Crowns",MTL::PixelFormatRGBA8Unorm,forest.get().cells.data(),4,8);
    noise=upload(Noise::size,Noise::size,"Road / terrain",MTL::PixelFormatRGBA8Unorm,asphalt.get().data.data(),4,10);
    {
        constexpr const char* names[]={"Asphalt","Normal + roughness","Macroscopic wear","Gravel","Grasses","Concrete",
                                       "Rock face","Cliff normal","Painted wall"};
        static_assert(std::size(names)==RoadTextures::count);
        auto textures=maps.get();
        for(unsigned i=0;i<surfaces.size();++i) {
            auto format=i==1 || i==7?MTL::PixelFormatRGBA8Unorm:MTL::PixelFormatRGBA8Unorm_sRGB;
            surfaces[i]=upload(RoadTextures::side,RoadTextures::side,names[i],format,textures.channels[i].data(),4,11);
        }
    }
    auto [fontData,signs,display]=typography.get();
    fonts=std::move(fontData);
    atlas=upload(fonts.mask.width,fonts.mask.height,"Glyphs",MTL::PixelFormatR8Unorm,fonts.mask.pixels.data(),1);
    for(auto id:cars) {
        const auto& sign=signs[unsigned(id)];
        banners[unsigned(id)]=upload(sign.width,sign.height,"Sign",MTL::PixelFormatR8Unorm,sign.pixels.data(),1,8);
    }
    lcd=upload(display.width,display.height,"Timing display",MTL::PixelFormatR8Unorm,display.pixels.data(),1,6);
    fonts.mask.pixels={};
    mountains=texture(d,resources.get(),ProbeExtent,ProbeExtent,hdrFormat,targetRead|MTL::TextureUsageShaderWrite,"Distant ridges",
                      MTL::StorageModePrivate,MTL::TextureTypeCube,ProbeLevels);
    staticLight=fitLight(atmosphere.sun,track);
    unsigned mapSide=track.elevated()?4096:2048;
    staticShadow=texture(d,resources.get(),mapSide,mapSide,depthFormat,targetRead,"Fixed daylight");
    for(auto& slot:slots) setup(slot);
    resources->commit();
    queue->addResidencySet(resources.get());
    commands->beginCommandBuffer(slots[0].allocator.get());
    auto* initPass=commands->computeCommandEncoder();
    MaterialLevels levels;
    auto filter=[&](MTL::Texture* map){levels.encode(initPass,slots.front().args.get(),*pipes,map);};
    filter(trees.get());
    for(auto& banner:banners) filter(banner.get());
    filter(lcd.get());
    filter(noise.get());
    if(land) filter(land.get());
    for(auto& tex:surfaces) filter(tex.get());
    initPass->endEncoding();
    // The surrounding ridges and solar direction stay fixed for this session.
    // Capture them once. The moving local cube only needs nearby objects.
    auto& slot=slots.front();
    FrameData vista{};
    vista.lightVP=staticLight;
    vista.model[Static]=matrix_identity_float4x4;
    vista.sun=vec4(atmosphere.sun,track.mountain()?1.f:track.spa()?.73f:0.f);
    vista.direct=vec4(atmosphere.direct,0);
    vista.sky=vec4(atmosphere.diffuse,atmosphere.skyShift);
    vista.probe={180.f,3.f,0,0};
    if(track.mountain()) vista.probe={-10.f,112.f,1190.f,0};
    if(track.spa()) vista.probe={153.f,90.f,-64.f,0};
    std::memcpy(slot.main.uniform->contents(),&vista,sizeof(vista));
    auto* distant=begin(commands.get(),slot,mountains.get(),slot.reflectionDepth.get(),6);
    distant->barrierAfterQueueStages(MTL::StageDispatch,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    distant->setDepthStencilState(pipes->depthWrite.get());
    distant->setRenderPipelineState(pipes->reflection.get());
    slot.args->setAddress(slot.main.uniform->gpuAddress(),1);
    slot.args->setTexture(trees->gpuResourceID(),11);
    bind(distant,slot,world.vertices.get());
    drawRange(distant,slot,world,ridgeFirst,ridgeCount,6);
    distant->endEncoding();
    auto* ridges=commands->computeCommandEncoder();
    CubeLevels mountainLevels;
    mountainLevels.bind(mountains.get());
    mountainLevels.encode(ridges,slot.args.get(),*pipes);
    ridges->endEncoding();
    // Static cascade. Bake at session load and reuse it behind the finer,
    // car-centred shadow. The replay is absent from both light passes.
    auto* distantSun=begin(commands.get(),slot,nullptr,staticShadow.get(),1,true);
    distantSun->barrierAfterQueueStages(MTL::StageDispatch,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    distantSun->setRenderPipelineState(pipes->shadow.get());
    distantSun->setDepthStencilState(pipes->depthWrite.get());
    distantSun->setDepthBias(.000018f,1.02f,.00036f);
    slot.args->setTexture(sky->gpuResourceID(),0);
    slot.args->setTexture(noise->gpuResourceID(),1);
    bind(distantSun,slot,world.vertices.get());
    for(const auto& b:std::span(batches).first(groups.first[WireWorld])) {
        if(b.minDistance==0 && b.sphere.w<400.f)
            drawRange(distantSun,slot,world,b.first,b.count);
    }
    distantSun->endEncoding();
    commands->endCommandBuffer();
    auto* buffer=commands.get();
    queue->commit(&buffer,1);
    queue->signalEvent(event.get(),1);
    waitEvent(event.get(),1);
}
void Renderer::Impl::setup(Slot& slot) {
    auto* d=gpu.get();
    slot.allocator=adopt(d->newCommandAllocator(),"Command allocator");
    auto desc=NS::TransferPtr(MTL4::ArgumentTableDescriptor::alloc()->init());
    desc->setMaxBufferBindCount(6);
    desc->setMaxTextureBindCount(26);
    desc->setInitializeBindings(true);
    NS::Error* error=nullptr;
    auto* table=d->newArgumentTable(desc.get(),&error);
    slot.args=adopt(table,"Argument table",error);
    slot.targetSet=residency(d,"Frame surfaces");
    slot.pass=NS::TransferPtr(MTL4::RenderPassDescriptor::alloc()->init());
    slot.feedback=std::make_shared<Feedback>();
    auto buffer=[&](std::size_t bytes,const char* name) {
        auto result=adopt(d->newBuffer(bytes,MTL::ResourceStorageModeShared),name);
        result->setLabel(label(name));
        resources->addAllocation(result.get());
        return result;
    };
    auto camera=[&](Viewport& view,const char* name,unsigned width=0,unsigned height=0) {
        view.uniform=buffer(sizeof(FrameData),name);
        if(&view!=&slot.inset) view.traffic=buffer(rivalStride*rivals,"Opponent transforms");
        view.ghost=buffer(sizeof(GhostData),"Ghost");
        view.draws=buffer(WorldGroups*sizeof(DrawGroup),"Camera visibility");
        view.runs=buffer(cameraGroups.first[WorldGroups]*sizeof(CopyRun),"Visible batches");
        if(!width) return; // Main camera follows render resolution.
        view.color=texture(d,resources.get(),width,height,hdrFormat,targetRead,name);
        view.depth=texture(d,resources.get(),width,height,depthFormat,MTL::TextureUsageRenderTarget,
                           "Camera depth",MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
        if(samples>1) view.multisample=texture(d,resources.get(),width,height,hdrFormat,
            MTL::TextureUsageRenderTarget,"Camera MSAA",MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
    };
    camera(slot.main,"Frame");
    camera(slot.rear,"Mirror",mirrorWidth,mirrorHeight);
    camera(slot.door[0],"Left door mirror",doorWidth,doorHeight);
    camera(slot.door[1],"Right door mirror",doorWidth,doorHeight);
    camera(slot.inset,"Corner replay",cornerWidth,cornerHeight);
    slot.trails=buffer(sizeof(TireTrail::Segment)*TireTrail::maxSegments*fieldSize,"Tyre tracks and spray");
    slot.irradiance=buffer(sizeof(Irradiance),"Local diffuse lighting");
    slot.overlay=buffer(maxHudVertices*sizeof(OverlayVertex),"Telemetry");
    slot.shadow=texture(d,resources.get(),shadowSize,shadowSize,depthFormat,targetRead,"Sun map");
    slot.carShadow=texture(d,resources.get(),CarSunPixels,CarSunPixels,depthFormat,targetRead,"Driver and chassis sun map");
    slot.dashboard=texture(d,resources.get(),448,288,hdrFormat,targetRead,"Dashboard reflection and height");
    slot.dashboardDepth=texture(d,resources.get(),448,288,depthFormat,MTL::TextureUsageRenderTarget,
                                "Dashboard depth",MTL::StorageModeMemoryless);
    slot.reflection=texture(d,resources.get(),ProbeExtent,ProbeExtent,hdrFormat,targetRead|MTL::TextureUsageShaderWrite,"Car reflections",
                            MTL::StorageModePrivate,MTL::TextureTypeCube,ProbeLevels);
    slot.reflectionLevels.bind(slot.reflection.get());
    slot.reflectionDepth=texture(d,resources.get(),ProbeExtent,ProbeExtent,depthFormat,MTL::TextureUsageRenderTarget,
                                 "Probe depth",MTL::StorageModeMemoryless,MTL::TextureType2DArray);
}

void Renderer::Impl::resize(Slot& s,const Request& req,bool offscreen) {
    unsigned iw=std::max(1U,unsigned(std::lround(req.width*req.scale)));
    unsigned ih=std::max(1U,unsigned(std::lround(req.height*req.scale)));
    bool useFX=req.useFX && !req.preferMSL && allowSpatial && iw<req.width && ih<req.height;
    MTL4FX::SpatialScaler* fx=nullptr;
    if(useFX) fx=scalers.acquire(gpu.get(),pipes->compiler.get(),{iw,ih,req.width,req.height},
                                counter%ringSize,offscreen);
    else scalers.clear();
    const bool wet=req.session.weather!=Weather::dry;
    if(s.iw==iw && s.ih==ih && s.ow==req.width && s.oh==req.height && bool(s.wetCars)==wet &&
       bool(s.offscreen)==offscreen && s.fx.get()==fx && bool(s.velocity)==req.motion &&
       bool(s.highlights)==req.bloom) return;
    s.targetSet->removeAllAllocations();
    s.fx.reset();s.fxFence.reset();s.upscaled.reset();s.perceptual.reset();s.offscreen.reset();
    s.velocity.reset();s.velocityMSAA.reset();
    s.highlights.reset();s.scratch.reset();
    s.wetCars.reset();s.wetDepth.reset();
    auto* set=s.targetSet.get();
    auto* d=gpu.get();
    if(fx) {
        s.fx=NS::RetainPtr(fx);
        s.perceptual=texture(d,set,iw,ih,displayFormat,MTL::TextureUsageRenderTarget|s.fx->colorTextureUsage(),
                             "MetalFX sRGB input");
        s.upscaled=texture(d,set,req.width,req.height,displayFormat,
                           MTL::TextureUsageShaderRead|s.fx->outputTextureUsage(),"MetalFX output");
        s.fxFence=adopt(d->newFence(),"MetalFX fence");
        s.fx->setFence(s.fxFence.get());
        s.fx->setColorTexture(s.perceptual.get());
        s.fx->setOutputTexture(s.upscaled.get());
    }
    s.main.color=texture(d,set,iw,ih,hdrFormat,targetRead,"Linear scene");
    if(wet) {
        const unsigned rate=std::max(3U,(iw+1023)/1024);
        const unsigned w=(iw+rate-1)/rate,h=(ih+rate-1)/rate;
        s.wetCars=texture(d,set,w,h,hdrFormat,targetRead,"Cars reflected in tarmac");
        s.wetDepth=texture(d,set,w,h,depthFormat,MTL::TextureUsageRenderTarget,
                            "Wet reflection depth",MTL::StorageModeMemoryless);
    }
    if(req.bloom) {
        auto surface=[&](const char* name) {
            return texture(d,set,(iw+3)/4,(ih+3)/4,hdrFormat,
                           MTL::TextureUsageShaderRead|MTL::TextureUsageShaderWrite,name);
        };
        s.highlights=surface("HDR highlights");
        s.scratch=surface("Horizontal scatter");
    }
    if(samples>1) s.main.multisample=texture(d,set,iw,ih,hdrFormat,MTL::TextureUsageRenderTarget,
                                         "Tile MSAA",MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
    s.main.depth=texture(d,set,iw,ih,depthFormat,MTL::TextureUsageRenderTarget,"Tile depth",
                    MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
    if(req.motion) {
        s.velocity=texture(d,set,iw,ih,motionFormat,targetRead,"Shutter velocity");
        if(samples>1) s.velocityMSAA=texture(d,set,iw,ih,motionFormat,MTL::TextureUsageRenderTarget,
                                      "Tile velocity",MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
    }
    if(offscreen) s.offscreen=texture(d,set,req.width,req.height,displayFormat,MTL::TextureUsageRenderTarget,
                                      "Offscreen",MTL::StorageModeShared);
    set->commit();
    s.iw=iw; s.ih=ih; s.ow=req.width; s.oh=req.height;
}
void Renderer::Impl::finish(Slot& s) {
    if(!s.pending) return;
    waitEvent(event.get(),s.sample.id+1);
    auto fb=s.feedback;
    if(dispatch_semaphore_wait(fb->semaphore,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)))
        throw std::runtime_error("Sin respuesta de MTL4CommitFeedback");
    s.pending=false;
    if(!fb->error.empty()) throw std::runtime_error(fb->error);
    s.sample.gpuMs=fb->duration;
    s.timer.resolve(s.sample);
    for(auto* view:{&s.main,&s.rear,&s.door[0],&s.door[1],&s.inset}) {
        if(!view->active) continue;
        auto* draws=static_cast<const DrawGroup*>(view->draws->contents());
        if(checkGather) {
            auto* runs=static_cast<const CopyRun*>(view->runs->contents());
            auto* ranges=static_cast<const VisibilityRange*>(batchBuffer->contents());
            U32 base=0;
            for(unsigned pass=0;pass<WorldGroups;++pass) {
                if(base!=groups.base[pass]) throw std::runtime_error("Origen de grupo incorrecto");
                U32 cursor=base,count=0;
                for(size_t i=cameraGroups.first[pass];i<cameraGroups.first[pass+1];++i) {
                    auto& r=runs[i];
                    auto& b=ranges[i].source;
                    if(r.first!=b.first || r.dest!=cursor || (r.count && r.count!=b.count))
                        throw std::runtime_error("Rango de índices no contiguo");
                    cursor+=r.count;
                    count+=r.count>0;
                    base+=b.count;
                }
                auto d=draws[pass];
                if(cursor>base || d.args.indexStart!=groups.base[pass] || d.args.indexStart+d.args.indexCount!=cursor || d.visible!=count ||
                   d.args.instanceCount!=unsigned(count>0) || d.args.baseVertex || d.args.baseInstance)
                    throw std::runtime_error("Incoherencia entre visibilidad e índices de la cámara");
            }
            if(base!=world.count) throw std::runtime_error("Tamaño de la geometría visible incorrecto");
        }
        for(unsigned i=0;i<WorldGroups;++i) {
            if(i==WireWorld) s.sample.wireBatches+=draws[i].visible;
            if(s.mirror(*view)) s.sample.rearBatches+=draws[i].visible;
            if(view==&s.inset) s.sample.insetBatches+=draws[i].visible;
            s.sample.triangles+=draws[i].args.indexCount/3;
            if(view==&s.main) {
                s.sample.mainTriangles+=draws[i].args.indexCount/3;
                s.sample.visibleBatches+=draws[i].visible;
            }
        }
    }
    perf.push(s.sample);
}
void Renderer::Impl::drain() {
    for(unsigned i=0;i<ringSize;++i) finish(slots[(counter+i)%ringSize]);
}
void Renderer::Impl::illumination(Slot& s,const FrameData& frame,bool updateProbe) {
    const auto& [car,exteriorCount,glassCount,deckStart,lod,frit]=vehicles[unsigned(s.model)];
    auto* cmd=commands.get();
    auto* args=s.args.get();
    args->setAddress(batchBuffer->gpuAddress(),0);
    args->setAddress(layout->gpuAddress(),4);
    // Flat tracks disable the test in FrameData. Keep a valid binding.
    args->setAddress((terrain?terrain:batchBuffer)->gpuAddress(),5);
    auto* compute=cmd->computeCommandEncoder();
    compute->setComputePipelineState(pipes->visibility.get());
    for(auto* view:{&s.rear,&s.door[0],&s.door[1],&s.inset,&s.main}) {
        if(!view->active) continue;
        args->setAddress(view->uniform->gpuAddress(),1);
        args->setAddress(view->draws->gpuAddress(),2);
        args->setAddress(view->runs->gpuAddress(),3);
        compute->setArgumentTable(args);
        compute->dispatchThreadgroups(MTL::Size(WorldGroups,1,1),MTL::Size(256,1,1));
    }
    compute->endEncoding();
    args->setTexture(noise->gpuResourceID(),1);
    args->setTexture(trees->gpuResourceID(),11);
    s.timer.mark(cmd,PassTimer::visibility);
    if(updateProbe) {
        auto* cube=begin(cmd,s,s.reflection.get(),s.reflectionDepth.get(),6);
        cube->setDepthStencilState(pipes->depthWrite.get());
        cube->setRenderPipelineState(pipes->reflection.get());
        bind(cube,s,world.vertices.get());
        for(const auto& b:lightRanges.around(s.probe)) {
            float distance=simd_distance(xyz(b.sphere),s.probe);
            if(distance<b.minDistance || distance>=b.maxDistance || distance>b.sphere.w+LocalLightRanges::probeRadius) continue;
            drawRange(cube,s,world,b.first,b.count,6);
        }
        // A car usually touches one face. Include neighbours at cube
        // edges using a conservative 2.72 m sphere against all 90° cones.
        for(unsigned i=0;i<rivals;++i) if(s.reflected&(1u<<i)) {
            ++s.sample.rivalsReflected;
            V3 d=xyz(s.nearby[i])-s.probe;
            float limit=std::max(-2.72f,simd_reduce_max(simd_abs(d))-3.85f);
            const auto& other=vehicles[unsigned(s.main.models[i])];
            auto range=other.lod.distant;
            args->setAddress(s.main.address(i),1);
            bind(cube,s,other.mesh.vertices.get());
            for(unsigned face=0;face<6;++face) {
                if(d[face/2]*(face%2?-1.f:1.f)<limit) continue;
                drawRange(cube,s,other.mesh,range.first,range.count,1,face);
                s.sample.rivalTriangles+=range.count/3;
            }
        }
        args->setAddress(s.main.uniform->gpuAddress(),1);
        // Fill only uncovered rays at the far depth. Combine the sky and
        // the ridges with nearby geometry before building the roughness mips.
        cube->setRenderPipelineState(pipes->backdrop.get());
        args->setTexture(sky->gpuResourceID(),0);
        args->setTexture(mountains->gpuResourceID(),13);
        cube->setArgumentTable(args,both);
        cube->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3,6);
        ++s.sample.draws;
        s.sample.triangles+=6;
        cube->endEncoding();
        auto* filter=cmd->computeCommandEncoder();
        s.reflectionLevels.encode(filter,args,*pipes);
        filter->barrierAfterEncoderStages(MTL::StageDispatch,MTL::StageDispatch,MTL4::VisibilityOptionDevice);
        args->setAddress(s.irradiance->gpuAddress(),2);
        args->setTexture(s.reflection->gpuResourceID(),3);
        args->setTexture(sky->gpuResourceID(),0);
        args->setTexture(noise->gpuResourceID(),1);
        filter->setComputePipelineState(pipes->convolve.get());
        filter->setArgumentTable(args);
        filter->dispatchThreadgroups(MTL::Size(1,1,1),MTL::Size(ProbeSide*ProbeSide,1,1));
        filter->endEncoding();
        s.timer.mark(cmd,PassTimer::reflection);
    }
    if(!directSun(frame.conditions.x)) return;
    auto* depth=begin(cmd,s,nullptr,s.shadow.get(),1,true);
    depth->setDepthStencilState(pipes->depthWrite.get());
    depth->setRenderPipelineState(pipes->shadow.get());
    depth->setDepthBias(.00015f,1.25f,.0012f);
    bind(depth,s,world.vertices.get());
    V3 focus=xyz(frame.vehicle)+xyz(frame.forward)*16.f;
    for(const auto& b:lightRanges.around(focus)) {
        float distance=simd_distance(xyz(b.sphere),focus);
        if(b.minDistance>0 || distance>b.sphere.w+LocalLightRanges::shadowRadius) continue;
        drawRange(depth,s,world,b.first,b.count);
    }
    for(unsigned i=0;i<rivals;++i) if(s.main.casts[i]) {
        args->setAddress(s.main.address(i),1);
        const auto& other=vehicles[unsigned(s.main.models[i])];
        bind(depth,s,other.mesh.vertices.get());
        auto range=s.main.fullGrid?IndexRange{other.glassCount,other.mesh.count-other.glassCount}:other.lod.distant;
        drawRange(depth,s,other.mesh,range.first,range.count);
        ++s.sample.rivalsShadow;
        s.sample.rivalTriangles+=range.count/3;
    }
    args->setAddress(s.main.uniform->gpuAddress(),1);
    depth->endEncoding();
    // Move the existing player draw to a tighter depth target. The world
    // and opponents still cast onto the player through the larger map.
    auto* close=begin(cmd,s,nullptr,s.carShadow.get(),1,true);
    close->setDepthStencilState(pipes->depthWrite.get());
    close->setRenderPipelineState(pipes->shadow.get());
    close->setDepthBias(.000018f,.67f,.00036f);
    bind(close,s,car.vertices.get());
    drawRange(close,s,car,glassCount,car.count-glassCount,1,1);
    close->endEncoding();
}
void Renderer::Impl::dashReflection(Slot& s) {
    const auto& car=vehicles[unsigned(s.model)];
    auto* enc=begin(commands.get(),s,s.dashboard.get(),s.dashboardDepth.get(),1,false,nullptr,false,true);
    enc->barrierAfterQueueStages(MTL::StageFragment,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    enc->setDepthStencilState(pipes->sceneWrite.get());
    enc->setRenderPipelineState(pipes->dashboard.get());
    s.args->setAddress(s.main.uniform->gpuAddress(),1);
    s.args->setTexture(s.shadow->gpuResourceID(),2);
    s.args->setTexture(s.carShadow->gpuResourceID(),24);
    bind(enc,s,car.mesh.vertices.get());
    drawRange(enc,s,car.mesh,car.exteriorCount,car.mesh.count-car.exteriorCount);
    enc->endEncoding();
}
void Renderer::Impl::wetVehicles(Slot& s) {
    auto& view=s.main;
    auto* enc=begin(commands.get(),s,s.wetCars.get(),s.wetDepth.get(),1,false,nullptr,false,true);
    enc->setDepthStencilState(pipes->sceneWrite.get());
    enc->setRenderPipelineState(pipes->roadReflection.get());
    auto project=[&](const CarMesh& car,auto address,bool player) {
        auto range=player?car.lod.medium:car.lod.distant;
        s.args->setAddress(address,1);
        bind(enc,s,car.mesh.vertices.get());
        drawRange(enc,s,car.mesh,range.first,range.count);
        if(!player) s.sample.rivalTriangles+=range.count/3;
    };
    if(!s.cabin) project(vehicles[unsigned(s.model)],view.uniform->gpuAddress(),true);
    for(unsigned i=0;i<rivals;++i) if(view.visible[i]) {
        auto& rival=view.opponent(i);
        if(simd_distance_squared(xyz(rival.eyeTime),xyz(rival.vehicle))<square(118.f))
            project(vehicles[unsigned(view.models[i])],view.address(i),false);
    }
    s.args->setAddress(view.uniform->gpuAddress(),1);
    enc->endEncoding();
}
void Renderer::Impl::studioShadows(Slot& s) {
    const auto& model=vehicles[unsigned(s.model)];
    s.args->setAddress(s.main.uniform->gpuAddress(),1);
    s.args->setTexture(trees->gpuResourceID(),11);
    auto cast=[&](MTL::Texture* map,unsigned caster) {
        auto* enc=begin(commands.get(),s,nullptr,map,1,true);
        enc->setDepthStencilState(pipes->depthWrite.get());
        enc->setRenderPipelineState(pipes->shadow.get());
        enc->setDepthBias(.000018f,.67f,.00036f);
        bind(enc,s,model.mesh.vertices.get());
        drawRange(enc,s,model.mesh,model.glassCount,model.mesh.count-model.glassCount,1,caster);
        enc->endEncoding();
    };
    cast(s.shadow.get(),2);
    cast(s.carShadow.get(),3);
}
void Renderer::Impl::showroom(Slot& s) {
    auto& view=s.main;
    auto* color=view.color.get();
    auto* msaa=view.multisample.get();
    const auto& model=vehicles[unsigned(s.model)];
    // The second instance is reflected across the floor. Both share the
    // same memoryless depth attachment; background shading runs at far Z.
    auto* enc=begin(commands.get(),s,msaa?msaa:color,view.depth.get(),
                    1,false,msaa?color:nullptr,false,true);
    enc->barrierAfterQueueStages(MTL::StageFragment,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    enc->setDepthStencilState(pipes->sceneWrite.get());
    enc->setRenderPipelineState(pipes->studio.get());
    s.args->setAddress(view.uniform->gpuAddress(),1);
    s.args->setTexture(s.shadow->gpuResourceID(),2);
    s.args->setTexture(s.carShadow->gpuResourceID(),24);
    s.args->setTexture(banners[unsigned(s.model)]->gpuResourceID(),4);
    bind(enc,s,model.mesh.vertices.get());
    drawRange(enc,s,model.mesh,model.glassCount,model.mesh.count-model.glassCount,2);
    enc->setRenderPipelineState(pipes->cyclorama.get());
    enc->setDepthStencilState(pipes->sceneRead.get());
    enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
    ++s.sample.draws;
    ++s.sample.triangles;
    enc->setRenderPipelineState(pipes->studioGlass.get());
    drawRange(enc,s,model.mesh,0,model.glassCount,2);
    s.sample.mainTriangles=2*model.mesh.count/3+1;
    enc->endEncoding();
}
void Renderer::Impl::scene(Slot& s,Viewport& view) {
    const auto& [car,exteriorCount,glassCount,deckStart,lod,frit]=vehicles[unsigned(s.model)];
    const bool main=&view==&s.main,rear=s.mirror(view);
    bool blur=s.blur && main;
    auto* color=view.color.get();
    auto* msaa=view.multisample.get();
    auto* draws=view.draws.get();
    auto* gather=commands->computeCommandEncoder();
    gather->barrierAfterQueueStages(MTL::StageDispatch|MTL::StageVertex,MTL::StageDispatch,MTL4::VisibilityOptionDevice);
    gather->setComputePipelineState(pipes->gather.get());
    s.args->setAddress(world.indices->gpuAddress(),0);
    s.args->setAddress(view.runs->gpuAddress(),1);
    s.args->setAddress(compact->gpuAddress(),2);
    gather->setArgumentTable(s.args.get());
    gather->dispatchThreadgroups(MTL::Size(cameraGroups.first[WorldGroups],1,1),MTL::Size(128,1,1));
    gather->endEncoding();
    auto* enc=begin(commands.get(),s,msaa?msaa:color,view.depth.get(),
                    1,false,msaa?color:nullptr,blur,true);
    enc->barrierAfterQueueStages(MTL::StageDispatch,MTL::StageVertex,MTL4::VisibilityOptionDevice);
    enc->barrierAfterQueueStages(MTL::StageDispatch,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    enc->barrierAfterQueueStages(MTL::StageFragment,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    enc->setRenderPipelineState((blur?pipes->worldMotion:pipes->world).get());
    enc->setDepthStencilState(pipes->sceneWrite.get());
    auto* args=s.args.get();
    args->setAddress(view.uniform->gpuAddress(),1);
    args->setAddress(s.irradiance->gpuAddress(),2);
    args->setTexture(sky->gpuResourceID(),0);
    args->setTexture((main && s.rear.active?s.rear.color:sky)->gpuResourceID(),12);
    args->setTexture(mountains->gpuResourceID(),13);
    args->setTexture(staticShadow->gpuResourceID(),14);
    args->setTexture((land?land:noise)->gpuResourceID(),15);
    args->setTexture(s.shadow->gpuResourceID(),2);
    args->setTexture(s.carShadow->gpuResourceID(),24);
    args->setTexture((main && s.cabin?s.dashboard:noise)->gpuResourceID(),25);
    args->setTexture(s.reflection->gpuResourceID(),3);
    args->setTexture(banners[unsigned(s.model)]->gpuResourceID(),4);
    args->setTexture(lcd->gpuResourceID(),19);
    args->setTexture(response->gpuResourceID(),20);
    args->setTexture((main && s.wetCars?s.wetCars:noise)->gpuResourceID(),21);
    for(unsigned i=0;i<s.door.size();++i)
        args->setTexture((main && s.door[i].active?s.door[i].color:sky)->gpuResourceID(),22+i);
    for(unsigned i=0;i<surfaces.size();++i) args->setTexture(surfaces[i]->gpuResourceID(),i<6?i+5:i+10);
    auto indirect=[&](std::size_t pass) {
        bind(enc,s,world.vertices.get());
        enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,MTL::IndexTypeUInt32,compact->gpuAddress(),
                                   compact->length(),draws->gpuAddress()+pass*sizeof(DrawGroup));
        ++s.sample.draws;
        ++s.sample.worldDraws;
    };
    indirect(OpaqueWorld);
    if(!rear) {
        enc->setRenderPipelineState((main && s.cabin?pipes->onboard:pipes->coupe)[blur].get());
        bind(enc,s,car.vertices.get());
        drawRange(enc,s,car,glassCount,deckStart-glassCount);
        if(car.count>exteriorCount) drawRange(enc,s,car,exteriorCount,car.count-exteriorCount);
        if(main) s.sample.mainTriangles=(car.count-glassCount)/3;
    } else if(s.wing(view) || (s.cabin && lod.wing.count)) {
        const auto range=s.wing(view)?lod.medium:lod.wing;
        enc->setRenderPipelineState(pipes->coupe[blur].get());
        bind(enc,s,car.vertices.get());
        drawRange(enc,s,car,range.first,range.count);
    }
    if(!rear && deckStart<exteriorCount) {
        enc->setRenderPipelineState(pipes->deck[blur].get());
        drawRange(enc,s,car,deckStart,exteriorCount-deckStart);
    }
    for(unsigned i=0;i<rivals;++i) if(view.visible[i]) {
        const auto& rival=vehicles[unsigned(view.models[i])];
        const auto& mesh=rival.mesh;
        args->setAddress(view.address(i),1);
        enc->setRenderPipelineState(pipes->coupe[blur].get());
        bind(enc,s,mesh.vertices.get());
        if(main) ++s.sample.rivalsMain;
        if(auto range=view.detail[i];range.count) {
            if(range.first==rival.lod.medium.first) {
                auto first=range.first+rival.lod.glazing.count;
                auto deck=rival.lod.deck;
                drawRange(enc,s,mesh,first,deck.first-first);
                if(deck.count) {
                    enc->setRenderPipelineState(pipes->deck[blur].get());
                    drawRange(enc,s,mesh,deck.first,deck.count);
                }
            } else {
                // Beyond the last transition, use opaque tinted glass.
                drawRange(enc,s,mesh,range.first,range.count);
            }
            s.sample.rivalTriangles+=range.count/3;
            if(main) s.sample.mainTriangles+=range.count/3;
            continue;
        }
        drawRange(enc,s,mesh,rival.glassCount,rival.deckStart-rival.glassCount);
        if(mesh.count>rival.exteriorCount)
            drawRange(enc,s,mesh,rival.exteriorCount,mesh.count-rival.exteriorCount);
        if(rival.deckStart<rival.exteriorCount) {
            enc->setRenderPipelineState(pipes->deck[blur].get());
            drawRange(enc,s,mesh,rival.deckStart,rival.exteriorCount-rival.deckStart);
        }
        if(main) s.sample.mainTriangles+=(mesh.count-rival.glassCount)/3;
        // Count the complete range, including the glass pass below.
        s.sample.rivalTriangles+=mesh.count/3;
    }
    args->setAddress(view.uniform->gpuAddress(),1);
    // Cull each seating block against this camera. Instance data never
    // changes and the vertex stage animates gestures from simulation time.
    const auto& camera=*static_cast<const FrameData*>(view.uniform->contents());
    if(spectators && camera.race.w>0) {
        bool bound=false;
        float focal=.5f*camera.sizes.y*simd_length(xyz(simd_transpose(camera.vp).columns[1]));
        for(auto& stand:stands) {
            V3 center=xyz(stand.bounds);
            auto relative=xyz(camera.eyeTime)-center;
            auto distance=simd_length(relative);
            if(distance>320.f || simd_dot(relative,stand.front)<-2.f) continue;
            if(std::any_of(std::begin(camera.planes),std::end(camera.planes),[&](V4 plane){
                return simd_dot(plane,vec4(center,1)) < -stand.bounds.w;
            })) continue;
            auto density=focal/std::max(distance,1.f);
            if(density<4.f) continue;
            auto range=audienceMesh[!rear && density>61.f?0:density>22.f?1:2];
            if(!bound) {
                enc->setRenderPipelineState(pipes->crowd[blur].get());
                args->setAddress(spectators->gpuAddress(),3);
                bind(enc,s,person.vertices.get());
                bound=true;
            }
            drawRange(enc,s,person,range.first,range.count,stand.count,stand.first);
            if(main) {
                s.sample.spectators+=stand.count;
                s.sample.mainTriangles+=range.count/3*stand.count;
            }
            s.sample.crowdTriangles+=range.count/3*stand.count;
        }
    }
    enc->setRenderPipelineState(pipes->masked[blur].get());
    indirect(MaskedWorld);
    enc->setRenderPipelineState((blur?pipes->skyMotion:pipes->sky).get());
    enc->setDepthStencilState(pipes->sceneRead.get());
    enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
    s.sample.draws++; s.sample.triangles++;
    // Blend fine wires over the sky and the opaque scene, in tile memory.
    // They do not replace the motion or depth of the scenery behind them.
    enc->setRenderPipelineState(pipes->wire[blur].get());
    indirect(WireWorld);
    if(!rear && !(main && s.cabin) && glassCount) {
        // Optical transmission over the opaque scene already in tile memory.
        // The ghost is a separate object and must still respect this depth.
        enc->setRenderPipelineState(pipes->windows[blur].get());
        enc->setDepthStencilState(pipes->sceneWrite.get());
        bind(enc,s,car.vertices.get());
        drawRange(enc,s,car,0,glassCount);
        if(main) s.sample.mainTriangles+=glassCount/3;
    }
    for(unsigned i=0;i<rivals;++i) if(view.visible[i]) {
        const auto& rival=vehicles[unsigned(view.models[i])];
        auto glass=rival.lod.windows(view.detail[i],rival.glassCount);
        if(!glass.count) continue;
        enc->setRenderPipelineState(pipes->windows[blur].get());
        enc->setDepthStencilState(pipes->sceneWrite.get());
        args->setAddress(view.address(i),1);
        bind(enc,s,rival.mesh.vertices.get());
        drawRange(enc,s,rival.mesh,glass.first,glass.count);
        // Only full-detail main draws deferred their glass count.
        if(main && !view.detail[i].count) s.sample.mainTriangles+=glass.count/3;
    }
    args->setAddress(view.uniform->gpuAddress(),1);
    if(view.showGhost) {
        // Write only depth in the first draw. The blend then shades a single
        // outside surface, with no exposed interior or accumulation behind glass.
        args->setAddress(view.ghost->gpuAddress(),1);
        bind(enc,s,car.vertices.get());
        enc->setRenderPipelineState(pipes->ghostDepth[blur].get());
        enc->setDepthStencilState(pipes->sceneWrite.get());
        drawRange(enc,s,car,0,exteriorCount);
        enc->setRenderPipelineState(pipes->ghostColor[blur].get());
        enc->setDepthStencilState(pipes->frontSurface.get());
        drawRange(enc,s,car,0,exteriorCount);
        if(main) s.sample.mainTriangles+=2*exteriorCount/3;
        args->setAddress(view.uniform->gpuAddress(),1);
    }
    if(s.segmentCount && &view!=&s.inset) {
        enc->setDepthStencilState(pipes->sceneRead.get());
        enc->setRenderPipelineState(pipes->trails[blur].get());
        bind(enc,s,s.trails.get());
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),12,s.segmentCount);
        s.sample.draws++;
        s.sample.triangles+=4*s.segmentCount;
        if(main) s.sample.mainTriangles+=4*s.segmentCount;
    }
    const auto& constants=*static_cast<const FrameData*>(view.uniform->contents());
    if(main) {
        auto scatter=[&](const FrameData& f,auto address) {
            if(f.impulse.z<=0 || simd_distance_squared(xyz(f.eyeTime),xyz(f.strike))>square(92.f)) return;
            unsigned count=16+unsigned(136*saturate((f.impulse.z-2.f)*.0625f));
            args->setAddress(address,1);
            enc->setDepthStencilState(pipes->sceneRead.get());
            enc->setRenderPipelineState(pipes->trails[blur].get());
            bind(enc,s,s.trails.get());
            enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(18),6,count);
            ++s.sample.draws;
            s.sample.triangles+=2*count;
            s.sample.mainTriangles+=2*count;
        };
        scatter(constants,view.uniform->gpuAddress());
        for(unsigned i=0;i<rivals;++i) if(view.visible[i]) scatter(view.opponent(i),view.address(i));
        args->setAddress(view.uniform->gpuAddress(),1);
    }
    if(main && constants.conditions.x>0) {
        unsigned drops=constants.conditions.x>.8f?9200:5700;
        enc->setDepthStencilState(pipes->sceneRead.get());
        enc->setRenderPipelineState(pipes->trails[blur].get());
        bind(enc,s,s.trails.get());
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(12),6,drops);
        ++s.sample.draws;
        s.sample.triangles+=2*drops;
        s.sample.mainTriangles+=2*drops;
    }
    if(main && s.cabin && glassCount) {
        // Blend on the actual interior surface after all exterior traffic
        // and spray, retaining opaque depth and the motion of the road.
        enc->setDepthStencilState(pipes->sceneRead.get());
        bind(enc,s,car.vertices.get());
        if(frit.count) {
            enc->setRenderPipelineState(pipes->frit[blur].get());
            drawRange(enc,s,car,frit.first,frit.count);
            s.sample.mainTriangles+=frit.count/3;
        }
        enc->setRenderPipelineState(pipes->pane[blur].get());
        drawRange(enc,s,car,0,glassCount);
        s.sample.mainTriangles+=glassCount/3;
    }
    enc->endEncoding();
}
void Renderer::Impl::bloom(Slot& s) {
    auto* compute=commands->computeCommandEncoder();
    auto run=[&](const auto& pipe,const Texture& in,const Texture& out) {
        compute->setComputePipelineState(pipe.get());
        s.args->setTexture(in->gpuResourceID(),0);
        s.args->setTexture(out->gpuResourceID(),1);
        compute->setArgumentTable(s.args.get());
        compute->dispatchThreads(MTL::Size(out->width(),out->height(),1),MTL::Size(16,8,1));
    };
    compute->barrierAfterQueueStages(MTL::StageFragment,MTL::StageDispatch,MTL4::VisibilityOptionDevice);
    run(pipes->highlights,s.main.color,s.highlights);
    compute->barrierAfterEncoderStages(MTL::StageDispatch,MTL::StageDispatch,MTL4::VisibilityOptionDevice);
    run(pipes->bloomX,s.highlights,s.scratch);
    compute->barrierAfterEncoderStages(MTL::StageDispatch,MTL::StageDispatch,MTL4::VisibilityOptionDevice);
    run(pipes->bloomY,s.scratch,s.highlights);
    compute->endEncoding();
}
void Renderer::Impl::composite(Slot& s,MTL::Texture* target,unsigned uiCount) {
    if(s.highlights) {
        bloom(s);
        s.timer.mark(commands.get(),PassTimer::bloom);
    }
    auto* enc=begin(commands.get(),s,s.fx?s.perceptual.get():target,nullptr);
    enc->barrierAfterQueueStages(MTL::StageFragment,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    if(s.highlights) enc->barrierAfterQueueStages(MTL::StageDispatch,MTL::StageFragment,MTL4::VisibilityOptionDevice);
    enc->setRenderPipelineState((s.blur?pipes->resolveMotion:pipes->resolve).get());
    s.args->setTexture(s.main.color->gpuResourceID(),0);
    s.args->setTexture((s.highlights?s.highlights:sky)->gpuResourceID(),2);
    if(s.blur) s.args->setTexture(s.velocity->gpuResourceID(),1);
    enc->setArgumentTable(s.args.get(),both);
    enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
    s.sample.draws++; s.sample.triangles++;
    if(s.fx) {
        enc->updateFence(s.fxFence.get(),MTL::StageFragment);
        enc->endEncoding();
        s.fx->encodeToCommandBuffer(commands.get());
        // Keep the drawable framebuffer-only. Blend the HUD at native resolution.
        enc=begin(commands.get(),s,target,nullptr);
        enc->waitForFence(s.fxFence.get(),MTL::StageFragment);
        enc->setRenderPipelineState(pipes->present.get());
        s.args->setTexture(s.upscaled->gpuResourceID(),0);
        enc->setArgumentTable(s.args.get(),both);
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
        s.sample.draws++; s.sample.triangles++;
    }
    if (uiCount) {
        enc->setRenderPipelineState(pipes->hud.get());
        s.args->setTexture(atlas->gpuResourceID(),0);
        s.args->setTexture((s.rear.active?s.rear.color:sky)->gpuResourceID(),12);
        s.args->setTexture((s.inset.active?s.inset.color:sky)->gpuResourceID(),1);
        bind(enc,s,s.overlay.get());
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),uiCount);
        s.sample.draws++; s.sample.triangles+=uiCount/3;
    }
    enc->endEncoding();
    // Render-pass descriptors retain their attachments. Don't hold a window drawable.
    s.pass->colorAttachments()->object(0)->setTexture(nullptr);
}
void Renderer::Impl::draw(const Request& req,CA::MetalDrawable* drawable) {
    if(!req.width || !req.height || !(req.scale>=.5f && req.scale<=1.f)) throw std::runtime_error("Resolución inválida");
    Slot& s=slots[counter%ringSize];
    auto beforeWait=Clock::now();
    finish(s);
    auto start=Clock::now();
    s.model=req.car;
    resize(s,req,!drawable);
    if(counter%30==0) {
        footprint=memoryMiB();
        gpuMiB=double(gpu->currentAllocatedSize())/1048576.;
        thermal=unsigned(NS::ProcessInfo::processInfo()->thermalState());
    }
    s.sample={};
    s.sample.id=counter+1;
    s.sample.light=unsigned(lighting);
    s.sample.latency=req.latency;
    s.sample.frameMs=req.intervalMs;
    s.sample.physicsMs=req.physicsMs;
    s.sample.stepCount=req.steps;
    s.sample.width=s.iw; s.sample.height=s.ih;
    s.sample.outputWidth=s.ow; s.sample.outputHeight=s.oh;
    s.sample.metalFX=bool(s.fx);
    s.sample.footprintMiB=footprint; s.sample.thermal=thermal;
    s.sample.gpuMiB=gpuMiB;
    s.sample.slotWaitMs=milliseconds(beforeWait,start);
    s.sample.targetTime=req.targetPresentation;
    s.sample.callbackTime=req.callbackTime;
    s.sample.camera=unsigned(req.camera);
    s.sample.msaa=samples;
    auto hit=track.project(req.pose.position,lastSegment);
    lastSegment=hit.segment;
    if(perf.limit) {
        const auto& p=req.pose;
        s.sample.simTime=req.time;
        s.sample.station=hit.road.distance;
        s.sample.offset=hit.offset;
        s.sample.kmh=p.kmh();
        s.sample.rpm=p.rpm;
        s.sample.steer=p.steer;
        s.sample.throttle=p.throttle;
        s.sample.brake=p.brake;
        s.sample.slip=p.slip;
        s.sample.gear=p.gear;
        s.sample.paused=req.paused;
        s.sample.longG=p.longitudinalG;
        s.sample.latG=p.lateralG;
        s.sample.slipRearLeft=p.wheels[2].slipRatio;
        s.sample.slipRearRight=p.wheels[3].slipRatio;
        s.sample.heave=p.heave;
        s.sample.pitch=p.pitch;
        s.sample.roll=p.roll;
        auto& t=req.trial;
        s.sample.circuit=unsigned(track.id());
        s.sample.car=unsigned(req.car);
        s.sample.weather=unsigned(req.session.weather);
        s.sample.aids=req.session.aids.mask();
        s.sample.interventions=DrivingAids{false,p.tractionActive,p.stabilityActive,p.absActive}.mask();
        const auto& d=p.damage;
        s.sample.damage={d.front,d.rear,d.left,d.right,d.drive};
        s.sample.tireDamage=d.tires;
        s.sample.battery=spec(req.car).electric()?p.battery:0;
        s.sample.powerKW=p.powerKW;
        s.sample.yawRate=p.yawRate;
        s.sample.sideslip=p.groundSpeed()>.25f?std::atan2(p.lateral,std::abs(p.speed)):0.f;
        s.sample.impact=p.impact;
        s.sample.retired=req.retired || (req.race.active() && req.race.entries[0].retired);
        s.sample.length=track.length();
        s.sample.halfWidth=hit.road.width;
        s.sample.roadHeight=p.height;
        s.sample.roadPitch=p.roadPitch;
        s.sample.roadRoll=p.roadRoll;
        s.sample.phase=unsigned(t.phase);
        s.sample.lap=t.lap;
        s.sample.sector=t.phase==TrialPhase::timed?t.sector+1:0;
        s.sample.elapsed=t.elapsed;
        s.sample.lastLap=t.last;
        s.sample.bestLap=t.best;
        s.sample.reference=t.reference;
        s.sample.delta=t.delta;
        s.sample.sectors=t.sectorTimes;
        s.sample.corner=t.corner;
        s.sample.cornerTime=t.cornerTime;
        s.sample.cornerDelta=t.cornerDelta;
        s.sample.ghostMode=unsigned(t.mode);
        s.sample.hasGhost=t.hasGhost;
        s.sample.ghostStation=t.ghostDistance;
        s.sample.wrongWay=t.wrongWay;
        if(req.race.active()) {
            auto& mine=req.race.entries[0];
            s.sample.racePhase=unsigned(req.race.phase);
            s.sample.racePosition=req.race.position;
            s.sample.raceLaps=req.race.laps;
            s.sample.difficulty=req.session.level;
            s.sample.mixedGrid=req.race.mixed;
            s.sample.fullGrid=req.fullGrid;
            s.sample.lap=mine.lap;
            s.sample.lastLap=mine.last;
            s.sample.bestLap=mine.best;
            s.sample.elapsed=req.race.seconds;
            s.sample.wrongWay=req.race.wrongWay;
            s.sample.raceCrossing=mine.crossing;
            s.sample.penalty=mine.penalty;
            s.sample.trackCuts=mine.cuts;
            s.sample.classificationPending=req.race.pending();
        }
        s.sample.reviewTurn=req.clip.turn;
        s.sample.sheet=req.sheet;
        s.sample.completed=t.completed;
        s.sample.still=req.clip.still;
        s.sample.reviewTime=req.clip.position;
        s.sample.reviewDelta=req.clip.delta;
        s.sample.setWheelState(p);
    }
    V3 position=xz(req.pose.position,req.pose.height+1.09f);
    bool updateProbe=refreshProbe(s,req,position);
    FrameData frame=makeFrame(req,atmosphere,s.probe,s.iw,s.ih,track,lastSegment);
    if(req.session.aids.line && !req.showroom() && !req.clip.turn && !req.trial.wrongWay &&
       !req.race.wrongWay && req.camera!=Camera::front && req.pose.gear>=0 && !req.pose.damage.wrecked()) {
        if(!guidance) guidance.emplace(track);
        guidance->sample(frame,hit.road.distance,req.car,req.session.weather,req.pose);
    }
    frame.sun.w=track.mountain()?1.f:track.spa()?.73f:0.f;
    frame.direct.w=s.highlights?.097f:0.f;
    s.sample.bloom=bool(s.highlights);
    frame.staticLightVP=staticLight;
    frame.samples=samples;
    if(!req.showroom() && s.wetCars && (req.camera!=Camera::cabin || req.race.active()))
        frame.roadPlane.w=1.f;
    s.blur=frame.shutterSeconds>0;
    s.sample.motion=s.blur;
    auto prepare=[&](Viewport& target,const FrameData& facing,const TrialView& timing,bool review) {
        target.active=true;
        target.visible.fill(false);
        target.casts.fill(false);
        if(!req.showroom() && req.race.active() && target.traffic) {
            V3 focus=xyz(facing.vehicle)+xyz(facing.forward)*16.f;
            target.fullGrid=req.fullGrid;
            float focal=.5f*facing.sizes.y*simd_length(xyz(simd_transpose(facing.vp).columns[1]));
            for(unsigned i=0;i<rivals;++i) {
                auto& p=req.race.opponents[i];
                auto center=xz(p.position,p.height+.68f);
                auto distance=simd_distance(xyz(facing.eyeTime),center);
                bool visible=distance<=640.f;
                for(auto& plane:facing.planes)
                    if(simd_dot(plane,vec4(center,1)) < -2.72f) {visible=false;break;}
                bool main=&target==&s.main;
                bool shadow=main && directSun(facing.conditions.x) && simd_distance_squared(focus,center)<square(82.f);
                // A car behind the camera can be visible to the local cube
                // even when the overcast sky casts no directional shadows.
                bool reflected=main && updateProbe && (s.reflected&(1u<<i));
                if(!visible && !shadow && !reflected) continue;
                auto offset=static_cast<std::byte*>(target.traffic->contents())+rivalStride*i;
                auto model=req.race.entries[i+1].model;
                target.models[i]=model;
                auto& levels=vehicles[unsigned(model)].lod;
                int segment=int(req.race.entries[i+1].station/track.spacing());
                placeRival(*reinterpret_cast<FrameData*>(offset),facing,p,i+1,model,{&track,segment});
                target.visible[i]=visible;
                target.casts[i]=shadow;
                target.detail[i]=req.fullGrid?IndexRange{}:
                    levels.select(focal/std::max(1.f,distance),s.mirror(target));
            }
        }
        std::memcpy(target.uniform->contents(),&facing,sizeof(facing));
        if(terrain && !req.frustumOnly) {
            auto& view=*static_cast<FrameData*>(target.uniform->contents());
            view.valley=occlusionDomain(facing,terrainLimits,static_cast<const V4*>(terrain->contents()));
        }
        std::optional<GhostData> data;
        if(!req.showroom() && timing.hasGhost) {
            int segment=&target==&s.inset?-1:int(timing.ghostDistance/track.spacing());
            data=ghostFrame(facing,timing.ghost,review,{&track,segment});
        }
        target.showGhost=data.has_value();
        if(data) std::memcpy(target.ghost->contents(),&*data,sizeof(GhostData));
    };
    prepare(s.main,frame,req.trial,req.clip.turn!=0);
    // A single instanced draw in each view, regardless of how many tyres
    // touched loose ground. This slot owns the segments until GPU completion.
    std::span segments(static_cast<TireTrail::Segment*>(s.trails->contents()),TireTrail::maxSegments*fieldSize);
    s.segmentCount=req.trail?req.trail->encode(segments):0;
    if(req.traffic && req.race.active() && !req.showroom()) {
        for(auto& trail:*req.traffic) {
            if(trail) s.segmentCount+=trail->encode(segments.subspan(s.segmentCount));
        }
    }
    s.cabin=req.camera==Camera::cabin;
    s.rear.active=!req.showroom() && (s.cabin || rearOverlay(req)>0);
    if(s.rear.active) prepare(s.rear,mirrorFrame(frame),req.trial,req.clip.turn!=0);
    for(unsigned i=0;i<s.door.size();++i) {
        s.door[i].active=false;
        if(s.cabin && s.rear.active)
            if(auto side=doorMirror(frame,i==0)) prepare(s.door[i],*side,req.trial,req.clip.turn!=0);
    }
    s.inset.active=!req.showroom() && showCorner(req);
    if(s.inset.active) {
        auto shot=cornerView(req,track);
        auto mini=makeFrame(shot,atmosphere,s.probe,cornerWidth,cornerHeight,track);
        mini.samples=samples;
        mini.sun.w=frame.sun.w;
        // The replay is read-only. Reuse the static solar atlas and probe,
        // never place the recorded cars into the live scene's shadow map.
        mini.staticLightVP=staticLight;
        mini.lightVP=frame.lightVP;
        mini.carLightVP=frame.carLightVP;
        mini.carSunFilter=frame.carSunFilter;
        prepare(s.inset,mini,shot.trial,true);
        s.sample.insetTurn=req.trial.corner;
        s.sample.insetTime=req.trial.inset->offset;
        s.sample.insetGhost=s.inset.showGhost;
    }
    s.sample.ghostDraw=s.main.showGhost;
    // Count each opponent once even when it spans adjacent rearward views.
    unsigned seen=0;
    for(auto* view:{&s.rear,&s.door[0],&s.door[1]}) if(view->active) {
        ++s.sample.mirrorViews;
        s.sample.ghostMirror|=view->showGhost;
        for(unsigned i=0;i<rivals;++i) if(view->visible[i]) seen|=1u<<i;
    }
    s.sample.rivalsRear=std::popcount(seen);
    unsigned ui=drawHUD(std::span(static_cast<OverlayVertex*>(s.overlay->contents()),maxHudVertices),fonts,track,req,perf);
    s.allocator->reset();
    commands->beginCommandBuffer(s.allocator.get());
    commands->useResidencySet(s.targetSet.get());
    if(drawable) commands->useResidencySet(drawable->layer()->residencySet());
    auto* ticks=commands.get();
    s.timer.begin(gpu.get(),ticks,req.profileGPU);
    if(req.showroom()) studioShadows(s);
    else illumination(s,frame,updateProbe);
    if(req.showroom() || directSun(frame.conditions.x)) s.timer.mark(ticks,PassTimer::shadow);
    if(frame.roadPlane.w>0) {
        wetVehicles(s);
        s.timer.mark(ticks,PassTimer::wet);
    }
    if(s.rear.active) {
        if(s.cabin) dashReflection(s);
        scene(s,s.rear);
        for(auto& wing:s.door) if(wing.active) scene(s,wing);
        s.timer.mark(ticks,PassTimer::mirror);
    }
    if(s.inset.active) {
        scene(s,s.inset);
        s.timer.mark(ticks,PassTimer::inset);
    }
    if(req.showroom()) {
        s.main.active=false; // No indirect world batches to validate or count.
        showroom(s);
    } else scene(s,s.main);
    s.timer.mark(ticks,PassTimer::world);
    composite(s,drawable?drawable->texture():s.offscreen.get(),ui);
    s.timer.mark(ticks,PassTimer::composite);
    commands->endCommandBuffer();
    if(drawable) queue->wait(drawable);
    auto* cmd=commands.get();
    // A feedback handler belongs to this submission. Re-register it on every commit.
    s.options=NS::TransferPtr(MTL4::CommitOptions::alloc()->init());
    auto feedback=s.feedback;
    s.options->addFeedbackHandler(^(MTL4::CommitFeedback* report) {
        double beginTime=report->GPUStartTime(),end=report->GPUEndTime();
        feedback->duration=(end>beginTime && beginTime>0)?(end-beginTime)*1000.:-1.;
        if(auto* issue=report->error()) feedback->error=issue->localizedDescription()->utf8String();
        dispatch_semaphore_signal(feedback->semaphore);
    });
    queue->commit(&cmd,1,s.options.get());
    if(drawable) {
        queue->signalDrawable(drawable);
        // CAMetalDisplayLink owns presentation scheduling for its drawable.
        drawable->present();
    }
    queue->signalEvent(event.get(),s.sample.id+1);
    s.pending=true;
    s.sample.cpuMs=milliseconds(start);
    ++counter;
}
Renderer::Renderer(MTL::Device* gpu,const Track& track,const std::filesystem::path& resources,unsigned logEntries,unsigned samples,Light light)
:impl_(std::make_unique<Impl>(gpu,track,resources,logEntries,samples,light)) {}
Renderer::~Renderer() {
    try { impl_->drain(); } catch(const std::exception& e) { std::fprintf(stderr,"Metal: %s\n",e.what()); }
}
void Renderer::draw(const Request& req,CA::MetalDrawable* drawable) { impl_->draw(req,drawable); }
void Renderer::drain(){impl_->drain();}
const Metrics& Renderer::metrics() const {return impl_->perf;}
Irradiance Renderer::readIrradiance() {
    drain();
    if(!impl_->counter) throw std::runtime_error("No hay una sonda de luz disponible");
    auto& slot=impl_->slots[(impl_->counter-1)%ringSize];
    Irradiance value;
    std::memcpy(&value,slot.irradiance->contents(),sizeof(value));
    return value;
}
void Renderer::saveFrame(const std::filesystem::path& output) {
    drain();
    if(!impl_->counter) throw std::runtime_error("Aún no se ha generado una imagen");
    auto& slot=impl_->slots[(impl_->counter-1)%ringSize];
    writePNG(slot.offscreen.get(),output);
}
void Renderer::copyFrame(std::span<std::byte> bgra,std::size_t stride) {
    drain();
    if(!impl_->counter) throw std::runtime_error("Falta el fotograma de captura");
    auto* texture=impl_->slots[(impl_->counter-1)%ringSize].offscreen.get();
    if(!texture || stride<texture->width()*4 || bgra.size()/stride<texture->height())
        throw std::runtime_error("Destino BGRA incompatible");
    texture->getBytes(bgra.data(),stride,MTL::Region::Make2D(0,0,texture->width(),texture->height()),0);
}
}
