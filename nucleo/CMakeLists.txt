# Núcleo común del lector. Todo lo que toca las tripas del motor pasa por kv_interno.h.
add_library(kriptaview STATIC
    src/kv_adjuntos.c
    src/kv_ajeno.c
    src/kv_anotaciones.c
    src/kv_autoenlaces.c
    src/kv_busqueda.c
    src/kv_cadenas.c
    src/kv_capas.c
    src/kv_cid.c
    src/kv_cifrado.c
    src/kv_color.c
    src/kv_cripto.c
    src/kv_doc.c
    src/kv_escribir.c
    src/kv_calculo.c
    src/kv_firmas.c
    src/kv_formularios.c
    src/kv_hueco.c
    src/kv_imagen.c
    src/kv_letras.c
    src/kv_nav.c
    src/kv_paginas.c
    src/kv_reparar.c
    src/kv_teselas.c
    src/kv_texto.c
    src/kv_texto_extraer.c
    src/kv_texto_fuentes.c
    src/kv_texto_orden.c
    src/kv_unicode.c
    src/kv_vista.c
)
set_target_properties(kriptaview PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
    POSITION_INDEPENDENT_CODE ON
)
target_include_directories(kriptaview
    PUBLIC include
    PRIVATE src
)
# las cabeceras internas del motor no se compilan con nuestros avisos
target_include_directories(kriptaview SYSTEM PRIVATE "${KV_MOTOR_DIR}/src" "${KV_MOTOR_DIR}/third_party")
if(APPLE)
    target_compile_definitions(kriptaview PRIVATE _DARWIN_C_SOURCE)
else()
    target_compile_definitions(kriptaview PRIVATE _GNU_SOURCE)
endif()
if(WIN32)
    # Las funciones de POSIX que usan el núcleo, sus pruebas y sus herramientas: windows/kv_windows.h
    set(KV_WINDOWS_DEFINICIONES _WIN32_WINNT=0x0A00 _FILE_OFFSET_BITS=64 __USE_MINGW_ANSI_STDIO=1
        _POSIX_C_SOURCE=200809L _POSIX_THREAD_SAFE_FUNCTIONS=200809L CACHE INTERNAL "")
    set(KV_WINDOWS_OPCIONES -Wa,-muse-unaligned-vector-move "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/windows/kv_windows.h\"" CACHE INTERNAL "")
    target_sources(kriptaview PRIVATE windows/kv_windows.c)
    target_include_directories(kriptaview PRIVATE windows)
    target_compile_definitions(kriptaview PRIVATE ${KV_WINDOWS_DEFINICIONES} KV_W_FUGAZ)
    target_compile_options(kriptaview PRIVATE ${KV_WINDOWS_OPCIONES})
    target_link_libraries(kriptaview PRIVATE bcrypt)
    # Nada que instalar: los programas llevan dentro lo de GCC
    target_link_options(kriptaview PUBLIC -static -Wl,--stack,8388608)
endif()
target_compile_options(kriptaview PRIVATE ${KV_AVISOS})
# Apagado mientras el motor no lo traiga probado. Con 16 rinde casi como con 32; por debajo de 13 no cabe una foto de página
# entera. Si el motor no sabe hacerlo, se queda en 0.
set(KV_IMAGENES_MB 0 CACHE STRING "MB de fotos descomprimidas que guarda cada apertura del motor; 0, ninguna")
set(imagenes_mb 0)
file(GLOB cabeceras_motor "${KV_MOTOR_DIR}/include/*.h")
foreach(cabecera ${cabeceras_motor})
    file(STRINGS "${cabecera}" linea REGEX "bp_set_image_cache")
    if(linea)
        set(imagenes_mb ${KV_IMAGENES_MB})
    endif()
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${cabeceras_motor})
message(STATUS "Fotos descomprimidas que guarda el motor: ${imagenes_mb} MB")
target_compile_definitions(kriptaview PRIVATE KV_IMAGENES_MB=${imagenes_mb})
find_package(ZLIB REQUIRED) # la misma que usa el motor
target_link_libraries(kriptaview PUBLIC kret_pdf_engine::kret_pdf_engine PRIVATE ZLIB::ZLIB)

if(KV_MODULOS)
    target_compile_definitions(kriptaview PRIVATE KV_MODULOS)
    target_link_libraries(kriptaview PRIVATE ${CMAKE_DL_LIBS})
endif()

if(KV_PRUEBAS)
    add_subdirectory(tests)
endif()
