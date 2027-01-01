#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# Las pruebas en el simulador, con Xcode.
#   simulador.sh iphone|ipad SALIDA nucleo|guion|interfaz...
# Antes: ios/compilar.sh pruebas-sim (para `nucleo`) y KV_GUION=ON ios/compilar.sh simulador (para lo demás).
# En SALIDA deja registros, capturas y RESUMEN.txt. Variables: KV_IPHONE y KV_IPAD (nombre del aparato), KV_BUILD, KV_TOPE (segundos
# para las pruebas de interfaz), KV_PARTE (solo las de interfaz de esa parte de partes.txt), KV_SOLO (solo esas pruebas de interfaz y
# nada más: "KVArchivos KVPantallas/testInicio").
set -uo pipefail
AQUI=$(cd "$(dirname "$0")" && pwd)
RAIZ=$(cd "$AQUI/../.." && pwd)
B=${KV_BUILD:-$RAIZ/ios/build}
CUAL=${1:?iphone o ipad}
mkdir -p "${2:?carpeta de salida}"
S=$(cd "$2" && pwd)
shift 2
case $CUAL in
iphone) NOMBRE=${KV_IPHONE:-iPhone 17} ;;
ipad) NOMBRE=${KV_IPAD:-iPad Pro 11-inch (M5)} ;;
*) echo "simulador.sh: iphone o ipad" >&2; exit 2 ;;
esac
R=0
PAQUETE=com.kriptastudios.kriptaview
decir() { echo "$(date +%T) $CUAL: $*" | tee -a "$S/RESUMEN.txt"; }
mal() { decir "FALLO: $*"; R=1; }
# macOS no trae timeout. Primero INT, para que xcodebuild cierre su informe con las capturas; KILL si a los tres minutos sigue
con_tope() { perl -e '$t = shift; $p = fork; if (!$p) { setpgrp; exec @ARGV or exit 127 } $SIG{ALRM} = sub { kill "INT", -$p; for (1 .. 180) { exit 124 if waitpid($p, 1) == $p; sleep 1 } kill "KILL", -$p; waitpid $p, 0; exit 124 }; alarm $t; waitpid $p, 0; exit($? & 127 ? 128 + ($? & 127) : $? >> 8)' "$@"; }

U=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
v = [(k, d["udid"]) for k, x in json.load(sys.stdin)["devices"].items() if "iOS" in k for d in x if d["name"] == sys.argv[1]]
v.sort(key=lambda x: [int(n) for n in x[0].rsplit("iOS-", 1)[1].split("-")])
print(" ".join(reversed(v[-1])) if v else "")' "$NOMBRE")
[ -n "$U" ] || { mal "no hay simulador «$NOMBRE»"; xcrun simctl list devices available >>"$S/RESUMEN.txt"; exit 1; }
decir "$NOMBRE, $U"
U=${U%% *}
export KV_SIMULADOR=$U
xcrun simctl boot "$U" 2>/dev/null
con_tope 420 xcrun simctl bootstatus "$U" -b >"$S/arranque.txt" 2>&1 || mal "el simulador no arranca"
xcrun simctl status_bar "$U" override --time 9:41 --batteryState charged --batteryLevel 100 --wifiBars 3 >/dev/null 2>&1
decir "simulador en marcha"

nucleo() {
    local p=$B/pruebas-sim v
    (ctest --test-dir "$p" -j 3 --timeout 400 --output-on-failure >"$S/nucleo.txt" 2>&1; echo $? >"$S/.ctest") &
    v=$(mktemp -d)
    hdiutil create -quiet -size 3m -fs HFS+ -volname kvlogica "$v/v.dmg" && mkdir "$v/vol" && hdiutil attach -quiet -nobrowse -mountpoint "$v/vol" "$v/v.dmg"
    SIMCTL_CHILD_KV_ASIA=$S/asia.png con_tope 400 "$AQUI/en_simulador.sh" "$p/ios/kv_ios_logica" "$RAIZ/nucleo/tests/datos/aes_128.pdf" "$v/vol" >"$S/logica.txt" 2>&1 || mal "lógica"
    hdiutil detach -quiet "$v/vol" && rm -f "$v/v.dmg"
    grep '^asia' "$S/logica.txt"
    decir "lógica: $(tail -1 "$S/logica.txt")"
    python3 "$RAIZ/ios/herramientas/generar_muestras.py" "$B/muestras"
    con_tope 240 "$AQUI/en_simulador.sh" "$p/ios/kv_ios_huellas" "$p/nucleo/tests/fuentes" "$B/muestras/funciones.pdf" "$B/muestras/letras.pdf" "$B/muestras/mezclas.pdf" \
        "$RAIZ"/docs/muestras/*.pdf "$RAIZ"/nucleo/tests/datos/firmas/{sello,dos}.pdf >"$S/huellas.txt" 2>"$S/huellas.err"
    if cut -d' ' -f1-4 "$S/huellas.txt" | diff "$AQUI/huellas.txt" - >"$S/huellas.diff"; then decir "huellas: las $(wc -l <"$AQUI/huellas.txt" | tr -d ' ') páginas, iguales que en macOS"
    else mal "huellas: $(grep -c '^>' "$S/huellas.diff") páginas distintas"; fi
    wait
    [ "$(cat "$S/.ctest")" = 0 ] || mal "núcleo"
    decir "núcleo: $(grep 'tests passed' "$S/nucleo.txt")"
    rm -f "$S/.ctest"
}

instalar() {
    APP=$(find "$B/iphonesimulator" -name KriptaView.app -path '*/ios/Release*' | head -1)
    [ -d "$APP" ] || { mal "falta la aplicación"; return 1; }
    xcrun simctl install "$U" "$APP" || { mal "no se instala"; return 1; }
}

guion() {
    local d
    instalar || return
    d=$(xcrun simctl get_app_container "$U" $PAQUETE data)/Documents
    mkdir -p "$d" "$S/capturas"
    [ -f "$B/muestras/funciones.pdf" ] || python3 "$RAIZ/ios/herramientas/generar_muestras.py" "$B/muestras"
    [ -f "$B/muestras/pesado.pdf" ] || python3 "$RAIZ/nucleo/herramientas/generar_pesado.py" "$B/muestras/pesado.pdf" 3
    cp "$B"/muestras/*.pdf "$RAIZ/docs/muestras/mareas.pdf" "$d/"
    sed "s#@SALIDA#$S/capturas#; s#@DOCUMENTOS#$d#" "$AQUI/arranque.guion" >"$S/arranque.guion"
    SIMCTL_CHILD_KV_GUION_FICHERO=$S/arranque.guion con_tope 180 xcrun simctl launch --console-pty --terminate-running-process "$U" $PAQUETE -AppleLanguages '(es)' >"$S/guion.txt" 2>&1
    grep -q '\] salir' "$S/guion.txt" || mal "el guion no acaba: $(grep '\] ' "$S/guion.txt" | tail -1)"
    ! grep -E 'EXCEPCIÓN|no hay botón|NO se ha podido' "$S/guion.txt" || mal "el guion dice que algo va mal"
    decir "guion: $(find "$S/capturas" -name '*.png' | wc -l | tr -d ' ') capturas"
    # lo mismo que hace el simulador en «Simulate Memory Warning», con la aplicación normal en marcha
    xcrun simctl launch --terminate-running-process "$U" $PAQUETE -AppleLanguages '(es)' >>"$S/guion.txt" 2>&1 || mal "no arranca sin guion"
    sleep 2
    xcrun simctl spawn "$U" notifyutil -p UISimulatedMemoryWarningNotification >>"$S/guion.txt" 2>&1
    sleep 1
    xcrun simctl io "$U" screenshot "$S/capturas/99-tras-aviso-del-sistema.png" >/dev/null 2>&1
    grep -q "$PAQUETE" <<<"$(xcrun simctl spawn "$U" launchctl list 2>/dev/null)" && decir "sigue en marcha tras el aviso de memoria" || mal "se ha cerrado con el aviso de memoria"
    xcrun simctl terminate "$U" $PAQUETE 2>/dev/null
}

# En un simulador recién creado, el sistema tarda minutos en apuntar por primera vez lo que hay en «En mi iPhone». Hasta que acaba, el
# selector enseña los ficheros, pero al elegir uno dice «El archivo no existe» (NSFileProviderError -1005), no avisa a la aplicación y se
# queda abierto. Se abre Archivos para que empiece, y se espera a que lo diga.
archivos_listo() {
    local t=$SECONDS
    xcrun simctl launch "$U" com.apple.DocumentsApp >/dev/null 2>&1
    while ! xcrun simctl spawn "$U" log show --last 40m --style compact --predicate 'process == "LocalStorageFileProvider" AND eventMessage CONTAINS "index one batch: done"' 2>/dev/null | grep -q 'LocalStorageFileProvider\['; do # «log» repite el filtro
        [ $((SECONDS - t)) -lt 600 ] || { mal "el sistema no acaba de preparar Archivos en $((SECONDS - t)) s"; return; }
        sleep 5
    done
    xcrun simctl terminate "$U" com.apple.DocumentsApp 2>/dev/null
    decir "Archivos preparado, $((SECONDS - t)) s"
}

interfaz() {
    instalar || return
    local docs
    docs=$(xcrun simctl get_app_container "$U" $PAQUETE data)/Documents
    mkdir -p "$docs"
    cp "$RAIZ/docs/muestras/mareas.pdf" "$docs/archivos.pdf" # lo busca KVArchivos.m, y no puede estar en recientes
    local x=$S/interfaz.xcresult p=$B/iphonesimulator
    [ -n "$(ls "$AQUI"/interfaz/*.m 2>/dev/null)" ] || { decir "interfaz: aún no hay pruebas"; return; }
    local solo=() t estas=${KV_SOLO:-} faltan=
    [ -n "$estas" ] || estas=$("$AQUI/partes.sh" ${KV_PARTE:+"$KV_PARTE"}) || { mal "el reparto de las pruebas"; return; }
    for t in $estas; do solo+=("-only-testing:KriptaViewPruebas/$t"); done
    case " ${estas//$'\n'/ } " in *" KVArchivos "* | *Archivos/testAbrir* | *Archivos/testGuardar*) archivos_listo ;; esac
    con_tope "${KV_TOPE:-1200}" xcodebuild -project "$p/KriptaView.xcodeproj" -scheme KriptaViewApp -configuration Release -destination "platform=iOS Simulator,id=$U" \
        -derivedDataPath "$p/derivados" -resultBundlePath "$x" -parallel-testing-enabled NO ${solo[@]+"${solo[@]}"} test-without-building >"$S/interfaz.txt" 2>&1 || mal "interfaz"
    decir "interfaz: $(grep -E 'Executed [0-9]+ test' "$S/interfaz.txt" | tail -1 | sed 's/^[[:space:]]*//')"
    decir "pruebas de interfaz: $(grep -cE "^Test Case .* passed" "$S/interfaz.txt") bien, $(grep -cE "^Test Case .* failed" "$S/interfaz.txt") mal"
    for t in $estas; do # también si se acaba el tiempo o xcodebuild no la encuentra
        case $t in */*) grep -q "^Test Case .*\[${t%/*} ${t#*/}\]' passed" "$S/interfaz.txt" || faltan+=" $t" ;; esac
    done
    [ -z "$faltan" ] || mal "no han pasado:$faltan"
    grep -E "^Test Case .*(passed|failed)|error: " "$S/interfaz.txt" >"$S/interfaz-casos.txt"
    xcrun simctl spawn "$U" log show --last 40m --style compact --predicate 'process == "KriptaView" AND (eventMessage BEGINSWITH "kv: " OR eventMessage CONTAINS "Could not resolve bookmark")' >"$S/aplicacion.txt" 2>/dev/null
    ! grep -q "ERROR. Could not resolve bookmark" "$S/aplicacion.txt" || mal "el selector de Archivos no encuentra lo que se ha elegido: es del sistema (ver archivos_listo)"
    [ ! -d "$x" ] || xcrun xcresulttool export attachments --path "$x" --output-path "$S/interfaz-capturas" >/dev/null 2>&1
}

[ -z "${KV_SOLO:-}" ] || set -- interfaz
for q in "$@"; do
    case $q in nucleo | guion | interfaz) $q ;; *) mal "no conozco «$q»" ;; esac
done
find "$HOME/Library/Logs/DiagnosticReports" "$HOME/Library/Developer/CoreSimulator/Devices/$U/data/Library/Logs" \( -name 'KriptaView*.ips' -o -name 'kv_*.ips' \) 2>/dev/null -exec cp {} "$S/" \;
ls "$S"/KriptaView*.ips >/dev/null 2>&1 && mal "la aplicación se ha cerrado de golpe: $(cd "$S" && ls KriptaView*.ips | tr '\n' ' ')"
xcrun simctl shutdown "$U" 2>/dev/null
decir "$([ $R = 0 ] && echo BIEN || echo MAL)"
exit $R
