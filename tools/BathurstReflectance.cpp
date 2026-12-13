// Offline reader for the selected Copernicus Sentinel-2 L2A numerical bands.
// See docs/mount-panorama.md for the source item, byte ranges and conditions.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <vector>
#include <zlib.h>

namespace {
constexpr double rad=std::numbers::pi/180.;
constexpr double a=6378137.,e=.00669437999014,k=.9996;
constexpr double zoneMeridian=147.;
constexpr double phi=-33.45*rad;
const double den=1-e*std::pow(std::sin(phi),2);
const double east=rad*a*std::cos(phi)/std::sqrt(den);
const double south=rad*a*(1-e)/std::pow(den,1.5);
struct Point {double x,z;};

// WGS84 / UTM 55S. Geographic source bounds and the horizontal scale match
// tools/bathurst.py. Only the strips that contain the valley are read.
Point sampleAt(double x,double z) {
    double lon=149.555806 + x/(east*1.0061252);
    double lat=(-33.438944 - z/(south*1.0061252))*rad;
    double c=std::cos(lat),s=std::sin(lat),u=std::tan(lat);
    double N=a/std::sqrt(1-e*s*s),T=u*u,ep=e/(1-e),C=ep*c*c;
    double A=(lon-zoneMeridian)*rad*c,A2=A*A;
    double M=a*((1-e/4-3*e*e/64-5*e*e*e/256)*lat
        -(3*e/8+3*e*e/32+45*e*e*e/1024)*std::sin(2*lat)
        +(15*e*e/256+45*e*e*e/1024)*std::sin(4*lat)-35*e*e*e/3072*std::sin(6*lat));
    double E=500000+k*N*A*(1+A2*((1-T+C)/6+A2*(5-18*T+T*T+72*C-58*ep)/120));
    double Y=10000000+k*(M+N*u*A2*(.5+A2*((5-T+9*C+4*C*C)/24+
                     A2*(61-58*T+T*T+600*C-330*ep)/720)));
    return {(E-699960)/10-2048-.5,(6400000-Y)/10-9216-.5};
}
void require(bool test) {
    if(!test) throw std::runtime_error("Formato, cobertura o intervalo de Sentinel-2 inesperados");
}
using Buffer=std::vector<std::uint8_t>;
Buffer bytes(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto n=f.tellg();
    require(n>0 && n<8*1024*1024);
    Buffer data(static_cast<std::size_t>(n));
    f.seekg(0);
    require(bool(f.read(reinterpret_cast<char*>(data.data()),n)));
    return data;
}
struct Band {
    static constexpr int w=3072,h=2048;
    std::vector<std::uint16_t> cells;
    Band(const std::filesystem::path& folder,const char* band):cells(w*h) {
        const auto file=(folder/band).string();
        auto header=bytes(file+".index");
        require(header.size()>=1300);
        auto read=[&](unsigned p){return unsigned(header[p])|(unsigned(header[p+1])<<8)|
            (unsigned(header[p+2])<<16)|(unsigned(header[p+3])<<24);};
        require(read(4)==8 && read(18)==10980 && read(30)==10980);
        std::vector<std::uint16_t> unpacked(1024*1024);
        for(unsigned row=9;row<=10;++row) {
            auto block=bytes(file+"."+std::to_string(row));
            for(unsigned col=2;col<=4;++col) {
                unsigned idx=row*11+col;
                unsigned start=read(726+4*idx)-read(726+4*(row*11+2));
                unsigned size=read(242+4*idx);
                require(std::size_t(start)+size<=block.size());
                uLongf length=unpacked.size()*2;
                require(uncompress(reinterpret_cast<Bytef*>(unpacked.data()),&length,
                    block.data()+start,size)==Z_OK && length==unpacked.size()*2);
                for(unsigned j=0;j<1024;++j) {
                    auto* out=cells.data()+((row-9)*1024+j)*w+1024*(col-2);
                    std::uint16_t value=0;
                    for(unsigned i=0;i<1024;++i) out[i]=value+=unpacked[1024*j+i];
                }
            }
        }
        auto values=cells;
        auto median=values.begin()+values.size()/2;
        std::nth_element(values.begin(),median,values.end());
        std::printf("%s median %d nonzero min %d\n",band,*median,*std::min_element(values.begin(),values.end(),
            [](unsigned l,unsigned r){return !r?bool(l):l && l<r;}));
    }
    double operator()(Point p) const {
        require(p.x>=0 && p.z>=0 && p.x<w-1 && p.z<10980-9216-1);
        int x=int(p.x),z=int(p.z);
        auto row=[&](int j){
            auto idx=j*w+x;
            require(cells[idx] && cells[idx+1]);
            return std::lerp(double(cells[idx]),double(cells[idx+1]),p.x-x);
        };
        return std::lerp(row(z),row(z+1),p.z-z)*.0001;
    }
};
}

int main(int argc,char** argv) {
    if(argc!=3) return 1;
    static_assert(std::endian::native==std::endian::little);
    try {
        std::filesystem::path source=argv[1];
        Band red(source,"B04"),green(source,"B03"),blue(source,"B02"),nir(source,"B08");
        auto pit=sampleAt(0,0);
        std::printf("origin %.2f %.2f | R %.4f G %.4f B %.4f NIR %.4f\n",
                     pit.x,pit.z,red(pit),green(pit),blue(pit),nir(pit));
        constexpr unsigned w=2048,h=1536;
        std::vector<std::array<std::uint8_t,4>> data(w*h);
        auto byte=[](double v){return std::uint8_t(std::lround(std::clamp(v,0.,1.)*255));};
        for(unsigned j=0;j<h;++j) for(unsigned i=0;i<w;++i) {
            Point p=sampleAt(-10240.+10*i+5.,-9600.+10*j+5.);
            auto r=red(p),g=green(p),b=blue(p),n=nir(p);
            double ndvi=(n-r)/std::max(.0001,n+r);
            data[j*w+i]={byte(r*3.5),byte(g*3.5),byte(b*3.5),byte((ndvi+.2)/1.2)};
        }
        std::ofstream out(argv[2],std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()),data.size()*4);
        out.close();
        require(bool(out));
    } catch(const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what());
        return 2;
    }
}
