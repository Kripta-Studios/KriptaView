/* SPDX-License-Identifier: AGPL-3.0-only */
/* Formularios: lectura de los campos y relleno en un fichero nuevo, que se vuelve a abrir y se dibuja. */
#include <locale.h>
#include <unistd.h>

#include "prueba.h"

#define AP "/AP << /N << /Si 20 0 R /Off 20 0 R >> >>"
static const char *const OBJ[] = {
    "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [5 0 R 6 0 R] /DA (/Helv 0 Tf 0 g) /XFA (vieja) >> >>",
    "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 300 300] >>",
    "<< /Type /Page /Parent 2 0 R /Annots [5 0 R 7 0 R 9 0 R 10 0 R 12 0 R 13 0 R 14 0 R 15 0 R 16 0 R 17 0 R 18 0 R 19 0 R] >>",
    "<< /Type /Page /Parent 2 0 R /Annots [8 0 R << /Subtype /Widget /FT /Tx /T (suelto) /Rect [0 0 9 9] >> 21 0 R "
    "<< /Subtype /Widget /FT /Btn /T (pulsada) /AS /Si /Rect [200 10 220 30] /AP << /D << /Si 20 0 R /Off 20 0 R >> >> >>] >>",
    "<< /Subtype /Widget /FT /Tx /F 4 /T (nombre) /TU (Tu nombre) /V (Ana) /MaxLen 20 /Q 1 /Rect [10 270 110 290] /Ff 2 >>",
    "<< /T (casa) /Kids [22 0 R] >>",
    "<< /Subtype /Widget /Parent 22 0 R /Rect [10 240 110 260] /V (suyo) /RV (suyo) /MK << /BG [1 1 0] /BC [0] >> >>",
    "<< /Subtype /Widget /Parent 22 0 R /Rect [10 240 110 260] /MK << /R 90 >> >>",
    "<< /Subtype /Widget /FT /Tx /T (largo) /Ff 4096 /Rect [10 180 110 230] /V (uno\\rdos) >>",
    "<< /Subtype /Widget /FT /Btn /T (casilla) /Rect [10 150 30 170] /AS /Off " AP " >>",
    "<< /FT /Btn /Ff 32768 /T (radio) /V /b /Kids [12 0 R 13 0 R] >>",
    "<< /Subtype /Widget /Parent 11 0 R /Rect [40 150 60 170] /AS /Off /AP << /N << /a 20 0 R >> >> >>",
    "<< /Subtype /Widget /Parent 11 0 R /Rect [70 150 90 170] /AS /b /AP << /N << /Off 20 0 R /b 20 0 R >> >> >>",
    "<< /Subtype /Widget /FT /Ch /Ff 131072 /T (combo) /Opt [[(ES) (Espa\361a)] [(PT) (Portugal)]] /V (ES) /Rect [10 120 110 140] >>",
    "<< /Subtype /Widget /FT /Ch /T (lista) /Opt [(A) (B) (C) (D) (E) (F)] /V [(B)] /Rect [10 70 110 110] >>",
    "<< /Subtype /Widget /FT /Btn /Ff 65536 /T (boton) /MK << /CA (Enviar) >> /Rect [120 70 150 90] >>",
    "<< /Subtype /Widget /FT /Sig /T (firma) /Rect [120 100 150 120] >>",
    "<< /Subtype /Widget /FT /Tx /Ff 1 /T (fijo) /V (no) /Rect [120 130 150 150] >>",
    "<< /Subtype /Widget /FT /Btn /T (pelada) /Rect [120 160 140 180] /MK << /BC [1 0 0] >> >>",
    "<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Length 0 >>\nstream\n\nendstream",
    "<< /Subtype /Widget /FT /Tx /Ff 8192 /T (clave) /Rect [120 190 150 210] >>",
    "<< /FT /Tx /T (calle) /Parent 6 0 R /Kids [7 0 R 8 0 R] /DA (/Cour 10 Tf 1 0 0 rg) >>",
};
enum { N = sizeof(OBJ) / sizeof(*OBJ) };

static char ruta[64], ruta2[64];

static const kv_campo *campo(const kv_campo *v, int n, const char *nombre, int cual) {
    for (int i = 0; i < n; i++)
        if (strcmp(v[i].nombre, nombre) == 0 && cual-- == 0) return &v[i];
    static const kv_campo nada = {.nombre = "", .valor = "(no está)", .elegida = -2};
    COMPROBAR(false, "falta el campo %s", nombre);
    return &nada;
}

static bool vale(const char *a, const char *b) { return a && b ? strcmp(a, b) == 0 : a == b; }
#define VALOR(c, bueno) COMPROBAR(vale((c)->valor, bueno), "%s: «%s»", (c)->nombre, (c)->valor ? (c)->valor : "(nada)")

/* Píxeles no blancos de una caja de la página. */
static bool sin_valores;
static int tinta(kv_doc *d, int pagina, kv_rect c, uint32_t color) {
    static uint8_t px[300 * 300 * 4];
    kv_pintar p = {.pagina = pagina, .ancho = 300, .alto = 300, .w = 300, .h = 300, .hilos = 1, .sin_valores = sin_valores};
    /* el motor escribe con printf dónde va cada campo, y con coma decimal no lo entiende */
    char idioma[64];
    snprintf(idioma, sizeof(idioma), "%s", setlocale(LC_NUMERIC, NULL));
    setlocale(LC_NUMERIC, "C");
    COMPROBAR(kv_doc_pintar(d, &p, px, 1200) == 0, "pintar");
    setlocale(LC_NUMERIC, idioma);
    int n = 0;
    for (int y = (int)c.y0; y < (int)c.y1; y++)
        for (int x = (int)c.x0; x < (int)c.x1; x++) {
            const uint8_t *q = px + (y * 300 + x) * 4;
            uint32_t u = (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
            n += color ? u == color : u != 0xFFFFFF;
        }
    return n;
}

static void ciclo(const uint8_t *pdf, size_t n) {
    kv_err e;
    kv_campo *v;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d, "abrir: %d", e);
    if (!d) return;
    int k = kv_doc_campos(d, 0, &v);
    COMPROBAR(k == 12, "%d campos", k);
    const kv_campo *c = campo(v, k, "nombre", 0);
    COMPROBAR(c->tipo == KV_CAMPO_TEXTO && (c->marcas & ~(KV_CAMPO_SIN_ASPECTO | KV_CAMPO_SOLO_PANTALLA)) == (KV_CAMPO_OBLIGATORIO | KV_CAMPO_AUTOMATICO) && c->largo == 20 && c->id == 5 && vale(c->rotulo, "Tu nombre"), "nombre");
    COMPROBAR(c->caja.x0 == 10 && c->caja.y0 == 10 && c->caja.x1 == 110 && c->caja.y1 == 30, "caja");
    VALOR(c, "Ana");
    COMPROBAR(c->giro == 0 && c->alineacion == 1 && !c->fija && c->color == 0 && fabsf(c->cuerpo - 18.0f / 1.35f) < 0.01f, "letra: %g", (double)c->cuerpo);
    COMPROBAR(kv_campo_cuerpo(c, "Ana") == c->cuerpo && kv_campo_cuerpo(c, "Una frase que no cabe a ese tamaño") < 8.0f, "cuerpo automático");
    COMPROBAR(campo(v, k, "casa.calle", 0)->fija && campo(v, k, "casa.calle", 0)->cuerpo == 10.0f && campo(v, k, "casa.calle", 0)->color == 0xFF0000 &&
              kv_campo_cuerpo(campo(v, k, "casa.calle", 0), "Una frase muy larga que no cabe a ese tamaño") == 10.0f, "letra fijada");
    for (int vez = 0; vez < 2; vez++) {
        sin_valores = false;
        COMPROBAR(tinta(d, 0, c->caja, 0) > 20, "sin aspecto, su valor lo escribe el motor");
        sin_valores = true;
        COMPROBAR(tinta(d, 0, c->caja, 0) == 0, "y si se le pide, no");
        sin_valores = false;
    }
    kv_rect r_nombre = c->caja, r_calle = campo(v, k, "casa.calle", 0)->caja, r_lista = campo(v, k, "lista", 0)->caja;
    VALOR(campo(v, k, "largo", 0), "uno\ndos");
    VALOR(campo(v, k, "casa.calle", 0), "suyo");
    COMPROBAR(!(c->marcas & KV_CAMPO_SOLO_PANTALLA) && campo(v, k, "largo", 0)->marcas & KV_CAMPO_SOLO_PANTALLA, "imprimir");
    COMPROBAR((campo(v, k, "largo", 0)->marcas & ~(KV_CAMPO_SIN_ASPECTO | KV_CAMPO_SOLO_PANTALLA)) == (KV_CAMPO_VARIAS_LINEAS | KV_CAMPO_AUTOMATICO), "varias líneas");
    COMPROBAR(!(campo(v, k, "casilla", 0)->marcas & KV_CAMPO_SIN_ASPECTO), "la casilla trae su aspecto");
    COMPROBAR(!campo(v, k, "casilla", 0)->marcado && campo(v, k, "radio", 1)->marcado && !campo(v, k, "radio", 0)->marcado, "marcas");
    VALOR(campo(v, k, "radio", 0), "a");
    c = campo(v, k, "combo", 0);
    COMPROBAR(c->tipo == KV_CAMPO_DESPLEGABLE && c->n_opciones == 2 && c->elegida == 0, "combo");
    VALOR(c, "España");
    COMPROBAR(campo(v, k, "lista", 0)->elegida == 1 && campo(v, k, "lista", 0)->n_opciones == 6, "lista");
    VALOR(campo(v, k, "boton", 0), "Enviar");
    COMPROBAR(campo(v, k, "firma", 0)->tipo == KV_CAMPO_FIRMA && !campo(v, k, "firma", 0)->marcado, "firma");
    COMPROBAR((campo(v, k, "fijo", 0)->marcas & ~(KV_CAMPO_SIN_ASPECTO | KV_CAMPO_SOLO_PANTALLA)) == (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_AUTOMATICO), "fijo");
    kv_rect r_pelada = campo(v, k, "pelada", 0)->caja;
    kv_campos_liberar(v, k);
    k = kv_doc_campos(d, 1, &v);
    COMPROBAR(campo(v, k, "casa.calle", 0)->giro == 270, "campo girado");
    COMPROBAR(campo(v, k, "pulsada", 0)->marcado && campo(v, k, "pulsada", 0)->marcas & KV_CAMPO_SIN_ASPECTO, "solo trae /D");
    COMPROBAR(k == 4 && campo(v, k, "suelto", 0)->id == 0 && (campo(v, k, "clave", 0)->marcas & ~(KV_CAMPO_SIN_ASPECTO | KV_CAMPO_SOLO_PANTALLA)) == (KV_CAMPO_CONTRASENA | KV_CAMPO_AUTOMATICO), "página 2: %d", k);
    kv_campos_liberar(v, k);

    COMPROBAR(kv_doc_guardable(d) == KV_OK, "se puede guardar");

    /* lo que no vale no escribe nada */
    static const kv_cambio malos[] = {{18, "x"}, {21, "x"}, {14, "Francia"}, {5, "123456789012345678901"}, {3, "x"}, {999, "x"},
                                      {-1, "x"}, {16, "x"}, {17, "x"}, {11, "a"}};
    for (size_t i = 0; i < sizeof(malos) / sizeof(*malos); i++) {
        kv_cambio dos[2] = {{5, "Eva"}, malos[i]};
        e = kv_doc_rellenar(d, dos, 2, ruta, -1);
        COMPROBAR(e == KV_E_ARGUMENTO && access(ruta, F_OK) != 0, "malo %zu: %d", i, e);
    }
    COMPROBAR(kv_doc_rellenar(d, malos, 0, "/no/existe/x.pdf", -1) == KV_E_FICHERO, "ruta imposible");

    static const kv_cambio bien[] = {{5, "Íñigo 日本"}, {8, "Mayor (3) \\"}, {9, "a b\r\nc\n"}, {10, "1"}, {12, "a"},
                                     {14, "Portugal"}, {15, "F"}, {19, "1"}, {5, "Íñigo €"}};
    e = kv_doc_rellenar(d, bien, sizeof(bien) / sizeof(*bien), ruta, -1);
    COMPROBAR(e == KV_OK, "rellenar: %d", e);
    kv_doc_cerrar(d);

    COMPROBAR(empieza_por(ruta, pdf, n), "el original, intacto");

    d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d, "reabrir: %d", e);
    if (!d) return;
    k = kv_doc_campos(d, 0, &v);
    COMPROBAR(k == 12, "%d campos después", k);
    VALOR(campo(v, k, "nombre", 0), "Íñigo €");
    VALOR(campo(v, k, "casa.calle", 0), "Mayor (3) \\");
    VALOR(campo(v, k, "largo", 0), "a b\nc");
    COMPROBAR(campo(v, k, "casilla", 0)->marcado && campo(v, k, "radio", 0)->marcado && !campo(v, k, "radio", 1)->marcado, "marcas después");
    VALOR(campo(v, k, "combo", 0), "Portugal");
    COMPROBAR(campo(v, k, "lista", 0)->elegida == 5, "lista después");
    COMPROBAR(campo(v, k, "pelada", 0)->marcado, "pelada");
    COMPROBAR(tinta(d, 0, r_nombre, 0) > 40, "se dibuja el nombre");
    COMPROBAR(tinta(d, 0, r_calle, 0xFFFF00) > 1000, "fondo");
    COMPROBAR(tinta(d, 0, r_lista, 0x99C1DA) > 300, "la elegida se ve: %d", tinta(d, 0, r_lista, 0x99C1DA));
    COMPROBAR(tinta(d, 0, r_pelada, 0) > 60, "casilla sin aspecto previo");
    COMPROBAR(tinta(d, 1, r_calle, 0) > 40, "el otro widget del campo, girado");
    kv_campos_liberar(v, k);

    /* y otra vez encima */
    static const kv_cambio otra[] = {{10, NULL}, {13, "b"}, {14, ""}, {5, ""}};
    e = kv_doc_rellenar(d, otra, 4, ruta2, -1);
    COMPROBAR(e == KV_OK, "segunda: %d", e);
    kv_doc_cerrar(d);
    d = kv_doc_abrir(ruta2, &e);
    COMPROBAR(d, "reabrir la segunda: %d", e);
    if (!d) return;
    k = kv_doc_campos(d, 0, &v);
    COMPROBAR(!campo(v, k, "casilla", 0)->marcado && campo(v, k, "radio", 1)->marcado && !campo(v, k, "radio", 0)->marcado, "segundas marcas");
    VALOR(campo(v, k, "nombre", 0), NULL);
    VALOR(campo(v, k, "combo", 0), NULL);
    VALOR(campo(v, k, "casa.calle", 0), "Mayor (3) \\");
    kv_campos_liberar(v, k);
    kv_doc_cerrar(d);
    if (!getenv("KV_PRUEBA_GUARDA")) {
        remove(ruta);
        remove(ruta2);
    }
}

static void rotos(void) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm 1 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /Annots [4 0 R 5 0 R 6 0 R 4 0 R] >>",
        "<< /Subtype /Widget /FT /Tx /Parent 5 0 R /Rect [0 0 50 50] >>",
        "<< /Subtype /Widget /FT /Ch /T (x) /Parent 4 0 R /Kids [5 0 R] /Opt 3 0 R /Rect [0 0 50 50] >>",
        "<< /Subtype /Widget /FT /Tx /T 6 0 R /Parent 6 0 R /MaxLen -5 /Ff 16777216 /DA (1e999 Tf / Tf 3 rg) /Rect [0 0 1e9 50] >>",
    };
    size_t n;
    kv_err e;
    uint8_t *pdf = pdf_de(obj, 6, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_campo *v;
    int k = kv_doc_campos(d, 0, &v);
    COMPROBAR(k == 4, "%d campos", k);
    kv_campos_liberar(v, k);
    for (int i = 0; i < 9; i++) {
        kv_cambio c = {i, "hola"};
        if (kv_doc_rellenar(d, &c, 1, ruta, -1) == KV_OK) remove(ruta);
    }
    kv_doc_cerrar(d);
    free(pdf);
}

int main(void) {
    kv_fuentes(KV_FUENTES);
    const char *tmp = getenv("KV_PRUEBA_GUARDA");
    snprintf(ruta, sizeof(ruta), "%s/kv_form_%d.pdf", tmp ? tmp : KV_TMP, (int)getpid());
    snprintf(ruta2, sizeof(ruta2), "%s/kv_form_%d_b.pdf", tmp ? tmp : KV_TMP, (int)getpid());
    size_t n;
    uint8_t *pdf = pdf_de(OBJ, N, &n);
    ciclo(pdf, n);
    free(pdf);
    if (tmp) return fallos != 0; /* para mirar el resultado con otro lector */
    if (!setlocale(LC_ALL, "es_ES.UTF-8")) setlocale(LC_ALL, "de_DE.UTF-8"); /* coma decimal */
    pdf = pdf_flujo(OBJ, N, &n);
    ciclo(pdf, n);
    free(pdf);
    rotos();
    return fallos != 0;
}
