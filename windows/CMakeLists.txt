# KriptaView para Windows 10 y 11 de 64 bits: Win32 con Direct2D y nada que instalar aparte.
enable_language(CXX)
find_package(Python3 COMPONENTS Interpreter)

include(avisos.cmake) # avisos/*.txt, avisos.rc y avisos.inc, en la carpeta de compilación

# windres no entiende las rutas con espacios en -I: los recursos van solos, sin carpetas de cabeceras
add_library(kv_recursos OBJECT recursos/kriptaview.rc "${CMAKE_CURRENT_BINARY_DIR}/avisos.rc")
target_compile_definitions(kv_recursos PRIVATE KV_V1=${PROJECT_VERSION_MAJOR} KV_V2=${PROJECT_VERSION_MINOR} KV_V3=${PROJECT_VERSION_PATCH})
set_property(SOURCE recursos/kriptaview.rc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/recursos/kriptaview.ico;${CMAKE_CURRENT_SOURCE_DIR}/recursos/kriptaview.manifest")

set(KV_VENTANA_FUENTES
    fuente/base.cpp fuente/almacen.cpp fuente/imagen.cpp fuente/dibujo.cpp fuente/letras.cpp fuente/ventana.cpp fuente/campo.cpp fuente/hojas.cpp fuente/inicio.cpp
    fuente/documento.cpp fuente/vista.cpp fuente/lector.cpp fuente/notas.cpp fuente/formulario.cpp fuente/busqueda.cpp fuente/panel.cpp
    fuente/firmas.cpp fuente/guardar.cpp fuente/imprimir.cpp fuente/compartir.cpp fuente/accesible.cpp fuente/principal.cpp)

set(avisos ${KV_AVISOS})
list(REMOVE_ITEM avisos -Wstrict-prototypes -Wmissing-prototypes) # no son de C++
function(kv_ventana destino)
    target_compile_features(${destino} PRIVATE cxx_std_17)
    target_include_directories(${destino} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(${destino} PRIVATE UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A000006)
    target_compile_options(${destino} PRIVATE ${avisos} -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -fstack-protector-strong
        -Wa,-muse-unaligned-vector-move)
    target_link_libraries(${destino} PRIVATE kriptaview d2d1 d3d11 dxgi dwrite dxguid windowscodecs dwmapi uxtheme shcore imm32 crypt32
        comdlg32 shell32 shlwapi ole32 oleaut32 uuid uiautomationcore gdi32 user32 advapi32)
    # 8 MiB de pila para los PDF muy anidados; lo de GCC, dentro
    target_link_options(${destino} PRIVATE -municode -static -Wl,--gc-sections -Wl,--stack,8388608 -Wl,--dynamicbase,--nxcompat,--high-entropy-va)
endfunction()

add_executable(KriptaView WIN32 ${KV_VENTANA_FUENTES} $<TARGET_OBJECTS:kv_recursos>)
kv_ventana(KriptaView)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_link_options(KriptaView PRIVATE -s)
endif()
add_custom_command(TARGET KriptaView POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/nucleo/fuentes" "$<TARGET_FILE_DIR:KriptaView>/fuentes")

if(KV_PRUEBAS)
    # La misma ventana, sin enseñarla y manejada por un guión: pruebas/guion.cpp
    add_executable(prueba_ventana pruebas/guion.cpp ${KV_VENTANA_FUENTES} $<TARGET_OBJECTS:kv_recursos>)
    kv_ventana(prueba_ventana)
    target_compile_definitions(prueba_ventana PRIVATE KV_PRUEBAS_UI)
    target_link_options(prueba_ventana PRIVATE -Wl,--wrap=kv_w_write)
    foreach(g lectura cambios perdidas cierre atasco corte salida_dibujo salida_guarda salida_copia salida_arranca salida_firma salida_adjunto salida_espera salida_cierra salida_descarta salida_dos
            tarjeta tarjeta_moviendo campos letras)
        add_test(NAME windows_${g} COMMAND ${CMAKE_COMMAND} "-DVENTANA=$<TARGET_FILE:prueba_ventana>" "-DGUION=${CMAKE_CURRENT_SOURCE_DIR}/pruebas/${g}.guion"
            "-DRAIZ=${PROJECT_SOURCE_DIR}" "-DCARPETA=${CMAKE_CURRENT_BINARY_DIR}/pruebas/${g}" -P "${CMAKE_CURRENT_SOURCE_DIR}/pruebas/prueba.cmake")
        set_tests_properties(windows_${g} PROPERTIES TIMEOUT 600)
    endforeach()
    set_tests_properties(windows_atasco windows_corte windows_salida_dibujo windows_salida_guarda windows_salida_copia windows_salida_arranca
        windows_salida_espera windows_salida_cierra windows_salida_descarta windows_salida_dos
        PROPERTIES ENVIRONMENT KRIPTAVIEW_SIN_POSIX=1)
    # Todas las ventanas comparten un cerrojo, y algunas pruebas lo retienen adrede más de lo que las demás esperan por él
    set_tests_properties(windows_atasco windows_corte windows_salida_dibujo windows_salida_guarda windows_salida_copia windows_salida_arranca
        windows_salida_espera windows_salida_cierra windows_salida_descarta windows_salida_dos PROPERTIES RESOURCE_LOCK cerrojo)
    set_tests_properties(windows_corte PROPERTIES TIMEOUT 1200) # arranca el programa unas treinta veces
    # la misma, con la tarjeta perdida entre pedirla y usarla
    add_test(NAME windows_tarjeta_muerta COMMAND ${CMAKE_COMMAND} "-DVENTANA=$<TARGET_FILE:prueba_ventana>" "-DGUION=${CMAKE_CURRENT_SOURCE_DIR}/pruebas/tarjeta.guion"
        "-DRAIZ=${PROJECT_SOURCE_DIR}" "-DCARPETA=${CMAKE_CURRENT_BINARY_DIR}/pruebas/tarjeta_muerta" -P "${CMAKE_CURRENT_SOURCE_DIR}/pruebas/prueba.cmake")
    set_tests_properties(windows_tarjeta_muerta PROPERTIES TIMEOUT 600 ENVIRONMENT KV_PRUEBA_TARJETA_MUERTA=1)
    if(Python3_FOUND)
        add_test(NAME windows_textos COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/textos.py" --mirar)
    endif()
endif()

# ==================== Paquetes: cmake --build … --target paquetes ====================
# Un .zip que se usa desde donde se descomprime y un instalador para la cuenta de quien lo abre.
set(KV_V KV_V1=${PROJECT_VERSION_MAJOR} KV_V2=${PROJECT_VERSION_MINOR} KV_V3=${PROJECT_VERSION_PATCH})
add_library(kv_instalador_recursos OBJECT EXCLUDE_FROM_ALL instalador/instalador.rc)
target_compile_definitions(kv_instalador_recursos PRIVATE ${KV_V})
function(kv_instalador destino)
    add_executable(${destino} WIN32 EXCLUDE_FROM_ALL instalador/instalador.cpp $<TARGET_OBJECTS:kv_instalador_recursos> ${ARGN})
    target_compile_features(${destino} PRIVATE cxx_std_17)
    target_include_directories(${destino} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(${destino} PRIVATE UNICODE _UNICODE _WIN32_WINNT=0x0A00 ${KV_V})
    target_compile_options(${destino} PRIVATE ${avisos} -fno-exceptions -fno-rtti -fstack-protector-strong)
    target_link_libraries(${destino} PRIVATE comctl32 shell32 shlwapi ole32 uuid advapi32 user32)
    target_link_options(${destino} PRIVATE -municode -static -s -Wl,--dynamicbase,--nxcompat,--high-entropy-va)
endfunction()
kv_instalador(kv_desinstalador)
add_executable(kv_empaquetar EXCLUDE_FROM_ALL instalador/empaquetar.c)
target_compile_options(kv_empaquetar PRIVATE ${KV_AVISOS})
target_compile_definitions(kv_empaquetar PRIVATE UNICODE _WIN32_WINNT=0x0A00)
target_link_options(kv_empaquetar PRIVATE -municode)
target_link_libraries(kv_empaquetar PRIVATE cabinet)

set(paquete $<TARGET_FILE:KriptaView> KriptaView.exe $<TARGET_FILE:kv_desinstalador> desinstalar.exe
    "${CMAKE_CURRENT_SOURCE_DIR}/LEEME.txt" LEEME.txt)
foreach(f ${KV_AVISOS_TXT})
    list(APPEND paquete "${CMAKE_CURRENT_BINARY_DIR}/avisos/${f}" "avisos\\${f}")
endforeach()
file(GLOB fuentes RELATIVE "${PROJECT_SOURCE_DIR}/nucleo/fuentes" "${PROJECT_SOURCE_DIR}/nucleo/fuentes/*")
foreach(f ${fuentes})
    list(APPEND paquete "${PROJECT_SOURCE_DIR}/nucleo/fuentes/${f}" "fuentes\\${f}")
endforeach()
# junto a su .rc: así windres no necesita carpetas de cabeceras
configure_file(instalador/paquete.rc paquete.rc COPYONLY)
add_custom_command(OUTPUT paquete.bin COMMAND kv_empaquetar "${CMAKE_CURRENT_BINARY_DIR}/paquete.bin" ${paquete}
    DEPENDS KriptaView kv_desinstalador kv_empaquetar LEEME.txt "${CMAKE_CURRENT_BINARY_DIR}/avisos.rc" VERBATIM)
add_custom_target(kv_paquete_bin DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/paquete.bin")
add_library(kv_paquete_rc OBJECT EXCLUDE_FROM_ALL "${CMAKE_CURRENT_BINARY_DIR}/paquete.rc")
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/paquete.rc" PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/paquete.bin")
add_dependencies(kv_paquete_rc kv_paquete_bin)
kv_instalador(kv_instalar $<TARGET_OBJECTS:kv_paquete_rc>)

set(sale "${CMAKE_BINARY_DIR}/paquetes")
add_custom_target(paquetes
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${sale}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${sale}/KriptaView/datos"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:KriptaView> "${CMAKE_CURRENT_SOURCE_DIR}/LEEME.txt" "${sale}/KriptaView"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/avisos" "${sale}/KriptaView/avisos"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/instalador/datos.txt" "${sale}/KriptaView/datos/LEEME.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/nucleo/fuentes" "${sale}/KriptaView/fuentes"
    COMMAND ${CMAKE_COMMAND} -E chdir "${sale}" ${CMAKE_COMMAND} -E tar cf KriptaView-windows-x86_64.zip --format=zip KriptaView
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${sale}/KriptaView"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:kv_instalar> "${sale}/KriptaView-windows-x86_64-instalador.exe"
    DEPENDS KriptaView kv_instalar VERBATIM)
