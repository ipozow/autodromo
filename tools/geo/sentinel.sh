#!/bin/sh
# Optional reconstruction of the four numeric bands used by the game.
# Contains modified Copernicus Sentinel data 2025. See assets/NOTICE.md.
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
folder=build/sentinel
mkdir -p "$folder"
base='https://sentinel-cogs.s3.us-west-2.amazonaws.com/sentinel-s2-l2a-cogs/55/H/GD/2025/9/S2C_55HGD_20250930_0_L2A/'
fetch() {
    if [ ! -f "$folder/$1.$2" ]; then
        curl --fail --location --show-error --silent --retry 2 --max-filesize 5242880 \
             --range "$3" "${base}$1.tif" --output "$folder/$1.$2.part"
        mv "$folder/$1.$2.part" "$folder/$1.$2"
    fi
}
for band in B02 B03 B04 B08; do
    fetch "$band" index 0-16383
done
fetch B02 9 187231880-191367738
fetch B02 10 200930880-203844885
fetch B03 9 194525621-198737437
fetch B03 10 208654111-211627350
fetch B04 9 198756678-203116749
fetch B04 10 213267241-216359346
fetch B08 9 219669548-224493835
fetch B08 10 235831440-239273002
(cd "$folder" && shasum -a 256 --check "$root/tools/geo/bathurst/SENTINEL-SHA256SUMS")
clang++ -arch arm64 -std=c++23 -O2 tools/BathurstReflectance.cpp -lz -o "$folder/bake"
"$folder/bake" "$folder" "$folder/Bathurst.cover"
cmp assets/Bathurst.cover "$folder/Bathurst.cover"
