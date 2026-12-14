#!/usr/bin/env python3
"""Bake the Spa road, relief and canopy from pinned SPW samples, offline.

See docs/spa.md for the projection, source catalogues and limitations.
"""
import argparse
import array
import bisect
import gzip
import hashlib
import json
import math
from pathlib import Path
import struct
import sys

SOURCE = {"center.json", "height.json", "relief.gz"}


def verify(folder):
    manifest = (folder / "SHA256SUMS").read_text().splitlines()
    files = {line.split()[1]: line.split()[0] for line in manifest}
    if set(files) != SOURCE or len(manifest) != len(SOURCE):
        raise ValueError("Unexpected Spa input manifest")
    for name, expected in files.items():
        if hashlib.sha256((folder / name).read_bytes()).hexdigest() != expected:
            raise ValueError(f"Unexpected data in {name}")


def running(points):
    arc=[0.]
    for a,b in zip(points,points[1:]+points[:1]):
        arc.append(arc[-1]+math.dist(a,b))
    return arc

def interpolate(q,values,domain):
    i=bisect.bisect_right(domain,q)-1
    t=(q-domain[i])/(domain[i+1]-domain[i])
    return tuple(a+t*(b-a) for a,b in zip(values[i],values[(i+1)%len(values)]))

def resample(points,count):
    d=running(points)
    return [interpolate(d[-1]*i/count,points,d) for i in range(count)]

def smooth(values,dev):
    radius=math.ceil(3.25*dev)
    kernel=[math.exp(-.5*(j/dev)**2) for j in range(-radius,radius+1)]
    weights=[k/sum(kernel) for k in kernel]
    seq=values[-radius:]+values+values[:radius]
    return [sum(w*v for w,v in zip(weights,seq[i:i+len(kernel)])) for i in range(len(values))]

def xy(pts):
    # A periodic cubic interpolant with tangents in metres of chord distance.
    curve=[]
    for j,b in enumerate(pts):
        a,c,d=pts[j-1],pts[(j+1)%len(pts)],pts[(j+2)%len(pts)]
        gap=math.dist(b,c)
        span=math.ceil(gap)
        for k in range(span):
            t=k/span
            curve.append(tuple(b[i]+t*t*(3-2*t)*(c[i]-b[i])+gap*t*(1-t)*(
                (1-t)*(c[i]-a[i])/(math.dist(a,b)+gap)-t*(d[i]-b[i])/(gap+math.dist(c,d)))
                for i in range(2)))
    raw=resample(curve,8192)
    # More support on the fast arcs, less across La Source and the chicane.
    axes=[]
    for dim in (0,1):
        arr=[p[dim] for p in raw]
        tight=smooth(arr,7.75)
        broad=smooth(arr,17.)
        merged=[]
        for i in range(len(arr)):
            s=i*7004/len(arr)
            blend=max(0., min(1., (min(abs(s-a) for a in (235,2260,2350,2890,6610,6660))-22)/46))
            merged.append((1-blend)*tight[i]+blend*broad[i])
        axes.append(merged)
    return resample(list(zip(*axes)),8192)


def bake(folder, path):
    verify(folder)
    center=json.loads((folder/"center.json").read_text())
    measured=json.loads((folder/"height.json").read_text())
    if len(center) != 185 or len(measured) != 1024 or max(measured)-min(measured) < 100:
        raise ValueError("Incompatible centreline or height survey")
    line=xy(center)
    # Reject spikes in the bare-earth samples. Preserve continuous grade through
    # Eau Rouge and over the crest. A wrap-around filter avoids a join at zero.
    if max(abs(a-b) for a,b in zip(measured,measured[1:]+measured[:1])) >= 1.3:
        raise ValueError("Excessive jump between elevation samples")
    expanded=[measured[i//8]+(measured[(i//8+1)%1024]-measured[i//8])*(i%8)/8 for i in range(8192)]
    heights=smooth(expanded,14.0)
    def route(scale):
        return [(x*scale,z*scale,y-365.) for (x,z),y in zip(line,heights)]
    lo,hi=.98,1.02
    for _ in range(32):
        mid=(lo+hi)/2
        if running(route(mid))[-1]<7004:lo=mid
        else:hi=mid
    loop=resample(route(mid),4096)
    if abs(running(loop)[-1]-7004) >= .18:
        raise ValueError("Unexpected course length")
    contours=gzip.decompress((folder/"relief.gz").read_bytes())
    end=780*1170
    start=end+640*480
    if len(contours) != start+1120**2:
        raise ValueError("Unexpected grid sizes")
    with path.open("wb") as f:
        f.write(struct.pack("<8sif",b"SPA00001",len(loop),7004.))
        for point in loop:f.write(struct.pack("<3f",*point))
        def terrain(data,w,h,x,z,pixel):
            f.write(struct.pack("<ii4f",w,h,(x+pixel/2)*mid,(z+pixel/2)*mid,pixel*mid,pixel*mid))
            # Convert 3.53 m bins into relative centimetres. Separable
            # filtering keeps the quantised contours out of the light normals.
            lut=[round(100*(341.6+(i-40)*900/255-365)) for i in range(122)]
            g=[lut[i] for i in data]
            for stride in [1,w,1,w]:
                a=g.copy()
                for j in range(stride,len(g)-stride):
                    if stride!=1 or j%w not in (0,w-1):a[j]=(g[j-stride]+2*g[j]+g[j+stride]+2)//4
                g=a
            b=array.array("h",g)
            if sys.byteorder!="little":b.byteswap()
            b.tofile(f)
        terrain(contours[:end],780,1170,-1680,-3030,4)
        terrain(contours[end:start],640,480,-10240,-5750,32)
        # Average to ten-metre patches for vegetation placement.
        data=contours[start:]
        f.write(struct.pack("<3f",-2800*mid,-2790*mid,10*mid))
        f.write(bytes((data[i]+data[i+1]+data[i+1120]+data[i+1121]+2)//4
                      for j in range(0,1120,2) for i in range(j*1120,(j+1)*1120,2)))
    print(f"Spa-Francorchamps | arc {running(loop)[-1]:.3f} m | range {max(heights)-min(heights):.3f} m | XY x{mid:.8f}")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="Directory containing the SPW samples and their manifest")
    parser.add_argument("path", type=Path, help="Destination .bht file")
    args = parser.parse_args()
    bake(args.folder, args.path)
