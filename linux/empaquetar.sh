#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
# Genera los dos paquetes a partir de una compilación nativa de Linux.
set -euo pipefail
umask 022 # las carpetas de los paquetes, iguales en cualquier equipo
build=$(cd "${1:-build}" && pwd -P)
salida=${2:-"$build/paquetes"}
mkdir -p "$salida"
salida=$(cd "$salida" && pwd -P)
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-0}
cpack --config "$build/CPackConfig.cmake" -G DEB -B "$salida"

# El .deb ya contiene el árbol /usr con propietario y grupo normalizados.
# Aprovecharlo evita filtrar el usuario de compilación o instalar dos veces.
base="$salida/KriptaView-linux-$(uname -m)"
dpkg-deb --fsys-tarfile "$base.deb" | gzip -n -9 > "$base.tar.gz"
sha256sum "$base.deb" "$base.tar.gz"
