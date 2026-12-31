# SPDX-License-Identifier: AGPL-3.0-only
"""Corpus sintético pequeño y reproducible para el visor. No exige módulos externos."""
from pathlib import Path
import math
import argparse
import zlib

def generar(destino, n, a4):
    objetos = [b''] * 14
    def poner(indice, texto):
        while len(objetos) < indice:
            objetos.append(b'')
        objetos[indice - 1] = texto.encode('latin1') if isinstance(texto, str) else texto
    def flujo(datos, atributos=''):
        if isinstance(datos, str):
            datos = datos.encode('latin1')
        datos = zlib.compress(datos)
        return (f'<< {atributos} /Filter /FlateDecode /Length {len(datos)} >>\nstream\n'.encode()
                + datos + b'\nendstream')

    paginas = [15 + 2*i for i in range(n)]
    poner(1, '<< /Type /Catalog /Pages 2 0 R /Outlines 5 0 R /AcroForm << /Fields [11 0 R 12 0 R] /DR << /Font << /F1 3 0 R >> >> /DA (/F1 11 Tf 0 g) >> >>')
    poner(2, f'<< /Type /Pages /Count {n} /Kids [' + ' '.join(f'{i} 0 R' for i in paginas) + '] >>')
    poner(3, '<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>')
    poner(4, '<< /Title (Atlas de mareas) /Author (Kripta Studios) /Subject (Pruebas del lector) >>')
    poner(5, '<< /Type /Outlines /First 6 0 R /Last 7 0 R /Count 2 >>')
    poner(6, '<< /Title (Costa norte) /Parent 5 0 R /Dest [15 0 R /Fit] /Next 7 0 R >>')
    poner(7, f'<< /Title (Puertos) /Parent 5 0 R /Dest [{paginas[-1]} 0 R /Fit] /Prev 6 0 R >>')
    poner(8, f'<< /Type /Annot /Subtype /Link /Rect [48 40 170 62] /Dest [{paginas[-1]} 0 R /Fit] >>')
    poner(9, '<< /Type /Annot /Subtype /Link /Rect [385 40 550 62] /A << /S /URI /URI (https://github.com/Kripta-Studios/KriptaPDF) >> >>')
    poner(10, '<< /Type /Annot /Subtype /Text /Rect [505 688 526 710] /T (Cartografia) /Contents (Verificar la pleamar.) >>')
    poner(11, '<< /Type /Annot /Subtype /Widget /FT /Tx /Rect [50 95 310 124] /T (Puerto) /V (A Coruna) /DA (/F1 11 Tf 0 g) /P 15 0 R >>')
    poner(12, '<< /Type /Annot /Subtype /Widget /FT /Btn /Rect [328 95 353 120] /T (Revisado) /V /Off /AS /Off /P 15 0 R >>')
    foto = bytes(c for y in range(256) for x in range(384)
                 for c in ((33 + x // 3) % 256, (74 + y // 2) % 256, int(158 + 30*math.cos(x/13+y/9))))
    poner(13, flujo(foto, '/Type /XObject /Subtype /Image /Width 384 /Height 256 /ColorSpace /DeviceRGB /BitsPerComponent 8 /Interpolate true'))
    poner(14, flujo('0.035 0.41 0.46 rg 0 0 20 8 re f 0.94 0.48 0.22 rg 8 8 12 12 re f', '/Type /XObject /Subtype /Form /BBox [0 0 20 20] /Resources << >>'))
    tamano = '595 842' if a4 else '600 800'
    for i, p in enumerate(paginas):
        angulo = (i // 3 % 4) * 90
        extras = '/Annots [8 0 R 9 0 R 10 0 R 11 0 R 12 0 R]' if i == 0 else ''
        poner(p, f'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {tamano}] /Rotate {angulo} /Resources << /Font << /F1 3 0 R >> /XObject << /F 14 0 R /I 13 0 R >> >> /Contents {p+1} 0 R {extras} >>')
        ops = ['q 1 0 0 1 50 732 cm /F Do Q',
               '0.04 0.18 0.23 rg BT /F1 11 Tf 84 737 Td (CUADERNOS DEL ATLANTICO     /     2026) Tj ET',
               f'BT /F1 11 Tf 520 737 Td ({i+1:02d}) Tj ET',
               'BT /F1 34 Tf 50 669 Td (Atlas de mareas) Tj ET',
               '0.035 0.41 0.46 rg BT /F1 14 Tf 50 637 Td (Costa norte   /   Puerto y horizonte) Tj ET',
               '0.05 0.19 0.24 rg',
               'BT /F1 12 Tf 50 48 Td (Ir al ultimo puerto) Tj ET',
               'BT /F1 12 Tf 400 48 Td (KriptaPDF en GitHub) Tj ET']
        if i % 3 == 0:
            ops.extend(f'BT /F1 11 Tf 50 {598-j*18} Td ({j+1:02d}   La marea sube en el puerto. El faro permanece encendido junto al mar.) Tj ET' for j in range(24))
        elif i % 3 == 1:
            ops.append('0.55 w')
            for j in range(175):
                a = j / 174
                ops.append(f'{0.05+a*.6:.4f} {0.25+a*.3:.4f} 0.47 RG 50 {140+2*j} m 200 {500-1.6*j:.2f} 300 {70+j} 550 {600-1.8*j:.2f} c S')
        else:
            ops.append('q 500 0 0 390 50 203 cm /I Do Q')
        poner(p + 1, flujo('\n'.join(ops) + '\n'))
    pdf = bytearray(b'%PDF-1.7\n%\xe2\xe3\xcf\xd3\n')
    offsets = []
    for i, o in enumerate(objetos, 1):
        offsets.append(len(pdf))
        pdf += f'{i} 0 obj\n'.encode() + o + b'\nendobj\n'
    xref = len(pdf)
    pdf += f'xref\n0 {len(objetos)+1}\n0000000000 65535 f \n'.encode()
    for pos in offsets:
        pdf += f'{pos:010} 00000 n \n'.encode()
    pdf += f'trailer\n<< /Size {len(objetos)+1} /Root 1 0 R /Info 4 0 R >>\nstartxref\n{xref}\n%%EOF\n'.encode()
    with destino.open('xb') as salida:
        salida.write(pdf)

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destino', type=Path)
    parser.add_argument('--paginas', type=int, default=20)
    parser.add_argument('--a4', action='store_true', help='Usar páginas de 595 × 842 puntos')
    args = parser.parse_args()
    if args.paginas < 1:
        parser.error('El documento debe tener al menos una página.')
    if args.destino.exists():
        parser.error('Ya existe el fichero de destino.')
    generar(args.destino, args.paginas, args.a4)
