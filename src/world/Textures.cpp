#include "Textures.hpp"
#include "core/Jobs.hpp"
#include <ImageIO/ImageIO.h>
#include <CoreGraphics/CoreGraphics.h>
#include <stdexcept>
#include <limits>

namespace autodromo {
namespace {
// The HDR dome has no transparency. Its unused half-float channel stores
// lattice values for the moving storm layer. The origin lies at the centre
// of the texture so negative projected coordinates wrap continuously.
_Float16 cloudDensity(int i,int j) {
    V3 a=simd_fract(V3{.1031f*i,.1030f*j,.0973f*i});
    a+=simd_dot(a,a.yzx+33.33f);
    float value=(a.x+a.y)*a.z;
    return static_cast<_Float16>(value-std::floor(value));
}
template<class Pixel>
std::vector<Pixel> pixels(const std::filesystem::path& file,unsigned w,unsigned h,bool hdr=false) {
    auto url=CFURLCreateFromFileSystemRepresentation(nullptr,reinterpret_cast<const UInt8*>(file.c_str()),file.native().size(),false);
    auto src=url?CGImageSourceCreateWithURL(url,nullptr):nullptr;
    if(url) CFRelease(url);
    if (!src) throw std::runtime_error("No se pudo abrir "+file.string());
    auto image=CGImageSourceCreateImageAtIndex(src,0,nullptr);
    CFRelease(src);
    if(!image || CGImageGetWidth(image)!=w || CGImageGetHeight(image)!=h) {
        if(image) CGImageRelease(image);
        throw std::runtime_error("Textura inválida: "+file.string());
    }
    std::vector<Pixel> output(w*h);
    auto space=CGColorSpaceCreateWithName(hdr?kCGColorSpaceExtendedLinearSRGB:kCGColorSpaceSRGB);
    CGBitmapInfo info=static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast);
    if(hdr) info|=kCGBitmapFloatComponents|kCGBitmapByteOrder32Little;
    auto ctx=CGBitmapContextCreate(output.data(),w,h,hdr?32:8,w*sizeof(Pixel),space,info);
    CGColorSpaceRelease(space);
    if(ctx) {
        CGContextSetBlendMode(ctx,kCGBlendModeCopy);
        CGContextDrawImage(ctx,CGRectMake(0,0,w,h),image);
        CGContextRelease(ctx);
    }
    CGImageRelease(image);
    if(!ctx) throw std::runtime_error("ImageIO no pudo decodificar "+file.string());
    return output;
}
}
RoadTextures RoadTextures::load(const std::filesystem::path& directory) {
    constexpr const char* names[]={"asphalt_track_diff_1k.jpg","asphalt_track_nor_gl_1k.jpg",
        "aerial_asphalt_01_diff_1k.jpg","sandy_gravel_diff_1k.jpg","aerial_grass_rock_diff_1k.jpg",
        "gravel_concrete_diff_1k.jpg","rock_face_diff_1k.jpg","rock_face_nor_gl_1k.jpg",
        "concrete_wall_005_diff_1k.jpg","asphalt_track_rough_1k.jpg"};
    static_assert(std::size(names)==count+1);
    std::array<std::future<std::vector<simd_uchar4>>,std::size(names)> jobs;
    for(unsigned i=0;i<jobs.size();++i)
        jobs[i]=assetJob([path=directory/names[i]]{return pixels<simd_uchar4>(path,side,side);});
    RoadTextures out;
    for(unsigned i=0;i<out.channels.size();++i) out.channels[i]=jobs[i].get();
    auto rough=jobs.back().get();
    for(std::size_t i=0;i<rough.size();++i) out.channels[1][i].w=rough[i].x;
    return out;
}

Atmosphere skyFor(const std::filesystem::path& root,Light light) {
    switch(light) {
        case Light::afternoon:return loadDaylight(root/"qwantani_late_afternoon_puresky_2k.hdr",-58.f);
        case Light::sunset:return loadDaylight(root/"lonely_road_afternoon_puresky_2k.hdr",-73.f);
        case Light::day:return loadDaylight(root/"kloofendal_38d_partly_cloudy_puresky_2k.hdr");
    }
    throw std::runtime_error("Iluminación desconocida");
}
Atmosphere loadDaylight(const std::filesystem::path& file,float azimuth) {
    constexpr unsigned width=2048,height=1024;
    auto env=pixels<V4>(file,width,height,true);
    // Find the solar disk in the upper hemisphere. Rotate it to illuminate the straight.
    float peak=0;
    unsigned brightest=0,clipped=0;
    V2 saturatedCenter{};
    for(unsigned i=0;i<env.size()/2;++i) {
        auto radiance=xyz(env[i]);
        float y=simd_dot(radiance,V3{.2126f,.7152f,.0722f});
        if(!std::isfinite(y)) {
            ++clipped;
            saturatedCenter+=V2{float(i%width),float(i/width)};
        } else if(y>peak) {peak=y;brightest=i;}
    }
    // ImageIO can supply a 16-bit float image even when the destination
    // context is 32-bit float. The sun exceeds 65504 on the clear skies.
    // Only accept an isolated saturated disk with bright, finite neighbours.
    if(peak<=0 || clipped>32 || (clipped && peak<100.f)) throw std::runtime_error("HDR sin radiancia válida");
    if(clipped) {
        auto center=saturatedCenter/float(clipped);
        brightest=unsigned(std::lround(center.y))*width+unsigned(std::lround(center.x));
    }
    float elevation=90.f-180.f*(brightest/width+.5f)/height;
    auto a=buildAtmosphere(elevation,azimuth);
    a.imageWidth=width;
    a.imageHeight=height/2;
    a.skyShift=(brightest%width+.5f)/width-(std::atan2(a.sun.z,a.sun.x)/tau+.5f);
    auto atmosphere=std::move(a.sky);
    a.sky.resize(width*height/2);
    // Remove the disk from sky irradiance so the analytic sun isn't counted twice.
    // Normalize absolute exposure with the clear-sky model at the measured elevation.
    V3 integral{};
    for(unsigned y=0;y<height/2;++y) {
        float zenith=pi*(y+.5f)/height;
        V3 sum{};
        for(unsigned x=0;x<width;++x) {
            auto& pixel=env[y*width+x];
            int dx=std::abs(int(x)-int(brightest%width)),dy=int(y)-int(brightest/width);
            dx=std::min(dx,int(width)-dx);
            if(dx*dx+dy*dy<64) pixel=env[y*width+(brightest%width+12)%width];
            if(!std::isfinite(pixel.x) || !std::isfinite(pixel.y) || !std::isfinite(pixel.z))
                throw std::runtime_error("Radiancia no finita fuera del disco solar");
            sum+=xyz(pixel);
        }
        integral+=sum*(std::cos(zenith)*std::sin(zenith)*pi*tau/(width*height));
    }
    if(!(simd_reduce_min(integral)>0)) throw std::runtime_error("HDR con irradiancia inválida");
    // Transfer a small fraction of the direct beam into the diffuse lobe for
    // this partly cloudy environment. This is an exposure assumption, not weather data.
    float cloudFraction=elevation>30.f?.082f:.031f;
    auto ambient=a.diffuse+a.direct*cloudFraction;
    float scale=simd_reduce_add(ambient)/simd_reduce_add(integral);
    a.direct*=1.f-cloudFraction;
    // Register the model's non-linear elevation grid with the equirectangular sky.
    // Add low-altitude haze and integrate the result so sky and paint share exposure.
    V3 skyIrradiance{};
    for(unsigned y=0;y<height/2;++y) {
        float zenith=pi*(y+.5f)/height, mu=std::cos(zenith);
        float fy=std::clamp(std::sqrt(mu)*Atmosphere::height-.5f,0.f,float(Atmosphere::height-1));
        int y0=int(fy),y1=std::min(Atmosphere::height-1,y0+1);
        V3 haze=ambient*V3{.52f,.69f,.86f}*std::exp(-7.8f*mu);
        V3 sum{};
        for(unsigned x=0;x<width;++x) {
            unsigned i=y*width+x;
            float fx=wrapped(((x+.5f)/width-a.skyShift)*Atmosphere::width-.5f,float(Atmosphere::width));
            auto row=[&](int k) {
                auto texel=[&](int j) {
                    auto p=atmosphere[k*Atmosphere::width+j%Atmosphere::width];
                    return V3{float(p.x),float(p.y),float(p.z)};
                };
                return simd_mix(texel(int(fx)),texel(int(fx)+1),fx-int(fx));
            };
            V3 air=simd_mix(row(y0),row(y1),fy-y0);
            V3 c=xyz(env[i])*scale*V3{.79f,.86f,.97f}+.24f*air+haze;
            c=simd_clamp(c,V3{0,0,0},V3{12,12,12});
            a.sky[i]=simd_half4{static_cast<_Float16>(c.x),static_cast<_Float16>(c.y),static_cast<_Float16>(c.z),
                                 cloudDensity(int(x)-int(width/2),int(y)-int(height/4))};
            sum+=c;
        }
        skyIrradiance+=sum*(mu*std::sin(zenith)*pi*tau/(width*height));
    }
    a.diffuse=skyIrradiance;
    // Use horizontal illumination to choose a fixed exposure per session.
    // Partial adaptation preserves changes in apparent brightness.
    a.exposure=std::clamp(std::sqrt(.75f/(a.diffuse.y+a.sun.y*a.direct.y)),1.f,2.1f);
    return a;
}
}
