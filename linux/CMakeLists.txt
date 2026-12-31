# SPDX-License-Identifier: AGPL-3.0-only
include(GNUInstallDirs)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_options(${KV_AVISOS})

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk+-3.0>=3.24)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig) # la usa GTK: no es una dependencia más
find_package(Threads REQUIRED)
option(KV_CONFIANZA_LOCAL "Comprobar el emisor de firmas con el almacén local" ON)
if(KV_CONFIANZA_LOCAL)
    pkg_check_modules(CRYPTO QUIET IMPORTED_TARGET libcrypto>=3.0)
endif()
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)

set(icono "${PROJECT_SOURCE_DIR}/docs/icono.svg")
set(recursos "${CMAKE_CURRENT_BINARY_DIR}/recursos")
set(origen --manual-register "--sourcedir=${PROJECT_SOURCE_DIR}/docs" "${CMAKE_CURRENT_SOURCE_DIR}/recursos/recursos.xml")
add_custom_command(OUTPUT "${recursos}.c" "${recursos}.h"
    COMMAND "${GLIB_COMPILE_RESOURCES}" --generate-source "--target=${recursos}.c" ${origen}
    COMMAND "${GLIB_COMPILE_RESOURCES}" --generate-header "--target=${recursos}.h" ${origen}
    DEPENDS recursos/recursos.xml "${icono}" VERBATIM)
add_library(kv_linux OBJECT fuente/ventana.c fuente/tema.c fuente/iconos.c fuente/archivos.c fuente/lienzo.c fuente/entrada.c fuente/tactil.c fuente/panel.c fuente/interaccion.c fuente/buscar.c fuente/documento.c
    fuente/formulario.c fuente/calculos.c fuente/rotulos.c fuente/accesible.c fuente/edicion.c fuente/anotar.c fuente/comentario.c fuente/posicion.c fuente/renglones.c fuente/capas.c fuente/adjuntos.c
    fuente/extraer.c fuente/imagenes.c fuente/firma.c fuente/firmas.c fuente/confianza.c fuente/diferencias.c fuente/comparar.c fuente/orden.c fuente/organizar.c fuente/origenes.c fuente/vista_orden.c
    fuente/trazos.c fuente/recientes.c fuente/inicio.c fuente/flotante.c fuente/hoja.c fuente/sitio.c fuente/guardado.c fuente/letras.c fuente/textos.c
    "${recursos}.c" "${recursos}.h")
target_include_directories(kv_linux PUBLIC fuente PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(kv_linux PUBLIC _GNU_SOURCE)
target_link_libraries(kv_linux PUBLIC kriptaview PkgConfig::GTK PkgConfig::FONTCONFIG m)
if(KV_CONFIANZA_LOCAL AND CRYPTO_FOUND)
    # Solo se necesitan sus cabeceras. Se carga al consultar una firma.
    target_compile_definitions(kv_linux PRIVATE KV_CONFIANZA=1)
    target_include_directories(kv_linux SYSTEM PRIVATE ${CRYPTO_INCLUDE_DIRS})
    target_link_libraries(kv_linux PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()
add_executable(kriptaview_gtk fuente/main.c)
set_target_properties(kriptaview_gtk PROPERTIES OUTPUT_NAME kriptaview)
target_link_libraries(kriptaview_gtk PRIVATE kv_linux)

if(KV_PRUEBAS)
    add_executable(kv_prueba_orden fuente/orden.c pruebas/prueba_orden.c)
    target_include_directories(kv_prueba_orden PRIVATE fuente "${PROJECT_SOURCE_DIR}/nucleo/include")
    add_test(NAME orden COMMAND kv_prueba_orden)

    add_executable(kv_prueba_sitio fuente/sitio.c pruebas/prueba_sitio.c)
    target_compile_definitions(kv_prueba_sitio PRIVATE _GNU_SOURCE)
    target_link_libraries(kv_prueba_sitio PRIVATE kriptaview)
    target_include_directories(kv_prueba_sitio PRIVATE fuente "${PROJECT_SOURCE_DIR}/nucleo/include" "${PROJECT_SOURCE_DIR}/motor/include" "${PROJECT_SOURCE_DIR}/nucleo/tests")
    add_test(NAME sitio COMMAND kv_prueba_sitio)

    # Con una carpeta de fuentes propia: la letra de prueba, y ninguna
    add_executable(kv_prueba_letras_linux fuente/letras.c pruebas/prueba_letras.c)
    target_include_directories(kv_prueba_letras_linux PRIVATE fuente "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_letras_linux PRIVATE kriptaview PkgConfig::GTK PkgConfig::FONTCONFIG m)
    add_test(NAME letras_del_sistema COMMAND kv_prueba_letras_linux)
    add_test(NAME letras_ninguna COMMAND kv_prueba_letras_linux ninguna)

    pkg_check_modules(DIBUJO REQUIRED IMPORTED_TARGET cairo glib-2.0)
    add_executable(kv_prueba_diferencias fuente/diferencias.c pruebas/prueba_diferencias.c)
    target_include_directories(kv_prueba_diferencias PRIVATE fuente "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_diferencias PRIVATE kriptaview PkgConfig::DIBUJO m)
    add_test(NAME diferencias COMMAND kv_prueba_diferencias)

    # Probar también el caso de ejecutar el visor sin la biblioteca.
    # Los certificados de ensayo se crean en memoria, sin cambiar el equipo.
    function(prueba_confianza nombre)
        add_executable(kv_prueba_${nombre} fuente/confianza.c pruebas/prueba_confianza.c)
        target_include_directories(kv_prueba_${nombre} PRIVATE fuente "${PROJECT_SOURCE_DIR}/nucleo/include")
        if(KV_CONFIANZA_LOCAL AND CRYPTO_FOUND)
            target_compile_definitions(kv_prueba_${nombre} PRIVATE KV_CONFIANZA=1)
            target_include_directories(kv_prueba_${nombre} SYSTEM PRIVATE ${CRYPTO_INCLUDE_DIRS})
            target_link_libraries(kv_prueba_${nombre} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
        endif()
        add_test(NAME ${nombre} COMMAND kv_prueba_${nombre})
    endfunction()
    prueba_confianza(sin_almacen)
    target_compile_definitions(kv_prueba_sin_almacen PRIVATE KV_SIN_BIBLIOTECA=1 KV_LIB_CRYPTO="kv-ausente.so")
    if(KV_CONFIANZA_LOCAL AND CRYPTO_FOUND)
        prueba_confianza(confianza)
        target_link_libraries(kv_prueba_confianza PRIVATE PkgConfig::CRYPTO)
    endif()

    add_executable(kv_prueba_gtk pruebas/pruebas.c pruebas/prueba_salida.c pruebas/prueba_tactil.c pruebas/prueba_guardado.c pruebas/prueba_calculos.c
        pruebas/prueba_posicion.c pruebas/prueba_imagenes.c pruebas/prueba_organizar.c pruebas/prueba_firmas.c pruebas/prueba_colores.c)
    target_include_directories(kv_prueba_gtk PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_gtk PRIVATE kv_linux)
    target_link_options(kv_prueba_gtk PRIVATE "-Wl,--wrap=g_application_release")
    target_compile_definitions(kv_prueba_gtk PRIVATE
        KV_PDF_DOS_FIRMAS="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/firmas/dos.pdf"
        KV_PDF_AMPLIADA="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/firmas/ampliada.pdf"
        KV_PDF_ADJUNTO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256_adjunto.pdf"
        KV_PDF_PROTEGIDO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256.pdf")
    # Las de ventana cortan solas si algo se para; este plazo es la red de seguridad, con saneadores y en equipos cargados.
    add_test(NAME gtk_salida COMMAND kv_prueba_gtk --salida)
    set_tests_properties(gtk_salida PROPERTIES TIMEOUT 20 ENVIRONMENT "G_DEBUG=fatal-criticals")
    add_test(NAME gtk COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/pantalla.sh" $<TARGET_FILE:kv_prueba_gtk>)
    set_tests_properties(gtk PROPERTIES TIMEOUT 300 ENVIRONMENT "G_DEBUG=fatal-criticals")

    add_executable(kv_prueba_interfaz pruebas/prueba_interfaz.c)
    target_include_directories(kv_prueba_interfaz PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_interfaz PRIVATE kv_linux)
    target_compile_definitions(kv_prueba_interfaz PRIVATE
        KV_CUADERNO="${PROJECT_SOURCE_DIR}/docs/muestras/mareas.pdf"
        KV_PDF_DOS_FIRMAS="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/firmas/dos.pdf"
        KV_PDF_PROTEGIDO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256.pdf")
    add_test(NAME gtk_interfaz COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/pantalla.sh" $<TARGET_FILE:kv_prueba_interfaz>)
    set_tests_properties(gtk_interfaz PROPERTIES TIMEOUT 300 ENVIRONMENT "G_DEBUG=fatal-criticals")
    add_executable(kv_prueba_cierre pruebas/prueba_cierre.c)
    target_include_directories(kv_prueba_cierre PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_cierre PRIVATE kv_linux)
    add_test(NAME gtk_cierre COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/pantalla.sh" $<TARGET_FILE:kv_prueba_cierre>)
    set_tests_properties(gtk_cierre PROPERTIES TIMEOUT 300 ENVIRONMENT "G_DEBUG=fatal-criticals")
    add_executable(kv_prueba_largo pruebas/prueba_largo.c)
    target_include_directories(kv_prueba_largo PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_largo PRIVATE kv_linux)
    add_test(NAME gtk_largo COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/pantalla.sh" $<TARGET_FILE:kv_prueba_largo>)
    set_tests_properties(gtk_largo PROPERTIES TIMEOUT 300 ENVIRONMENT "G_DEBUG=fatal-criticals")

    add_executable(kv_prueba_avisos pruebas/prueba_avisos.c)
    target_include_directories(kv_prueba_avisos PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_avisos PRIVATE kv_linux)
    add_test(NAME gtk_avisos COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/pantalla.sh" $<TARGET_FILE:kv_prueba_avisos>)
    set_tests_properties(gtk_avisos PROPERTIES TIMEOUT 300 ENVIRONMENT "G_DEBUG=fatal-criticals")

    add_executable(kv_prueba_ventanas pruebas/prueba_ventanas.c)
    target_include_directories(kv_prueba_ventanas PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_ventanas PRIVATE kv_linux)
    target_compile_definitions(kv_prueba_ventanas PRIVATE
        KV_CUADERNO="${PROJECT_SOURCE_DIR}/docs/muestras/mareas.pdf"
        KV_PDF_PROTEGIDO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256.pdf")
    add_test(NAME gtk_ventanas COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/pantalla.sh" $<TARGET_FILE:kv_prueba_ventanas>)
    set_tests_properties(gtk_ventanas PROPERTIES TIMEOUT 300 ENVIRONMENT "G_DEBUG=fatal-criticals")

    # Ventanas del visor sobre el cuaderno de ejemplo, en una pantalla aislada.
    add_executable(kv_capturas EXCLUDE_FROM_ALL herramientas/capturas.c)
    target_compile_definitions(kv_capturas PRIVATE KV_CUADERNO="${PROJECT_SOURCE_DIR}/docs/muestras/mareas.pdf")
    target_link_libraries(kv_capturas PRIVATE kv_linux)
    add_executable(kv_pantallas EXCLUDE_FROM_ALL herramientas/pantallas.c)
    target_compile_definitions(kv_pantallas PRIVATE KV_CUADERNO="${PROJECT_SOURCE_DIR}/docs/muestras/mareas.pdf")
    target_link_libraries(kv_pantallas PRIVATE kv_linux)

    # Se compila solo si se pide el objetivo. Mide los mismos objetos y observa las piezas que recibe el lienzo.
    add_executable(kv_medicion EXCLUDE_FROM_ALL herramientas/medicion.c)
    target_link_libraries(kv_medicion PRIVATE kv_linux)
    target_link_options(kv_medicion PRIVATE "-Wl,--wrap=kv_teselas_fotograma")
endif()

# El ejecutable de build/linux y el instalado en bin comparten la misma ruta relativa.
set(datos_fuentes "share/kriptaview/fuentes")
set(fuentes)
foreach(familia Arimo Cousine Tinos)
    foreach(estilo Regular Bold Italic BoldItalic)
        set(nombre "${familia}-${estilo}.ttf")
        set(archivo "${PROJECT_SOURCE_DIR}/nucleo/fuentes/${nombre}")
        configure_file("${archivo}" "${PROJECT_BINARY_DIR}/${datos_fuentes}/${nombre}" COPYONLY)
        list(APPEND fuentes "${archivo}")
    endforeach()
endforeach()
install(FILES ${fuentes} DESTINATION "${CMAKE_INSTALL_DATADIR}/kriptaview/fuentes")

install(TARGETS kriptaview_gtk RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES recursos/com.kriptastudios.KriptaView.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${icono}" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
        RENAME com.kriptastudios.KriptaView.svg)
set(doc "${CMAKE_INSTALL_DATADIR}/doc/kriptaview")
set(licencias "${CMAKE_CURRENT_BINARY_DIR}/licencias")
add_custom_target(kv_avisos
    COMMAND bash "${PROJECT_SOURCE_DIR}/nucleo/herramientas/avisos.sh"
            "${PROJECT_SOURCE_DIR}" "${KV_MOTOR_DIR}" "${licencias}"
    VERBATIM)
add_dependencies(kriptaview_gtk kv_avisos)
install(FILES recursos/copyright "${PROJECT_SOURCE_DIR}/docs/ATAJOS.md" DESTINATION "${doc}")
install(DIRECTORY "${licencias}" DESTINATION "${doc}")

if(PROJECT_IS_TOP_LEVEL AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CPACK_GENERATOR DEB)
    set(CPACK_PACKAGE_VENDOR "Kripta Studios")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Kripta-Studios/KriptaView")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Lector de PDF con KriptaPDF y GTK")
    set(CPACK_PACKAGE_FILE_NAME "KriptaView-linux-${CMAKE_SYSTEM_PROCESSOR}")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_DEBIAN_PACKAGE_NAME "kriptaview")
    set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
    set(CPACK_DEBIAN_COMPRESSION_TYPE xz)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # El tema y el cargador de imágenes se descubren al ejecutar GTK.
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "adwaita-icon-theme, librsvg2-common")
    if(KV_CONFIANZA_LOCAL AND CRYPTO_FOUND)
        set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "ca-certificates, libssl3t64 | libssl3")
    endif()
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Kripta Studios")
    include(CPack)
endif()
