#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# Repite la suite en Ubuntu sin las fuentes de sustitución del equipo.
set -euo pipefail

tmp=$(mktemp -d /tmp/kv-fuentes.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/interfaz" "$tmp/vacio" "$tmp/cache"
# GTK necesita tipografía para los controles. El motor no consulta Fontconfig.
cp /usr/share/fonts/truetype/dejavu/DejaVuSans*.ttf "$tmp/interfaz/"
cat > "$tmp/fonts.conf" <<XML
<fontconfig>
  <dir>$tmp/interfaz</dir>
  <cachedir>$tmp/cache</cachedir>
</fontconfig>
XML

# Los montajes solo existen en este proceso y sus hijos. CTest vuelve al usuario
# del trabajo antes de ejecutar código del lector.
sudo -n unshare --mount --propagation private /bin/bash -seu -- \
    "$tmp" "$(id -u)" "$(id -g)" "$HOME" "$LOCPATH" "$KV_IDIOMA_PRUEBA" <<'AISLADO'
for ruta in /usr/share/fonts /usr/share/texmf; do
    if [[ -d "$ruta" ]]; then
        mount --bind "$1/vacio" "$ruta"
        test -z "$(ls -A "$ruta")"
    fi
done
exec setpriv --reuid="$2" --regid="$3" --clear-groups --no-new-privs \
    env HOME="$4" FONTCONFIG_FILE="$1/fonts.conf" LOCPATH="$5" KV_IDIOMA_PRUEBA="$6" \
    ctest --test-dir build --no-tests=error --output-on-failure --parallel 4
AISLADO
