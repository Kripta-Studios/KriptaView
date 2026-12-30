/* SPDX-License-Identifier: AGPL-3.0-only */
/* Doble determinista del motor. El hilo de prueba decide cuándo puede terminar
 * cada dibujo. No depende de que una máquina concreta tarde X milisegundos. */
#include "esperar.h"
#include "kv.h"
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define EXIGIR(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); abort(); } } while (0)
#define MIB (1024u * 1024u)

struct kv_doc {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t ui;
    kv_pintar dibujos[256];
    int iniciados, listos, avisos, tomados, sueltos;
    int retenida, retener_alto;  /* el motor parado solo para esa página, o solo si mide más de eso */
    int retener_desde;           /* cuántos dibujos pasan antes de pararlo */
    int demora;                  /* ms por dibujo */
    bool parar_motor, fallo, fallo_paso;
    int falta;                   /* lo que devuelve el motor si no falla */
    unsigned version; /* solo la cambia y la mira la interfaz */
};
typedef struct textura {
    int w, h;
    bool cerrada;
    uint8_t datos[];
} textura;

int kv_doc_paginas(const kv_doc *d) { (void)d; return 100; }
unsigned kv_doc_version(const kv_doc *d) { return d->version; }
void kv_doc_recoger(kv_doc *d) { (void)d; }

void kv_doc_tam(kv_doc *d, int p, float *w, float *h) {
    EXIGIR(!pthread_equal(pthread_self(), d->ui));
    *w = 600;
    *h = p == 10 ? 300 : 800;
}

static void *tomar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    kv_doc *d = ctx;
    EXIGIR(!pthread_equal(pthread_self(), d->ui));
    EXIGIR(w > 0 && h > 0 && (size_t)w * h <= 2500000);
    pthread_mutex_lock(&d->mu);
    d->tomados++;
    bool fallo_paso = d->fallo_paso;
    pthread_mutex_unlock(&d->mu);
    *paso = (size_t)w * 4 + 16;
    textura *tx = calloc(1, sizeof(*tx) + *paso * h);
    EXIGIR(tx != NULL);
    tx->w = w;
    tx->h = h;
    *px = tx->datos;
    if (fallo_paso) *paso = 1;
    return tx;
}

static void lista(void *ctx, void *t) {
    kv_doc *d = ctx;
    textura *tx = t;
    EXIGIR(!tx->cerrada);
    tx->cerrada = true;
    pthread_mutex_lock(&d->mu);
    d->listos++;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
}

static void soltar(void *ctx, void *t) {
    kv_doc *d = ctx;
    textura *tx = t;
    EXIGIR(tx->cerrada);
    free(tx);
    pthread_mutex_lock(&d->mu);
    d->sueltos++;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
}

static void avisar(void *ctx) {
    kv_doc *d = ctx;
    EXIGIR(!pthread_equal(pthread_self(), d->ui));
    pthread_mutex_lock(&d->mu);
    d->avisos++;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
}

int kv_doc_pintar(kv_doc *d, const kv_pintar *p, uint8_t *px, size_t paso) {
    EXIGIR(!pthread_equal(pthread_self(), d->ui));
    EXIGIR(p->pixel == KV_BGRA && p->hilos > 0 && p->sin_valores);
    EXIGIR(paso == (size_t)p->w * 4 + 16);
    EXIGIR(p->x >= 0 && p->x <= p->ancho - p->w && p->y >= 0 && p->y <= p->alto - p->h);
    pthread_mutex_lock(&d->mu);
    EXIGIR(d->iniciados < 256);
    const int este = d->iniciados++;
    d->dibujos[este] = *p;
    pthread_cond_broadcast(&d->cv);
    while (d->parar_motor && este >= d->retener_desde && (d->retenida < 0 || p->pagina == d->retenida) && p->alto > d->retener_alto)
        pthread_cond_wait(&d->cv, &d->mu);
    const int r = d->fallo ? -1 : d->falta;
    const double fin = segundos() + d->demora * 1e-3;
    pthread_mutex_unlock(&d->mu);
    ESPERAR(segundos() >= fin);
    px[0] = (uint8_t)p->pagina;
    px[1] = (uint8_t)p->tema;
    px[paso * (p->h - 1) + 4 * (p->w - 1)] = 123;
    return r;
}

static int leer(kv_doc *d, const int *contador) {
    pthread_mutex_lock(&d->mu);
    int valor = *contador;
    pthread_mutex_unlock(&d->mu);
    return valor;
}

static void esperar(kv_doc *d, const int *contador, int minimo) {
    struct timespec fin = {time(NULL) + 10, 0};
    pthread_mutex_lock(&d->mu);
    while (*contador < minimo) {
        if (pthread_cond_timedwait(&d->cv, &d->mu, &fin)) {
            fprintf(stderr, "Esperaba %d. Llegaron %d. Iniciados %d, listos %d, avisos %d\n",
                    minimo, *contador, d->iniciados, d->listos, d->avisos);
            abort();
        }
    }
    pthread_mutex_unlock(&d->mu);
}

/* Los dos hilos empiezan a la vez y pueden llegar aquí en cualquier orden: se cuenta lo pedido, no en qué puesto. */
static int pedidos(kv_doc *d, int pagina, kv_tema tema, int alto_min, int alto_max) {
    int n = 0;
    pthread_mutex_lock(&d->mu);
    for (int i = 0; i < d->iniciados; i++) {
        const kv_pintar *p = &d->dibujos[i];
        n += p->pagina == pagina && p->tema == tema && p->alto >= alto_min && p->alto <= alto_max;
    }
    pthread_mutex_unlock(&d->mu);
    return n;
}

static int pequenas(kv_doc *d, int pagina, kv_tema tema) { return pedidos(d, pagina, tema, 1, 512); }

static void pausa(kv_doc *d, bool parar) {
    pthread_mutex_lock(&d->mu);
    d->parar_motor = parar;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
}

static kv_teselas *nuevo(kv_doc *d, size_t presupuesto) {
    memset(d, 0, sizeof(*d));
    d->ui = pthread_self();
    d->retenida = -1;
    EXIGIR(!pthread_mutex_init(&d->mu, NULL));
    EXIGIR(!pthread_cond_init(&d->cv, NULL));
    kv_plataforma p = { d, tomar, lista, soltar, avisar, KV_BGRA, true };
    kv_teselas *t = kv_teselas_nuevas(d, &p, presupuesto);
    EXIGIR(t);
    return t;
}

static void cerrar(kv_doc *d, kv_teselas *t) {
    kv_teselas_liberar(t);
    EXIGIR(d->tomados == d->sueltos && d->tomados == d->listos);
    pthread_cond_destroy(&d->cv);
    pthread_mutex_destroy(&d->mu);
}

static kv_fotograma foto(kv_hoja *hojas) {
    return (kv_fotograma){ .hojas = hojas, .n = 1, .n_visibles = 1, .ventana_w = 800, .ventana_h = 900 };
}

static void prioridad(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja hojas[] = {{4, 10, 10, 600, 800}, {3, 10, -900, 600, 800}, {5, 10, 930, 600, 800}};
    kv_fotograma f = foto(hojas);
    f.n = 3;
    f.velocidad = 800;
    kv_pieza piezas[8];
    pausa(&d, true);
    EXIGIR(!kv_teselas_fotograma(t, &f, piezas, 8));
    esperar(&d, &d.iniciados, 1);
    EXIGIR(d.dibujos[0].pagina == 4);
    /* Un cambio de encuadre y 100 repintados no pueden esperar al motor ni
     * repetir el pedido que ya está en curso. */
    hojas[0].pagina = 8;
    for (int i = 0; i < 100; i++) EXIGIR(!kv_teselas_fotograma(t, &f, piezas, 8));
    int w, h;
    for (int i = 0; i < 10; i++) EXIGIR(!kv_teselas_miniatura(t, 10, 120, &w, &h));
    pausa(&d, false);
    esperar(&d, &d.avisos, 2);
    EXIGIR(leer(&d, &d.iniciados) == 5);
    EXIGIR(d.dibujos[1].pagina == 8 && d.dibujos[2].pagina == 5 && d.dibujos[3].pagina == 3);
    EXIGIR(d.dibujos[4].pagina == 10 && d.dibujos[4].hilos <= 2);
    EXIGIR(kv_teselas_fotograma(t, &f, piezas, 8) == 1 && piezas[0].nitida);
    textura *mini = kv_teselas_miniatura(t, 10, 120, &w, &h);
    EXIGIR(mini && w == 120 && h == 60 && mini->datos[0] == 10);
    kv_teselas_tope(t, 0);
    EXIGIR(mini->datos[0] == 10 && ((textura *)piezas[0].textura)->datos[0] == 8);
    EXIGIR(kv_teselas_fotograma(t, &f, piezas, 8) == 0);
    esperar(&d, &d.sueltos, 5);
    cerrar(&d, t);
}

/* Cambiar de tema durante el dibujo. Las solicitudes idénticas se fusionan
 * sin mezclar el papel de la cola de trabajo ni el de la caché. */
static void temas_miniatura(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 4 * MIB);
    int w = 3, h = 2;
    EXIGIR(!kv_teselas_miniatura_tema(t, 10, 120, (kv_tema)99, &w, &h) && !w && !h);
    pausa(&d, true);
    EXIGIR(!kv_teselas_miniatura(t, 10, 120, NULL, NULL));
    esperar(&d, &d.iniciados, 1);
    for (int i = 0; i < 10; ++i) {
        for (int tema = KV_CLARO; tema <= KV_OSCURO; ++tema)
            EXIGIR(!kv_teselas_miniatura_tema(t, 10, 120, (kv_tema)tema, &w, &h) && !w && !h);
    }
    pausa(&d, false);
    esperar(&d, &d.avisos, 3);
    for (int tema = KV_CLARO; tema <= KV_OSCURO; ++tema) {
        textura *m = kv_teselas_miniatura_tema(t, 10, 120, (kv_tema)tema, &w, &h);
        EXIGIR(m && w == 120 && h == 60 && m->datos[0] == 10 && m->datos[1] == tema);
        if (tema == KV_CLARO) EXIGIR(kv_teselas_miniatura(t, 10, 120, NULL, NULL) == m);
    }
    EXIGIR(leer(&d, &d.iniciados) == 3);
    cerrar(&d, t);
}

static void zoom(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja a = {1, 0, 0, 600, 800};
    kv_fotograma f = foto(&a);
    kv_pieza p[24];
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 24));
    esperar(&d, &d.avisos, 1);
    f.en_gesto = true;
    for (int i = 0; i < 20; i++) {
        a.ancho += 60;
        a.alto += 80;
        EXIGIR(kv_teselas_fotograma(t, &f, p, 24) == 1 && !p[0].nitida);
        EXIGIR(p[0].w == a.ancho && p[0].h == a.alto);
    }
    EXIGIR(leer(&d, &d.iniciados) == 1);
    f.en_gesto = false;
    f.ventana_w = a.ancho;
    f.ventana_h = a.alto;
    EXIGIR(kv_teselas_fotograma(t, &f, p, 24) == 1 && !p[0].nitida);
    esperar(&d, &d.avisos, 7);
    int n = kv_teselas_fotograma(t, &f, p, 24);
    EXIGIR(n == 6);
    double area = 0;
    for (int i = 0; i < n; i++) {
        textura *tx = p[i].textura;
        EXIGIR(p[i].nitida && tx->cerrada);
        EXIGIR(p[i].u0 >= 0 && p[i].u1 <= 1 && p[i].v0 >= 0 && p[i].v1 <= 1);
        EXIGIR(fabs((p[i].u1-p[i].u0)*tx->w - p[i].w) < .001);
        EXIGIR(fabs((p[i].v1-p[i].v0)*tx->h - p[i].h) < .001);
        area += p[i].w * p[i].h;
        for (int j = 0; j < i; j++)
            EXIGIR(p[i].x+p[i].w <= p[j].x || p[j].x+p[j].w <= p[i].x ||
                   p[i].y+p[i].h <= p[j].y || p[j].y+p[j].h <= p[i].y);
    }
    EXIGIR(area == 1800 * 2400);
    f.tema = KV_OSCURO;
    f.giro = 90;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 24));
    esperar(&d, &d.avisos, 13);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 1) == 1);
    EXIGIR(d.dibujos[7].tema == KV_OSCURO && d.dibujos[7].giro == 90);
    cerrar(&d, t);
}

/* Al cambiar las capas se pide todo otra vez. Mientras, lo de antes hace de fondo y no se da por bueno. */
static void capas(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja a = {1, 0, 0, 600, 800};
    kv_fotograma f = foto(&a);
    kv_pieza p[8];
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8) && !kv_teselas_miniatura(t, 1, 120, NULL, NULL));
    esperar(&d, &d.avisos, 2);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && kv_teselas_miniatura(t, 1, 120, NULL, NULL));
    void *vieja = p[0].textura;
    pausa(&d, true);
    d.version++;
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida && p[0].textura == vieja);
    esperar(&d, &d.iniciados, 3);
    /* cambian otra vez con ese dibujo en marcha: ya no sirve */
    d.version++;
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].textura == vieja);
    EXIGIR(!kv_teselas_miniatura(t, 1, 120, NULL, NULL));
    pausa(&d, false);
    esperar(&d, &d.avisos, 4);
    EXIGIR(leer(&d, &d.iniciados) == 5);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && p[0].textura != vieja);
    EXIGIR(kv_teselas_miniatura(t, 1, 120, NULL, NULL));
    cerrar(&d, t);
}

static void extremos(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 16 * MIB);
    kv_hoja a = {99, -2147483547., -2147483447., INT_MAX, INT_MAX};
    kv_fotograma f = foto(&a);
    kv_pieza p[24];
    EXIGIR(!kv_teselas_fotograma(NULL, &f, p, 24));
    EXIGIR(!kv_teselas_miniatura(t, -1, 150, NULL, NULL));
    EXIGIR(!kv_teselas_miniatura(t, 3, 0, NULL, NULL));
    EXIGIR(!kv_teselas_fotograma(t, &f, NULL, 0));
    esperar(&d, &d.avisos, 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 24) == 1);
    EXIGIR(p[0].x + p[0].w == 100 && p[0].y + p[0].h == 200);
    a.x = NAN;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 24));
    a = (kv_hoja){1, 0, 0, 80, 120};
    pthread_mutex_lock(&d.mu);
    d.fallo_paso = true;
    pthread_mutex_unlock(&d.mu);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 24));
    esperar(&d, &d.sueltos, 1);
    EXIGIR(leer(&d, &d.iniciados) == 1);
    pthread_mutex_lock(&d.mu);
    d.fallo_paso = false;
    d.fallo = true;
    pthread_mutex_unlock(&d.mu);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 24));
    esperar(&d, &d.avisos, 2);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 24) == 1);
    textura *blanco = p[0].textura;
    EXIGIR(blanco->datos[0] == 255 && blanco->datos[3] == 255);
    EXIGIR(leer(&d, &d.iniciados) == 2);
    pthread_mutex_lock(&d.mu);
    d.fallo = false;
    pthread_mutex_unlock(&d.mu);
    a.pagina++;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 24));
    esperar(&d, &d.avisos, 3);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 24) == 1);
    cerrar(&d, t);
}

static void poner_falta(kv_doc *d, int falta) {
    pthread_mutex_lock(&d->mu);
    d->falta = falta;
    pthread_mutex_unlock(&d->mu);
}

/* Si falta memoria se enseña lo que haya, se dice una vez y se repite al volver, no mientras se mira. */
static void a_medias(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja a = {1, 0, 0, 600, 800}, b = {50, 0, 0, 600, 800};
    kv_fotograma f = foto(&a), g = foto(&b);
    kv_pieza p[8];
    poner_falta(&d, KV_INCOMPLETA);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8) && !kv_teselas_avisar(t));
    esperar(&d, &d.avisos, 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && kv_teselas_avisar(t) && !kv_teselas_avisar(t));
    textura *vieja = p[0].textura;
    EXIGIR(vieja->datos[0] == 1 && vieja->datos[4] == 0); /* lo del motor, no papel */
    for (int i = 0; i < 50; i++) EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].textura == vieja && !kv_teselas_avisar(t));
    /* las miniaturas van detrás de lo que se ve: si se estuviera repitiendo la página, saldría antes */
    EXIGIR(!kv_teselas_miniatura(t, 2, 120, NULL, NULL));
    esperar(&d, &d.avisos, 2);
    EXIGIR(d.dibujos[1].pagina == 2 && leer(&d, &d.iniciados) == 2);

    EXIGIR(!kv_teselas_fotograma(t, &g, p, 8));
    esperar(&d, &d.avisos, 3);
    EXIGIR(kv_teselas_fotograma(t, &g, p, 8) == 1 && kv_teselas_avisar(t));
    /* al volver, otra vez, con lo que había a la vista mientras tanto; y si vuelve a faltar, se dice de nuevo */
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].textura == vieja && !kv_teselas_avisar(t));
    esperar(&d, &d.avisos, 4);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].textura != vieja && kv_teselas_avisar(t));
    /* con otro zoom también, pero sin repetir el aviso: no se ha dejado de ver */
    a.ancho = 660;
    a.alto = 880;
    kv_teselas_fotograma(t, &f, p, 8);
    esperar(&d, &d.avisos, 5);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && !kv_teselas_avisar(t));

    /* solo más simple: no se dice, pero tampoco se queda */
    poner_falta(&d, KV_SIMPLE);
    kv_teselas_fotograma(t, &g, p, 8);
    esperar(&d, &d.avisos, 6);
    EXIGIR(kv_teselas_fotograma(t, &g, p, 8) == 1 && !kv_teselas_avisar(t));
    poner_falta(&d, 0);
    kv_teselas_fotograma(t, &f, p, 8);
    esperar(&d, &d.avisos, 7);
    kv_teselas_fotograma(t, &g, p, 8);
    esperar(&d, &d.avisos, 8);
    /* ya con memoria, las dos son definitivas */
    for (int i = 0; i < 10; i++) {
        EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && !kv_teselas_avisar(t));
        EXIGIR(kv_teselas_fotograma(t, &g, p, 8) == 1 && p[0].nitida && !kv_teselas_avisar(t));
    }
    EXIGIR(leer(&d, &d.iniciados) == 8);
    cerrar(&d, t);
}

/* Una miniatura a medias no se repite por pedirla mucho, sino cuando a su página ya no le falta nada; y no deja un hueco. */
static void miniatura_a_medias(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja a = {1, 0, 0, 600, 800};
    kv_fotograma f = foto(&a);
    kv_pieza p[8];
    poner_falta(&d, KV_INCOMPLETA);
    EXIGIR(!kv_teselas_miniatura(t, 1, 120, NULL, NULL));
    esperar(&d, &d.avisos, 1);
    void *vieja = kv_teselas_miniatura(t, 1, 120, NULL, NULL);
    EXIGIR(vieja);
    for (int i = 0; i < 20; i++) EXIGIR(kv_teselas_miniatura(t, 1, 120, NULL, NULL) == vieja);
    EXIGIR(leer(&d, &d.iniciados) == 1);
    poner_falta(&d, 0);
    kv_teselas_fotograma(t, &f, p, 8);
    esperar(&d, &d.avisos, 2);
    int w = 0, h = 0;
    EXIGIR(kv_teselas_miniatura(t, 1, 120, &w, &h) == vieja && w == 120 && h == 160);
    esperar(&d, &d.avisos, 3);
    void *nueva = kv_teselas_miniatura(t, 1, 120, NULL, NULL);
    EXIGIR(nueva && nueva != vieja);
    for (int i = 0; i < 20; i++) {
        kv_teselas_fotograma(t, &f, p, 8);
        EXIGIR(kv_teselas_miniatura(t, 1, 120, NULL, NULL) == nueva);
    }
    EXIGIR(leer(&d, &d.iniciados) == 3);
    cerrar(&d, t);
}

static void al_alejar(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 32 * MIB);
    kv_hoja a = {6, 0, 0, 1200, 1600};
    kv_fotograma f = foto(&a);
    kv_pieza p[8];
    f.en_gesto = true;
    pausa(&d, true);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.iniciados, 1);
    EXIGIR(d.dibujos[0].ancho == 384 && d.dibujos[0].alto == 512);
    a.ancho = 900;
    a.alto = 1200;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    for (int i = 1; i <= 3; i++) EXIGIR(!kv_teselas_miniatura(t, i, 80, NULL, NULL));
    pausa(&d, false);
    esperar(&d, &d.avisos, 4);
    EXIGIR(d.dibujos[1].pagina == 3 && d.dibujos[3].pagina == 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida);
    f.en_gesto = false;
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida);
    esperar(&d, &d.avisos, 5);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    cerrar(&d, t);
}

static void desplazamiento(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 32 * MIB);
    kv_hoja h[] = {{9, 0, -100, 900, 1200}, {8, 0, -1310, 900, 1200},
                   {10, 0, 1110, 900, 1200}};
    kv_fotograma f = foto(h);
    kv_pieza p[8];
    f.velocidad = 25.0 * f.ventana_h;
    /* No habrá más eventos de la interfaz tras el frenado. El planificador
     * ha de entregar, por sí solo, una vista rápida y otra nítida. */
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.avisos, 2);
    EXIGIR(pedidos(&d, 9, KV_CLARO, 1, 288) == 1 && pedidos(&d, 9, KV_CLARO, 1200, 1200) == 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    /* Un cambio de sentido retira el trabajo destinado a una página que
     * ya no va a entrar en pantalla. Ambas versiones conservan tema y giro. */
    pausa(&d, true);
    h[0].pagina = 12;
    f.n = 3;
    f.tema = KV_SEPIA;
    f.giro = 180;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.iniciados, 3);
    f.velocidad = -f.velocidad;
    h[0] = (kv_hoja){7, 0, -300, 900, 1200};
    h[1] = (kv_hoja){6, 0, -1510, 900, 1200};
    h[2] = (kv_hoja){8, 0, 910, 900, 1200};
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    pausa(&d, false);
    esperar(&d, &d.avisos, 4);
    ESPERAR(pedidos(&d, 7, KV_SEPIA, 1, 288) == 1 && pedidos(&d, 6, KV_SEPIA, 1, 288) == 1 && pedidos(&d, 7, KV_SEPIA, 1200, 1200) == 1);
    for (int i = 2; i < 6; i++) EXIGIR(d.dibujos[i].giro == 180);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    cerrar(&d, t);
}

/* A toda velocidad por una página partida en teselas: aunque una esté ya
 * nítida, donde faltan las demás tiene que verse un borrador, no un hueco. */
static void hueco(bool gesto) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja h = {3, 0, -1100, 800, 3600};
    kv_fotograma f = foto(&h);
    kv_pieza p[8];
    int n = 0;
    f.velocidad = -1; /* sin anticipar lo de abajo */
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.avisos, 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && p[0].h == 1024);
    h.y = -1500;
    f.velocidad = gesto ? 0 : 25.0 * f.ventana_h;
    f.en_gesto = gesto;
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1);
    ESPERAR((h.y = fmax(h.y - .1, -1600), n = kv_teselas_fotograma(t, &f, p, 8), n >= 2));
    EXIGIR( !p[0].nitida && p[0].h == 3600 && p[1].nitida);
    cerrar(&d, t);
}

static void pagina_lenta(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja h[] = {{18, -600, -400, 1800, 2400}, {19, 1220, 0, 600, 800},
                   {20, 1220, 1200, 600, 800}};
    kv_fotograma f = foto(h);
    f.ventana_w = 1820;
    kv_pieza p[12];
    pthread_mutex_lock(&d.mu);
    d.retenida = 18;
    d.parar_motor = true;
    pthread_mutex_unlock(&d.mu);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 12));
    esperar(&d, &d.iniciados, 1);
    EXIGIR(d.dibujos[0].pagina == 18);
    /* A la izquierda faltan otras piezas de la misma página. Solo se puede
     * ayudar con la página derecha, nunca con el anticipo o la miniatura. */
    f.n = 3;
    f.n_visibles = 2;
    EXIGIR(!kv_teselas_miniatura(t, 22, 100, NULL, NULL));
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 12));
    esperar(&d, &d.avisos, 1);
    EXIGIR(d.dibujos[1].pagina == 19 && d.dibujos[1].hilos <= 4);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 12) == 1 && p[0].nitida);
    /* El encuadre cambia otra vez con la 18 aún retenida. */
    h[0] = (kv_hoja){25, 0, 0, 600, 800};
    f.n = f.n_visibles = 1;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 12));
    esperar(&d, &d.avisos, 2);
    EXIGIR(d.dibujos[2].pagina == 25 && leer(&d, &d.iniciados) == 3);
    pausa(&d, false);
    esperar(&d, &d.avisos, 3);
    EXIGIR(d.dibujos[3].pagina == 22 && leer(&d, &d.iniciados) == 4);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 12) == 1 && p[0].nitida);
    cerrar(&d, t);
}

/* ---------- con los umbrales de documento pesado al alcance de la prueba ---------- */

/* La única página a la vista tarda: se ve antes una pequeña, sin esperar a que acabe ni pedirla dos veces. */
static void vista_rapida(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja h = {4, 0, 0, 750, 1000};
    kv_fotograma f = foto(&h);
    kv_pieza p[8];
    pthread_mutex_lock(&d.mu);
    d.retener_alto = 512;
    d.parar_motor = true;
    pthread_mutex_unlock(&d.mu);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.avisos, 1);
    ESPERAR(pedidos(&d, 4, KV_CLARO, 1000, 1000) == 1 && pedidos(&d, 4, KV_CLARO, 512, 512) == 1);
    for (int i = 0; i < 2; i++) EXIGIR(d.dibujos[i].ancho * 4 == d.dibujos[i].alto * 3);
    for (int i = 0; i < 50; i++) EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida && p[0].h == 1000);
    EXIGIR(leer(&d, &d.iniciados) == 2);
    pausa(&d, false);
    esperar(&d, &d.avisos, 2);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    cerrar(&d, t);
}

/* En un documento pesado se preparan las vecinas, dos delante por cada una detrás, y al saltar a una no hay blanco.
 * Al moverse, solo las que van a llegar. */
static void vecinas(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    d.demora = 10;
    kv_hoja hs[] = {{20, 0, 0, 750, 1000}, {21, 0, 1010, 750, 1000}};
    kv_fotograma f = foto(hs);
    f.n = 2;
    kv_pieza p[8];
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.listos, 2); /* con una sola medida aún no se sabe si es pesado */
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && leer(&d, &d.iniciados) >= 9);
    static const int orden[] = {22, 19, 23, 24, 18, 25, 26};
    for (int i = 0; i < 7; i++) EXIGIR(d.dibujos[i+2].pagina == orden[i] && d.dibujos[i+2].alto == 512);
    esperar(&d, &d.listos, 9);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && leer(&d, &d.listos) == leer(&d, &d.iniciados));
    EXIGIR(leer(&d, &d.iniciados) == 9);
    kv_hoja h = {25, 0, 0, 750, 1000};
    f = foto(&h);
    int n = kv_teselas_fotograma(t, &f, p, 8);
    EXIGIR(n == 1 && !p[0].nitida && p[0].h == 1000);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    h.pagina = 60;
    f.velocidad = -1;
    int antes = leer(&d, &d.iniciados);
    kv_teselas_fotograma(t, &f, p, 8);
    esperar(&d, &d.iniciados, antes + 9);
    pthread_mutex_lock(&d.mu);
    for (int i = antes; i < d.iniciados; i++) /* las de la 25 pueden estar aún en marcha */
        EXIGIR(d.dibujos[i].pagina <= 60);
    pthread_mutex_unlock(&d.mu);
    cerrar(&d, t);
}

static void retener(kv_doc *d, int pagina, int alto) {
    pthread_mutex_lock(&d->mu);
    d->retenida = pagina;
    d->retener_alto = alto;
    d->parar_motor = true;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
}

/* Al ocultar el programa baja el tope: acaba la que está en marcha y no se empieza ninguna más. Al volver se piden otra vez. */
static void vecinas_ocultas(void) {
    static const int resto[] = {19, 23, 24, 18, 25, 26};
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    d.demora = 10;
    kv_hoja hs[] = {{20, 0, 0, 750, 1000}, {21, 0, 1010, 750, 1000}};
    kv_fotograma f = foto(hs);
    f.n = 2;
    kv_pieza p[8];
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.listos, 2);
    retener(&d, 22, 0);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && leer(&d, &d.iniciados) == 3);
    EXIGIR(d.dibujos[2].pagina == 22);
    kv_teselas_tope(t, 8 * MIB);
    pausa(&d, false);
    esperar(&d, &d.listos, 3);
    const double fin = segundos() + .2; /* si quedara alguna, empezaría enseguida */
    ESPERAR(segundos() >= fin);
    EXIGIR(leer(&d, &d.iniciados) == 3);
    kv_teselas_tope(t, 64 * MIB);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida && leer(&d, &d.iniciados) >= 9 &&
            leer(&d, &d.listos) == leer(&d, &d.iniciados));
    for (int i = 0; i < 6; i++) EXIGIR(pedidos(&d, resto[i], KV_CLARO, 512, 512) == 1);
    kv_hoja h = {25, 0, 0, 750, 1000};
    f = foto(&h);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida && p[0].h == 1000);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    cerrar(&d, t);
}

/* Una vista rápida que acaba tarde, cuando ya se ha cambiado de tema, no se lleva por delante la que hace falta. */
static void cambio_de_tema(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja h = {4, 0, 0, 750, 1000};
    kv_fotograma f = foto(&h);
    kv_pieza p[8];
    retener(&d, -1, 0);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    esperar(&d, &d.iniciados, 2); /* la buena y la rápida, paradas las dos */
    f.tema = KV_OSCURO;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    retener(&d, -1, 512);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida);
    EXIGIR(pequenas(&d, 4, KV_OSCURO) == 1);
    pausa(&d, false);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    cerrar(&d, t);
}

/* Al frenar se pide otra algo mayor: la que estaba en marcha se enseña, no se tira. */
static void al_frenar(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    kv_hoja h = {4, 0, -300, 750, 1000};
    kv_fotograma f = foto(&h);
    kv_pieza p[8];
    f.velocidad = 10.0 * f.ventana_h;
    retener(&d, -1, 0);
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    ESPERAR(pedidos(&d, 4, KV_CLARO, 288, 288) == 1);
    f.velocidad = 0;
    h.y = -310;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    retener(&d, -1, 288);
    esperar(&d, &d.avisos, 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida && p[0].h == 1000);
    pausa(&d, false);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 1 && p[0].nitida);
    cerrar(&d, t);
}

/* Se llega a una vecina cuando se estaba preparando: al acabar hay que avisar, también en mitad de un gesto. */
static void vecina_a_medias(bool gesto) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    d.demora = 10;
    kv_hoja h[] = {{20, 0, 0, 750, 1000}, {21, 0, 1010, 750, 1000}};
    kv_fotograma f = foto(h);
    f.n = 2;
    kv_pieza p[8];
    retener(&d, 22, 0);
    ESPERAR((kv_teselas_fotograma(t, &f, p, 8), pequenas(&d, 22, KV_CLARO) == 1));
    h[0] = (kv_hoja){22, 0, -50, 750, 1000};
    f.n = 1;
    f.en_gesto = gesto;
    f.velocidad = gesto ? 0 : 10.0 * f.ventana_h;
    EXIGIR(!kv_teselas_fotograma(t, &f, p, 8));
    int antes = leer(&d, &d.avisos);
    retener(&d, 22, 512);
    esperar(&d, &d.avisos, antes + 1);
    EXIGIR(kv_teselas_fotograma(t, &f, p, 8) == 1 && !p[0].nitida);
    pausa(&d, false);
    cerrar(&d, t);
}

/* Dos trozos de la misma página a la vez, pero solo cuando ya se sabe que va deprisa. */
static void entre_dos(void) {
    if (sysconf(_SC_NPROCESSORS_ONLN) < 4) return;
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    d.retener_desde = 1;
    pausa(&d, true);
    kv_hoja h = {4, 0, 0, 1800, 2400};
    kv_fotograma f = foto(&h);
    f.ventana_w = 1800;
    f.ventana_h = 2400;
    kv_pieza p[24];
    kv_teselas_fotograma(t, &f, p, 24);
    ESPERAR(leer(&d, &d.iniciados) == 3 && leer(&d, &d.listos) == 1);
    pausa(&d, false);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 24) == 6 && p[0].nitida);
    cerrar(&d, t);
}

/* Yendo algo más deprisa de lo que da tiempo, se afina de una en una. Si se para sin que llegue otro fotograma, el segundo
 * hilo ayuda igual. */
static void parar_de_paso(void) {
    kv_doc d;
    kv_teselas *t = nuevo(&d, 64 * MIB);
    d.demora = 400;
    kv_hoja h[] = {{20, 0, -500, 750, 1000}, {21, 0, 510, 750, 1000}};
    kv_fotograma f = foto(h);
    f.n = f.n_visibles = 2;
    kv_pieza p[8];
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 2 && p[0].nitida && p[1].nitida);
    retener(&d, -1, 512);
    h[0].pagina = 40;
    h[1].pagina = 41;
    f.velocidad = 3.9 * f.ventana_h;
    ESPERAR((h[0].y -= .01, h[1].y -= .01, kv_teselas_fotograma(t, &f, p, 8), pedidos(&d, 40, KV_CLARO, 513, INT_MAX) + pedidos(&d, 41, KV_CLARO, 513, INT_MAX) > 0));
    ESPERAR(pedidos(&d, 40, KV_CLARO, 513, INT_MAX) == 1 && pedidos(&d, 41, KV_CLARO, 513, INT_MAX) == 1);
    pausa(&d, false);
    ESPERAR(kv_teselas_fotograma(t, &f, p, 8) == 2 && p[0].nitida && p[1].nitida);
    cerrar(&d, t);
}

int main(int argc, char **argv) {
    if (argc > 1) {
        /* Dos programas: con la espera corta, qué pasa cuando la buena tarda; con la larga, lo demás. */
        if (!strcmp(argv[1], "rapida")) {
            vista_rapida();
            cambio_de_tema();
            al_frenar();
        } else {
            vecinas();
            vecinas_ocultas();
            vecina_a_medias(false);
            vecina_a_medias(true);
            entre_dos();
            parar_de_paso();
        }
        puts("Teselas: documentos pesados correctos.");
        return 0;
    }
    prioridad();
    temas_miniatura();
    zoom();
    capas();
    extremos();
    a_medias();
    miniatura_a_medias();
    al_alejar();
    desplazamiento();
    pagina_lenta();
    hueco(false);
    hueco(true);
    puts("Teselas: prioridad, descarte, geometría, gestos, préstamos, memoria y errores correctos.");
    return 0;
}
