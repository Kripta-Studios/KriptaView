# shellcheck shell=bash
# Lo que comparten desplegar.sh y volver.sh. Todo se puede cambiar con variables de entorno.
DOMINIO=${DOMINIO:?falta DOMINIO=, el de las webs}  # el bloque del Caddyfile en el que va el import
RAIZ=${RAIZ:-/home/kripta/kriptaview}               # versiones/, copias/, actual, anterior y el fragmento
CADDYFILE=${CADDYFILE:-/etc/caddy/Caddyfile}
FRAGMENTO=${FRAGMENTO:-$RAIZ/kriptaview.caddy}
BASE=${BASE:-https://$DOMINIO}                      # por dónde se comprueban las rutas…
CURL=${CURL:-curl --resolve $DOMINIO:443:127.0.0.1 --resolve $DOMINIO:80:127.0.0.1}   # …sin salir de este equipo
RUTAS=${RUTAS:-$aqui/rutas.txt}                     # una por línea: las que ya existen y no pueden cambiar
CADDY=${CADDY:-caddy}
RECARGAR=${RECARGAR:-}                              # vacío, «caddy reload» por su API local. Nunca restart: cortaría a las demás webs
ESPERA=${ESPERA:-2}
TOPE=${TOPE:-61440}                                 # kB por versión
LIBRE=${LIBRE:-512000}                              # kB que tienen que quedar libres en el disco
RUTA=/kriptaview
umask 022

tmp=$(mktemp -d); chmod 755 "$tmp"; trap 'rm -rf "$tmp"' EXIT
decir() { echo "· $*"; }
morir() { echo "ERROR: $*" >&2; exit 1; }
suma() { if command -v sha256sum >/dev/null; then sha256sum; else shasum -a 256; fi | cut -c1-64; }
# rename(2) sustituye el enlace de una vez: nadie ve un momento sin él. mv se metería dentro de la carpeta.
enlazar() { ln -sfn "$1" "$RAIZ/.nuevo.$$" && perl -e 'rename($ARGV[0], $ARGV[1]) or die "$!\n"' "$RAIZ/.nuevo.$$" "$RAIZ/$2"; }
destino() { if [ -L "$RAIZ/$1" ]; then readlink "$RAIZ/$1"; fi; }
# Cambia el contenido de $2 por el de $1, con el mismo dueño y los mismos permisos. Con «>» no vale: abre pidiendo crear el fichero, y eso
# Linux se lo niega hasta a root si la carpeta tiene el bit «sticky» y el fichero es de otro (fs.protected_regular).
escribir() {
  perl -MFcntl -MErrno -e 'my ($de, $a) = @ARGV; local $/; open(my $e, "<", $de) or die "$de: $!\n"; my $t = <$e> // "";
    my $s; sysopen($s, $a, O_WRONLY | O_TRUNC) or $!{ENOENT} && sysopen($s, $a, O_WRONLY | O_CREAT, 0644) or die "$a: $!\n";
    print $s $t and close $s or die "$a: $!\n"' "$1" "$2"
}
existente() { local d=$1; while [ ! -d "$d" ]; do d=$(dirname "$d"); done; echo "$d"; }
# shellcheck disable=SC2012
modo() { ls -ldL "$1" | awk '{ print $1, $3, $4 }'; }   # permisos, dueño y grupo

# ---------- quién es quién ----------
root=; [ "$(id -u)" != 0 ] || root=1
USUARIO_CADDY=${USUARIO_CADDY:-$(ps -eo user=,comm= | awk '{ n = $2; sub(/.*\//, "", n); if (n == "caddy") { print $1; exit } }')}
# Como root, Caddy se llama con su propio usuario: si no, sus registros nuevos quedarían a nombre de root y no podría escribirlos.
caddy() {
  if [ -n "$root" ] && [ -n "$USUARIO_CADDY" ] && [ "$USUARIO_CADDY" != root ]; then
    runuser -u "$USUARIO_CADDY" -- env HOME="$(getent passwd "$USUARIO_CADDY" | cut -d: -f6)" "$CADDY" "$@"
  # Y como otro usuario, sus carpetas de datos son de usar y tirar: aquí solo se comprueba y se avisa a la API.
  else XDG_DATA_HOME="$tmp/datos" XDG_CONFIG_HOME="$tmp/config" command "$CADDY" "$@"; fi   # command: si no, se llamaría a sí misma
}
# ¿Puede el usuario de Caddy pasar por esta carpeta?
pasa() {
  local m u g; read -r m u g <<<"$(modo "$1")"
  if [ -n "$root" ]; then runuser -u "$USUARIO_CADDY" -- test -x "$1"; elif [[ $m = *+ ]]; then return 0   # con ACL, lo dirá la comprobación final
  elif [ "$u" = "$USUARIO_CADDY" ]; then [[ ${m:3:1} = [xs] ]]; elif id -Gn "$USUARIO_CADDY" 2>/dev/null | tr ' ' '\n' | grep -qxF "$g"; then [[ ${m:6:1} = [xs] ]]; else [[ ${m:9:1} = [xt] ]]; fi
}
# Lo que haga falta, antes de empezar y no a mitad.
permisos() {
  local d
  command -v "$CADDY" >/dev/null || morir "no encuentro caddy"
  [ -f "$CADDYFILE" ] || morir "no existe $CADDYFILE"
  [ -n "$USUARIO_CADDY" ] || morir "Caddy no está en marcha"
  [ -w "$CADDYFILE" ] || morir "no puedo escribir en $CADDYFILE: hace falta lanzarlo entero con sudo"
  d=$(existente "$RAIZ"); [ -w "$d" ] || morir "no puedo escribir en $d: elige otra carpeta con RAIZ=… o lánzalo entero con sudo"
  d=$(existente "$(dirname "$FRAGMENTO")"); [ -w "$d" ] || morir "no puedo escribir en $d: elige otro sitio con FRAGMENTO=… o lánzalo entero con sudo"
  d=$(cd "$(existente "$RAIZ")" && pwd -P); [ "$USUARIO_CADDY" = root ] || while [ "$d" != / ]; do
    pasa "$d" || morir "Caddy es el usuario «$USUARIO_CADDY» y no puede entrar en $d ($(modo "$d")). Dale paso con «chmod o+x $d», o elige otra carpeta con RAIZ=…"
    d=$(dirname "$d")
  done
  # systemd puede esconderle /home entero aunque los permisos estén bien.
  if [[ $RAIZ = /home/* ]] && command -v systemctl >/dev/null; then
    d=$(systemctl show caddy -p ProtectHome --value 2>/dev/null || true); [[ -z $d || $d = no ]] || morir "el servicio de Caddy no ve /home (ProtectHome=$d): elige otra carpeta con RAIZ=…"
  fi
}
# Con sudo, lo que se crea queda a nombre del dueño de la carpeta, para poder seguir sin sudo.
dejar_dueno() { local d m; if [ -n "$root" ]; then d=$(dirname "$RAIZ"); read -r _ m <<<"$(modo "$d")"; chown -Rh "${m% *}:${m#* }" "$RAIZ"; fi; }

# ---------- Caddy ----------
normal() { perl -MJSON::PP -0777 -ne 'print JSON::PP->new->canonical->encode(JSON::PP->new->decode($_)), "\n"'; }
# Si lo que está en marcha no es lo que dice el Caddyfile, recargar cambiaría cosas de otras webs: cambios a medio hacer,
# o valores {$ASI} que el servicio recibe de su entorno y esta consola no tiene.
en_marcha() {
  local api
  caddy adapt --config "$CADDYFILE" --adapter caddyfile 2>/dev/null >"$tmp/dice.json" || { caddy adapt --config "$CADDYFILE" --adapter caddyfile 2>&1 | tail -3 >&2; morir "Caddy no entiende el Caddyfile de ahora. No se ha cambiado nada."; }
  api=$(perl -MJSON::PP -0777 -ne '$a = JSON::PP->new->decode($_)->{admin} || {}; print $a->{disabled} ? "no" : $a->{listen} || "localhost:2019"' "$tmp/dice.json")
  case "$api" in
    no) morir "este Caddy tiene cerrada su API local, y sin ella no se puede recargar" ;;
    :*) api=localhost$api ;;
  esac
  case "$api" in
    unix/*) api=${api#unix/}; curl -s --max-time 10 --unix-socket "/${api#/}" http://localhost/config/ >"$tmp/hace.json" || true ;;
    *) curl -s --max-time 10 "http://$api/config/" >"$tmp/hace.json" || true ;;
  esac
  [ -s "$tmp/hace.json" ] || morir "la API local de Caddy ($api) no responde, y sin ella no se puede recargar"
  validar "$CADDYFILE" || morir "Caddy, llamado por «$(id -un)», no da por bueno ni el Caddyfile de ahora. Si es por permisos (sus registros o certificados), hace falta lanzarlo entero con sudo. No se ha cambiado nada."
  if [ "$(normal <"$tmp/dice.json")" != "$(normal <"$tmp/hace.json" 2>/dev/null)" ]; then
    [ -n "${AUNQUE_DIFIERA:-}" ] || morir "Caddy no está usando lo que dice $CADDYFILE: hay cambios sin recargar, o valores que toma de su entorno. Recargar ahora cambiaría otras webs. Míralo antes; si es lo que quieres, AUNQUE_DIFIERA=1"
    decir "OJO: Caddy no está usando lo que dice $CADDYFILE. Al recargar, también entrará eso"
  fi
}
copiar_caddyfile() { mkdir -p "$RAIZ/copias"; copia="$RAIZ/copias/Caddyfile.$(date +%Y%m%d-%H%M%S).$$"; cp -p "$CADDYFILE" "$copia"; decir "copia del Caddyfile: $copia"; }
# El Caddyfile $1 con las rutas relativas de sus import hechas absolutas, para poder probarlo desde otra carpeta.
absolutos() {
  local l d; d=$(cd "$(dirname "$CADDYFILE")" && pwd)
  while IFS= read -r l || [ -n "$l" ]; do
    if [[ $l =~ ^([[:space:]]*import[[:space:]]+)([^/[:space:]]+)(.*)$ ]] && compgen -G "$d/${BASH_REMATCH[2]}" >/dev/null; then l="${BASH_REMATCH[1]}$d/${BASH_REMATCH[2]}${BASH_REMATCH[3]}"; fi
    printf '%s\n' "$l"
  done < "$1"
}
validar() { caddy validate --config "$1" --adapter caddyfile >"$tmp/validar" 2>&1 || { tail -5 "$tmp/validar" >&2; return 1; }; }
recargar() {
  validar "$CADDYFILE" || return 1
  if [ -n "$RECARGAR" ]; then $RECARGAR || return 1; else caddy reload --config "$CADDYFILE" --adapter caddyfile >"$tmp/recarga" 2>&1 || { tail -5 "$tmp/recarga" >&2; return 1; }; fi
  sleep "$ESPERA"
}

# ---------- las demás webs ----------
pedir() { : > "$tmp/cuerpo"; $CURL -sk --max-time 20 -o "$tmp/cuerpo" -w '%{http_code} %{content_type} %{redirect_url}' "$BASE$1" 2>/dev/null || echo "sin respuesta"; }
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
