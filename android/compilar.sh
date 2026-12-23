#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# Compila la aplicación de Android sin Gradle.
#   android/compilar.sh            APK en android/build/KriptaView.apk
#   android/compilar.sh pruebas    pruebas en la JVM de este equipo (puente JNI incluido)
# Variables: ANDROID_HOME, JAVA_HOME, KV_MOTOR_DIR (por omisión, el submódulo motor/), KV_SALIDA (copia del APK),
# KV_ALMACEN y KV_ALMACEN_CLAVE (almacén de claves para firmar; por omisión, uno de depuración propio de este equipo).
set -euo pipefail

AQUI=$(cd "$(dirname "$0")" && pwd)
RAIZ=$(dirname "$AQUI")
MOTOR=${KV_MOTOR_DIR:-$RAIZ/motor}
C=$AQUI/build
PAQUETE=com.kriptastudios.kriptaview
MIN=29
VERSION=$(sed -n 's/^#define KV_VERSION "\(.*\)"/\1/p' "$RAIZ/nucleo/include/kv.h")
IFS=. read -r v1 v2 v3 <<<"${VERSION%%-*}"
CODIGO=$((v1 * 10000 + v2 * 100 + v3))

falta() { echo "compilar.sh: $*" >&2; exit 1; }
[ -n "${JAVA_HOME:-}" ] || falta "define JAVA_HOME (JDK 17 o posterior)"
JBIN=$JAVA_HOME/bin
mkdir -p "$C"

fuentes_puras() { # las que no usan Android: las mismas que se prueban en la JVM
    grep -L -r --include='*.java' -E '^import (static )?android\.' "$AQUI/java"
}

if [ "${1:-}" = pruebas ]; then
    P=$C/pruebas
    rm -rf "$P/clases"; mkdir -p "$P/clases"
    cmake -G Ninja -S "$AQUI" -B "$P/jni" -DKV_MOTOR_DIR="$MOTOR" -DKV_JDK="$JAVA_HOME" >"$P/cmake.log" || { cat "$P/cmake.log"; exit 1; }
    ninja -C "$P/jni" kriptaview_jni >"$P/ninja.log" || { cat "$P/ninja.log"; exit 1; }
    # shellcheck disable=SC2046
    "$JBIN/javac" -Xlint:all,-options,-serial --release 8 -encoding UTF-8 -d "$P/clases" $(fuentes_puras) "$AQUI"/pruebas/*.java
    exec "$JBIN/java" --add-opens java.base/java.io=ALL-UNNAMED -Xcheck:jni -Djava.library.path="$P/jni" -cp "$P/clases" $PAQUETE.Pruebas "$RAIZ"
fi

[ -n "${ANDROID_HOME:-}" ] || falta "define ANDROID_HOME"
ultima() { find "$1" -mindepth 1 -maxdepth 1 -type d | sed 's#.*/##' | grep -E "$2" | sort -V | tail -1; }
HERR=$ANDROID_HOME/build-tools/$(ultima "$ANDROID_HOME/build-tools" '^[0-9.]+$')
PLAT=$(ultima "$ANDROID_HOME/platforms" '^android-[0-9.]+$')
NDK=${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/$(ultima "$ANDROID_HOME/ndk" '^[0-9.]+$')}
JAR=$ANDROID_HOME/platforms/$PLAT/android.jar
OBJETIVO=${PLAT#android-}; OBJETIVO=${OBJETIVO%%.*}
[ -f "$JAR" ] || falta "no encuentro android.jar en $PLAT"

nativo() {
    cmake -G Ninja -S "$AQUI" -B "$C/jni" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$MIN \
        -DKV_MOTOR_DIR="$MOTOR" >"$C/cmake.log" || { cat "$C/cmake.log"; return 1; }
    ninja -C "$C/jni" kriptaview_jni >"$C/ninja.log" || { cat "$C/ninja.log"; return 1; }
    mkdir -p "$C/apk/lib/arm64-v8a"
    "$(echo "$NDK"/toolchains/llvm/prebuilt/*/bin/llvm-strip)" --strip-all \
        -o "$C/apk/lib/arm64-v8a/libkriptaview_jni.so" "$C/jni/libkriptaview_jni.so"
}

# La licencia y los avisos de lo que lleva dentro: acompañan al binario y se leen en «Acerca de».
avisos() {
    local a=$C/assets/avisos f n=4
    rm -rf "$C/assets"; mkdir -p "$a"
    cp "$RAIZ/NOTICE" "$a/1_KriptaView_NOTICE.txt" && cp "$RAIZ/LICENSE" "$a/2_LICENSE.txt" &&
        cp "$MOTOR/NOTICE" "$a/3_KriptaPDF_NOTICE.txt" && cp "$MOTOR/COPYING.libdeflate" "$a/4_libdeflate.txt" || return 1
    for f in "$MOTOR"/LICENSES/*; do n=$((n + 1)); cp "$f" "$a/${n}_$(basename "$f" .txt).txt" || return 1; done
    # el NOTICE del motor remite a la cabecera de esta tabla
    sed -n '2,/\*\//{s#^/\{0,1\} \{0,1\}\*\{1,\}/\{0,1\} \{0,1\}##;s# *\*/$##;p;}' "$MOTOR/src/kripta_fnt_datos.h" >"$a/$((n + 1))_Adobe_Glyph_List.txt"
    grep -q "Redistributions in binary form" "$a/$((n + 1))_Adobe_Glyph_List.txt"
}

java_dex() {
    "$HERR/aapt2" compile --dir "$AQUI/res" -o "$C/res.zip"
    "$HERR/aapt2" link -o "$C/base.apk" -I "$JAR" -A "$C/assets" --manifest "$AQUI/AndroidManifest.xml" --java "$C/gen" \
        --min-sdk-version $MIN --target-sdk-version "$OBJETIVO" --version-code $CODIGO --version-name "$VERSION" \
        --proguard "$C/aapt.pro" --no-version-vectors "$C/res.zip"
    # shellcheck disable=SC2046
    "$JBIN/javac" -Xlint:all,-options,-serial,-deprecation -Werror -source 8 -target 8 -encoding UTF-8 \
        -bootclasspath "$JAR:$HERR/core-lambda-stubs.jar" -d "$C/clases" $(find "$AQUI/java" "$C/gen" -name '*.java')
    (cd "$C/clases" && "$JBIN/jar" cf "$C/clases.jar" .)
    "$JBIN/java" -cp "$HERR/lib/d8.jar" com.android.tools.r8.R8 --release --min-api $MIN --lib "$JAR" \
        --pg-conf "$AQUI/reglas.pro" --pg-conf "$C/aapt.pro" --pg-map-output "$C/mapa.txt" --output "$C/apk" "$C/clases.jar"
}

rm -rf "$C/clases" "$C/gen" "$C/apk"; mkdir -p "$C/clases" "$C/gen" "$C/apk"
avisos || falta "faltan la licencia o los avisos de terceros"
nativo & n=$!
java_dex & j=$!
wait $n || falta "ha fallado la parte nativa"
wait $j || falta "ha fallado la parte Java"

cp "$C/base.apk" "$C/suelto.apk"
# la biblioteca, sin comprimir: el sistema la carga desde el propio APK
(cd "$C/apk" && zip -q -X "$C/suelto.apk" classes*.dex && zip -q -X -0 "$C/suelto.apk" lib/arm64-v8a/*.so)
"$HERR/zipalign" -f -P 16 4 "$C/suelto.apk" "$C/alineado.apk"

ALMACEN=${KV_ALMACEN:-$HOME/.android/kriptaview-depuracion.keystore}
export KV_ALMACEN_CLAVE=${KV_ALMACEN_CLAVE:-android}
if [ ! -f "$ALMACEN" ]; then
    mkdir -p "$(dirname "$ALMACEN")"
    "$JBIN/keytool" -genkeypair -keystore "$ALMACEN" -storepass:env KV_ALMACEN_CLAVE -alias kriptaview -keyalg EC \
        -groupname secp256r1 -validity 10000 -dname "CN=KriptaView (depuracion)" 2>/dev/null
fi
"$HERR/apksigner" sign --ks "$ALMACEN" --ks-pass env:KV_ALMACEN_CLAVE --min-sdk-version $MIN \
    --v1-signing-enabled false --v4-signing-enabled false --out "$C/KriptaView.apk" "$C/alineado.apk"
rm -f "$C/suelto.apk" "$C/alineado.apk"

"$HERR/apksigner" verify --min-sdk-version $MIN "$C/KriptaView.apk"
"$HERR/zipalign" -c -P 16 4 "$C/KriptaView.apk"
if [ -n "${KV_SALIDA:-}" ]; then cp "$C/KriptaView.apk" "$KV_SALIDA"; fi
echo "$C/KriptaView.apk: $(($(wc -c <"$C/KriptaView.apk") / 1024)) KiB, $PLAT, versión $VERSION ($CODIGO)"
