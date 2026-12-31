#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# Compila KriptaView para iPhone y iPad.
#   ios/compilar.sh catalyst      la misma aplicación para este Mac, solo para probarla: no necesita Xcode
#   ios/compilar.sh abrir [PDF]   la abre, con una carpeta de usuario aparte
#   ios/compilar.sh pruebas       las del núcleo y las de la lógica, con el destino de iOS en el Mac
#   ios/compilar.sh saneadores    lo mismo con AddressSanitizer y UBSan, y además ficheros dañados
#   ios/compilar.sh huellas       lo que dibuja el motor en macOS, para comparar (pruebas/huellas.txt)
#   ios/compilar.sh simulador     KriptaView.app para el simulador, con sus pruebas de interfaz (necesita Xcode)
#   ios/compilar.sh dispositivo   KriptaView.app y el .ipa para iPhone y iPad, sin firmar (necesita Xcode)
#   ios/compilar.sh pruebas-sim   las del núcleo y la lógica, para el simulador (necesita Xcode): las pasa pruebas/simulador.sh
#   ios/compilar.sh xcode         el proyecto de Xcode, para firmar, instalar y archivar (necesita Xcode)
# Variables: KV_MOTOR_DIR (por omisión, el submódulo motor/), KV_BUILD (por omisión, ios/build), KV_TRABAJOS (tareas a la
# vez), KV_EQUIPO y KV_PAQUETE (equipo de desarrollo de Apple e identificador de la aplicación, para `xcode`), KV_GUION=ON
# (para `catalyst` y `simulador`: con el guion de pruebas/guion.m).
set -euo pipefail
AQUI=$(cd "$(dirname "$0")" && pwd)
RAIZ=$(dirname "$AQUI")
MOTOR=${KV_MOTOR_DIR:-$RAIZ/motor}
B=${KV_BUILD:-$AQUI/build}
J=${KV_TRABAJOS:-$(sysctl -n hw.ncpu)}
MINIMO=16.0

falta() { echo "compilar.sh: $*" >&2; exit 1; }
command -v cmake >/dev/null || falta "hace falta cmake"
command -v ninja >/dev/null || falta "hace falta ninja"
[ -f "$MOTOR/CMakeLists.txt" ] || falta "falta el motor: git submodule update --init"

configura() { # carpeta, opciones...
    local d=$1
    shift
    mkdir -p "$d"
    cmake -S "$RAIZ" -B "$d" -DKV_MOTOR_DIR="$MOTOR" "$@" >"$d/cmake.log" 2>&1 || { cat "$d/cmake.log" >&2; exit 1; }
}
compila() { # carpeta, objetivos...
    local d=$1
    shift
    ninja -C "$d" -j "$J" -k 0 "$@" >"$d/ninja.log" 2>&1 || { grep -vE '^\[|^/usr/bin' "$d/ninja.log" >&2 || true; exit 1; }
}
CATALYST=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET= "-DCMAKE_C_COMPILER_TARGET=arm64-apple-ios$MINIMO-macabi" "-DCMAKE_OBJC_COMPILER_TARGET=arm64-apple-ios$MINIMO-macabi")

con_xcode() {
    xcrun --sdk "$1" --show-sdk-path >/dev/null 2>&1 || falta "no está el SDK $1: hace falta Xcode (y «sudo xcode-select -s /Applications/Xcode.app»)"
}
# iOS no deja generar código en marcha: el motor tiene que llevar el cambio que lo evita
motor_para_ios() {
    grep -q 'TARGET_OS_IPHONE\|__ENVIRONMENT_IPHONE_OS' "$MOTOR/src/funciones/bp_ps.c" || falta "este motor genera código en marcha y en un iPhone se cerraría: hace falta la rama ios/sin-codigo-en-marcha"
}
para_ios() { # sdk, plataforma, opciones de cmake...
    local sdk=$1 plataforma=$2 d=$B/$1
    shift 2
    con_xcode "$sdk"
    motor_para_ios
    configura "$d" -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMO \
        -DKV_PRUEBAS=OFF -DKV_ESTRICTO="${KV_ESTRICTO:-ON}" "$@"
    xcodebuild -project "$d/KriptaView.xcodeproj" -scheme KriptaViewApp -configuration Release -destination "generic/platform=$plataforma" \
        -derivedDataPath "$d/derivados" -jobs "$J" -IDEBuildingContinueBuildingAfterErrors=YES "${XCODE[@]}" >"$d/xcodebuild.log" 2>&1 || { grep -E 'error:|warning:|FAILED|ld: ' "$d/xcodebuild.log" | sort -u | head -60 >&2; tail -5 "$d/xcodebuild.log" >&2; exit 1; }
}
aplicacion() { # carpeta
    local a
    a=$(find "$B/$1" -name KriptaView.app -path '*/ios/Release*' | head -1)
    [ -s "$a/es.lproj/Localizable.strings" ] && [ -s "$a/en.lproj/Localizable.strings" ] || falta "la aplicación ha salido sin sus textos"
    echo "$a"
}

logica() { # carpeta: las de la lógica, con un volumen pequeño para el disco lleno
    local v
    v=$(mktemp -d)
    hdiutil create -quiet -size 3m -fs HFS+ -volname kvlogica "$v/v.dmg"
    mkdir "$v/vol"
    hdiutil attach -quiet -nobrowse -mountpoint "$v/vol" "$v/v.dmg"
    local r=0
    "$1/ios/kv_ios_logica" "$RAIZ/nucleo/tests/datos/aes_128.pdf" "$v/vol" || r=$?
    hdiutil detach -quiet "$v/vol"
    rm -f "$v/v.dmg"
    rmdir "$v/vol" "$v"
    return $r
}

case ${1:-} in
catalyst | abrir)
    configura "$B/catalyst" "${CATALYST[@]}" -DKV_PRUEBAS=OFF -DKV_GUION="${KV_GUION:-OFF}"
    compila "$B/catalyst" KriptaViewApp
    APP=$B/catalyst/ios/KriptaView.app
    echo "$APP"
    if [ "$1" = abrir ]; then
        mkdir -p "$B/casa/Documents"
        [ -z "${2:-}" ] || cp "$2" "$B/casa/Documents/"
        CFFIXED_USER_HOME=$B/casa exec "$APP/Contents/MacOS/KriptaView"
    fi
    ;;
pruebas)
    configura "$B/pruebas" "${CATALYST[@]}" -DKV_PRUEBAS=ON
    compila "$B/pruebas" all
    r=0
    ctest --test-dir "$B/pruebas" -j "$J" --output-on-failure || r=1
    logica "$B/pruebas" || r=1
    exit $r
    ;;
saneadores)
    configura "$B/saneadores" "${CATALYST[@]}" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKV_PRUEBAS=ON \
        "-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=undefined" "-DCMAKE_OBJC_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=undefined"
    compila "$B/saneadores" all
    r=0
    ctest --test-dir "$B/saneadores" -j "$J" --output-on-failure || r=1
    logica "$B/saneadores" || r=1
    exit $r
    ;;
huellas)
    configura "$B/mac" -G Ninja -DCMAKE_BUILD_TYPE=Release -DKV_PRUEBAS=OFF -DKV_APLICACION=OFF
    compila "$B/mac" kriptaview
    clang -O2 -std=gnu11 -D_DARWIN_C_SOURCE -I"$RAIZ/nucleo/include" -I"$RAIZ/nucleo/src" -I"$MOTOR/include" -I"$MOTOR/src" -I"$MOTOR/third_party" \
        "$AQUI/herramientas/huellas.c" "$B/mac/nucleo/libkriptaview.a" $(find "$B/mac/motor" -name 'lib*.a') -lz -framework CoreFoundation -framework Security -o "$B/mac/huellas"
    python3 "$AQUI/herramientas/generar_muestras.py" "$B/muestras"
    cmake -DDE="$RAIZ" -DA="$B/mac/fuentes" -P "$AQUI/herramientas/fuentes.cmake"
    "$B/mac/huellas" "$B/mac/fuentes" "$B"/muestras/*.pdf "$RAIZ"/docs/muestras/*.pdf "$RAIZ"/nucleo/tests/datos/firmas/{sello,dos}.pdf
    ;;
simulador)
    XCODE=(build-for-testing CODE_SIGN_IDENTITY=- CODE_SIGNING_REQUIRED=NO)
    para_ios iphonesimulator 'iOS Simulator' -DKV_INTERFAZ=ON -DKV_GUION="${KV_GUION:-OFF}"
    aplicacion iphonesimulator
    ;;
pruebas-sim)
    con_xcode iphonesimulator
    configura "$B/pruebas-sim" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMO -DCMAKE_MACOSX_BUNDLE=OFF -DKV_ESTRICTO="${KV_ESTRICTO:-ON}" -DKV_PRUEBAS=ON "-DCMAKE_CROSSCOMPILING_EMULATOR=$AQUI/pruebas/en_simulador.sh"
    compila "$B/pruebas-sim" nucleo/tests/all kv_ios_logica kv_ios_huellas
    ;;
dispositivo)
    XCODE=(build CODE_SIGNING_ALLOWED=NO)
    para_ios iphoneos iOS -DCMAKE_C_FLAGS=-g -DCMAKE_OBJC_FLAGS=-g
    APP=$(aplicacion iphoneos)
    rm -rf "$B/iphoneos/ipa"
    mkdir -p "$B/iphoneos/ipa/Payload"
    ditto "$APP" "$B/iphoneos/ipa/Payload/KriptaView.app"
    (cd "$B/iphoneos/ipa" && zip -qry -9 KriptaView-sin-firmar.ipa Payload)
    echo "$APP"
    echo "$B/iphoneos/ipa/KriptaView-sin-firmar.ipa"
    ;;
xcode)
    con_xcode iphoneos
    motor_para_ios
    configura "$B/xcode" -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMO -DKV_PRUEBAS=OFF \
        -DKV_EQUIPO="${KV_EQUIPO:-}" ${KV_PAQUETE:+-DKV_PAQUETE="$KV_PAQUETE"}
    echo "$B/xcode/KriptaView.xcodeproj"
    ;;
*) sed -n '3,17p' "$0" | cut -c3-; exit 2 ;;
esac
