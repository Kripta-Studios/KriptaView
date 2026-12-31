#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# mirar_ipa.sh FICHERO.ipa: que lleva todo lo que tiene que llevar y nada que un iPhone no deje. Sin firma no se instala.
set -uo pipefail
T=$(mktemp -d)
R=0
unzip -q "$1" -d "$T" || exit 1
A=$T/Payload/KriptaView.app
X=$A/KriptaView
vale() { if eval "$2" >/dev/null 2>&1; then echo "bien   $1"; else echo "FALLO  $1"; R=1; fi; }
clave() { plutil -extract "$1" raw -o - "$A/Info.plist" 2>/dev/null; }
echo "ipa: $(stat -f %z "$1") bytes; aplicación: $(du -sk "$A" | cut -f1) KB; ejecutable: $(stat -f %z "$X") bytes"
echo "versión $(clave CFBundleShortVersionString) ($(clave CFBundleVersion)), $(clave CFBundleIdentifier), iOS $(clave MinimumOSVersion), hecha con $(clave DTSDKName) y Xcode $(clave DTXcode)"
vale "arm64 y nada más" '[ "$(lipo -archs "$X")" = arm64 ]'
vale "para iOS, no para el simulador" 'vtool -show-build "$X" | grep -q "platform IOS$"'
vale "la versión mínima del ejecutable es la de Info.plist" 'vtool -show-build "$X" | grep -q "minos $(clave MinimumOSVersion)$"'
vale "no pide memoria ejecutable" '! nm -u "$X" | grep -E "_mprotect|jit_write|icache|_mach_vm_protect|_vm_protect"'
vale "solo bibliotecas del sistema" '! otool -L "$X" | tail -n +2 | grep -vE "^[[:space:]]+(/usr/lib/|/System/Library/Frameworks/)"'
vale "sin PrivateFrameworks" '! otool -L "$X" | grep -q PrivateFrameworks'
vale "iPhone y iPad" '[ "$(clave UIDeviceFamily.0)$(clave UIDeviceFamily.1)" = 12 ]'
vale "sin el guion de pruebas" '! strings -a "$X" | grep -q KV_GUION_FICHERO'
for f in Assets.car PrivacyInfo.xcprivacy en.lproj/Localizable.strings es.lproj/Localizable.strings fuentes/Arial.ttf; do vale "lleva $f" "[ -s '$A/$f' ]"; done
vale "las 12 letras" '[ "$(ls "$A/fuentes" | wc -l)" -eq 12 ]'
vale "los avisos de licencias" '[ "$(ls "$A/avisos" | wc -l)" -ge 3 ]'
vale "sin firmar" '[ ! -e "$A/_CodeSignature" ]'
echo "bibliotecas:"; otool -L "$X" | tail -n +2 | awk '{print "  " $1}'
(cd "$A" && find . -type f -size +100k -exec stat -f '%z %N' {} + | sort -rn | head -20)
rm -rf "$T"
exit $R
