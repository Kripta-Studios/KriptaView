# Lo que comparten desplegar.sh y volver.sh. Todo se puede cambiar con variables de entorno.
RAIZ=${RAIZ:-/srv/kriptaview}                       # versiones/, actual, anterior
CADDYFILE=${CADDYFILE:-/etc/caddy/Caddyfile}
FRAGMENTO=${FRAGMENTO:-/etc/caddy/kriptaview.caddy}
DOMINIO=${DOMINIO:-ejemplo.org}         # el bloque del Caddyfile en el que va el import
BASE=${BASE:-https://$DOMINIO}                      # por dónde se comprueban las rutas
RUTAS=${RUTAS:-$aqui/rutas.txt}                     # una por línea: las que ya existen y no pueden cambiar
CADDY=${CADDY:-caddy}
RECARGAR=${RECARGAR:-systemctl reload caddy}        # nunca restart: cortaría a las demás webs
ESPERA=${ESPERA:-2}
CURL=${CURL:-curl}
RUTA=/kriptaview

tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
decir() { echo "· $*"; }
morir() { echo "ERROR: $*" >&2; exit 1; }
suma() { if command -v sha256sum >/dev/null; then sha256sum; else shasum -a 256; fi | cut -c1-64; }
# rename(2) sustituye el enlace de una vez: nadie ve un momento sin él. mv se metería dentro de la carpeta.
enlazar() { ln -sfn "$1" "$RAIZ/.nuevo.$$" && perl -e 'rename($ARGV[0], $ARGV[1]) or die "$!\n"' "$RAIZ/.nuevo.$$" "$RAIZ/$2"; }
destino() { if [ -L "$RAIZ/$1" ]; then readlink "$RAIZ/$1"; fi; }

pedir() { $CURL -sk --max-time 20 -o "$tmp/cuerpo" -w '%{http_code} %{content_type} %{redirect_url}' "$BASE$1" 2>/dev/null || echo "sin respuesta"; }
# Una línea por ruta: código, tipo, destino y suma del contenido. Lo que cambie solo entre dos peticiones seguidas, como un
# panel en directo, se compara sin el contenido.
foto() {
  local r a b
  while read -r r; do
    case "$r" in ''|'#'*) continue ;; esac
    a=$(pedir "$r"); a="$a $(suma < "$tmp/cuerpo")"; b=$(pedir "$r"); b="$b $(suma < "$tmp/cuerpo")"
    if [ "$a" = "$b" ]; then echo "$r $a"; else echo "$r ${a% *} variable"; fi
  done < "$RUTAS"
}
# Compara dos fotos. Si el contenido era variable en alguna de las dos, cuenta lo demás.
iguales() {
  awk -v otra="$2" '{ a = $0; s = $NF; r = $1; if ((getline l < otra) < 1) l = "(falta)"; b = l; t = l; sub(/.* /, "", t); sub(/ [^ ]*$/, "", a); sub(/ [^ ]*$/, "", b);
    if (a != b || (s != t && s != "variable" && t != "variable")) { print "  cambia " r ":\n    antes   " $0 "\n    después " l; mal = 1 } } END { exit mal }' "$1"
}
recargar() { $CADDY validate --config "$CADDYFILE" --adapter caddyfile >"$tmp/validar" 2>&1 || { tail -5 "$tmp/validar" >&2; return 1; }; $RECARGAR || return 1; sleep "$ESPERA"; }
# Pone el import al principio del bloque del dominio, si no está. Falla si el bloque no se encuentra una sola vez.
con_import() {
  awk -v d="$DOMINIO" -v imp="import $FRAGMENTO" '
    { linea = $0; t = $0; sub(/^[ \t]+/, "", t); print linea }
    linea ~ /^[^ \t#}].*\{[ \t]*$/ { c = linea; sub(/\{[ \t]*$/, "", c); gsub(/,/, " ", c); m = split(c, v, /[ \t]+/);
      for (i = 1; i <= m; i++) { sub(/^https?:\/\//, "", v[i]); sub(/:[0-9]+$/, "", v[i]); if (v[i] == d) { print "\t" imp; n++; break } } }
    END { exit n != 1 }' "$1"
}
tiene_import() { grep -Eq "^[[:space:]]*import[[:space:]]+$FRAGMENTO([[:space:]]|\$)" "$CADDYFILE"; }
comprobar_propia() {
  local v
  [ "$(pedir $RUTA | cut -c1-3)" = 308 ] || { echo "  $RUTA no redirige" >&2; return 1; }
  [ "$(pedir $RUTA/ | cut -c1-3)" = 200 ] || { echo "  $RUTA/ no responde" >&2; return 1; }
  $CURL -sk --max-time 20 "$BASE$RUTA/version.txt" > "$tmp/version" || return 1
  v=$(cat "$tmp/version"); [ "$v" = "$1" ] || { echo "  sirve la versión «$v» y tenía que ser «$1»" >&2; return 1; }
}
