#!/bin/bash
# Pone una versión de KriptaView en el servidor, sin tocar las demás webs.
# Uso: ./desplegar.sh [--ensayo] [--rutas FICHERO] [DIST]
# FICHERO: las rutas de las otras webs, una por línea (por defecto, rutas.txt junto a este guion). DIST: lo que deja
# construir.sh (por defecto, ./dist, ../dist o ../../dist). Con --ensayo no cambia nada: solo mira y lo cuenta.
# Si al acabar alguna de esas rutas responde distinto que antes de empezar, lo deshace todo.
set -euo pipefail
aqui=$(cd "$(dirname "$0")" && pwd)
ensayo=; dist=
while [ $# -gt 0 ]; do case "$1" in --ensayo) ensayo=1 ;; --rutas) RUTAS=${2:?falta el fichero}; shift ;; -*) echo "ERROR: no entiendo $1" >&2; exit 1 ;; *) dist=$1 ;; esac; shift; done
# shellcheck source-path=SCRIPTDIR source=comun.sh
. "$aqui/comun.sh"
[ -n "$dist" ] || for d in "$aqui/dist" "$aqui/../dist" "$aqui/../../dist"; do if [ -f "$d/version.txt" ]; then dist=$d; break; fi; done
[ -f "$dist/version.txt" ] || morir "no encuentro la web construida"
version=$(cat "$dist/version.txt"); [[ $version =~ ^[0-9.]+-[0-9a-f]{12}$ ]] || morir "versión rara: $version"
grep -Eqvs '^[[:space:]]*(#|$)' "$RUTAS" || morir "hacen falta las rutas de las otras webs: --rutas FICHERO, una por línea"
permisos

kb=$(du -sk "$dist" | cut -f1); [ "$kb" -le "$TOPE" ] || morir "la versión ocupa $kb kB: el tope son $TOPE"
libre=$(df -Pk "$(existente "$RAIZ")" | awk 'NR==2 { print $4 }'); [ "$libre" -gt $((kb + LIBRE)) ] || morir "quedan $libre kB de disco: hacen falta $kb para esta versión y dejar $LIBRE libres"
if [ -e "$RAIZ/actual" ] && [ ! -L "$RAIZ/actual" ]; then morir "$RAIZ/actual no es un enlace"; fi

# El Caddyfile y el fragmento como quedarían, y su comprobación, sin tocar los de verdad.
en_marcha
sed "s|/srv/kriptaview|$RAIZ|g" "$aqui/kriptaview.caddy" > "$tmp/fragmento"
if tiene_import; then cp "$CADDYFILE" "$tmp/Caddyfile"; else con_import "$CADDYFILE" > "$tmp/Caddyfile" || morir "no encuentro (una sola vez) el bloque de $DOMINIO en $CADDYFILE. Añade a mano: import $FRAGMENTO"; fi
sed "s|import $FRAGMENTO|import $tmp/fragmento|" "$tmp/Caddyfile" > "$tmp/previo"; absolutos "$tmp/previo" > "$tmp/prueba"; chmod 644 "$tmp/prueba" "$tmp/fragmento"
validar "$tmp/prueba" || morir "Caddy no acepta la configuración. No se ha cambiado nada."

foto > "$tmp/antes"
decir "$(grep -c . "$tmp/antes") rutas de las demás webs, vistas antes"
# Las que ya fallan hoy se comparan igual: lo que cuenta es que no cambien. Pero alguna tiene que responder.
fallan=$(grep -cE '^[^ ]+ (5|000|sin respuesta)' "$tmp/antes" || true); [ "$fallan" = 0 ] || decir "$fallan ya fallan ahora mismo, antes de tocar nada"
grep -Eqv '^[^ ]+ (000|sin respuesta)' "$tmp/antes" || morir "no responde ninguna ruta en $BASE: revisa DOMINIO o BASE"
actual=$(destino actual); anterior=$(destino anterior)
if [ -n "$ensayo" ]; then
  decir "Ensayo: no se cambia nada. Se haría esto:"
  decir "Caddy es el usuario «$USUARIO_CADDY»; este guion, «$(id -un)». No hace falta nada más"
  decir "copiar $version ($kb kB; quedan $((libre / 1024)) MB libres) a $RAIZ/versiones/ y cambiar «actual» de «${actual:-nada}» a versiones/$version"
  if cmp -s "$tmp/Caddyfile" "$CADDYFILE"; then decir "el Caddyfile ya tiene el import: queda igual"; else decir "cambio en $CADDYFILE:"; diff "$CADDYFILE" "$tmp/Caddyfile" | sed 's/^/    /' || true; fi
  if cmp -s "$tmp/fragmento" "$FRAGMENTO"; then decir "$FRAGMENTO queda igual"; else decir "escribir $FRAGMENTO, validar y recargar"; fi
  exit 0
fi

# ---------- desde aquí se cambian cosas: cualquier fallo lo deshace ----------
copiar_caddyfile
habia_fragmento=; if [ -f "$FRAGMENTO" ]; then habia_fragmento=1; cp -p "$FRAGMENTO" "$tmp/fragmento.antes"; fi
deshacer() {
  trap - ERR INT TERM; set +e
  echo "Deshaciendo…" >&2
  escribir "$copia" "$CADDYFILE"
  if [ -n "$habia_fragmento" ]; then escribir "$tmp/fragmento.antes" "$FRAGMENTO"; else rm -f "$FRAGMENTO"; fi
  if [ -n "$actual" ]; then enlazar "$actual" actual; else rm -f "$RAIZ/actual"; fi
  if [ -n "$anterior" ]; then enlazar "$anterior" anterior; else rm -f "$RAIZ/anterior"; fi
  if [ -n "${puesta:-}" ]; then rm -rf "$RAIZ/versiones/$version"; fi
  recargar || echo "Caddy no se ha podido recargar: mira $copia" >&2
  foto > "$tmp/final"
  if iguales "$tmp/antes" "$tmp/final" >&2; then echo "Todo está como estaba." >&2; else echo "OJO: alguna ruta sigue distinta." >&2; fi
  exit 1
}
trap deshacer ERR INT TERM

mkdir -p "$RAIZ/versiones"
if [ ! -d "$RAIZ/versiones/$version" ]; then
  puesta=1; rm -rf "$RAIZ/versiones/.$version"; cp -R "$dist" "$RAIZ/versiones/.$version"
  chmod -R u=rwX,go=rX "$RAIZ/versiones/.$version"; mv "$RAIZ/versiones/.$version" "$RAIZ/versiones/$version"
fi
if [ -n "$actual" ] && [ "$actual" != "versiones/$version" ]; then enlazar "$actual" anterior; fi
enlazar "versiones/$version" actual; decir "actual → versiones/$version"
if ! cmp -s "$tmp/fragmento" "$FRAGMENTO" || ! cmp -s "$tmp/Caddyfile" "$CADDYFILE"; then
  escribir "$tmp/fragmento" "$FRAGMENTO"; chmod 644 "$FRAGMENTO"; escribir "$tmp/Caddyfile" "$CADDYFILE"
  recargar; decir "Caddy recargado"
fi
foto > "$tmp/despues"
iguales "$tmp/antes" "$tmp/despues" || { echo "Alguna ruta ha cambiado." >&2; deshacer; }
comprobar_propia "$version" || deshacer
trap - ERR INT TERM
dejar_dueno

# Se conservan dos versiones: la de ahora y la anterior.
for v in "$RAIZ"/versiones/*/; do n=versiones/$(basename "$v"); if [ "$n" != "$(destino actual)" ] && [ "$n" != "$(destino anterior)" ]; then rm -rf "${RAIZ:?}/$n"; decir "quitada $n"; fi; done
decir "$BASE$RUTA/ sirve $version. Las demás rutas responden igual. Para volver: ./volver.sh"
