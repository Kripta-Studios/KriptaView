#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
# Todas las pruebas de la interfaz, repartidas en tandas para no cargar el equipo. Uso: todo.sh SITIO [CAPTURAS]
# KV_PW, la carpeta con Playwright. Con KV_CADDY se sirven con ese Caddy y despliegue/kriptaview.caddy.
set -u
cd "$(dirname "$0")/../.." || exit 1
sitio=$1; fotos=${2:-$(mktemp -d)}; r=$(mktemp -d); mal=0; pdf=docs/muestras/mareas.pdf; t=web/pruebas
lanzar() { n=$1; g="$t/$2"; shift 2; { nice -n 10 node "$g" "$@" >"$r/$n" 2>&1; echo $? >"$r/$n.sale"; } & }
lanzar uso uso.mjs "$sitio" "$pdf"; lanzar editar editar.mjs "$sitio"; lanzar teclado teclado.mjs "$sitio" "$pdf"; wait
lanzar movil movil.mjs "$sitio" "$pdf"; [ -n "${KV_CADDY:-}" ] || lanzar instalada instalada.mjs "$sitio" "$pdf"; lanzar casos casos.mjs "$sitio" "$pdf"; wait
for n in chromium firefox webkit; do lanzar "pantallas-$n" pantallas.mjs "$sitio" "$pdf" "$fotos" $n; done; wait
for f in "$r"/*.sale; do [ "$(cat "$f")" = 0 ] || mal=1; cat "${f%.sale}"; done
rm -r "$r"; exit $mal
