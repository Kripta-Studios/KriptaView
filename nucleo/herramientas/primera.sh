#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
# primera.sh <kv_primera> <primera_pdfkit> <vueltas> pdf...: los alterna y da medianas (ms y MiB)
set -u
a=$1; b=$2; k=$3; shift 3; T=$(mktemp -d)
mediana() { cut -d' ' -f"$2" "$T/$1" | sort -n | awk '{v[NR]=$1} END{printf "%s", v[int((NR+1)/2)]}'; }
printf '%-24s %8s %8s | %8s %8s | %7s %7s | %7s %7s\n' documento 1ª_kv 1ª_kit 20_kv 20_kit MiB1_kv MiB1_kit MiB20_kv MiB20_kit
for f; do
  rm -f "$T"/*; "$a" "$f" >/dev/null; "$b" "$f" >/dev/null 2>&1
  for ((i = 0; i < k; i++)); do
    "$a" "$f" >>"$T/a1"; "$b" "$f" >>"$T/b1" 2>/dev/null
    "$a" -n 20 "$f" >>"$T/a20"; "$b" -n 20 "$f" >>"$T/b20" 2>/dev/null
  done
  printf '%-24.24s %8.1f %8.1f | %8.1f %8.1f | %7d %7d | %7d %7d\n' "$(basename "$f")" "$(mediana a1 1)" "$(mediana b1 1)" \
    "$(mediana a20 2)" "$(mediana b20 2)" $(($(mediana a1 3) / 1024)) $(($(mediana b1 3) / 1024)) $(($(mediana a20 3) / 1024)) $(($(mediana b20 3) / 1024))
done
rm -r "$T"
