#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
# Todas las pruebas de la interfaz, repartidas en tandas para no cargar el equipo; con cuatro núcleos o menos, de una en una.
# Uso: todo.sh SITIO [CAPTURAS [NAVEGADORES…]]
# shellcheck disable=SC2086 # la lista de navegadores va suelta
# KV_PW, la carpeta con Playwright. Con KV_CADDY se sirven con ese Caddy y despliegue/kriptaview.caddy.
set -u
cd "$(dirname "$0")/../.." || exit 1
sitio=$1; fotos=${2:-$(mktemp -d)}; [ $# -lt 2 ] || shift; shift; [ $# -gt 0 ] || set -- chromium firefox webkit; todos=$*; nucleos=$(getconf _NPROCESSORS_ONLN); r=$(mktemp -d); mal=0; pdf=docs/muestras/mareas.pdf; t=web/pruebas
lanzar() { n=$1; g="$t/$2"; shift 2; { nice -n 10 node "$g" "$@" >"$r/$n" 2>&1; echo $? >"$r/$n.sale"; } & [ "$nucleos" -gt 4 ] || wait; }
lanzar uso uso.mjs "$sitio" "$pdf" $todos; lanzar editar editar.mjs "$sitio" $todos; lanzar teclado teclado.mjs "$sitio" "$pdf" $todos; wait
lanzar movil movil.mjs "$sitio" "$pdf" $todos; lanzar casos casos.mjs "$sitio" "$pdf" $todos
[ -n "${KV_CADDY:-}" ] || { lanzar instalada instalada.mjs "$sitio" "$pdf" $todos; lanzar asia asia.mjs "$sitio" $todos; }; wait
for n in $todos; do lanzar "pantallas-$n" pantallas.mjs "$sitio" "$pdf" "$fotos" "$n"; done; wait
for f in "$r"/*.sale; do [ "$(cat "$f")" = 0 ] || mal=1; cat "${f%.sale}"; done
rm -r "$r"; exit $mal
