#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# avisos.sh <raíz del repositorio> <carpeta del motor> <destino>: la licencia y los avisos de todo lo que lleva dentro el
# programa, en ficheros numerados por orden de lectura. Van en los paquetes de las tres plataformas. No borra nada: si en el
# destino hay algo más que lo que escribe, falla.
set -euo pipefail
raiz=$1 motor=$2 a=$3
mkdir -p "$a"
cp "$raiz/NOTICE" "$a/1_KriptaView_NOTICE.txt"
cp "$raiz/LICENSE" "$a/2_LICENSE.txt"
cp "$motor/NOTICE" "$a/3_KriptaPDF_NOTICE.txt"
cp "$motor/COPYING.libdeflate" "$a/4_libdeflate.txt"
n=4
for f in "$motor"/LICENSES/*; do
    n=$((n + 1))
    cp "$f" "$a/${n}_$(basename "$f" .txt).txt"
done
# el NOTICE del motor remite a la cabecera de esta tabla
glifos=$a/$((n + 1))_Adobe_Glyph_List.txt
sed -n '2,/\*\//{s#^/\{0,1\} \{0,1\}\*\{1,\}/\{0,1\} \{0,1\}##;s# *\*/$##;p;}' "$motor/src/kripta_fnt_datos.h" >"$glifos"
grep -q "Redistributions in binary form" "$glifos"
cp "$raiz/nucleo/fuentes/OFL.txt" "$a/$((n + 2))_Arimo_Tinos_Cousine_OFL.txt"
hay=("$a"/*)
if ((${#hay[@]} != n + 2)); then
    echo "En $a hay ficheros que no son de los avisos." >&2
    exit 1
fi
