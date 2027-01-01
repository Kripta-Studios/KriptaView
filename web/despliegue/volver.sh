#!/bin/bash
# Vuelve a la versión anterior de KriptaView (y otra vez, a la de ahora). Uso: ./volver.sh [--ensayo] [--quitar] [--rutas FICHERO]
# Con --quitar, saca KriptaView del Caddyfile: el dominio queda como antes de instalarlo. Los ficheros se conservan.
set -euo pipefail
aqui=$(cd "$(dirname "$0")" && pwd)
ensayo=; quitar=
while [ $# -gt 0 ]; do case "$1" in --ensayo) ensayo=1 ;; --quitar) quitar=1 ;; --rutas) RUTAS=${2:?falta el fichero}; shift ;; *) echo "ERROR: no entiendo $1" >&2; exit 1 ;; esac; shift; done
# shellcheck source-path=SCRIPTDIR source=comun.sh
. "$aqui/comun.sh"
grep -Eqvs '^[[:space:]]*(#|$)' "$RUTAS" || morir "hacen falta las rutas de las otras webs: --rutas FICHERO, una por línea"
permisos
actual=$(destino actual); anterior=$(destino anterior)
foto > "$tmp/antes"
if [ -n "$quitar" ]; then
  tiene_import || morir "$CADDYFILE no tiene el import"
  en_marcha
  if [ -n "$ensayo" ]; then decir "Ensayo: se quitaría «import $FRAGMENTO» de $CADDYFILE y se recargaría Caddy"; exit 0; fi
  copiar_caddyfile
  grep -Ev "^[[:space:]]*import[[:space:]]+$FRAGMENTO([[:space:]]|\$)" "$copia" > "$tmp/Caddyfile"
  escribir "$tmp/Caddyfile" "$CADDYFILE"
  if ! recargar; then escribir "$copia" "$CADDYFILE"; recargar || true; morir "no se ha podido recargar: el Caddyfile está como estaba"; fi
  decir "KriptaView ya no está en el Caddyfile. Copia: $copia"
else
  { [ -n "$anterior" ] && [ -d "$RAIZ/$anterior" ]; } || morir "no hay versión anterior"
  if [ -n "$ensayo" ]; then decir "Ensayo: actual pasaría de $actual a $anterior"; exit 0; fi
  enlazar "$anterior" actual; enlazar "$actual" anterior
  if ! comprobar_propia "$(basename "$anterior")"; then enlazar "$actual" actual; enlazar "$anterior" anterior; morir "la anterior no responde bien: sigue $actual"; fi
  decir "actual → $anterior"
fi
dejar_dueno
foto > "$tmp/despues"; iguales "$tmp/antes" "$tmp/despues" || morir "alguna ruta ha cambiado: míralo ya"
decir "Las demás rutas responden igual."
