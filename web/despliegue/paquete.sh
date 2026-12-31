#!/bin/bash
# KriptaView-web.zip: la web ya construida (dist/) y lo que hace falta para ponerla en un servidor (despliegue/).
# Uso: web/despliegue/paquete.sh SALIDA.zip, después de construir.sh
set -euo pipefail
aqui=$(cd "$(dirname "$0")" && pwd); repo=$(cd "$aqui/../.." && pwd)
[ -f "$repo/dist/version.txt" ] || { echo "Falta dist/: antes, construir.sh" >&2; exit 1; }
mkdir -p "$(dirname "$1")"; salida=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; d="$tmp/KriptaView-web"
mkdir -p "$d/despliegue"; cp -R "$repo/dist" "$d/dist"; cp "$repo/LICENSE" "$repo/NOTICE" "$d/"
cp "$aqui"/{LEEME.md,comun.sh,desplegar.sh,volver.sh,kriptaview.caddy} "$d/despliegue/"
chmod -R u=rwX,go=rX "$d"; chmod 755 "$d/despliegue/desplegar.sh" "$d/despliegue/volver.sh"
# Las mismas fechas y el mismo orden: del mismo código, el mismo zip
find "$d" -exec touch -t 202601010000 {} +
rm -f "$salida"; (cd "$tmp" && find KriptaView-web -type f | LC_ALL=C sort | TZ=UTC zip -qX -n .br:.gz:.png -@ "$salida")
echo "$salida: $(($(wc -c < "$salida") / 1024)) kB, versión $(cat "$repo/dist/version.txt")"
