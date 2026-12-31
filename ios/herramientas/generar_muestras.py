#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""PDF para comprobar que en iOS se dibuja lo mismo: generar_muestras.py CARPETA. Siempre salen iguales.

Llevan lo que el motor resuelve de otra manera donde no hay memoria ejecutable (funciones de PostScript, cortas y largas) y lo
que depende del sistema: letras que no van en el PDF, degradados, transparencias, tramas y fotos."""
import random
import sys
import zlib
from pathlib import Path

LADO = 400
TRAMPA = ' 1 index 4096 mul sin 1 index 4096 mul sin mul 0.999 gt { 3 2 roll 0.5 add 3 1 roll } if'


def flujo(atributos, datos):
    datos = datos if isinstance(datos, bytes) else datos.encode('latin-1')
    return f'<< {atributos} /Length {len(datos)} >>\nstream\n'.encode() + datos + b'\nendstream'


def pdf(ruta, paginas, comunes):
    """`paginas`: contenidos. `comunes`: recursos, y objetos desde el 10."""
    recursos, objetos = comunes
    todos = {1: b'<< /Type /Catalog /Pages 2 0 R >>'}
    hijos = []
    for i, c in enumerate(paginas):
        n = 100 + 2 * i
        hijos.append(f'{n} 0 R')
        todos[n] = f'<< /Type /Page /Parent 2 0 R /Contents {n + 1} 0 R >>'.encode()
        todos[n + 1] = flujo('', c)
    todos[2] = (f'<< /Type /Pages /Kids [{" ".join(hijos)}] /Count {len(hijos)} /MediaBox [0 0 {LADO} {LADO}] '
                f'/Resources << {recursos} >> >>').encode()
    for i, o in enumerate(objetos):
        todos[10 + i] = o if isinstance(o, bytes) else o.encode()
    s, sitio = bytearray(b'%PDF-1.7\n'), {}
    for n in sorted(todos):
        sitio[n] = len(s)
        s += f'{n} 0 obj\n'.encode() + todos[n] + b'\nendobj\n'
    tabla, k = len(s), max(todos) + 1
    s += f'xref\n0 {k}\n0000000000 65535 f \n'.encode()
    for n in range(1, k):
        s += f'{sitio[n]:010} 00000 n \n'.encode() if n in sitio else b'0000000000 00000 f \n'
    s += f'trailer\n<< /Size {k} /Root 1 0 R >>\nstartxref\n{tabla}\n%%EOF\n'.encode()
    ruta.write_bytes(s)


def fractal(vueltas):
    """Mandelbrot sin saltos: cx cy -> r g b según las vueltas que aguanta. En la pila, cx cy x y n."""
    # x' = x2 - y2 + cx, y' = 2xy + cy, sin pasar de 4 para que no se disparen; n sube mientras siga cerca
    vuelta = ('3 1 roll 2 copy mul 2 mul 4 index add '               # cx cy n x y y'
              '3 1 roll dup mul exch dup mul exch sub 4 index add '  # cx cy n y' x'
              'dup abs 4 gt { pop 4 } if exch dup abs 4 gt { pop 4 } if '  # cx cy n x' y'
              '2 copy dup mul exch dup mul add 4 lt { 3 -1 roll 1 add } { 3 -1 roll } ifelse ')
    return ('{ 2 copy 0 ' + vuelta * vueltas +
            f'{vueltas} div 5 1 roll pop pop pop pop dup dup mul exch dup 1 exch sub }}')


def orbita(vueltas, trampa=''):
    """Lo mismo escrito como lo reconoce el motor, que en macOS y Linux compila estas vueltas a código. En la pila, cx cy n x y."""
    vuelta = (' 2 copy dup mul exch dup mul add 4 lt { 2 copy mul 2 mul 3 1 roll dup mul exch dup mul exch sub 4 index add '
              'exch 3 index add 3 2 roll 1 add 3 1 roll } if' + trampa)
    return '{ 0 0 0' + vuelta * vueltas + f' pop pop {vueltas} div 3 1 roll pop pop dup dup mul exch dup 1 exch sub }}'


def funciones(ruta):
    ondas = '{ 2 copy mul 360 mul sin 1 add 2 div 3 1 roll 2 copy add 720 mul cos abs 3 1 roll sub 90 mul sin abs }'
    raices = '{ 2 copy dup mul exch dup mul add sqrt dup 1 gt { pop 1 } if 3 1 roll atan 360 div exch 1 index 0.5 lt { 1 exch sub } if 1 index 0.3 exp }'
    enteros = '{ 97 mul cvi exch 89 mul cvi 2 copy xor 16 mod 15 div 3 1 roll 2 copy and 8 bitshift 255 mod 254 div 3 1 roll add 7 idiv 11 mod 10 div }'
    caso = [(fractal(6), '-2 1 -1.5 1.5'), (fractal(40), '-2 1 -1.5 1.5'), (ondas, '0 1 0 1'), (raices, '0.01 1 0.01 1'), (enteros, '0 1 0 1'),
            (orbita(200), '-2 1 -1.5 1.5'), (orbita(120, TRAMPA), '-0.8 -0.7 0.05 0.15')]
    objetos, sombras, paginas = [], '', []
    for i, (f, d) in enumerate(caso):
        x0, x1, y0, y1 = map(float, d.split())
        a, b = LADO / (x1 - x0), LADO / (y1 - y0)
        objetos.append(flujo(f'/FunctionType 4 /Domain [{d}] /Range [0 1 0 1 0 1]', f))
        objetos.append(f'<< /ShadingType 1 /ColorSpace /DeviceRGB /Domain [{d}] /Matrix [{a:.6f} 0 0 {b:.6f} {-x0 * a:.6f} {-y0 * b:.6f}] /Function {10 + 2 * i} 0 R >>')
        sombras += f'/S{i} {11 + 2 * i} 0 R '
        paginas.append(f'/S{i} sh')
    n = 10 + len(objetos)
    objetos.append(flujo('/FunctionType 4 /Domain [0 1] /Range [0 1 0 1 0 1 0 1]', '{ dup 0.8 mul exch dup dup mul exch 0.3 mul 0.1 }'))
    objetos.append(f'[/Separation /Tinta /DeviceCMYK {n} 0 R]')
    objetos.append(f'<< /ShadingType 2 /ColorSpace {n + 1} 0 R /Coords [0 0 400 300] /Extend [true true] /Function << /FunctionType 2 /Domain [0 1] /C0 [0] /C1 [1] /N 1.7 >> >>')
    sombras += f'/T {n + 2} 0 R '
    paginas.append('/T sh ' + ' '.join(f'/Tinta cs {i / 20:.2f} scn {20 + 18 * i} 40 14 200 re f' for i in range(20)))
    pdf(ruta, paginas, (f'/Shading << {sombras} >> /ColorSpace << /Tinta {n + 1} 0 R >>', objetos))


def letras(ruta):
    tipos = ['Helvetica', 'Helvetica-Bold', 'Helvetica-Oblique', 'Helvetica-BoldOblique', 'Times-Roman', 'Times-Bold', 'Times-Italic', 'Times-BoldItalic',
             'Courier', 'Courier-Bold', 'Courier-Oblique', 'Courier-BoldOblique', 'Symbol', 'ZapfDingbats', 'Arial', 'TimesNewRoman']
    fuentes = ' '.join(f'/F{i} << /Type /Font /Subtype /Type1 /BaseFont /{t} ' + ('' if t in ('Symbol', 'ZapfDingbats') else '/Encoding /WinAnsiEncoding ') + '>>' for i, t in enumerate(tipos))
    una = ''.join(f'BT /F{i} 15 Tf 14 {380 - 24 * i} Td (Murci\\351lago veloz, 1234567890 \\(AVATAR\\) fi) Tj ET\n' for i in range(len(tipos)))
    dos = ''.join(f'BT /F{i % 16} {5 + i % 9 * 7} Tf 1 0 {0.02 * i:.2f} 1 {9 + i * 37 % 300} {i * 53 % 380} Tm {i % 3} Tr {i % 10 / 10} {i % 7 / 7:.3f} 0.4 rg (Ag\\361) Tj ET\n' for i in range(60))
    pdf(ruta, [una, dos], (f'/Font << {fuentes} >>', []))


def mezclas(ruta):
    azar = random.Random(7)
    w, h = 160, 120
    foto = bytes(min(255, (x * 255 // w + 40 * c + azar.randrange(24)) % 256) for y in range(h) for x in range(w) for c in range(3))
    velo = bytes((x + 2 * y) * 255 // (w + 2 * h) for y in range(h) for x in range(w))
    objetos = [
        flujo(f'/Type /XObject /Subtype /Image /Width {w} /Height {h} /BitsPerComponent 8 /ColorSpace /DeviceRGB /SMask 11 0 R /Filter /FlateDecode', zlib.compress(foto, 9)),
        flujo(f'/Type /XObject /Subtype /Image /Width {w} /Height {h} /BitsPerComponent 8 /ColorSpace /DeviceGray /Filter /FlateDecode', zlib.compress(velo, 9)),
        flujo('/Type /XObject /Subtype /Form /BBox [0 0 100 100] /Group << /S /Transparency /I true /K true >> /Resources << /ExtGState << /G << /ca 0.5 /BM /Multiply >> >> >>',
              '/G gs 1 0 0 rg 0 0 70 70 re f 0 0.6 1 rg 50 50 45 0 360 re 30 30 60 60 re f 1 0.8 0 rg 10 50 m 90 60 60 95 20 90 c f'),
        flujo('/PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 12 12] /XStep 12.5 /YStep 11.3 /Matrix [0.9 0.2 -0.2 0.9 0 0] /Resources << >>',
              '0.1 0.4 0.4 rg 1 1 5 5 re f 0.9 0.5 0.1 RG 7 7 m 11 11 l S'),
    ]
    modos = ['Normal', 'Multiply', 'Screen', 'Overlay', 'Darken', 'Lighten', 'ColorDodge', 'ColorBurn', 'HardLight', 'SoftLight', 'Difference', 'Exclusion', 'Hue', 'Saturation', 'Color', 'Luminosity']
    estados = ' '.join(f'/M{i} << /BM /{m} /ca 0.8 /CA 0.6 >>' for i, m in enumerate(modos))
    uno = '0.9 0.95 1 rg 0 0 400 400 re f\n'
    for i in range(16):
        x, y = i % 4 * 100, i // 4 * 100
        uno += f'q /M{i} gs 1 0 0 1 {x} {y} cm q 96 0 0 80 2 8 cm /I Do Q /X Do Q\n'
    dos = '/Pattern cs /P scn 20 20 360 200 re f 0 0 0 RG\n'
    for i in range(30):
        dos += f'{0.1 + i * 0.35:.2f} w {i % 3} J {i % 3} j [{i % 5 * 3} {2 + i % 4}] 0 d {20 + i * 12} 230 m {60 + i * 9} {390 - i * 3} {200 - i} 300 {390 - i * 5} {240 + i * 4} c S\n' if i % 5 else f'0 w [] 0 d {i * 13} 225 m {400 - i * 5} 395 l S\n'
    pdf(ruta, [uno, dos], (f'/XObject << /I 10 0 R /X 12 0 R >> /Pattern << /P 13 0 R >> /ExtGState << {estados} >>', objetos))


if __name__ == '__main__':
    c = Path(sys.argv[1])
    c.mkdir(parents=True, exist_ok=True)
    funciones(c / 'funciones.pdf')
    letras(c / 'letras.pdf')
    mezclas(c / 'mezclas.pdf')
