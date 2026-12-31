#!/bin/bash
# Deja en dist/ la web lista para servir: ficheros con versión en el nombre y sus .br y .gz.
# Uso: web/despliegue/construir.sh [COMPILADO]. Sin COMPILADO, compila antes en build-web/ (hace falta emcc en el PATH).
set -euo pipefail
aqui=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$aqui/../.." && pwd); dist="$repo/dist"
if [ $# -ge 1 ]; then compilado=$(cd "$1" && pwd); else
  compilado="$repo/build-web"
  embuilder build zlib   # CMake la busca ya hecha; si lo está, no hace nada
  (cd "$repo" && emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release && cmake --build build-web -j3 && web/vista/compilar.sh build-web/vista.wasm)
fi
if [ -e "$dist" ] && [ ! -e "$dist/version.txt" ]; then echo "$dist existe y no lo ha hecho este guion: no lo toco" >&2; exit 1; fi
tmp=$(mktemp -d "$repo/.dist.XXXXXX"); trap 'rm -rf "$tmp"' EXIT
node "$repo/web/empaquetar.mjs" "$compilado" "$tmp/s"
rm -rf "$dist"; mv "$tmp/s/web" "$dist"
kb=$(du -sk "$dist" | cut -f1)
echo "dist/: $kb kB en $(find "$dist" -type f | wc -l | tr -d ' ') ficheros"
[ "$kb" -le 61440 ] || { echo "Pasa de 60 MB" >&2; exit 1; }
