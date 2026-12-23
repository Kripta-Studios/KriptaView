/* SPDX-License-Identifier: AGPL-3.0-only */
/* Secuencias táctiles dentro de la pantalla aislada de la prueba de GTK.
 * Pasan por los reconocedores reales y por el temporizador de pulsación. */
#include "lector.h"
#include "prueba.h"

static void contacto(ventana *v, GdkEventType tipo, int dedo, double x, double y) {
    static int id[2];
    GdkWindow *w = gtk_widget_get_window(v->hoja);
    GdkSeat *asiento = gdk_display_get_default_seat(gtk_widget_get_display(v->hoja));
    GdkDevice *puntero = gdk_seat_get_pointer(asiento);
    GdkEvent *e = gdk_event_new(tipo);
    int ox, oy;
    gdk_window_get_origin(w, &ox, &oy);
    e->touch.window = g_object_ref(w);
    e->touch.send_event = TRUE;
    e->touch.time = (guint32)(g_get_monotonic_time()/1000);
    e->touch.x = x; e->touch.x_root = x+ox;
    e->touch.y = y; e->touch.y_root = y+oy;
    e->touch.state = tipo == GDK_TOUCH_UPDATE ? GDK_BUTTON1_MASK : 0;
    e->touch.sequence = (GdkEventSequence *)&id[dedo];
    e->touch.emulating_pointer = dedo == 0;
    gdk_event_set_device(e, puntero);
    gdk_event_set_source_device(e, puntero);
    gtk_main_do_event(e);
    gdk_event_free(e);
}

static bool texto_elegido(ventana *v, const kv_texto *t, const char *esperado) {
    cursor a, b;
    if (!limites_seleccion(v, &a, &b) || a.pagina || b.pagina) return false;
    char *s = kv_texto_utf8(t, a.posicion, b.posicion);
    bool bien = !g_strcmp0(s, esperado);
    free(s);
    return bien;
}

static void arrastrar(ventana *v, const kv_cuad *origen, const kv_cuad *destino, int k) {
    double x, y, x1, y1;
    kv_vista *a = v->doc->vista;
    kv_vista_a_pantalla(a, 0, origen->x[k], origen->y[k], &x, &y);
    kv_vista_a_pantalla(a, 0, destino->x[k], destino->y[k], &x1, &y1);
    contacto(v, GDK_TOUCH_BEGIN, 0, x/v->escala, y/v->escala);
    COMPROBAR(v->dedo.moviendo && !v->dedo.acciones, "tomar el tirador %d sin cerrar la selección", k);
    contacto(v, GDK_TOUCH_UPDATE, 0, x1/v->escala, y1/v->escala);
    contacto(v, GDK_TOUCH_END, 0, x1/v->escala, y1/v->escala);
    COMPROBAR(!v->dedo.moviendo && v->dedo.acciones, "recuperar las acciones al soltar");
}

static void comprobar_extremos(ventana *v, const kv_texto *t) {
    cursor a, b;
    if (!limites_seleccion(v, &a, &b)) { COMPROBAR(false, "falta la selección de texto"); return; }
    kv_cuad puerto, frase, azul;
    if (kv_texto_cajas(t, a.posicion, b.posicion, &puerto, 1) != 1 ||
        kv_texto_cajas(t, a.posicion, b.posicion+5, &frase, 1) != 1 ||
        kv_texto_cajas(t, b.posicion+1, b.posicion+5, &azul, 1) != 1) {
        COMPROBAR(false, "cajas de Puerto azul");
        return;
    }
    kv_vista *vista = v->doc->vista;
    int giro = kv_vista_giro_actual(vista);
    for (int angulo = 0; angulo < 360; angulo += 90) {
        kv_vista_giro(vista, angulo);
        ajustar(v, KV_AJUSTE_PAGINA);
        arrastrar(v, &puerto, &frase, 2);
        COMPROBAR(texto_elegido(v, t, "Puerto azul"), "extremo final con giro de %d", angulo);
        arrastrar(v, &frase, &azul, 0);
        COMPROBAR(texto_elegido(v, t, "azul"), "extremo inicial con giro de %d", angulo);
        arrastrar(v, &azul, &frase, 0);
        arrastrar(v, &frase, &puerto, 2);
        COMPROBAR(texto_elegido(v, t, "Puerto"), "volver a la palabra con giro de %d", angulo);
    }
    kv_vista_giro(vista, giro);
    ajustar(v, KV_AJUSTE_PAGINA);
}

static void comprobar_cancelacion(ventana *v, double x, double y) {
    guint64 revision = v->doc->revision;
    elegir_util(v, KV_NOTA_TRAZO);
    contacto(v, GDK_TOUCH_BEGIN, 0, x, y);
    contacto(v, GDK_TOUCH_UPDATE, 0, x+40, y+21);
    COMPROBAR(v->notas.trazo && v->notas.trazo->len > 1, "trazo provisional");
    contacto(v, GDK_TOUCH_CANCEL, 0, x+40, y+21);
    COMPROBAR(!v->notas.trazo && v->doc->revision == revision, "un trazo cancelado no se guarda");
    cerrar_anotador(v);
    contacto(v, GDK_TOUCH_BEGIN, 0, x, y);
    contacto(v, GDK_TOUCH_UPDATE, 0, x, y-56);
    contacto(v, GDK_TOUCH_CANCEL, 0, x, y-56);
    COMPROBAR(!v->inercia && !v->arrastre && !v->dedo.alternar, "un arrastre cancelado no deja inercia");
}

static void comprobar_pinza(ventana *v) {
    float z = kv_vista_zoom_actual(v->doc->vista);
    contacto(v, GDK_TOUCH_BEGIN, 0, 100, 150);
    contacto(v, GDK_TOUCH_BEGIN, 1, 200, 150);
    contacto(v, GDK_TOUCH_UPDATE, 1, 260, 150);
    COMPROBAR(v->en_gesto && kv_vista_zoom_actual(v->doc->vista) > z*1.3, "la pinza toma los dos contactos");
    contacto(v, GDK_TOUCH_END, 1, 260, 150);
    contacto(v, GDK_TOUCH_END, 0, 100, 150);
    COMPROBAR(!v->en_gesto && !v->dedo.alternar && !v->arrastre, "la pinza no provoca un toque simple");
    ajustar(v, KV_AJUSTE_PAGINA);
}

/* 0 mientras se espera, 1 al terminar, -1 si hubo algún fallo. */
int prueba_tactil(ventana *v) {
    static int paso;
    static gint64 inicio;
    static double x, y;
    const capa *c = capa_de(v->doc, 0);
    if (!c || !c->texto) return 0;
    const kv_texto *t = c->texto;
    switch (paso) {
    case 0:
        quitar_seleccion(v);
        ajustar(v, KV_AJUSTE_PAGINA);
        kv_vista_a_pantalla(v->doc->vista, 0, 58, 380, &x, &y);
        x /= v->escala; y /= v->escala;
        contacto(v, GDK_TOUCH_BEGIN, 0, x, y);
        COMPROBAR(v->toque_breve && !v->seleccionando, "el primer contacto no inicia selección de ratón");
        inicio = g_get_monotonic_time();
        paso++;
        return 0;
    case 1:
        if (!v->dedo.palabra && g_get_monotonic_time()-inicio < 3000000) return 0;
        contacto(v, GDK_TOUCH_END, 0, x, y);
        COMPROBAR(v->dedo.acciones && v->dedo.tiradores && texto_elegido(v, t, "Puerto"),
                  "una pulsación larga muestra acciones y tiradores para Puerto");
        if (fallos) return -1;
        comprobar_extremos(v, t);
        quitar_seleccion(v);
        comprobar_cancelacion(v, x, y);
        comprobar_pinza(v);
        contacto(v, GDK_TOUCH_BEGIN, 0, 80, 90);
        contacto(v, GDK_TOUCH_END, 0, 80, 90);
        COMPROBAR(v->dedo.alternar, "el toque espera por si hay un segundo contacto");
        paso++;
        return 0;
    default:
        if (v->dedo.alternar) return 0;
        COMPROBAR(v->barra_oculta && !gtk_widget_get_visible(v->barra), "ocultar la cabecera con un toque");
        contacto(v, GDK_TOUCH_BEGIN, 0, 80, 90);
        contacto(v, GDK_TOUCH_END, 0, 80, 90);
        contacto(v, GDK_TOUCH_BEGIN, 0, 80, 90);
        contacto(v, GDK_TOUCH_END, 0, 80, 90);
        COMPROBAR(!v->dedo.alternar && v->zoom_doble > 0 && v->barra_oculta, "ampliar sin alternar la cabecera");
        v->zoom_doble = 0;
        ajustar(v, KV_AJUSTE_PAGINA);
        return fallos ? -1 : 1;
    }
}
