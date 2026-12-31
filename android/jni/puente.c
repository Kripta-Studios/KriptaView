/* SPDX-License-Identifier: AGPL-3.0-only */
/* Puente JNI: traduce Nucleo.java a kv.h. Sin estado global: cada documento abierto es una `sesion`.
 * Qué hilo puede llamar a cada función lo dice Nucleo.java, y Documento.java cuida de que nadie use una sesión cerrada.
 * Los textos cruzan como byte[] UTF-8: NewStringUTF espera otra cosa y aborta con lo que se encuentra en los PDF. */
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "encuadre.h"
#include "texturas.h"

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))
enum { MAX_HOJAS = 128, MAX_PIEZAS = 512, MAX_CAJAS = 256 };

typedef struct sesion {
    kv_doc *d;
    kva_encuadre *e;
    kv_teselas *t;
    kva_texturas tex;
    atomic_bool avisado;      /* ya hay un aviso de repintar sin atender */
    kv_hoja hojas[MAX_HOJAS]; /* del hilo de interfaz */
    kv_pieza piezas[MAX_PIEZAS];
} sesion;

typedef struct busqueda { kv_busqueda *b; jobject escucha; jint gen; } busqueda;

static jmethodID g_repintar, g_busqueda;
static jclass g_bytes, g_objeto;

static sesion *S(jlong p) { return (sesion *)(intptr_t)p; }
static const kv_texto *T(jlong p) { return (const kv_texto *)(intptr_t)p; }

static jbyteArray a_bytes(JNIEnv *j, const char *s) {
    if (!s) return NULL;
    jsize n = (jsize)strlen(s);
    jbyteArray a = (*j)->NewByteArray(j, n);
    if (a) (*j)->SetByteArrayRegion(j, a, 0, n, (const jbyte *)s);
    return a;
}

static char *de_bytes(JNIEnv *j, jbyteArray a) {
    if (!a) return NULL;
    jsize n = (*j)->GetArrayLength(j, a);
    char *s = malloc((size_t)n + 1);
    if (!s) return NULL;
    (*j)->GetByteArrayRegion(j, a, 0, n, (jbyte *)s);
    s[n] = 0;
    return s;
}

static void poner_bytes(JNIEnv *j, jobjectArray v, int i, const char *s) {
    jbyteArray b = a_bytes(j, s);
    if (!b) return;
    (*j)->SetObjectArrayElement(j, v, i, b);
    (*j)->DeleteLocalRef(j, b);
}

/* ---------- documento ---------- */

/* memset que el compilador no puede quitar */
static void borrar(char *s) {
    volatile char *p = s;
    while (p && *p) *p++ = 0;
}

static jlong f_abrir(JNIEnv *j, jclass k, jint fd, jbyteArray clave, jintArray err) {
    (void)k;
    kv_err e = KV_E_MEMORIA;
    sesion *s = calloc(1, sizeof(*s));
    if (s) {
        char *c = de_bytes(j, clave);
        s->d = c ? kv_doc_abrir_clave(NULL, fd, c, &e) : kv_doc_abrir_fd(fd, &e);
        borrar(c);
        free(c);
        if (s->d && !(s->e = kva_nuevo(s->d))) {
            kv_doc_cerrar(s->d);
            s->d = NULL;
            e = KV_E_MEMORIA;
        }
        if (!s->d) { free(s); s = NULL; }
    }
    jint v = s ? KV_OK : e;
    (*j)->SetIntArrayRegion(j, err, 0, 1, &v);
    return (jlong)(intptr_t)s;
}

static void al_repintar(void *ctx) {
    sesion *s = (sesion *)((char *)ctx - offsetof(sesion, tex));
    if (atomic_exchange(&s->avisado, true)) return;
    JNIEnv *j = kva_entorno();
    if (!j) return;
    (*j)->CallVoidMethod(j, s->tex.escucha, g_repintar);
    if ((*j)->ExceptionCheck(j)) (*j)->ExceptionClear(j);
}

static jboolean f_visor(JNIEnv *j, jclass k, jlong p, jobject escucha, jobjectArray tabla, jlong tope) {
    (void)k;
    sesion *s = S(p);
    if (!kva_texturas_iniciar(&s->tex, j, escucha, tabla)) return JNI_FALSE;
    kv_plataforma pl = {&s->tex, kva_tomar, kva_lista, kva_soltar, al_repintar, KV_RGBA, false};
    s->t = kv_teselas_nuevas(s->d, &pl, (size_t)tope);
    return s->t != NULL;
}

static void f_cerrar(JNIEnv *j, jclass k, jlong p) {
    (void)k;
    sesion *s = S(p);
    if (!s) return;
    if (s->t) kv_teselas_liberar(s->t);
    kva_texturas_acabar(&s->tex, j);
    kva_liberar(s->e);
    kv_doc_cerrar(s->d);
    free(s);
}

static jint f_paginas(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_doc_paginas(S(p)->d); }

static void f_tamano(JNIEnv *j, jclass k, jlong p, jint pagina, jfloatArray v) {
    (void)k;
    jfloat t[2];
    kv_doc_tam(S(p)->d, pagina, &t[0], &t[1]);
    (*j)->SetFloatArrayRegion(j, v, 0, 2, t);
}

static jbyteArray f_meta(JNIEnv *j, jclass k, jlong p, jbyteArray clave) {
    (void)k;
    char *c = de_bytes(j, clave), *r = c ? kv_doc_meta(S(p)->d, c) : NULL;
    jbyteArray a = a_bytes(j, r);
    free(r);
    free(c);
    return a;
}

static jbyteArray f_etiqueta(JNIEnv *j, jclass k, jlong p, jint pagina) {
    (void)k;
    char *r = kv_doc_etiqueta(S(p)->d, pagina);
    jbyteArray a = a_bytes(j, r);
    free(r);
    return a;
}

static void f_soltar_memoria(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; kv_doc_soltar_memoria(S(p)->d); }

static jint f_pintar(JNIEnv *j, jclass k, jlong p, jint pagina, jint ancho, jint alto, jint giro, jint tema,
                     jobject destino) {
    (void)k;
    uint8_t *px = (*j)->GetDirectBufferAddress(j, destino);
    if (!px || ancho <= 0 || alto <= 0 || (*j)->GetDirectBufferCapacity(j, destino) < (jlong)ancho * alto * 4) return -1;
    kv_pintar q = {.pagina = pagina, .ancho = ancho, .alto = alto, .w = ancho, .h = alto, .giro = giro,
                   .pixel = KV_RGBA, .tema = (kv_tema)tema, .hilos = 2, .prisa = KV_PORTADA};
    return kv_doc_pintar(S(p)->d, &q, px, (size_t)ancho * 4);
}

/* ---------- índice, enlaces y notas ---------- */

static jobjectArray f_indice(JNIEnv *j, jclass k, jlong p) {
    (void)k;
    kv_entrada *v = NULL;
    int n = kv_doc_indice(S(p)->d, &v);
    if (n < 0) n = 0;
    jobjectArray r = (*j)->NewObjectArray(j, 4, g_objeto, NULL);
    jintArray a = (*j)->NewIntArray(j, n * 3);
    jfloatArray b = (*j)->NewFloatArray(j, n * 3);
    jobjectArray t = (*j)->NewObjectArray(j, n, g_bytes, NULL), u = (*j)->NewObjectArray(j, n, g_bytes, NULL);
    if (r && a && b && t && u) {
        for (int i = 0; i < n; i++) {
            jint x[3] = {v[i].nivel, v[i].abierta, v[i].destino.pagina};
            jfloat y[3] = {v[i].destino.x, v[i].destino.y, v[i].destino.zoom};
            (*j)->SetIntArrayRegion(j, a, i * 3, 3, x);
            (*j)->SetFloatArrayRegion(j, b, i * 3, 3, y);
            poner_bytes(j, t, i, v[i].titulo);
            poner_bytes(j, u, i, v[i].uri);
        }
        (*j)->SetObjectArrayElement(j, r, 0, a);
        (*j)->SetObjectArrayElement(j, r, 1, b);
        (*j)->SetObjectArrayElement(j, r, 2, t);
        (*j)->SetObjectArrayElement(j, r, 3, u);
    } else {
        r = NULL; /* con OutOfMemoryError pendiente */
    }
    kv_indice_liberar(v, n);
    return r;
}

/* Los del documento y, detrás, las direcciones y correos escritos en el texto `t` (0: sin ellos). */
static jobjectArray f_enlaces(JNIEnv *j, jclass k, jlong p, jint pagina, jlong t) {
    (void)k;
    kv_enlace *del_pdf = NULL, *del_texto = NULL;
    int n_pdf = kv_doc_enlaces(S(p)->d, pagina, &del_pdf);
    if (n_pdf < 0) n_pdf = 0;
    int n_texto = t ? kv_texto_enlaces(T(t), del_pdf, n_pdf, &del_texto) : 0;
    if (n_texto < 0) n_texto = 0;
    int n = n_pdf + n_texto;
    jobjectArray r = (*j)->NewObjectArray(j, 3, g_objeto, NULL);
    jintArray a = (*j)->NewIntArray(j, n);
    jfloatArray b = (*j)->NewFloatArray(j, n * 7);
    jobjectArray u = (*j)->NewObjectArray(j, n, g_bytes, NULL);
    if (r && a && b && u) {
        for (int i = 0; i < n; i++) {
            const kv_enlace *v = i < n_pdf ? &del_pdf[i] : &del_texto[i - n_pdf];
            jint x = v->destino.pagina;
            jfloat y[7] = {v->caja.x0, v->caja.y0, v->caja.x1, v->caja.y1, v->destino.x, v->destino.y, v->destino.zoom};
            (*j)->SetIntArrayRegion(j, a, i, 1, &x);
            (*j)->SetFloatArrayRegion(j, b, i * 7, 7, y);
            poner_bytes(j, u, i, v->uri);
        }
        (*j)->SetObjectArrayElement(j, r, 0, a);
        (*j)->SetObjectArrayElement(j, r, 1, b);
        (*j)->SetObjectArrayElement(j, r, 2, u);
    } else {
        r = NULL;
    }
    kv_enlaces_liberar(del_pdf, n_pdf);
    kv_enlaces_liberar(del_texto, n_texto);
    return r;
}

static jobjectArray f_notas(JNIEnv *j, jclass k, jlong p, jint pagina) {
    (void)k;
    kv_nota *v = NULL;
    int n = kv_doc_notas(S(p)->d, pagina, &v);
    if (n < 0) n = 0;
    jobjectArray r = (*j)->NewObjectArray(j, 6, g_objeto, NULL), t[4];
    jintArray a = (*j)->NewIntArray(j, n * 3);
    jfloatArray b = (*j)->NewFloatArray(j, n * 5);
    for (int i = 0; i < 4; i++) t[i] = (*j)->NewObjectArray(j, n, g_bytes, NULL);
    if (r && a && b && t[0] && t[1] && t[2] && t[3]) {
        for (int i = 0; i < n; i++) {
            jint x[3] = {v[i].clase, v[i].id, v[i].color};
            jfloat y[5] = {v[i].caja.x0, v[i].caja.y0, v[i].caja.x1, v[i].caja.y1, v[i].opacidad};
            (*j)->SetIntArrayRegion(j, a, i * 3, 3, x);
            (*j)->SetFloatArrayRegion(j, b, i * 5, 5, y);
            poner_bytes(j, t[0], i, v[i].tipo);
            poner_bytes(j, t[1], i, v[i].autor);
            poner_bytes(j, t[2], i, v[i].texto);
            poner_bytes(j, t[3], i, v[i].fecha);
        }
        (*j)->SetObjectArrayElement(j, r, 0, a);
        (*j)->SetObjectArrayElement(j, r, 1, b);
        for (int i = 0; i < 4; i++) (*j)->SetObjectArrayElement(j, r, 2 + i, t[i]);
    } else {
        r = NULL;
    }
    kv_notas_liberar(v, n);
    return r;
}

/* ---------- formularios ---------- */

enum { CAMPO_I = 10, CAMPO_F = 7 }; /* números por campo; los lee Formulario.leer */

static jobjectArray f_campos(JNIEnv *j, jclass k, jlong p, jint pagina) {
    (void)k;
    kv_campo *v = NULL;
    int n = kv_doc_campos(S(p)->d, pagina, &v);
    if (n < 0) n = 0;
    jobjectArray r = (*j)->NewObjectArray(j, 6, g_objeto, NULL);
    jintArray a = (*j)->NewIntArray(j, n * CAMPO_I);
    jfloatArray b = (*j)->NewFloatArray(j, n * CAMPO_F);
    jobjectArray t[3], o = (*j)->NewObjectArray(j, n, g_objeto, NULL);
    for (int i = 0; i < 3; i++) t[i] = (*j)->NewObjectArray(j, n, g_bytes, NULL);
    if (r && a && b && o && t[0] && t[1] && t[2]) {
        for (int i = 0; i < n; i++) {
            const kv_campo *c = &v[i];
            jint x[CAMPO_I] = {c->tipo, (jint)c->marcas, c->id, c->marcado, c->elegida, c->largo,
                               c->color, c->alineacion, c->giro, c->fija};
            jfloat y[CAMPO_F] = {c->caja.x0, c->caja.y0, c->caja.x1, c->caja.y1, c->cuerpo, c->borde, c->unidad};
            (*j)->SetIntArrayRegion(j, a, i * CAMPO_I, CAMPO_I, x);
            (*j)->SetFloatArrayRegion(j, b, i * CAMPO_F, CAMPO_F, y);
            poner_bytes(j, t[0], i, c->nombre);
            poner_bytes(j, t[1], i, c->rotulo);
            poner_bytes(j, t[2], i, c->valor);
            jobjectArray q = c->n_opciones > 0 ? (*j)->NewObjectArray(j, c->n_opciones, g_bytes, NULL) : NULL;
            if (!q) continue;
            for (int l = 0; l < c->n_opciones; l++) poner_bytes(j, q, l, c->opciones[l]);
            (*j)->SetObjectArrayElement(j, o, i, q);
            (*j)->DeleteLocalRef(j, q);
        }
        (*j)->SetObjectArrayElement(j, r, 0, a);
        (*j)->SetObjectArrayElement(j, r, 1, b);
        for (int i = 0; i < 3; i++) (*j)->SetObjectArrayElement(j, r, 2 + i, t[i]);
        (*j)->SetObjectArrayElement(j, r, 5, o);
    } else {
        r = NULL;
    }
    kv_campos_liberar(v, n);
    return r;
}

static jint f_ancho_letra(JNIEnv *j, jclass k, jint unicode, jboolean fija) {
    (void)j, (void)k;
    return kv_letra_ancho((uint32_t)unicode, fija);
}

static void f_fuentes(JNIEnv *j, jclass k, jbyteArray carpeta) {
    (void)k;
    char *c = de_bytes(j, carpeta);
    if (c) kv_fuentes(c);
    free(c);
}

static jint f_tema_propio(JNIEnv *j, jclass k, jint papel) { (void)j; (void)k; return (jint)kv_tema_fondo_propio((uint32_t)papel); }
static jboolean f_tema_oscuro(JNIEnv *j, jclass k, jint tema) { (void)j; (void)k; return kv_tema_es_oscuro((kv_tema)tema); }
static jint f_tema_color(JNIEnv *j, jclass k, jint tema, jint rgb) {
    (void)j, (void)k;
    return (jint)kv_tema_color((kv_tema)tema, (uint32_t)rgb);
}

/* El tamaño de la letra de un campo con ese valor. `v`: caja, cuerpo, borde y unidad, como salen de f_campos. */
static jfloat f_cuerpo(JNIEnv *j, jclass k, jint tipo, jint marcas, jint giro, jboolean fija, jfloatArray v, jbyteArray valor) {
    (void)k;
    jfloat y[CAMPO_F];
    (*j)->GetFloatArrayRegion(j, v, 0, CAMPO_F, y);
    char *s = de_bytes(j, valor);
    kv_campo c = {.caja = {y[0], y[1], y[2], y[3]}, .tipo = (kv_campo_tipo)tipo, .marcas = (unsigned)marcas, .giro = giro,
                  .fija = fija, .cuerpo = y[4], .borde = y[5], .unidad = y[6]};
    jfloat r = kv_campo_cuerpo(&c, s ? s : "");
    free(s);
    return r;
}

static jint f_guardable(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_doc_guardable(S(p)->d); }
static jboolean f_falta(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_teselas_avisar(S(p)->t); }
static jboolean f_cambiado(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_doc_cambiado(S(p)->d); }
static void f_asegurar(JNIEnv *j, jclass k, jlong p, jbyteArray carpeta) {
    (void)k;
    char *c = de_bytes(j, carpeta);
    kv_doc_asegurar(S(p)->d, c);
    free(c);
}
static jboolean f_firmado(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return (kv_doc_rasgos(S(p)->d) & KV_DOC_FIRMADO) != 0; }

/* Todo lo que se pide de más al leer una edición de Java, para soltarlo junto. */
typedef struct bolsa { void **v; int n, cap; bool mal; } bolsa;

static void *a_la_bolsa(bolsa *b, void *p) {
    if (p && b->n < b->cap) b->v[b->n++] = p;
    else b->mal = true;
    return p;
}

static char *texto_de(JNIEnv *j, bolsa *b, jobjectArray v, int i) {
    jbyteArray a = (*j)->GetObjectArrayElement(j, v, i);
    if (!a) return NULL;
    char *s = a_la_bolsa(b, de_bytes(j, a));
    (*j)->DeleteLocalRef(j, a);
    return s;
}

/* Copia de una tabla de int o de float que está dentro de otra; en *n, cuántos. */
static void *tabla_de(JNIEnv *j, bolsa *b, jobjectArray v, int i, bool enteros, int *n) {
    jobject a = (*j)->GetObjectArrayElement(j, v, i);
    *n = a ? (*j)->GetArrayLength(j, a) : 0;
    if (!a) return NULL;
    void *p = a_la_bolsa(b, malloc((size_t)*n * 4 + 4));
    if (p && enteros) (*j)->GetIntArrayRegion(j, a, 0, *n, p);
    else if (p) (*j)->GetFloatArrayRegion(j, a, 0, *n, p);
    (*j)->DeleteLocalRef(j, a);
    return p;
}

/* `que`: página, clase y color; `medidas`: caja, opacidad y grosor; `cual`: página, id, borrar y color. */
static jint f_guardar(JNIEnv *j, jclass k, jlong p, jintArray campos, jobjectArray valores, jintArray que, jfloatArray medidas,
                      jobjectArray texto, jobjectArray puntos, jobjectArray tramos, jintArray cual, jobjectArray otro,
                      jintArray ids, jbyteArray ruta) {
    (void)k;
    int nc = (*j)->GetArrayLength(j, campos), nn = (*j)->GetArrayLength(j, texto), nm = (*j)->GetArrayLength(j, otro);
    size_t cap = (size_t)nc + 3 * (size_t)nn + (size_t)nm + 8;
    bolsa b = {.v = calloc(cap, sizeof(void *))};
    if (b.v) b.cap = (int)cap;
    kv_cambio *c = a_la_bolsa(&b, calloc((size_t)nc + 1, sizeof(*c)));
    kv_nota_nueva *v = a_la_bolsa(&b, calloc((size_t)nn + 1, sizeof(*v)));
    kv_nota_cambio *m = a_la_bolsa(&b, calloc((size_t)nm + 1, sizeof(*m)));
    int *id = a_la_bolsa(&b, calloc((size_t)nn + 1, sizeof(int)));
    char *r = a_la_bolsa(&b, de_bytes(j, ruta));
    for (int i = 0; i < nc && !b.mal; i++) {
        jint x;
        (*j)->GetIntArrayRegion(j, campos, i, 1, &x);
        c[i] = (kv_cambio){x, texto_de(j, &b, valores, i)};
    }
    for (int i = 0; i < nn && !b.mal; i++) {
        jint x[3];
        jfloat y[6];
        int n;
        (*j)->GetIntArrayRegion(j, que, i * 3, 3, x);
        (*j)->GetFloatArrayRegion(j, medidas, i * 6, 6, y);
        v[i] = (kv_nota_nueva){.pagina = x[0], .clase = (kv_nota_clase)x[1], .color = x[2], .caja = {y[0], y[1], y[2], y[3]},
                               .opacidad = y[4], .grosor = y[5], .texto = texto_de(j, &b, texto, i)};
        float *q = tabla_de(j, &b, puntos, i, false, &n);
        if (!q) continue;
        if (v[i].clase == KV_NOTA_TRAZO) {
            v[i].puntos = (const kv_punto *)q;
            v[i].n_puntos = n / 2;
            v[i].tramos = tabla_de(j, &b, tramos, i, true, &v[i].n_tramos);
            continue;
        }
        /* de x, y, x, y... a como los quiere kv_cuad, en el sitio */
        for (int l = 0; l + 8 <= n; l += 8) {
            kv_cuad z;
            for (int e = 0; e < 4; e++) { z.x[e] = q[l + e * 2]; z.y[e] = q[l + e * 2 + 1]; }
            memcpy(q + l, &z, sizeof(z));
        }
        v[i].cuadros = (const kv_cuad *)q;
        v[i].n_cuadros = n / 8;
    }
    for (int i = 0; i < nm && !b.mal; i++) {
        jint x[4];
        (*j)->GetIntArrayRegion(j, cual, i * 4, 4, x);
        m[i] = (kv_nota_cambio){x[0], x[1], x[2] != 0, x[3], texto_de(j, &b, otro, i)};
    }
    kv_edicion e = {.campos = c, .n_campos = nc, .nuevas = v, .n_nuevas = nn, .notas = m, .n_notas = nm, .ids = id};
    kv_err err = b.mal ? KV_E_MEMORIA : kv_doc_guardar(S(p)->d, &e, r, -1);
    if (!err && nn) (*j)->SetIntArrayRegion(j, ids, 0, nn, id);
    for (int i = 0; i < b.n; i++) free(b.v[i]);
    free(b.v);
    return err;
}

/* ---------- capas y adjuntos ---------- */

static jobjectArray f_capas(JNIEnv *j, jclass k, jlong p) {
    (void)k;
    kv_capa *v = NULL;
    int n = kv_doc_capas(S(p)->d, &v);
    if (n < 0) n = 0;
    jobjectArray r = (*j)->NewObjectArray(j, 2, g_objeto, NULL), t = (*j)->NewObjectArray(j, n, g_bytes, NULL);
    jintArray a = (*j)->NewIntArray(j, n * 4);
    if (r && a && t) {
        for (int i = 0; i < n; i++) {
            jint x[4] = {v[i].id, v[i].nivel, v[i].grupo, (v[i].encendida ? 1 : 0) | (v[i].bloqueada ? 2 : 0) | (v[i].aparte ? 4 : 0)};
            (*j)->SetIntArrayRegion(j, a, i * 4, 4, x);
            poner_bytes(j, t, i, v[i].nombre);
        }
        (*j)->SetObjectArrayElement(j, r, 0, a);
        (*j)->SetObjectArrayElement(j, r, 1, t);
    } else {
        r = NULL;
    }
    kv_capas_liberar(v, n);
    return r;
}

static jint f_capa_poner(JNIEnv *j, jclass k, jlong p, jint id, jboolean si) {
    (void)j; (void)k;
    return kv_doc_capa_poner(S(p)->d, id, si);
}

static void f_capas_reponer(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; kv_doc_capas_reponer(S(p)->d); }

static jobjectArray f_adjuntos(JNIEnv *j, jclass k, jlong p, jint pagina) {
    (void)k;
    kv_adjunto *v = NULL;
    int n = kv_doc_adjuntos(S(p)->d, pagina, &v);
    if (n < 0) n = 0;
    jobjectArray r = (*j)->NewObjectArray(j, 6, g_objeto, NULL), t[3];
    jintArray a = (*j)->NewIntArray(j, n);
    jlongArray l = (*j)->NewLongArray(j, n);
    jfloatArray b = (*j)->NewFloatArray(j, n * 4);
    for (int i = 0; i < 3; i++) t[i] = (*j)->NewObjectArray(j, n, g_bytes, NULL);
    if (r && a && l && b && t[0] && t[1] && t[2]) {
        for (int i = 0; i < n; i++) {
            jint x = v[i].id;
            jlong y = v[i].tam;
            jfloat z[4] = {v[i].caja.x0, v[i].caja.y0, v[i].caja.x1, v[i].caja.y1};
            (*j)->SetIntArrayRegion(j, a, i, 1, &x);
            (*j)->SetLongArrayRegion(j, l, i, 1, &y);
            (*j)->SetFloatArrayRegion(j, b, i * 4, 4, z);
            poner_bytes(j, t[0], i, v[i].nombre);
            poner_bytes(j, t[1], i, v[i].descripcion);
            poner_bytes(j, t[2], i, v[i].fecha);
        }
        (*j)->SetObjectArrayElement(j, r, 0, a);
        (*j)->SetObjectArrayElement(j, r, 1, l);
        (*j)->SetObjectArrayElement(j, r, 2, b);
        for (int i = 0; i < 3; i++) (*j)->SetObjectArrayElement(j, r, 3 + i, t[i]);
    } else {
        r = NULL;
    }
    kv_adjuntos_liberar(v, n);
    return r;
}

static jint f_adjunto_guardar(JNIEnv *j, jclass k, jlong p, jint id, jint fd, jlong tope, jlongArray escritos) {
    (void)k;
    int64_t n = 0;
    jint err = kv_doc_adjunto_guardar(S(p)->d, id, fd, tope, &n);
    jlong x = n;
    (*j)->SetLongArrayRegion(j, escritos, 0, 1, &x);
    return err;
}

/* ---------- relevo: el mismo documento, vuelto a abrir tras guardarlo ---------- */

/* Pide al nuevo lo que ahora enseña el viejo. true: ya lo tiene todo nítido, y cambiarlos no se notará. */
static jboolean f_calentar(JNIEnv *j, jclass k, jlong nuevo, jlong viejo, jint tema) {
    (void)j; (void)k;
    sesion *b = S(nuevo);
    kva_encuadre *e = S(viejo)->e;
    if (!b->t) return JNI_TRUE;
    atomic_store(&b->avisado, false);
    int vis = 0;
    kva_hojas(e, 0.0, 0.0, b->hojas, MAX_HOJAS, &vis);
    kv_fotograma f = {.hojas = b->hojas, .n = vis, .n_visibles = vis, .ventana_w = e->vw, .ventana_h = e->vh,
                      .giro = kv_vista_giro_actual(e->v), .tema = (kv_tema)tema};
    int m = kv_teselas_fotograma(b->t, &f, b->piezas, MAX_PIEZAS);
    double falta = 0.0;
    for (int i = 0; i < vis; i++) {
        const kv_hoja *h = &b->hojas[i];
        falta += fmax(0.0, fmin(h->x + h->ancho, e->vw) - fmax(h->x, 0.0)) * fmax(0.0, fmin(h->y + h->alto, e->vh) - fmax(h->y, 0.0));
    }
    double toda = falta;
    for (int i = 0; i < m; i++) {
        const kv_pieza *q = &b->piezas[i];
        if (!q->nitida || !q->textura) continue;
        falta -= fmax(0.0, fmin(q->x + q->w, e->vw) - fmax(q->x, 0.0)) * fmax(0.0, fmin(q->y + q->h, e->vh) - fmax(q->y, 0.0));
    }
    return falta <= toda * 0.005;
}

/* El nuevo se queda con el encuadre del viejo. */
static jboolean f_relevar(JNIEnv *j, jclass k, jlong nuevo, jlong viejo) {
    (void)j; (void)k;
    sesion *b = S(nuevo), *a = S(viejo);
    if (!kva_cambiar_doc(a->e, b->d)) return JNI_FALSE;
    kva_encuadre *e = a->e;
    a->e = b->e; /* solo para liberarlo */
    b->e = e;
    return JNI_TRUE;
}

/* ---------- texto ---------- */

static jlong f_texto(JNIEnv *j, jclass k, jlong p, jint pagina) {
    (void)j; (void)k;
    return (jlong)(intptr_t)kv_doc_texto(S(p)->d, pagina);
}
static void f_texto_soltar(JNIEnv *j, jclass k, jlong t) { (void)j; (void)k; if (t) kv_texto_soltar(T(t)); }
static jint f_texto_n(JNIEnv *j, jclass k, jlong t) { (void)j; (void)k; return kv_texto_n(T(t)); }

static jint f_texto_punto(JNIEnv *j, jclass k, jlong t, jfloat x, jfloat y, jfloat margen) {
    (void)j; (void)k;
    return kv_texto_en_punto(T(t), x, y, margen);
}

static jint f_texto_car(JNIEnv *j, jclass k, jlong t, jfloat x, jfloat y, jfloat margen) {
    (void)j; (void)k;
    return kv_texto_car_en_punto(T(t), x, y, margen);
}

static jlong tramo(int a, int b) { return ((jlong)a << 32) | (jlong)(uint32_t)b; }

static jlong f_texto_palabra(JNIEnv *j, jclass k, jlong t, jint i) {
    (void)j; (void)k;
    int a = i, b = i;
    kv_texto_palabra(T(t), i, &a, &b);
    return tramo(a, b);
}

static jlong f_texto_linea(JNIEnv *j, jclass k, jlong t, jint i) {
    (void)j; (void)k;
    int a = i, b = i;
    kv_texto_linea(T(t), i, &a, &b);
    return tramo(a, b);
}

static jbyteArray f_texto_utf8(JNIEnv *j, jclass k, jlong t, jint a, jint b) {
    (void)k;
    char *s = kv_texto_utf8(T(t), a, b);
    jbyteArray r = a_bytes(j, s);
    free(s);
    return r;
}

static jint f_texto_parrafos(JNIEnv *j, jclass k, jlong t, jint largo, jintArray fin) {
    (void)k;
    int v[1024], tope = (*j)->GetArrayLength(j, fin);
    int n = kva_parrafos(T(t), largo, v, tope < N(v) ? tope : N(v));
    (*j)->SetIntArrayRegion(j, fin, 0, n, (const jint *)v);
    return n;
}

/* Caja que envuelve [a, b), en puntos de página. */
static jboolean f_texto_caja(JNIEnv *j, jclass k, jlong t, jint a, jint b, jfloatArray r) {
    (void)k;
    kv_cuad q[MAX_CAJAS];
    int n = kv_texto_cajas(T(t), a, b, q, MAX_CAJAS);
    if (n > MAX_CAJAS) n = MAX_CAJAS;
    if (n <= 0) return JNI_FALSE;
    jfloat c[4] = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (int i = 0; i < n; i++) {
        for (int l = 0; l < 4; l++) {
            c[0] = fminf(c[0], q[i].x[l]);
            c[1] = fminf(c[1], q[i].y[l]);
            c[2] = fmaxf(c[2], q[i].x[l]);
            c[3] = fmaxf(c[3], q[i].y[l]);
        }
    }
    (*j)->SetFloatArrayRegion(j, r, 0, 4, c);
    return JNI_TRUE;
}

/* Los cuadriláteros de [a, b), en puntos de página: x, y de cada esquina. */
static jfloatArray f_texto_cuadros(JNIEnv *j, jclass k, jlong t, jint a, jint b) {
    (void)k;
    int n = kv_texto_cajas(T(t), a, b, NULL, 0);
    kv_cuad *q = n > 0 ? malloc((size_t)n * sizeof(*q)) : NULL;
    if (!q) n = 0;
    else kv_texto_cajas(T(t), a, b, q, n);
    jfloatArray r = (*j)->NewFloatArray(j, n * 8);
    for (int i = 0; r && i < n; i++) {
        jfloat v[8];
        for (int l = 0; l < 4; l++) { v[l * 2] = q[i].x[l]; v[l * 2 + 1] = q[i].y[l]; }
        (*j)->SetFloatArrayRegion(j, r, i * 8, 8, v);
    }
    free(q);
    return r;
}

static jboolean f_columna(JNIEnv *j, jclass k, jlong t, jfloat x, jfloat y, jfloatArray r) {
    (void)k;
    kv_rect c;
    if (!kv_texto_bloque(T(t), x, y, &c)) return JNI_FALSE;
    (*j)->SetFloatArrayRegion(j, r, 0, 4, (const jfloat *)&c);
    return JNI_TRUE;
}

/* ---------- búsqueda ---------- */

static void al_buscar(void *ctx) {
    busqueda *b = ctx;
    JNIEnv *j = kva_entorno();
    if (!j) return;
    (*j)->CallVoidMethod(j, b->escucha, g_busqueda, b->gen);
    if ((*j)->ExceptionCheck(j)) (*j)->ExceptionClear(j);
}

static jlong f_buscar(JNIEnv *j, jclass k, jlong p, jobject escucha, jbyteArray consulta, jint opciones, jint pagina,
                      jint gen) {
    (void)k;
    busqueda *b = calloc(1, sizeof(*b));
    char *q = de_bytes(j, consulta);
    if (b && q) {
        b->gen = gen;
        b->escucha = (*j)->NewGlobalRef(j, escucha);
        b->b = kv_busqueda_nueva(S(p)->d, q, (unsigned)opciones, pagina, al_buscar, b);
        if (!b->b) (*j)->DeleteGlobalRef(j, b->escucha);
    }
    free(q);
    if (b && !b->b) { free(b); b = NULL; }
    return (jlong)(intptr_t)b;
}

/* r = página, desde, hasta, número y total. */
static jint f_buscar_cercano(JNIEnv *j, jclass k, jlong p, jint pagina, jint car, jint sentido, jintArray r) {
    (void)k;
    kv_hallazgo h;
    int numero, total;
    kv_cerca c = kv_busqueda_cercano(((busqueda *)(intptr_t)p)->b, pagina, car, sentido, &h, &numero, &total);
    jint v[5] = {h.pagina, h.desde, h.hasta, numero, total};
    (*j)->SetIntArrayRegion(j, r, 0, 5, v);
    return c;
}

/* Se llama en cada fotograma: sin reservar memoria. */
static jint f_buscar_pagina(JNIEnv *j, jclass k, jlong p, jint pagina, jintArray v) {
    (void)k;
    kv_hallazgo h[512];
    int tope = (*j)->GetArrayLength(j, v) / 3;
    int n = kv_busqueda_pagina(((busqueda *)(intptr_t)p)->b, pagina, h, tope < N(h) ? tope : N(h));
    if (n > 0) (*j)->SetIntArrayRegion(j, v, 0, n * 3, (const jint *)h);
    return n;
}

static void f_buscar_estado(JNIEnv *j, jclass k, jlong p, jintArray v) {
    (void)k;
    int n = 0, vistas = 0;
    bool fin = false;
    kv_busqueda_estado(((busqueda *)(intptr_t)p)->b, &n, &vistas, &fin);
    jint r[4] = {n, vistas, fin, kv_busqueda_sin_leer(((busqueda *)(intptr_t)p)->b)};
    (*j)->SetIntArrayRegion(j, v, 0, 4, r);
}

static void f_buscar_cerrar(JNIEnv *j, jclass k, jlong p) {
    (void)k;
    busqueda *b = (busqueda *)(intptr_t)p;
    if (!b) return;
    kv_busqueda_cerrar(b->b);
    (*j)->DeleteGlobalRef(j, b->escucha);
    free(b);
}

/* ---------- encuadre (hilo de interfaz) ---------- */

static void f_ventana(JNIEnv *j, jclass k, jlong p, jint w, jint h, jint rs, jint ri, jint rv) {
    (void)j; (void)k;
    kva_ventana(S(p)->e, w, h, rs, ri, rv);
}
static void f_modo(JNIEnv *j, jclass k, jlong p, jint modo, jint columnas, jboolean portada) {
    (void)j; (void)k;
    kva_modo(S(p)->e, (kv_modo)modo, columnas, portada);
}
static void f_giro(JNIEnv *j, jclass k, jlong p, jint g) { (void)j; (void)k; kva_giro(S(p)->e, g); }
static void f_ajustar(JNIEnv *j, jclass k, jlong p, jint a) { (void)j; (void)k; kv_vista_ajustar(S(p)->e->v, (kv_ajuste)a); }
static jdouble f_zoom_ajuste(JNIEnv *j, jclass k, jlong p, jint a) {
    (void)j; (void)k;
    return kva_zoom_ajuste(S(p)->e, (kv_ajuste)a);
}
static void f_zoom(JNIEnv *j, jclass k, jlong p, jdouble z, jdouble cx, jdouble cy) {
    (void)j; (void)k;
    kv_vista_zoom(S(p)->e->v, (float)z, (float)cx, (float)cy);
}
static jdouble f_zoom_actual(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_vista_zoom_actual(S(p)->e->v); }
static jint f_ajuste_actual(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_vista_ajuste_actual(S(p)->e->v); }

static void f_desplazar(JNIEnv *j, jclass k, jlong p, jdouble dx, jdouble dy, jdoubleArray r) {
    (void)k;
    jdouble v[2] = {0.0, 0.0};
    kv_vista_desplazar(S(p)->e->v, dx, dy, &v[0], &v[1]);
    if (r) (*j)->SetDoubleArrayRegion(j, r, 0, 2, v);
}

/* posición y total del recorrido vertical; posición y total del horizontal */
static void f_recorrido(JNIEnv *j, jclass k, jlong p, jdoubleArray r) {
    (void)k;
    kva_encuadre *e = S(p)->e;
    jdouble v[4], ancho;
    kva_recorrido(e, &v[0], &v[1]);
    kv_vista_posicion(e->v, &v[2], NULL, &ancho, NULL);
    v[3] = fmax(0.0, ancho - e->vw);
    (*j)->SetDoubleArrayRegion(j, r, 0, 4, v);
}
static void f_poner_recorrido(JNIEnv *j, jclass k, jlong p, jdouble x) {
    (void)j; (void)k;
    kva_poner_recorrido(S(p)->e, x);
}
static void f_lado(JNIEnv *j, jclass k, jlong p, jdouble x) { (void)j; (void)k; S(p)->e->lado = x; }
static jint f_pagina(JNIEnv *j, jclass k, jlong p) { (void)j; (void)k; return kv_vista_pagina(S(p)->e->v); }
static jint f_vecina(JNIEnv *j, jclass k, jlong p, jint pasos) { (void)j; (void)k; return kva_vecina(S(p)->e, pasos); }
static void f_ir_pagina(JNIEnv *j, jclass k, jlong p, jint g) { (void)j; (void)k; kva_ir_pagina(S(p)->e, g); }
static void f_restaurar(JNIEnv *j, jclass k, jlong p, jint g, jfloat y) { (void)j; (void)k; kva_restaurar(S(p)->e, g, y); }

static void f_ir(JNIEnv *j, jclass k, jlong p, jint g, jfloat x, jfloat y, jfloat zoom) {
    (void)j; (void)k;
    /* un zoom fijo se pensó para un monitor: en el teléfono se conserva el que haya */
    kv_destino d = {g, x, y, zoom > 0.0f ? 0.0f : zoom};
    kva_encuadre *e = S(p)->e;
    e->lado = 0.0;
    kv_vista_ir(e->v, &d);
    kv_ajuste a = kv_vista_ajuste_actual(e->v);
    if (e->modo == KV_PAGINA && a != KV_LIBRE) kv_vista_ajustar(e->v, a); /* cada fila, con su propio ajuste */
}
static jboolean f_atras(JNIEnv *j, jclass k, jlong p) {
    (void)j; (void)k;
    S(p)->e->lado = 0.0;
    return kv_vista_atras(S(p)->e->v);
}
static jboolean f_adelante(JNIEnv *j, jclass k, jlong p) {
    (void)j; (void)k;
    S(p)->e->lado = 0.0;
    return kv_vista_adelante(S(p)->e->v);
}
static void f_mostrar(JNIEnv *j, jclass k, jlong p, jint g, jfloat x0, jfloat y0, jfloat x1, jfloat y1) {
    (void)j; (void)k;
    kva_mostrar(S(p)->e, g, (kv_rect){x0, y0, x1, y1});
}

/* La página del punto y el punto en ella; si cae fuera de toda hoja, ~página. */
static jint f_a_pagina(JNIEnv *j, jclass k, jlong p, jdouble x, jdouble y, jfloatArray r) {
    (void)k;
    int g = 0;
    jfloat v[2];
    bool dentro = kva_a_pagina(S(p)->e, x, y, &g, &v[0], &v[1]);
    (*j)->SetFloatArrayRegion(j, r, 0, 2, v);
    return dentro ? g : ~g;
}
static void f_a_pantalla(JNIEnv *j, jclass k, jlong p, jint g, jfloat x, jfloat y, jdoubleArray r) {
    (void)k;
    jdouble v[2];
    kva_a_pantalla(S(p)->e, g, x, y, &v[0], &v[1]);
    (*j)->SetDoubleArrayRegion(j, r, 0, 2, v);
}

/* Cajas de [a, b) en pantalla: ocho números por cuadrilátero. Sin reservar memoria: se llama en cada fotograma. */
static jint f_cajas_pantalla(JNIEnv *j, jclass k, jlong p, jlong t, jint g, jint a, jint b, jfloatArray r) {
    (void)k;
    kv_cuad q[MAX_CAJAS];
    jfloat v[8 * MAX_CAJAS];
    int tope = (*j)->GetArrayLength(j, r) / 8, n = kv_texto_cajas(T(t), a, b, q, MAX_CAJAS);
    if (n > MAX_CAJAS) n = MAX_CAJAS;
    if (n > tope) n = tope;
    for (int i = 0; i < n; i++) {
        for (int l = 0; l < 4; l++) {
            double x, y;
            kva_a_pantalla(S(p)->e, g, q[i].x[l], q[i].y[l], &x, &y);
            v[i * 8 + l * 2] = (float)x;
            v[i * 8 + l * 2 + 1] = (float)y;
        }
    }
    if (n > 0) (*j)->SetFloatArrayRegion(j, r, 0, n * 8, v);
    return n < 0 ? 0 : n;
}

/* ---------- fotograma (hilo de interfaz) ---------- */

/* cuenta = {hojas visibles, piezas}; ids = página por hoja visible; hojas = x, y, ancho, alto;
 * ranuras = sitio en la tabla, o su complemento si la pieza va estirada; piezas = x, y, w, h, u0, v0, u1, v1. */
static void f_fotograma(JNIEnv *j, jclass k, jlong p, jdouble velocidad, jboolean gesto, jint tema, jintArray cuenta,
                        jintArray ids, jfloatArray hojas, jintArray ranuras, jfloatArray piezas) {
    (void)k;
    sesion *s = S(p);
    kva_encuadre *e = s->e;
    atomic_store(&s->avisado, false); /* antes de mirar: lo que llegue desde ahora vuelve a avisar */
    int vis = 0, n = kva_hojas(e, 1.5 * e->vh, velocidad, s->hojas, MAX_HOJAS, &vis);
    kv_fotograma f = {.hojas = s->hojas, .n = n, .n_visibles = vis, .ventana_w = e->vw, .ventana_h = e->vh,
                      .giro = kv_vista_giro_actual(e->v), .tema = (kv_tema)tema, .velocidad = velocidad,
                      .en_gesto = gesto};
    int m = s->t ? kv_teselas_fotograma(s->t, &f, s->piezas, MAX_PIEZAS) : 0;

    jint c[2], ti[MAX_PIEZAS];
    jfloat tf[MAX_PIEZAS * 8];
    int tope_h = (*j)->GetArrayLength(j, ids), tope_p = (*j)->GetArrayLength(j, ranuras);
    if (vis > tope_h) vis = tope_h;
    if (m > tope_p) m = tope_p;
    for (int i = 0; i < vis; i++) {
        ti[i] = s->hojas[i].pagina;
        tf[i * 4] = (float)s->hojas[i].x;
        tf[i * 4 + 1] = (float)s->hojas[i].y;
        tf[i * 4 + 2] = (float)s->hojas[i].ancho;
        tf[i * 4 + 3] = (float)s->hojas[i].alto;
    }
    (*j)->SetIntArrayRegion(j, ids, 0, vis, ti);
    (*j)->SetFloatArrayRegion(j, hojas, 0, vis * 4, tf);
    int util = 0;
    for (int i = 0; i < m; i++) {
        const kv_pieza *q = &s->piezas[i];
        const kva_textura *x = q->textura;
        if (!x || x->ranura < 0) continue;
        ti[util] = q->nitida ? x->ranura : ~x->ranura;
        jfloat *v = tf + util++ * 8;
        v[0] = (float)q->x; v[1] = (float)q->y; v[2] = (float)q->w; v[3] = (float)q->h;
        v[4] = q->u0; v[5] = q->v0; v[6] = q->u1; v[7] = q->v1;
    }
    m = util;
    (*j)->SetIntArrayRegion(j, ranuras, 0, m, ti);
    (*j)->SetFloatArrayRegion(j, piezas, 0, m * 8, tf);
    c[0] = vis;
    c[1] = m;
    (*j)->SetIntArrayRegion(j, cuenta, 0, 2, c);
}

static jint f_miniatura(JNIEnv *j, jclass k, jlong p, jint pagina, jint ancho) {
    (void)j; (void)k;
    sesion *s = S(p);
    int w, h;
    atomic_store(&s->avisado, false);
    kva_textura *x = s->t ? kv_teselas_miniatura(s->t, pagina, ancho, &w, &h) : NULL;
    return x ? x->ranura : -1;
}

static void f_tope(JNIEnv *j, jclass k, jlong p, jlong bytes) {
    (void)j; (void)k;
    if (S(p)->t) kv_teselas_tope(S(p)->t, (size_t)bytes);
}

/* ---------- registro ---------- */

#define PAQUETE "com/kriptastudios/kriptaview/"
#define ESCUCHA "L" PAQUETE "Nucleo$Escucha;"

static const JNINativeMethod g_metodos[] = {
    {"abrir", "(I[B[I)J", (void *)f_abrir},
    {"visor", "(J" ESCUCHA "[Ljava/lang/Object;J)Z", (void *)f_visor},
    {"cerrar", "(J)V", (void *)f_cerrar},
    {"paginas", "(J)I", (void *)f_paginas},
    {"tamano", "(JI[F)V", (void *)f_tamano},
    {"meta", "(J[B)[B", (void *)f_meta},
    {"etiqueta", "(JI)[B", (void *)f_etiqueta},
    {"soltarMemoria", "(J)V", (void *)f_soltar_memoria},
    {"pintar", "(JIIIIILjava/nio/ByteBuffer;)I", (void *)f_pintar},
    {"indice", "(J)[Ljava/lang/Object;", (void *)f_indice},
    {"enlaces", "(JIJ)[Ljava/lang/Object;", (void *)f_enlaces},
    {"notas", "(JI)[Ljava/lang/Object;", (void *)f_notas},
    {"texto", "(JI)J", (void *)f_texto},
    {"textoSoltar", "(J)V", (void *)f_texto_soltar},
    {"textoN", "(J)I", (void *)f_texto_n},
    {"textoEnPunto", "(JFFF)I", (void *)f_texto_punto},
    {"campos", "(JI)[Ljava/lang/Object;", (void *)f_campos},
    {"fuentes", "([B)V", (void *)f_fuentes},
    {"temaPropio", "(I)I", (void *)f_tema_propio},
    {"temaOscuro", "(I)Z", (void *)f_tema_oscuro},
    {"temaColor", "(II)I", (void *)f_tema_color},
    {"anchoLetra", "(IZ)I", (void *)f_ancho_letra},
    {"cuerpo", "(IIIZ[F[B)F", (void *)f_cuerpo},
    {"guardable", "(J)I", (void *)f_guardable},
    {"firmado", "(J)Z", (void *)f_firmado},
    {"cambiado", "(J)Z", (void *)f_cambiado},
    {"falta", "(J)Z", (void *)f_falta},
    {"asegurar", "(J[B)V", (void *)f_asegurar},
    {"guardar", "(J[I[[B[I[F[[B[[F[[I[I[[B[I[B)I", (void *)f_guardar},
    {"capas", "(J)[Ljava/lang/Object;", (void *)f_capas},
    {"capaPoner", "(JIZ)I", (void *)f_capa_poner},
    {"capasReponer", "(J)V", (void *)f_capas_reponer},
    {"adjuntos", "(JI)[Ljava/lang/Object;", (void *)f_adjuntos},
    {"adjuntoGuardar", "(JIIJ[J)I", (void *)f_adjunto_guardar},
    {"calentar", "(JJI)Z", (void *)f_calentar},
    {"relevar", "(JJ)Z", (void *)f_relevar},
    {"textoCar", "(JFFF)I", (void *)f_texto_car},
    {"textoPalabra", "(JI)J", (void *)f_texto_palabra},
    {"textoLinea", "(JI)J", (void *)f_texto_linea},
    {"textoUtf8", "(JII)[B", (void *)f_texto_utf8},
    {"textoParrafos", "(JI[I)I", (void *)f_texto_parrafos},
    {"textoCaja", "(JII[F)Z", (void *)f_texto_caja},
    {"textoCuadros", "(JII)[F", (void *)f_texto_cuadros},
    {"columna", "(JFF[F)Z", (void *)f_columna},
    {"buscar", "(J" ESCUCHA "[BIII)J", (void *)f_buscar},
    {"buscarCercano", "(JIII[I)I", (void *)f_buscar_cercano},
    {"buscarPagina", "(JI[I)I", (void *)f_buscar_pagina},
    {"buscarEstado", "(J[I)V", (void *)f_buscar_estado},
    {"buscarCerrar", "(J)V", (void *)f_buscar_cerrar},
    {"ventana", "(JIIIII)V", (void *)f_ventana},
    {"modo", "(JIIZ)V", (void *)f_modo},
    {"giro", "(JI)V", (void *)f_giro},
    {"ajustar", "(JI)V", (void *)f_ajustar},
    {"zoomAjuste", "(JI)D", (void *)f_zoom_ajuste},
    {"zoom", "(JDDD)V", (void *)f_zoom},
    {"zoomActual", "(J)D", (void *)f_zoom_actual},
    {"ajusteActual", "(J)I", (void *)f_ajuste_actual},
    {"desplazar", "(JDD[D)V", (void *)f_desplazar},
    {"recorrido", "(J[D)V", (void *)f_recorrido},
    {"ponerRecorrido", "(JD)V", (void *)f_poner_recorrido},
    {"lado", "(JD)V", (void *)f_lado},
    {"pagina", "(J)I", (void *)f_pagina},
    {"vecina", "(JI)I", (void *)f_vecina},
    {"irPagina", "(JI)V", (void *)f_ir_pagina},
    {"restaurar", "(JIF)V", (void *)f_restaurar},
    {"ir", "(JIFFF)V", (void *)f_ir},
    {"atras", "(J)Z", (void *)f_atras},
    {"adelante", "(J)Z", (void *)f_adelante},
    {"mostrar", "(JIFFFF)V", (void *)f_mostrar},
    {"aPagina", "(JDD[F)I", (void *)f_a_pagina},
    {"aPantalla", "(JIFF[D)V", (void *)f_a_pantalla},
    {"cajasPantalla", "(JJIII[F)I", (void *)f_cajas_pantalla},
    {"fotograma", "(JDZI[I[I[F[I[F)V", (void *)f_fotograma},
    {"miniatura", "(JII)I", (void *)f_miniatura},
    {"tope", "(JJ)V", (void *)f_tope},
};

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reservado) {
    (void)reservado;
    JNIEnv *j;
    if ((*vm)->GetEnv(vm, (void **)&j, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass n = (*j)->FindClass(j, PAQUETE "Nucleo");
    if (!n || (*j)->RegisterNatives(j, n, g_metodos, N(g_metodos)) != 0) return JNI_ERR;
    jclass e = (*j)->FindClass(j, PAQUETE "Nucleo$Escucha");
    if (!e || !kva_texturas_cargar(vm, j, e)) return JNI_ERR;
    g_repintar = (*j)->GetMethodID(j, e, "repintar", "()V");
    g_busqueda = (*j)->GetMethodID(j, e, "busqueda", "(I)V");
    jclass b = (*j)->FindClass(j, "[B"), o = (*j)->FindClass(j, "java/lang/Object");
    if (!g_repintar || !g_busqueda || !b || !o) return JNI_ERR;
    g_bytes = (*j)->NewGlobalRef(j, b);
    g_objeto = (*j)->NewGlobalRef(j, o);
    return JNI_VERSION_1_6;
}
