#!/bin/sh
# Cross-build only the app. All asset generators stay native to the build Mac.
set -eu
cd "$(dirname "$0")/.."
mode=${1:-build}
folder=build/iphone
sdk_check=OFF
icon=Assets.car
case "$mode" in
    check) folder=build/iphone-sdk; sdk_check=ON; icon=AppIcon.png ;;
    project|build|signed) ;;
    *) echo "Usage: tools/iphone.sh [project|build|signed|check]" >&2; exit 2 ;;
esac
cmake --preset release
cmake --build --preset release --target car_asset track_asset make_icon
cmake -S . -B "$folder" -G Xcode -DIPHONE_SDK_CHECK="$sdk_check" -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DIPHONE_TEAM="${IPHONE_TEAM:-}" \
    -DIPHONE_BUNDLE_ID="${IPHONE_BUNDLE_ID:-org.autodromo.iphone}"
if [ "$mode" = project ]; then exit 0; fi
set -- -project "$folder/Autodromo.xcodeproj" -configuration Release -jobs 6
if [ "$mode" = check ]; then
    set -- "$@" -target Autodromo -sdk iphoneos -parallelizeTargets CODE_SIGNING_ALLOWED=NO
else
    set -- "$@" -scheme Autodromo -destination "generic/platform=iOS"
    if [ "$mode" = build ]; then
        set -- "$@" CODE_SIGNING_ALLOWED=NO
    else
        : "${IPHONE_TEAM:?Set IPHONE_TEAM for signing or use Signing and Capabilities in Xcode}"
    fi
fi
xcodebuild "$@" build
bundle="$folder"/Release-iphoneos/Autodromo.app
/usr/bin/plutil -lint "$bundle/Info.plist"
test "$(/usr/bin/lipo -archs "$bundle/Autodromo")" = arm64
test "$(/usr/bin/plutil -extract UIDeviceFamily.0 raw "$bundle/Info.plist")" = 1
xcrun vtool -show-build "$bundle/Autodromo" | grep -Eq 'platform +IOS$'
for file in Race.metallib Cala.admesh Filo.admesh Bruma.admesh Arco.admesh Spa.bht Bathurst.ambient Spa.ambient Bahia.ambient "$icon"; do
    test -s "$bundle/$file"
done
for file in LICENSE NOTICE assets/NOTICE.md third_party/metal-cpp/LICENSE.txt; do
    cmp "$file" "$bundle/${file##*/}"
done
(cd "$bundle" && /usr/bin/shasum -a 256 -c "$OLDPWD/assets/SHA256SUMS")
if [ "$mode" = signed ]; then /usr/bin/codesign --verify --strict "$bundle"; fi
if [ "$mode" = check ]; then
    echo "Verified device SDK build, without compiled app icons or signing ($bundle)"
else
    echo "Verified $bundle"
fi
