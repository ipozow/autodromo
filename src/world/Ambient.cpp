#include "Ambient.hpp"
#include <fstream>
#include <array>

namespace autodromo {
namespace {
using U64=std::uint64_t;
constexpr std::array<char,8> format{'A','D','S','K','Y','0','0','1'};
struct Header {
    std::array<char,8> name;
    U64 vertices,indices,checksum;
};
static_assert(sizeof(Header)==32);

// Hash the vertex stream in drawing order and the byte assigned to each vertex.
// Do not bind a bundle to the last bit of a system sinf() implementation.
U64 signature(const Mesh& mesh,std::span<const std::uint8_t> shadow) {
    U64 result=14695981039346656037ull;
    for(size_t i=0;i<mesh.vertices.size();++i) {
        const Vertex& v=mesh.vertices[i];
        const U64 key=(U64(v.tag)<<40)|(U64(v.rgb)<<8)|shadow[i];
        result=(result^key)*1099511628211ull;
    }
    for(U32 index:mesh.indices) result=(result^index)*1099511628211ull;
    return result;
}
}
void saveAmbient(const std::filesystem::path& file,const Mesh& mesh,std::span<const std::uint8_t> shadow) {
    if(shadow.size()!=mesh.vertices.size()) throw std::runtime_error("Número de muestras de visibilidad incorrecto");
    Header h{format,mesh.vertices.size(),mesh.indices.size(),signature(mesh,shadow)};
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out.write(reinterpret_cast<const char*>(&h),sizeof(h));
    out.write(reinterpret_cast<const char*>(shadow.data()),shadow.size());
    out.close();
    if(!out) throw std::runtime_error("No se pudo guardar la oclusión del circuito");
}
void loadAmbient(const std::filesystem::path& file,Mesh& mesh) {
    std::ifstream in(file,std::ios::binary);
    Header h{};
    if(!in.read(reinterpret_cast<char*>(&h),sizeof(h)) || h.name!=format ||
       h.vertices!=mesh.vertices.size() || h.indices!=mesh.indices.size())
        throw std::runtime_error("Falta la oclusión del circuito o corresponde a otra geometría");
    std::vector<std::uint8_t> shadow(mesh.vertices.size());
    if(!in.read(reinterpret_cast<char*>(shadow.data()),shadow.size()) ||
       in.peek()!=std::char_traits<char>::eof() || h.checksum!=signature(mesh,shadow))
        throw std::runtime_error("Los datos de luz y la geometría del circuito no coinciden");
    for(size_t i=0;i<mesh.vertices.size();++i) {
        auto& rgb=mesh.vertices[i].rgb;
        auto authored=rgb>>24;
        U32 combined=authored+(shadow[i]*(255u-authored)+127u)/255u;
        rgb=(rgb&0xffffffu)|(combined<<24);
    }
}
}
