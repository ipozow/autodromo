#!/bin/sh
# Run with the matching game release. Keep each set of traces separate.
set -eu
cd "$(dirname "$0")"
if ! python3 -B -c 'import sys
sys.exit(sys.version_info < (3,9))' 2>/dev/null; then
    echo "Necesitas Python 3.9 o posterior." >&2
    exit 2
fi
bundle=${1:-}
if test -z "$bundle"; then
    for location in ./Autodromo.app ../Autodromo.app ../out/Autodromo.app /Applications/Autodromo.app "$HOME/Applications/Autodromo.app"; do
        if test -x "$location/Contents/MacOS/Autodromo"; then
            bundle="$location"
            break
        fi
    done
fi
if test -z "$bundle" || ! test -x "$bundle/Contents/MacOS/Autodromo"; then
    echo "Coloca Autodromo.app junto a Medir-FPS.command o en Aplicaciones." >&2
    exit 2
fi
if test -f ../CMakeLists.txt; then
    parent=../build
else
    parent=.
fi
output="$parent/FPS-$(date +%Y%m%d-%H%M%S)-$$"
printf 'Autódromo  ·  Prueba de pantalla\n\nSe abrirán seis carreras de prueba. Mantén la ventana visible y evita cambiar de aplicación.\nSe medirán 900 envíos por escena en modo automático tras 120 imágenes de calentamiento.\n\nResultados en %s/%s\n\n' "$PWD" "$output"
status=0
python3 -B fps.py --display --svg --app "$bundle/Contents/MacOS/Autodromo" --out "$output" || status=$?
if ! test -s "$output/resumen.txt"; then
    echo "Medición incompleta. Revisa la última escena y su archivo .log." >&2
    exit 2
fi
case "$status" in
    0) echo "Se cumplieron los plazos de 60 FPS durante estas seis pruebas." ;;
    1) echo "Al menos una escena tuvo un descarte o un intervalo superior a 16,67 ms." ;;
    *) echo "Prueba incompleta. Comprueba que la sesión está desbloqueada y que tienes la versión adecuada del juego." >&2
       exit "$status" ;;
esac
printf '\nAbre %s/resumen.txt para consultar los tiempos. Cada SVG permite localizar los retrasos.\n' "$output"
exit "$status"
