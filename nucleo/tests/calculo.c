/* SPDX-License-Identifier: AGPL-3.0-only */
/* Formatos y totales de los formularios: el módulo suelto y un documento que se rellena y se vuelve a abrir. */
#include <locale.h>
#include <unistd.h>

#include "../src/kv_calculo.h"
#include "prueba.h"

static void formatos(void) {
    static const struct { const char *js, *escrito, *guardado, *visto; } v[] = {
        {"AFNumber_Format(2, 2, 0, 0, \" \\u20AC\", false);", "1234,5", "1234.5", "1.234,50 €"},
        {"AFNumber_Format(2, 2, 0, 0, \" \\u20AC\", false);", "1.234.567,891", "1234567.891", "1.234.567,89 €"},
        {"AFNumber_Format(2, 2, 0, 0, \"\", false)", "1.234", "1234", "1.234,00"},
        {"AFNumber_Format(2, 2, 0, 0, \"\", false)", "1.5", "1.5", "1,50"},
        {"AFNumber_Format(2, 0, 0, 0, \"$\", true);", "1,234.5", "1234.5", "$1,234.50"},
        {"AFNumber_Format(2, 0, 0, 0, \"$\", true);", "1,5", "1.5", "$1.50"},
        {"AFNumber_Format(2, 1, 2, 0, \"$\", true);", "-1234.5", "-1234.5", "($1234.50)"},
        {"AFNumber_Format(0, 4, 0, 0, '', false);", "9999999", "9999999", "9'999'999"},
        {"AFNumber_Format(2, 3, 0, 0, '', false);", "1.005", "1.005", "1,01"},
        {"AFNumber_Format(2, 3, 0, 0, '', false);", "-0,001", "-0.001", "0,00"},
        {"AFNumber_Format(2, 3, 0, 0, '', false);", "doce", "doce", "doce"},
        {"AFNumber_Format(2, 3, 0, 0, '', false);", "", "", ""},
        {"AFNumber_Format(2, 2, 0, 0, '', false);", "1234567890,55", "1234567890.55", "1.234.567.890,55"},
        {"AFPercent_Format(1, 2);", "0,215", "0.215", "21,5%"},
        {"AFPercent_Format(1, 2);", "21,5 %", "0.215", "21,5%"},
        {"/* fecha */ AFDate_FormatEx(\"dd/mm/yyyy\");", "3-4-26", "3-4-26", "03/04/2026"},
        {"AFDate_FormatEx(\"dd/mm/yyyy\");", "31/2/2026", "31/2/2026", "31/2/2026"},
        {"AFDate_FormatEx(\"dd/mm/yyyy\");", "2026-12-23", "2026-12-23", "23/12/2026"},
        {"AFDate_FormatEx(\"mmm d, yyyy\");", "4 de marzo de 1999", "4 de marzo de 1999", "Mar 4, 1999"},
        {"AFDate_Format(6);", "3 abr 2026", "3 abr 2026", "03-Apr-26"},
        {"AFTime_Format(1);", "17:05", "17:05", "5:05 pm"},
        {"AFTime_FormatEx(\"HH:MM\");", "12:30 am", "12:30 am", "00:30"},
        {"AFSpecial_Format(2);", "987 654 3210", "987 654 3210", "(987) 654-3210"},
        {"AFSpecial_Format(0);", "123", "123", "123"},
    };
    for (size_t i = 0; i < sizeof(v) / sizeof(*v); i++) {
        COMPROBAR(kv_formato_conocido(v[i].js), "%s", v[i].js);
        char *g = kv_formato_guardar(v[i].js, v[i].escrito), *s = kv_formato_ver(v[i].js, g, NULL);
        COMPROBAR(strcmp(g, v[i].guardado) == 0 && strcmp(s, v[i].visto) == 0, "%s con «%s»: «%s», «%s»", v[i].js, v[i].escrito, g, s);
        free(g);
        free(s);
    }
    static const struct { const char *js, *guardado, *escrito; } w[] = {
        {"AFNumber_Format(2, 2, 0, 0, '', false)", "1.234", "1,234"}, {"AFNumber_Format(2, 3, 0, 0, '', false)", "-0.5", "-0,5"},
        {"AFPercent_Format(2, 2)", "0.125", "0,125"},                 {"AFNumber_Format(2, 0, 0, 0, '', false)", "1.234", "1.234"},
        {"AFNumber_Format(2, 4, 0, 0, '', false)", "1.234", "1.234"}, {"AFNumber_Format(2, 2, 0, 0, '', false)", "1234", "1234"},
        {"AFNumber_Format(2, 2, 0, 0, '', false)", "", ""},           {"AFDate_FormatEx('dd.mm.yy')", "1.2", "1.2"},
    };
    for (size_t i = 0; i < sizeof(w) / sizeof(*w); i++) {
        char *s = kv_formato_editar(w[i].js, w[i].guardado), *g = kv_formato_guardar(w[i].js, s);
        COMPROBAR(strcmp(s, w[i].escrito) == 0 && strcmp(g, w[i].guardado) == 0, "%s con «%s»: «%s», «%s»", w[i].js, w[i].guardado, s, g);
        free(s);
        free(g);
    }
    bool rojo;
    free(kv_formato_ver("AFNumber_Format(2, 0, 1, 0, '', false)", "-3", &rojo));
    COMPROBAR(rojo, "negativo en rojo");
    static const char *const otros[] = {"", "AFNumber_Format", "AFNumber_Format(", "AFNumber_Format(2, 0, 0", "AFNumber_Format(2, 0); app.alert(1)",
                                        "AFDate_Format(99)", "AFDate_FormatEx(\"\")", "if (x) AFNumber_Format(2,0)", "AFNumber_Format(2, 0, \"\\"};
    for (size_t i = 0; i < sizeof(otros) / sizeof(*otros); i++) COMPROBAR(!kv_formato_conocido(otros[i]), "«%s»", otros[i]);
}

static void dar(void *ctx, const char *n, kv_uno *uno, void *a) {
    (void)ctx;
    if (strcmp(n, "a") == 0) uno(a, "2");
    else if (strcmp(n, "b.c") == 0) uno(a, "3.5");
    else if (strcmp(n, "coma") == 0) uno(a, "1.000,5");
    else if (strcmp(n, "g") == 0) uno(a, "1"), uno(a, "10"), uno(a, NULL);
    else uno(a, NULL);
}

static void cuentas(void) {
    static const struct { const char *js, *r; } v[] = {
        {"AFSimple_Calculate(\"SUM\", new Array (\"a\", \"b.c\", \"nada\"));", "5.5"},
        {"AFSimple_Calculate(\"SUM\", [\"a\", \"coma\"]);", "1002.5"},
        {"AFSimple_Calculate('PRD', 'a, b.c')", "7"},
        {"AFSimple_Calculate(\"AVG\", new Array(\"g\"));", "3.666666667"},
        {"AFSimple_Calculate(\"MAX\", new Array(\"g\", \"a\"));", "10"},
        {"AFSimple_Calculate(\"MIN\", new Array(\"a\", \"b.c\"));", "2"},
        {"AFSimple_Calculate(\"SUM\", new Array());", "0"},
        {"/** BVCALC a * (b\\.c + 1) - 0.5 EVCALC **/ event.value=loquesea(1)", "8.5"},
        {"event.value = this.getField(\"a\").value * 0.21;", "0.42"},
        {"event.value = Math.round(getField('a').value / 3 * 100) / 100", "0.67"},
        {"event.value = -(AFMakeNumber(getField(\"a\").value) - 1)", "-1"},
        {"event.value = getField(\"nada\").value + getField(\"nada2\").value;", ""},
        {"event.value = getField(\"a\").value / getField(\"nada\").value;", ""},
        {"event.value = 0.1 + 0.2;", "0.3"},
        {"event.value = 1; app.alert('x');", NULL},
        {"event.value = getField(\"a\").valueAsString;", NULL},
        {"AFSimple_Calculate(\"XXX\", new Array(\"a\"));", NULL},
        {"AFSimple_Calculate(\"SUM\", new Array(\"a\"", NULL},
        {"var x = 1; event.value = x;", NULL},
        {"BVCALC a +", NULL},
        {"/** BVCALC a + EVCALC **/", NULL},
        {"", NULL},
    };
    for (size_t i = 0; i < sizeof(v) / sizeof(*v); i++) {
        char *r = kv_calcular(v[i].js, dar, NULL), *sabe = kv_calcular(v[i].js, NULL, NULL);
        COMPROBAR(r && v[i].r ? strcmp(r, v[i].r) == 0 : !r && !v[i].r, "%s: «%s»", v[i].js, r ? r : "(no se entiende)");
        COMPROBAR(!sabe == !r, "%s: dice que%s lo sabe", v[i].js, sabe ? "" : " no");
        free(r);
        free(sabe);
    }
    char hondo[300];
    memset(hondo, '(', sizeof(hondo));
    memcpy(hondo, "event.value=", 12);
    hondo[sizeof(hondo) - 1] = 0;
    COMPROBAR(!kv_calcular(hondo, dar, NULL), "muchos paréntesis");
}

#define AF(que, js) " /AA << /" que " << /S /JavaScript /JS (" js ") >> >>"
#define NUM "AFNumber_Format\\(2, 2, 0, 0, \" \\\\u20AC\", false\\);"

static const kv_campo *campo(const kv_campo *v, int n, const char *nombre) {
    static const kv_campo nada = {.nombre = "", .valor = "(no está)"};
    for (int i = 0; i < n; i++)
        if (strcmp(v[i].nombre, nombre) == 0) return &v[i];
    COMPROBAR(false, "falta %s", nombre);
    return &nada;
}
#define VALOR(c, bueno) COMPROBAR((c)->valor && strcmp((c)->valor, bueno) == 0, "%s: «%s»", (c)->nombre, (c)->valor ? (c)->valor : "(nada)")

static bool rojo_en(kv_doc *d, kv_rect c) {
    static uint8_t px[300 * 100 * 4];
    kv_pintar p = {.ancho = 300, .alto = 100, .w = 300, .h = 100, .hilos = 1};
    COMPROBAR(kv_doc_pintar(d, &p, px, 1200) == 0, "pintar");
    for (int y = (int)c.y0; y < (int)c.y1; y++)
        for (int x = (int)c.x0; x < (int)c.x1; x++) {
            const uint8_t *q = px + (y * 300 + x) * 4;
            if (q[0] > 200 && q[1] < 60 && q[2] < 60) return true;
        }
    return false;
}

static void documento(void) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R 5 0 R 6 0 R 9 0 R 10 0 R 11 0 R] /CO [9 0 R 10 0 R 11 0 R 99 0 R 4 0 R] /DA (/Helv 0 Tf 0 g) >> >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 300 100] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [4 0 R 5 0 R 7 0 R 8 0 R 9 0 R 10 0 R 11 0 R] >>",
        "<< /Subtype /Widget /FT /Tx /T (precio) /Rect [0 10 40 30]" AF("F", NUM) " >>",
        "<< /Subtype /Widget /FT /Tx /T (raro) /Rect [40 10 80 30]" AF("C", "event.value = nada\\(\\);") " >>",
        "<< /T (linea) /Kids [7 0 R 8 0 R] >>",
        "<< /Subtype /Widget /FT /Tx /T (uno) /Parent 6 0 R /Rect [80 10 120 30] /V (100) >>",
        "<< /Subtype /Widget /FT /Tx /T (dos) /Parent 6 0 R /Rect [120 10 160 30] >>",
        "<< /Subtype /Widget /FT /Tx /T (suma) /Ff 1 /Rect [160 10 200 30] /V (0)" AF("C", "AFSimple_Calculate\\(\"SUM\", new Array\\(\"linea\", \"precio\"\\)\\);") " >>",
        "<< /Subtype /Widget /FT /Tx /T (total) /Ff 1 /Rect [200 10 240 30] /AA << /C 12 0 R /F << /S /JavaScript /JS (AFNumber_Format\\(2, 2, 1, 0, \"\", false\\);) >> >> >>",
        "<< /Subtype /Widget /FT /Tx /T (mano) /Rect [240 10 280 30]" AF("C", "event.value = getField\\(\"total\"\\).value;") " >>",
        "<< /S /JavaScript /JS (event.value = getField\\(\"suma\"\\).value * -1.21) >>",
    };
    char ruta[64];
    snprintf(ruta, sizeof(ruta), "/tmp/kv_calculo_%d.pdf", (int)getpid());
    size_t n;
    kv_err e;
    uint8_t *pdf = pdf_de(obj, 12, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_campo *v;
    int k = kv_doc_campos(d, 0, &v);
    COMPROBAR(k == 7, "%d campos", k);
    const kv_campo *precio = campo(v, k, "precio");
    COMPROBAR(precio->formato && !campo(v, k, "raro")->formato, "formatos");
    COMPROBAR(campo(v, k, "suma")->marcas & KV_CAMPO_CALCULADO && campo(v, k, "raro")->marcas & KV_CAMPO_SIN_CALCULAR &&
              !(precio->marcas & (KV_CAMPO_CALCULADO | KV_CAMPO_SIN_CALCULAR)), "marcas");
    char *s = kv_campo_visto(precio, "1234,5", NULL);
    COMPROBAR(strcmp(s, "1.234,50 €") == 0, "se verá «%s»", s);
    free(s);
    bool rojo;
    s = kv_campo_visto(campo(v, k, "total"), "-3", &rojo);
    COMPROBAR(rojo && strcmp(s, "3,00") == 0, "negativo sin signo: «%s»", s);
    free(s);
    COMPROBAR(precio->marcas & KV_CAMPO_SIN_ASPECTO, "sin aspecto");
    kv_campos_liberar(v, k);

    const kv_cambio c[] = {{4, "1.234,5"}, {8, "0,5"}, {11, "a mano"}};
    kv_calculado *q;
    k = kv_doc_calcular(d, c, 3, &q);
    COMPROBAR(k == 2 && strcmp(q[0].nombre, "suma") == 0 && strcmp(q[0].valor, "1335") == 0 && strcmp(q[1].nombre, "total") == 0 &&
              strcmp(q[1].valor, "-1615,35") == 0, "%d calculados: %s, %s", k, k > 0 ? q[0].valor : "", k > 1 ? q[1].valor : "");
    kv_calculados_liberar(q, k);
    COMPROBAR(kv_doc_calcular(d, NULL, 0, &q) == 0 && !q, "sin cambios no hay nada que calcular");
    e = kv_doc_rellenar(d, c, 3, ruta, -1);
    COMPROBAR(e == KV_OK, "rellenar: %d", (int)e);
    kv_doc_cerrar(d);
    free(pdf);

    d = kv_doc_abrir(ruta, &e);
    COMPROBAR(d, "reabrir: %d", (int)e);
    if (!d) return;
    k = kv_doc_campos(d, 0, &v);
    VALOR(campo(v, k, "precio"), "1234,5");
    COMPROBAR(!(campo(v, k, "precio")->marcas & KV_CAMPO_SIN_ASPECTO), "al guardar se dibuja");
    VALOR(campo(v, k, "suma"), "1335");
    VALOR(campo(v, k, "total"), "-1615,35");
    VALOR(campo(v, k, "mano"), "a mano");
    COMPROBAR(!campo(v, k, "raro")->valor, "lo que no se entiende se queda como estaba");
    if (hay_letras()) {
        COMPROBAR(rojo_en(d, campo(v, k, "total")->caja), "el total negativo sale en rojo");
        COMPROBAR(!rojo_en(d, campo(v, k, "precio")->caja), "y el precio no");
    }
    kv_campos_liberar(v, k);
    const kv_cambio menos = {4, ""};
    k = kv_doc_calcular(d, &menos, 1, &q);
    COMPROBAR(k == 3 && strcmp(q[0].valor, "100.5") == 0, "al vaciar uno: %d", k);
    kv_calculados_liberar(q, k);
    kv_doc_cerrar(d);
    remove(ruta);
}

/* Un resultado y un valor de antes con tres decimales, en campos que ponen puntos de miles, siguen valiendo lo mismo. */
static void miles(void) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R 5 0 R 6 0 R 7 0 R] /CO [5 0 R 7 0 R] /DA (/Helv 0 Tf 0 g) >> >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 300 100] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [4 0 R 5 0 R 6 0 R 7 0 R] >>",
        "<< /Subtype /Widget /FT /Tx /T (unidades) /Rect [0 10 40 30] >>",
        "<< /Subtype /Widget /FT /Tx /T (total) /Ff 1 /Rect [40 10 80 30] /AA << /C << /S /JavaScript /JS (event.value = getField\\('unidades'\\).value / 1000) >> "
        "/F << /S /JavaScript /JS (" NUM ") >> >> >>",
        "<< /Subtype /Widget /FT /Tx /T (viejo) /Rect [80 10 120 30] /V (1.234)" AF("F", NUM) " >>",
        "<< /Subtype /Widget /FT /Tx /T (doble) /Ff 1 /Rect [120 10 160 30]" AF("C", "event.value = getField\\('total'\\).value * 2 + getField\\('viejo'\\).value") " >>",
    };
    char ruta[64], b[4096] = "";
    snprintf(ruta, sizeof(ruta), "/tmp/kv_miles_%d.pdf", (int)getpid());
    size_t n;
    kv_err e;
    uint8_t *pdf = pdf_de(obj, 7, &n);
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_campo *v;
    int k = kv_doc_campos(d, 0, &v);
    VALOR(campo(v, k, "viejo"), "1,234");
    const kv_cambio c[] = {{4, "1234"}, {6, campo(v, k, "viejo")->valor}};
    kv_calculado *q;
    int m = kv_doc_calcular(d, c, 2, &q);
    COMPROBAR(m == 2 && strcmp(q[0].valor, "1,234") == 0 && strcmp(q[1].valor, "3.702") == 0, "%d: %s", m, m ? q[0].valor : "");
    for (int i = 0; i < 2 && m; i++) {
        char *s = kv_campo_visto(campo(v, k, i ? "viejo" : "total"), i ? c[1].valor : q[0].valor, NULL);
        COMPROBAR(strcmp(s, "1,23 €") == 0, "se ve «%s»", s);
        free(s);
    }
    kv_calculados_liberar(q, m);
    COMPROBAR(kv_doc_rellenar(d, c, 2, ruta, -1) == KV_OK, "rellenar");
    kv_campos_liberar(v, k);
    kv_doc_cerrar(d);
    d = kv_doc_abrir(ruta, &e);
    k = kv_doc_campos(d, 0, &v);
    VALOR(campo(v, k, "total"), "1,234");
    VALOR(campo(v, k, "viejo"), "1,234");
    VALOR(campo(v, k, "doble"), "3.702");
    kv_campos_liberar(v, k);
    kv_doc_cerrar(d);
    FILE *f = fopen(ruta, "rb"); /* en el fichero, con punto: «1.234» en hexadecimal */
    int veces = 0;
    if (f && fseek(f, (long)n, SEEK_SET) == 0) b[fread(b, 1, sizeof(b) - 1, f)] = 0;
    if (f) fclose(f);
    for (const char *p = b; (p = strstr(p, "/V <312E323334>")); p++) veces++;
    COMPROBAR(veces == 2, "guardado con punto, %d", veces);
    remove(ruta);
    free(pdf);
}

int main(void) {
    for (int i = 0; i < 2; i++) {
        formatos();
        cuentas();
        documento();
        miles();
        if (!setlocale(LC_ALL, "es_ES.UTF-8")) setlocale(LC_ALL, "de_DE.UTF-8"); /* coma decimal */
    }
    return fallos != 0;
}
