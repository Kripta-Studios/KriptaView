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
add_executable(kriptaview_gtk main.c archivos.c lienzo.c entrada.c panel.c interaccion.c buscar.c "${recursos}")
set_target_properties(kriptaview_gtk PROPERTIES OUTPUT_NAME kriptaview
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_definitions(kriptaview_gtk PRIVATE _GNU_SOURCE)
target_compile_options(kriptaview_gtk PRIVATE -Wall -Wextra -Wformat=2)
target_link_libraries(kriptaview_gtk PRIVATE kriptaview PkgConfig::GTK m)

install(TARGETS kriptaview_gtk RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES com.kriptastudios.KriptaView.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${icono}" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
        RENAME com.kriptastudios.KriptaView.svg)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/NOTICE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/kriptaview")
