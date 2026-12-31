#!/bin/bash
# Despliegue contra un Caddy local que imita el dominio compartido: otras rutas, cabeceras propias y un catch-all.
# Uso: web/pruebas/despliegue.sh DIST CADDY. Con DESPLIEGUE, los guiones de esa carpeta: así se prueba un paquete. Con FINAL=handle o route, el final general va en ese bloque.
# No sale de una carpeta temporal ni de 127.0.0.1.
set -uo pipefail
dist=$(cd "$1" && pwd); caddy=$2; web=$(cd "$(dirname "$0")/.." && pwd); t=$(mktemp -d); P=${PUERTO:-18443}; fallos=0
export XDG_DATA_HOME="$t/datos" XDG_CONFIG_HOME="$t/config" HOME="$t"
mkdir -p "$t/etc/apps" "$t/etc/comunes" "$t/srv" "$t/otra"; echo 'web estática de otra aplicación' > "$t/otra/index.html"
cat > "$t/atras.mjs" <<'J'
import http from 'node:http'; import fs from 'node:fs'; let n = 0;
http.createServer((q, r) => {
  if (q.url === '/directo') return r.end(`cambia ${++n}`);
  if (q.url === '/lento') { r.write('a'); return setTimeout(() => r.end('z'), 5000); }
  r.writeHead(q.url.startsWith('/nada') ? 404 : 200, { 'content-type': 'text/html', 'x-atras': '1' }); r.end(`panel ${q.url} ${fs.existsSync(process.argv[3]) ? 'ROTO' : ''}`);
}).listen(+process.argv[2], '127.0.0.1');
J
node "$t/atras.mjs" $((P + 1)) "$t/romper" & atras=$!
cat > "$t/etc/Caddyfile" <<C
{
	admin 127.0.0.1:$((P + 2))
	auto_https off
}
http://otra.local:$P {
	respond "otro dominio"
}

import comunes/*.caddy

http://localhost:$P {
	import seguridad
	import apps/*
	encode gzip
	handle_path /otra/* {
		root * $t/otra
		file_server
	}
	redir /vieja /otra/ 301
	reverse_proxy /api/* 127.0.0.1:$((P + 1))
	import final
}
C
# Varios import, relativos: trozos con nombre, bloques handle y route de otras webs, una que ya falla y el final general
final="reverse_proxy 127.0.0.1:$((P + 1))"; case "${FINAL:-}" in handle|route) final="$FINAL {
	$final
	}" ;; esac
printf '(seguridad) {\n\theader X-Dominio comun\n}\n(final) {\n\t%s\n}\n' "$final" > "$t/etc/comunes/trozos.caddy"
printf 'handle /una/* {\n\trespond "una"\n}\nroute /ruta/* {\n\trespond "ruta"\n}\n' > "$t/etc/apps/una"
printf 'handle_path /caida/* {\n\treverse_proxy 127.0.0.1:%s\n}\n' $((P + 3)) > "$t/etc/apps/caida"
cp "$t/etc/Caddyfile" "$t/original"
# Con sudo, Caddy va con otro usuario, como en un servidor
USUARIO_CADDY=$(id -un); como=()
if [ "$(id -u)" = 0 ]; then USUARIO_CADDY=nobody; como=(runuser -u nobody --); mkdir -p "$t/datos" "$t/config"; chown nobody "$t/datos" "$t/config"; chmod 755 "$t"; fi
${como[@]+"${como[@]}"} "$caddy" run --config "$t/etc/Caddyfile" --adapter caddyfile > "$t/caddy.log" 2>&1 & pid=$!
trap 'kill $pid $atras 2>/dev/null; wait 2>/dev/null; rm -rf "$t"' EXIT
for _ in $(seq 50); do curl -s "http://localhost:$P/" >/dev/null && break; sleep .1; done
printf '# las de otras webs\n/\n/otra/\n/vieja\n/api/datos\n/directo\n/nada\n/kriptaviewer\n/una/x\n/ruta/x\n/caida/x\n' > "$t/lista de rutas"
export RAIZ="$t/srv/kv" CADDYFILE="$t/etc/Caddyfile" FRAGMENTO="$t/srv/kv/kriptaview.caddy" DOMINIO=localhost BASE="http://localhost:$P" CADDY="$caddy" ESPERA=.3 USUARIO_CADDY
ver() { if eval "$2"; then echo "bien  $1"; else echo "MAL   $1"; fallos=$((fallos + 1)); fi; }
cab() { curl -s -o /dev/null -D - "$@" | tr -d '\r'; }
estado() { (cd "$t" && find etc srv \( -type f -exec cksum {} + \) -o \( -type l -exec readlink {} \; \) | sort | cksum); }
otras() { for r in / /otra/ /vieja /api/datos /nada /kriptaviewer /una/x /ruta/x /caida/x; do curl -s -i "$BASE$r" | grep -vi '^date:'; done | cksum; }
D=${DESPLIEGUE:-$web/despliegue}; antes=$(otras); e0=$(estado)

no() { local n=$1 q=$2; shift 2; "$@" > "$t/s" 2>&1; r=$?; ver "$n" "[ $r = 1 ] && grep -q '$q' '$t/s' && [ '$e0' = '$(estado)' ]"; }
no "sin la lista de rutas no empieza" "hacen falta las rutas" "$D/desplegar.sh" "$dist"
export RUTAS="$t/lista de rutas"
if [ "$(id -u)" != 0 ]; then
chmod 444 "$CADDYFILE"; no "si el Caddyfile no es suyo, pide sudo en el ensayo" "entero con sudo" "$D/desplegar.sh" --ensayo "$dist"; chmod 644 "$CADDYFILE"
chmod 555 "$t/srv"; no "y si la carpeta no lo es, también" "elige otra carpeta" "$D/desplegar.sh" --ensayo "$dist"; chmod 755 "$t/srv"
fi
chmod 700 "$t/srv"; no "si Caddy no puede entrar en la carpeta, lo dice" "no puede entrar en" env USUARIO_CADDY=nobody "$D/desplegar.sh" --ensayo "$dist"; chmod 755 "$t/srv"
no "sin sitio en el disco no empieza" "de disco" env LIBRE=99999999999 "$D/desplegar.sh" "$dist"
no "ni con una versión demasiado grande" "el tope son" env TOPE=1000 "$D/desplegar.sh" "$dist"
no "ni si no responde nadie" "no responde ninguna ruta" env BASE="http://localhost:$((P + 3))" "$D/desplegar.sh" "$dist"
sed 's/otro dominio/sin recargar/' "$t/original" > "$CADDYFILE"; e1=$(estado); "$D/desplegar.sh" "$dist" > "$t/s" 2>&1; r=$?
ver "con cambios ajenos sin recargar, no los mete" "[ $r = 1 ] && grep -q 'no está usando lo que dice' $t/s && [ '$e1' = '$(estado)' ]"; cat "$t/original" > "$CADDYFILE"

"$D/desplegar.sh" --ensayo --rutas "$RUTAS" "$dist" > "$t/s" 2>&1; r=$?; ver "el ensayo sale bien" "[ $r = 0 ]"; [ $r = 0 ] || cat "$t/s"
ver "el ensayo avisa de la que ya falla" "grep -q '1 ya fallan' $t/s"
ver "el ensayo no cambia nada" "[ '$e0' = '$(estado)' ]"
curl -s "$BASE/lento" > "$t/lento" & lenta=$!; sleep .2
"$D/desplegar.sh" "$dist" > "$t/s" 2>&1; r=$?; ver "desplegar" "[ $r = 0 ]"; [ $r = 0 ] || cat "$t/s"
wait $lenta; ver "una respuesta a medias sobrevive a la recarga" "[ \"\$(cat $t/lento)\" = az ]"
ver "es el mismo proceso de Caddy" "kill -0 $pid"
ver "las demás rutas, byte a byte, con sus cabeceras" "[ '$antes' = '$(otras)' ]"
ver "guarda copia del Caddyfile" "cmp -s $t/original $t/srv/kv/copias/Caddyfile.*"
cab "$BASE/kriptaview" > "$t/c"; ver "/kriptaview → /kriptaview/ con 308" "grep -q ' 308' $t/c && grep -qi '^location: /kriptaview/$' $t/c"
cab "$BASE/kriptaview/" > "$t/c"; ver "la entrada: 200, no-cache y CSP" "grep -q ' 200' $t/c && grep -qi '^cache-control: no-cache$' $t/c && grep -qi \"^content-security-policy: default-src 'none'.*frame-ancestors 'none'\" $t/c"
cab "$BASE/kriptaview/sw.js" > "$t/c"; ver "el service worker: no-cache" "grep -qi '^cache-control: no-cache$' $t/c && grep -qi '^content-type: text/javascript' $t/c"
w=$(cd "$dist" && ls motor/kv.*.wasm); cab -H 'Accept-Encoding: gzip, br' "$BASE/kriptaview/$w" > "$t/c"
ver "el motor: wasm, Brotli ya hecho y caché larga" "grep -qi '^content-type: application/wasm$' $t/c && grep -qi '^content-encoding: br$' $t/c && grep -qi 'immutable' $t/c && grep -qi '^content-length: $(wc -c < "$dist/$w.br" | tr -d ' ')$' $t/c"
cab -H 'Accept-Encoding: gzip' "$BASE/kriptaview/$w" > "$t/c"; ver "y en gzip a quien no sepa Brotli" "grep -qi '^content-encoding: gzip$' $t/c"
ver "sin compresión, igual que el fichero" "curl -s $BASE/kriptaview/$w | cmp -s - $dist/$w"
cab "$BASE/kriptaview/js/no.0123456789.js" > "$t/c"; ver "lo que no existe da 404 y no se guarda" "grep -q ' 404' $t/c && ! grep -qi immutable $t/c"
cab "$BASE/" > "$t/c"; ver "la CSP no sale fuera de la ruta" "! grep -qi content-security-policy $t/c"

v1=$(cat "$dist/version.txt")
otra() { cp -R "$dist" "$t/$1"; echo "2.3.0-$1" > "$t/$1/version.txt"; echo "//$1" > "$t/$1/js/solo.$2.js"; "$D/desplegar.sh" "$t/$1" > "$t/s" 2>&1; }
otra aaaaaaaaaaaa aaaaaaaaaa; ver "segunda versión, sin tocar el Caddyfile" "[ $? = 0 ] && [ \$(curl -s $BASE/kriptaview/version.txt) = 2.3.0-aaaaaaaaaaaa ] && [ \$(ls $RAIZ/copias | wc -l) -ge 2 ]"
otra bbbbbbbbbbbb bbbbbbbbbb; ver "tercera: quedan dos" "[ $? = 0 ] && [ \$(ls $RAIZ/versiones | wc -l) = 2 ] && [ ! -d $RAIZ/versiones/$v1 ]"
ver "un fichero de la anterior se sigue sirviendo" "[ \"\$(curl -s $BASE/kriptaview/js/solo.aaaaaaaaaa.js)\" = //aaaaaaaaaaaa ]"
"$D/volver.sh" > "$t/s" 2>&1; ver "volver a la anterior" "[ $? = 0 ] && [ \$(curl -s $BASE/kriptaview/version.txt) = 2.3.0-aaaaaaaaaaaa ]"

a1=$(readlink "$RAIZ/actual")
R="$caddy reload --config $CADDYFILE --adapter caddyfile"; export RECARGAR="$t/rompe.sh"; printf '#!/bin/bash\n%s || exit 1\nif [ -e %s ]; then rm %s; else touch %s; fi\n' "$R" "$t/romper" "$t/romper" "$t/romper" > "$t/rompe.sh"; chmod +x "$t/rompe.sh"
echo '# distinto' >> "$FRAGMENTO"; cp "$FRAGMENTO" "$t/frag"
otra cccccccccccc cccccccccc; ver "si otra ruta cambia, falla y lo deshace" "[ $? = 1 ] && [ \$(readlink $RAIZ/actual) = $a1 ] && [ ! -d $RAIZ/versiones/2.3.0-cccccccccccc ] && cmp -s $t/frag $FRAGMENTO && grep -q 'Todo está como estaba' $t/s"
unset RECARGAR
cp "$CADDYFILE" "$t/sano"; printf 'esto { no vale\n' >> "$CADDYFILE"; cp "$CADDYFILE" "$t/malo"
rm -rf "$t/cccccccccccc"; otra cccccccccccc cccccccccc; ver "con un Caddyfile que no vale, no empieza" "[ $? = 1 ] && [ \$(readlink $RAIZ/actual) = $a1 ] && cmp -s $t/malo $CADDYFILE"
cp "$t/sano" "$CADDYFILE"
"$D/volver.sh" --quitar > "$t/s" 2>&1; ver "quitar: el Caddyfile queda como al principio" "[ $? = 0 ] && cmp -s $t/original $CADDYFILE"
ver "y todo el dominio también" "[ '$antes' = '$(otras)' ]"
echo; if [ $fallos = 0 ]; then echo "Todo bien"; else echo "$fallos mal"; tail -5 "$t/s"; exit 1; fi
