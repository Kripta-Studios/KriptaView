/* SPDX-License-Identifier: AGPL-3.0-only */
/* kv_fuentes_pedir: las letras de Asia oriental que el PDF no lleva dentro. Con U+2E9A, que no es ninguna letra y no está en la fuente de ningún
 * sistema: así sale lo mismo en todos. */
#include <unistd.h>

#include "prueba.h"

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

/* Un renglón de tres, con /ToUnicode, y un campo de texto vacío. */
#define CMAP "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapType 2 def 1 begincodespacerange <0000> <FFFF> " \
             "endcodespacerange 1 beginbfchar <0001> <2E9A> endbfchar endcmap end end"
#define PAGINA "BT /F 40 Tf 10 100 Td <000100010001> Tj ET"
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

static int tinta(kv_doc *d, int desde, int hasta) {
    static uint8_t px[200 * 200 * 4];
    kv_pintar p = {.ancho = 200, .alto = 200, .w = 200, .h = 200, .hilos = 1};
    COMPROBAR(kv_doc_pintar(d, &p, px, 800) == 0, "pintar");
    int n = 0;
    for (int i = desde * 200; i < hasta * 200; i++) n += px[4 * i] < 128;
    return n;
}

static int preguntas, responde;
static char fichero[64];
static int dar(int escritura, int estilo, uint32_t u, kv_letra *l) {
    if (u != 0x2E9A) return 0;
    preguntas++;
    COMPROBAR(escritura == KV_LETRA_CHINA_SIMPLIFICADA, "escritura %d", escritura);
    COMPROBAR(!(estilo & KV_LETRA_NEGRITA), "estilo %d", estilo);
    if (responde == 2) {
        snprintf(l->ruta, sizeof(l->ruta), "%s", fichero);
    } else {
        l->datos = CUADRO;
        l->n = sizeof(CUADRO);
    }
    return responde != 0;
}

int main(void) {
    kv_fuentes(KV_FUENTES);
    size_t n;
    kv_err e;
    uint8_t *pdf = pdf_de(OBJ, N, &n);

    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d, "abrir: %d", e);
    COMPROBAR(kv_doc_sin_letra(d) == 0, "aún no se ha dibujado nada");
    COMPROBAR(tinta(d, 0, 140) == 0, "sin quien la dé, no hay letra");
    COMPROBAR(kv_doc_sin_letra(d) == 1u << KV_LETRA_CHINA_SIMPLIFICADA, "y se sabe de qué escritura: %u", kv_doc_sin_letra(d));
    kv_doc_cerrar(d);

    kv_fuentes_pedir(dar);
    d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(tinta(d, 0, 140) == 0 && kv_doc_sin_letra(d) != 0, "la función dice que no la tiene");
    COMPROBAR(tinta(d, 0, 140) == 0 && preguntas == 1, "no se le pregunta dos veces: %d", preguntas);
    kv_doc_cerrar(d);

    snprintf(fichero, sizeof(fichero), "%s/kv_letras_%d.otf", KV_TMP, (int)getpid());
    FILE *f = fopen(fichero, "wb");
    COMPROBAR(f && fwrite(CUADRO, 1, sizeof(CUADRO), f) == sizeof(CUADRO), "escribir %s", fichero);
    if (f) fclose(f);
    for (responde = 1; responde <= 2; responde++) { /* por sus bytes y por su ruta */
        d = kv_doc_abrir_memoria(pdf, n, &e);
        COMPROBAR(tinta(d, 0, 140) == 120 * 40, "tres cuadros de 40: %d", tinta(d, 0, 140));
        COMPROBAR(kv_doc_sin_letra(d) == 0, "no falta ninguna");
        kv_doc_cerrar(d);
    }
    responde = 1;

    /* Un campo que se rellena con ella: guardado y abierto otra vez, se ve, y no con interrogaciones */
    char ruta[64];
    snprintf(ruta, sizeof(ruta), "%s/kv_letras_%d.pdf", KV_TMP, (int)getpid());
    d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_cambio c = {8, LETRA LETRA};
    COMPROBAR((e = kv_doc_rellenar(d, &c, 1, ruta, -1)) == KV_OK, "rellenar: %d", e);
    kv_doc_cerrar(d);
    d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d, "volver a abrir: %d", e);
    if (d) {
        const int t = tinta(d, 140, 180);
        COMPROBAR(t > 700 && t < 900, "dos cuadros de 20: %d", t);
        kv_campo *v;
        const int k = kv_doc_campos(d, 0, &v);
        COMPROBAR(k == 1 && v[0].valor && strcmp(v[0].valor, LETRA LETRA) == 0, "el valor");
        kv_campos_liberar(v, k);
        kv_doc_cerrar(d);
    }
    remove(ruta);
    remove(fichero);
    free(pdf);
    return fallos != 0;
}
