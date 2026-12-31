# El motor y el núcleo para el Worker: kv.mjs y kv.wasm, junto a obrero.js. Se compila con emcmake.
add_executable(kv puente.c)
set_target_properties(kv PROPERTIES SUFFIX .mjs C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
target_compile_options(kv PRIVATE ${KV_AVISOS})
target_link_libraries(kv PRIVATE kriptaview)
# Lo que no dibuja, por tamaño: el núcleo, la estructura del PDF y los programas de letra
target_compile_options(kriptaview PRIVATE -Os)
foreach(fuente documento/bp_pdf fuentes/kripta_fuentes fuentes/kripta_fnt_prog documento/kripta_cifra imagen/bp_fax)
    set_property(SOURCE "${KV_MOTOR_DIR}/src/${fuente}.c" TARGET_DIRECTORY kret_pdf_engine PROPERTY COMPILE_OPTIONS -Os)
endforeach()
# Lo que obrero.js llama del núcleo sin pasar por puente.c
set(exportadas
    malloc free
    kv_doc_cerrar kv_doc_paginas kv_doc_medir kv_doc_rasgos kv_doc_guardable kv_doc_version kv_doc_soltar_memoria
    kv_doc_capa_poner kv_doc_capas_reponer
    kv_doc_texto kv_texto_n kv_texto_cars kv_texto_soltar
    kv_busqueda_por_trozos kv_busqueda_seguir kv_busqueda_estado kv_busqueda_pagina kv_busqueda_cerrar)
list(TRANSFORM exportadas PREPEND _)
list(JOIN exportadas , exportadas)
target_link_options(kv PRIVATE
    -sENVIRONMENT=worker -sMODULARIZE -sEXPORT_ES6 -sFILESYSTEM -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=4GB
    -sSTACK_SIZE=8MB -sNO_EXIT_RUNTIME
    -sEXPORTED_FUNCTIONS=${exportadas}
    -sEXPORTED_RUNTIME_METHODS=FS,UTF8ToString,stringToUTF8,lengthBytesUTF8,HEAPU8,HEAP32,HEAPU32,HEAPF32)
# Las letras, en ficheros sueltos: letras/
find_program(KV_NODE node REQUIRED)
file(GLOB letras CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/nucleo/fuentes/*)
add_custom_command(OUTPUT letras/reserva.txt
    COMMAND ${KV_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/letras.mjs ${PROJECT_SOURCE_DIR} ${KV_MOTOR_DIR} ${CMAKE_CURRENT_BINARY_DIR}/letras
    DEPENDS letras.mjs ${letras} ${KV_MOTOR_DIR}/src/fuentes/kripta_fnt_reserva.inc VERBATIM)
add_custom_target(kv_letras ALL DEPENDS letras/reserva.txt)
