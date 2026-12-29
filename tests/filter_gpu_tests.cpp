#include "Check.hpp"
#include "FilterMotion.hpp"
#include <string_view>
#include "render/Filtering.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>

using namespace autodromo;
namespace {
using Bytes=std::vector<std::uint8_t>;

Owned<MTL::Texture> image(MTL::Device* gpu,MTL::ResidencySet* set,MTL::PixelFormat format,
                          unsigned w,unsigned h,unsigned levels,bool cube=false) {
    auto desc=NS::TransferPtr(MTL::TextureDescriptor::alloc()->init());
    desc->setTextureType(cube?MTL::TextureTypeCube:MTL::TextureType2D);
    desc->setPixelFormat(format);
    desc->setWidth(w);
    desc->setHeight(h);
    desc->setStorageMode(MTL::StorageModeShared);
    desc->setUsage(MTL::TextureUsageShaderRead|MTL::TextureUsageShaderWrite);
    desc->setMipmapLevelCount(levels);
    auto map=adopt(gpu->newTexture(desc.get()),"Filter test");
    set->addAllocation(map.get());
    return map;
}

void populate(MTL::Texture* texture) {
    unsigned nc=texture->pixelFormat()==MTL::PixelFormatR8Unorm?1:4;
    const auto w=texture->width(),h=texture->height();
    Bytes bytes(w*h*nc);
    for(unsigned y=0;y<h;++y) for(unsigned x=0;x<w;++x) {
        // Several sub-pixel dots, a thin baseline and an alternating
        // pattern that must average to half in linear light.
        auto i=(y*w+x)*nc;
        bytes[i]=y==h-1?255:(x*3+7*y)%13?0:252;
        if(nc==4) {
            bytes[i+1]=(x+y)%2?255:0;
            bytes[i+2]=(37*x+157*y)%256;
            bytes[i+3]=(x+2*y)%2?224:32;
        }
    }
    texture->replaceRegion(MTL::Region::Make2D(0,0,w,h),0,bytes.data(),w*nc);
}
double decode(double v) {
    v/=255.;
    return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);
}
double encode(double v) {
    return 255.*(v<=.0031308?v*12.92:1.055*std::pow(v,1./2.4)-.055);
}
void checkMaterial(MTL::Texture* texture) {
    unsigned nc=texture->pixelFormat()==MTL::PixelFormatR8Unorm?1:4;
    const bool color=texture->pixelFormat()==MTL::PixelFormatRGBA8Unorm_sRGB;
    auto w=texture->width(),h=texture->height();
    auto read=[&](unsigned level,NS::UInteger width,NS::UInteger height) {
        Bytes bytes(width*height*nc);
        texture->getBytes(bytes.data(),width*nc,MTL::Region::Make2D(0,0,width,height),level);
        return bytes;
    };
    double worst=0.;
    auto src=read(0,w,h);
    for(unsigned l=1;l<texture->mipmapLevelCount();++l) {
        const auto nw=w/2,nh=h/2;
        auto dst=read(l,nw,nh);
        for(unsigned y=0;y<nh;++y) for(unsigned x=0;x<nw;++x) for(unsigned c=0;c<nc;++c) {
            // Independent area integral in source pixel coordinates. The
            // opacity channel stays linear even when RGB uses sRGB.
            double a=double(y)*h/nh,b=double(y+1)*h/nh,integral=0;
            for(unsigned j=unsigned(a);j<b;++j) {
                double overlap=std::min(b,double(j+1))-std::max(a,double(j));
                for(unsigned i=x*2;i<x*2+2;++i) {
                    auto t=src[(j*w+i)*nc+c];
                    integral+=overlap*(color && c!=3?decode(t):t);
                }
            }
            double expected=integral/(2*(b-a));
            if(color && c!=3) expected=encode(expected);
            worst=std::max(worst,std::abs(dst[(y*nw+x)*nc+c]-expected));
        }
        src.swap(dst);
        w=nw;
        h=nh;
    }
    std::printf("Material %u × %u | worst error %.3f / 255\n",
                unsigned(texture->width()),unsigned(texture->height()),worst);
    CHECK(worst<(color?1.75:.6));
}

using Pixel=std::array<__fp16,4>;
using Face=std::vector<Pixel>;
static_assert(sizeof(Pixel)==8);
Face panel(unsigned face) {
    constexpr unsigned side=ProbeExtent;
    Face data(side*side);
    for(unsigned y=0;y<side;++y) for(unsigned x=0;x<side;++x) {
        auto& p=data[y*side+x];
        p[0]=(face+1)*.227f;
        p[1]=((x+y)&1)?2.f:0.f;
        p[2]=x<49 && y<129?5.f:.05f;
        p[3]=(x+3*y)%19==0?1.f:0.f;
    }
    return data;
}
void fillCube(MTL::Texture* cube) {
    constexpr auto n=ProbeExtent;
    for(unsigned face=0;face<6;++face)
        cube->replaceRegion(MTL::Region::Make2D(0,0,n,n),0,face,panel(face).data(),n*sizeof(Pixel),n*n*sizeof(Pixel));
}
// Exact solid angle in steradians of the quadrilateral formed by the
// four corners. All six faces share the same weights up to rotation.
double primitive(int i,int j) {
    const double x=i*2./double(ProbeExtent)-1,y=j*2./double(ProbeExtent)-1;
    return std::atan2(x*y,std::sqrt(1+x*x+y*y));
}
void checkCube(MTL::Texture* cube) {
    constexpr unsigned n=ProbeExtent;
    std::vector<double> weight(n*n);
    for(unsigned y=0;y<n;++y) for(unsigned x=0;x<n;++x)
        weight[n*y+x]=primitive(x+1,y+1)+primitive(x,y)-primitive(x+1,y)-primitive(x,y+1);
    std::array<double,ProbeLevels> sum{},error{};
    for(unsigned face=0;face<6;++face) {
        auto full=panel(face);
        for(unsigned level=1;level<ProbeLevels;++level) {
            const unsigned side=n>>level;
            Face result(side*side);
            cube->getBytes(result.data(),side*sizeof(Pixel),side*side*sizeof(Pixel),
                           MTL::Region::Make2D(0,0,side,side),level,face);
            for(unsigned y=0;y<side;++y) for(unsigned x=0;x<side;++x) {
                auto p=result[y*side+x];
                CHECK(std::abs(p[0]-full[0][0])<.001f && std::abs(p[1]-1.f)<.001f);
                std::array<double,2> energy{};
                double area=0;
                for(unsigned j=y<<level;j<((y+1)<<level);++j) for(unsigned i=x<<level;i<((x+1)<<level);++i) {
                    unsigned k=n*j+i;
                    area+=weight[k];
                    for(int c=0;c<2;++c) energy[c]+=weight[k]*full[k][c+2];
                }
                for(int c=0;c<2;++c) {
                    sum[level]+=energy[c];
                    error[level]+=std::abs(energy[c]-p[c+2]*area);
                }
            }
        }
    }
    for(unsigned i=1;i<ProbeLevels;++i) {
        std::printf("Environment L%u | relative integrated error %.5f%%\n",i,100*error[i]/sum[i]);
        CHECK(error[i]<.00085*sum[i]);
    }
}
}
int main(int argc,char** argv) {
    CHECK(argc==2 || argc==3);
    auto pool=NS::TransferPtr(NS::AutoreleasePool::alloc()->init());
    auto gpu=NS::TransferPtr(MTL::CreateSystemDefaultDevice());
    CHECK(gpu);
    if(argc==3) {
        std::string_view mode=argv[2];
        CHECK(mode=="--motion" || mode=="--steering" || mode=="--contacts");
        if(mode=="--contacts") filtertest::contacts(gpu.get(),argv[1]);
        else if(mode=="--steering") filtertest::steering(gpu.get(),argv[1]);
        else filtertest::motion(gpu.get(),argv[1]);
        return 0;
    }
    Pipelines pipes(gpu.get(),std::filesystem::path(argv[1])/"Race.metallib",4);
    auto desc=NS::TransferPtr(MTL::ResidencySetDescriptor::alloc()->init());
    NS::Error* error=nullptr;
    auto* allocated=gpu->newResidencySet(desc.get(),&error);
    auto set=adopt(allocated,"Test textures",error);
    auto shapes=std::array{
        image(gpu.get(),set.get(),MTL::PixelFormatR8Unorm,2048,1120,8),
        image(gpu.get(),set.get(),MTL::PixelFormatRGBA8Unorm,256,192,8),
        image(gpu.get(),set.get(),MTL::PixelFormatRGBA8Unorm_sRGB,256,256,9)};
    for(auto& map:shapes) populate(map.get());
    auto cube=image(gpu.get(),set.get(),hdrFormat,ProbeExtent,ProbeExtent,ProbeLevels,true);
    fillCube(cube.get());
    set->commit();
#ifdef AUTODROMO_METAL3
    auto queue=adopt(gpu->newCommandQueue(),"Filter queue");
    auto command=NS::RetainPtr(queue->commandBuffer());
    auto args=std::make_unique<Bindings>();
#else
    auto queue=adopt(gpu->newMTL4CommandQueue(),"Filter queue");
    auto allocator=adopt(gpu->newCommandAllocator(),"Allocator");
    auto command=adopt(gpu->newCommandBuffer(),"Commands");
    auto event=adopt(gpu->newSharedEvent(),"Event");
    auto format=NS::TransferPtr(MTL4::ArgumentTableDescriptor::alloc()->init());
    format->setMaxTextureBindCount(2);
    format->setInitializeBindings(true);
    auto* table=gpu->newArgumentTable(format.get(),&error);
    auto args=adopt(table,"Arguments",error);
#endif
    MaterialLevels materials;
    CubeLevels reflection;
    reflection.bind(cube.get());
    queue->addResidencySet(set.get());
#ifndef AUTODROMO_METAL3
    command->beginCommandBuffer(allocator.get());
#endif
    auto* compute=command->computeCommandEncoder();
    for(auto& map:shapes) materials.encode(compute,args.get(),pipes,map.get());
    reflection.encode(compute,args.get(),pipes);
    compute->endEncoding();
#ifdef AUTODROMO_METAL3
    command->commit();
    command->waitUntilCompleted();
    CHECK(!command->error());
#else
    command->endCommandBuffer();
    auto* cmd=command.get();
    queue->commit(&cmd,1);
    queue->signalEvent(event.get(),1);
    CHECK(event->waitUntilSignaledValue(1,15000));
#endif
    for(auto& map:shapes) checkMaterial(map.get());
    checkCube(cube.get());
}
