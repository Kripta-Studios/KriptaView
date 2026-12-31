# KriptaView para macOS. Solo hacen falta las herramientas de línea de órdenes: ni Xcode, ni actool, ni storyboards.
enable_language(OBJC)

option(KV_GUION "Prueba sin interacción, con guion y capturas (fuente/KVGuion.m); nunca en lo que se distribuye" OFF)
set(ICONO "${CMAKE_CURRENT_BINARY_DIR}/KriptaView.icns")

# El icono, desde el PNG común
set(CONJUNTO "${CMAKE_CURRENT_BINARY_DIR}/KriptaView.iconset")
set(PNG "${PROJECT_SOURCE_DIR}/docs/icono.png")
set(ORDENES)
foreach(t 16 32 128 256 512)
    math(EXPR d "${t} * 2")
    list(APPEND ORDENES COMMAND sips -z ${t} ${t} "${PNG}" --out "${CONJUNTO}/icon_${t}x${t}.png" > /dev/null
                        COMMAND sips -z ${d} ${d} "${PNG}" --out "${CONJUNTO}/icon_${t}x${t}@2x.png" > /dev/null)
endforeach()
add_custom_command(OUTPUT "${ICONO}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CONJUNTO}"
    ${ORDENES}
    COMMAND iconutil -c icns "${CONJUNTO}" -o "${ICONO}"
    DEPENDS "${PNG}" COMMENT "Icono" VERBATIM)

set(TEXTOS
    recursos/es.lproj/Localizable.strings recursos/es.lproj/InfoPlist.strings
    recursos/en.lproj/Localizable.strings recursos/en.lproj/InfoPlist.strings)

set(FUENTES
    fuente/KVAccesible.m
    fuente/KVAcerca.m
    fuente/KVAjustes.m
    fuente/KVBuscador.m
    fuente/KVDocumento.m
    fuente/KVEstilo.m
    fuente/KVExtras.m
    fuente/KVFichero.m
    fuente/KVFormulario.m
    $<$<BOOL:${KV_GUION}>:fuente/KVGuion.m>
    fuente/KVImpresion.m
    fuente/KVIndicador.m
    fuente/KVInicio.m
    fuente/KVLateral.m
    fuente/KVLetras.c
    fuente/KVLienzo.m
    fuente/KVMenus.m
    fuente/KVNotas.m
    fuente/KVPintor.m
    fuente/KVPropiedades.m
    fuente/KVRecientes.m
    fuente/KVVentana.m
    fuente/KVVisor.m)
add_executable(KriptaViewApp MACOSX_BUNDLE fuente/main.m ${FUENTES} "${ICONO}" ${TEXTOS})

set_source_files_properties("${ICONO}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
foreach(t ${TEXTOS})
    get_filename_component(d ${t} DIRECTORY)
    get_filename_component(d ${d} NAME)
    set_source_files_properties(${t} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/${d})
endforeach()

set(KV_MINIMO "${CMAKE_OSX_DEPLOYMENT_TARGET}")
if(NOT KV_MINIMO)
    execute_process(COMMAND sw_vers -productVersion OUTPUT_VARIABLE KV_MINIMO OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()

set_target_properties(KriptaViewApp PROPERTIES
    OUTPUT_NAME KriptaView
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/recursos/Info.plist.in"
    OBJC_STANDARD 11
    OBJC_EXTENSIONS ON
    OBJC_VISIBILITY_PRESET hidden
)
target_compile_definitions(KriptaViewApp PRIVATE NS_BLOCK_ASSERTIONS $<$<BOOL:${KV_GUION}>:KV_GUION>)
# en Cocoa la firma de los delegados y los bloques viene dada, y a menudo sobra algún parámetro
target_compile_options(KriptaViewApp PRIVATE -fobjc-arc ${KV_AVISOS} -Wno-unused-parameter -Wundeclared-selector $<$<NOT:$<CONFIG:Debug>>:-Os>)
target_link_libraries(KriptaViewApp PRIVATE kriptaview
    "-framework AppKit" "-framework QuartzCore" "-framework IOSurface" "-framework ApplicationServices")
target_link_options(KriptaViewApp PRIVATE -Wl,-dead_strip $<$<NOT:$<CONFIG:Debug>>:-Wl,-x>)

file(GLOB avisos "${KV_MOTOR_DIR}/LICENSES/*")
set_target_properties(KriptaViewApp PROPERTIES LINK_DEPENDS "${PROJECT_SOURCE_DIR}/nucleo/herramientas/avisos.sh;${PROJECT_SOURCE_DIR}/LICENSE;${PROJECT_SOURCE_DIR}/NOTICE;${KV_MOTOR_DIR}/NOTICE;${KV_MOTOR_DIR}/COPYING.libdeflate;${avisos}")
add_custom_command(TARGET KriptaViewApp POST_BUILD
    COMMAND "${PROJECT_SOURCE_DIR}/nucleo/herramientas/avisos.sh" "${PROJECT_SOURCE_DIR}" "${KV_MOTOR_DIR}"
            "$<TARGET_BUNDLE_DIR:KriptaViewApp>/Contents/Resources/licencias"
    COMMAND codesign --force -s - "$<TARGET_BUNDLE_DIR:KriptaViewApp>"
    COMMENT "Licencias y firma ad hoc" VERBATIM)

# Cerrar y cambiar de documento con todo a medias: ni se cuelga ni usa lo que ya no está. Más útil con saneadores.
if(KV_PRUEBAS AND KV_GUION)
    configure_file("${PROJECT_SOURCE_DIR}/docs/muestras/mareas.pdf" "${CMAKE_CURRENT_BINARY_DIR}/cierre/ligero.pdf" COPYONLY)
    # una página que tarda: miles de curvas translúcidas. Con una ligera, la ventana está hecha antes de poder cerrarla
    set(c "/T gs\n")
    foreach(i RANGE 1 199)
        math(EXPR x "(${i} * 137) % 612")
        math(EXPR y "(${i} * 251) % 792")
        string(APPEND c "0.${i} 0.5 0.${y} rg 0 ${y} m ${x} 792 ${y} 0 612 ${x} c ${y} ${x} 0 612 ${x} 0 c h f*\n")
    endforeach()
    string(REPEAT "${c}" 8 c)
    string(LENGTH "${c}" n)
    set(objetos "<< /Type /Catalog /Pages 2 0 R >>" "<< /Type /Pages /Count 1 /Kids [3 0 R] >>"
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /ExtGState << /T << /ca 0.3 >> >> >> >>"
        "<< /Length ${n} >>\nstream\n${c}endstream")
    set(pdf "%PDF-1.7\n")
    set(tabla "0000000000 65535 f \n")
    set(k 0)
    foreach(o IN LISTS objetos)
        math(EXPR k "${k} + 1")
        string(LENGTH "${pdf}" d)
        math(EXPR d "10000000000 + ${d}")
        string(SUBSTRING "${d}" 1 10 d)
        string(APPEND tabla "${d} 00000 n \n")
        string(APPEND pdf "${k} 0 obj\n${o}\nendobj\n")
    endforeach()
    string(LENGTH "${pdf}" d)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cierre/pesado.pdf" "${pdf}xref\n0 5\n${tabla}trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n${d}\n%%EOF\n")
    add_test(NAME mac_cierre COMMAND KriptaViewApp WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/cierre")
    set_tests_properties(mac_cierre PROPERTIES TIMEOUT 330
        ENVIRONMENT "KV_GUION=${CMAKE_CURRENT_SOURCE_DIR}/pruebas/cierre.guion;KV_LIMITE=300"
        FAIL_REGULAR_EXPRESSION "error -?[0-9];AddressSanitizer;runtime error")

    # Con las clases de la aplicación, sin enseñar la ventana. `recarga`: otro programa cambia el fichero mientras se anota.
    # `cerrar`: con la ventana a medio colocar
    foreach(p recarga cerrar)
        add_executable(mac_${p} pruebas/${p}.m ${FUENTES})
        set_target_properties(mac_${p} PROPERTIES OBJC_STANDARD 11 OBJC_EXTENSIONS ON)
        target_include_directories(mac_${p} PRIVATE fuente)
        target_compile_definitions(mac_${p} PRIVATE KV_GUION)
        target_compile_options(mac_${p} PRIVATE -fobjc-arc ${KV_AVISOS} -Wno-unused-parameter)
        target_link_libraries(mac_${p} PRIVATE kriptaview
            "-framework AppKit" "-framework QuartzCore" "-framework IOSurface" "-framework ApplicationServices")
        add_test(NAME mac_${p} COMMAND mac_${p})
        set_tests_properties(mac_${p} PROPERTIES TIMEOUT 120)
    endforeach()
endif()
