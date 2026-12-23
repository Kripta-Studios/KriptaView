# SPDX-License-Identifier: AGPL-3.0-only
include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk+-3.0>=3.24)
find_package(Threads REQUIRED)
option(KV_CONFIANZA_LOCAL "Comprobar el emisor de firmas con el almacén local" ON)
if(KV_CONFIANZA_LOCAL)
    pkg_check_modules(CRYPTO QUIET IMPORTED_TARGET libcrypto>=3.0)
endif()
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)

set(icono "${PROJECT_SOURCE_DIR}/docs/icono.svg")
set(recursos "${CMAKE_CURRENT_BINARY_DIR}/recursos.c")
add_custom_command(OUTPUT "${recursos}"
    COMMAND "${GLIB_COMPILE_RESOURCES}" --generate-source "--target=${recursos}"
            "--sourcedir=${PROJECT_SOURCE_DIR}/docs" "${CMAKE_CURRENT_SOURCE_DIR}/recursos.xml"
    DEPENDS recursos.xml "${icono}" VERBATIM)
add_library(kv_linux OBJECT ventana.c tema.c iconos.c archivos.c lienzo.c entrada.c tactil.c panel.c interaccion.c buscar.c documento.c
    formulario.c calculos.c rotulos.c accesible.c edicion.c anotar.c comentario.c posicion.c renglones.c capas.c adjuntos.c
    extraer.c imagenes.c firma.c firmas.c confianza.c diferencias.c comparar.c orden.c organizar.c origenes.c vista_orden.c "${recursos}")
target_compile_definitions(kv_linux PUBLIC _GNU_SOURCE)
target_include_directories(kv_linux PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/src")
target_compile_options(kv_linux PUBLIC -Wall -Wextra -Wformat=2)
target_link_libraries(kv_linux PUBLIC kriptaview PkgConfig::GTK m)
if(KV_CONFIANZA_LOCAL AND CRYPTO_FOUND)
    # Solo se necesitan sus cabeceras. Se carga al consultar una firma.
    target_compile_definitions(kv_linux PRIVATE KV_CONFIANZA=1)
    target_include_directories(kv_linux SYSTEM PRIVATE ${CRYPTO_INCLUDE_DIRS})
    target_link_libraries(kv_linux PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()
add_executable(kriptaview_gtk main.c)
set_target_properties(kriptaview_gtk PROPERTIES OUTPUT_NAME kriptaview)
set_target_properties(kv_linux kriptaview_gtk PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_link_libraries(kriptaview_gtk PRIVATE kv_linux)

if(KV_PRUEBAS)
    add_executable(kv_prueba_orden orden.c prueba_orden.c)
    set_target_properties(kv_prueba_orden PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(kv_prueba_orden PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/include")
    target_compile_options(kv_prueba_orden PRIVATE -Wall -Wextra -Wformat=2)
    add_test(NAME orden COMMAND kv_prueba_orden)

    pkg_check_modules(DIBUJO REQUIRED IMPORTED_TARGET cairo glib-2.0)
    add_executable(kv_prueba_diferencias diferencias.c prueba_diferencias.c)
    set_target_properties(kv_prueba_diferencias PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(kv_prueba_diferencias PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_compile_options(kv_prueba_diferencias PRIVATE -Wall -Wextra -Wformat=2)
    target_link_libraries(kv_prueba_diferencias PRIVATE kriptaview PkgConfig::DIBUJO m)
    add_test(NAME diferencias COMMAND kv_prueba_diferencias)

    # Probar también el caso de ejecutar el visor sin la biblioteca.
    # Los certificados de ensayo se crean en memoria, sin cambiar el equipo.
    function(prueba_confianza nombre)
        add_executable(kv_prueba_${nombre} confianza.c prueba_confianza.c)
        set_target_properties(kv_prueba_${nombre} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
        target_include_directories(kv_prueba_${nombre} PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/include")
        target_compile_options(kv_prueba_${nombre} PRIVATE -Wall -Wextra -Wformat=2)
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

    add_executable(kv_prueba_gtk pruebas.c prueba_salida.c prueba_tactil.c prueba_guardado.c prueba_calculos.c
        prueba_posicion.c prueba_imagenes.c prueba_organizar.c prueba_firmas.c)
    set_target_properties(kv_prueba_gtk PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(kv_prueba_gtk PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_gtk PRIVATE kv_linux)
    target_compile_definitions(kv_prueba_gtk PRIVATE
        KV_PDF_DOS_FIRMAS="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/firmas/dos.pdf"
        KV_PDF_AMPLIADA="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/firmas/ampliada.pdf"
        KV_PDF_ADJUNTO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256_adjunto.pdf"
        KV_PDF_PROTEGIDO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256.pdf")
    add_test(NAME gtk_salida COMMAND kv_prueba_gtk --salida)
    set_tests_properties(gtk_salida PROPERTIES TIMEOUT 20 ENVIRONMENT "G_DEBUG=fatal-criticals")
    add_test(NAME gtk COMMAND kv_prueba_gtk)
    set_tests_properties(gtk PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90 ENVIRONMENT "G_DEBUG=fatal-criticals")

    # Ventanas del visor sobre el cuaderno de ejemplo, en una pantalla aislada.
    add_executable(kv_capturas EXCLUDE_FROM_ALL capturas.c)
    set_target_properties(kv_capturas PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_compile_definitions(kv_capturas PRIVATE KV_CUADERNO="${PROJECT_SOURCE_DIR}/docs/muestras/mareas.pdf")
    target_link_libraries(kv_capturas PRIVATE kv_linux)

    # Se compila solo si se pide el objetivo. Mide los mismos objetos y observa las piezas que recibe el lienzo.
    add_executable(kv_medicion EXCLUDE_FROM_ALL medicion.c)
    set_target_properties(kv_medicion PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(kv_medicion PRIVATE kv_linux)
    target_link_options(kv_medicion PRIVATE "-Wl,--wrap=kv_teselas_fotograma")
endif()

install(TARGETS kriptaview_gtk RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES com.kriptastudios.KriptaView.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${icono}" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
        RENAME com.kriptastudios.KriptaView.svg)
set(doc "${CMAKE_INSTALL_DATADIR}/doc/kriptaview")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/NOTICE" "${PROJECT_SOURCE_DIR}/docs/ATAJOS.md"
        DESTINATION "${doc}")
install(FILES copyright DESTINATION "${doc}")
install(FILES "${KV_MOTOR_DIR}/NOTICE" "${KV_MOTOR_DIR}/LICENSE" "${KV_MOTOR_DIR}/COPYING.libdeflate"
        DESTINATION "${doc}/motor")
install(DIRECTORY "${KV_MOTOR_DIR}/LICENSES" DESTINATION "${doc}/motor")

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
