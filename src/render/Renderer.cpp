#include "Renderer.hpp"
#include "world/Ambient.hpp"
#include "Pipelines.hpp"
#include "Filtering.hpp"
#include "PassTimer.hpp"
#include "Coverage.hpp"
#include "Shutter.hpp"
#include "Guidance.hpp"
#include "Hud.hpp"
#include "PodiumRig.hpp"
#include "Optics.h"
#include "Capture.hpp"
#include "Spatial.hpp"
#include "core/Jobs.hpp"
#include "world/Scenery.hpp"
#include "world/Lighting.hpp"
#include "world/RivalGeometry.hpp"
#include "world/Textures.hpp"
#include "world/Specular.hpp"
#include "world/Foliage.hpp"
#include "world/Pit.hpp"
#include <MetalFX/MetalFX.hpp>
#include <dispatch/dispatch.h>
#include <time.h>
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
using Indirect=MTL::DrawIndexedPrimitivesIndirectArguments;
struct DrawGroup { Indirect args; U32 visible; };
struct CopyRun { U32 first,count,dest; };
static_assert(sizeof(DrawGroup)==24 && sizeof(CopyRun)==12 && sizeof(CoverageLayout)==28);
using Texture=Owned<MTL::Texture>;
using Buffer=Owned<MTL::Buffer>;
using Encoder=api::RenderCommandEncoder;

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
    double duration{},submitted{},started{},completed{},callback{};
    std::string error;
    ~Feedback() {dispatch_release(semaphore);}
};
// A different uniform range per car, camera and in-flight frame. The cars
// share the resident body and material assets; no vertex data is copied.
constexpr size_t rivalStride=(sizeof(FrameData)+255)&~size_t(255);
struct Viewport {
    Buffer uniform,draws,runs,ghost,traffic;
    std::array<bool,rivals> visible{},casts{},simplifyCabin{};
    std::array<IndexRange,rivals> detail{};
    std::array<Car,rivals> models{};
    bool fullGrid{},passenger{},compactBody{};
    auto address(unsigned i) const {return gpuSlice(traffic.get(),rivalStride*i);}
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
    Buffer ceremony;
    bool service{};
    Car model{Car::bruma};
#ifdef AUTODROMO_METAL3
    std::unique_ptr<Bindings> args=std::make_unique<Bindings>();
#else
    Owned<MTL4::CommandAllocator> allocator;
    Owned<MTL4::ArgumentTable> args;
    Owned<MTL4::CommitOptions> options;
#endif
    Owned<MTL::ResidencySet> targetSet;
    std::shared_ptr<Feedback> feedback;
    Viewport main,rear,inset;
    std::array<Viewport,2> door;
    bool wing(const Viewport& v) const {return &v==&door[0] || &v==&door[1];}
    bool mirror(const Viewport& v) const {return &v==&rear || wing(v);}
    Buffer overlay,trails,irradiance,skids,wheelArcs;
    unsigned skidCount{};
    unsigned segmentCount{};
    Texture shadow,carShadow,reflection,reflectionDepth,perceptual,upscaled,offscreen,skyView,cloudShade;
    Texture velocity,velocityMSAA,highlights,scratch,contacts;
    Texture wetCars,wetDepth;
    CubeLevels reflectionLevels;
    Texture dashboard,dashboardDepth,waterLine;
    Owned<SpatialFilter> fx;
    Owned<MTL::Fence> fxFence;
    Owned<api::RenderPassDescriptor> pass;
    Sample sample;
    PassTimer timer;
    V3 probe{0,-10000,0};
    V4 openings{}; // Approximate chassis angles and whether the cabin is in use.
    unsigned reflected{},lamps{};
    Car reflectedCar{};
    Weather reflectedWeather{Weather::dry};
    float reflectedTime{},reflectedWeatherTime{};
    Light reflectedLight{};
    Camera reflectedLens{};
    bool changing{};
    bool reflectedMixed{};
    std::array<V4,rivals> nearby{}; // centre in world space, heading
    std::array<Damage,rivals> dents{};
    bool pending{},cabin{},blur{},usesSkyView{};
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
    refresh|=slot.reflectedLight!=req.selectedLight || slot.changing!=req.session.changing();
    if(req.session.weather!=Weather::dry || req.dayCycle() || req.selectedLight==Light::night)
        refresh|=req.time!=slot.reflectedTime || req.weatherTime()!=slot.reflectedWeatherTime ||
                 req.activeCamera()!=slot.reflectedLens;
    slot.reflectedTime=req.time;
    slot.reflectedWeatherTime=req.weatherTime();
    slot.reflectedLight=req.selectedLight;
    slot.reflectedLens=req.activeCamera();
    slot.changing=req.session.changing();
    unsigned mask=0,lamps=0;
    static_assert(rivals*2<=32);
    std::array<V4,rivals> current{};
    if(req.race.active()) for(unsigned i=0;i<rivals;++i) {
        if(!req.race.onTrack(i+1)) continue;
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
    if(type==MTL::TextureType3D) d->setDepth(width);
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
    if(!event->waitUntilSignaledValue(id,15000)) throw std::runtime_error("Metal no completó el evento en 15 s");
}
Encoder* begin(api::CommandBuffer* cmd,Slot& slot,MTL::Texture* target,MTL::Texture* depth,
               unsigned layers=1,bool keepDepth=false,MTL::Texture* resolve=nullptr,bool blur=false,bool reverse=false,
               MTL::Texture* contacts=nullptr) {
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
    // Resolve nearest covered depth for contact shading only on the main camera.
    // With MSAA disabled it is the render attachment itself.
    auto* resolved=contacts && contacts!=depth?contacts:nullptr;
    pass->depthAttachment()->setResolveTexture(resolved);
    pass->depthAttachment()->setDepthResolveFilter(resolved?MTL::MultisampleDepthResolveFilterMax:
                                                           MTL::MultisampleDepthResolveFilterSample0);
    pass->depthAttachment()->setStoreAction(resolved ? MTL::StoreActionMultisampleResolve :
        (keepDepth || contacts ? MTL::StoreActionStore : MTL::StoreActionDontCare));
    pass->setRenderTargetArrayLength(layers);
    auto* tex=target?target:depth;
    pass->setRenderTargetWidth(tex->width());
    pass->setRenderTargetHeight(tex->height());
    auto* encoder=cmd->renderCommandEncoder(pass);
    if (!encoder) throw std::runtime_error("No se pudo comenzar el pase de Metal");
    encoder->setViewport(MTL::Viewport{0,0,double(tex->width()),double(tex->height()),0,1});
    return encoder;
}
void bind(Encoder* enc,Slot& slot,MTL::Buffer* vertices) {
    slot.args->setAddress(gpuSlice(vertices),0);
    applyBindings(enc,slot.args.get());
}
void drawRange(Encoder* enc,Slot& slot,const GpuMesh& mesh,U32 first,U32 count,U32 instances=1,U32 firstInstance=0) {
    auto offset=std::size_t(first)*sizeof(U32);
#ifdef AUTODROMO_METAL3
    enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,count,MTL::IndexTypeUInt32,
                              mesh.indices.get(),offset,instances,0,firstInstance);
#else
    enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,count,MTL::IndexTypeUInt32,
                              mesh.indices->gpuAddress()+offset,mesh.indices->length()-offset,instances,0,firstInstance);
#endif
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
    Owned<api::CommandQueue> queue;
    Owned<api::CommandBuffer> commands;
    Owned<MTL::SharedEvent> event;
    Owned<MTL::ResidencySet> resources;
    std::unique_ptr<Pipelines> pipes;
    Atmosphere atmosphere;
    Light lighting{};
    Atlas fonts;
    GpuMesh world,person,pitBox,podiumStage,podiumDriver;
    Buffer spectators,staticTransfer,circuitLights;
    std::vector<SeatingBlock> stands;
    std::array<CrowdMesh::Range,3> audienceMesh{};
    std::array<CarMesh,cars.size()> vehicles;
    std::array<Texture,cars.size()> banners;
    CoverageLayout groups{};
    CoverageLayout cameraGroups{};
    std::vector<Batch> batches;
    std::array<LightBounds,WireWorld> lightRanges;
    LocalLightRanges venueRanges;
    std::vector<Batch> venueBatches;
    GpuMesh venue; // Only indices. Vertices are shared with world.
    Buffer batchBuffer,mirrorBounds,layout,compact,terrain;
    V4 terrainLimits{};
    Texture sky,cloudGrid,noise,atlas,lcd,trees,mountains,staticShadow,land,response;
    M4 staticLight{};
    std::array<Texture,RoadTextures::count> surfaces;
    // Only the paused photo camera owns a shared negative. Queue
    // barriers serialize this small part of adjacent frame submissions.
    Texture negative;
    Owned<MTL::ResidencySet> filmSet;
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
    void draw(const Request& req,CA::MetalDrawable* drawable,const Request* spectator=nullptr);
    void illumination(Slot& slot,const FrameData& frame,bool updateProbe);
    void studioShadows(Slot& slot);
    void podiumScene(Slot& slot,bool shadow);
    void wetVehicles(Slot& slot);
    void dashReflection(Slot& slot);
    void scene(Slot& slot,Viewport& view);
    void showroom(Slot& slot);
    void expose(Slot& slot);
    void bloom(Slot& slot);
    void composite(Slot& slot,MTL::Texture* target,unsigned uiCount);
};
Renderer::Impl::Impl(MTL::Device* d,const Track& t,const std::filesystem::path& path,unsigned capacity,unsigned sampleCount,Light light)
:gpu(NS::RetainPtr(d)),caps(queryDevice(d)),track(t) {
    if(!caps.ready()) throw std::runtime_error("La aplicación requiere una GPU Apple Silicon compatible");
    // On macOS 26.6.2 the debug encoder can throw an Objective-C exception in
    // MTL4FXSpatialScaler (globalTraceObjectID). Keep the validation path usable.
    const char* debug=std::getenv("MTL_DEBUG_LAYER");
    checkGather=debug && std::strcmp(debug,"1")==0;
    allowSpatial=caps.spatial && !checkGather;
    if(caps.spatial && !allowSpatial)
        std::fprintf(stderr,"Validación de Metal activa. Escalado MSL en lugar de MetalFX.\n");
    samples=d->supportsTextureSampleCount(sampleCount)?sampleCount:1;
    std::printf("World MSAA %ux | reversed depth\n",samples);
    perf.record(capacity);
    std::array<std::future<VehicleAsset>,cars.size()> models;
    for(auto id:cars)
        models[unsigned(id)]=assetJob([file=path/spec(id).asset]{return VehicleAsset(file);});
    auto surroundings=assetJob([circuit=t,path]{
        auto scene=buildScenery(circuit,path);
        auto asset=circuit.spa()?belgianAmbient:circuit.mountain()?ambientAsset:coastalAmbient;
        auto transfer=loadAmbient(path/asset,scene.mesh);
        return std::make_pair(std::move(scene),std::move(transfer));
    });
    auto sun=assetJob([path,light]{return skyFor(path,light);});
    auto clouds=assetJob([]{return &cloudField();});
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
#ifdef AUTODROMO_METAL3
    queue=adopt(d->newCommandQueue(),"Metal 3 queue");
    commands=NS::RetainPtr(queue->commandBuffer());
#else
    queue=adopt(d->newMTL4CommandQueue(),"Queue");
    commands=adopt(d->newCommandBuffer(),"Commands");
#endif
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
    pitBox.upload(d,resources.get(),pit::buildBox());
    podiumStage.upload(d,resources.get(),podium::stage());
    podiumDriver.upload(d,resources.get(),podium::actor());
    U32 ridgeFirst,ridgeCount;
    {
        auto [trackData,transfer]=surroundings.get();
        staticTransfer=adopt(d->newBuffer(transfer.data(),transfer.size()*sizeof(simd_uchar4),
                                         MTL::ResourceStorageModeShared),"Diffuse colour transfer");
        resources->addAllocation(staticTransfer.get());
        auto grid=lightingGrid(trackData.lights);
        circuitLights=adopt(d->newBuffer(grid.get(),sizeof(CircuitLights),MTL::ResourceStorageModeShared),
                            "Circuit light tiles");
        resources->addAllocation(circuitLights.get());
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
        VenueMirror mirror(trackData.mesh,std::span(trackData.batches).first(groups.first[MaskedWorld]));
        if(!mirror.indices.empty()) {
            venue.count=U32(mirror.indices.size());
            venue.indices=adopt(d->newBuffer(mirror.indices.data(),mirror.indices.size()*sizeof(U32),
                                  MTL::ResourceStorageModeShared),"Reflected venue indices");
            resources->addAllocation(venue.indices.get());
            venueBatches=std::move(mirror.batches);
            venueRanges.bind(venueBatches);
        }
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
        batchBuffer=adopt(d->newBuffer(culling.ranges.data(),culling.ranges.size()*sizeof(VisibilityRange),
                                       MTL::ResourceStorageModeShared),"Camera bounds");
        resources->addAllocation(batchBuffer.get());
        auto* ranges=static_cast<const VisibilityRange*>(batchBuffer->contents());
        for(unsigned i=0;i<lightRanges.size();++i)
            lightRanges[i].bind({ranges+cameraGroups.first[i],cameraGroups.first[i+1]-cameraGroups.first[i]});
        culling.forMirrors(trackData.mesh);
        mirrorBounds=adopt(d->newBuffer(culling.ranges.data(),culling.ranges.size()*sizeof(VisibilityRange),
                                        MTL::ResourceStorageModeShared),"Mirror sight distances");
        resources->addAllocation(mirrorBounds.get());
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
    cloudGrid=texture(d,resources.get(),cloudSize,cloudSize,MTL::PixelFormatR8Unorm,
                    MTL::TextureUsageShaderRead,"Cloud density",MTL::StorageModeShared,MTL::TextureType3D);
    auto extent=MTL::Region::Make3D(0,0,0,cloudSize,cloudSize,cloudSize);
    cloudGrid->replaceRegion(extent,0,0,clouds.get()->data(),cloudSize,cloudSize*cloudSize);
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
#ifndef AUTODROMO_METAL3
    commands->beginCommandBuffer(slots[0].allocator.get());
#endif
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
    queueBarrier(distant,MTL::StageDispatch,MTL::StageFragment);
    distant->setDepthStencilState(pipes->depthWrite.get());
    distant->setRenderPipelineState(pipes->reflection.get());
    slot.args->setAddress(gpuSlice(slot.main.uniform.get()),1);
    slot.args->setTexture(gpuTexture(trees.get()),11);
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
    queueBarrier(distantSun,MTL::StageDispatch,MTL::StageFragment);
    distantSun->setRenderPipelineState(pipes->shadow.get());
    distantSun->setDepthStencilState(pipes->depthWrite.get());
    distantSun->setDepthBias(.000018f,1.02f,.00036f);
    slot.args->setTexture(gpuTexture(sky.get()),0);
    slot.args->setTexture(gpuTexture(noise.get()),1);
    bind(distantSun,slot,world.vertices.get());
    for(const auto& b:std::span(batches).first(groups.first[WireWorld])) {
        if(b.minDistance==0 && b.sphere.w<400.f)
            drawRange(distantSun,slot,world,b.first,b.count);
    }
    distantSun->endEncoding();
#ifdef AUTODROMO_METAL3
    commands->encodeSignalEvent(event.get(),1);
    commands->commit();
#else
    commands->endCommandBuffer();
    auto* buffer=commands.get();
    queue->commit(&buffer,1);
    queue->signalEvent(event.get(),1);
#endif
    waitEvent(event.get(),1);
}
void Renderer::Impl::setup(Slot& slot) {
    auto* d=gpu.get();
#ifndef AUTODROMO_METAL3
    slot.allocator=adopt(d->newCommandAllocator(),"Command allocator");
    auto desc=NS::TransferPtr(MTL4::ArgumentTableDescriptor::alloc()->init());
    desc->setMaxBufferBindCount(6);
    desc->setMaxTextureBindCount(28);
    desc->setInitializeBindings(true);
    NS::Error* error=nullptr;
    auto* table=d->newArgumentTable(desc.get(),&error);
    slot.args=adopt(table,"Argument table",error);
#endif
    slot.targetSet=residency(d,"Frame surfaces");
    slot.pass=NS::TransferPtr(api::RenderPassDescriptor::alloc()->init());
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
    camera(slot.rear,"Mirror");
    camera(slot.door[0],"Left door mirror");
    camera(slot.door[1],"Right door mirror");
    camera(slot.inset,"Corner replay",cornerWidth,cornerHeight);
    slot.skids=buffer(sizeof(TireTrail::Segment)*RubberMap::visible,"Track rubber");
    slot.trails=buffer(sizeof(TireTrail::Segment)*TireTrail::maxSegments*fieldSize,"Tyre tracks and spray");
    slot.wheelArcs=buffer(sizeof(WheelExposure),"Wheel shutter trajectories");
    slot.irradiance=buffer(sizeof(Irradiance),"Local diffuse lighting");
    slot.ceremony=buffer(sizeof(PodiumData),"Podium camera and joints");
    slot.overlay=buffer(maxHudVertices*sizeof(OverlayVertex),"Telemetry");
    slot.shadow=texture(d,resources.get(),shadowSize,shadowSize,depthFormat,targetRead,"Sun map");
    slot.carShadow=texture(d,resources.get(),CarSunPixels,CarSunPixels,depthFormat,targetRead,"Driver and chassis sun map");
    slot.dashboard=texture(d,resources.get(),448,288,hdrFormat,targetRead,"Dashboard reflection and height");
    slot.dashboardDepth=texture(d,resources.get(),448,288,depthFormat,MTL::TextureUsageRenderTarget,
                                "Dashboard depth",MTL::StorageModeMemoryless);
    slot.reflection=texture(d,resources.get(),ProbeExtent,ProbeExtent,hdrFormat,targetRead|MTL::TextureUsageShaderWrite,"Car reflections",
                            MTL::StorageModePrivate,MTL::TextureTypeCube,ProbeLevels);
    slot.reflectionLevels.bind(slot.reflection.get());
    slot.waterLine=texture(d,resources.get(),WaterLine::width,WaterLine::depth,MTL::PixelFormatR8Unorm,
                           MTL::TextureUsageShaderRead,"Swept water",MTL::StorageModeShared);
    slot.cloudShade=texture(d,resources.get(),192,192,MTL::PixelFormatR8Unorm,
                            MTL::TextureUsageShaderRead|MTL::TextureUsageShaderWrite,"Cloud shadow field");
    slot.reflectionDepth=texture(d,resources.get(),ProbeExtent,ProbeExtent,depthFormat,MTL::TextureUsageRenderTarget,
                                 "Probe depth",MTL::StorageModeMemoryless,MTL::TextureType2DArray);
}

void Renderer::Impl::resize(Slot& s,const Request& req,bool offscreen) {
    unsigned iw=std::max(1U,unsigned(std::lround(req.width*req.scale)));
    unsigned ih=std::max(1U,unsigned(std::lround(req.height*req.scale)));
    bool useFX=req.useFX && !req.adaptive && !req.preferMSL && allowSpatial && iw<req.width && ih<req.height;
    SpatialFilter* fx=nullptr;
    if(useFX) fx=scalers.acquire(gpu.get(),pipes->compiler.get(),{iw,ih,req.width,req.height},
                                counter%ringSize,offscreen);
    else scalers.clear();
    const bool wet=req.session.weather!=Weather::dry || req.session.changing();
    // The cloud integration used to cost the same at half scale as at
    // native resolution. Use fewer angular samples over wet roads under
    // load. Keep the full ray integration at each sample. The solar disc,
    // stars, mirrors and the shadow field keep their own resolution.
    const bool reduceSky=req.adaptive && req.scale<=.82f && iw<=1600 && ih<=900 &&
                       req.race.active() && !req.fullGrid && !req.tv.active && !req.clip.turn &&
                       !req.showroom() && req.climate().road()!=Weather::dry;
    const unsigned skyWidth=reduceSky?896:1344;
    const bool keepSky=s.skyView && s.skyView->width()==skyWidth;
    if(keepSky && s.iw==iw && s.ih==ih && s.ow==req.width && s.oh==req.height && bool(s.wetCars)==wet &&
       bool(s.offscreen)==offscreen && s.fx.get()==fx && bool(s.velocity)==req.motion &&
       bool(s.highlights)==req.bloom && bool(s.contacts)==req.contacts) return;
    s.targetSet->removeAllAllocations();
    s.fx.reset();s.fxFence.reset();s.upscaled.reset();s.perceptual.reset();s.offscreen.reset();
    s.velocity.reset();s.velocityMSAA.reset();
    s.highlights.reset();s.scratch.reset();s.contacts.reset();
    s.wetCars.reset();s.wetDepth.reset();
    auto* set=s.targetSet.get();
    auto* d=gpu.get();
    if(keepSky) set->addAllocation(s.skyView.get());
    else {
        s.skyView=texture(d,set,skyWidth,reduceSky?144:208,hdrFormat,
                          MTL::TextureUsageShaderRead|MTL::TextureUsageShaderWrite,
                          "Integrated sky radiance and transmittance");
        // A stopped car can change render scale at a fixed time. Rebuild
        // the cube and diffuse lighting with this slot's new sky too.
        s.probe={0,-10000,0};
    }
    // The glass occupies a fraction of the final display. Keep roughly
    // two samples per displayed pixel across the centre mirror, always
    // at the main MSAA rate. Only physical window size changes this step,
    // so dynamic resolution cannot make a distant pursuer flicker.
    auto eighths=mirrorEighths(req.width,req.height);
    auto reflector=[&](Viewport& camera,unsigned w,unsigned h,const char* name) {
        w=w*eighths/8; h=h*eighths/8;
        if(camera.color && camera.color->width()==w && camera.color->height()==h) {
            // Tile-only depth and MSAA storage cannot join a residency set.
            set->addAllocation(camera.color.get());
            return;
        }
        camera.color=texture(d,set,w,h,hdrFormat,targetRead,name);
        camera.depth=texture(d,set,w,h,depthFormat,MTL::TextureUsageRenderTarget,
                             "Mirror depth",MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
        if(samples>1) camera.multisample=texture(d,set,w,h,hdrFormat,MTL::TextureUsageRenderTarget,
                            "Mirror MSAA",MTL::StorageModeMemoryless,MTL::TextureType2D,1,samples);
    };
    reflector(s.rear,mirrorWidth,mirrorHeight,"Interior mirror");
    reflector(s.door[0],doorWidth,doorHeight,"Left door mirror");
    reflector(s.door[1],doorWidth,doorHeight,"Right door mirror");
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
        s.wetCars=texture(d,set,w,h,hdrFormat,targetRead,"Vehicles and venue on wet tarmac");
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
    if(req.contacts) s.contacts=texture(d,set,iw,ih,depthFormat,targetRead,"Contact depth");
    s.main.depth=samples==1 && s.contacts?s.contacts:
        texture(d,set,iw,ih,depthFormat,MTL::TextureUsageRenderTarget,"Tile depth",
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
#ifndef AUTODROMO_METAL3
    // Metal 4 signals the event on the queue after the drawable. In Metal 3
    // command-buffer completion already fences ALL of its resource usage.
    waitEvent(event.get(),s.sample.id+1);
#endif
    auto fb=s.feedback;
    if(dispatch_semaphore_wait(fb->semaphore,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC)))
        throw std::runtime_error("Sin respuesta de la cola de Metal");
    s.pending=false;
    if(!fb->error.empty()) throw std::runtime_error(fb->error);
    s.sample.gpuMs=fb->duration;
    s.sample.gpuEnd=fb->completed;
    s.sample.timeline=true;
    s.sample.queuedMs=(fb->started-fb->submitted)*1000.;
    s.sample.notifyMs=(fb->callback-fb->completed)*1000.;
    s.sample.resumeMs=(uptime()-fb->callback)*1000.;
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
    args->setAddress(gpuSlice(layout.get()),4);
    // Flat tracks disable the test in FrameData. Keep a valid binding.
    args->setAddress(gpuSlice((terrain?terrain:batchBuffer).get()),5);
    auto* compute=cmd->computeCommandEncoder();
    compute->setComputePipelineState(pipes->visibility.get());
    for(auto* view:{&s.rear,&s.door[0],&s.door[1],&s.inset,&s.main}) {
        if(!view->active) continue;
        args->setAddress(gpuSlice((s.mirror(*view)?mirrorBounds:batchBuffer).get()),0);
        args->setAddress(gpuSlice(view->uniform.get()),1);
        args->setAddress(gpuSlice(view->draws.get()),2);
        args->setAddress(gpuSlice(view->runs.get()),3);
        applyBindings(compute,args);
        compute->dispatchThreadgroups(MTL::Size(WorldGroups,1,1),MTL::Size(256,1,1));
    }
    // Integrate the moving cloud shell once per direction, before the
    // cube, body, glass, mirrors and road all sample the same result.
    s.usesSkyView=frame.climate.w>0 || frame.climate.y>0;
    if(s.usesSkyView) {
        compute->setComputePipelineState(pipes->cloudDeck.get());
        args->setTexture(gpuTexture(sky.get()),0);
        args->setTexture(gpuTexture(cloudGrid.get()),1);
        args->setTexture(gpuTexture(s.skyView.get()),2);
        args->setAddress(gpuSlice(s.main.uniform.get()),1);
        applyBindings(compute,args);
        compute->dispatchThreads(MTL::Size(s.skyView->width(),s.skyView->height(),1),MTL::Size(16,8,1));
        if(cloudShadows(frame.climate)) {
            compute->setComputePipelineState(pipes->cloudDepth.get());
            args->setTexture(gpuTexture(s.cloudShade.get()),2);
            applyBindings(compute,args);
            compute->dispatchThreads(MTL::Size(s.cloudShade->width(),s.cloudShade->height(),1),MTL::Size(16,8,1));
        }
    }
    compute->endEncoding();
    args->setTexture(gpuTexture(noise.get()),1);
    args->setTexture(gpuTexture(trees.get()),11);
    s.timer.mark(cmd,PassTimer::visibility);
    if(updateProbe) {
        auto* cube=begin(cmd,s,s.reflection.get(),s.reflectionDepth.get(),6);
        if(s.usesSkyView) queueBarrier(cube,MTL::StageDispatch,MTL::StageFragment);
        cube->setDepthStencilState(pipes->depthWrite.get());
        for(unsigned group=0;group<lightRanges.size();++group) {
            cube->setRenderPipelineState((group==OpaqueWorld?pipes->landProbe:pipes->reflection).get());
            bind(cube,s,world.vertices.get());
            lightRuns(lightRanges[group].around(s.probe),[&](const VisibilityRange& r) {
                const auto& b=r.source;
                float distance=simd_distance(xyz(b.sphere),s.probe);
                if(distance<b.minDistance || distance>=b.maxDistance ||
                   distance>b.sphere.w+LightBounds::probeRadius) return 0u;
                return boxFaces(xyz(r.center)-s.probe,xyz(r.extent));
            },[&](U32 offset,U32 length,U32 faces) {
                probeRuns(faces,[&](unsigned first,unsigned count) {
                    drawRange(cube,s,world,offset,length,count,first);
                });
            });
        }
        // A car usually touches one face. Include neighbours at cube
        // edges using a conservative 2.72 m sphere against all 90° cones.
        for(unsigned i=0;i<rivals;++i) if(s.reflected&(1u<<i)) {
            ++s.sample.rivalsReflected;
            V3 d=xyz(s.nearby[i])-s.probe;
            auto faces=probeFaces(d,2.72f);
            const auto& other=vehicles[unsigned(s.main.models[i])];
            auto range=other.lod.distant;
            args->setAddress(s.main.address(i),1);
            bind(cube,s,other.mesh.vertices.get());
            probeRuns(faces,[&](unsigned first,unsigned count) {
                drawRange(cube,s,other.mesh,range.first,range.count,count,first);
                s.sample.rivalTriangles+=range.count/3*count;
            });
        }
        args->setAddress(gpuSlice(s.main.uniform.get()),1);
        // Fill only uncovered rays at the far depth. Combine the sky and
        // the ridges with nearby geometry before building the roughness mips.
        cube->setRenderPipelineState(pipes->backdrop.get());
        args->setTexture(gpuTexture((s.usesSkyView?s.skyView:sky).get()),0);
        args->setTexture(gpuTexture(mountains.get()),13);
        applyBindings(cube,args);
        cube->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3,6);
        ++s.sample.draws;
        s.sample.triangles+=6;
        cube->endEncoding();
        auto* filter=cmd->computeCommandEncoder();
        s.reflectionLevels.encode(filter,args,*pipes);
        dispatchBarrier(filter);
        args->setAddress(gpuSlice(s.irradiance.get()),2);
        args->setTexture(gpuTexture(s.reflection.get()),3);
        args->setTexture(gpuTexture(sky.get()),0);
        args->setTexture(gpuTexture(noise.get()),1);
        filter->setComputePipelineState(pipes->convolve.get());
        applyBindings(filter,args);
        filter->dispatchThreadgroups(MTL::Size(1,1,1),MTL::Size(ProbeSide*ProbeSide,1,1));
        filter->endEncoding();
        s.timer.mark(cmd,PassTimer::reflection);
    }
    if(!directSun(frame.climate.y)) return;
    auto* depth=begin(cmd,s,nullptr,s.shadow.get(),1,true);
    depth->setDepthStencilState(pipes->depthWrite.get());
    depth->setDepthBias(.00015f,1.25f,.0012f);
    V3 focus=xyz(frame.vehicle)+xyz(frame.forward)*16.f;
    ShadowBounds shadow(frame.lightVP);
    for(unsigned group=0;group<lightRanges.size();++group) {
        depth->setRenderPipelineState((group==OpaqueWorld?pipes->landShadow:pipes->shadow).get());
        bind(depth,s,world.vertices.get());
        lightRuns(lightRanges[group].around(focus),[&](const VisibilityRange& r) {
            const auto& b=r.source;
            float distance=simd_distance(xyz(b.sphere),focus);
            return !b.minDistance && distance<=b.sphere.w+LightBounds::shadowRadius && shadow.sees(r);
        },[&](U32 offset,U32 length,U32) {
            drawRange(depth,s,world,offset,length);
        });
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
    args->setAddress(gpuSlice(s.main.uniform.get()),1);
    depth->endEncoding();
    // Move the existing player draw to a tighter depth target. The world
    // and opponents still cast onto the player through the larger map.
    auto* close=begin(cmd,s,nullptr,s.carShadow.get(),1,true);
    close->setDepthStencilState(pipes->depthWrite.get());
    close->setRenderPipelineState(pipes->bodyShadow.get());
    close->setDepthBias(.000018f,.67f,.00036f);
    bind(close,s,car.vertices.get());
    drawRange(close,s,car,glassCount,car.count-glassCount,1,1);
    close->endEncoding();
}
void Renderer::Impl::dashReflection(Slot& s) {
    const auto& car=vehicles[unsigned(s.model)];
    auto* enc=begin(commands.get(),s,s.dashboard.get(),s.dashboardDepth.get(),1,false,nullptr,false,true);
    queueBarrier(enc,MTL::StageFragment,MTL::StageFragment);
    enc->setDepthStencilState(pipes->sceneWrite.get());
    enc->setRenderPipelineState(pipes->dashboard.get());
    s.args->setAddress(gpuSlice(s.main.uniform.get()),1);
    s.args->setTexture(gpuTexture(s.shadow.get()),2);
    s.args->setTexture(gpuTexture(s.carShadow.get()),24);
    bind(enc,s,car.mesh.vertices.get());
    auto range=car.lod.cabin.dashboard;
    if(s.main.fullGrid || !range.count) range={car.exteriorCount,car.mesh.count-car.exteriorCount};
    drawRange(enc,s,car.mesh,range.first,range.count);
    enc->endEncoding();
}
void Renderer::Impl::wetVehicles(Slot& s) {
    auto& view=s.main;
    auto* enc=begin(commands.get(),s,s.wetCars.get(),s.wetDepth.get(),1,false,nullptr,false,true);
    enc->setDepthStencilState(pipes->sceneWrite.get());
    if(venue.count) {
        auto& frame=*static_cast<FrameData*>(view.uniform->contents());
        auto center=xyz(frame.vehicle);
        enc->setRenderPipelineState(pipes->venueReflection.get());
        s.args->setAddress(gpuSlice(view.uniform.get()),1);
        bind(enc,s,world.vertices.get());
        for(const auto& b:venueRanges.around(center)) {
            float d=simd_distance(xyz(b.sphere),center);
            if(d<b.minDistance || d>=b.maxDistance || d>b.sphere.w+LocalLightRanges::shadowRadius) continue;
            drawRange(enc,s,venue,b.first,b.count);
        }
    }
    enc->setRenderPipelineState(pipes->roadReflection.get());
    auto project=[&](const CarMesh& car,auto address,bool player) {
        auto range=player?car.lod.medium:car.lod.distant;
        s.args->setAddress(address,1);
        bind(enc,s,car.mesh.vertices.get());
        drawRange(enc,s,car.mesh,range.first,range.count);
        if(!player) s.sample.rivalTriangles+=range.count/3;
    };
    if(!s.cabin) project(vehicles[unsigned(s.model)],gpuSlice(view.uniform.get()),true);
    for(unsigned i=0;i<rivals;++i) if(view.visible[i]) {
        auto& rival=view.opponent(i);
        if(simd_distance_squared(xyz(rival.eyeTime),xyz(rival.vehicle))<square(118.f))
            project(vehicles[unsigned(view.models[i])],view.address(i),false);
    }
    s.args->setAddress(gpuSlice(view.uniform.get()),1);
    enc->endEncoding();
}
void Renderer::Impl::podiumScene(Slot& s,bool shadow) {
    auto& view=s.main;
    s.args->setAddress(gpuSlice(s.ceremony.get()),1);
    Encoder* enc;
    if(shadow) {
        enc=begin(commands.get(),s,nullptr,s.shadow.get(),1,true);
        enc->setRenderPipelineState(pipes->awardShadow.get());
        enc->setDepthStencilState(pipes->depthWrite.get());
        enc->setDepthBias(.00003f,.45f,.00033f);
    } else {
        auto* msaa=view.multisample.get();
        auto* color=view.color.get();
        enc=begin(commands.get(),s,msaa?msaa:color,view.depth.get(),1,false,msaa?color:nullptr,false,true,s.contacts.get());
        queueBarrier(enc,MTL::StageFragment,MTL::StageFragment);
        enc->setDepthStencilState(pipes->sceneWrite.get());
        enc->setRenderPipelineState(pipes->award.get());
        s.args->setTexture(gpuTexture(s.shadow.get()),2);
        s.args->setTexture(gpuTexture(banners[unsigned(s.model)].get()),4);
        s.sample.mainTriangles=(3*podiumDriver.count+podiumStage.count)/3;
    }
    bind(enc,s,podiumDriver.vertices.get());
    drawRange(enc,s,podiumDriver,0,podiumDriver.count,3,1);
    bind(enc,s,podiumStage.vertices.get());
    drawRange(enc,s,podiumStage,0,podiumStage.count);
    enc->endEncoding();
    s.args->setAddress(gpuSlice(view.uniform.get()),1);
}
void Renderer::Impl::studioShadows(Slot& s) {
    const auto& model=vehicles[unsigned(s.model)];
    s.args->setAddress(gpuSlice(s.main.uniform.get()),1);
    s.args->setTexture(gpuTexture(trees.get()),11);
    auto cast=[&](MTL::Texture* map,unsigned caster) {
        auto* enc=begin(commands.get(),s,nullptr,map,1,true);
        enc->setDepthStencilState(pipes->depthWrite.get());
        enc->setRenderPipelineState(pipes->shadow.get());
        enc->setDepthBias(.000018f,.67f,.00036f);
        bind(enc,s,model.mesh.vertices.get());
        drawRange(enc,s,model.mesh,model.glassCount,model.mesh.count-model.glassCount,1,caster);
        if(s.service) {
            bind(enc,s,pitBox.vertices.get());
            drawRange(enc,s,pitBox,0,pitBox.count,1,caster+2);
        }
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
    // same depth attachment; background shading runs at far Z.
    auto* enc=begin(commands.get(),s,msaa?msaa:color,view.depth.get(),
                    1,false,msaa?color:nullptr,false,true,s.contacts.get());
    queueBarrier(enc,MTL::StageFragment,MTL::StageFragment);
    enc->setDepthStencilState(pipes->sceneWrite.get());
    enc->setRenderPipelineState(pipes->studio.get());
    s.args->setAddress(gpuSlice(view.uniform.get()),1);
    s.args->setTexture(gpuTexture(s.shadow.get()),2);
    s.args->setTexture(gpuTexture(s.carShadow.get()),24);
    s.args->setTexture(gpuTexture(banners[unsigned(s.model)].get()),4);
    bind(enc,s,model.mesh.vertices.get());
    drawRange(enc,s,model.mesh,model.glassCount,model.mesh.count-model.glassCount,2);
    if(s.service) {
        bind(enc,s,pitBox.vertices.get());
        drawRange(enc,s,pitBox,0,pitBox.count,1,2);
        bind(enc,s,model.mesh.vertices.get());
    }
    enc->setRenderPipelineState(pipes->cyclorama.get());
    enc->setDepthStencilState(pipes->sceneRead.get());
    enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
    ++s.sample.draws;
    ++s.sample.triangles;
    enc->setRenderPipelineState(pipes->studioGlass.get());
    drawRange(enc,s,model.mesh,0,model.glassCount,2);
    s.sample.mainTriangles=2*model.mesh.count/3+1+(s.service?pitBox.count/3:0);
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
    queueBarrier(gather,MTL::StageDispatch|MTL::StageVertex,MTL::StageDispatch);
    gather->setComputePipelineState(pipes->gather.get());
    s.args->setAddress(gpuSlice(world.indices.get()),0);
    s.args->setAddress(gpuSlice(view.runs.get()),1);
    s.args->setAddress(gpuSlice(compact.get()),2);
    applyBindings(gather,s.args.get());
    gather->dispatchThreadgroups(MTL::Size(cameraGroups.first[WorldGroups],1,1),MTL::Size(128,1,1));
    gather->endEncoding();
    auto* enc=begin(commands.get(),s,msaa?msaa:color,view.depth.get(),
                    1,false,msaa?color:nullptr,blur,true,main?s.contacts.get():nullptr);
    queueBarrier(enc,MTL::StageDispatch,MTL::StageVertex);
    queueBarrier(enc,MTL::StageDispatch,MTL::StageFragment);
    queueBarrier(enc,MTL::StageFragment,MTL::StageFragment);
    enc->setRenderPipelineState((blur?pipes->worldMotion:pipes->world).get());
    enc->setDepthStencilState(pipes->sceneWrite.get());
    auto* args=s.args.get();
    args->setAddress(gpuSlice(view.uniform.get()),1);
    args->setAddress(gpuSlice(s.irradiance.get()),2);
    args->setAddress(gpuSlice(circuitLights.get()),4);
    args->setTexture(gpuTexture(s.cloudShade.get()),26);
    args->setTexture(gpuTexture(s.waterLine.get()),27);
    args->setTexture(gpuTexture((s.usesSkyView?s.skyView:sky).get()),0);
    args->setTexture(gpuTexture((main && s.rear.active?s.rear.color:sky).get()),12);
    args->setTexture(gpuTexture(mountains.get()),13);
    args->setTexture(gpuTexture(staticShadow.get()),14);
    args->setTexture(gpuTexture((land?land:noise).get()),15);
    args->setTexture(gpuTexture(s.shadow.get()),2);
    args->setTexture(gpuTexture(s.carShadow.get()),24);
    args->setTexture(gpuTexture((main && s.cabin?s.dashboard:noise).get()),25);
    args->setTexture(gpuTexture(s.reflection.get()),3);
    args->setTexture(gpuTexture(banners[unsigned(s.model)].get()),4);
    args->setTexture(gpuTexture(lcd.get()),19);
    args->setTexture(gpuTexture(response.get()),20);
    args->setTexture(gpuTexture((main && s.wetCars?s.wetCars:noise).get()),21);
    for(unsigned i=0;i<s.door.size();++i)
        args->setTexture(gpuTexture((main && s.door[i].active?s.door[i].color:sky).get()),22+i);
    for(unsigned i=0;i<surfaces.size();++i) args->setTexture(gpuTexture(surfaces[i].get()),i<6?i+5:i+10);
    auto indirect=[&](std::size_t pass) {
        // The spectator draw between these passes reuses binding 3.
        args->setAddress(gpuSlice(staticTransfer.get()),3);
        bind(enc,s,world.vertices.get());
#ifdef AUTODROMO_METAL3
        enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,MTL::IndexTypeUInt32,compact.get(),0,draws,pass*sizeof(DrawGroup));
#else
        enc->drawIndexedPrimitives(MTL::PrimitiveTypeTriangle,MTL::IndexTypeUInt32,compact->gpuAddress(),
                                   compact->length(),draws->gpuAddress()+pass*sizeof(DrawGroup));
#endif
        ++s.sample.draws;
        ++s.sample.worldDraws;
    };
    indirect(OpaqueWorld);
    const auto& camera=*static_cast<const FrameData*>(view.uniform->contents());
    bool cockpit=main && s.cabin && !view.fullGrid && lod.cabin.usable(camera);
    if(!rear) {
        enc->setRenderPipelineState((main && s.cabin?pipes->onboard:pipes->coupe)[blur].get());
        bind(enc,s,car.vertices.get());
        if(cockpit) {
            auto range=lod.cabin.solid;
            drawRange(enc,s,car,range.first,range.count);
            s.sample.mainTriangles=(range.count+lod.cabin.deck.count)/3;
        } else {
            drawRange(enc,s,car,glassCount,deckStart-glassCount);
            auto inside=view.compactBody?lod.roadDriver:view.passenger?lod.passenger:
                        IndexRange{exteriorCount,car.count-exteriorCount};
            if(inside.count) drawRange(enc,s,car,inside.first,inside.count);
            if(main) s.sample.mainTriangles=(deckStart+inside.count-glassCount+
                (view.compactBody?lod.roadRoof.count:exteriorCount-deckStart))/3;
        }
    } else if(s.wing(view) || (s.cabin && lod.wing.count)) {
        const auto& door=lod.doors[&view==&s.door[1]];
        const auto range=!s.wing(view)?lod.wing:
            (!view.fullGrid && door.usable(camera)?door.flank:lod.medium);
        enc->setRenderPipelineState(pipes->coupe[blur].get());
        bind(enc,s,car.vertices.get());
        drawRange(enc,s,car,range.first,range.count);
    }
    auto roof=cockpit?lod.cabin.deck:view.compactBody?lod.roadRoof:
              IndexRange{deckStart,exteriorCount-deckStart};
    if(!rear && roof.count) {
        enc->setRenderPipelineState(pipes->deck[blur].get());
        drawRange(enc,s,car,roof.first,roof.count);
    }
    for(unsigned i=0;i<rivals;++i) if(view.visible[i]) {
        const auto& rival=vehicles[unsigned(view.models[i])];
        const auto& mesh=rival.mesh;
        args->setAddress(view.address(i),1);
        enc->setRenderPipelineState(pipes->coupe[blur].get());
        bind(enc,s,mesh.vertices.get());
        if(main) ++s.sample.rivalsMain;
        if(auto range=view.detail[i];range.count) {
            if(range.first!=rival.lod.distant.first) {
                auto first=range.first+rival.lod.windows(range,rival.glassCount).count;
                auto deck=rival.lod.roof(range);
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
        auto inside=view.simplifyCabin[i]?rival.lod.passenger:
                    IndexRange{rival.exteriorCount,mesh.count-rival.exteriorCount};
        if(inside.count) drawRange(enc,s,mesh,inside.first,inside.count);
        if(rival.deckStart<rival.exteriorCount) {
            enc->setRenderPipelineState(pipes->deck[blur].get());
            drawRange(enc,s,mesh,rival.deckStart,rival.exteriorCount-rival.deckStart);
        }
        U32 count=rival.exteriorCount+inside.count;
        if(main) s.sample.mainTriangles+=(count-rival.glassCount)/3;
        // Count the complete range, including the glass pass below.
        s.sample.rivalTriangles+=count/3;
    }
    args->setAddress(gpuSlice(view.uniform.get()),1);
    // Cull each seating block against this camera. Instance data never
    // changes and the vertex stage animates gestures from simulation time.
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
                args->setAddress(gpuSlice(spectators.get()),3);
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
    args->setAddress(gpuSlice(view.uniform.get()),1);
    if(view.showGhost) {
        // Write only depth in the first draw. The blend then shades a single
        // outside surface, with no exposed interior or accumulation behind glass.
        args->setAddress(gpuSlice(view.ghost.get()),1);
        bind(enc,s,car.vertices.get());
        enc->setRenderPipelineState(pipes->ghostDepth[blur].get());
        enc->setDepthStencilState(pipes->sceneWrite.get());
        drawRange(enc,s,car,0,exteriorCount);
        enc->setRenderPipelineState(pipes->ghostColor[blur].get());
        enc->setDepthStencilState(pipes->frontSurface.get());
        drawRange(enc,s,car,0,exteriorCount);
        if(main) s.sample.mainTriangles+=2*exteriorCount/3;
        args->setAddress(gpuSlice(view.uniform.get()),1);
    }
    if(s.skidCount && &view!=&s.inset) {
        enc->setDepthStencilState(pipes->sceneRead.get());
        enc->setRenderPipelineState(pipes->trails[blur].get());
        bind(enc,s,s.skids.get());
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(24),6,s.skidCount);
        ++s.sample.draws;
        s.sample.triangles+=2*s.skidCount;
        if(main) s.sample.mainTriangles+=2*s.skidCount;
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
        scatter(constants,gpuSlice(view.uniform.get()));
        for(unsigned i=0;i<rivals;++i) if(view.visible[i]) scatter(view.opponent(i),view.address(i));
        args->setAddress(gpuSlice(view.uniform.get()),1);
    }
    if(main && constants.climate.x>0) {
        unsigned drops=unsigned(1200+8000*constants.climate.x);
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
void Renderer::Impl::expose(Slot& s) {
    auto* compute=commands->computeCommandEncoder();
    queueBarrier(compute,MTL::StageFragment|MTL::StageDispatch,MTL::StageDispatch);
    compute->setComputePipelineState(pipes->expose.get());
    s.args->setTexture(gpuTexture(s.main.color.get()),0);
    s.args->setTexture(gpuTexture(negative.get()),1);
    s.args->setTexture(gpuTexture(s.contacts.get()),2);
    s.args->setAddress(gpuSlice(s.main.uniform.get()),1);
    applyBindings(compute,s.args.get());
    compute->dispatchThreads(MTL::Size(s.iw,s.ih,1),MTL::Size(16,8,1));
    compute->endEncoding();
}
void Renderer::Impl::bloom(Slot& s) {
    auto* compute=commands->computeCommandEncoder();
    auto run=[&](const auto& pipe,const Texture& in,const Texture& out) {
        compute->setComputePipelineState(pipe.get());
        s.args->setTexture(gpuTexture(in.get()),0);
        s.args->setTexture(gpuTexture(out.get()),1);
        applyBindings(compute,s.args.get());
        compute->dispatchThreads(MTL::Size(out->width(),out->height(),1),MTL::Size(16,8,1));
    };
    queueBarrier(compute,MTL::StageFragment,MTL::StageDispatch);
    if(negative) queueBarrier(compute,MTL::StageDispatch,MTL::StageDispatch);
    run(pipes->highlights,negative?negative:s.main.color,s.highlights);
    dispatchBarrier(compute);
    run(pipes->bloomX,s.highlights,s.scratch);
    dispatchBarrier(compute);
    run(pipes->bloomY,s.scratch,s.highlights);
    compute->endEncoding();
}
void Renderer::Impl::composite(Slot& s,MTL::Texture* target,unsigned uiCount) {
    if(s.highlights) {
        bloom(s);
        s.timer.mark(commands.get(),PassTimer::bloom);
    }
    auto* enc=begin(commands.get(),s,s.fx?s.perceptual.get():target,nullptr);
    queueBarrier(enc,MTL::StageFragment,MTL::StageFragment);
    if(s.highlights || negative) queueBarrier(enc,MTL::StageDispatch,MTL::StageFragment);
    enc->setRenderPipelineState((s.blur?pipes->resolveMotion:pipes->resolve).get());
    s.args->setAddress(gpuSlice(s.main.uniform.get()),1);
    s.args->setAddress(gpuSlice(s.wheelArcs.get()),2);
    s.args->setTexture(gpuTexture((s.contacts?s.contacts:s.shadow).get()),3);
    s.args->setTexture(gpuTexture((negative?negative:s.main.color).get()),0);
    s.args->setTexture(gpuTexture((s.highlights?s.highlights:sky).get()),2);
    if(s.blur) s.args->setTexture(gpuTexture(s.velocity.get()),1);
    applyBindings(enc,s.args.get());
    enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
    s.sample.draws++; s.sample.triangles++;
    if(s.fx) {
        enc->updateFence(s.fxFence.get(),fragmentStage);
        enc->endEncoding();
        s.fx->encodeToCommandBuffer(commands.get());
        // Keep the drawable framebuffer-only. Blend the HUD at native resolution.
        enc=begin(commands.get(),s,target,nullptr);
        enc->waitForFence(s.fxFence.get(),fragmentStage);
        enc->setRenderPipelineState(pipes->present.get());
        s.args->setTexture(gpuTexture(s.upscaled.get()),0);
        applyBindings(enc,s.args.get());
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),3);
        s.sample.draws++; s.sample.triangles++;
    }
    if (uiCount) {
        enc->setRenderPipelineState(pipes->hud.get());
        s.args->setTexture(gpuTexture(atlas.get()),0);
        s.args->setTexture(gpuTexture((s.rear.active?s.rear.color:sky).get()),12);
        s.args->setTexture(gpuTexture((s.inset.active?s.inset.color:sky).get()),1);
        bind(enc,s,s.overlay.get());
        enc->drawPrimitives(MTL::PrimitiveTypeTriangle,NS::UInteger(0),uiCount);
        s.sample.draws++; s.sample.triangles+=uiCount/3;
    }
    enc->endEncoding();
    // Render-pass descriptors retain their attachments. Don't hold a window drawable.
    s.pass->colorAttachments()->object(0)->setTexture(nullptr);
}
void Renderer::Impl::draw(const Request& req,CA::MetalDrawable* drawable,const Request* spectator) {
    if(!req.width || !req.height || !(req.scale>=.5f && req.scale<=1.f)) throw std::runtime_error("Resolución inválida");
    Slot& s=slots[counter%ringSize];
    auto beforeWait=Clock::now();
    finish(s);
    auto start=Clock::now();
    bool timeline=perf.limit && !drawable && req.performance;
    const auto threadStart=timeline?clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID):0;
    s.model=req.car;
    s.service=req.service();
    resize(s,req,!drawable);
    if(negative && (!req.photo.active || negative->width()!=s.iw || negative->height()!=s.ih)) {
        drain();
        negative.reset();
        filmSet.reset();
    }
    if(req.photo.active) {
        if(!req.photo.sample || !s.contacts || !req.tv.active || (!negative && req.photo.sample!=1))
            throw std::runtime_error("Secuencia fotográfica incompleta");
        if(!negative) {
            filmSet=residency(gpu.get(),"Photo camera");
            negative=texture(gpu.get(),filmSet.get(),s.iw,s.ih,hdrFormat,
                             MTL::TextureUsageShaderRead|MTL::TextureUsageShaderWrite,"HDR negative");
            filmSet->commit();
        }
    }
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
    s.sample.physicsThreadMs=req.physicsThreadMs;
    s.sample.stepCount=req.steps;
    s.sample.width=s.iw; s.sample.height=s.ih;
    s.sample.outputWidth=s.ow; s.sample.outputHeight=s.oh;
    s.sample.metalFX=bool(s.fx);
    s.sample.footprintMiB=footprint; s.sample.thermal=thermal;
    s.sample.gpuMiB=gpuMiB;
    s.sample.slotWaitMs=milliseconds(beforeWait,start);
    s.sample.targetTime=req.targetPresentation;
    s.sample.callbackTime=req.callbackTime;
    s.sample.paused=req.paused;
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
        auto climate=req.climate();
        s.sample.weather=unsigned(climate.road());
        s.sample.dynamic=climate.changing;
        s.sample.rain=climate.rain;
        s.sample.waterFilm=climate.film;
        s.sample.cloudCover=climate.overcast;
        s.sample.forecastFilm=climate.film;
        s.sample.compound=unsigned(req.session.timed()?Compound::road:req.session.setup.compound);
        s.sample.pitCompound=s.sample.compound;
        s.sample.depleted=p.depleted(req.car);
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
            s.sample.grid=mine.grid;
            s.sample.qualifying=mine.qualifyingTime;
            s.sample.yellow=req.race.yellow;
            s.sample.localYellow=req.race.localYellow;
            s.sample.pitRequest=mine.callPit;
            s.sample.pitService=mine.inPit;
            s.sample.pitLeft=mine.serviceLeft;
            s.sample.stops=mine.stops;
            s.sample.sporting=mine.sportingPenalty;
            s.sample.range=req.race.range.metres;
            s.sample.energyPerLap=req.race.range.perLap;
            s.sample.goalMetres=req.race.range.target;
            s.sample.forecastFilm=req.race.expectedFilm;
            s.sample.compound=unsigned(mine.compound);
            s.sample.pitCompound=unsigned(mine.fitting);
            s.sample.incidents=mine.incidents;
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
    const auto& water=req.race.waterLine;
    if(water && frame.conditions.x>0 && !req.showroom()) {
        WaterLine::Window cells;
        int row=water.extract(hit.road.distance,cells);
        frame.waterLine={water.length(),water.density(),float(row),WaterLine::perMetre};
        fill(s.waterLine.get(),cells.data(),1);
    }
    if(spectator) paintCar(frame,req.pose,spectator->tv.subject);
    if(req.session.aids.line && !req.showroom() && !req.clip.turn && !req.tv.active && !req.trial.wrongWay &&
       !req.race.wrongWay && req.camera!=Camera::front && req.pose.gear>=0 && !req.pose.damage.wrecked()) {
        if(req.lesson.studying() && req.lesson.path) {
            Guidance::teach(frame,track,hit.road.distance,req.lesson);
        } else {
            if(!guidance) guidance.emplace(track);
            auto setup=req.session.timed()?req.session.setup.stock():req.session.setup;
            if(req.race.active()) setup.compound=req.race.entries[0].compound;
            guidance->sample(frame,hit.road.distance,req.car,req.climate().road(),req.pose,setup);
        }
    }
    frame.sun.w=track.mountain()?1.f:track.spa()?.73f:0.f;
    frame.direct.w=s.highlights?.097f:0.f;
    s.sample.bloom=bool(s.highlights);
    frame.staticLightVP=staticLight;
    frame.samples=samples;
    if(req.podium()) {
        auto ceremony=podium::scene(req);
        std::memcpy(s.ceremony->contents(),&ceremony,sizeof(ceremony));
        frame.photometry={.5f,1,1,1};
        if(s.contacts) {
            auto row=simd_transpose(ceremony.vp);
            V3 w=xyz(row.columns[3]);
            float bias=-simd_dot(xyz(row.columns[2]),w);
            float focal=.5f*s.ih*simd_length(simd_cross(xyz(row.columns[1]),w));
            frame.contactLens={bias,row.columns[2].w+bias*row.columns[3].w,focal,.76f};
            if(req.ceremony<5.63f) frame.focusLens=focusLens(ceremony.focus.w,2.2f,.40f,focal,float(s.ih));
        }
    }
    if(!req.showroom() && frame.conditions.x>0 && s.wetCars && (venue.count || req.camera!=Camera::cabin || req.race.active()))
        frame.roadPlane.w=1.f;
    s.blur=frame.shutterSeconds>0;
    s.sample.motion=s.blur;
    auto& arcs=*static_cast<WheelExposure*>(s.wheelArcs->contents());
    if(s.blur) {
        arcs={};
        projectWheels(arcs,frame,req.pose,0);
    }
    auto prepare=[&](Viewport& target,const FrameData& facing,const TrialView& timing,bool review) {
        target.active=true;
        auto& view=*static_cast<FrameData*>(target.uniform->contents());
        view=facing;
        if(s.mirror(target)) {
            view.sizes.x=view.sizes.z=float(target.color->width());
            view.sizes.y=view.sizes.w=float(target.color->height());
        }
        if(terrain && !req.frustumOnly)
            view.valley=occlusionDomain(facing,terrainLimits,static_cast<const V4*>(terrain->contents()));
        target.fullGrid=req.fullGrid;
        // At the normal follow distance the steering wheel is viewed
        // through tinted glass. Use the exterior version of the
        // driver, with full helmet, screens and the same animation. Base
        // the normal passenger decision on the output resolution.
        target.passenger=&target==&s.main && !req.fullGrid && req.height<=1080 &&
                         !req.tv.active && !req.clip.turn && !req.pose.tumble.active &&
                         (req.camera==Camera::chase || req.camera==Camera::front);
        // Below the 82% step the dispatch cost can be dominated by
        // geometry. Thin the far side of the glass on an intact car.
        // Fixed renders, damage, replays and showrooms retain the
        // detailed interior. The exterior and undertray never change.
        target.compactBody=target.passenger && req.adaptive && req.scale<.82f &&
                           req.race.active() && !req.showroom() && !req.sheet &&
                           !req.pose.damage.peak() && vehicles[unsigned(s.model)].lod.roadDriver.count;
        target.visible.fill(false);
        target.casts.fill(false);
        if(!req.showroom() && req.race.active() && target.traffic) {
            V3 focus=xyz(facing.vehicle)+xyz(facing.forward)*16.f;
            float focal=.5f*view.sizes.y*simd_length(xyz(simd_transpose(facing.vp).columns[1]));
            for(unsigned i=0;i<rivals;++i) {
                if(!req.race.onTrack(i+1)) continue;
                auto& p=req.race.opponents[i];
                auto center=xz(p.position,p.height+.68f);
                auto distance=simd_distance(xyz(facing.eyeTime),center);
                bool visible=distance<=640.f;
                for(auto& plane:facing.planes)
                    if(simd_dot(plane,vec4(center,1)) < -2.72f) {visible=false;break;}
                bool main=&target==&s.main;
                bool shadow=main && directSun(facing.climate.y) && simd_distance_squared(focus,center)<square(82.f);
                // A car behind the camera can be visible to the local cube
                // even when the overcast sky casts no directional shadows.
                bool reflected=main && updateProbe && (s.reflected&(1u<<i));
                if(!visible && !shadow && !reflected) continue;
                auto offset=static_cast<std::byte*>(target.traffic->contents())+rivalStride*i;
                auto model=req.race.entries[i+1].model;
                target.models[i]=model;
                auto& levels=vehicles[unsigned(model)].lod;
                int segment=int(req.race.entries[i+1].station/track.spacing());
                auto& rival=*reinterpret_cast<FrameData*>(offset);
                placeRival(rival,view,p,i+1,model,{&track,segment});
                rival.tireSet.x=float(req.race.entries[i+1].compound);
                if(main && visible && s.blur) projectWheels(arcs,rival,p,i+1);
                if(spectator && spectator->tv.subject==i+1)
                    paintCar(rival,p,0,spectator->session.paint,false,spectator->session.sponsor);
                target.visible[i]=visible;
                target.casts[i]=shadow;
                float density=focal/std::max(1.f,distance);
                // All reduced bodies omit the undertray. A rollover can
                // expose it to any camera, including the door mirrors.
                bool full=req.fullGrid || p.tumble.active;
                target.detail[i]=full?IndexRange{}:levels.select(density,s.mirror(target),req.tv.active);
                target.simplifyCabin[i]=!full && !req.tv.active && density<248.f;
            }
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
    s.skidCount=0;
    if(req.rubber && !req.showroom() && !req.clip.turn)
        s.skidCount=req.rubber->encode({static_cast<TireTrail::Segment*>(s.skids->contents()),RubberMap::visible},
                                      frame.eyeTime.xz,req.time);
    s.segmentCount=req.trail?req.trail->encode(segments):0;
    if(req.traffic && req.race.active() && !req.showroom()) {
        for(auto& trail:*req.traffic) {
            if(trail) s.segmentCount+=trail->encode(segments.subspan(s.segmentCount));
        }
    }
    s.cabin=!req.showroom() && req.camera==Camera::cabin;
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
        mini.sky.w=frame.sky.w;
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
    unsigned ui=drawHUD(std::span(static_cast<OverlayVertex*>(s.overlay->contents()),maxHudVertices),fonts,track,spectator?*spectator:req,perf);
    const auto prepared=timeline?Clock::now():start;
#ifdef AUTODROMO_METAL3
    commands=NS::RetainPtr(queue->commandBuffer());
    *s.args={}; // discard borrowed views before using any resized attachments
#else
    s.allocator->reset();
    commands->beginCommandBuffer(s.allocator.get());
    commands->useResidencySet(s.targetSet.get());
    if(filmSet) commands->useResidencySet(filmSet.get());
    if(drawable) commands->useResidencySet(drawable->layer()->residencySet());
#endif
    auto* ticks=commands.get();
    s.timer.begin(gpu.get(),ticks,req.profileGPU);
    if(req.podium()) podiumScene(s,true);
    else if(req.showroom()) studioShadows(s);
    else illumination(s,frame,updateProbe);
    if(req.showroom() || directSun(frame.climate.y)) s.timer.mark(ticks,PassTimer::shadow);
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
        if(req.podium()) podiumScene(s,false);
        else showroom(s);
    } else scene(s,s.main);
    s.timer.mark(ticks,PassTimer::world);
    if(negative && req.photo.sample<=Photo::samples) expose(s);
    composite(s,drawable?drawable->texture():s.offscreen.get(),ui);
    s.timer.mark(ticks,PassTimer::composite);
    auto* cmd=commands.get();
    auto feedback=s.feedback;
#ifdef AUTODROMO_METAL3
    cmd->addCompletedHandler(^(MTL::CommandBuffer* report) {
#else
    commands->endCommandBuffer();
    if(drawable) queue->wait(drawable);
    // A feedback handler belongs to this submission. Re-register it on every commit.
    s.options=NS::TransferPtr(MTL4::CommitOptions::alloc()->init());
    s.options->addFeedbackHandler(^(MTL4::CommitFeedback* report) {
#endif
        feedback->callback=uptime();
        double beginTime=report->GPUStartTime(),end=report->GPUEndTime();
        feedback->started=beginTime;
        feedback->completed=end;
        feedback->duration=(end>beginTime && beginTime>0)?(end-beginTime)*1000.:-1.;
        if(auto* issue=report->error()) feedback->error=issue->localizedDescription()->utf8String();
        dispatch_semaphore_signal(feedback->semaphore);
    });
    const auto recorded=timeline?Clock::now():start;
#ifdef AUTODROMO_METAL3
    if(drawable) cmd->presentDrawable(drawable);
    feedback->submitted=uptime();
    cmd->commit();
#else
    feedback->submitted=uptime();
    queue->commit(&cmd,1,s.options.get());
    if(drawable) {
        queue->signalDrawable(drawable);
        // CAMetalDisplayLink owns presentation scheduling for its drawable.
        drawable->present();
    }
    queue->signalEvent(event.get(),s.sample.id+1);
#endif
    s.pending=true;
    const auto done=Clock::now();
    s.sample.cpuMs=milliseconds(start,done);
    if(timeline) {
        s.sample.threadMs=double(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)-threadStart)*1.e-6;
        s.sample.prepareMs=milliseconds(start,prepared);
        s.sample.recordMs=milliseconds(prepared,recorded);
        s.sample.commitMs=milliseconds(recorded,done);
    }
    ++counter;
}
Renderer::Renderer(MTL::Device* gpu,const Track& track,const std::filesystem::path& resources,unsigned logEntries,unsigned samples,Light light)
:impl_(std::make_unique<Impl>(gpu,track,resources,logEntries,samples,light)) {}
Renderer::~Renderer() {
    try { impl_->drain(); } catch(const std::exception& e) { std::fprintf(stderr,"Metal: %s\n",e.what()); }
}
void Renderer::draw(const Request& req,CA::MetalDrawable* drawable) {
    if(auto mounted=req.activeCamera();mounted!=req.camera) {
        auto exterior=req;
        exterior.camera=mounted;
        return impl_->draw(exterior,drawable);
    }
    unsigned id=req.tv.subject;
    if(!req.tv.active || !id || !req.race.onTrack(id)) return impl_->draw(req,drawable);
    // The hero slot owns the close shadow cascade, local irradiance,
    // reflection probe and full-resolution mesh. Move the selected driver
    // into that slot for the scene only. The original timing order, audio
    // and HUD remain player-relative. All six tyre histories still draw.
    Request scene=req;
    std::swap(scene.pose,scene.race.opponents[id-1]);
    std::swap(scene.race.entries[0],scene.race.entries[id]);
    scene.car=scene.race.entries[0].model;
    scene.race.position=req.tv.position;
    scene.tv.subject=0;
    scene.session.paint={};
    impl_->draw(scene,drawable,&req);
}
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
