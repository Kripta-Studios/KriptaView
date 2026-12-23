#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
# Hace KriptaView-macos-<arquitectura>.dmg con la aplicación lista para repartir.
#   mac/empaquetar.sh [carpeta de salida] [opciones de CMake]
# El mismo código con las mismas herramientas da la misma aplicación, byte a byte, se compile donde se compile.
set -eu
raiz=$(cd "$(dirname "$0")/.." && pwd -P)
salida=${1:-$raiz/build}
[ $# -gt 0 ] && shift
mkdir -p "$salida"
salida=$(cd "$salida" && pwd -P)
obra=$(mktemp -d "${TMPDIR:-/tmp}/kriptaview.XXXXXX")
obra=$(cd "$obra" && pwd -P)
trap 'rm -rf "$obra"' EXIT INT TERM

# las rutas de este equipo no pueden acabar dentro del programa
rutas="\"-ffile-prefix-map=$raiz=.\" \"-ffile-prefix-map=$obra=build\""
cmake -S "$raiz" -B "$obra/build" -DCMAKE_BUILD_TYPE=Release -DKV_PRUEBAS=OFF -DKV_GUION=OFF \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_C_FLAGS="$rutas" -DCMAKE_OBJC_FLAGS="$rutas" "$@" > "$obra/registro" ||
    { cat "$obra/registro" >&2; exit 1; }
cmake --build "$obra/build" --parallel "${KV_HILOS:-$(sysctl -n hw.ncpu)}" >> "$obra/registro" 2>&1 ||
    { tail -40 "$obra/registro" >&2; exit 1; }
app=$obra/build/mac/KriptaView.app
codesign --verify --strict "$app"

arq=$(lipo -archs "$app/Contents/MacOS/KriptaView" | tr ' ' '-')
dmg=$salida/KriptaView-macos-$arq.dmg
# la fecha de los ficheros es la del último cambio del código
fecha=${SOURCE_DATE_EPOCH:-$(git -C "$raiz" log -1 --format=%ct 2> /dev/null || echo 1767225600)}
disco=$obra/disco
mkdir "$disco"
cp -R "$app" "$disco"
ln -s /Applications "$disco/Applications"
xattr -cr "$disco"
find "$disco" -exec touch -h -t "$(date -u -r "$fecha" +%Y%m%d%H%M.%S)" {} +
rm -f "$dmg"
hdiutil create -quiet -volname KriptaView -fs HFS+ -format UDZO -imagekey zlib-level=9 -srcfolder "$disco" "$dmg"
hdiutil verify -quiet "$dmg"
shasum -a 256 "$dmg"
