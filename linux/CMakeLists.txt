# SPDX-License-Identifier: AGPL-3.0-only
include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk+-3.0>=3.24)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)

set(icono "${PROJECT_SOURCE_DIR}/docs/icono.svg")
set(recursos "${CMAKE_CURRENT_BINARY_DIR}/recursos.c")
add_custom_command(OUTPUT "${recursos}"
    COMMAND "${GLIB_COMPILE_RESOURCES}" --generate-source "--target=${recursos}"
            "--sourcedir=${PROJECT_SOURCE_DIR}/docs" "${CMAKE_CURRENT_SOURCE_DIR}/recursos.xml"
    DEPENDS recursos.xml "${icono}" VERBATIM)
add_library(kv_linux OBJECT ventana.c archivos.c lienzo.c entrada.c panel.c interaccion.c buscar.c documento.c
    formulario.c accesible.c edicion.c anotar.c comentario.c renglones.c capas.c adjuntos.c extraer.c "${recursos}")
target_compile_definitions(kv_linux PUBLIC _GNU_SOURCE)
target_include_directories(kv_linux PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/src")
target_compile_options(kv_linux PUBLIC -Wall -Wextra -Wformat=2)
target_link_libraries(kv_linux PUBLIC kriptaview PkgConfig::GTK m)
add_executable(kriptaview_gtk main.c)
set_target_properties(kriptaview_gtk PROPERTIES OUTPUT_NAME kriptaview)
set_target_properties(kv_linux kriptaview_gtk PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_link_libraries(kriptaview_gtk PRIVATE kv_linux)

if(KV_PRUEBAS)
    add_executable(kv_prueba_gtk pruebas.c prueba_salida.c)
    set_target_properties(kv_prueba_gtk PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(kv_prueba_gtk PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/tests")
    target_link_libraries(kv_prueba_gtk PRIVATE kv_linux)
    target_compile_definitions(kv_prueba_gtk PRIVATE KV_PDF_ADJUNTO="${PROJECT_SOURCE_DIR}/nucleo/tests/datos/aes_256_adjunto.pdf")
    add_test(NAME gtk_salida COMMAND kv_prueba_gtk --salida)
    set_tests_properties(gtk_salida PROPERTIES TIMEOUT 20 ENVIRONMENT "G_DEBUG=fatal-criticals")
    add_test(NAME gtk COMMAND kv_prueba_gtk)
    set_tests_properties(gtk PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90 ENVIRONMENT "G_DEBUG=fatal-criticals")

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
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/NOTICE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/kriptaview")
