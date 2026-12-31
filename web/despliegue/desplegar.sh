#!/bin/bash
# Pone una versión de KriptaView en el servidor, sin tocar las demás webs. Uso: ./desplegar.sh [--ensayo] [DIST]
# DIST: lo que deja construir.sh (por defecto, ../../dist o ./dist). Con --ensayo no cambia nada: solo mira y lo cuenta.
# Si al acabar alguna de las rutas de rutas.txt responde distinto, lo deshace todo.
set -euo pipefail
aqui=$(cd "$(dirname "$0")" && pwd); . "$aqui/comun.sh"
ensayo=; [ "${1:-}" = --ensayo ] && { ensayo=1; shift; }
dist=${1:-}; [ -n "$dist" ] || for d in "$aqui/dist" "$aqui/../../dist"; do if [ -f "$d/version.txt" ]; then dist=$d; break; fi; done
[ -f "$dist/version.txt" ] || morir "no encuentro la web construida"
version=$(cat "$dist/version.txt"); [[ $version =~ ^[0-9.]+-[0-9a-f]{12}$ ]] || morir "versión rara: $version"
[ -f "$RUTAS" ] && grep -Eqv '^[[:space:]]*(#|$)' "$RUTAS" || morir "hace falta $RUTAS con las rutas que ya existen"
[ -f "$CADDYFILE" ] || morir "no existe $CADDYFILE"
command -v "$CADDY" >/dev/null || morir "no encuentro caddy"

kb=$(du -sk "$dist" | cut -f1); [ "$kb" -le 20480 ] || morir "la versión ocupa $kb kB: el tope son 20 MB"
sitio=$RAIZ; while [ ! -d "$sitio" ]; do sitio=$(dirname "$sitio"); done
libre=$(df -Pk "$sitio" | awk 'NR==2 { print $4 }'); [ "$libre" -gt $((kb + 512000)) ] || morir "quedan $libre kB de disco: hace falta dejar 500 MB libres"
if [ -e "$RAIZ/actual" ] && [ ! -L "$RAIZ/actual" ]; then morir "$RAIZ/actual no es un enlace"; fi

# El Caddyfile y el fragmento como quedarían, y su comprobación, sin tocar los de verdad.
sed "s|/srv/kriptaview|$RAIZ|g" "$aqui/kriptaview.caddy" > "$tmp/fragmento"
if tiene_import; then cp "$CADDYFILE" "$tmp/Caddyfile"; else con_import "$CADDYFILE" > "$tmp/Caddyfile" || morir "no encuentro (una sola vez) el bloque de $DOMINIO en $CADDYFILE. Añade a mano: import $FRAGMENTO"; fi
# En la misma carpeta, por si importa otros con rutas relativas
prueba="$(dirname "$CADDYFILE")/.kriptaview-prueba.$$"
sed "s|import $FRAGMENTO|import $tmp/fragmento|" "$tmp/Caddyfile" > "$tmp/prueba"
if [ -n "$ensayo" ] && ! [ -w "$(dirname "$CADDYFILE")" ]; then prueba="$tmp/prueba"; else cp "$tmp/prueba" "$prueba"; fi
bien=1; "$CADDY" validate --config "$prueba" --adapter caddyfile >"$tmp/validar" 2>&1 || bien=; [ "$prueba" = "$tmp/prueba" ] || rm -f "$prueba"
[ -n "$bien" ] || { tail -5 "$tmp/validar" >&2; morir "Caddy no acepta la configuración. No se ha cambiado nada."; }

foto > "$tmp/antes"
decir "$(grep -c . "$tmp/antes") rutas de las demás webs, vistas antes"
if grep -q "sin respuesta" "$tmp/antes"; then grep "sin respuesta" "$tmp/antes" >&2; morir "hay rutas que no responden ya ahora: corrige rutas.txt o el servidor"; fi
actual=$(destino actual); anterior=$(destino anterior)
if [ -n "$ensayo" ]; then
  decir "Ensayo: no se cambia nada. Se haría esto:"
  decir "copiar $version ($kb kB) a $RAIZ/versiones/ y cambiar «actual» de «${actual:-nada}» a versiones/$version"
  if cmp -s "$tmp/Caddyfile" "$CADDYFILE"; then decir "el Caddyfile ya tiene el import: queda igual"; else decir "cambio en $CADDYFILE:"; diff "$CADDYFILE" "$tmp/Caddyfile" | sed 's/^/    /' || true; fi
  if cmp -s "$tmp/fragmento" "$FRAGMENTO"; then decir "$FRAGMENTO queda igual"; else decir "escribir $FRAGMENTO, validar y recargar"; fi
  exit 0
fi

# ---------- desde aquí se cambian cosas: cualquier fallo lo deshace ----------
copia="$CADDYFILE.kriptaview.$(date +%Y%m%d-%H%M%S)"; cp -p "$CADDYFILE" "$copia"; decir "copia del Caddyfile: $copia"
habia_fragmento=; if [ -f "$FRAGMENTO" ]; then habia_fragmento=1; cp -p "$FRAGMENTO" "$tmp/fragmento.antes"; fi
deshacer() {
  trap - ERR INT TERM; set +e
  echo "Deshaciendo…" >&2
  cat "$copia" > "$CADDYFILE"
  if [ -n "$habia_fragmento" ]; then cat "$tmp/fragmento.antes" > "$FRAGMENTO"; else rm -f "$FRAGMENTO"; fi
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
  cat "$tmp/fragmento" > "$FRAGMENTO"; chmod 644 "$FRAGMENTO"; cat "$tmp/Caddyfile" > "$CADDYFILE"
  recargar; decir "Caddy recargado"
fi
foto > "$tmp/despues"
iguales "$tmp/antes" "$tmp/despues" || { echo "Alguna ruta ha cambiado." >&2; deshacer; }
comprobar_propia "$version" || deshacer
trap - ERR INT TERM

# Se conservan dos versiones: la de ahora y la anterior.
for v in "$RAIZ"/versiones/*/; do n=versiones/$(basename "$v"); if [ "$n" != "$(destino actual)" ] && [ "$n" != "$(destino anterior)" ]; then rm -rf "${RAIZ:?}/$n"; decir "quitada $n"; fi; done
decir "$BASE$RUTA/ sirve $version. Las demás rutas responden igual. Para volver: ./volver.sh"
