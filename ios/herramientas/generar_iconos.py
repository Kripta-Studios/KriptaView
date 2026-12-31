#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Los iconos de Android (android/res/drawable/ic_*.xml) y el de la aplicación, como tabla de C: iconos.inc.
Uso: generar_iconos.py CARPETA_DRAWABLE SALIDA.inc
Cada trazo: grosor (0 = relleno), si el relleno es par-impar y sus órdenes, con todo ya en M, L, C y Z absolutas."""
import math, pathlib, re, sys
import xml.etree.ElementTree as ET

A = "{http://schemas.android.com/apk/res/android}"


def arco(x0, y0, rx, ry, giro, grande, barrido, x, y):
    """El arco de SVG, en curvas de Bézier (apéndice F.6 de la norma)."""
    if rx == 0 or ry == 0:
        return [("L", x, y)]
    if x0 == x and y0 == y:
        return []
    rx, ry, f = abs(rx), abs(ry), math.radians(giro)
    c, s = math.cos(f), math.sin(f)
    dx, dy = (x0 - x) / 2, (y0 - y) / 2
    a, b = c * dx + s * dy, -s * dx + c * dy
    k = a * a / (rx * rx) + b * b / (ry * ry)
    if k > 1:
        rx, ry = rx * math.sqrt(k), ry * math.sqrt(k)
    n = rx * rx * ry * ry - rx * rx * b * b - ry * ry * a * a
    q = math.sqrt(max(0, n / (rx * rx * b * b + ry * ry * a * a))) * (-1 if grande == barrido else 1)
    u, v = q * rx * b / ry, -q * ry * a / rx
    cx, cy = c * u - s * v + (x0 + x) / 2, s * u + c * v + (y0 + y) / 2
    t0 = math.atan2((b - v) / ry, (a - u) / rx)
    d = math.atan2((-b - v) / ry, (-a - u) / rx) - t0
    if barrido and d < 0:
        d += 2 * math.pi
    if not barrido and d > 0:
        d -= 2 * math.pi
    m = max(1, math.ceil(abs(d) / (math.pi / 2) - 1e-9))
    h, r = d / m, []
    g = 4 / 3 * math.tan(h / 4)
    p = lambda t, k=0: (rx * (math.cos(t) - k * math.sin(t)), ry * (math.sin(t) + k * math.cos(t)))
    e = lambda w: (c * w[0] - s * w[1] + cx, s * w[0] + c * w[1] + cy)
    for i in range(m):
        t, w = t0 + i * h, t0 + (i + 1) * h
        r.append(("C", *e(p(t, g)), *e(p(w, -g)), *e(p(w))))
    return r


def ordenes(d):
    fichas = re.findall(r"[A-Za-z]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?", d)
    v, i, o = [], 0, ""
    x = y = x0 = y0 = cx = cy = 0.0
    n = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4, "Q": 4, "A": 7, "Z": 0}
    while i < len(fichas):
        if fichas[i].isalpha():
            o = fichas[i]
            i += 1
        O, r = o.upper(), o.islower()
        p = [float(f) for f in fichas[i : i + n[O]]]
        i += n[O]
        X, Y = (x, y) if r else (0, 0)
        ant = (x, y)
        if O == "Z":
            v.append(("Z",))
            x, y = x0, y0
            continue
        if O in "ML":
            x, y = X + p[0], Y + p[1]
            v.append((O, x, y))
            if O == "M":
                x0, y0 = x, y
                o = "l" if r else "L"  # lo que sigue a un M sin letra son rectas
        elif O == "H":
            x = X + p[0]
            v.append(("L", x, y))
        elif O == "V":
            y = Y + p[0]
            v.append(("L", x, y))
        elif O in "CS":
            if O == "S":
                p = [(2 * x - cx if v[-1][0] == "C" else x) - X, (2 * y - cy if v[-1][0] == "C" else y) - Y] + p
            q = [p[k] + (X if k % 2 == 0 else Y) for k in range(6)]
            cx, cy, x, y = q[2:]
            v.append(("C", *q))
        elif O == "Q":
            q = [p[k] + (X if k % 2 == 0 else Y) for k in range(4)]
            x, y = q[2:]
            v.append(("C", ant[0] + 2 / 3 * (q[0] - ant[0]), ant[1] + 2 / 3 * (q[1] - ant[1]), x + 2 / 3 * (q[0] - x), y + 2 / 3 * (q[1] - y), x, y))
        elif O == "A":
            nx, ny = X + p[5], Y + p[6]
            v += arco(x, y, p[0], p[1], p[2], p[3] != 0, p[4] != 0, nx, ny)
            x, y = nx, ny
    return v


def main():
    origen, salida = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    r = ["/* Generado por ios/herramientas/generar_iconos.py: no editar. */\n"]
    lista = []
    for f in sorted(origen.glob("ic_*.xml")) + sorted(origen.glob("icono_*.xml")):
        nombre, trazos = f.stem, []
        raiz = ET.parse(f).getroot()
        for g, e in [(None, x) for x in raiz.findall("path")] + [(g, x) for g in raiz.findall("group") for x in g.findall("path")]:
            datos = []
            k = lambda n, o: float(g.get(A + n) or o) if g is not None else o
            sx, sy, tx, ty = k("scaleX", 1), k("scaleY", 1), k("translateX", 0), k("translateY", 0)
            for o in ordenes(e.get(A + "pathData")):
                o = [o[0]] + [c * sx + tx if i % 2 == 0 else c * sy + ty for i, c in enumerate(o[1:])]
                datos += [f"'{o[0]}'"] + [f"{c:.4f}f".replace("-0.0000f", "0.0000f") for c in o[1:]]
            grosor = float(e.get(A + "strokeWidth") or 0) if e.get(A + "strokeColor") else 0
            par = e.get(A + "fillType") == "evenOdd"
            if grosor and e.get(A + "fillColor"): # relleno y con borde: dos trazos
                trazos.append((0, par, datos))
            trazos.append((grosor, par, datos))
        for k, (_, _, datos) in enumerate(trazos):
            r.append(f"static const float {nombre}_{k}[] = {{{', '.join(datos)}}};\n")
        r.append(f"static const KVTrazoIcono {nombre}[] = {{" + ", ".join(
            f"{{{float(g)}f, {'true' if p else 'false'}, {nombre}_{k}, {len(d)}}}" for k, (g, p, d) in enumerate(trazos)) + "};\n")
        lista.append(f'    {{"{nombre}", {nombre}, {len(trazos)}}},\n')
    r.append("static const KVIcono kv_iconos[] = {\n" + "".join(lista) + "};\n")
    salida.parent.mkdir(parents=True, exist_ok=True)
    salida.write_text("".join(r), encoding="utf-8")


main()
