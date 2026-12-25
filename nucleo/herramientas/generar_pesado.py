#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""PDF pesados para medir: generar_pesado.py salida.pdf [páginas]. Con 16 páginas ocupa unos 170 MB, y siempre sale igual.

Imita un cartel exportado de un programa de diseño: páginas de 1080 x 1920, cada una con sus fotos a mucha más
resolución de la que se ve, una con máscara y otra con paleta, y bastante dibujo vectorial encima. Las fotos se
comprimen con una ventana de 4 KiB, como hacen esos programas."""
import random
import sys
import zlib

ANCHO, ALTO = 1080, 1920


def flujo(datos, atributos=''):
    c = zlib.compressobj(6, zlib.DEFLATED, 12)
    datos = c.compress(datos) + c.flush()
    return f'<< {atributos} /Filter /FlateDecode /Length {len(datos)} >>\nstream\n'.encode() + datos + b'\nendstream'


def foto(azar, w, h, canales, ruido=16):
    """Un degradado con grano: ni se comprime en nada ni es ruido puro."""
    filas = []
    for y in range(h):
        base = 40 + 160 * y // h
        tabla = bytes(min(255, base + b * ruido // 256) for b in range(256))
        filas.append(azar.randbytes(w * canales).translate(tabla))
    return b''.join(filas)


def imagen(azar, w, h, espacio, canales, mas=''):
    datos = foto(azar, w, h, canales)
    return flujo(datos, f'/Type /XObject /Subtype /Image /Width {w} /Height {h} /BitsPerComponent 8 /ColorSpace {espacio} {mas}')


def dibujo(azar, trazos):
    """Las dos fotos y, encima, curvas rellenas y líneas."""
    ops = [f'q {ANCHO} 0 0 {ALTO} 0 0 cm /Fondo Do Q', 'q 700 0 0 900 190 500 cm /Recorte Do Q', 'q 400 0 0 300 60 80 cm /Paleta Do Q']
    for i in range(trazos):
        x, y = azar.uniform(0, ANCHO), azar.uniform(0, ALTO)
        p = ' '.join(f'{c + azar.uniform(-60, 60):.3f}' for c in (x, y) * 3)
        color = ' '.join(f'{azar.random():.3f}' for _ in range(3))
        ops.append(f'{color} rg {x:.3f} {y:.3f} m {p} c h f' if i % 3 else f'{color} RG {azar.uniform(.3, 4):.2f} w {x:.3f} {y:.3f} m {p} c S')
    return '\n'.join(ops).encode()


def main():
    if not 2 <= len(sys.argv) <= 3:
        sys.exit(__doc__)
    n, azar = int(sys.argv[2]) if len(sys.argv) > 2 else 16, random.Random(20261225)
    por = 6 # objetos de cada página: página, contenido, fondo, recorte, máscara y paleta
    donde = []
    with open(sys.argv[1], 'wb') as f:
        def poner(cuerpo):
            donde.append(f.tell())
            f.write(f'{len(donde)} 0 obj\n'.encode() + (cuerpo if isinstance(cuerpo, bytes) else cuerpo.encode()) + b'\nendobj\n')
        f.write(b'%PDF-1.7\n%\xe2\xe3\xcf\xd3\n')
        poner('<< /Type /Catalog /Pages 2 0 R >>')
        poner(f'<< /Type /Pages /Count {n} /Kids [' + ' '.join(f'{3 + i * por} 0 R' for i in range(n)) + '] >>')
        for i in range(n):
            o = 3 + i * por
            poner(f'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {ANCHO} {ALTO}] /Contents {o + 1} 0 R '
                  f'/Resources << /XObject << /Fondo {o + 2} 0 R /Recorte {o + 3} 0 R /Paleta {o + 5} 0 R >> >> >>')
            poner(flujo(dibujo(azar, 600 if i % 2 else 2500)))
            poner(imagen(azar, 1555, 2712, '/DeviceRGB', 3))
            poner(imagen(azar, 1000, 1286, '/DeviceRGB', 3, f'/SMask {o + 4} 0 R'))
            poner(imagen(azar, 1000, 1286, '/DeviceGray', 1))
            paleta = ''.join(f'{v:02x}{(v * 7) % 256:02x}{255 - v:02x}' for v in range(256))
            poner(imagen(azar, 1200, 900, f'[/Indexed /DeviceRGB 255 <{paleta}>]', 1, '/Decode [0 255]'))
        tabla = f.tell()
        f.write(f'xref\n0 {len(donde) + 1}\n0000000000 65535 f \n'.encode() + b''.join(f'{d:010d} 00000 n \n'.encode() for d in donde))
        f.write(f'trailer\n<< /Size {len(donde) + 1} /Root 1 0 R >>\nstartxref\n{tabla}\n%%EOF\n'.encode())


main()
