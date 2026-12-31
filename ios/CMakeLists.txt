# KriptaView para iPhone y iPad. Con las herramientas de línea de órdenes solo se puede compilar para Catalyst, que es la
# misma aplicación en un Mac y sirve para probarla; para el simulador, el teléfono y la App Store hace falta Xcode.
# Los tres casos, en compilar.sh.
enable_language(OBJC)
include(fuentes.cmake)
option(KV_INTERFAZ "Las pruebas de interfaz (pruebas/interfaz), con Xcode" OFF)
option(KV_GUION "Prueba sin interacción, con guion y capturas (pruebas/guion.m); nunca en lo que se distribuye" OFF)
set(KV_EQUIPO "" CACHE STRING "Equipo de desarrollo de Apple con el que firma Xcode")
set(G "${CMAKE_CURRENT_BINARY_DIR}/generado")
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CATALYST FALSE)
    set(KV_PAQUETE com.kriptastudios.kriptaview CACHE STRING "Identificador de la aplicación")
    set(KV_PLATAFORMA "	<key>LSRequiresIPhoneOS</key><true/>
	<key>MinimumOSVersion</key><string>${CMAKE_OSX_DEPLOYMENT_TARGET}</string>
	<key>UIRequiredDeviceCapabilities</key><array><string>arm64</string></array>")
else()
    set(CATALYST TRUE)
    set(KV_PAQUETE com.kriptastudios.kriptaview.pruebasios CACHE STRING "Identificador de la aplicación") # no es la de macOS
    set(KV_PLATAFORMA "	<key>LSMinimumSystemVersion</key><string>13.0</string>
	<key>UIDeviceFamily</key><array><integer>2</integer></array>")
endif()

# ---------- lo que se genera ----------
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(RES "${PROJECT_SOURCE_DIR}/android/res")
file(GLOB DIBUJOS CONFIGURE_DEPENDS "${RES}/drawable/*.xml")
add_custom_command(OUTPUT "${G}/iconos.inc"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/herramientas/generar_iconos.py" "${RES}/drawable" "${G}/iconos.inc"
    DEPENDS herramientas/generar_iconos.py ${DIBUJOS} COMMENT "Iconos" VERBATIM)
set(TEXTOS "${G}/en.lproj/Localizable.strings" "${G}/es.lproj/Localizable.strings")
add_custom_command(OUTPUT ${TEXTOS}
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/herramientas/generar_textos.py" "${RES}" "${CMAKE_CURRENT_SOURCE_DIR}/recursos/textos.txt" "${G}"
    DEPENDS herramientas/generar_textos.py recursos/textos.txt "${RES}/values/textos.xml" "${RES}/values-es/textos.xml" COMMENT "Textos" VERBATIM)

# Letras y avisos se copian al configurar
kv_fuentes_ios("${G}/fuentes")
file(GLOB LETRAS "${G}/fuentes/*.ttf")
file(GLOB LICENCIAS CONFIGURE_DEPENDS "${KV_MOTOR_DIR}/LICENSES/*")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/NOTICE"
    "${PROJECT_SOURCE_DIR}/nucleo/herramientas/avisos.sh" "${KV_MOTOR_DIR}/NOTICE" "${KV_MOTOR_DIR}/COPYING.libdeflate" ${LICENCIAS})
file(REMOVE_RECURSE "${G}/avisos")
execute_process(COMMAND bash "${PROJECT_SOURCE_DIR}/nucleo/herramientas/avisos.sh" "${PROJECT_SOURCE_DIR}" "${KV_MOTOR_DIR}" "${G}/avisos" RESULT_VARIABLE mal)
if(mal)
    message(FATAL_ERROR "Faltan la licencia o los avisos de terceros")
endif()
file(GLOB AVISOS "${G}/avisos/*.txt")

# El icono: Xcode lo saca del catálogo; sin él, ya cortado a cada medida
set(CATALOGO "${CMAKE_CURRENT_SOURCE_DIR}/recursos/Imagenes.xcassets")
set(ICONOS)
if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
    foreach(x "29x29@2x|58" "29x29@3x|87" "40x40@2x|80" "40x40@3x|120" "60x60@2x|120" "60x60@3x|180" "76x76@2x~ipad|152" "83.5x83.5@2x~ipad|167")
        string(REPLACE "|" ";" x "${x}")
        list(GET x 0 n)
        list(GET x 1 t)
        add_custom_command(OUTPUT "${G}/Icono${n}.png"
            COMMAND sips -z ${t} ${t} "${CATALOGO}/AppIcon.appiconset/icono.png" --out "${G}/Icono${n}.png" > /dev/null
            DEPENDS "${CATALOGO}/AppIcon.appiconset/icono.png" VERBATIM)
        list(APPEND ICONOS "${G}/Icono${n}.png")
    endforeach()
endif()

# ---------- la aplicación ----------
set(LOGICA fuente/KVDatos.m fuente/KVFirmas.m fuente/KVDoc.m fuente/KVFichero.m fuente/KVSesion.m fuente/KVFisica.c)
set(ENCUADRE "${PROJECT_SOURCE_DIR}/android/jni/encuadre.c") # el mismo que en Android: dónde cae cada página y cómo se mueve
set(SUELTOS recursos/PrivacyInfo.xcprivacy ${ICONOS})
if(CMAKE_GENERATOR STREQUAL "Xcode")
    list(APPEND SUELTOS "${CATALOGO}")
endif()
add_executable(KriptaViewApp MACOSX_BUNDLE
    fuente/KVEscena.m
    fuente/KVInicio.m
    fuente/KVLector.m
    fuente/KVAnotador.m
    fuente/KVPaneles.m
    fuente/KVImprimir.m
    fuente/KVPagina.m
    fuente/KVAccesible.m
    fuente/KVDibujo.m
    fuente/KVComun.m
    "${PROJECT_SOURCE_DIR}/mac/fuente/KVLetras.c" # las letras de Asia, como en macOS
    $<$<BOOL:${KV_GUION}>:pruebas/guion.m>
    ${LOGICA} "${ENCUADRE}" "${G}/iconos.inc" ${TEXTOS} ${LETRAS} ${AVISOS} ${SUELTOS})
set_source_files_properties(${SUELTOS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
set_source_files_properties(${LETRAS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/fuentes)
set_source_files_properties(${AVISOS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/avisos)
foreach(i en es)
    set(DONDE Resources/${i}.lproj)
    if(CMAKE_GENERATOR STREQUAL "Xcode") # ya añade él la carpeta del idioma
        set(DONDE Resources)
    endif()
    set_source_files_properties("${G}/${i}.lproj/Localizable.strings" PROPERTIES MACOSX_PACKAGE_LOCATION ${DONDE})
endforeach()

# En iOS la firma de los delegados y los bloques viene dada, y a menudo sobra algún parámetro
set(OPCIONES $<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc> ${KV_AVISOS} -Wno-unused-parameter $<$<COMPILE_LANGUAGE:OBJC>:-Wundeclared-selector>)
set(MARCOS "-framework UIKit" "-framework Foundation" "-framework QuartzCore" "-framework IOSurface" "-framework CoreGraphics" "-framework CoreText"
    "-framework ImageIO" "-framework Security" "-framework UniformTypeIdentifiers" "-framework SafariServices")
set(APOYO)
if(CATALYST) # las cabeceras y las bibliotecas de iOS que lleva el SDK de macOS
    execute_process(COMMAND xcrun --sdk macosx --show-sdk-path OUTPUT_VARIABLE SDK OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(APOYO "SHELL:-isystem ${SDK}/System/iOSSupport/usr/include" "SHELL:-iframework ${SDK}/System/iOSSupport/System/Library/Frameworks")
    set(APOYO_ENLACE "SHELL:-iframework ${SDK}/System/iOSSupport/System/Library/Frameworks" "-L${SDK}/System/iOSSupport/usr/lib")
endif()

set_target_properties(KriptaViewApp PROPERTIES
    OUTPUT_NAME KriptaView
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/recursos/Info.plist.in"
    C_STANDARD 11
    OBJC_STANDARD 11
    OBJC_VISIBILITY_PRESET hidden
    C_VISIBILITY_PRESET hidden
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${KV_PAQUETE}"
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${KV_EQUIPO}"
    XCODE_ATTRIBUTE_ENABLE_BITCODE NO
    XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES # con Xcode, -fobjc-arc no llega como opción suelta
    XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
    XCODE_ATTRIBUTE_DEPLOYMENT_POSTPROCESSING YES # los símbolos, en el .dSYM y no en la aplicación
    XCODE_ATTRIBUTE_STRIP_INSTALLED_PRODUCT YES
    XCODE_GENERATE_SCHEME TRUE
)
target_include_directories(KriptaViewApp PRIVATE fuente "${G}" "${PROJECT_SOURCE_DIR}/android/jni" "${PROJECT_SOURCE_DIR}/mac/fuente")
target_compile_definitions(KriptaViewApp PRIVATE NS_BLOCK_ASSERTIONS _DARWIN_C_SOURCE $<$<BOOL:${KV_GUION}>:KV_GUION>)
target_compile_options(KriptaViewApp PRIVATE ${OPCIONES} ${APOYO} $<$<NOT:$<CONFIG:Debug>>:-Os>)
target_link_libraries(KriptaViewApp PRIVATE kriptaview ${MARCOS})
target_link_options(KriptaViewApp PRIVATE ${APOYO_ENLACE} -Wl,-dead_strip $<$<AND:$<BOOL:${CATALYST}>,$<NOT:$<CONFIG:Debug>>>:-Wl,-x>)
if(CATALYST)
    add_custom_command(TARGET KriptaViewApp POST_BUILD
        COMMAND codesign --force -s - "$<TARGET_BUNDLE_DIR:KriptaViewApp>" COMMENT "Firma ad hoc" VERBATIM)
endif()

# ---------- pruebas ----------
# De interfaz, con la aplicación en marcha en el simulador; solo desde Xcode, que las deja en el esquema de la aplicación
file(GLOB INTERFAZ CONFIGURE_DEPENDS pruebas/interfaz/*.m)
if(KV_INTERFAZ AND CMAKE_GENERATOR STREQUAL "Xcode" AND INTERFAZ)
    add_library(KriptaViewPruebas MODULE ${INTERFAZ})
    set_target_properties(KriptaViewPruebas PROPERTIES
        BUNDLE TRUE
        XCTEST TRUE
        XCTEST_TESTEE KriptaViewApp
        XCODE_PRODUCT_TYPE com.apple.product-type.bundle.ui-testing
        XCODE_ATTRIBUTE_TEST_TARGET_NAME KriptaViewApp
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${KV_PAQUETE}.pruebas"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_GENERATE_INFOPLIST_FILE YES
        XCODE_ATTRIBUTE_CLANG_ENABLE_MODULES YES
        XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES
        XCODE_ATTRIBUTE_ENABLE_TESTING_SEARCH_PATHS YES
    )
    target_compile_options(KriptaViewPruebas PRIVATE -fobjc-arc ${KV_AVISOS} -Wno-unused-parameter)
    target_link_libraries(KriptaViewPruebas PRIVATE "-framework Foundation" "-framework XCTest")
    add_dependencies(KriptaViewPruebas KriptaViewApp)
endif()
if(KV_PRUEBAS)
    # Lo que dibuja el motor, página a página: herramientas/huellas.c
    add_executable(kv_ios_huellas herramientas/huellas.c)
    target_include_directories(kv_ios_huellas PRIVATE "${PROJECT_SOURCE_DIR}/nucleo/src")
    target_include_directories(kv_ios_huellas SYSTEM PRIVATE "${KV_MOTOR_DIR}/src" "${KV_MOTOR_DIR}/third_party")
    target_compile_definitions(kv_ios_huellas PRIVATE _DARWIN_C_SOURCE)
    target_compile_options(kv_ios_huellas PRIVATE ${KV_AVISOS})
    target_link_libraries(kv_ios_huellas PRIVATE kriptaview)
    add_executable(kv_ios_logica pruebas/logica.m "${PROJECT_SOURCE_DIR}/mac/fuente/KVLetras.c" ${LOGICA})
    target_include_directories(kv_ios_logica PRIVATE fuente "${PROJECT_SOURCE_DIR}/nucleo/tests" "${PROJECT_SOURCE_DIR}/mac/fuente")
    target_compile_definitions(kv_ios_logica PRIVATE _DARWIN_C_SOURCE)
    target_compile_options(kv_ios_logica PRIVATE ${OPCIONES} ${APOYO})
    target_link_libraries(kv_ios_logica PRIVATE kriptaview "-framework Foundation" "-framework CoreGraphics" "-framework CoreText" "-framework IOSurface" "-framework ImageIO" "-framework Security")
    target_link_options(kv_ios_logica PRIVATE ${APOYO_ENLACE})
endif()
