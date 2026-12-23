/* SPDX-License-Identifier: AGPL-3.0-only */
/* Una caja no es un cambio por cada píxel recorrido. Verificar el diálogo,
 * el lienzo a los cuatro giros, la pila de deshacer y la copia en disco. */
#include "lector.h"
#include "prueba.h"
#include <glib/gstdio.h>

void pulsar_tecla(GtkWidget *w, guint tecla, guint estado);
void contacto(ventana *v, GdkEventType tipo, int dedo, double x, double y);

static bool preparar(const char *archivo) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 400 360] >>",
        "<< /Type /Page /Parent 2 0 R >>"
    };
    size_t largo;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &largo);
    kv_err error;
    kv_doc *d = kv_doc_abrir_memoria(pdf, largo, &error);
    const kv_punto puntos[] = {{60,260},{100,275},{130,265}};
    const uint8_t px[] = {70,90,25,255,140,100,64,100};
    const kv_imagen im = {.rgba=px, .ancho=2, .alto=1};
    const kv_nota_nueva notas[] = {
        {.clase=KV_NOTA_ICONO, .caja={45,45,69,69}, .texto="Muelle", .color=0xffd85c},
        {.clase=KV_NOTA_TRAZO, .puntos=puntos, .n_puntos=3, .grosor=3, .color=0x456789},
        {.clase=KV_NOTA_SELLO, .caja={180,190,260,230}, .imagen=&im},
        {.clase=KV_NOTA_TEXTO, .caja={140,75,285,100}, .texto="Puerto"}
    };
    kv_edicion ed = {.nuevas=notas, .n_nuevas=G_N_ELEMENTS(notas)};
    bool bien = d && !kv_doc_guardar(d, &ed, archivo, -1);
    if (d) kv_doc_cerrar(d);
    free(pdf);
    return bien;
}

static const kv_nota *buscar(ventana *v, kv_nota_clase clase, bool nueva) {
    const kv_nota *lista;
    int n = notas_pagina(v->doc, capa_de(v->doc, 0), &lista);
    for (int i = 0; i < n; i++) if (lista[i].clase == clase && (lista[i].id < 0) == nueva) return lista+i;
    return NULL;
}

static void pantalla(ventana *v, int x, int y, double *px, double *py) {
    kv_vista_a_pantalla(v->doc->vista, 0, x, y, px, py);
    *px /= v->escala; *py /= v->escala;
}

static void raton(ventana *v, int x, int y, int dx, int dy, bool cancelar) {
    GdkEventButton e = {.type=GDK_BUTTON_PRESS, .button=1};
    pantalla(v, x, y, &e.x, &e.y);
    guint64 revision = v->doc->revision;
    unsigned pasos = v->doc->deshacer.length;
    COMPROBAR(clic_texto(v, &e) && v->notas.pos, "agarrar la nota en %d, %d", x, y);
    GdkEventMotion m = {.type=GDK_MOTION_NOTIFY, .state=GDK_BUTTON1_MASK};
    for (int i = 1; i < 10; i++) {
        pantalla(v, x+dx*i/10, y+dy*i/10, &m.x, &m.y);
        mover_texto(v, &m);
    }
    COMPROBAR(v->doc->revision == revision, "un arrastre provisional no modifica el historial");
    if (cancelar) pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
    e.type = GDK_BUTTON_RELEASE;
    pantalla(v, x+dx, y+dy, &e.x, &e.y);
    soltar_texto(v, &e);
    COMPROBAR(!v->notas.pos && !v->notas.editor && v->doc->deshacer.length == pasos+!cancelar,
              "confirmar al soltar una sola vez, nunca tras Esc");
}

static void cuatro_giros(ventana *v) {
    kv_vista *a = v->doc->vista;
    for (int g = 0; g < 360; g += 90) {
        kv_vista_giro(a, g);
        ajustar(v, KV_AJUSTE_PAGINA);
        raton(v, 56, 56, 30, 45, true);
        raton(v, 56, 56, 30, 45, false);
        const kv_nota *n = buscar(v, KV_NOTA_ICONO, false);
        COMPROBAR(n && fabs(n->caja.x0-75) < .02 && fabs(n->caja.y0-90) < .02, "giro %d con ratón", g);
        activar(v, "deshacer");
        n = buscar(v, KV_NOTA_ICONO, false);
        COMPROBAR(n && fabs(n->caja.x0-45) < .02 && fabs(n->caja.y0-45) < .02, "restaurar el icono");
        if (fallos) return;
        editar_nota(v, 0, n);
        if (!v->notas.editor) { COMPROBAR(false, "editar el icono"); return; }
        gtk_dialog_response(GTK_DIALOG(v->notas.editor), 2);
        COMPROBAR(colocando(v) && gtk_widget_get_visible(v->notas.ajuste) &&
                  !gtk_widget_get_visible(v->notas.escalar), "modo de colocación del icono");
        pulsar_tecla(v->marco, GDK_KEY_F6, 0);
        COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->notas.aceptar, "F6 llega a Aplicar");
        gtk_widget_grab_focus(v->hoja);
        pulsar_tecla(v->marco, GDK_KEY_Right, GDK_SHIFT_MASK);
        pulsar_tecla(v->marco, GDK_KEY_Up, 0);
        pulsar_tecla(v->marco, GDK_KEY_Return, 0);
        double x0, y0, x1, y1;
        pantalla(v, 45, 45, &x0, &y0);
        n = buscar(v, KV_NOTA_ICONO, false);
        if (!n) { COMPROBAR(false, "conservar el icono"); return; }
        kv_vista_a_pantalla(a, 0, n->caja.x0, n->caja.y0, &x1, &y1);
        double dx = x1/v->escala-x0, dy = y1/v->escala-y0;
        COMPROBAR(dx > 0 && dy < 0 && fabs(dx/dy+10) < .15, "flechas en pantalla a %d°: %.3f, %.3f", g, dx, dy);
        activar(v, "deshacer");
    }
}

static void comprobar_tacto(ventana *v) {
    double x, y, x1, y1;
    pantalla(v, 56, 56, &x, &y);
    pantalla(v, 81, 76, &x1, &y1);
    guint64 revision = v->doc->revision;
    contacto(v, GDK_TOUCH_UPDATE, 0, x1, y1);
    contacto(v, GDK_TOUCH_END, 0, x1, y1);
    COMPROBAR(colocando(v) && v->doc->revision == revision && !v->arrastre && !v->inercia,
              "pulsación larga sobre una nota y movimiento pendiente de confirmar");
    if (fallos) return;
    gtk_button_clicked(GTK_BUTTON(v->notas.aceptar));
    const kv_nota *n = buscar(v, KV_NOTA_ICONO, false);
    COMPROBAR(n && fabs(n->caja.x0-70) < .02 && fabs(n->caja.y0-65) < .02, "mover el icono con un dedo");
    activar(v, "deshacer");
    n = buscar(v, KV_NOTA_ICONO, false);
    if (!n) { COMPROBAR(false, "falta el icono"); return; }
    situar_nota(v, 0, n->id, n->clase, n->caja);
    contacto(v, GDK_TOUCH_BEGIN, 0, x, y);
    contacto(v, GDK_TOUCH_UPDATE, 0, x1, y1);
    contacto(v, GDK_TOUCH_CANCEL, 0, x1, y1);
    COMPROBAR(!v->notas.pos && v->doc->revision == revision && !v->arrastre,
              "GDK_TOUCH_CANCEL no confirma el movimiento");
}

static void tinta_y_sello(ventana *v) {
    raton(v, 100, 275, 60, 49, false);
    const kv_nota *n = buscar(v, KV_NOTA_TRAZO, false);
    COMPROBAR(n && sobre_nota(n, 160, 324, 1) && !sobre_nota(n, 100, 275, 1), "seguir el trazo existente");
    if (fallos) return;
    modificar_nota(v, 0, n->id, "Salida", 0x174c84, false);
    raton(v, 160, 324, 18, -38, false);
    n = buscar(v, KV_NOTA_TRAZO, false);
    COMPROBAR(n && n->color == 0x174c84 && !g_strcmp0(n->texto, "Salida") &&
              sobre_nota(n, 178, 286, 1), "mover dos veces conservando comentario y color");
    const kv_punto puntos[] = {{20,160},{60,175},{90,180}};
    kv_nota_nueva nuevo = {.clase=KV_NOTA_TRAZO, .puntos=puntos, .n_puntos=3, .texto="Entrada", .grosor=3};
    agregar_nota(v, &nuevo);
    raton(v, 60, 175, 55, 22, false);
    activar(v, "deshacer");
    n = buscar(v, KV_NOTA_TRAZO, true);
    COMPROBAR(n && sobre_nota(n, 60, 175, 1), "los puntos del historial no se movieron");
    activar(v, "rehacer");
    n = buscar(v, KV_NOTA_TRAZO, true);
    COMPROBAR(n && sobre_nota(n, 115, 197, 1), "rehacer recupera el trazo desplazado");
    n = buscar(v, KV_NOTA_SELLO, false);
    if (!n) { COMPROBAR(false, "sello sin comentario"); return; }
    situar_nota(v, 0, n->id, n->clase, n->caja);
    COMPROBAR(gtk_widget_get_visible(v->notas.escalar), "se puede cambiar el tamaño del sello");
    pulsar_tecla(v->marco, GDK_KEY_plus, 0);
    pulsar_tecla(v->marco, GDK_KEY_Escape, 0);
    n = buscar(v, KV_NOTA_SELLO, false);
    COMPROBAR(!colocando(v) && n && fabs(n->caja.x0-180) < .02, "Esc descarta el tamaño provisional");
    if (fallos) return;
    situar_nota(v, 0, n->id, n->clase, n->caja);
    pulsar_tecla(v->marco, GDK_KEY_plus, 0);
    double x, y;
    pantalla(v, 390, 350, &x, &y);
    pulsar_posicion(v, x, y);
    arrastrar_nota(v, x, y, true);
    gtk_button_clicked(GTK_BUTTON(v->notas.aceptar));
    n = buscar(v, KV_NOTA_SELLO, false);
    COMPROBAR(n && fabs(n->caja.x0-312) < .02 && fabs(n->caja.y0-316) < .02 &&
              fabs(n->caja.x1-400) < .02 && fabs(n->caja.y1-360) < .02, "sello a escala, contenido en la página");
    if (fallos) return;
    modificar_nota(v, 0, n->id, "Puerto norte", -1, false);
    raton(v, 170, 83, 10, 30, false);
    kv_nota_nueva texto = {.clase=KV_NOTA_TEXTO, .texto="Escala", .caja={35,100,120,125}};
    agregar_nota(v, &texto);
    raton(v, 50, 109, 20, -35, false);
}

static void comprobar_guardado(const char *archivo) {
    kv_err error;
    kv_doc *d = kv_doc_abrir(archivo, &error);
    kv_nota *lista = NULL;
    int total = d ? kv_doc_notas(d, 0, &lista) : 0;
    int vistos = 0;
    for (int i = 0; i < total; i++) {
        const kv_nota *n = lista+i;
        kv_rect r = n->caja;
        if (n->clase == KV_NOTA_TRAZO && !g_strcmp0(n->texto, "Salida") &&
            n->n_puntos == 3 && sobre_nota(n, 178, 286, 1) && n->color == 0x174c84) vistos |= 1;
        if (n->clase == KV_NOTA_TRAZO && !g_strcmp0(n->texto, "Entrada") &&
            n->n_puntos == 3 && sobre_nota(n, 115, 197, 1)) vistos |= 2;
        if (n->clase == KV_NOTA_SELLO && !g_strcmp0(n->texto, "Puerto norte") &&
            fabs(r.x0-312) < .02 && fabs(r.y0-316) < .02 && fabs(r.x1-400) < .02 && fabs(r.y1-360) < .02) vistos |= 4;
        if (n->clase == KV_NOTA_TEXTO && !g_strcmp0(n->texto, "Puerto") &&
            fabs(r.x0-150) < .02 && fabs(r.y0-105) < .02) vistos |= 8;
        if (n->clase == KV_NOTA_TEXTO && !g_strcmp0(n->texto, "Escala") &&
            fabs(r.x0-55) < .02 && fabs(r.y0-65) < .02) vistos |= 16;
    }
    COMPROBAR(total == 6 && vistos == 31, "reabrir trazos, textos y sello movidos: %d notas, máscara %d", total, vistos);
    kv_notas_liberar(lista, total);
    if (d) kv_doc_cerrar(d);
}

int prueba_posicion(ventana *principal, ventana **otra, const char *carpeta) {
    static char *ruta, *copia;
    static int paso;
    static gint64 inicio;
    if (!*otra) {
        ruta = g_build_filename(carpeta, "posiciones.pdf", NULL);
        copia = g_build_filename(carpeta, "movidas.pdf", NULL);
        COMPROBAR(preparar(ruta), "preparar las anotaciones");
        if (fallos) goto fin;
        *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(principal->marco)), ruta);
        return 0;
    }
    ventana *v = *otra;
    documento *d = v->doc;
    capa *c = capa_de(d, 0);
    if (!c || v->primera_pintura || d->guardando || d->preparando_fondo) return 0;
    if (!paso) {
        COMPROBAR(c->n_notas == 4, "cuatro anotaciones en la página de prueba");
        if (fallos) goto fin;
        ajustar(v, KV_AJUSTE_PAGINA);
        double x, y;
        pantalla(v, 56, 56, &x, &y);
        contacto(v, GDK_TOUCH_BEGIN, 0, x, y);
        inicio = g_get_monotonic_time();
        paso++;
        return 0;
    }
    if (paso == 1) {
        if (!colocando(v) && g_get_monotonic_time()-inicio < 3000000) return 0;
        comprobar_tacto(v);
        if (!fallos) cuatro_giros(v);
        if (!fallos) tinta_y_sello(v);
        if (fallos) goto fin;
        guardar_en(v, copia, false);
        paso++;
        return 0;
    }
    COMPROBAR(d->fondo && d->aspecto_visible == d->aspecto, "fondo actualizado tras los movimientos");
    comprobar_guardado(copia);
fin:
    if (*otra) gtk_widget_destroy((*otra)->marco);
    *otra = NULL;
    g_remove(ruta); g_remove(copia);
    g_free(ruta); g_free(copia);
    return fallos ? -1 : 1;
}
