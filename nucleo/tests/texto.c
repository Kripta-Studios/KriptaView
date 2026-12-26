/* SPDX-License-Identifier: AGPL-3.0-only */
/* Texto de una página: Unicode, orden, espacios, selección y copia. */
#include <time.h>

#include "prueba.h"
#include "mapa.h"

/* Documento de una página de 600 x 800 con las fuentes F1 (Helvetica, WinAnsi), F2 (la del llamante) y los recursos y
 * objetos de más que se pidan; los suyos empiezan en el 7. */
typedef struct hoja {
    const char *contenido, *f2, *recursos, *pagina, *catalogo;
    const char *mas[8];
} hoja;

static uint8_t *pdf_vivo;

static kv_doc *abrir(const hoja *h) {
    static char pag[4096], cat[512];
    snprintf(cat, sizeof(cat), "<< /Type /Catalog /Pages 2 0 R %s >>", h->catalogo ? h->catalogo : "");
    const char *obj[16] = {
        cat,
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        pag,
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>",
        h->f2 ? h->f2 : "null",
    };
    snprintf(pag, sizeof(pag),
             "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] /Contents 6 0 R %s /Resources << /Font << /F1 4 0 R /F2 5 0 R >> %s >> >>",
             h->pagina ? h->pagina : "", h->recursos ? h->recursos : "");
    size_t tope = strlen(h->contenido) + 100;
    char *c = malloc(tope);
    snprintf(c, tope, "<< /Length %zu >>\nstream\n%s\nendstream", strlen(h->contenido), h->contenido);
    obj[5] = c;
    int n = 6;
    for (int i = 0; i < 8 && h->mas[i]; i++) obj[n++] = h->mas[i];
    size_t largo;
    pdf_vivo = pdf_de(obj, n, &largo);
    free(c);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf_vivo, largo, &e);
    if (!d) {
        fprintf(stderr, "no se abre: %d\n", (int)e);
        exit(1);
    }
    return d;
}

static void cerrar(kv_doc *d, const kv_texto *t) {
    kv_texto_soltar(t);
    kv_doc_cerrar(d);
    free(pdf_vivo);
}

static void espera_(int linea, const hoja *h, const char *texto) {
    kv_doc *d = abrir(h);
    const kv_texto *t = kv_doc_texto(d, 0);
    char *s = kv_texto_utf8(t, 0, kv_texto_n(t));
    COMPROBAR(mapa_valido(t), "línea %d, mapa del texto", linea);
    COMPROBAR(strcmp(s, texto) == 0, "línea %d:\n  sale   «%s»\n  espera «%s»", linea, s, texto);
    free(s);
    cerrar(d, t);
}
#define ESPERA(texto, ...) espera_(__LINE__, &(hoja){__VA_ARGS__}, texto)

static void unicode(void) {
    ESPERA("Año \xe2\x80\x9cpingüino\xe2\x80\x9d", .contenido = "BT /F1 12 Tf 50 700 Td (A\\361o \\223ping\\374ino\\224) Tj ET");
    ESPERA("fin y office", .contenido = "BT /F2 12 Tf 50 700 Td (\\001n y o\\002ce) Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding << /Differences [1 /fi /f_f_i] >> >>");
    ESPERA("\xce\xa9" "B\xe2\x82\xac", .contenido = "BT /F2 12 Tf 50 700 Td (abc) Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type1 /BaseFont /X /Encoding << /Differences [97 /uni03A9 /u0042 /Euro] >> >>");
    /* /ToUnicode: bfchar, bfrange con incremento y con lista, varios caracteres y un par sustituto */
    ESPERA("ABxyzffi\xf0\x9d\x84\x9e", .contenido = "BT /F2 12 Tf 50 700 Td <0001000200100011001200200030> Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type0 /BaseFont /X /Encoding /Identity-H /ToUnicode 8 0 R /DescendantFonts [7 0 R] >>",
           .mas = {"<< /Type /Font /Subtype /CIDFontType2 /BaseFont /X /DW 500 /W [1 [600 600] 16 18 400] >>",
                   "<< /Length 230 >>\nstream\n1 begincodespacerange <0000> <FFFF> endcodespacerange\n1 beginbfrange <0001> <0002> <0041> "
                   "<0010> <0012> [<0078> <0079> <007A>] endbfrange 2 beginbfchar <0020> <006600660069> <0030> <D834DD1E> endbfchar"
                   "                          \nendstream"});
    /* CMap incrustado de uno y dos bytes, y predefinido UCS-2 */
    ESPERA("ab", .contenido = "BT /F2 12 Tf 50 700 Td <418142> Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type0 /BaseFont /X /Encoding 8 0 R /ToUnicode 9 0 R /DescendantFonts [7 0 R] >>",
           .mas = {"<< /Type /Font /Subtype /CIDFontType0 /BaseFont /X >>",
                   "<< /Length 160 >>\nstream\n2 begincodespacerange <00> <7F> <8100> <9FFF> endcodespacerange 2 begincidchar <41> 5 <8142> 6 endcidchar"
                   "                                              \nendstream",
                   "<< /Length 80 >>\nstream\n2 beginbfchar <41> <0061> <8142> <0062> endbfchar                              \nendstream"});
    ESPERA("\xe6\x97\xa5\xe6\x9c\xac", .contenido = "BT /F2 12 Tf 50 700 Td <65E5672C> Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type0 /BaseFont /X /Encoding /UniJIS-UCS2-H /DescendantFonts [7 0 R] >>",
           .mas = {"<< /Type /Font /Subtype /CIDFontType0 /BaseFont /X >>"});
    /* CFF incrustado con la codificación de TeX: 0x0E es «ffi» y '2' es alfa */
    ESPERA("ffi\xce\xb1x", .contenido = "BT /F2 12 Tf 50 700 Td (\\0162x) Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type1 /BaseFont /X /FirstChar 14 /Widths [500] /FontDescriptor 7 0 R >>",
           .mas = {"<< /Type /FontDescriptor /FontName /X /Flags 4 /MissingWidth 500 /FontFile3 8 0 R >>",
                   "<< /Subtype /Type1C /Filter /ASCIIHexDecode /Length 151 >>\nstream\n"
                   "01000401000101010241000101011E1D000000380F1D0000003D101D00000041111D000000001D0000000012000101010661"
                   "6C706861000000010B018700020E32000301010203040E0E0E"
                   ">\nendstream"});
#define IDENTIDAD(fuente, mas) "<< /Type /Font /Subtype /Type0 /BaseFont /" fuente " /Encoding /Identity-H " mas " /DescendantFonts [7 0 R] >>"
#define SUELTA(fuente) {"<< /Type /Font /Subtype /CIDFontType2 /BaseFont /" fuente " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) >> /DW 500 >>"}
    /* sin incrustar y sin /ToUnicode: el orden de los glifos de Microsoft */
    ESPERA("Año \xd0\xa3\xd0\xb3\xc4\x9b\xc3\x93\xe2\x82\xac", .contenido = "BT /F2 12 Tf 50 700 Td <0024 0078 0052 0003 024D 025D 010C 00CF 00BC> Tj ET",
           .f2 = IDENTIDAD("Arial,Bold", ""), .mas = SUELTA("Arial,Bold"));
    ESPERA("A\xef\xbf\xbd", .contenido = "BT /F2 12 Tf 50 700 Td <0024024D> Tj ET", .f2 = IDENTIDAD("Verdana", ""), .mas = SUELTA("Verdana"));
    ESPERA("\xef\xbf\xbd", .contenido = "BT /F2 12 Tf 50 700 Td <0024> Tj ET", .f2 = IDENTIDAD("ArialNarrow", ""), .mas = SUELTA("ArialNarrow"));
    /* /ToUnicode incompleto: se completa si sigue ese orden, y si no, no */
#define TU(cuerpo) {SUELTA_("X"), "<< /Length 200 >>\nstream\n" cuerpo "                    \nendstream"}
#define SUELTA_(fuente) "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /" fuente " /DW 500 >>"
    ESPERA("AK_", .contenido = "BT /F2 12 Tf 50 700 Td <0024002E0042> Tj ET", .f2 = IDENTIDAD("X", "/ToUnicode 8 0 R"),
           .mas = TU("1 beginbfrange <0024> <002E> <0041> endbfrange"));
    ESPERA("BL\xef\xbf\xbd", .contenido = "BT /F2 12 Tf 50 700 Td <0024002E0042> Tj ET", .f2 = IDENTIDAD("X", "/ToUnicode 8 0 R"),
           .mas = TU("1 beginbfrange <0024> <002E> <0042> endbfrange"));
    /* Type3: ancho con su /FontMatrix */
    ESPERA("aa a", .contenido = "BT /F2 10 Tf 50 700 Td (aa) Tj 16 0 Td (a) Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 0 0] /FontMatrix [0.1 0 0 0.1 0 0] /FirstChar 97 /LastChar 97 /Widths [6] "
                 "/CharProcs << /a 7 0 R >> /Encoding << /Differences [97 /a] >> >>",
           .mas = {"<< /Length 20 >>\nstream\n6 0 d0 0 0 6 6 re f \nendstream"});
    /* TeX: el acento suelto encima de la letra */
    ESPERA("canci\xc3\xb3n", .contenido = "BT /F2 12 Tf 50 700 Td [(\\001\\002\\003\\001\\004) -112 (\\005) 445 (\\006\\003)] TJ ET",
           .f2 = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /FirstChar 1 /LastChar 6 /Widths [500 556 556 222 333 556] "
                 "/Encoding << /Differences [1 /c /a /n /i /acute /o] >> >>");
    ESPERA("a\xef\xbf\xbd", .contenido = "BT /F2 12 Tf 50 700 Td (a\\001) Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type1 /BaseFont /X /FirstChar 1 /Widths [500] /Encoding << /Differences [1 /raro] >> >>");
}

/* CID de las colecciones de Adobe sin /ToUnicode, y CMap predefinidos */
static void colecciones(void) {
#define COMPUESTA(enc) "<< /Type /Font /Subtype /Type0 /BaseFont /X /Encoding " enc " /DescendantFonts [7 0 R] >>"
#define CIDFONT(orden, w) "<< /Type /Font /Subtype /CIDFontType0 /BaseFont /X /CIDSystemInfo << /Registry (Adobe) /Ordering (" orden ") /Supplement 1 >> " w " >>"
    ESPERA("\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", .contenido = "BT /F2 10 Tf 50 700 Td <0CD40E8A07A0> Tj ET", .f2 = COMPUESTA("/Identity-H"), .mas = {CIDFONT("Japan1", "")});
    /* un glifo que son cuatro caracteres */
    ESPERA("\xe6\x9c\x89\xe9\x99\x90\xe4\xbc\x9a\xe7\xa4\xbe", .contenido = "BT /F2 10 Tf 50 700 Td <2081> Tj ET", .f2 = COMPUESTA("/Identity-H"), .mas = {CIDFONT("Japan1", "")});
    /* CID que no existe, y el 0 */
    ESPERA("\xe4\xb8\xad\xe5\x9b\xbd\xef\xbf\xbd\xef\xbf\xbd\xe3\x80\x82", .contenido = "BT /F2 10 Tf 50 700 Td <11CF0753FFFF00000062> Tj ET", .f2 = COMPUESTA("/Identity-H"), .mas = {CIDFONT("GB1", "")});
    /* fuera del plano básico */
    ESPERA("\xf0\xa0\x83\x8c", .contenido = "BT /F2 10 Tf 50 700 Td <36B0> Tj ET", .f2 = COMPUESTA("/Identity-H"), .mas = {CIDFONT("CNS1", "")});
    /* de uno y dos bytes */
    ESPERA("\xe6\x97\xa5\xe6\x9c\xac" "A\xef\xbd\xb1", .contenido = "BT /F2 10 Tf 50 700 Td <93FA967B41B1> Tj ET", .f2 = COMPUESTA("/90ms-RKSJ-H"), .mas = {CIDFONT("Japan1", "")});
    ESPERA("\xe4\xb8\xad\xe5\x9b\xbd" "A", .contenido = "BT /F2 10 Tf 50 700 Td <D6D0B9FA41> Tj ET", .f2 = COMPUESTA("/GBK-EUC-H"), .mas = {CIDFONT("GB1", "")});
    /* de cuatro bytes, y en vertical */
    ESPERA("\xe3\x90\x80", .contenido = "BT /F2 10 Tf 50 700 Td <8139EE39> Tj ET", .f2 = COMPUESTA("/GBK2K-V"), .mas = {CIDFONT("GB1", "")});
    /* apoyado en otro */
    ESPERA("\xe4\xb8\xad\xe5\x9b\xbd", .contenido = "BT /F2 10 Tf 50 700 Td <D6D0B9FA> Tj ET", .f2 = COMPUESTA("/GB-EUC-H"), .mas = {CIDFONT("GB1", "")});
    ESPERA("\xe4\xb8\xad\xe6\x96\x87", .contenido = "BT /F2 10 Tf 50 700 Td <A4A4A4E5> Tj ET", .f2 = COMPUESTA("/ETen-B5-H"), .mas = {CIDFONT("CNS1", "")});
    ESPERA("\xed\x95\x9c\xea\xb5\xad", .contenido = "BT /F2 10 Tf 50 700 Td <C7D1B1B9> Tj ET", .f2 = COMPUESTA("/KSCms-UHC-H"), .mas = {CIDFONT("Korea1", "")});
    ESPERA("\xe6\x97\xa5\xe6\x9c\xac", .contenido = "BT /F2 10 Tf 50 700 Td <C6FCCBDC> Tj ET", .f2 = COMPUESTA("/EUC-H"), .mas = {CIDFONT("Japan1", "")});
    /* CMap incrustado sobre uno predefinido */
    ESPERA("\xe6\x97\xa5" "B", .contenido = "BT /F2 10 Tf 50 700 Td <93FA41> Tj ET", .f2 = COMPUESTA("8 0 R"), .mas = {CIDFONT("Japan1", ""),
           "<< /Type /CMap /CMapName /Y /UseCMap /90ms-RKSJ-H /Length 60 >>\nstream\n1 begincidchar <41> 35 endcidchar                                \nendstream"});
    /* con un CMap Unicode el ancho del latín sale de su CID: el hueco de 5 puntos es un espacio */
    ESPERA("ab c", .contenido = "BT /F2 10 Tf 50 700 Td <00610062> Tj 15 0 Td <0063> Tj ET", .f2 = COMPUESTA("/UniJIS-UTF16-H"),
           .mas = {CIDFONT("Japan1", "/W [1 95 500]")});
    /* mapas de bits numerados por Ghostscript: el número no es el código de la letra */
    ESPERA("\xef\xbf\xbd\xef\xbf\xbd", .contenido = "BT /F2 10 Tf 50 700 Td (\\001\\002) Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 0 0] /FontMatrix [0.1 0 0 0.1 0 0] /FirstChar 0 /LastChar 2 /Widths [5 5 5] "
                 "/CharProcs << /a1 7 0 R >> /Encoding << /Differences [0 /a0 /a1 /a2] >> >>",
           .mas = {"<< /Length 20 >>\nstream\n6 0 d0 0 0 6 6 re f \nendstream"});
}

static void contenido(void) {
    ESPERA("Hola mundo", .contenido = "BT /F1 12 Tf 50 700 Td [(Hola) -300 (mun) 20 (do)] TJ ET");
    ESPERA("Hola mundo", .contenido = "BT /F1 12 Tf 1 0 0 1 50 700 Tm (Hola) Tj 1 0 0 1 79 700 Tm (mundo) Tj ET");
    ESPERA("TITULO", .contenido = "BT /F1 12 Tf 3 Tc 50 700 Td (TITULO) Tj ET");
    ESPERA("TITULO", .contenido = "BT /F1 12 Tf 50 700 Td [(T) -300 (I) -300 (T) -300 (U) -300 (L) -300 (O)] TJ ET");
    /* líneas con T*, comillas y TD */
    ESPERA("uno\ndos\ntres\ncuatro", .contenido = "BT /F1 12 Tf 14 TL 50 700 Td (uno) Tj T* (dos) Tj (tres) ' 1 0 (cuatro) \" ET");
    /* q/Q, cm, gs con /Font, formularios con /Matrix y uno que se llama a sí mismo */
    ESPERA("dentro\nfuera", .contenido = "q 1 0 0 1 0 100 cm /X1 Do Q /G1 gs BT 50 500 Td (fuera) Tj ET",
           .recursos = "/XObject << /X1 7 0 R >> /ExtGState << /G1 << /Font [4 0 R 12] >> >>",
           .mas = {"<< /Type /XObject /Subtype /Form /BBox [0 0 600 800] /Matrix [1 0 0 1 10 10] /Resources << /Font << /F1 4 0 R >> /XObject << /X1 7 0 R >> >> "
                   "/Length 50 >>\nstream\nBT /F1 12 Tf 50 500 Td (dentro) Tj ET /X1 Do      \nendstream"});
    /* invisible (OCR), fuera de la página, negrita falsa y capa apagada */
    ESPERA("ocr", .contenido = "BT /F1 12 Tf 3 Tr 50 700 Td (ocr) Tj 0 200 Td (fuera) Tj ET");
    ESPERA("negrita", .contenido = "BT /F1 12 Tf 50 700 Td (negrita) Tj 0.3 0 Td (negrita) Tj ET");
    ESPERA("se ve", .contenido = "BT /F1 12 Tf 50 700 Td /OC /P1 BDC (no) Tj EMC 0 -20 Td (se ve) Tj ET",
           .recursos = "/Properties << /P1 7 0 R >>", .catalogo = "/OCProperties << /OCGs [7 0 R] /D << /OFF [7 0 R] >> >>",
           .mas = {"<< /Type /OCG /Name (capa) >>"});
    /* /ActualText en línea y en /Properties, y vacío */
    ESPERA("fin de l\xc3\xadnea", .contenido = "BT /F1 12 Tf 50 700 Td /Span << /ActualText (fin) >> BDC (xx) Tj EMC ( de ) Tj "
                                              "/Span /P1 BDC (qqqqq) Tj EMC /Span << /ActualText () >> BDC (sobra) Tj EMC ET",
           .recursos = "/Properties << /P1 << /ActualText <FEFF006C00ED006E00650061> >> >>");
    /* imagen en línea con un falso EI y paréntesis sueltos */
    ESPERA("antes\ndespu\xc3\xa9s", .contenido = "BT /F1 12 Tf 50 700 Td (antes) Tj ET BI /W 4 /H 3 /BPC 8 /CS /G ID a EI ((( )xx EI "
                                                "BT /F1 12 Tf 50 600 Td (despu\\351s) Tj ET");
    /* cadenas: escapes, octal, paréntesis anidados, hexadecimal impar */
    ESPERA("a(b)c\\ A0", .contenido = "BT /F1 12 Tf 50 700 Td (a(b)c\\\\\\040\\\n) Tj <4130> Tj ET");
    ESPERA("", .contenido = "BT 50 700 Td (sin fuente) Tj ET");
}

static void orden(void) {
    /* párrafo con palabra partida y otro detrás */
    ESPERA("Esta es una línea larga de texto con información partida.\nOtro.",
           .contenido = "BT /F1 12 Tf 14 TL 50 700 Td (Esta es una l\\355nea larga de texto con infor-) Tj T* (maci\\363n partida.) Tj T* (Otro.) Tj ET");
    ESPERA("Lleva guion la primera, pre- y posventa, y nada se parte.",
           .contenido = "BT /F1 12 Tf 14 TL 50 700 Td (Lleva guion la primera, pre-) Tj T* (y posventa, y nada se parte.) Tj ET");
#define HEBREO "<< /Type /Font /Subtype /Type1 /BaseFont /X /FirstChar 97 /Widths [500 500 500] /Encoding << /Differences [97 /uni05D0 /uni05D1 /uni05D2] >> >>"
    /* hebreo pintado como se ve y como se lee, este con latín pegado */
    ESPERA("\xd7\x90\xd7\x91 \xd7\x92", .contenido = "BT /F2 10 Tf 50 700 Td [(c) -300 (ba)] TJ ET", .f2 = HEBREO);
    ESPERA("\xd7\x90\xd7\x91 \xd7\x92-ok", .f2 = HEBREO,
           .contenido = "BT /F2 10 Tf 100 700 Td (a) Tj -5 0 Td (b) Tj -8 0 Td (c) Tj /F1 10 Tf -3.33 0 Td (-) Tj -10.56 0 Td (ok) Tj ET");
    /* japonés en vertical, dos columnas de derecha a izquierda */
    ESPERA("\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", .contenido = "BT /F2 10 Tf 500 700 Td <65E5672C> Tj -16 0 Td <8A9E> Tj ET",
           .f2 = "<< /Type /Font /Subtype /Type0 /BaseFont /X /Encoding /UniJIS-UCS2-V /DescendantFonts [7 0 R] >>",
           .mas = {"<< /Type /Font /Subtype /CIDFontType0 /BaseFont /X >>"});
    /* el guion es de la palabra si sale entera en otro sitio */
    ESPERA("Esto ya es un caso well-known desde antes, y un caso normal de Well-Known no.",
           .contenido = "BT /F1 12 Tf 14 TL 50 700 Td (Esto ya es un caso well-) Tj T* (known desde antes, y un ca-) Tj T* (so normal de Well-Known no.) Tj ET");
    /* coreano: 가나 다라 / 에 가 (partícula), y con el espacio pintado en los demás finales */
#define COREANO .f2 = COMPUESTA("/UniKS-UCS2-H"), .mas = {CIDFONT("Korea1", "/W [1 95 333]")}
    ESPERA("\xea\xb0\x80\xeb\x82\x98 \xeb\x8b\xa4\xeb\x9d\xbc\xec\x97\x90 \xea\xb0\x80\xeb\x82\x98 \xeb\x8b\xa4\xeb\x9d\xbc", COREANO, .contenido = "BT /F2 10 Tf 14 TL 50 700 Td <AC00B0980020B2E4B77C> Tj T* <C5D00020AC00B098> Tj T* <B2E4B77C> Tj ET");
    ESPERA("\xea\xb0\x80\xeb\x82\x98 \xeb\x8b\xa4\xeb\x9d\xbc\xeb\x82\x98\xea\xb0\x80 \xea\xb0\x80\xeb\x82\x98 \xeb\x8b\xa4\xeb\x9d\xbc", COREANO, .contenido = "BT /F2 10 Tf 14 TL 50 700 Td <AC00B0980020B2E4B77C> Tj T* <B098AC000020AC00B0980020> Tj T* <B2E4B77C> Tj ET");
    /* dos columnas pintadas fila a fila: se leen una y luego la otra */
    char c[4000];
    size_t n = 0;
    static const char *const izq[] = {"primera columna una linea", "que sigue en la segunda li", "nea y en la tercera de la", "columna izquierda entera."};
    static const char *const der[] = {"Segunda columna una linea", "que sigue en la segunda li", "nea y en la tercera de la", "columna derecha completa."};
    n += (size_t)snprintf(c + n, sizeof(c) - n, "BT /F1 10 Tf ");
    for (int i = 0; i < 4; i++)
        n += (size_t)snprintf(c + n, sizeof(c) - n, "1 0 0 1 50 %d Tm (%s) Tj 1 0 0 1 320 %d Tm (%s) Tj ", 700 - 12 * i, izq[i], 700 - 12 * i, der[i]);
    snprintf(c + n, sizeof(c) - n, "ET");
    ESPERA("primera columna una linea que sigue en la segunda li nea y en la tercera de la columna izquierda entera.\n"
           "Segunda columna una linea que sigue en la segunda li nea y en la tercera de la columna derecha completa.", .contenido = c);
    /* una tabla pintada por filas se queda como está */
    n = (size_t)snprintf(c, sizeof(c), "BT /F1 10 Tf ");
    for (int i = 0; i < 5; i++)
        n += (size_t)snprintf(c + n, sizeof(c) - n, "1 0 0 1 50 %d Tm (dato %d) Tj 1 0 0 1 320 %d Tm (%d) Tj ", 700 - 30 * i, i, 700 - 30 * i, i * 11);
    snprintf(c + n, sizeof(c) - n, "ET");
    ESPERA("dato 0 0\ndato 1 11\ndato 2 22\ndato 3 33\ndato 4 44", .contenido = c);
    /* líneas pintadas de abajo arriba */
    n = (size_t)snprintf(c, sizeof(c), "BT /F1 10 Tf ");
    for (int i = 7; i >= 0; i--) n += (size_t)snprintf(c + n, sizeof(c) - n, "1 0 0 1 50 %d Tm (l%d) Tj ", 700 - 40 * i, i);
    snprintf(c + n, sizeof(c) - n, "ET");
    ESPERA("l0\nl1\nl2\nl3\nl4\nl5\nl6\nl7", .contenido = c);
}

static bool cerca(float a, float b, float tol) { return fabsf(a - b) <= tol; }

static void cajas(void) {
    /* texto girado 90 grados y página con /Rotate: las cajas siguen a las letras */
    kv_doc *d = abrir(&(hoja){.contenido = "BT /F2 10 Tf 0 1 -1 0 100 200 Tm (Mi) Tj ET",
                              .f2 = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /FirstChar 77 /LastChar 105 /Widths [833 0 0 0 0 0 0 "
                                    "0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 222] >>"});
    const kv_texto *t = kv_doc_texto(d, 0);
    kv_cuad q[4];
    COMPROBAR(kv_texto_cajas(t, 0, 2, q, 4) == 1, "una caja");
    /* M (8,33) e i (2,22) hacia arriba desde y = 600 */
    COMPROBAR(cerca(q[0].y[3], 600, 0.01f) && cerca(q[0].y[2], 589.45f, 0.1f), "girado: y %g a %g", q[0].y[3], q[0].y[2]);
    COMPROBAR(q[0].x[0] < 100 && q[0].x[3] > 100, "girado: x %g a %g", q[0].x[0], q[0].x[3]);
    COMPROBAR(kv_texto_en_punto(t, 98, 593, 2) == 1, "punto en la M");
    cerrar(d, t);

    d = abrir(&(hoja){.contenido = "BT /F1 10 Tf 50 700 Td (Mi) Tj ET", .pagina = "/Rotate 90 /UserUnit 2"});
    t = kv_doc_texto(d, 0);
    kv_texto_cajas(t, 0, 2, q, 4);
    COMPROBAR(cerca(q[0].y[3], 100, 0.01f) && q[0].y[2] > q[0].y[3], "con /Rotate 90 baja: %g a %g", q[0].y[3], q[0].y[2]);
    cerrar(d, t);
}

static int cuantos(const kv_texto *t, int desde, int hasta) { return kv_texto_cajas(t, desde, hasta, NULL, 0); }

/* La cadena se indexa por puntos de código. Dos cursores contiguos pueden caer en el mismo sitio de la página. */
static void posiciones(void) {
    kv_doc *d = abrir(&(hoja){.contenido =
        "BT /F1 12 Tf 14 TL 50 700 Td (Esta es una l\\355nea larga de texto con infor-) Tj T* (maci\\363n partida.) Tj T* (Otro.) Tj ET"});
    const kv_texto *t = kv_doc_texto(d, 0);
    int *p = NULL, n = kv_texto_n(t);
    const kv_car *c = kv_texto_cars(t);
    char *s = kv_texto_utf8_mapa(t, -100, n+1, &p);
    if (!p || !s) abort();
    int guion = 0, salto = 0;
    while (guion < n && c[guion].u != '-') guion++;
    for (const char *q = s; *q && *q != '\n'; q++) salto += (*q & 0xC0) != 0x80;
    COMPROBAR(guion > 0 && guion < n-1 && p[guion-1] == guion-1 && p[guion] == guion+1 && c[p[guion]].u == 'm',
              "al unir una palabra no hay entrada para el guion");
    COMPROBAR(strchr(s, '\n') && p[salto] == p[salto+1] && p[salto] < n && c[p[salto]].u == 'O',
              "el salto apunta al comienzo del párrafo siguiente");
    free(p);
    free(s);
    s = kv_texto_utf8_mapa(t, 4, 2, &p);
    COMPROBAR(!strcmp(s, "ta") && p[0] == 2 && p[1] == 3 && p[2] == 4, "subintervalo inverso con índices absolutos");
    free(p);
    free(s);
    int limites[] = {-4, 0, 3, n, n+8};
    for (size_t i = 0; i < sizeof(limites)/sizeof(*limites); i++) {
        int l = limites[i];
        s = kv_texto_utf8_mapa(t, l, l, &p);
        COMPROBAR(s && !*s && p && p[0] == (l < 0 ? 0 : l > n ? n : l), "cursor solo en %d", l);
        free(p);
        free(s);
    }
    cerrar(d, t);

    d = abrir(&(hoja){.contenido = "BT /F1 12 Tf 50 700 Td [(A) -350 (B)] TJ ET"});
    t = kv_doc_texto(d, 0);
    s = kv_texto_utf8_mapa(t, 0, kv_texto_n(t), &p);
    COMPROBAR(s && !strcmp(s, "A B") && p && p[0] == 0 && p[1] == 2 && p[2] == 2 && p[3] == 3,
              "espacio entre dos letras pintadas por separado");
    free(p);
    free(s);
    cerrar(d, t);
}

/* Donde se pisan dos líneas, pulsar en el centro de una letra da esa letra, y no la de la otra línea ni su espacio. */
static void lineas_pisadas(void) {
    static const char *const juntas[] = {
        "BT /F1 24 Tf 50 690 Td (Un texto junto a una nota) Tj ET BT /F1 10 Tf 104 707 Td (Nota superior) Tj ET "
        "BT /F1 10 Tf 92 680 Td (Nota inferior) Tj ET",
        "BT /F1 14 Tf 60 710 Td (Aire azul) Tj 0 -5 Td (Lago verde) Tj ET"};
    for (int k = 0; k < 2; k++) {
        kv_doc *d = abrir(&(hoja){.contenido = juntas[k]});
        const kv_texto *t = kv_doc_texto(d, 0);
        const kv_car *c = kv_texto_cars(t);
        for (int i = 0; i < kv_texto_n(t); i++) {
            const kv_cuad *q = &c[i].caja;
            float x = 0.25f * (q->x[0] + q->x[1] + q->x[2] + q->x[3]), y = 0.25f * (q->y[0] + q->y[1] + q->y[2] + q->y[3]);
            if (c[i].u <= ' ') continue;
            int j = kv_texto_car_en_punto(t, x, y, 3), h = kv_texto_en_punto(t, x, y, -1);
            COMPROBAR(j == i, "%d: en la letra %d, la %d", k, i, j);
            COMPROBAR(h == i || h == i + 1, "%d: arrastrando por la letra %d, la %d", k, i, h);
        }
        cerrar(d, t);
    }
}

static void seleccion(void) {
    /* dos columnas: la izquierda acaba con una línea corta */
    kv_doc *d = abrir(&(hoja){.contenido =
        "BT /F1 12 Tf 14 TL 50 700 Td (la columna izquierda, ancha) Tj T* (sigue hasta el mismo borde) Tj T* (y acaba.) Tj ET "
        "BT /F1 12 Tf 14 TL 330 700 Td (La columna derecha, ancha) Tj T* (don't 3.14 de punta a pu) Tj T* (y acaba igual de larga) Tj ET"});
    const kv_texto *t = kv_doc_texto(d, 0);
    const kv_car *c = kv_texto_cars(t);
    int n = kv_texto_n(t), a, b, col = 0;
    while (col < n && c[col].u != 'L') col++;
    COMPROBAR(kv_texto_en_punto(t, 50.5f, 97, 2) == 0, "principio: %d", kv_texto_en_punto(t, 50.5f, 97, 2));
    COMPROBAR(kv_texto_en_punto(t, 300, 400, 5) == -1, "lejos de todo");
    /* a la derecha de la línea corta, dentro de su columna: el final de esa línea y no la otra columna */
    int p = kv_texto_en_punto(t, 190, 125, -1);
    COMPROBAR(p == col, "final de la línea corta: %d y no %d", p, col);
    p = kv_texto_en_punto(t, 10, 97, -1);
    COMPROBAR(p == 0, "margen izquierdo: %d", p);
    p = kv_texto_en_punto(t, 590, 97, -1);
    COMPROBAR(p == col + 25, "margen derecho: %d y no %d", p, col + 25);
    p = kv_texto_en_punto(t, 328, 97, -1);
    COMPROBAR(p == col, "entre columnas, junto a la derecha: %d", p);
    kv_texto_linea(t, 3, &a, &b);
    COMPROBAR(a == 0 && b == 27, "línea [%d, %d)", a, b);
    kv_texto_palabra(t, 5, &a, &b);
    COMPROBAR(a == 3 && b == 10, "palabra [%d, %d)", a, b);
    kv_texto_palabra(t, 10, &a, &b);
    COMPROBAR(a == 3 && b == 10, "al final de la palabra [%d, %d)", a, b);
    for (int k = 0; k < 2; k++) {
        const char *busca = k ? "3.14" : "don't";
        int i = col;
        while (i < n && c[i].u != (k ? 0x2E : 0x27)) i++;
        kv_texto_palabra(t, i, &a, &b);
        char *s = kv_texto_utf8(t, a, b);
        COMPROBAR(strcmp(s, busca) == 0, "palabra «%s»", s);
        free(s);
    }
    COMPROBAR(cuantos(t, 0, n) == 6 && cuantos(t, 5, 5) == 0 && cuantos(t, -5, 3) == 1 && cuantos(t, 30, 3) == 2, "cajas por línea");
    kv_cuad q[6];
    kv_texto_cajas(t, 0, n, q, 6);
    COMPROBAR(q[0].y[2] <= q[1].y[0] + 0.01f, "las cajas de líneas seguidas no se pisan");
    kv_rect r;
    COMPROBAR(kv_texto_bloque(t, 100, 112, &r) && r.x0 < 51 && r.x1 < 250 && r.y0 < 95 && r.y1 > 125, "bloque izquierdo: %g %g %g %g", r.x0, r.y0, r.x1, r.y1);
    COMPROBAR(kv_texto_bloque(t, 400, 112, &r) && r.x0 > 325, "bloque derecho");
    COMPROBAR(!kv_texto_bloque(t, 300, 500, &r), "sin bloque");
    cerrar(d, t);

    d = abrir(&(hoja){.contenido = "0 0 10 10 re f"});
    t = kv_doc_texto(d, 0);
    COMPROBAR(t && kv_texto_n(t) == 0 && kv_texto_en_punto(t, 5, 5, -1) == -1, "página sin texto");
    kv_texto_palabra(t, 0, &a, &b);
    COMPROBAR(a == 0 && b == 0, "palabra en una página sin texto");
    const kv_texto *u = kv_doc_texto(d, 7);
    COMPROBAR(u && kv_texto_n(u) == 0, "página que no existe");
    kv_texto_soltar(u);
    u = kv_doc_texto(d, 0);
    COMPROBAR(u == t, "en la caché");
    kv_texto_soltar(u);
    kv_doc_soltar_memoria(d);
    u = kv_doc_texto(d, 0);
    COMPROBAR(u != t, "fuera de la caché");
    kv_texto_soltar(u);
    cerrar(d, t);
}

/* Los enlaces del texto, uno por renglón y con «| » delante si es la segunda caja del mismo. */
static void enlaces_(int linea, const char *contenido, const kv_enlace *ya, int n_ya, const char *espera) {
    kv_doc *d = abrir(&(hoja){.contenido = contenido});
    const kv_texto *t = kv_doc_texto(d, 0);
    kv_enlace *v;
    int n = kv_texto_enlaces(t, ya, n_ya, &v);
    char s[2000] = "";
    size_t k = 0;
    for (int i = 0; i < n; i++) {
        bool otra = i > 0 && strcmp(v[i].uri, v[i - 1].uri) == 0 && v[i].caja.y0 > v[i - 1].caja.y0;
        k += (size_t)snprintf(s + k, sizeof(s) - k, "%s%s", i ? otra ? "| " : "\n" : "", otra ? "" : v[i].uri);
        COMPROBAR(v[i].caja.x1 > v[i].caja.x0 && v[i].caja.y1 > v[i].caja.y0 && v[i].destino.pagina == -1, "línea %d: caja", linea);
    }
    COMPROBAR(strcmp(s, espera) == 0, "línea %d:\n  sale   «%s»\n  espera «%s»", linea, s, espera);
    kv_enlaces_liberar(v, n);
    cerrar(d, t);
}
#define ENLACES(texto, espera) enlaces_(__LINE__, "BT /F1 12 Tf 14 TL 50 700 Td (" texto ") Tj ET", NULL, 0, espera)

static void enlaces(void) {
    ENLACES("Mira http://ejemplo.es, o https://a.es/b.html. Fin", "http://ejemplo.es\nhttps://a.es/b.html");
    ENLACES("\\(en www.ejemplo.es/a_\\(b\\)\\), y ya; \\(http://a.es/x\\).", "http://www.ejemplo.es/a_(b)\nhttp://a.es/x");
    ENLACES("<HTTP://A.es/B?c=d&e=%20f#g>, \"WWW.b.es\"!", "http://A.es/B?c=d&e=%20f#g\nhttp://www.b.es");
    ENLACES("escribe a ana.gil+pdf@correo.uni.es. O a X@Y.COM", "mailto:ana.gil+pdf@correo.uni.es\nmailto:X@Y.COM");
    ENLACES("https://a.es/@ana y http://u:c@b.es/", "https://a.es/@ana\nhttp://u:c@b.es/");
    ENLACES("http://a.es/Espa\\361a https://localhost:80/x", "http://a.es/Espa%C3%B1a\nhttps://localhost:80/x");
    ENLACES("http:// http://. www. www.a http://yann. awww.a.es a@b @a.es a@b.c \\\\pgf@x.es b@c.The http:/a.es", "");
    ENLACES("www.www.www.www. http://http://a.es", "http://www.www.www.www\nhttp://http://a.es");
    /* en dos líneas; la primera llega al margen */
#define DOS(a, b) ENLACES("Una linea que marca hasta donde llega el margen) Tj T* (" a ") Tj T* (" b ") Tj T* (y otra que lo llena todo tambien hasta el final", DOS_)
#define DOS_ "https://www.ejemplo.es/carpeta/uno-dos.html| "
    DOS("como se ve en https://www.ejemplo.es/carpeta/", "uno-dos.html, que tambien vale.");
    DOS("como se puede ver en https://www.ejemplo.es", "/carpeta/uno-dos.html, que tambien vale.");
    DOS("o tambien mirando en la pagina https://www.", "ejemplo.es/carpeta/uno-dos.html, que vale.");
    DOS("esto esta en https://www.ejemplo.es/carpeta/uno-", "dos.html, que tambien vale.");
#undef DOS_
#define DOS_ "https://www.ejemplo.es/carpeta/"
    DOS("como se ve en https://www.ejemplo.es/carpeta/", "y en otros sitios");
    DOS("mira https://www.ejemplo.es/carpeta/", "uno-dos.html va aparte: se corto antes del margen");
#undef DOS_
#define DOS_ "https://www.ejemplo.es/carp\nhttp://otro.es/a"
    DOS("como se puede ver en https://www.ejemplo.es/carp", "http://otro.es/a es otra");
#undef DOS_
#define DOS_ "mailto:ana@correo.ejemplo.es| "
    DOS("para cualquier cosa hay que escribir a ana@correo.", "ejemplo.es, que contesta.");
    /* la virgulilla y el guion, como los pinta TeX */
    enlaces_(__LINE__, "BT /F1 12 Tf 50 700 Td (http://a.es/) Tj /Span << /ActualText <FEFF223C> >> BDC (x) Tj EMC (ana) Tj /Span << /ActualText <FEFF2010> >> BDC (x) Tj EMC (b) Tj ET",
             NULL, 0, "http://a.es/~ana-b");
    /* lo que ya cubre una anotación no sale; lo que no, sí */
    kv_enlace ya = {.caja = {49, 85, 120, 105}};
    enlaces_(__LINE__, "BT /F1 12 Tf 50 700 Td (http://ejemplo.es) Tj 0 -40 Td (www.b.es) Tj ET", &ya, 1, "http://www.b.es");
    kv_enlace *v = &ya;
    COMPROBAR(kv_texto_enlaces(NULL, NULL, 0, &v) == 0 && v == NULL, "sin texto");
}

static void hostil(void) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    /* cada formulario llama diez veces al siguiente: 10^7 en total */
    char f[8][400];
    hoja h = {.contenido = "/X Do BT /F1 12 Tf 50 700 Td (fin) Tj ET", .recursos = "/XObject << /X 7 0 R >>"};
    for (int i = 0; i < 7; i++) {
        snprintf(f[i], sizeof(f[i]), "<< /Subtype /Form /BBox [0 0 1 1] /Resources << /Font << /F1 4 0 R >> /XObject << /X %d 0 R >> >> /Length 90 >>\nstream\n"
                 "/X Do /X Do /X Do /X Do /X Do /X Do /X Do /X Do /X Do /X Do BT /F1 1 Tf (a) Tj ET        \nendstream", i < 6 ? 8 + i : 7);
        h.mas[i] = f[i];
    }
    kv_doc *d = abrir(&h);
    const kv_texto *t = kv_doc_texto(d, 0);
    COMPROBAR(t != NULL, "formularios anidados");
    cerrar(d, t);
    /* pilas sin cerrar, cadenas sin acabar, números absurdos */
    static const char *const malos[] = {
        "BT /F1 12 Tf 50 700 Td (sin cerrar", "BT /F1 12 Tf 50 700 Td [(a) (b", "BT /F1 1e99 Tf 99999999999999999999999999999999999999999999 0 Td (a) Tj ET",
        "q q q Q Q Q Q Q Q cm Tm Td TJ Tj ' \" Do gs BDC EMC EMC", "BI /W 99999 /H 99999 /BPC 8 /CS /RGB ID xx", "<< << << [ [ [ <", "BT /F1 -12 Tf -1 0 0 1 50 700 Tm (al reves) Tj ET",
        "BT /F1 0 Tf 50 700 Td (cero) Tj ET BT /F1 12 Tf 0 0 0 0 50 700 Tm (nula) Tj ET", "/F1 12 Tf 99999999999999999999 Tc 50 700 Td (muy separado) Tj"};
    for (size_t i = 0; i < sizeof(malos) / sizeof(malos[0]); i++) {
        d = abrir(&(hoja){.contenido = malos[i]});
        t = kv_doc_texto(d, 0);
        COMPROBAR(t != NULL, "contenido malo %zu", i);
        free(kv_texto_utf8(t, 0, kv_texto_n(t)));
        cerrar(d, t);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    double s = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) * 1e-9;
    COMPROBAR(s < 20, "tarda %.1f s", s);
}

int main(void) {
    kv_fuentes(KV_FUENTES);
    unicode();
    colecciones();
    contenido();
    orden();
    cajas();
    posiciones();
    lineas_pisadas();
    seleccion();
    enlaces();
    hostil();
    return fallos != 0;
}
