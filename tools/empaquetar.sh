#!/bin/sh
# Package the local Release build into an optional output directory.
set -eu
cd "$(dirname "$0")/.."
project="$PWD"
destination=${1:-"$PWD/out"}
mkdir -p "$destination"
destination=$(cd "$destination" && pwd -P)
preset=${AUTODROMO_PRESET:-release}
case "$preset" in
    release|compat) ;;
    *) echo "Use AUTODROMO_PRESET=release or compat" >&2; exit 2 ;;
esac
cmake --install "build/$preset" --prefix "$destination"
cd "$destination"
bundle=Autodromo.app
binary="$bundle/Contents/MacOS/Autodromo"
resources="$bundle/Contents/Resources"
archive=Autodromo-arm64.zip
/usr/bin/plutil -lint "$bundle/Contents/Info.plist"
/usr/bin/codesign --verify --deep --strict "$bundle"
test "$(/usr/bin/lipo -archs "$binary")" = arm64
version=$(/usr/bin/plutil -extract CFBundleShortVersionString raw "$bundle/Contents/Info.plist")
"$binary" --help | /usr/bin/grep -F "Autódromo $version ·" >/dev/null
for file in Cala.admesh Filo.admesh Bruma.admesh Arco.admesh Race.metallib Autodromo.icns LICENSE NOTICE NOTICE.md LICENSE.txt MountPanorama.bht Spa.bht Bathurst.cover Bathurst.ambient Spa.ambient Bahia.ambient; do
    test -s "$resources/$file"
done
for file in LICENSE NOTICE assets/NOTICE.md third_party/metal-cpp/LICENSE.txt; do
    cmp "$project/$file" "$resources/${file##*/}"
done
(cd "$resources" && /usr/bin/shasum -a 256 -c "$project/assets/SHA256SUMS")
/usr/bin/ditto -c -k --sequesterRsrc --keepParent "$bundle" "$archive"
/usr/bin/unzip -tq "$archive"
python3 "$project/tools/fuentes.py" Autodromo-fuentes.zip
python3 "$project/tools/league_kit.py" --build "$project/build/$preset" --output Autodromo-Liga.zip
set -- "$archive" Autodromo-fuentes.zip Autodromo-Liga.zip "$binary" "$resources/Cala.admesh" "$resources/Filo.admesh" "$resources/Bruma.admesh" "$resources/Arco.admesh" "$resources/Race.metallib" \
    "$resources/MountPanorama.bht" "$resources/Spa.bht" "$resources/Bathurst.cover" "$resources/Bathurst.ambient" "$resources/Spa.ambient" "$resources/Bahia.ambient"
for media in Autodromo.mp4 Impacto.mp4 Guia.md Manual.html Informe.md Mediciones.zip Telemetria.html Mount-Panorama.mp4 Spa-Francorchamps.mp4 Contrarreloj.png Cabina.png Tiempos.png Repeticion.png Atardecer.png; do
    if test -s "$media"; then set -- "$@" "$media"; fi
done
/usr/bin/shasum -a 256 "$@" > SHA256SUMS
/usr/bin/shasum -a 256 -c SHA256SUMS
