#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Textos de la aplicación: los de Android (android/res/values*/textos.xml) más los propios de iOS (recursos/textos.txt).
Uso: generar_textos.py ANDROID_RES PROPIOS SALIDA   ->   SALIDA/{en,es}.lproj/Localizable.strings
Los plurales salen como «nombre.uno» y «nombre.varios». Falla si a un idioma le falta algún texto del otro o piden datos distintos."""
import re, sys, pathlib
import xml.etree.ElementTree as ET


def limpio(s):
    s = re.sub(r"\s+", " ", s or "").strip()
    s = re.sub(r"\\u([0-9a-fA-F]{4})", lambda m: chr(int(m.group(1), 16)), s)
    s = s.replace("\\n", "\n").replace("\\'", "'").replace('\\"', '"').replace("\\@", "@").replace("\\?", "?")
    return re.sub(r"%(\d+\$)?s", lambda m: f"%{m.group(1) or ''}@", s)  # las cadenas, como objetos


def leer(xml):
    d = {}
    for e in ET.parse(xml).getroot():
        if e.tag == "string":
            d[e.get("name")] = limpio("".join(e.itertext()))
        elif e.tag == "plurals":
            for i in e:
                d[f"{e.get('name')}.{'uno' if i.get('quantity') == 'one' else 'varios'}"] = limpio(i.text)
    return d


def main():
    res, propios, salida = map(pathlib.Path, sys.argv[1:4])
    t = {"en": leer(res / "values/textos.xml"), "es": leer(res / "values-es/textos.xml")}
    t["es"].setdefault("nombre", t["en"]["nombre"])
    for n, l in enumerate(propios.read_text(encoding="utf-8").splitlines(), 1):
        if not l.strip() or l.startswith("#"):
            continue
        p = [x.strip() for x in l.split("|")]
        if len(p) != 3 or not all(p):
            sys.exit(f"{propios}:{n}: se espera «clave | inglés | español»")
        for idioma, s in zip(("en", "es"), p[1:]):
            t[idioma][p[0]] = s.replace("\\n", "\n")
    if t["en"].keys() != t["es"].keys():
        sys.exit("faltan textos en un idioma: " + ", ".join(sorted(t["en"].keys() ^ t["es"].keys())))
    pide = lambda s: sorted(re.findall(r"%(?:\d+\$)?[@dfs]", s))
    if mal := [k for k in t["en"] if pide(t["en"][k]) != pide(t["es"][k])]:
        sys.exit("piden cosas distintas en cada idioma: " + ", ".join(mal))
    for idioma, d in t.items():
        c = salida / f"{idioma}.lproj"
        c.mkdir(parents=True, exist_ok=True)
        e = lambda s: s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
        (c / "Localizable.strings").write_text("".join(f'"{k}" = "{e(v)}";\n' for k, v in sorted(d.items())), encoding="utf-8")


main()
