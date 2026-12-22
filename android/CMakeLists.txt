# Puente JNI de Android. compilar.sh lo usa como proyecto principal, con el NDK (para el APK) o con el JDK del equipo
# (para las pruebas en la JVM); desde el CMakeLists de la raíz, con ANDROID, solo añade la biblioteca.
cmake_minimum_required(VERSION 3.22)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(KriptaViewAndroid LANGUAGES C)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(KV_APLICACION OFF)
    set(KV_PRUEBAS OFF)
    if(NOT KV_MOTOR_DIR)
        set(KV_MOTOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../motor")
    endif()
    add_subdirectory(.. raiz)
endif()

add_library(kriptaview_jni SHARED jni/puente.c jni/encuadre.c jni/texturas.c)
set_target_properties(kriptaview_jni PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
)
target_compile_options(kriptaview_jni PRIVATE -Wall -Wextra)
# Mientras kv_texto.c sea un esqueleto, el sustituto de esta carpeta.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../nucleo/src/kv_texto.c" KV_HAY_TEXTO REGEX "kv_busqueda_nueva")
if(NOT KV_HAY_TEXTO)
    target_sources(kriptaview_jni PRIVATE jni/texto_minimo.c)
endif()
target_link_libraries(kriptaview_jni PRIVATE kriptaview)

if(ANDROID)
    target_compile_definitions(kriptaview_jni PRIVATE _GNU_SOURCE)
    target_link_libraries(kriptaview_jni PRIVATE android log)
    target_link_options(kriptaview_jni PRIVATE
        -Wl,-z,max-page-size=16384
        -Wl,--gc-sections
        -Wl,--exclude-libs,ALL
        "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/jni/exporta.map"
    )
    set_target_properties(kriptaview_jni PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/jni/exporta.map")
else()
    if(NOT KV_JDK)
        message(FATAL_ERROR "Fuera de Android hace falta -DKV_JDK=<JAVA_HOME>")
    endif()
    target_include_directories(kriptaview_jni PRIVATE "${KV_JDK}/include" "${KV_JDK}/include/darwin" "${KV_JDK}/include/linux")
    if(APPLE)
        target_compile_definitions(kriptaview_jni PRIVATE _DARWIN_C_SOURCE)
    else()
        target_compile_definitions(kriptaview_jni PRIVATE _GNU_SOURCE)
    endif()
endif()
