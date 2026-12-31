#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Escribe fuente/letreros.inc y fuente/iconos.inc con los textos y los iconos de Android: son los mismos.

    python windows/textos.py            # tras cambiar android/res
    python windows/textos.py --mirar    # falla si no están al día
"""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

AQUI = Path(__file__).resolve().parent
RES = AQUI.parent / "android" / "res"
A = "{http://schemas.android.com/apk/res/android}"

# Los que en el ordenador se dicen de otra forma, y los que Android no tiene
PROPIOS = {
    "doble_girar": ("Doble con la ventana ancha", "Two pages in a wide window"),
    "adjuntos_guardar": ("Pulsa uno para guardarlo", "Click one to save it"),
    "toca_nota": ("Pulsa donde quieras la nota", "Click where you want the note"),
    "no_guardado_sitio": ("No se ha podido escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro sitio.",
                          "It couldn’t be written there. Your changes are still here: you can save a copy somewhere else."),
    "no_guardado_dibujo": ("Una página aún se está dibujando, y en este disco no se puede sustituir el fichero hasta que acabe. El original sigue como estaba y tus cambios siguen aquí: puedes guardar una copia.",
                           "A page is still being drawn, and on this disk the file can’t be replaced until that ends. The original is unchanged and your changes are still here: you can save a copy."),
    "guardar_espera": ("Para guardar falta que se acabe de dibujar una página", "Waiting for a page to finish drawing before saving"),
    "no_guardado_cambiado": ("Otro programa ha cambiado este fichero desde que lo abriste. Guarda una copia para no perder ninguna de las dos versiones.",
                             "Another program has changed this file since you opened it. Save a copy so that neither version is lost."),
    "no_guardado_perdido": ("Otro programa ha cambiado este fichero y no queda copia de lo que abriste, así que tus cambios no se pueden guardar. Siguen a la vista por si quieres copiarlos.",
                            "Another program has changed this file and there is no copy left of what you opened, so your changes can’t be saved. They are still on screen in case you want to copy them."),
    "no_guardado_memoria": ("Falta memoria para guardar. Tus cambios siguen aquí: cierra otros programas y vuelve a intentarlo.",
                            "There isn’t enough memory to save. Your changes are still here: close other programs and try again."),
    "plegar": ("Plegar", "Collapse"), "desplegar": ("Desplegar", "Expand"),
    "p_carpeta": ("Carpeta", "Folder"), "t_continuo": ("Continua o por páginas", "Continuous or single page"),
    "t_doble": ("Una o dos páginas", "One or two pages"), "presentacion": ("Presentación", "Presentation"),
    "imprimiendo_ya": ("Se está imprimiendo otro documento", "Another document is being printed"),
    "sin_impresora": ("No se ha podido usar la impresora", "The printer couldn’t be used"),
    "err_fichero": ("El fichero ya no existe, o no se puede leer.", "The file no longer exists, or it can’t be read."),
    "hace_min": ("hace %d minutos", "%d minutes ago"), "hace_un_min": ("hace 1 minuto", "1 minute ago"),
    "hace_horas": ("hace %d horas", "%d hours ago"), "hace_una_hora": ("hace 1 hora", "1 hour ago"),
    "hace_dias": ("hace %d días", "%d days ago"), "ayer": ("ayer", "yesterday"),
    "mostrar_carpeta": ("Mostrar en la carpeta", "Show in folder"),
    "no_esta": ("Ya no está en su sitio", "No longer there"),
    "guardar_como": ("Guardar una copia…", "Save a copy…"),
    "atajos": ("Atajos de teclado", "Keyboard shortcuts"),
    "ajustar_pagina": ("Ajustar a la página", "Fit page"), "tam_real": ("Tamaño real", "Actual size"),
    "zoom": ("Zoom", "Zoom"), "panel": ("Panel lateral", "Side panel"),
    "seleccionar_doc": ("Seleccionar todo", "Select all"), "cortar": ("Cortar", "Cut"), "pegar": ("Pegar", "Paste"),
    "filtro_pdf": ("Documentos PDF", "PDF documents"), "filtro_todos": ("Todos los ficheros", "All files"),
    "imprimiendo": ("Imprimiendo %d de %d…", "Printing %d of %d…"),
    "adelante": ("Adelante", "Forward"),
    "ventana_cerrar": ("Cerrar la ventana", "Close the window"),
    "salir_completa": ("Salir de la pantalla completa", "Exit full screen"),
    "firmas": ("Firmas", "Signatures"),
    "firma_cuadra": ("Lo firmado no ha cambiado", "The signed content hasn’t changed"),
    "firma_no_cuadra": ("Lo firmado ha cambiado o la firma está mal hecha", "The signed content has changed, or the signature is malformed"),
    "firma_sin_comprobar": ("No se ha podido comprobar", "It couldn’t be checked"),
    "firma_confianza": ("Windows confía en quien da el certificado", "Windows trusts the certificate’s issuer"),
    "firma_sin_confianza": ("Windows no reconoce a quien da el certificado: no se puede saber de quién es", "Windows doesn’t recognise the certificate’s issuer: there is no telling whose it is"),
    "firma_despues": ("Después de firmar se añadió algo al documento", "Something was added to the document after signing"),
    "firma_debil": ("Usa un cifrado que hoy se considera débil", "It uses cryptography now considered weak"),
    "firma_fecha": ("El certificado no valía en esa fecha", "The certificate wasn’t valid on that date"),
    "firma_sin_firmas": ("Este documento no tiene firmas", "This document has no signatures"),
    "firma_ilegibles": ("No se ha podido comprobar si el documento está firmado", "Couldn’t check whether the document is signed"),
    "firma_motivo": ("Motivo: %s", "Reason: %s"), "firma_emisor": ("Certificado de %s", "Certificate issued by %s"),
    "firma_sellado": ("Sello de tiempo de %s", "Time stamp by %s"), "firma_ver": ("Guardar el documento tal como se firmó", "Save the document as it was signed"),
    "t_atras": ("Volver al sitio de antes", "Back to the previous place"), "t_adelante": ("Ir otra vez", "Forward again"),
    "t_siguiente": ("Resultado siguiente o anterior", "Next or previous result"),
    "carpeta_sin": ("No se ha podido abrir la carpeta", "The folder couldn’t be opened"),
    "demasiada_seleccion": ("Hay demasiadas páginas seleccionadas", "Too many pages are selected"),
    "ayuda": ("Ayuda", "Help"),
}
FUERA = {"err_nativo", "tirador", "no_recuperado", "rescatado", "rescatado_en"}
ICONOS_FUERA = {"icono_delante", "icono_fondo", "icono_mono"}


def leer(carpeta):
    r = {}
    for e in ET.parse(RES / carpeta / "textos.xml").getroot():
        if e.tag == "string":
            r[e.get("name")] = "".join(e.itertext())
        elif e.tag == "plurals":
            for i in e:
                if i.get("quantity") in ("one", "other"):
                    r[e.get("name") + ("_1" if i.get("quantity") == "one" else "")] = "".join(i.itertext())
    return r


def limpio(s):
    s = re.sub(r"\\([\'\"@?])", r"\1", s).replace("\\n", "\n")
    if len(s) > 1 and s[0] == s[-1] == '"':
        s = s[1:-1]
    # %s es de char en mingw y de wchar_t en Windows; %ls, de wchar_t en los dos. Las posiciones no hacen falta: van en orden
    pos = [int(x) for x in re.findall(r"%(\d)\$", s)]
    if pos != sorted(pos):
        raise SystemExit(f"argumentos en otro orden: {s}")
    s = re.sub(r"%(?:\d\$)?s", "%ls", re.sub(r"%\d\$d", "%d", s))
    return s


def c(s):
    return 'L"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def textos():
    es, en = leer("values-es"), leer("values")
    for k in es:
        en.setdefault(k, es[k])
    v = {k: (limpio(es.get(k, en[k])), limpio(en[k])) for k in en if k not in FUERA}
    v.update({k: (limpio(a), limpio(b)) for k, (a, b) in PROPIOS.items()})
    return "/* De android/res, con windows/textos.py: no se toca a mano */\n" + "".join(
        f"T({k}, {c(a)}, {c(b)})\n" for k, (a, b) in v.items())


def iconos():
    r = "/* De android/res/drawable, con windows/textos.py. Trazados de SVG en un cuadro de 24 x 24 */\n"
    for f in sorted((RES / "drawable").glob("ic_*.xml")):
        x = ET.parse(f).getroot()
        partes = []
        for p in x.iter("path"):
            t, lleno = p.get(A + "pathData"), p.get(A + "fillColor")
            trazo = p.get(A + "strokeColor") is not None
            if lleno in ("#00000000", "@android:color/transparent"):
                lleno = None
            partes.append(("F" if lleno else "") + ("S" if trazo else "") + " " + t)
        r += f"I({f.stem[3:]}, {chr(34)}{'|'.join(partes)}{chr(34)})\n"
    return r


def main():
    mal = 0
    for nombre, texto in (("letreros.inc", textos()), ("iconos.inc", iconos())):
        f = AQUI / "fuente" / nombre
        if "--mirar" in sys.argv:
            if not f.exists() or f.read_text("utf-8") != texto:
                print(f"{f.name} no está al día: python windows/textos.py")
                mal = 1
        else:
            f.write_text(texto, "utf-8", newline="\n")
    return mal


sys.exit(main())
