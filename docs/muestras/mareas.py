# SPDX-License-Identifier: AGPL-3.0-only
"""Cuaderno ficticio de demostración. Regeneración opcional con ReportLab."""
import math
from pathlib import Path
from reportlab.lib.colors import HexColor
from reportlab.pdfgen.canvas import Canvas

PAPEL, TINTA, TEJA, MAR = "#faf7ef", "#103e48", "#b44129", "#06746e"
NOCHE, OLA, AGUA, NIEBLA = "#102f40", "#198f8a", "#78c2af", "#dcebe1"
SOL, FARO, LINEA, BLANCO = "#ffc05e", "#eb6243", "#bfd3c8", "#fffdf3"
R, B, I = "Helvetica", "Helvetica-Bold", "Times-Italic"
W, H = 600, 800
TITULOS = ["Atlas de mareas", "Índice", "Un día en la ría", "Pleamar y bajamar",
           "Plano del estuario", "Seis jornadas", "Desde el muelle", "Ficha de campo"]


def generar(destino):
    c = Canvas(str(destino), pagesize=(W, H), pageCompression=1, invariant=1)
    c.setTitle(TITULOS[0])
    c.setAuthor("Kripta Studios")
    c.setSubject("Cuaderno ilustrado de ejemplo. Lugares y datos ficticios.")

    def letras(x, y, s, tam=12, fuente=R, color=TINTA, derecha=False):
        assert c.stringWidth(s, fuente, tam) <= (x if derecha else W-x), s
        c.setFillColor(HexColor(color))
        c.setFont(fuente, tam)
        (c.drawRightString if derecha else c.drawString)(x, y, s)

    def caja(x, y, w, h, color):
        c.setFillColor(HexColor(color))
        c.rect(x, y, w, h, stroke=0, fill=1)

    def linea(x, y, a, b, color=LINEA, peso=1):
        c.setStrokeColor(HexColor(color))
        c.setLineWidth(peso)
        c.line(x, y, a, b)

    def disco(x, y, r, color):
        c.setFillColor(HexColor(color))
        c.circle(x, y, r, fill=1, stroke=0)

    def forma(puntos, color, grosor=0):
        p = c.beginPath()
        p.moveTo(*puntos[0])
        for punto in puntos[1:]:
            p.lineTo(*punto)
        if grosor:
            c.setStrokeColor(HexColor(color))
            c.setLineWidth(grosor)
        else:
            c.setFillColor(HexColor(color))
            p.close()
        c.drawPath(p, fill=not grosor, stroke=bool(grosor))

    def enlace(n, x0, y0, x1, y1):
        c.linkRect("", f"p{n}", (x0, y0, x1, y1), relative=0, thickness=0)

    def pagina(n, seccion):
        c.bookmarkPage(f"p{n}")
        c.addOutlineEntry(TITULOS[n-1], f"p{n}", level=0)
        caja(0, 0, W, H, PAPEL)
        for k, alto in enumerate([8, 15, 23]):
            caja(44+8*k, 741, 5, alto, [MAR, OLA, FARO][k])
        letras(79, 744, "CUADERNOS DEL ATLÁNTICO", 10, B)
        letras(556, 744, seccion.upper(), 10, B, TEJA, True)
        linea(44, 723, 556, 723)
        linea(44, 69, 556, 69)
        letras(44, 42, "Ría de Lúa    /    Datos simulados", 10, R, MAR)
        letras(469, 42, "Índice" if n != 2 else "Portada", 10, B, MAR, True)
        enlace(1 if n == 2 else 2, 420, 33, 480, 59)
        letras(556, 42, f"{n:02d}   /   08", 10, B, TINTA, True)

    def titulo(n, bajada):
        letras(42, 656, TITULOS[n-1], 40, B)
        letras(44, 619, bajada, 18, I, MAR)

    def paisaje(x, y, w, h, alto, noche=False):
        c.saveState()
        c.translate(x, y)
        c.scale(w/512, h/370)
        clip = c.beginPath()
        clip.rect(0, 0, 512, 370)
        c.clipPath(clip, stroke=0)
        caja(0, 0, 512, 370, NOCHE if noche else "#cfe5db")
        disco(361, 263 if noche else 236, 62, BLANCO if noche else SOL)
        for k in range(3):
            a = 163 + 44*k
            b = (236 if noche else 278) + 16*(k % 2)
            forma([(a-11, b+5), (a, b), (a+10, b+8)], NIEBLA if noche else TINTA, 2)
        forma([(146, 117), (278, 164), (332, 155), (421, 202), (462, 197),
               (520, 236), (520, 60), (146, 60)], "#255967" if noche else "#78b2a1")
        caja(0, 0, 512, alto, MAR if noche else OLA)
        for j in range(9):
            b = alto - j*7-4
            a = 323 + 11*math.sin(1.7*j)
            linea(a, b, a + 81 - 6*j, b, BLANCO if noche else "#ffe19c", 2)
        forma([(-8, 229), (31, 220), (68, 210), (102, 211), (147, 195),
               (161, 168), (206, 154), (249, 114), (272, 100), (196, 60),
               (95, 31), (0, 38)], TINTA if noche else "#255865")
        forma([(98, 206), (106, 291), (127, 291), (135, 206)], BLANCO)
        forma([(121, 290), (127, 290), (135, 206), (125, 206)], "#b9d1c6")
        forma([(102, 248), (104, 267), (130, 267), (132, 248)], FARO)
        caja(110, 206, 10, 20, NOCHE)
        caja(101, 287, 31, 5, NOCHE)
        caja(106, 292, 21, 14, FARO)
        caja(110, 294, 13, 10, SOL)
        forma([(101, 306), (116, 318), (132, 306)], TEJA)
        linea(116, 316, 116, 325, NOCHE, 2)
        if noche:
            forma([(126, 297), (305, 278), (305, 309), (126, 302)], "#afc9b9")
        forma([(-10, 210), (42, 191), (80, 196), (131, 167), (151, 129),
               (184, 116), (228, 87), (0, 13)], NOCHE)
        for j in range(5):
            s = [(u, 76-19*j + 16*math.cos(u/81 + .56*j) + u*.038) for u in range(-4, 522, 4)]
            forma(s + [(520,-40),(-6,-40)], [AGUA, MAR, "#196571", TINTA, NOCHE][j])
            if j < 3:
                forma(s, NIEBLA, 1.5)
        for k in range(4):
            a = 435 + 56*math.sin(k*1.72)
            b = alto - k*11 - 10
            linea(a, b, a+24, b, NIEBLA, 1)
        c.restoreState()

    pagina(1, "Cuaderno 01")
    letras(41, 640, TITULOS[0], 59, B)
    letras(44, 594, "Cuaderno de la ría de Lúa", 25, I, MAR)
    paisaje(44, 174, 512, 370, 147)
    letras(44, 129, "UNA COSTA IMAGINARIA", 11, B, TEJA)
    letras(556, 129, "Faro, muelle e islote", 13, R, TINTA, True)
    enlace(2, 44, 174, 556, 544)
    c.showPage()

    pagina(2, "Recorrido")
    titulo(2, "Pulsa el nombre de una sección para abrirla.")
    for j, nombre in enumerate(TITULOS[2:]):
        y = 538 - j*76
        letras(44, y, f"{j+3:02d}", 18, B, TEJA)
        letras(110, y, nombre, 21, B)
        letras(555, y, ["Curva", "Paisaje", "Mapa", "Tabla", "Relato", "Formulario"][j], 13, R, MAR, True)
        linea(44, y-24, 556, y-24)
        enlace(j+3, 44, y-22, 556, y+34)
    c.showPage()

    pagina(3, "Observación")
    titulo(3, "La altura del agua en el muelle a lo largo de 24 horas.")
    letras(44, 554, "NIVEL DEL AGUA", 11, B, TEJA)
    letras(556, 554, "Metros sobre la marca del muelle", 11, R, MAR, True)
    caja(82, 244, 474, 264, NIEBLA)
    for j in range(5):
        y = 244+66*j
        linea(82, y, 556, y, "#aecfc0")
        letras(70, y-4, str(j), 11, B, MAR, True)
    for j in range(5):
        x = 82+118.5*j
        linea(x, 244, x, 508, "#bddacc")
        letras(x-14, 221, f"{j*6:02d} h", 11, R)
    def altura(t):
        return 2.05 + 1.24*math.cos(2*math.pi*(t-5)/12.5) + .21*math.cos(2*math.pi*(t-5)/25)
    curva = [(82+474*i/240, 244+66*altura(i/10)) for i in range(241)]
    forma(curva + [(556,244),(82,244)], AGUA)
    forma(curva, MAR, 3)
    for t in (5, 17.5):
        x = 82+474*t/24
        y = 244+66*altura(t)
        disco(x, y, 6, PAPEL)
        disco(x, y, 4, TEJA)
        letras(x-14, y+14, f"{altura(t):.1f} m".replace(".", ","), 11, B, TEJA)
    letras(44, 159, "Dos máximos, dos mínimos", 18, B)
    letras(44, 130, "En este ejemplo el primer máximo llega a las cinco de la mañana.", 13)
    letras(44, 109, "Por la tarde, el agua queda unos cuarenta centímetros por debajo.", 13)
    c.showPage()

    pagina(4, "Paisaje")
    titulo(4, "La misma vista desde el embarcadero, a dos horas distintas.")
    for j, (alto, tono, nombre, momento) in enumerate([(172, False, "Agua alta", "Mañana"),
                                                        (108, True, "Agua baja", "Noche")]):
        y = 363 - j*261
        paisaje(44, y, 314, 227, alto, tono)
        letras(381, y+182, momento.upper(), 10, B, TEJA)
        letras(381, y+149, nombre, 21, B)
        for k, s in enumerate((["El sol se refleja", "entre la punta del", "faro y el muelle."],
                                ["La luz del faro", "barre el fondo", "del estuario."])[j]):
            letras(381, y+108-22*k, s, 15, R, MAR)
    c.showPage()

    pagina(5, "Lugares")
    titulo(5, "Tres puntos de observación alrededor del canal.")
    caja(44, 185, 512, 390, "#c8e6e3")
    for x in range(108, 556, 64):
        linea(x, 185, x, 575, "#adcfcc", .7)
    for y in range(250, 575, 65):
        linea(44, y, 556, y, "#adcfcc", .7)
    oeste = [(44, 575), (207,575), (159, 528), (173, 477), (139,435), (194,405),
             (244,401), (269, 373), (194, 340), (126, 330), (108, 292), (44,267)]
    este = [(556,185), (556, 575), (478,575), (459,532), (401, 495), (389,441),
            (472,393), (468,330), (408,311), (341, 314), (288,257), (221,246), (162,185)]
    isla = [(261,484), (310,504), (337, 484), (302,450), (275,463)]
    for costa in (oeste, este, isla):
        forma(costa, "#f2e6c6")
        forma(costa + [costa[0]] if costa is isla else costa, MAR, 1.5)
    linea(415, 420, 374, 400, TINTA, 7)
    for x, y, etiqueta, tx, ty in [(216,382,"Faro",152,379), (373,400,"Muelle",388,373),
                                   (304,470,"Islote",274,523)]:
        disco(x, y, 9, BLANCO)
        disco(x, y, 5, TEJA)
        letras(tx, ty, etiqueta, 14, B)
    letras(70, 212, "Mar abierto", 16, I, MAR)
    linea(509, 221, 509, 258, TINTA, 1.5)
    forma([(503,249),(509,265),(515,249)], TINTA)
    letras(505, 273, "N", 12, B)
    letras(44, 139, "Boceto sin escala", 16, B)
    letras(44, 111, "Los nombres y el trazado son ficticios. El plano solo ilustra este cuaderno.", 13)
    c.showPage()

    pagina(6, "Registro")
    titulo(6, "Alturas máximas y mínimas anotadas en el mismo punto.")
    letras(44, 554, "DÍA", 10, B, TEJA)
    letras(184, 554, "MÍNIMA", 10, B, TEJA, True)
    letras(286, 554, "MÁXIMA", 10, B, TEJA, True)
    letras(327, 554, "DIFERENCIA", 10, B, TEJA)
    for j, (baja, alta) in enumerate([(1.2,2.4),(.9,2.9),(.6,3.3),(.4,3.5),(.7,3.2),(1.0,2.8)]):
        y = 508-j*58
        linea(44, y+27, 556, y+27)
        letras(44, y-7, f"0{j+1}", 14, B)
        for x, medida in [(184,baja),(286,alta)]:
            letras(x, y-7, f"{medida:.1f} m".replace(".", ","), 14, R, TINTA, True)
        caja(328, y-8, 151, 11, NIEBLA)
        caja(328, y-8, (alta-baja)*46, 11, TEJA if j==3 else OLA)
        letras(556, y-7, f"{alta-baja:.1f} m".replace(".", ","), 14, B, TINTA, True)
    linea(44, 189, 556, 189)
    letras(44, 139, "El cuarto día", 16, B)
    letras(44, 109, "La diferencia entre la marca más baja y la más alta alcanzó 3,1 metros.", 13)
    c.showPage()

    pagina(7, "Diario")
    titulo(7, "Notas de una tarde de diciembre.")
    letras(44, 549, "I", 18, B, TEJA)
    textos = [
        ["La marea bajó mientras comíamos. Cuando regresamos al muelle,",
         "el último peldaño de la escalera ya estaba seco. En la pared",
         "de piedra quedaba una franja oscura a la altura de los hombros."],
        ["Al otro lado del canal, dos cormoranes se habían posado",
         "sobre una roca que por la mañana apenas asomaba. Los vimos",
         "abrir las alas y girarse de espaldas al viento."],
        ["Antes de irnos, Julia trazó una raya en el cuaderno. Anotó",
         "la altura del agua y dibujó al lado los dos pájaros. Al pasar",
         "la hoja descubrimos que nos quedaba una ficha en blanco."]]
    for j, parrafo in enumerate(textos):
        if j: letras(44, 549-135*j, "I"*(j+1), 18, B, TEJA)
        for k, s in enumerate(parrafo):
            letras(81, 549-135*j-26*k, s, 15, R)
    abrir = "Abrir la ficha de campo"
    fin = 81 + c.stringWidth(abrir, B, 15)
    letras(81, 133, abrir, 15, B, MAR)
    linea(81, 127, fin, 127, MAR)
    enlace(8, 77, 120, fin+6, 150)
    c.showPage()

    pagina(8, "Anotaciones")
    titulo(8, "Completa los campos y guarda una copia del cuaderno.")
    formulario = c.acroForm
    def campo(nombre, x, y, w, h, valor="", varias=False):
        letras(x, y+h+14, nombre, 13, B)
        formulario.textfield(name=nombre, tooltip=nombre, value=valor, x=x, y=y, width=w, height=h,
            fontName=R, fontSize=13, textColor=HexColor(TINTA), borderColor=HexColor(MAR),
            fillColor=HexColor(BLANCO), borderWidth=1, fieldFlags="multiline" if varias else "",
            forceBorder=True, maxlen=500 if varias else 42)
    campo("Lugar", 44, 496, 304, 34, "Muelle de Lúa")
    campo("Fecha", 368, 496, 188, 34)
    campo("Altura del agua en metros", 44, 402, 212, 34)
    formulario.checkbox(name="Cielo despejado", tooltip="Cielo despejado", x=288, y=409, size=20,
        buttonStyle="check", checked=False, borderColor=HexColor(MAR), fillColor=HexColor(BLANCO),
        textColor=HexColor(MAR), borderWidth=1)
    letras(320, 414, "Cielo despejado", 13, B)
    campo("Observaciones", 44, 167, 512, 164, varias=True)
    letras(44, 116, "Nombre del cuaderno", 12, I, MAR)
    letras(556, 116, "Atlas de mareas", 12, B, TINTA, True)
    c.showPage()
    c.save()


if __name__ == "__main__":
    generar(Path(__file__).with_name("mareas.pdf"))
