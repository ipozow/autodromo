#!/bin/sh
# Read only the active profile's personal best. Keep reports outside the sources.
set -eu
cd "$(dirname "$0")"
if ! python3 -B -c 'import sys
sys.exit(sys.version_info < (3,9))' 2>/dev/null; then
    echo "Necesitas Python 3.9 o posterior." >&2
    exit 2
fi
parent=.
if test -f ../CMakeLists.txt; then
    parent=../build
fi
python3 -B telemetria.py --out "$parent/Vuelta-$(date +%Y%m%d-%H%M%S)-$$" "$@"
