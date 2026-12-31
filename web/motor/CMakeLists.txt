# El motor y el núcleo para el Worker: kv.mjs y kv.wasm, junto a obrero.js. Se compila con emcmake.
add_executable(kv puente.c)
set_target_properties(kv PROPERTIES SUFFIX .mjs C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
target_compile_options(kv PRIVATE ${KV_AVISOS})
target_link_libraries(kv PRIVATE kriptaview)
# Todo por tamaño: con -O3 baja casi el doble y dibuja un plano solo un 5 % antes. Sin código reubicable, que aquí no sirve
foreach(parte kret_pdf_engine kriptaview kv)
    set_target_properties(${parte} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
    target_compile_options(${parte} PRIVATE -Oz)
endforeach()
target_link_options(kv PRIVATE -Oz)
# Lo que obrero.js llama del núcleo sin pasar por puente.c
set(exportadas
    malloc free
    kv_doc_cerrar kv_doc_paginas kv_doc_medir kv_doc_rasgos kv_doc_guardable kv_doc_version kv_doc_peso kv_doc_soltar_memoria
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
# Las letras y las tablas grandes, en ficheros sueltos: letras/. En generado/, los .inc del motor y del núcleo sin ellas
find_program(KV_NODE node REQUIRED)
set(generado ${CMAKE_CURRENT_BINARY_DIR}/generado)
set(sin_tablas ${generado}/fuentes/kripta_cmaps.inc ${generado}/fuentes/kripta_fnt_reserva.inc ${generado}/kv_cid_web.inc)
file(GLOB letras CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/nucleo/fuentes/*)
add_custom_command(OUTPUT letras/reserva.txt ${sin_tablas}
    COMMAND ${KV_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/letras.mjs ${PROJECT_SOURCE_DIR} ${KV_MOTOR_DIR} ${CMAKE_CURRENT_BINARY_DIR}/letras ${generado}
    DEPENDS letras.mjs ${letras} ${PROJECT_SOURCE_DIR}/nucleo/src/kv_cid_tablas.inc
            ${KV_MOTOR_DIR}/src/fuentes/kripta_cmaps.inc ${KV_MOTOR_DIR}/src/fuentes/kripta_fnt_reserva.inc VERBATIM)
add_custom_target(kv_letras ALL DEPENDS letras/reserva.txt ${sin_tablas})
add_dependencies(kret_pdf_engine kv_letras)
add_dependencies(kriptaview kv_letras)
target_include_directories(kret_pdf_engine BEFORE PRIVATE ${generado})
target_include_directories(kriptaview PRIVATE ${generado})
set_property(SOURCE ${PROJECT_SOURCE_DIR}/nucleo/src/kv_cid.c TARGET_DIRECTORY kriptaview APPEND PROPERTY COMPILE_DEFINITIONS KV_CID_WEB)
# Las letras chinas, japonesas y coreanas de los PDF que no las llevan: Noto CJK en trozos, en letras/asia. La primera vez baja las cuatro
# colecciones (93 MB); quien ya las tenga puede decir dónde con KV_NOTO_CJK.
set(KV_NOTO_CJK "${CMAKE_BINARY_DIR}/noto-cjk" CACHE PATH "Carpeta con las colecciones de Noto CJK, o donde dejarlas")
add_custom_command(OUTPUT letras/asia/carpeta.js
    COMMAND ${KV_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/asia/generar.mjs ${KV_NOTO_CJK} ${CMAKE_CURRENT_BINARY_DIR}/letras/asia
    DEPENDS asia/generar.mjs asia/cff.mjs asia/orden.txt asia/OFL.txt trozo.js VERBATIM)
add_custom_target(kv_asia ALL DEPENDS letras/asia/carpeta.js)
