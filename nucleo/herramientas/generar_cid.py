#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Genera nucleo/src/kv_cid_tablas.inc: de los CID de Adobe-Japan1, GB1, CNS1 y Korea1 a Unicode, y los CMap
predefinidos de PDF que no son Unicode. Sale de dos repositorios de Adobe (BSD de 3 cláusulas):

  https://github.com/adobe-type-tools/mapping-resources-pdf   2dd5e53
  https://github.com/adobe-type-tools/cmap-resources          f5cf3bc

Uso: generar_cid.py CMAP_RESOURCES MAPPING_RESOURCES_PDF > nucleo/src/kv_cid_tablas.inc

CID -> Unicode. Cada colección es un flujo de bits en bloques de BLOQUE valores. De cada valor va, en Huffman, un símbolo:
0..17, los bits de |v - anterior - 1| (0: es el siguiente), que van detrás con el signo delante y sin el primer uno;
NADA, sin carácter; o PLANO, que cambia entre el plano básico y los demás, cada uno con su anterior. Un valor desde 0xE000
es el número de una secuencia de varios caracteres.

CMap. Espacios de códigos y rangos (código, largo, CID) en diferencias de siete bits por byte; muchos solo traen lo que
cambia respecto a otro."""
import collections
import heapq
import re
import sys

BLOQUE, NADA, PLANO, SEC = 64, 18, 19, 0xE000
COLECCIONES = (
    ("Japan1", "Adobe-Japan1-7", "90ms-RKSJ H EUC 90msp-RKSJ 90pv-RKSJ 83pv-RKSJ Add-RKSJ Ext-RKSJ"),
    ("GB1", "Adobe-GB1-6", "GBK-EUC GBKp-EUC GBK2K GB-EUC GBpc-EUC"),
    ("CNS1", "Adobe-CNS1-7", "ETen-B5 ETenms-B5 B5pc HKscs-B5 CNS-EUC"),
    ("Korea1", "Adobe-Korea1-2", "KSCms-UHC KSCms-UHC-HW KSC-EUC KSCpc-EUC"),
)


def trozos(ruta, tipos):
    s = open(ruta, encoding="latin-1").read()
    for tipo, cuerpo in re.findall(r"begin(%s)\s(.*?)end\1" % tipos, s, re.S):
        for l in cuerpo.strip().split("\n"):
            yield tipo, l


def sin_variantes(s):
    t = "".join(c for c in s if not (0xFE00 <= ord(c) < 0xFE10 or 0xE0100 <= ord(c) < 0xE01F0))
    return t or s


def leer_unicode(ruta):
    m = {}
    for tipo, l in trozos(ruta, "bfchar|bfrange"):
        v = [bytes.fromhex(x) for x in re.findall(r"<([0-9a-fA-F]+)>", l)]
        a = int.from_bytes(v[0], "big")
        if tipo == "bfchar" or "[" in l:
            for i, x in enumerate(v[1:] if tipo == "bfchar" else v[2:]):
                m[a + i] = x.decode("utf-16-be")
        else:
            t = v[2].decode("utf-16-be")
            for i in range(int.from_bytes(v[1], "big") - a + 1):
                m[a + i] = t[:-1] + chr(ord(t[-1]) + i)
    return [sin_variantes(m.get(i, "\ufffd")) for i in range(max(m) + 1)]


def huffman(cuenta):
    monton = [(n, s, (s,)) for s, n in sorted(cuenta.items())]
    heapq.heapify(monton)
    largo = collections.Counter()
    while len(monton) > 1:
        a, b = heapq.heappop(monton), heapq.heappop(monton)
        for s in a[2] + b[2]:
            largo[s] += 1
        heapq.heappush(monton, (a[0] + b[0], min(a[1], b[1]), a[2] + b[2]))
    orden = sorted(largo, key=lambda s: (largo[s], s))
    codigo, cod, antes = {}, 0, 0
    for s in orden:
        cod <<= largo[s] - antes
        antes = largo[s]
        codigo[s] = format(cod, "0%db" % antes)
        cod += 1
    assert antes < 20
    return codigo, orden, [sum(largo[s] == k for s in orden) for k in range(20)]


def simbolos(v):
    anterior, plano, r = [0, 0x20000], 0, []
    for x in v:
        if x is None:
            r.append((NADA, ""))
            continue
        p = int(x > 0xFFFF)
        if p != plano:
            r.append((PLANO, ""))
            plano = p
        d = x - anterior[p] - 1
        anterior[p] = x
        k = abs(d).bit_length()
        r.append((k, ("1" if d < 0 else "0") + format(abs(d), "b")[1:] if k else ""))
    return r


def a_bytes(bits):
    bits += "0" * (-len(bits) % 8)
    return bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))


def coleccion(texto):
    textos, valores = {}, []
    for t in texto:
        if len(t) > 1:
            valores.append(SEC + textos.setdefault(t, len(textos)))
        elif t == "\ufffd" or 0xE000 <= ord(t) < 0xF900:
            valores.append(None)
        else:
            valores.append(ord(t))
    assert len(textos) < 0x1900 and all(len(t) <= 8 for t in textos)
    bloques = [simbolos(valores[i:i + BLOQUE]) for i in range(0, len(valores), BLOQUE)]
    codigo, orden, cuenta = huffman(collections.Counter(s for b in bloques for s, _ in b))
    datos, indice = b"", []
    for b in bloques:
        indice.append(len(datos))
        datos += a_bytes("".join(codigo[s] + x for s, x in b))
    assert len(datos) < 65536
    sec, donde = [], [0]
    for t in textos:
        sec += [ord(c) for c in t]
        donde.append(len(sec))
    assert max(sec, default=0) < 65536
    return datos, indice, orden, cuenta, sec, donde


def leer_cmap(carpeta, nombre):
    s = open(f"{carpeta}/{nombre}", encoding="latin-1").read()
    m = re.search(r"/(\S+)\s+usecmap", s)
    esp, mapa = leer_cmap(carpeta, m.group(1)) if m else ([], {})
    propio = []
    for tipo, l in trozos(f"{carpeta}/{nombre}", "codespacerange|cidchar|cidrange"):
        f = l.split()
        if tipo == "codespacerange":
            propio.append((len(f[0]) // 2 - 1, int(f[0][1:-1], 16), int(f[1][1:-1], 16)))
            continue
        a = int(f[0][1:-1], 16)
        for c in range(a, (int(f[1][1:-1], 16) if tipo == "cidrange" else a) + 1):
            mapa[c] = int(f[-1]) + c - a
    return propio or esp, mapa


def en_rangos(m):
    r = []
    for c in sorted(m):
        if r and r[-1][1] == c - 1 and r[-1][2] + c - r[-1][0] == m[c]:
            r[-1][1] = c
        else:
            r.append([c, c, m[c]])
    return r


def siete(x):
    r = [x & 127]
    while x > 127:
        x >>= 7
        r.append(x & 127 | 128)
    return bytes(reversed(r))


def codificar(esp, rangos):
    assert len(esp) <= 8
    d = bytes([len(esp)])
    for n, a, b in esp:
        d += bytes([n]) + a.to_bytes(4, "big") + b.to_bytes(4, "big")
    d += siete(len(rangos))
    fin = cid = 0
    for a, b, c in rangos:
        s = c - cid
        d += siete(a - fin) + siete(b - a) + siete(s * 2 if s >= 0 else -s * 2 - 1)
        fin, cid = b, c + b - a
    return d


def volcar(tipo, nombre, v):
    print(f"static const {tipo} {nombre}[] = {{")
    linea = ""
    for x in v:
        t = f"{x},"
        if len(linea) + len(t) > 119:
            print(linea)
            linea = ""
        linea += t
    print(linea)
    print("};")


def main():
    cmaps, mapeos = sys.argv[1:3]
    print("/* Generado por nucleo/herramientas/generar_cid.py: no editar.\n"
          " * Datos de cmap-resources y mapping-resources-pdf, Copyright 1990-2023 Adobe (BSD de 3 cláusulas, en NOTICE). */")
    cols, filas, pila, total = [], [], b"", 0
    for i, (nombre, carpeta, lista) in enumerate(COLECCIONES):
        texto = leer_unicode(f"{mapeos}/pdf2unicode/Adobe-{nombre}-UCS2")
        datos, indice, orden, cuenta, sec, donde = coleccion(texto)
        volcar("uint8_t", f"cid_{nombre}", datos)
        volcar("uint16_t", f"cid_{nombre}_indice", indice)
        volcar("uint16_t", f"cid_{nombre}_sec", sec or [0])
        volcar("uint16_t", f"cid_{nombre}_donde", donde)
        cols.append((nombre, len(texto), orden, cuenta))
        ocupa = len(datos) + 2 * (len(indice) + len(sec) + len(donde))
        antes, bases = len(pila), []
        for c in lista.split():
            esp, mapa = leer_cmap(f"{cmaps}/{carpeta}/CMap", c if c == "H" else c + "-H")
            mejor, base = codificar(esp, en_rangos(mapa)), -1
            for j, m in bases:
                d = codificar(esp, en_rangos({k: v for k, v in mapa.items() if m.get(k) != v}))
                if len(d) < len(mejor):
                    mejor, base = d, j
            if base < 0:
                bases.append((len(filas), mapa))
            filas.append((c, i, base, len(pila)))
            pila += mejor
            print(f"  {c}: {len(mejor)} bytes" + (f" sobre {filas[base][0]}" if base >= 0 else ""), file=sys.stderr)
        total += ocupa + len(pila) - antes
        print(f"{nombre}: {ocupa} bytes de CID a Unicode, {len(pila) - antes} de CMap", file=sys.stderr)
    volcar("uint8_t", "cmap_datos", pila)
    print("static const coleccion colecciones[] = {")
    for nombre, n, orden, cuenta in cols:
        orden = orden + [0] * (20 - len(orden))
        print(f'    {{"{nombre}", cid_{nombre}, cid_{nombre}_indice, cid_{nombre}_sec, cid_{nombre}_donde, {n},')
        print("     {" + ", ".join(map(str, cuenta)) + "},\n     {" + ", ".join(map(str, orden)) + "}},")
    print("};\nstatic const cmap_fijo cmaps[] = {")
    for c, i, base, pos in filas:
        print(f'    {{"{c}", {i}, {base}, {pos}}},')
    print("};")
    print(f"total: {total} bytes", file=sys.stderr)


main()
