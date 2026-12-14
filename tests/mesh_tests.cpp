#include "Check.hpp"
#include "core/Jobs.hpp"
#include "world/Atmosphere.hpp"
#include "world/Textures.hpp"
#include "world/Scenery.hpp"
#include "world/Ambient.hpp"
#include "render/Coverage.hpp"
#include <fstream>
#include <array>
using namespace autodromo;
// The Metal compiler drops unused material branches per mesh domain. Catch
// any new asset that would be submitted through the other specialization.
bool matchesShader(unsigned material,bool vehicle) {
    switch(Material(material)) {
        case Matte:return true;
        case Paint:case Carbon:case Rubber:case Rim:case Polished:case Glass:case RearLight:
        case HeadLight:case Cockpit:case Seat:case Brake:case Screen:case Mirror:case Deck:
        case Plate:case StopLight:case ReverseLight:case Grille:case Rotor:case LapDisplay:return vehicle;
        case Road:case Stripe:case Kerb:case Runoff:case Gravel:case Grass:case Rock:case Concrete:
        case Rail:case Leaves:case Trunk:case Water:case BuildingGlass:case Banner:case Wire:
        case Lamp:case DistanceBoard:case Flag:case Bough:case Pasture:case Sandstone:
        case WallPaint:case Barrier:case LetteredBarrier:case Sign:case TrackClock:case PitNumber:return !vehicle;
        case MaterialCount:break;
    }
    return false;
}
int main(int argc,char** argv) {
    CHECK(argc==4);
    auto folder=std::filesystem::path(argv[1]).parent_path();
    auto sky=assetJob([]{return buildAtmosphere();});
    auto noise=assetJob([]{return buildNoise();});
    for(const auto* name:{"Cala.admesh","Bruma.admesh","Filo.admesh"}) {
        Mesh car=Mesh::load(folder/name);
        CHECK(car.cabinFirst>0 && car.cabinFirst<car.indices.size() && car.cabinFirst%3==0);
        unsigned screens=0;
        for(unsigned i=0;i<car.indices.size();++i) {
            const auto& v=car.vertices[car.indices[i]];
            if((v.tag&65535)==Screen || (v.tag>>16)==Steering) {
                CHECK(i>=car.cabinFirst);
                ++screens;
            }
        }
        CHECK(screens>100);
        U32 original=car.cabinFirst;
        for(U32 invalid:{original+1,U32(car.indices.size()+3)}) {
            car.cabinFirst=invalid;
            bool bad=false;
            try {car.validate();} catch(const std::runtime_error&) {bad=true;}
            CHECK(bad);
        }
        car.cabinFirst=original;
        std::array<unsigned,PartCount> parts{};
        unsigned bright=0,occluded=0;
        for(auto& v:car.vertices) {
            CHECK(matchesShader(v.tag&65535,true));
            ++parts[v.tag>>16];
            unsigned ao=v.rgb>>24;
            bright+=ao<10;
            occluded+=ao>188;
            if((v.tag&65535)==Screen || (v.tag&65535)==RearLight) CHECK(ao==0);
        }
        CHECK(bright>2000 && occluded>2000);
        for(unsigned i=Body;i<PartCount;++i) CHECK(parts[i]>100);
        auto deck=splitCoverage(car,car.glassCount,car.cabinFirst-car.glassCount);
        CHECK(deck>car.glassCount && deck<car.cabinFirst);
        for(U32 i=0;i<car.indices.size();++i)
            CHECK(needsCoverage(car.vertices[car.indices[i]].tag)==(i>=deck && i<car.cabinFirst));
        std::printf("%s | %zu triangles\n",name,car.indices.size()/3);
        car.indices[1]=U32(car.vertices.size());
        bool rejected=false;
        try { car.validate(); } catch(const std::exception&) { rejected=true; }
        CHECK(rejected);
    }
    auto tmp=folder/"truncated.test";
    std::ofstream(tmp) << "ADMESH";
    bool rejected=false;
    try { (void)Mesh::load(tmp); } catch(const std::exception&) { rejected=true; }
    std::filesystem::remove(tmp);
    CHECK(rejected);
    auto daylightSky=loadDaylight(std::filesystem::path(argv[2])/"kloofendal_38d_partly_cloudy_puresky_2k.hdr");
    std::printf("Photo sky elevation %.2f diffuse %.3f %.3f %.3f\n",std::asin(daylightSky.sun.y)*180/pi,daylightSky.diffuse.x,daylightSky.diffuse.y,daylightSky.diffuse.z);
    CHECK(daylightSky.sun.y>.50f && daylightSky.sun.y<.75f);
    auto prior=daylightSky.sun.y,exposure=daylightSky.exposure;
    for(auto time:{Light::afternoon,Light::sunset}) {
        auto a=skyFor(argv[2],time);
        CHECK(a.sun.y<prior && a.sun.y>.12f && a.direct.x>a.direct.z && a.exposure>exposure);
        CHECK(simd_reduce_min(a.diffuse)>0 && simd_reduce_max(a.diffuse)<.4f);
        for(auto pixel:a.sky) {
            for(unsigned i=0;i<3;++i) CHECK(std::isfinite(float(pixel[i])) && pixel[i]>=0);
        }
        prior=a.sun.y;exposure=a.exposure;
    }
    auto maps=RoadTextures::load(argv[2]);
    CHECK(maps.channels[0].size()==1024*1024);
    CrowdMesh fans;
    fans.mesh.validate();
    U32 cursor=0;
    for(auto level:fans.level) {
        CHECK(level.first==cursor && level.count>=72 && level.count%3==0);
        cursor+=level.count;
    }
    CHECK(cursor==fans.mesh.indices.size() && fans.level[0].count>fans.level[1].count &&
          fans.level[1].count>fans.level[2].count);
    for(auto& point:fans.mesh.vertices) CHECK(point.rgb<4);
    for(auto layout:circuits) {
        Track road(layout,argv[2]);
        auto scene=buildScenery(road,argv[2]);
        scene.mesh.validate();
        for(auto& v:scene.mesh.vertices) CHECK(v.tag<MaterialCount && matchesShader(v.tag,false));
        CHECK(scene.ridgeIndices>0);
        auto& crowd=scene.audience;
        CHECK(road.elevated()==!crowd.blocks.empty());
        U32 occupied=0;
        for(auto& section:crowd.blocks) {
            CHECK(section.first==occupied && section.count && occupied+section.count<=crowd.seats.size());
            for(U32 k=0;k<section.count;++k) {
                auto& fan=crowd.seats[occupied+k];
                CHECK(simd_distance(xyz(fan.seat),xyz(section.bounds))+1<section.bounds.w);
                CHECK(fan.seat.w>.8f && fan.seat.w<1.15f && std::abs(fan.facing.w)<1);
                CHECK(std::abs(std::hypot(fan.facing.x,fan.facing.y)-1)<.001f);
            }
            occupied+=section.count;
        }
        CHECK(occupied==crowd.seats.size());
        std::printf("%s | %u spectators in %zu blocks\n",road.name(),occupied,crowd.blocks.size());
        if(road.spa()) {
            CHECK(scene.reflectance.empty() && occupied>6000);
            loadAmbient(folder/belgianAmbient,scene.mesh);
        }
        if(road.mountain()) {
            CHECK(road.stations().size()==WallSteps && road.length()==float(WallLength));
            CHECK(scene.reflectance.size()==fieldWidth*fieldHeight);
            // Never attach a stale visibility field to reordered scenery.
            std::swap(scene.mesh.indices[0],scene.mesh.indices[1]);
            bool stale=false;
            try {loadAmbient(argv[3],scene.mesh);}
            catch(const std::runtime_error&) {stale=true;}
            CHECK(stale);
            std::swap(scene.mesh.indices[0],scene.mesh.indices[1]);
            loadAmbient(argv[3],scene.mesh);
            size_t shade=0,light=0,walls=0,painted=0;
            std::array<std::array<unsigned,WallSteps/WallPeriod+1>,2> stencil{};
            for(auto& v:scene.mesh.vertices) {
                if((v.tag==WallPaint || v.tag==Barrier || v.tag==LetteredBarrier) && (v.rgb>>24)>35) ++walls;
                if(v.tag==LetteredBarrier) {
                    unsigned station=unsigned(std::round(std::abs(v.u)/road.spacing()));
                    CHECK(station<=WallSteps && station%WallPeriod<=3);
                    stencil[v.u>0][station/WallPeriod]|=1u<<(station%WallPeriod);
                    ++painted;
                }
                if(v.tag==Road) {
                    shade+=(v.rgb>>24)>9;
                    light+=(v.rgb>>24)<=1;
                }
            }
            std::printf("Ambient | %zu shaded road vertices | %zu open | %zu wall contacts\n",shade,light,walls);
            CHECK(painted>1200 && painted%12==0);
            for(auto& side:stencil) for(unsigned bits:side) CHECK(bits==0 || bits==15);
            CHECK(walls>1000 && light>12000 && shade>100);
        }
        std::printf("World %zu triangles | %zu batches\n",
                     scene.mesh.indices.size()/3,scene.batches.size());
        U32 total=0;
        for(const auto& b:scene.batches) {
            CHECK(b.first==total && b.count%3==0 && b.count>0 && b.maxDistance>b.minDistance);
            for(U32 i=0;i<b.count;++i) {
                V3 v=scene.mesh.vertices[scene.mesh.indices[b.first+i]].position();
                CHECK(simd_distance(v,xyz(b.sphere))<=b.sphere.w+.1f);
            }
            total+=b.count;
        }
        CHECK(total==scene.mesh.indices.size());
        auto cutout=groupCoverage(scene);
        CHECK(cutout.first[MaskedWorld]>0 && cutout.first[MaskedWorld]<cutout.first[WireWorld]);
        CHECK(cutout.first[WireWorld]<scene.batches.size() && cutout.first[WorldGroups]==scene.batches.size());
        std::vector<bool> visited(total/3);
        U32 grouped=0;
        for(std::size_t j=0;j<scene.batches.size();++j) {
            auto& b=scene.batches[j];
            CHECK(b.count>0 && b.first%3==0 && b.count%3==0 && b.first+b.count<=total);
            grouped+=b.count;
            for(U32 i=b.first;i<b.first+b.count;++i) {
                if(i%3==0) {
                    CHECK(!visited[i/3]);
                    visited[i/3]=true;
                }
                auto& v=scene.mesh.vertices[scene.mesh.indices[i]];
                CHECK(needsCoverage(v.tag)==(j>=cutout.first[MaskedWorld]));
                CHECK((v.tag==Wire)==(j>=cutout.first[WireWorld]));
                CHECK(simd_distance(v.position(),xyz(b.sphere))<=b.sphere.w+.1f);
            }
        }
        CHECK(grouped==total);
    }
    auto light=sky.get();
    CHECK(simd_length(light.sun)>.999f && light.direct.z<light.direct.x);
    CHECK(light.diffuse.x>0 && light.diffuse.y>0 && light.diffuse.z>0);
    for(auto color:light.sky) CHECK(std::isfinite(float(color.x)) && float(color.y)>=0);
    CHECK(noise.get().data.size()==Noise::size*Noise::size);
    std::printf("Sun %.3f %.3f %.3f sky %.3f %.3f %.3f\n",light.direct.x,light.direct.y,light.direct.z,
        light.diffuse.x,light.diffuse.y,light.diffuse.z);
    auto invalid=assetJob([]{return Mesh::load("missing-admesh.test");});
    rejected=false;
    try { (void)invalid.get(); } catch(const std::exception&) { rejected=true; }
    CHECK(rejected);
}
