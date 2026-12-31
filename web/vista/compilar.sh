#!/bin/bash
# vista.wasm: lo que del núcleo va en el hilo de la interfaz. Uso: vista/compilar.sh SALIDA (con emcc en el PATH)
set -euo pipefail
cd "$(dirname "$0")/../.."
exporta=(kv_vista_{nueva,liberar,ventana,modo,giro,ajustar,zoom,zoom_paso,encuadrar,mostrar,poner,ir_pagina,ir,atras,adelante,pagina,zoom_actual,ajuste_actual,giro_actual,posicion,tramo,a_pagina,a_pantalla}
         kv_teselas_{entregar,completo,miniatura_tema,liberar} kv_texto_{en_punto,car_en_punto,palabra,linea,bloque,utf8,soltar}
         kv_tema_{color,es_oscuro})
lista=$(printf ',_%s' "${exporta[@]}")
emcc -std=c11 -Os -flto -fvisibility=hidden -D_GNU_SOURCE -Wall -Wextra -Werror \
  -Inucleo/include -Inucleo/src -Iweb/vista -isystem motor/include -isystem motor/src -isystem motor/third_party \
  web/vista/vista.c nucleo/src/kv_vista.c web/vista/plan.c nucleo/src/kv_texto.c nucleo/src/kv_unicode.c nucleo/src/kv_color.c motor/src/sistema/kripta_reserva.c \
  --no-entry -sSTANDALONE_WASM -sALLOW_MEMORY_GROWTH -sSTACK_SIZE=262144 -sMALLOC=emmalloc \
  -sEXPORTED_FUNCTIONS="${lista:1}" -o "$1"
