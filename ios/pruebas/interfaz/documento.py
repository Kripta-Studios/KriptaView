#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""PDF para las pruebas de interfaz: 24 páginas con etiquetas, índice, enlaces, formulario, notas, capas y un adjunto.
Uso: documento.py SALIDA.pdf"""
import sys, zlib

N = 24
o = []


def nuevo(s=None):
    o.append(s)
    return len(o)


def flujo(d, b):
    b = b.encode("cp1252") if isinstance(b, str) else b
    z = zlib.compress(b)
    return b"<<%s/Filter/FlateDecode/Length %d>>stream\n%s\nendstream" % (d.encode(), len(z), z)


def tx(s):
    return s.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def u(s):
    return "<FEFF" + s.encode("utf-16-be").hex() + ">"


catalogo, paginas, fuente, negrita = nuevo(), nuevo(), nuevo(), nuevo()
o[fuente - 1] = "<</Type/Font/Subtype/Type1/BaseFont/Helvetica/Encoding/WinAnsiEncoding>>"
o[negrita - 1] = "<</Type/Font/Subtype/Type1/BaseFont/Helvetica-Bold/Encoding/WinAnsiEncoding>>"
rejilla = nuevo("<</Type/OCG/Name%s>>" % u("Rejilla"))
cotas = nuevo("<</Type/OCG/Name%s>>" % u("Cotas"))
pag = [nuevo() for _ in range(N)]
PARRAFO = [
    "La marea sube y baja dos veces al día en casi todas las costas.",
    "La causa es la atracción de la Luna y, en menor medida, la del Sol.",
    "Cuando los dos tiran en la misma dirección hay mareas vivas; cuando",
    "tiran en ángulo recto, mareas muertas. En un puerto cerrado apenas",
    "se nota, y en una bahía larga y estrecha puede pasar de diez metros.",
]
campos, avisos = [], []
for i in range(N):
    c = []
    titulo = "Portada" if i == 0 else "Formulario" if i == 2 else "Plano por capas" if i == 3 else "Capítulo %d" % (i // 4 + 1) if i % 4 == 0 else "Sección %d.%d" % (i // 4 + 1, i % 4)
    c.append("0.29 0.31 0.64 rg 0 770 595 72 re f 1 g BT /F2 26 Tf 56 795 Td (%s) Tj ET 0 g" % tx(titulo))
    y = 730
    if i == 2:
        for k, t in enumerate(("Nombre", "Puerto", "Observaciones", "País")):
            c.append("BT /F1 12 Tf 56 %d Td (%s) Tj ET" % (690 - 60 * k, tx(t)))
        c.append("BT /F1 12 Tf 80 454 Td (Acepto las condiciones) Tj ET")
        y = 400
    if i == 3:
        c.append("/OC /R BDC 0.7 G 0.5 w " + " ".join("%d 200 m %d 500 l S" % (x, x) for x in range(56, 540, 24)) + " " + " ".join("56 %d m 536 %d l S" % (z, z) for z in range(200, 501, 25)) + " EMC")
        c.append("0.1 0.4 0.8 RG 3 w 120 250 300 180 re S")
        c.append("/OC /C BDC 0.8 0.1 0.1 rg BT /F2 14 Tf 230 436 Td (300 cm) Tj ET EMC 0 g")
    while y > (520 if i == 3 else 80):
        for l in PARRAFO:
            c.append("BT /F1 13 Tf 56 %d Td (%s) Tj ET" % (y, tx(l)))
            y -= 19
        y -= 14
    c.append("BT /F1 10 Tf 280 36 Td (%d) Tj ET" % (i + 1))
    cont = nuevo(flujo("", "\n".join(c)))
    a = []
    if i == 0:
        a.append(nuevo("<</Type/Annot/Subtype/Link/Rect[56 640 300 660]/Border[0 0 1]/C[0.2 0.3 0.8]/Dest[%d 0 R/XYZ 0 800 0]>>" % pag[9]))
        a.append(nuevo("<</Type/Annot/Subtype/Link/Rect[56 520 300 545]/Border[0 0 1]/C[0.2 0.3 0.8]/A<</S/URI/URI(https://example.org/mareas)>>>>"))
        ap = nuevo(flujo("/Type/XObject/Subtype/Form/BBox[54 721 440 743]/Resources<</ExtGState<</G<</ca .45/BM/Multiply>>>>>>", "/G gs 1 0.86 0.22 rg 54 725 386 18 re f"))
        a.append(nuevo("<</Type/Annot/Subtype/Highlight/Rect[54 721 440 743]/QuadPoints[54 743 440 743 54 725 440 725]/C[1 0.86 0.22]/CA .45/F 4/T%s/Contents%s/M(D:20261201100000Z)/AP<</N %d 0 R>>>>" % (u("Ana"), u("Comprobar este dato"), ap)))
    if i == 2:
        for k, (n, h, extra) in enumerate((("Nombre", 24, "/Ff 2"), ("Puerto", 24, ""), ("Observaciones", 44, "/Ff 4096"))):
            z = 684 - 60 * k - (20 if h > 30 else 0)
            a.append(nuevo("<</Type/Annot/Subtype/Widget/FT/Tx/T%s/Rect[160 %d 480 %d]/F 4%s/DA(/Helv 12 Tf 0 g)/MK<</BC[.5 .5 .5]>>/BS<</W 1>>/P %d 0 R>>" % (u(n), z, z + h, extra, pag[i])))
        a.append(nuevo("<</Type/Annot/Subtype/Widget/FT/Ch/Ff 131072/T%s/Opt[%s]/V%s/Rect[160 504 480 528]/F 4/DA(/Helv 12 Tf 0 g)/MK<</BC[.5 .5 .5]>>/BS<</W 1>>/P %d 0 R>>" % (u("País"), "".join(map(u, ("España", "Portugal", "Francia"))), u("España"), pag[i])))
        si = nuevo(flujo("/Type/XObject/Subtype/Form/BBox[0 0 16 16]", "1 w 0.5 G .5 .5 15 15 re S 0 G 2 w 3 8 m 7 4 l 13 13 l S"))
        no = nuevo(flujo("/Type/XObject/Subtype/Form/BBox[0 0 16 16]", "1 w 0.5 G .5 .5 15 15 re S"))
        a.append(nuevo("<</Type/Annot/Subtype/Widget/FT/Btn/T%s/V/Off/AS/Off/Rect[56 450 72 466]/F 4/AP<</N<</Si %d 0 R/Off %d 0 R>>>>/P %d 0 R>>" % (u("Acepto"), si, no, pag[i])))
        campos = a[:]
    prop = "/Properties<</R %d 0 R/C %d 0 R>>" % (rejilla, cotas)
    o[pag[i] - 1] = "<</Type/Page/Parent %d 0 R/MediaBox[0 0 595 842]/Contents %d 0 R/Resources<</Font<</F1 %d 0 R/F2 %d 0 R>>%s>>/Annots[%s]>>" % (
        paginas, cont, fuente, negrita, prop, " ".join("%d 0 R" % x for x in a))
o[paginas - 1] = "<</Type/Pages/Count %d/Kids[%s]>>" % (N, " ".join("%d 0 R" % p for p in pag))

# índice: cada capítulo, con sus secciones
raiz = nuevo()
caps = [nuevo() for _ in range(N // 4)]
for k, c in enumerate(caps):
    hijas = [nuevo() for _ in range(3)]
    for j, h in enumerate(hijas):
        o[h - 1] = "<</Title%s/Parent %d 0 R/Dest[%d 0 R/XYZ 0 842 0]%s%s>>" % (u("Sección %d.%d" % (k + 1, j + 1)), c, pag[k * 4 + j + 1],
            "/Prev %d 0 R" % hijas[j - 1] if j else "", "/Next %d 0 R" % hijas[j + 1] if j < 2 else "")
    o[c - 1] = "<</Title%s/Parent %d 0 R/Dest[%d 0 R/XYZ 0 842 0]/First %d 0 R/Last %d 0 R/Count %d%s%s>>" % (u("Capítulo %d" % (k + 1)), raiz, pag[k * 4], hijas[0], hijas[2],
        3 if k == 0 else -3, "/Prev %d 0 R" % caps[k - 1] if k else "", "/Next %d 0 R" % caps[k + 1] if k + 1 < len(caps) else "")
o[raiz - 1] = "<</Type/Outlines/First %d 0 R/Last %d 0 R/Count %d>>" % (caps[0], caps[-1], len(caps) + 3)

datos = nuevo(flujo("/Type/EmbeddedFile/Params<</Size 31>>", "hora;altura\n06:10;3,2\n12:25;0,8\n"))
fich = nuevo("<</Type/Filespec/F(mareas.csv)/UF%s/Desc%s/EF<</F %d 0 R>>>>" % (u("mareas.csv"), u("Tabla de alturas"), datos))
o[catalogo - 1] = ("<</Type/Catalog/Pages %d 0 R/Outlines %d 0 R/PageLabels<</Nums[0<</S/r>>2<</S/D>>]>>/AcroForm<</Fields[%s]/DA(/Helv 12 Tf 0 g)/DR<</Font<</Helv %d 0 R>>>>>>"
    "/OCProperties<</OCGs[%d 0 R %d 0 R]/D<</Order[%d 0 R %d 0 R]>>>>/Names<</EmbeddedFiles<</Names[(mareas.csv)%d 0 R]>>>>>>") % (
    paginas, raiz, " ".join("%d 0 R" % x for x in campos), fuente, rejilla, cotas, rejilla, cotas, fich)
info = nuevo("<</Title%s/Author%s/Subject%s/Creator(documento.py)/CreationDate(D:20261201100000Z)>>" % (u("Las mareas"), u("Kripta Studios"), u("Prueba de KriptaView")))

s = bytearray(b"%PDF-1.7\n%\xe2\xe3\xcf\xd3\n")
pos = []
for i, x in enumerate(o, 1):
    pos.append(len(s))
    s += b"%d 0 obj\n%s\nendobj\n" % (i, x if isinstance(x, bytes) else x.encode("cp1252"))
x = len(s)
s += b"xref\n0 %d\n0000000000 65535 f \n" % (len(o) + 1) + b"".join(b"%010d 00000 n \n" % p for p in pos)
s += b"trailer\n<</Size %d/Root %d 0 R/Info %d 0 R>>\nstartxref\n%d\n%%%%EOF\n" % (len(o) + 1, catalogo, info, x)
open(sys.argv[1], "wb").write(s)
