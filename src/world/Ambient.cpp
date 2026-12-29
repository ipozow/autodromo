#include "Ambient.hpp"
#include <fstream>
#include <array>

namespace autodromo {
namespace {
using U64=std::uint64_t;
constexpr std::array<char,8> format{'A','D','S','K','Y','0','0','2'};
struct Header {
    std::array<char,8> name;
    U64 vertices,indices,checksum;
};
static_assert(sizeof(Header)==32);

// Hash the vertex stream in drawing order and the light transport of each vertex.
// Do not bind a bundle to the last bit of a system sinf() implementation.
U64 signature(const Mesh& mesh,std::span<const simd_uchar4> shadow) {
    U64 result=14695981039346656037ull;
    for(size_t i=0;i<mesh.vertices.size();++i) {
        const Vertex& v=mesh.vertices[i];
        U64 key=U64(v.tag)<<32 | v.rgb;
        result=(result^key)*1099511628211ull;
        auto c=shadow[i];
        key=U64(c.x)<<24 | U64(c.y)<<16 | U64(c.z)<<8 | c.w;
        result=(result^key)*1099511628211ull;
    }
    for(U32 index:mesh.indices) result=(result^index)*1099511628211ull;
    return result;
}
}
void saveAmbient(const std::filesystem::path& file,const Mesh& mesh,std::span<const simd_uchar4> shadow) {
    if(shadow.size()!=mesh.vertices.size()) throw std::runtime_error("Número de muestras de visibilidad incorrecto");
    Header h{format,mesh.vertices.size(),mesh.indices.size(),signature(mesh,shadow)};
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out.write(reinterpret_cast<const char*>(&h),sizeof(h));
    out.write(reinterpret_cast<const char*>(shadow.data()),shadow.size_bytes());
    out.close();
    if(!out) throw std::runtime_error("No se pudo guardar la oclusión del circuito");
}
std::vector<simd_uchar4> loadAmbient(const std::filesystem::path& file,Mesh& mesh) {
    std::ifstream in(file,std::ios::binary);
    Header h{};
    if(!in.read(reinterpret_cast<char*>(&h),sizeof(h)) || h.name!=format ||
       h.vertices!=mesh.vertices.size() || h.indices!=mesh.indices.size())
        throw std::runtime_error("Falta la oclusión del circuito o corresponde a otra geometría");
    std::vector<simd_uchar4> shadow(mesh.vertices.size());
    if(!in.read(reinterpret_cast<char*>(shadow.data()),shadow.size()*sizeof(simd_uchar4)) ||
       in.peek()!=std::char_traits<char>::eof() || h.checksum!=signature(mesh,shadow))
        throw std::runtime_error("Los datos de luz y la geometría del circuito no coinciden");
    for(size_t i=0;i<mesh.vertices.size();++i) {
        auto& rgb=mesh.vertices[i].rgb;
        auto authored=rgb>>24;
        U32 combined=authored+(shadow[i].w*(255u-authored)+127u)/255u;
        rgb=(rgb&0xffffffu)|(combined<<24);
    }
    return shadow;
}
}
