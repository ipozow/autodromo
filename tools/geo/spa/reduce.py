"""Reduce SPW map exports to numerical contours and a canopy estimator.

Run with the three raster exports in the folder passed as the first argument.
The packaged simulation needs neither this step nor a network connection.
"""
import gzip
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

def samples(file, w, h):
    # Sips decodes the GIS responses. No imagery appears on an in-game surface.
    with tempfile.TemporaryDirectory() as tmp:
        target=Path(tmp)/"samples.bmp"
        subprocess.run(["sips","-s","format","bmp",str(file),"--out",str(target)],
                       check=True,stdout=subprocess.DEVNULL)
        data=target.read_bytes()
        assert struct.unpack_from("<ii",data,18)==(w,-h) and len(data)==54+w*h*3
        return list(struct.iter_unpack("BBB",data[54:]))

def reduce(source, destination):
    near=samples(source/"spa-mnt.png",780,1170)
    far=samples(source/"hills.png",640,480)
    palette=sorted(set(near+far),key=lambda v:(v[0],-v[1] if v[0]>0 else v[2],-v[1]))
    # The regional colour scale spans 900 metres. The observed subset
    # includes all 122 steps, with the yellow bin at index 40.
    assert len(palette)==122 and palette[40]==(0,255,255)
    level={c:i for i,c in enumerate(palette)}
    cover=samples(source/"ground.jpg",1120,1120)
    def density(b,g,r):
        # A coarse proxy for dark, green-dominant canopy on the 2024 ortho.
        shade=max(0.,min(1.,(105-(.27*r+.6*g+.13*b))/46))
        green=max(0.,min(1.,(g-.72*r-.28*b+5)/12))
        return round(255*shade*green)
    values=bytes(level[c] for c in near+far)+bytes(density(*c) for c in cover)
    (destination/"relief.gz").write_bytes(gzip.compress(values,compresslevel=9,mtime=0))

if __name__=="__main__":
    reduce(Path(sys.argv[1]),Path(sys.argv[2]))
