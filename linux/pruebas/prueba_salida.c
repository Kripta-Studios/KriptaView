/* SPDX-License-Identifier: AGPL-3.0-only */
/* Sin pantalla. El último dibujo no termina antes de salir del bucle de
 * aplicación. Una escritura que empieza a la vez sí tiene que completarse. */
#include "pruebas_gtk.h"

typedef struct cierre {
    documento d;
    GMutex mu;
    GCond cambio;
    unsigned liberaciones;
    bool salir, agotado, guardado;
} cierre;

void __real_g_application_release(GApplication *app);
void __wrap_g_application_release(GApplication *app);

void __wrap_g_application_release(GApplication *app) {
    cierre *c = g_object_get_data(G_OBJECT(app), "control-salida");
    if (c) {
        g_mutex_lock(&c->mu);
        c->liberaciones++;
        g_cond_broadcast(&c->cambio);
        g_mutex_unlock(&c->mu);
    }
    __real_g_application_release(app);
}

static void esperar(documento *d, gpointer datos) {
    (void)d;
    cierre *c = datos;
    gint64 fin = g_get_monotonic_time()+8*G_TIME_SPAN_SECOND;
    g_mutex_lock(&c->mu);
    while (!c->salir && g_cond_wait_until(&c->cambio, &c->mu, fin)) {}
    c->agotado |= !c->salir;
    g_mutex_unlock(&c->mu);
}

static void escribir(documento *d, gpointer datos) {
    (void)d;
    cierre *c = datos;
    gint64 fin = g_get_monotonic_time()+8*G_TIME_SPAN_SECOND;
    g_mutex_lock(&c->mu);
    while (c->liberaciones < 2 && g_cond_wait_until(&c->cambio, &c->mu, fin)) {}
    c->agotado |= c->liberaciones != 2;
    g_mutex_unlock(&c->mu);
}

static void al_guardar(gpointer datos) {
    cierre *c = datos;
    COMPROBAR(c->liberaciones == 2, "solo los dos dibujos deben haber soltado la aplicación");
    c->guardado = true;
}

static void iniciar(GApplication *app, cierre *c) {
    (void)app;
    retirar_teselas(&c->d, c, esperar);
    tarea_previa(NULL, &c->d, c, esperar, NULL, NULL);
    tarea(NULL, NULL, c, escribir, NULL, al_guardar);
}

int prueba_salida(void) {
    cierre c = {.d.refs=1};
    g_mutex_init(&c.mu);
    g_cond_init(&c.cambio);
    GApplication *app = g_application_new(NULL, G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(iniciar), &c);
    g_object_set_data(G_OBJECT(app), "control-salida", &c);
    int r = g_application_run(app, 0, NULL);
    COMPROBAR(!r && c.guardado, "el proceso debe esperar a que termine la escritura");
    COMPROBAR(c.d.refs == 3, "la vista previa y el dibujante conservan sus referencias sin retener la aplicación");
    g_mutex_lock(&c.mu);
    c.salir = true;
    g_cond_broadcast(&c.cambio);
    g_mutex_unlock(&c.mu);
    /* Si se sigue atendiendo el contexto, el dibujo tiene que devolver
     * el documento sin volver a soltar la aplicación. */
    while (c.d.refs > 1 || !c.guardado) g_main_context_iteration(NULL, TRUE);
    COMPROBAR(!c.agotado && c.d.refs == 1, "la salida no debe depender del dibujo");
    g_object_set_data(G_OBJECT(app), "control-salida", NULL);
    COMPROBAR(c.liberaciones == 3, "una liberación por tarea al cerrar");
    g_object_unref(app);
    g_cond_clear(&c.cambio);
    g_mutex_clear(&c.mu);
    return fallos ? 1 : 0;
}
