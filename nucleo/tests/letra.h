/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un PDF con U+2E9A, que no es ninguna letra y no está en la fuente de ningún sistema, y una fuente que la tiene. */
#ifndef LETRA_H
#define LETRA_H

#include <stdint.h>

/* Una fuente OpenType con esa letra y ninguna más: un cuadro que llena la caja. */
static const uint8_t CUADRO[] = {
    79, 84, 84, 79, 0, 6, 0, 0, 0, 0, 0, 0, 67, 70, 70, 32, 0, 0, 0, 0, 0, 0, 0, 108,
    0, 0, 0, 62, 99, 109, 97, 112, 0, 0, 0, 0, 0, 0, 0, 172, 0, 0, 0, 40, 104, 101, 97, 100,
    0, 0, 0, 0, 0, 0, 0, 212, 0, 0, 0, 54, 104, 104, 101, 97, 0, 0, 0, 0, 0, 0, 1, 12,
    0, 0, 0, 36, 104, 109, 116, 120, 0, 0, 0, 0, 0, 0, 1, 48, 0, 0, 0, 8, 109, 97, 120, 112,
    0, 0, 0, 0, 0, 0, 1, 56, 0, 0, 0, 6, 1, 0, 4, 4, 0, 1, 1, 1, 2, 75, 0, 1,
    1, 1, 7, 29, 0, 0, 0, 25, 17, 0, 0, 0, 0, 0, 2, 4, 0, 0, 0, 1, 0, 0, 0, 4,
    0, 0, 0, 23, 250, 124, 14, 250, 124, 139, 251, 12, 21, 250, 124, 139, 5, 139, 250, 124, 5, 254, 124, 139,
    5, 14, 0, 0, 0, 0, 0, 1, 0, 3, 0, 10, 0, 0, 0, 12, 0, 12, 0, 0, 0, 0, 0, 28,
    0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 46, 154, 0, 0, 46, 154, 0, 0, 0, 1, 0, 1, 0, 0,
    0, 1, 0, 0, 0, 0, 0, 0, 95, 15, 60, 245, 0, 0, 3, 232, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 56, 3, 232, 3, 132, 0, 0, 0, 8, 0, 2, 0, 0,
    0, 0, 0, 0, 0, 1, 0, 0, 3, 112, 255, 136, 0, 0, 3, 232, 0, 0, 0, 0, 3, 232, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3, 232, 0, 0, 3, 232, 0, 0,
    0, 0, 80, 0, 0, 2, 0, 0,
};
#define LETRA "\xE2\xBA\x9A"

/* Un renglón de tres, con /ToUnicode, y un campo de texto vacío. El CID 575 de Adobe-GB1 es el de una forma vertical. */
#define CMAP "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapType 2 def 1 begincodespacerange <0000> <FFFF> " \
             "endcodespacerange 1 beginbfchar <023F> <2E9A> endbfchar endcmap end end"
#define PAGINA "BT /F 40 Tf 10 100 Td <023F023F023F> Tj ET"
static const char *const OBJ[] = {
    "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [8 0 R] /DA (/Helv 20 Tf 0 g) >> >>",
    "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 200 200] >>",
    "<< /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << /Font << /F 5 0 R >> >> /Annots [8 0 R] >>",
    "<< /Length 46 >>\nstream\n" PAGINA "\nendstream",
    "<< /Type /Font /Subtype /Type0 /BaseFont /SimSun /Encoding /Identity-H /DescendantFonts [6 0 R] /ToUnicode 7 0 R >>",
    "<< /Type /Font /Subtype /CIDFontType0 /BaseFont /SimSun /DW 1000 /CIDSystemInfo << /Registry (Adobe) /Ordering (GB1) /Supplement 2 >> >>",
    "<< /Length 196 >>\nstream\n" CMAP "\nendstream",
    "<< /Type /Annot /Subtype /Widget /FT /Tx /T (campo) /F 4 /Rect [10 20 190 60] /AP << /N 9 0 R >> >>",
    "<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Length 0 >>\nstream\n\nendstream",
};
enum { N = sizeof(OBJ) / sizeof(*OBJ) };

#endif
