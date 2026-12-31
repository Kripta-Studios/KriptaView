/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que obrero.js llama del núcleo. Las listas salen en JSON con los nombres de campo de kv.h (free); las cadenas entran en
 * UTF-8 y las suelta quien llama. */
#include <emscripten.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kv.h"

#define EXPORTAR(tipo, nombre, ...) \
    tipo nombre(__VA_ARGS__);        \
    EMSCRIPTEN_KEEPALIVE tipo nombre(__VA_ARGS__)

/* ==================== JSON ==================== */

typedef struct json { char *s; size_t n, cap; bool mal; } json;

static void poner(json *j, const char *s, size_t n) {
    if (j->mal) return;
    if (j->n + n + 1 > j->cap) {
        size_t cap = (j->n + n + 1) * 2;
        char *m = realloc(j->s, cap);
        if (!m) {
            j->mal = true;
            return;
        }
        j->s = m;
        j->cap = cap;
    }
    memcpy(j->s + j->n, s, n);
    j->n += n;
    j->s[j->n] = 0;
}

static void lit(json *j, const char *s) { poner(j, s, strlen(s)); }

/* Coma si hace falta: no va detrás de «[», «{» ni «:». */
static void separar(json *j) {
    if (j->n && !strchr("[{:", j->s[j->n - 1])) lit(j, ",");
}
static void abrir(json *j, const char *c) { separar(j); lit(j, c); }
static void campo(json *j, const char *nombre) {
    separar(j);
    lit(j, "\"");
    lit(j, nombre);
    lit(j, "\":");
}
static void numero(json *j, double v) {
    char b[32];
    separar(j);
    if (!isfinite(v)) {
        lit(j, "null");
        return;
    }
    int n = snprintf(b, sizeof(b), v == floor(v) && fabs(v) < 1e15 ? "%.0f" : "%.9g", v);
    poner(j, b, (size_t)n);
}
static void cadena(json *j, const char *s) {
    separar(j);
    if (!s) {
        lit(j, "null");
        return;
    }
    lit(j, "\"");
    while (*s) {
        size_t n = 0;
        while ((unsigned char)s[n] >= 0x20 && s[n] != '"' && s[n] != '\\') n++;
        poner(j, s, n);
        s += n;
        if (*s) {
            char b[8];
            int k = snprintf(b, sizeof(b), "\\u%04x", (unsigned char)*s++);
            poner(j, b, (size_t)k);
        }
    }
    lit(j, "\"");
}
static void c_num(json *j, const char *nombre, double v) { campo(j, nombre); numero(j, v); }
static void c_cad(json *j, const char *nombre, const char *s) { campo(j, nombre); cadena(j, s); }
static void c_sino(json *j, const char *nombre, bool v) { campo(j, nombre); lit(j, v ? "true" : "false"); }
static void c_caja(json *j, kv_rect r) {
    campo(j, "caja");
    lit(j, "[");
    numero(j, r.x0);
    numero(j, r.y0);
    numero(j, r.x1);
    numero(j, r.y1);
    lit(j, "]");
}
static void c_destino(json *j, kv_destino d) {
    campo(j, "destino");
    lit(j, "{");
    c_num(j, "pagina", d.pagina);
    c_num(j, "x", d.x);
    c_num(j, "y", d.y);
    c_num(j, "zoom", d.zoom);
    lit(j, "}");
}
static char *acabar(json *j) {
    if (!j->mal) return j->s;
    free(j->s);
    return NULL;
}

/* ==================== Documento ==================== */

EXPORTAR(void, web_letras, void) { kv_fuentes("/letras"); }

/* `datos` tiene que vivir hasta cerrar. */
EXPORTAR(kv_doc *, web_abrir, const uint8_t *datos, size_t n, const char *clave, int *error) {
    kv_err e = KV_OK;
    kv_doc *d = kv_doc_abrir_memoria_clave(datos, n, clave, &e);
    *error = (int)e;
    return d;
}

/* Los tamaños de [desde, desde + n), de dos en dos. */
EXPORTAR(void, web_tamanos, kv_doc *d, int desde, int n, float *t) {
    for (int i = 0; i < n; i++) kv_doc_tam(d, desde + i, t + 2 * i, t + 2 * i + 1);
}

/* RGBA sin huecos entre filas. */
EXPORTAR(int, web_pintar, kv_doc *d, int pagina, int ancho, int alto, int x, int y, int w, int h, int giro, int tema,
        int hilos, uint8_t *px) {
    kv_pintar p = {.pagina = pagina, .ancho = ancho, .alto = alto, .x = x, .y = y, .w = w, .h = h, .giro = giro,
                   .pixel = KV_RGBA, .tema = (kv_tema)tema, .hilos = hilos};
    return kv_doc_pintar(d, &p, px, (size_t)w * 4);
}

EXPORTAR(char *, web_meta, kv_doc *d) {
    static const char *const claves[] = {"Title", "Author", "Subject", "Keywords", "Creator", "Producer", "CreationDate",
                                         "ModDate", "Version"};
    json j = {0};
    lit(&j, "{");
    for (size_t i = 0; i < sizeof(claves) / sizeof(claves[0]); i++) {
        char *v = kv_doc_meta(d, claves[i]);
        if (v) c_cad(&j, claves[i], v);
        free(v);
    }
    lit(&j, "}");
    return acabar(&j);
}

EXPORTAR(char *, web_etiquetas, kv_doc *d) {
    json j = {0};
    lit(&j, "[");
    for (int i = 0, n = kv_doc_paginas(d); i < n; i++) {
        char *v = kv_doc_etiqueta(d, i);
        cadena(&j, v);
        free(v);
    }
    lit(&j, "]");
    return acabar(&j);
}

/* ==================== Índice, enlaces, notas ==================== */

EXPORTAR(char *, web_indice, kv_doc *d) {
    kv_entrada *v = NULL;
    int n = kv_doc_indice(d, &v);
    json j = {0};
    lit(&j, "[");
    for (int i = 0; i < n; i++) {
        abrir(&j, "{");
        c_cad(&j, "titulo", v[i].titulo);
        c_num(&j, "nivel", v[i].nivel);
        c_sino(&j, "abierta", v[i].abierta);
        c_destino(&j, v[i].destino);
        c_cad(&j, "uri", v[i].uri);
        lit(&j, "}");
    }
    lit(&j, "]");
    kv_indice_liberar(v, n);
    return acabar(&j);
}

static void enlaces(json *j, const kv_enlace *v, int n) {
    for (int i = 0; i < n; i++) {
        abrir(j, "{");
        c_caja(j, v[i].caja);
        c_destino(j, v[i].destino);
        c_cad(j, "uri", v[i].uri);
        lit(j, "}");
    }
}

/* Los del PDF y, detrás, las direcciones escritas en el texto. */
EXPORTAR(char *, web_enlaces, kv_doc *d, int pagina) {
    kv_enlace *v = NULL, *mas = NULL;
    int n = kv_doc_enlaces(d, pagina, &v), m = 0;
    const kv_texto *t = kv_doc_texto(d, pagina);
    if (t) m = kv_texto_enlaces(t, v, n, &mas);
    json j = {0};
    lit(&j, "[");
    enlaces(&j, v, n);
    enlaces(&j, mas, m);
    lit(&j, "]");
    kv_enlaces_liberar(v, n);
    kv_enlaces_liberar(mas, m);
    if (t) kv_texto_soltar(t);
    return acabar(&j);
}

EXPORTAR(char *, web_notas, kv_doc *d, int pagina) {
    kv_nota *v = NULL;
    int n = kv_doc_notas(d, pagina, &v);
    json j = {0};
    lit(&j, "[");
    for (int i = 0; i < n; i++) {
        const kv_nota *q = v + i;
        abrir(&j, "{");
        c_caja(&j, q->caja);
        c_cad(&j, "tipo", q->tipo);
        c_cad(&j, "autor", q->autor);
        c_cad(&j, "texto", q->texto);
        c_cad(&j, "fecha", q->fecha);
        c_num(&j, "clase", q->clase);
        c_num(&j, "id", q->id);
        c_num(&j, "color", q->color);
        c_num(&j, "opacidad", q->opacidad);
        c_num(&j, "grosor", q->grosor);
        c_sino(&j, "recolorea", q->recolorea);
        campo(&j, "cuadros"); /* x0..x3, y0..y3 de cada uno */
        lit(&j, "[");
        for (int k = 0; q->cuadros && k < q->n_cuadros; k++) {
            for (int c = 0; c < 4; c++) numero(&j, q->cuadros[k].x[c]);
            for (int c = 0; c < 4; c++) numero(&j, q->cuadros[k].y[c]);
        }
        lit(&j, "]");
        campo(&j, "puntos");
        lit(&j, "[");
        for (int k = 0; q->puntos && k < q->n_puntos; k++) {
            numero(&j, q->puntos[k].x);
            numero(&j, q->puntos[k].y);
        }
        lit(&j, "]");
        campo(&j, "tramos");
        lit(&j, "[");
        for (int k = 0; q->tramos && k < q->n_tramos; k++) numero(&j, q->tramos[k]);
        lit(&j, "]");
        lit(&j, "}");
    }
    lit(&j, "]");
    kv_notas_liberar(v, n);
    return acabar(&j);
}

EXPORTAR(char *, web_campos, kv_doc *d, int pagina) {
    kv_campo *v = NULL;
    int n = kv_doc_campos(d, pagina, &v);
    json j = {0};
    lit(&j, "[");
    for (int i = 0; i < n; i++) {
        const kv_campo *q = v + i;
        bool rojo = false;
        char *visto = q->valor ? kv_campo_visto(q, q->valor, &rojo) : NULL;
        abrir(&j, "{");
        c_caja(&j, q->caja);
        c_num(&j, "tipo", q->tipo);
        c_num(&j, "marcas", q->marcas);
        c_num(&j, "id", q->id);
        c_cad(&j, "nombre", q->nombre);
        c_cad(&j, "rotulo", q->rotulo);
        c_cad(&j, "valor", q->valor);
        c_cad(&j, "visto", visto);
        c_sino(&j, "rojo", rojo);
        c_sino(&j, "marcado", q->marcado);
        campo(&j, "opciones");
        lit(&j, "[");
        for (int k = 0; k < q->n_opciones; k++) cadena(&j, q->opciones[k]);
        lit(&j, "]");
        c_num(&j, "elegida", q->elegida);
        c_num(&j, "largo", q->largo);
        c_num(&j, "cuerpo", q->cuerpo);
        c_sino(&j, "fija", q->fija);
        c_num(&j, "color", q->color);
        c_num(&j, "alineacion", q->alineacion);
        c_num(&j, "giro", q->giro);
        c_num(&j, "borde", q->borde);
        lit(&j, "}");
        free(visto);
    }
    lit(&j, "]");
    kv_campos_liberar(v, n);
    return acabar(&j);
}

/* ==================== Guardar ==================== */

typedef struct web_edicion {
    kv_cambio *campos;
    kv_nota_nueva *nuevas;
    kv_nota_cambio *notas;
    int n_campos, n_nuevas, n_notas;
} web_edicion;

/* Con sitio para los que se vayan a poner. Los punteros que se le den tienen que vivir hasta web_guardar. */
EXPORTAR(web_edicion *, web_edicion_nueva, int campos, int nuevas, int notas) {
    web_edicion *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->campos = calloc((size_t)campos + 1, sizeof(*e->campos));
    e->nuevas = calloc((size_t)nuevas + 1, sizeof(*e->nuevas));
    e->notas = calloc((size_t)notas + 1, sizeof(*e->notas));
    if (e->campos && e->nuevas && e->notas) return e;
    free(e->campos);
    free(e->nuevas);
    free(e->notas);
    free(e);
    return NULL;
}
EXPORTAR(void, web_edicion_campo, web_edicion *e, int id, const char *valor) {
    e->campos[e->n_campos++] = (kv_cambio){id, valor};
}
EXPORTAR(void, web_edicion_cambiar, web_edicion *e, int pagina, int id, bool borrar, int color, const char *texto,
        const kv_rect *caja) {
    e->notas[e->n_notas++] = (kv_nota_cambio){.pagina = pagina, .id = id, .borrar = borrar, .color = color, .texto = texto,
                                              .caja = caja};
}
EXPORTAR(void, web_edicion_anotar, web_edicion *e, int pagina, int clase, int color, float opacidad, const char *texto,
        const char *autor, const kv_cuad *cuadros, int n_cuadros, const kv_rect *caja,
        float cuerpo, const kv_punto *puntos, int n_puntos, const int *tramos, int n_tramos,
        float grosor) {
    kv_nota_nueva q = {.pagina = pagina, .clase = (kv_nota_clase)clase, .color = color, .opacidad = opacidad, .texto = texto,
                       .autor = autor, .cuadros = cuadros, .n_cuadros = n_cuadros, .cuerpo = cuerpo, .puntos = puntos,
                       .n_puntos = n_puntos, .tramos = tramos, .n_tramos = n_tramos, .grosor = grosor};
    if (caja) q.caja = *caja;
    e->nuevas[e->n_nuevas++] = q;
}
/* Suelta la edición. Devuelve el kv_err. */
EXPORTAR(int, web_guardar, kv_doc *d, web_edicion *e, const char *ruta) {
    kv_edicion c = {.campos = e->campos, .n_campos = e->n_campos, .nuevas = e->nuevas, .n_nuevas = e->n_nuevas,
                    .notas = e->notas, .n_notas = e->n_notas};
    kv_err r = kv_doc_guardar(d, &c, ruta, -1);
    free(e->campos);
    free(e->nuevas);
    free(e->notas);
    free(e);
    return (int)r;
}
