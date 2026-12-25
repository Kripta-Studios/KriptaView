#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

case $# in
    1)
        # Permite ejecutar las pruebas en un compositor de prueba ya aislado.
        if [[ ${KV_PRUEBA_GTK:-} == 1 ]]; then exec "$1"; fi
        ;;
    [2-5]) export GTK_THEME=${GTK_THEME:-Adwaita} GDK_SCALE=1 GDK_DPI_SCALE=${GDK_DPI_SCALE:-1} LC_ALL=C.UTF-8 ;;
    *) echo "Uso: bash linux/pantalla.sh programa [carpeta-de-capturas [opciones]]" >&2; exit 2 ;;
esac
for orden in xvfb-run xauth dbus-run-session; do
    if ! command -v "$orden" >/dev/null; then
        echo "Falta $orden. Instala xvfb, xauth y dbus-daemon para las pruebas de GTK." >&2
        exit 1
    fi
done

temporal=$(mktemp -d "${TMPDIR:-/tmp}/kv-pantalla.XXXXXXXX")
trap 'rm -rf -- "$temporal"' EXIT
export HOME="$temporal" XDG_CONFIG_HOME="$temporal/config" XDG_DATA_HOME="$temporal/datos"
export XDG_CACHE_HOME="$temporal/cache" XDG_RUNTIME_DIR="$temporal/run" TMPDIR="$temporal"
mkdir -m 700 "$XDG_RUNTIME_DIR"
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS AT_SPI_BUS_ADDRESS SESSION_MANAGER
export KV_IDIOMA=es KV_PRUEBA_GTK=1 GDK_BACKEND=x11 GSETTINGS_BACKEND=memory G_DEBUG=fatal-criticals
xvfb-run -a -s '-screen 0 1280x960x24 -nolisten tcp' dbus-run-session -- "$@"
