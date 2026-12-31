#!/bin/bash
# Vuelve a la versión anterior de KriptaView (y otra vez, a la de ahora). Uso: ./volver.sh [--ensayo] [--quitar]
# Con --quitar, saca KriptaView del Caddyfile: el dominio queda como antes de instalarlo. Los ficheros se conservan.
set -euo pipefail
aqui=$(cd "$(dirname "$0")" && pwd); . "$aqui/comun.sh"
ensayo=; quitar=
for x in "$@"; do case "$x" in --ensayo) ensayo=1 ;; --quitar) quitar=1 ;; *) morir "no entiendo $x" ;; esac; done
actual=$(destino actual); anterior=$(destino anterior)
foto > "$tmp/antes"
if [ -n "$quitar" ]; then
  tiene_import || morir "$CADDYFILE no tiene el import"
  if [ -n "$ensayo" ]; then decir "Ensayo: se quitaría «import $FRAGMENTO» de $CADDYFILE y se recargaría Caddy"; exit 0; fi
  copia="$CADDYFILE.kriptaview.$(date +%Y%m%d-%H%M%S)"; cp -p "$CADDYFILE" "$copia"
  grep -Ev "^[[:space:]]*import[[:space:]]+$FRAGMENTO([[:space:]]|\$)" "$copia" > "$tmp/Caddyfile"
  cat "$tmp/Caddyfile" > "$CADDYFILE"
  if ! recargar; then cat "$copia" > "$CADDYFILE"; recargar || true; morir "no se ha podido recargar: el Caddyfile está como estaba"; fi
  decir "KriptaView ya no está en el Caddyfile. Copia: $copia"
else
  { [ -n "$anterior" ] && [ -d "$RAIZ/$anterior" ]; } || morir "no hay versión anterior"
  if [ -n "$ensayo" ]; then decir "Ensayo: actual pasaría de $actual a $anterior"; exit 0; fi
  enlazar "$anterior" actual; enlazar "$actual" anterior
  if ! comprobar_propia "$(basename "$anterior")"; then enlazar "$actual" actual; enlazar "$anterior" anterior; morir "la anterior no responde bien: sigue $actual"; fi
  decir "actual → $anterior"
fi
foto > "$tmp/despues"; iguales "$tmp/antes" "$tmp/despues" || morir "alguna ruta ha cambiado: míralo ya"
decir "Las demás rutas responden igual."
