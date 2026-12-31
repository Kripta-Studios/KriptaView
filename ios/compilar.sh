#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# Compila KriptaView para iPhone y iPad.
#   ios/compilar.sh catalyst      la misma aplicación para este Mac, solo para probarla: no necesita Xcode
#   ios/compilar.sh abrir [PDF]   la abre, con una carpeta de usuario aparte
#   ios/compilar.sh pruebas       las del núcleo y las de la lógica, con el destino de iOS en el Mac
#   ios/compilar.sh saneadores    lo mismo con AddressSanitizer y UBSan, y además ficheros dañados
#   ios/compilar.sh simulador     KriptaView.app para el simulador (necesita Xcode)
#   ios/compilar.sh dispositivo   KriptaView.app para iPhone y iPad, sin firmar (necesita Xcode)
#   ios/compilar.sh xcode         el proyecto de Xcode, para firmar, instalar y archivar (necesita Xcode)
# Variables: KV_MOTOR_DIR (por omisión, el submódulo motor/), KV_BUILD (por omisión, ios/build), KV_TRABAJOS (tareas a la
# vez), KV_EQUIPO y KV_PAQUETE (equipo de desarrollo de Apple e identificador de la aplicación, para `xcode`).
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
    ninja -C "$d" -j "$J" "$@" >"$d/ninja.log" 2>&1 || { grep -vE '^\[|^/usr/bin' "$d/ninja.log" >&2 || true; exit 1; }
}
CATALYST=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET= "-DCMAKE_C_COMPILER_TARGET=arm64-apple-ios$MINIMO-macabi" "-DCMAKE_OBJC_COMPILER_TARGET=arm64-apple-ios$MINIMO-macabi")

con_xcode() {
    xcrun --sdk "$1" --show-sdk-path >/dev/null 2>&1 || falta "no está el SDK $1: hace falta Xcode (y «sudo xcode-select -s /Applications/Xcode.app»)"
}
# iOS no deja generar código en marcha: el motor tiene que llevar el cambio que lo evita
motor_para_ios() {
    grep -q 'TARGET_OS_IPHONE\|__ENVIRONMENT_IPHONE_OS' "$MOTOR/src/funciones/bp_ps.c" || falta "este motor genera código en marcha y en un iPhone se cerraría: hace falta la rama ios/sin-codigo-en-marcha"
}
para_ios() { # sdk
    con_xcode "$1"
    motor_para_ios
    configura "$B/$1" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$1" -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMO -DKV_PRUEBAS=OFF
    compila "$B/$1" KriptaViewApp
    echo "$B/$1/ios/KriptaView.app"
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
    configura "$B/catalyst" "${CATALYST[@]}" -DKV_PRUEBAS=OFF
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
simulador) para_ios iphonesimulator ;;
dispositivo) para_ios iphoneos ;;
xcode)
    con_xcode iphoneos
    motor_para_ios
    configura "$B/xcode" -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$MINIMO -DKV_PRUEBAS=OFF \
        -DKV_EQUIPO="${KV_EQUIPO:-}" ${KV_PAQUETE:+-DKV_PAQUETE="$KV_PAQUETE"}
    echo "$B/xcode/KriptaView.xcodeproj"
    ;;
*) sed -n '3,14p' "$0" | cut -c3-; exit 2 ;;
esac
