#!/bin/sh
# Run on a physical Apple silicon Mac with Metal access and full Xcode.
set -eu
cd "$(dirname "$0")/.."
test "$(uname -m)" = arm64
sw_vers
xcodebuild -version
xcrun --sdk macosx metal --version
cmake --preset release
cmake --build --preset release
ctest --preset release --no-tests=error
python3 tests/test_mediciones.py -v
python3 tests/test_distribution.py -v
./tools/empaquetar.sh "${1:-out}"
python3 tools/verificar_entrega.py "${1:-out}" --exact
