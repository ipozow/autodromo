#include "Mesh.hpp"
#include <array>
#include <fstream>
#include <algorithm>

namespace autodromo {
namespace {
struct Header {
    std::array<char,8> signature{'A','D','M','E','S','H',4,0};
    U32 vertices{},indices{},glassCount{},cabinFirst{};
};
static_assert(sizeof(Header)==24);
}
void Mesh::validate() const {
    if (vertices.empty() || indices.empty() || indices.size()%3!=0)
        throw std::runtime_error("Geometría vacía o incompleta");
    if(cabinFirst>=indices.size() || cabinFirst%3) throw std::runtime_error("Rango de cabina inválido");
    if(glassCount%3 || glassCount>cabinFirst) throw std::runtime_error("Rango de cristales inválido");
    for(auto& v:vertices) {
        float nsq=simd_length_squared(v.normal());
        if (!(simd_length_squared(v.position())<1.e12f && nsq>.96f && nsq<1.04f
             && std::isfinite(v.u) && std::isfinite(v.v) && (v.tag&65535)<MaterialCount
             && (v.tag>>16)<PartCount)) throw std::runtime_error("Vértice o material inválido");
    }
    for(size_t k=0;k<indices.size();++k) {
        auto i=indices[k];
        if(i>=vertices.size()) throw std::runtime_error("Índice inválido");
        if(glassCount && (((vertices[i].tag&65535)==Glass)!=(k<glassCount)))
            throw std::runtime_error("Submalla de cristales dañada");
    }
}
void Mesh::save(const std::filesystem::path& file) const {
    validate();
    Header h;
    h.vertices=U32(vertices.size()); h.indices=U32(indices.size()); h.cabinFirst=cabinFirst; h.glassCount=glassCount;
    std::ofstream f(file, std::ios::binary);
    f.write(reinterpret_cast<char*>(&h),sizeof(h));
    f.write(reinterpret_cast<const char*>(vertices.data()),vertices.size()*sizeof(Vertex));
    f.write(reinterpret_cast<const char*>(indices.data()),indices.size()*sizeof(U32));
    f.close();
    if (!f) throw std::runtime_error("Error escribiendo "+file.string());
}
Mesh Mesh::load(const std::filesystem::path& file) {
    std::ifstream f(file,std::ios::binary|std::ios::ate);
    auto bytes=f.tellg();
    f.seekg(0);
    Header h;
    if (!f.read(reinterpret_cast<char*>(&h),sizeof(h)) || h.signature!=Header{}.signature
        || h.vertices>2000000 || h.indices>12000000 || h.cabinFirst>=h.indices || h.cabinFirst%3
        || std::uint64_t(bytes)!=sizeof(h)+sizeof(Vertex)*h.vertices+sizeof(U32)*h.indices)
        throw std::runtime_error("Modelo ausente, truncado o incompatible: "+file.string());
    Mesh m;
    m.cabinFirst=h.cabinFirst; m.glassCount=h.glassCount;
    m.vertices.resize(h.vertices); m.indices.resize(h.indices);
    f.read(reinterpret_cast<char*>(m.vertices.data()),sizeof(Vertex)*h.vertices);
    f.read(reinterpret_cast<char*>(m.indices.data()),sizeof(U32)*h.indices);
    if(!f) throw std::runtime_error("Fallo de lectura de malla");
    m.validate();
    return m;
}
U32 Builder::vertex(V3 p,V3 n,SurfaceStyle style,V2 uv) {
    mesh.vertices.push_back({p.x,p.y,p.z,n.x,n.y,n.z,uv.x,uv.y,
                             U32(style.material)|(U32(style.part)<<16),style.color});
    return U32(mesh.vertices.size()-1);
}
void Builder::quad(V3 a,V3 b,V3 c,V3 d,SurfaceStyle style,V3 normal,V2 uvStart,V2 uvEnd) {
    V3 n=unit(normal,unit(simd_cross(b-a,d-a)));
    // The seven wire periods per metre repeat over any whole metre.
    // Keep interpolation local even at kilometre six on the mountain.
    if(style.material==Wire) {
        float origin=std::floor(uvStart.x);
        uvStart.x-=origin;
        uvEnd.x-=origin;
    }
    U32 base=vertex(a,n,style,uvStart);
    vertex(b,n,style,V2{uvEnd.x,uvStart.y});
    vertex(c,n,style,uvEnd);
    vertex(d,n,style,V2{uvStart.x,uvEnd.y});
    tri(base,base+1,base+2); tri(base,base+2,base+3);
}
void Builder::box(V3 center,V3 size,SurfaceStyle style) {
    orientedBox(center,V3{size.x*.5f,0,0},V3{0,size.y*.5f,0},V3{0,0,size.z*.5f},style);
}
void Builder::orientedBox(V3 center,V3 dx,V3 dy,V3 dz,SurfaceStyle style) {
    for(float s:{-1.f,1.f}) {
        auto face=[&](V3 n,V3 a,V3 b) {
            V3 o=center+s*n;
            quad(o-a-b,o+a-b,o+a+b,o-a+b,style,s*n);
        };
        face(dx,dy,dz); face(dy,dz,dx); face(dz,dx,dy);
    }
}
void Builder::beam(V3 a,V3 b,float width,float depth,SurfaceStyle style,V3 up) {
    V3 direction=unit(b-a);
    if (std::abs(simd_dot(up,direction))>.999f) up=V3{0,0,1};
    V3 side=unit(simd_cross(up,direction),V3{1,0,0});
    orientedBox((a+b)*.5f,(b-a)*.5f,side*width*.5f,unit(simd_cross(side,direction))*depth*.5f,style);
}
void Builder::tube(V3 a,V3 b,float r,SurfaceStyle style,int segments,bool closed) {
    V3 axis=unit(b-a);
    V3 x=unit(simd_cross(axis,V3{0,1,0}),V3{1,0,0}), y=simd_cross(axis,x);
    U32 base=U32(mesh.vertices.size());
    for (int i=0;i<=segments;++i) {
        float u=float(i)/segments;
        V3 n=std::cos(tau*u)*x+std::sin(tau*u)*y;
        U32 p=vertex(a+r*n,n,style,V2{u,0});
        vertex(b+r*n,n,style,V2{u,1});
        if(i>0) { tri(p-2,p-1,p); tri(p,p-1,p+1); }
    }
    if (!closed) return;
    for (int k=0;k<2;++k) {
        V3 normal=k?axis:-axis;
        U32 center=vertex(k?b:a,normal,style,V2{.5f,.5f});
        for(int i=0;i<=segments;++i) {
            U32 p=vertex(mesh.vertices[base+2*i+k].position(),normal,style);
            if(i>0) tri(center,p-1,p);
        }
    }
}
void Builder::ring(V3 center,V3 axis,float major,float minor,SurfaceStyle style,int segments,int sides) {
    axis=unit(axis);
    V3 x=unit(simd_cross(axis,V3{0,1,0}),V3{1,0,0}), y=simd_cross(axis,x);
    for (int i=0;i<=segments;++i) {
        float u=float(i)/segments;
        V3 radial=std::cos(tau*u)*x+std::sin(tau*u)*y;
        for(int j=0;j<=sides;++j) {
            float v=float(j)/sides;
            V3 n=radial*std::cos(tau*v)+axis*std::sin(tau*v);
            U32 p=vertex(center+major*radial+minor*n,n,style,V2{u,v});
            if(i && j){tri(p-sides-2,p-sides-1,p);tri(p-sides-2,p,p-1);}
        }
    }
}
}
