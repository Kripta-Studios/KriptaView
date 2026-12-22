#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Genera nucleo/src/kv_unicode_tablas.inc a partir de unicodedata y de las tablas symbol.txt y zdingbat.txt de
https://www.unicode.org/Public/MAPPINGS/VENDORS/ADOBE/

Uso: generar_unicode.py CARPETA_ADOBE > nucleo/src/kv_unicode_tablas.inc"""
import re
import sys
import unicodedata as ud

TOPE = 0x1F000


def cad(c):
    return ud.category(chr(c))


def volcar(nombre, tipo, filas, forma):
    print(f"static const {tipo} {nombre}[] = {{")
    linea = "   "
    for f in filas:
        t = " " + forma(f) + ","
        if len(linea) + len(t) > 118:
            print(linea)
            linea = "   "
        linea += t
    print(linea)
    print("};")


def rangos(cond, tope):
    r = []
    for c in range(tope):
        if cond(c):
            if r and r[-1][1] == c - 1:
                r[-1][1] = c
            else:
                r.append([c, c])
    return r


# --- minúsculas: tramos (desde, hasta, paso, diferencia)
def plegar(c):
    s = chr(c)
    for t in (s.casefold(), s.lower()):
        if len(t) == 1 and t != s:
            return ord(t)
    return c


pares = [(c, plegar(c) - c) for c in range(0x80, TOPE) if not 0x13A0 <= c < 0x1400 and not 0xAB70 <= c < 0xABC0
         and plegar(c) != c]
tramos = []
for c, d in pares:
    if tramos:
        t = tramos[-1]
        if t[3] == d and (c - t[1] == t[2] or (t[0] == t[1] and c - t[1] in (1, 2))):
            t[2] = c - t[1]
            t[1] = c
            continue
    tramos.append([c, c, 1, d])

# --- descomposición canónica de un paso (los silabarios coreanos y los ideogramas de compatibilidad, no)
desc = []
for c in range(0xC0, 0xFB00):
    if 0xAC00 <= c < 0xD7A4 or 0xF900 <= c < 0xFB00:
        continue
    d = ud.decomposition(chr(c))
    if not d or d.startswith("<"):
        continue
    v = [int(x, 16) for x in d.split()]
    if max(v) > 0xFFFF:
        continue
    desc.append((c, v[0], v[1] if len(v) > 1 else 0))

# --- formas de presentación: ligaduras latinas, armenias y árabes
compat = []
for c in list(range(0xFB00, 0xFB18)) + list(range(0xFB1D, 0xFDFD)) + list(range(0xFE70, 0xFEFD)):
    t = ud.normalize("NFKC", chr(c)) if cad(c) != "Cn" else chr(c)
    if t != chr(c) and len(t) <= 4 and not t.startswith(" ") and max(map(ord, t)) < 0x10000:
        compat.append((c, [ord(x) for x in t]))

carpeta = sys.argv[1]


def adobe(fichero):
    t = [0] * 256
    nombre = [0] * 256
    for l in open(f"{carpeta}/{fichero}", encoding="latin-1"):
        if l.startswith("#") or not l.strip():
            continue
        u, c, _, n = l.split("\t")
        c = int(c, 16)
        if t[c] == 0 or 0xE000 <= t[c] < 0xF900:
            t[c] = int(u, 16)
        m = re.match(r"# a(\d+)$", n.strip())
        if m:
            nombre[c] = int(m.group(1))
    return t, nombre


print("/* SPDX-License-Identifier: AGPL-3.0-only */")
print(f"/* Generado por nucleo/herramientas/generar_unicode.py (Unicode {ud.unidata_version}): no editar a mano.")
print(" * kvu_symbol y kvu_zapf salen de las tablas de Unicode, Inc. para Symbol y ZapfDingbats (c) 1991-2011. */")
volcar("kvu_minusculas", "struct { uint32_t a, b; int32_t dif; uint8_t paso; }", tramos,
       lambda t: f"{{0x{t[0]:X}, 0x{t[1]:X}, {t[3]}, {t[2]}}}")
volcar("kvu_descomposicion", "struct { uint16_t u, base, marca; }", desc,
       lambda t: f"{{0x{t[0]:X}, 0x{t[1]:X}, 0x{t[2]:X}}}")
volcar("kvu_compat", "struct { uint16_t u, t[4]; }", compat,
       lambda t: f"{{0x{t[0]:X}, {{{', '.join(f'0x{x:X}' for x in t[1])}}}}}")
volcar("kvu_letras", "struct { uint32_t a, b; }", rangos(lambda c: cad(c)[0] in "LN", 0x32000),
       lambda t: f"{{0x{t[0]:X}, 0x{t[1]:X}}}")
volcar("kvu_marcas", "struct { uint32_t a, b; }", rangos(lambda c: cad(c)[0] == "M", TOPE),
       lambda t: f"{{0x{t[0]:X}, 0x{t[1]:X}}}")
s, _ = adobe("symbol.txt")
z, zn = adobe("zdingbat.txt")
volcar("kvu_symbol", "uint16_t", s, lambda x: f"0x{x:X}")
volcar("kvu_zapf", "uint16_t", z, lambda x: f"0x{x:X}")
print("/* código -> número del nombre de glifo (a1, a2, a202...); 0 si no tiene */")
volcar("kvu_zapf_nombre", "uint8_t", zn, str)
