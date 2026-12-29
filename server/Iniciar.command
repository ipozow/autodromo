#!/bin/sh
# The kit is relocatable. Keep season data and WAL files outside the bundle.
set -eu
umask 077
cd "$(dirname "$0")"
store=${AUTODROMO_LEAGUE_DATA:-"$HOME/Library/Application Support/Autodromo-Liga"}
mkdir -p "$store"
if ! python3 -c 'import sqlite3, sys
sys.exit(sys.version_info < (3,9) or sqlite3.sqlite_version_info < (3,25,0))' 2>/dev/null
then
    echo "Se requiere Python 3.9 o superior y SQLite 3.25 o superior." >&2
    exit 1
fi
printf 'Liga de Autódromo\nDatos de la liga en %s\nUsa Control+C para detener el servidor.\n' "$store"
exec python3 -B server/autodromo.py --assets assets --library lib/librace_host.dylib \
    --database "$store/league.sqlite3" "$@"
