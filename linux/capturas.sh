#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# Produce las ilustraciones de la guía en un escritorio virtual independiente.
set -eu
if [ "$#" -ne 2 ]; then
    echo "Uso: bash linux/capturas.sh build/linux/kv_capturas carpeta-de-salida" >&2
    exit 2
fi
programa=$1
salida=$2
temporal=$(mktemp -d "${TMPDIR:-/tmp}/kv-capturas.XXXXXXXX")
trap 'rm -rf -- "$temporal"' EXIT
export HOME="$temporal" XDG_CONFIG_HOME="$temporal/config" XDG_DATA_HOME="$temporal/datos"
export XDG_CACHE_HOME="$temporal/cache" XDG_RUNTIME_DIR="$temporal/run" TMPDIR="$temporal"
mkdir -p -m 700 "$XDG_RUNTIME_DIR"
unset WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS AT_SPI_BUS_ADDRESS SESSION_MANAGER
export KV_PRUEBA_GTK=1 GDK_BACKEND=x11 GTK_THEME=Adwaita GDK_SCALE=1 GDK_DPI_SCALE=1
export GSETTINGS_BACKEND=memory LC_ALL=C.UTF-8 G_DEBUG=fatal-criticals
xvfb-run -a -s '-screen 0 1280x960x24 -nolisten tcp' dbus-run-session -- "$programa" "$salida"
