#pragma once

// Source and destination views bind disjoint mip levels. Metal decodes
// sRGB on read and encodes on write. Premultiplied foliage, normal maps,
// terrain indices and single-channel masks stay linear.
float4 readPair(texture2d<float,access::read> src,uint2 p) {
    return .5f*(src.read(p)+src.read(p+uint2(1,0)));
}
kernel void reduceMaterial(texture2d<float,access::read> src [[texture(0)]],
                           texture2d<float,access::write> dst [[texture(1)]],
                           uint2 p [[thread_position_in_grid]]) {
    dst.write(.5f*(readPair(src,p*2)+readPair(src,p*2+uint2(0,1))),p);
}
// The final sign and land levels have 15 -> 7 and 3 -> 1 rows.
// Integrate the full vertical extent, including the last fractional row.
kernel void reduceOddRows(texture2d<float,access::read> src [[texture(0)]],
                          texture2d<float,access::write> dst [[texture(1)]],
                          uint2 grid [[threads_per_grid]],uint2 p [[thread_position_in_grid]]) {
    float h=float(grid.y);
    float4 a=readPair(src,p*2);
    float4 b=readPair(src,p*2+uint2(0,1));
    float4 c=readPair(src,p*2+uint2(0,2));
    dst.write(((h-p.y)*a+h*b+(p.y+1)*c)/(2.f*h+1.f),p);
}

// Filter the 32 × 32 texels under one texel of level five. Every
// group reads level zero and owns all its output texels exclusively.
// Reuse the top left element of each quad after the group barrier.
kernel void probeMips(texturecube<half,access::read> source [[texture(0)]],
                      texturecube<half,access::write> image [[texture(1)]],
                      uint3 block [[threadgroup_position_in_grid]],
                      uint lane [[thread_index_in_threadgroup]]) {
    threadgroup half4 tile[256];
    threadgroup float area[256];
    uint face=block.z;
    uint2 t=uint2(lane&15,lane>>4);
    uint2 dst=block.xy*16+t;
    uint2 p=dst*2;
    float4 a=float4(source.read(p,face))+float4(source.read(p+uint2(1,0),face));
    float4 b=float4(source.read(p+uint2(0,1),face))+float4(source.read(p+1,face));
    half4 color=half4((a+b)*.25f);
    image.write(color,dst,face,0);
    tile[lane]=color;
    // At grazing angles the same area of a cube face covers less of
    // the sphere. Integrate solid angle from the 128 x 128 texel centres.
    float2 uv=(float2(dst)+.5f)*(4.f/float(ProbeExtent))-1.f;
    float r=rsqrt(1.f+dot(uv,uv));
    area[lane]=r*r*r;
    for(uint level=2;level<ProbeLevels;++level) {
        threadgroup_barrier(mem_flags::mem_threadgroup);
        uint side=32>>level;
        if(lane<side*side) {
            uint2 local=uint2(lane%side,lane/side);
            uint stride=1u<<(level-2);
            uint first=(local.y*16+local.x)*stride*2;
            uint i1=first+stride,i2=first+16*stride,i3=first+17*stride;
            float w=area[first]+area[i1]+area[i2]+area[i3];
            float4 top=float4(tile[first])*area[first]+float4(tile[i1])*area[i1];
            float4 bottom=float4(tile[i2])*area[i2]+float4(tile[i3])*area[i3];
            color=half4((top+bottom)/w);
            area[first]=w;
            image.write(color,block.xy*side+local,face,level-1);
            tile[first]=color;
        }
    }
}
