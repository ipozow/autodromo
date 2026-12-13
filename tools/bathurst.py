#!/usr/bin/env python3
"""Bake a local metric circuit from the two NSW spatial datasets. Offline only.
See docs/mount-panorama.md for the source queries, grants and limitations.
"""
import argparse
from bisect import bisect_right
from hashlib import sha256
import json
from math import atan2, cos, dist, exp, floor, hypot, pi, radians, sin, sqrt
from pathlib import Path
from struct import pack, unpack_from

LENGTH = 6213.0
COUNT = 4096
ORIGIN = (149.555806, -33.438944)
PHI = radians(-33.45)
E2 = .00669437999014
DENOM = 1 - E2 * sin(PHI)**2
EAST = pi / 180 * 6378137 * cos(PHI) / sqrt(DENOM)
SOUTH = pi / 180 * 6378137 * (1-E2) / DENOM**1.5
ROADS = {"PIT STRAIGHT", "MOUNTAIN STRAIGHT", "BROCKS SKYLINE", "CONROD STRAIGHT"}


def project(lon, lat):
    return (lon - ORIGIN[0])*EAST, (ORIGIN[1] - lat)*SOUTH


class Elevation:
    """Read a single-band little-endian tiled Float32 geospatial grid (no codec)."""
    def __init__(self, path):
        buf = path.read_bytes()
        if buf[:4] != b'II*\0':
            raise ValueError("Expected uncompressed little-endian GeoTIFF")
        directory, = unpack_from("<I", buf, 4)
        tags = {}
        for i in range(unpack_from("<H", buf, directory)[0]):
            p = directory + 2 + i * 12
            key, t, n, offset = unpack_from("<HHII", buf, p)
            if t in (3, 4, 12):
                code, size = {3: ('H', 2), 4: ('I', 4), 12: ('d', 8)}[t]
                tags[key] = unpack_from("<" + str(n) + code, buf, p+8 if size*n <= 4 else offset)
        if (tags[258], tags[259], tags[277], tags[339]) != ((32,), (1,), (1,), (3,)):
            raise ValueError("Unexpected elevation sample format")
        w, h = self.w, self.h = tags[256][0], tags[257][0]
        tw, th = tags[322][0], tags[323][0]
        x, z = project(*tags[33922][3:5])
        self.dx, self.dz = tags[33550][0] * EAST, tags[33550][1] * SOUTH
        self.x, self.z = x + self.dx/2, z + self.dz/2
        stride = (w + tw - 1)//tw
        self.samples = []
        for j in range(h):
            for i in range(stride):
                tile = tags[324][j//th*stride + i]
                row = unpack_from("<" + str(tw) + "f", buf, tile+(j%th)*tw*4)
                self.samples.extend(row[:min(w - i*tw, tw)])
        if len(self.samples) != w*h or not all(300 < v < 1800 for v in self.samples):
            raise ValueError("Incomplete DEM")

    def __call__(self, x, z):
        u, v = (x-self.x)/self.dx, (z-self.z)/self.dz
        i, j = floor(u), floor(v)
        if not 0 <= i < self.w-1 or not 0 <= j < self.h-1:
            raise ValueError("Extrapolated elevation")
        a = j*self.w+i
        row = lambda p: self.samples[p]*(1-u+i) + self.samples[p+1]*(u-i)
        return row(a)*(1-v+j) + row(a+self.w)*(v-j)


def survey(path):
    segments = [f["geometry"]["paths"][0] for f in json.loads(path.read_text())["features"]
                if f["attributes"]["roadnamebase"] in ROADS]
    if len(segments) != 27:
        raise ValueError("Review road data revisions before baking")
    points = [project(*p) for p in next(s for s in segments if dist(s[0], ORIGIN)<.00001
                                       and s[1][0] > s[0][0])]
    segments = [s for s in segments if project(*s[0]) != points[0]]
    while segments:
        d, i, sign = min((dist(points[-1], project(*s[0 if a == 1 else -1])), i, a)
                         for i, s in enumerate(segments) for a in (1, -1))
        if d > .1:
            raise ValueError("Disconnected road")
        segment = segments.pop(i)[::sign]
        points.extend(project(*p) for p in segment[1:])
    if dist(points[0], points[-1]) > .1:
        raise ValueError("The loop does not close")
    return points[::-1][:-1]


def resample(points, count, start=0):
    ring = points + [points[0]]
    arc = [0.]
    for a, b in zip(ring, ring[1:]):
        arc.append(arc[-1] + dist(a, b))
    out = []
    for i in range(count):
        d = (start + i * arc[-1] / count) % arc[-1]
        k = min(len(points)-1, bisect_right(arc, d)-1)
        t = (d-arc[k])/(arc[k+1]-arc[k])
        out.append(tuple(a+(b-a)*t for a, b in zip(ring[k], ring[k+1])))
    return out, arc[-1]


def smooth(values, sigma):
    n = len(values)
    weights = [exp(-.5*(i/sigma)**2) for i in range(1, int(4*sigma)+1)]
    divisor = 1 + 2*sum(weights)
    return [(value + sum((values[j-k]+values[(j+k)%n])*w for k, w in enumerate(weights, 1))) / divisor
            for j, value in enumerate(values)]

# Different radii for public road junctions, open sweepers and tightly spaced
# Esses. Distances here refer to the uncorrected survey starting at Hell Corner.
def corner_filter(s):
    if s < 50 or s > 6140:
        return 21.
    if 5610 < s < 5780:
        return 14.
    if 1400 < s < 1710 or 3460 < s < 3600:
        return 10.
    if 2970 < s < 3250:
        return 8.
    if 5100 < s < 5170:
        return 10.
    return 16.


def linework(points, dem):
    path, raw = resample(points, round(sum(dist(points[i-1], p) for i,p in enumerate(points))))
    east, south = zip(*path)
    coords = {}
    for width in (8., 10., 14., 16., 21.):
        coords[width] = list(zip(smooth(east, width), smooth(south, width)))
    # Blend between kernel widths continuously, never change the projection mid-bend.
    n = len(path)
    widths = smooth([corner_filter(i) for i in range(n)], 16.)
    plan = []
    for i, radius in enumerate(widths):
        radius = min(21., max(8., radius))
        hi, lo = min(w for w in coords if w >= radius), max(w for w in coords if w <= radius)
        u = (radius - lo)/(hi-lo) if hi>lo else 0
        plan.append(tuple(x*(1-u)+y*u for x,y in zip(coords[lo][i], coords[hi][i])))
    height = smooth([dem(x,z) for x,z in plan], 13.)
    # Limit isolated photogrammetry spikes, then integrate the grade as a loop.
    # Work in relative heights. No geodetic altitude is displayed to the player.
    increments = [height[i]-height[i-1] for i in range(n)]
    runs = [dist(plan[i-1], plan[i]) for i in range(n)]
    slope = 1/6.13
    bounded = [max(-d*slope, min(d*slope, x)) for d,x in zip(runs,increments)]
    residual = sum(bounded)
    free = sum(d for dh,d in zip(bounded,runs) if abs(dh)<.08*d)
    y = 0.
    for i in range(n):
        y += bounded[i] - (residual * runs[i]/free if abs(bounded[i])<.08*runs[i] else 0.)
        height[i] = y
    height = smooth(height, 3.)
    base = sum(dem(*xy)-v for xy,v in zip(plan,height))/n
    height = [h+base-700. for h in height]
    lo,hi = .95,1.05
    for _ in range(40):
        factor=(lo+hi)/2
        d = sum(hypot(dx*factor,height[i]-height[i-1]) for i,dx in enumerate(runs))
        if d < LENGTH: lo=factor
        else: hi=factor
    line = [(x*factor,z*factor,h) for (x,z),h in zip(plan,height)]
    sampled, length = resample(line, COUNT, -321.)
    print(f"Survey {raw:.2f} m, horizontal scale {factor:.7f}, stations {COUNT}, 3D {length:.3f} m")
    return sampled, factor


def compile_course(folder, out):
    near, far = [Elevation(folder/f) for f in ("terrain-site.tif","bathurst-valley.tif")]
    stations, scale = linework(survey(folder / "eje.json"), near)
    data = bytearray(pack("<8sIf", b"BATH0001", COUNT, LENGTH))
    for x, z, h in stations:
        data += pack("<3f", x, z, h)
    for dem in near, far:
        data += pack("<II4f",dem.w,dem.h,dem.x*scale,dem.z*scale,dem.dx*scale,dem.dz*scale)
        # Relative to 700 m, in centimetres. All cropped samples fit in a signed short.
        data += pack(f"<{len(dem.samples)}h", *(round((v-700)*100) for v in dem.samples))
    out.write_bytes(data)
    print(f"Vertical range {min(p[2] for p in stations):.2f} to {max(p[2] for p in stations):.2f} m")
    print(sha256(data).hexdigest(),out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    parser.add_argument('out',type=Path)
    args = parser.parse_args()
    compile_course(args.folder,args.out)
