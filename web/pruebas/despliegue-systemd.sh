#!/bin/bash
# El despliegue en un Ubuntu de verdad: Caddy de paquete, con systemd y su usuario, HTTPS y el Caddyfile a nombre de otra persona.
# Primero sin sudo, en la carpeta personal; luego entero con sudo, en /srv/kriptaview. Uso: despliegue-systemd.sh PAQUETE
# PAQUETE: KriptaView-web.zip descomprimido. OJO: cambia /etc/caddy, /srv/kriptaview y reinicia Caddy: solo para máquinas de usar y tirar.
set -uo pipefail
[ "${CI:-}" = true ] || { echo "Solo en una máquina de pruebas (CI=true)" >&2; exit 2; }
p=$(cd "$1" && pwd); D=$p/despliegue; dist=$p/dist; t=$(mktemp -d); fallos=0
{ [ -x "$D/desplegar.sh" ] && [ -f "$dist/version.txt" ]; } || { echo "$p no es el paquete" >&2; exit 2; }
yo=$(id -un):$(id -gn); casa=$HOME/kriptaview; srv=/srv/kriptaview
export DOMINIO=localhost
ver() { if eval "$2"; then echo "bien  $1"; else echo "MAL   $1"; fallos=$((fallos + 1)); sed 's/^/      /' "$t/s"; fi; }
v() { curl -sk https://localhost/kriptaview/version.txt; }
otras() { while read -r r; do curl -sk -i "https://localhost$r" | grep -vi '^date:'; done < "$t/rutas" | cksum; }
duenos() { stat -c '%U:%G %a' /etc/caddy/Caddyfile; }
caddy_lee() { sudo test -s "$1/actual/index.html" && ! sudo -u caddy find -L "$1/actual/" ! -readable | grep -q .; }

sudo mkdir -p /etc/caddy/apps
sudo tee /etc/caddy/Caddyfile >/dev/null <<'C'
{
	local_certs
	skip_install_trust
}
(seguridad) {
	header X-Dominio comun
}
localhost {
	import seguridad
	import apps/*.caddy
	reverse_proxy 127.0.0.1:18081
}
http://:18081 {
	respond "panel {uri}"
}
C
printf 'handle_path /caida/* {\n\treverse_proxy 127.0.0.1:18082\n}\nhandle /una/* {\n\trespond "una"\n}\n' | sudo tee /etc/caddy/apps/a.caddy >/dev/null
sudo chown "$yo" /etc/caddy/Caddyfile; sudo chmod 664 /etc/caddy/Caddyfile
sudo systemctl restart caddy; for _ in $(seq 50); do curl -skf https://localhost/ >/dev/null && break; sleep .2; done
printf '/\n/una/x\n/caida/x\n/kriptaviewer\n' > "$t/rutas"; antes=$(otras); pid=$(systemctl show caddy -p MainPID --value); d0=$(duenos); cp /etc/caddy/Caddyfile "$t/original"; : > "$t/s"
ver "Caddy sirve las demás webs, y una da 502" "[ \"\$(curl -sk https://localhost/x)\" = 'panel /x' ] && [ \$(curl -sk -o /dev/null -w '%{http_code}' https://localhost/caida/x) = 502 ]"

# ---------- sin sudo ----------
chmod 750 "$HOME"; export RAIZ=$casa
"$D/desplegar.sh" --ensayo --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "con la carpeta personal cerrada, el ensayo lo dice" "[ $r = 1 ] && grep -q 'chmod o+x $HOME' $t/s"
chmod o+x "$HOME"
"$D/desplegar.sh" --ensayo --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "ensayo sin sudo" "[ $r = 0 ] && [ ! -e $casa ] && cmp -s $t/original /etc/caddy/Caddyfile"
"$D/desplegar.sh" --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "desplegar sin sudo" "[ $r = 0 ] && [ \"\$(v)\" = \"\$(cat $dist/version.txt)\" ] && [ '$antes' = \"\$(otras)\" ]"
"$D/volver.sh" --quitar --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "quitar sin sudo" "[ $r = 0 ] && cmp -s $t/original /etc/caddy/Caddyfile && [ '$antes' = \"\$(otras)\" ]"
chmod 750 "$HOME"

# ---------- con sudo ----------
# Con registro en un fichero, que solo Caddy puede abrir
sed 's|^\timport seguridad|&\n\tlog {\n\t\toutput file /var/log/caddy/acceso.log\n\t}|' "$t/original" > "$t/conlog"; cat "$t/conlog" > /etc/caddy/Caddyfile
sudo systemctl reload caddy; curl -sk https://localhost/ >/dev/null; cp /etc/caddy/Caddyfile "$t/original"; l0=$(sudo stat -c '%U:%G %a' /var/log/caddy/acceso.log)
# Y una carpeta en la que ni root puede abrir con «>» un fichero de otro
sudo chmod 1775 /etc/caddy; sudo sysctl -qw fs.protected_regular=2
ver "la carpeta del Caddyfile está protegida hasta de root" "! sudo sh -c ': >> /etc/caddy/Caddyfile' 2>/dev/null"
export RAIZ=$srv; con=(sudo "RAIZ=$srv" "DOMINIO=$DOMINIO")
"$D/desplegar.sh" --ensayo --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "en /srv y sin sudo, el ensayo lo pide" "[ $r = 1 ] && grep -q 'con sudo' $t/s && [ ! -e $srv ]"
"${con[@]}" "$D/desplegar.sh" --ensayo --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "ensayo con sudo" "[ $r = 0 ] && [ ! -e $srv ] && cmp -s $t/original /etc/caddy/Caddyfile"; cat "$t/s"
"${con[@]}" "$D/desplegar.sh" --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "desplegar con sudo" "[ $r = 0 ] && [ \"\$(v)\" = \"\$(cat $dist/version.txt)\" ] && [ '$antes' = \"\$(otras)\" ]"; cat "$t/s"
ver "el Caddyfile conserva dueño y permisos" "[ '$d0' = \"\$(duenos)\" ]"
ver "Caddy puede leer todos los ficheros" "caddy_lee $srv"
ver "su registro sigue siendo suyo" "[ -n '$l0' ] && [ '$l0' = \"\$(sudo stat -c '%U:%G %a' /var/log/caddy/acceso.log)\" ]"
cp -R "$dist" "$t/b"; echo 9.9.9-bbbbbbbbbbbb > "$t/b/version.txt"; chmod -R go= "$t/b"
"${con[@]}" "$D/desplegar.sh" --rutas "$t/rutas" "$t/b" > "$t/s" 2>&1; r=$?; ver "segunda versión, aunque venga con permisos cerrados" "[ $r = 0 ] && [ \"\$(v)\" = 9.9.9-bbbbbbbbbbbb ] && caddy_lee $srv"
cp -R "$dist" "$t/c"; echo 9.9.9-cccccccccccc > "$t/c/version.txt"; rm "$t/c/index.html"
"${con[@]}" "$D/desplegar.sh" --rutas "$t/rutas" "$t/c" > "$t/s" 2>&1; r=$?; ver "una versión rota se deshace sola" "[ $r = 1 ] && [ \"\$(v)\" = 9.9.9-bbbbbbbbbbbb ] && grep -q 'Todo está como estaba' $t/s"
"${con[@]}" "$D/volver.sh" --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "volver a la anterior" "[ $r = 0 ] && [ \"\$(v)\" = \"\$(cat $dist/version.txt)\" ]"
"${con[@]}" "$D/volver.sh" --quitar --rutas "$t/rutas" > "$t/s" 2>&1; r=$?; ver "quitar" "[ $r = 0 ] && cmp -s $t/original /etc/caddy/Caddyfile && [ '$d0' = \"\$(duenos)\" ] && [ '$antes' = \"\$(otras)\" ]"
ver "Caddy no se ha reiniciado en ningún momento" "[ $pid = \$(systemctl show caddy -p MainPID --value) ]"
rm -rf "$t"; if [ $fallos = 0 ]; then echo "Todo bien"; else echo "$fallos mal"; exit 1; fi
