# cmake -DDE=RAÍZ -DA=CARPETA -P fuentes.cmake: las letras, con los nombres que llevan en la aplicación
include("${DE}/ios/fuentes.cmake")
kv_fuentes_ios("${A}")
