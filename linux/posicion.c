/* SPDX-License-Identifier: AGPL-3.0-only */
/* Al arrastrar se representa el destino. Solo al soltar se toma una foto
 * del historial y, para las notas que ya venían en el PDF, se rehace el fondo. */
#include "lector.h"
#include <math.h>
#include <string.h>

struct ubicacion {
    int pagina, id;
    imagen_nota *imagen;
    guint64 revision;
    kv_nota_clase clase;
    kv_rect origen, caja, inicio, previa;
    float ancho, alto;
    double x, y;
    bool manual, barra, arrastrando, umbral;
    guint aviso;
};

bool se_puede_mover(const kv_nota *n) {
    if (!n || !n->id || !(n->caja.x0 < n->caja.x1) || !(n->caja.y0 < n->caja.y1)) return false;
    switch (n->clase) {
    case KV_NOTA_TRAZO: return n->n_puntos > 0 && n->puntos;
    case KV_NOTA_TEXTO: return n->recolorea;
    case KV_NOTA_ICONO: case KV_NOTA_SELLO: return true;
    default: return false;
    }
}

bool colocando(ventana *v) {
    return v->notas.pos && v->notas.pos->manual;
}

bool cancelar_posicion(ventana *v) {
    anotador *a = &v->notas;
    ubicacion *u = a->pos;
    if (!u) return false;
    a->pos = NULL;
    v->pulsado = false;
    if (u->aviso) g_source_remove(u->aviso);
    if (v->marco) {
        if (u->manual) {
            if (!u->barra) gtk_widget_hide(a->barra);
            estado_anotador(v);
        }
        gtk_widget_queue_draw(v->hoja);
    }
    soltar_imagen(u->imagen);
    g_free(u);
    return true;
}

static void confirmar(ventana *v) {
    ubicacion *u = v->notas.pos;
    if (!u) return;
    kv_rect r = u->caja, o = u->origen;
    int p = u->pagina, id = u->id;
    bool vigente = v->doc && v->doc->revision == u->revision;
    imagen_nota *im = vigente ? retener_imagen(u->imagen) : NULL;
    cancelar_posicion(v);
    if (!v->marco || !vigente) { soltar_imagen(im); return; }
    gtk_widget_grab_focus(v->hoja);
    if (im) {
        kv_vista_mostrar(v->doc->vista, p, r);
        agregar_sello(v, p, r, im);
        actualizar(v);
        soltar_imagen(im);
        anunciar(v->hoja, "Imagen insertada. Ctrl+Z para deshacer");
        return;
    }
    if (fabs(r.x0-o.x0) < .001 && fabs(r.y0-o.y0) < .001 &&
        fabs(r.x1-o.x1) < .001 && fabs(r.y1-o.y1) < .001) return;
    if (mover_nota(v, p, id, r)) anunciar(v->hoja, "Anotación movida. Ctrl+Z para deshacer");
}

static gboolean anunciar_posicion(gpointer datos) {
    ventana *v = datos;
    v->notas.pos->aviso = 0;
    anunciar(v->hoja, atk_object_get_description(gtk_widget_get_accessible(v->notas.aceptar)));
    return G_SOURCE_REMOVE;
}

/* En el PDF el separador es el punto. Leer las fracciones en español y no
 * alargar el anuncio de una posición entera con cuatro «coma cero». */
static void puntos(char *s, gsize n, double x) {
    g_snprintf(s, n, "%.1f", x);
    char *p = strpbrk(s, ".,");
    if (p) *p = p[1] == '0' ? 0 : ',';
}

static void mostrar(ventana *v, bool seguir) {
    ubicacion *u = v->notas.pos;
    kv_rect r = u->caja;
    if (u->manual) {
        char x[48], y[48], w[48], h[48], s[288];
        puntos(x, sizeof(x), r.x0);
        puntos(y, sizeof(y), r.y0);
        puntos(w, sizeof(w), r.x1-r.x0);
        puntos(h, sizeof(h), r.y1-r.y0);
        g_snprintf(s, sizeof(s), "X %s   Y %s     %s × %s pt", x, y, w, h);
        gtk_label_set_text(GTK_LABEL(v->notas.coordenadas), s);
        g_snprintf(s, sizeof(s), "Desde la izquierda %s, desde arriba %s. Ancho %s, alto %s puntos", x, y, w, h);
        atk_object_set_description(gtk_widget_get_accessible(v->notas.aceptar), s);
        if (u->aviso) g_source_remove(u->aviso);
        u->aviso = seguir ? g_timeout_add(330, anunciar_posicion, v) : 0;
    }
    if (seguir) {
        kv_vista_mostrar(v->doc->vista, u->pagina, r);
        actualizar(v);
    } else gtk_widget_queue_draw(v->hoja);
}

/* Ceder el contacto a la pinza, la búsqueda o el lector. Perder un
 * arrastre no debe borrar el dibujo que aún se está colocando. */
void interrumpir_posicion(ventana *v) {
    ubicacion *u = v->notas.pos;
    if (!u || !u->imagen) { cancelar_posicion(v); return; }
    if (!u->arrastrando) return;
    u->arrastrando = false;
    u->caja = u->previa;
    if (v->marco) mostrar(v, false);
}

static void ajustar_caja(ubicacion *u, double x, double y, double w, double h) {
    x = CLAMP(x, 0., MAX(0., u->ancho-w));
    y = CLAMP(y, 0., MAX(0., u->alto-h));
    u->caja = (kv_rect){x,y,x+w,y+h};
}

static void escala(ventana *v, double factor) {
    ubicacion *u = v->notas.pos;
    if (!u || u->clase != KV_NOTA_SELLO) return;
    kv_rect r = u->caja;
    double w = r.x1-r.x0, h = r.y1-r.y0;
    factor = MIN(MAX(factor, 8./MAX(w,h)), MIN(u->ancho/w, u->alto/h));
    ajustar_caja(u, r.x0+w*(1-factor)/2, r.y0+h*(1-factor)/2, w*factor, h*factor);
    mostrar(v, true);
}

bool tecla_posicion(ventana *v, guint k, bool mayusculas) {
    ubicacion *u = v->notas.pos;
    if (!u || !u->manual) return false;
    int dx = 0, dy = 0;
    switch (k) {
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: confirmar(v); return true;
    case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: escala(v, 1.1); return true;
    case GDK_KEY_minus: case GDK_KEY_KP_Subtract: escala(v, 1/1.1); return true;
    case GDK_KEY_Left: dx = -1; break;
    case GDK_KEY_Right: dx = 1; break;
    case GDK_KEY_Up: dy = -1; break;
    case GDK_KEY_Down: dy = 1; break;
    default: return false;
    }
    for (int g = kv_vista_giro_actual(v->doc->vista); g > 0; g -= 90) {
        int a = dx; dx = dy; dy = -a;
    }
    int paso = mayusculas ? 10 : 1;
    kv_rect r = u->caja;
    ajustar_caja(u, r.x0+dx*paso, r.y0+dy*paso, r.x1-r.x0, r.y1-r.y0);
    mostrar(v, true);
    return true;
}

static void comenzar(ubicacion *u, double x, double y) {
    u->inicio = u->caja;
    u->x = x;
    u->y = y;
    u->arrastrando = true;
}

static ubicacion *preparar(ventana *v, int p, int id, kv_nota_clase clase, kv_rect r) {
    ubicacion *u = v->notas.pos = g_new0(ubicacion, 1);
    u->pagina = p;
    u->id = id;
    u->clase = clase;
    u->origen = u->caja = r;
    u->revision = v->doc->revision;
    kv_doc_tam(v->doc->pdf, p, &u->ancho, &u->alto);
    return u;
}

static void modo_manual(ventana *v) {
    anotador *a = &v->notas;
    ubicacion *u = a->pos;
    u->manual = true;
    u->barra = gtk_widget_get_visible(a->barra);
    v->mano = false;
    gtk_widget_show(a->barra);
    gtk_widget_set_visible(a->escalar, u->clase == KV_NOTA_SELLO);
    estado_anotador(v);
    mostrar(v, false);
    gtk_widget_grab_focus(v->hoja);
    anunciar(v->hoja, u->clase == KV_NOTA_SELLO ?
        "Mover sello con las flechas. Más o menos para cambiar el tamaño. Intro para aplicar. Esc para cancelar" :
        "Mover con las flechas. Mayús para avanzar diez puntos. Intro para aplicar. Esc para cancelar");
}

void situar_imagen(ventana *v, imagen_nota *im, int p, const kv_rect *hueco) {
    if (!im || !permite_editar(v)) return;
    elegir_util(v, KV_NOTA_OTRA);
    quitar_seleccion(v);
    kv_vista *a = v->doc->vista;
    if (p < 0) p = kv_vista_pagina(a);
    float w, h, x, y;
    kv_doc_tam(v->doc->pdf, p, &w, &h);
    double factor;
    if (hueco && hueco->x1 > hueco->x0 && hueco->y1 > hueco->y0) {
        x = (hueco->x0+hueco->x1)/2;
        y = (hueco->y0+hueco->y1)/2;
        factor = .94*MIN(MIN(hueco->x1-hueco->x0, w)/im->ancho, MIN(hueco->y1-hueco->y0, h)/im->alto);
    } else {
        int centro;
        if (!kv_vista_a_pagina(a, v->ancho/2., v->alto/2., &centro, &x, &y) || centro != p) {
            x = w/2; y = h/2;
        }
        factor = MIN(MIN(w*.50, 216.)/im->ancho, h*.35/im->alto);
    }
    double ancho = factor*im->ancho, alto = factor*im->alto;
    ubicacion *u = preparar(v, p, 0, KV_NOTA_SELLO, (kv_rect){0});
    u->imagen = retener_imagen(im);
    ajustar_caja(u, x-ancho/2, y-alto/2, ancho, alto);
    kv_vista_mostrar(a, p, u->caja);
    actualizar(v);
    modo_manual(v);
}

void situar_nota(ventana *v, int pagina, int id, kv_nota_clase clase, kv_rect caja) {
    if (!permite_editar(v)) return;
    elegir_util(v, KV_NOTA_OTRA);
    quitar_seleccion(v);
    kv_vista_mostrar(v->doc->vista, pagina, caja);
    actualizar(v);
    preparar(v, pagina, id, clase, caja);
    modo_manual(v);
}

bool coger_nota(ventana *v, int pagina, const kv_nota *n, double x, double y, bool tactil) {
    if (!se_puede_mover(n) || v->notas.pos || v->notas.pendiente || v->doc->guardable != KV_OK) return false;
    ubicacion *u = preparar(v, pagina, n->id, n->clase, n->caja);
    if (tactil) modo_manual(v);
    comenzar(u, x, y);
    return true;
}

/* En el modo con confirmación, un toque fuera de la caja cambia el centro.
 * Al arrastrar desde dentro se conserva el punto que se ha agarrado. */
bool pulsar_posicion(ventana *v, double x, double y) {
    ubicacion *u = v->notas.pos;
    if (!u || !u->manual) return false;
    int p;
    float px, py;
    if (!kv_vista_a_pagina(v->doc->vista, x*v->escala, y*v->escala, &p, &px, &py) ||
        p != u->pagina) return true;
    kv_rect r = u->caja;
    u->previa = r;
    if (px < r.x0 || px > r.x1 || py < r.y0 || py > r.y1) {
        double w = r.x1-r.x0, h = r.y1-r.y0;
        ajustar_caja(u, px-w/2, py-h/2, w, h);
        mostrar(v, false);
    }
    comenzar(u, x, y);
    return true;
}

bool arrastrar_nota(ventana *v, double x, double y, bool fin) {
    ubicacion *u = v->notas.pos;
    if (!u || !u->arrastrando) return false;
    if (!v->doc || v->doc->revision != u->revision) return cancelar_posicion(v);
    if (!u->manual && !u->umbral) {
        u->umbral = gtk_drag_check_threshold(v->hoja, u->x, u->y, x, y);
        if (!u->umbral) {
            if (fin) {
                cancelar_posicion(v);
                abrir_elemento(v, x, y);
            }
            return true;
        }
    }
    double dx = (x-u->x)*v->escala, dy = (y-u->y)*v->escala;
    cairo_matrix_t m;
    if (matriz_pagina(v->doc->vista, u->pagina, &m) && cairo_matrix_invert(&m) == CAIRO_STATUS_SUCCESS) {
        cairo_matrix_transform_distance(&m, &dx, &dy);
        kv_rect r = u->inicio;
        ajustar_caja(u, r.x0+dx, r.y0+dy, r.x1-r.x0, r.y1-r.y0);
        mostrar(v, false);
    }
    if (fin) {
        u->arrastrando = false;
        if (!u->manual) confirmar(v);
    }
    return true;
}

void dibujar_posicion(ventana *v, int pagina, cairo_t *cr, double unidad) {
    ubicacion *u = v->notas.pos;
    if (!u || u->pagina != pagina || (!u->manual && !u->umbral)) return;
    kv_rect r = u->caja;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    if (u->imagen) pintar_imagen(cr, u->imagen, r, 1.);
    cairo_rectangle(cr, r.x0, r.y0, r.x1-r.x0, r.y1-r.y0);
    if (!u->imagen) {
        cairo_set_source_rgba(cr, .12, .46, .97, .15);
        cairo_fill_preserve(cr);
    }
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_set_line_width(cr, unidad*4);
    cairo_stroke_preserve(cr);
    cairo_set_source_rgb(cr, .06, .25, .6);
    cairo_set_line_width(cr, unidad*2);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void al_cambiar_tamano(GtkButton *b, ventana *v) {
    double f = g_object_get_data(G_OBJECT(b), "aumentar") ? 1.1 : 1/1.1;
    escala(v, f);
}

GtkWidget *controles_posicion(ventana *v) {
    anotador *a = &v->notas;
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    a->coordenadas = gtk_label_new("");
    gtk_widget_set_margin_start(a->coordenadas, 6);
    gtk_container_add(GTK_CONTAINER(fila), a->coordenadas);
    a->escalar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    for (int i = 0; i < 2; i++) {
        const char *nombre = i ? "Agrandar el sello (+)" : "Reducir el sello (−)";
        GtkWidget *b = gtk_button_new_from_icon_name(i ? "list-add-symbolic" : "list-remove-symbolic",
                                                     GTK_ICON_SIZE_BUTTON);
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        nombre_accesible(b, nombre);
        gtk_widget_set_tooltip_text(b, nombre);
        g_object_set_data(G_OBJECT(b), "aumentar", GINT_TO_POINTER(i));
        g_signal_connect(b, "clicked", G_CALLBACK(al_cambiar_tamano), v);
        gtk_container_add(GTK_CONTAINER(a->escalar), b);
    }
    gtk_container_add(GTK_CONTAINER(fila), a->escalar);
    a->aceptar = gtk_button_new_with_mnemonic("_Aplicar");
    gtk_widget_set_tooltip_text(a->aceptar, "Aplicar la posición (Intro)");
    g_signal_connect_swapped(a->aceptar, "clicked", G_CALLBACK(confirmar), v);
    gtk_style_context_add_class(gtk_widget_get_style_context(a->aceptar), "suggested-action");
    gtk_container_add(GTK_CONTAINER(fila), a->aceptar);
    return fila;
}
