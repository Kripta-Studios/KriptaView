#!/bin/bash
# El plan de teselas de la web, con dobles del documento y los saneadores de memoria.
set -euo pipefail
cd "$(dirname "$0")/../.."
salida=$(mktemp -d)
trap 'rm -r "$salida"' EXIT
cc -std=gnu11 -g -O1 -fsanitize=address,undefined -Wall -Wextra -Inucleo/include -Inucleo/src -Iweb/vista \
  web/pruebas/plan.c web/vista/plan.c nucleo/src/kv_color.c -lm -o "$salida/plan"
"$salida/plan"
