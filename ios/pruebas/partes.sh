#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# El reparto de las pruebas de interfaz, partes.txt.
#   ios/pruebas/partes.sh           comprueba que cada prueba que hay está en una parte, y solo en una, y las dice todas
#   ios/pruebas/partes.sh 1         lo mismo, y dice las de esa parte
set -euo pipefail
cd "$(dirname "$0")"
hay=$(awk '/^@implementation /{c = $2} /^- \(void\)test/{sub(/^- \(void\)/, ""); sub(/[^A-Za-z0-9_].*/, ""); print c "/" $0}' interfaz/*.m | LC_ALL=C sort)
estan=$(sed '/^#/d;/^$/d;s/^[12] //' partes.txt | LC_ALL=C sort)
[ -n "$hay" ] || { echo "partes.sh: no encuentro ninguna prueba" >&2; exit 1; }
if [ "$hay" != "$estan" ]; then
    echo "partes.sh: partes.txt (+) no es lo que hay en interfaz/ (-):" >&2
    diff <(echo "$hay") <(echo "$estan") | sed -n 's/^</  -/p;s/^>/  +/p' >&2
    exit 1
fi
[ $# != 0 ] || { echo "$estan"; exit; }
sed -n "s/^$1 //p" partes.txt | grep . || { echo "partes.sh: no hay parte $1" >&2; exit 1; }
