# Pruebas del núcleo: ctest --test-dir build
function(kv_prueba nombre)
    add_executable(kv_prueba_${nombre} ${nombre}.c)
    set_target_properties(kv_prueba_${nombre} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_compile_options(kv_prueba_${nombre} PRIVATE -Wall -Wextra)
    if(NOT APPLE)
        target_compile_definitions(kv_prueba_${nombre} PRIVATE _GNU_SOURCE)
    endif()
    target_link_libraries(kv_prueba_${nombre} PRIVATE kriptaview)
    add_test(NAME ${nombre} COMMAND kv_prueba_${nombre})
endfunction()

kv_prueba(vista)
kv_prueba(dibujo)
