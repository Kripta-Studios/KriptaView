/* SPDX-License-Identifier: AGPL-3.0-only */
/* Herramientas de anotación. Seleccionar varias páginas es una sola edición,
 * incluso cuando haya que volver a extraer el texto en segundo plano. */
#include "lector.h"
#include <math.h>
#include <string.h>

typedef struct herramienta {
    const char *nombre, *icono, *ayuda, *indicacion;
    int color;
} herramienta;

static const herramienta utiles[] = {
    [KV_NOTA_RESALTADO] = {"Resaltar", NULL, "Resaltar (Ctrl+Mayús+H)", "Selecciona el texto que quieres resaltar", 0xffdc38},
    [KV_NOTA_SUBRAYADO] = {"Subrayar", "format-text-underline-symbolic", "Subrayar (Ctrl+U)",
                           "Selecciona el texto que quieres subrayar", 0x2866cd},
    [KV_NOTA_TACHADO] = {"Tachar", "format-text-strikethrough-symbolic", "Tachar (Ctrl+Mayús+X)",
                         "Selecciona el texto que quieres tachar", 0xc43830},
    [KV_NOTA_ICONO] = {"Comentar", "chat-message-new-symbolic", "Comentar o poner una nota (Ctrl+Mayús+M)",
                       "Pulsa donde quieras la nota, o Intro para dejarla en el centro", 0xffd85c},
    [KV_NOTA_TEXTO] = {"Añadir texto", "insert-text-symbolic", "Escribir sobre la página",
                       "Pulsa donde quieras escribir, o Intro para hacerlo en el centro", 0x1e3657},
    [KV_NOTA_TRAZO] = {"Dibujar", "document-edit-symbolic", "Dibujar (Ctrl+Mayús+P)",
                       "Dibuja sobre la página. Esc para soltar el lápiz", 0x245fbb},
};

typedef struct marcado {
    cursor a, b;
    kv_nota_clase clase;
    int color;
    char *comentario;
    GArray *notas, *cuadros;
    GCancellable *cancelar;
    const char *error;
    gsize ocupado;
} marcado;

static void marcar_pagina_texto(marcado *m, int p, const kv_texto *t) {
    if (!t) { m->error = T("No se pudo leer el texto de la selección."); return; }
    int desde = p == m->a.pagina ? m->a.posicion : 0;
    int hasta = p == m->b.pagina ? m->b.posicion : kv_texto_n(t);
    int n = kv_texto_cajas(t, desde, hasta, NULL, 0);
    if (n <= 0) return;
    m->ocupado += (gsize)n*sizeof(kv_cuad) + (m->comentario ? strlen(m->comentario) : 0);
    if (m->ocupado > 32*MIB) { m->error = T("La selección es muy extensa. Prueba con menos páginas."); return; }
    guint inicio = m->cuadros->len;
    g_array_set_size(m->cuadros, inicio + (guint)n);
    kv_texto_cajas(t, desde, hasta, &g_array_index(m->cuadros, kv_cuad, inicio), n);
    kv_nota_nueva nota = {.pagina=p, .clase=m->clase, .color=m->color,
                          .opacidad=m->clase == KV_NOTA_RESALTADO ? .45f : 1.f,
                          .n_cuadros=n, .texto=m->comentario};
    g_array_append_val(m->notas, nota);
}

static void preparar_marcas(documento *d, gpointer datos) {
    marcado *m = datos;
    for (int p = m->a.pagina; p <= m->b.pagina && !m->error; p++) {
        if (g_cancellable_is_cancelled(m->cancelar)) return;
        const kv_texto *t = kv_doc_texto(d->pdf, p);
        marcar_pagina_texto(m, p, t);
        if (t) kv_texto_soltar(t);
    }
}

bool preparando_anotacion(ventana *v) {
    if (colocando(v)) {
        aviso(v, T("Confirma la posición con Intro o pulsa Esc para cancelar."));
        gtk_widget_grab_focus(v->hoja);
        return true;
    }
    if (!v->notas.pendiente) return false;
    aviso(v, T("Preparando la anotación. Espera o pulsa Esc para cancelar."));
    return true;
}

GCancellable *iniciar_anotacion(ventana *v) {
    v->notas.pendiente = g_cancellable_new();
    v->notas.temporal = !gtk_widget_get_visible(v->notas.barra);
    gtk_widget_show(v->notas.barra);
    estado_anotador(v);
    anunciar(v->hoja, T("Preparando la anotación. Esc para cancelar"));
    return g_object_ref(v->notas.pendiente);
}

void terminar_anotacion(ventana *v) {
    anotador *a = &v->notas;
    g_clear_object(&a->pendiente);
    if (a->temporal) gtk_widget_hide(a->barra);
    a->temporal = false;
    estado_anotador(v);
}

static void aceptar_marcas(ventana *v, documento *d, gpointer datos) {
    (void)d;
    marcado *m = datos;
    if (m->cancelar != v->notas.pendiente) return;
    terminar_anotacion(v);
    if (m->error) { aviso(v, m->error); return; }
    if (!m->notas->len) { aviso(v, T("La selección no contiene texto que se pueda marcar.")); return; }
    /* Fijar las vistas cuando el vector de cuadros ya no va a crecer. */
    const kv_cuad *cuadros = (const kv_cuad *)m->cuadros->data;
    kv_nota_nueva *notas = (kv_nota_nueva *)m->notas->data;
    for (guint i = 0; i < m->notas->len; i++) {
        notas[i].cuadros = cuadros;
        cuadros += notas[i].n_cuadros;
    }
    agregar_notas(v, notas, (int)m->notas->len);
    cursor a, b;
    if (limites_seleccion(v, &a, &b) && a.pagina == m->a.pagina && a.posicion == m->a.posicion &&
        b.pagina == m->b.pagina && b.posicion == m->b.posicion) quitar_seleccion(v);
    anunciar(v->hoja, T("Anotación añadida"));
}

static void soltar_marcas(gpointer datos) {
    marcado *m = datos;
    g_array_unref(m->cuadros);
    g_array_unref(m->notas);
    g_clear_object(&m->cancelar);
    g_free(m->comentario);
    g_free(m);
}

void marcar_seleccion(ventana *v, kv_nota_clase clase, int color, const char *comentario) {
    cursor a, b;
    if (!permite_editar(v) || !limites_seleccion(v, &a, &b)) return;
    marcado *m = g_new0(marcado, 1);
    m->a = a;
    m->b = b;
    m->clase = clase;
    m->color = color;
    m->comentario = g_strdup(comentario);
    m->notas = g_array_new(FALSE, FALSE, sizeof(kv_nota_nueva));
    m->cuadros = g_array_new(FALSE, FALSE, sizeof(kv_cuad));
    capa *c = a.pagina == b.pagina ? capa_de(v->doc, a.pagina) : NULL;
    if (c && c->texto && kv_texto_n(c->texto) < 50000) {
        marcar_pagina_texto(m, a.pagina, c->texto);
        aceptar_marcas(v, v->doc, m);
        soltar_marcas(m);
    } else {
        m->cancelar = iniciar_anotacion(v);
        tarea(v, v->doc, m, preparar_marcas, aceptar_marcas, soltar_marcas);
    }
}

static kv_nota_clase util_color(const anotador *a) {
    return a->activo ? a->activo : KV_NOTA_RESALTADO;
}

void estado_anotador(ventana *v) {
    anotador *a = &v->notas;
    if (!v->marco || !a->barra) return;
    bool visible = gtk_widget_get_visible(a->barra);
    a->ajustando = true;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->alternar), visible);
    for (int i = KV_NOTA_RESALTADO; i <= KV_NOTA_TRAZO; i++) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->util[i]), i == (int)a->activo);
        gtk_widget_set_sensitive(a->util[i], !a->pendiente);
    }
    a->ajustando = false;
    gtk_widget_set_sensitive(a->color, !a->pendiente);
    gtk_widget_set_sensitive(a->insertar, !a->pendiente);
    gtk_widget_set_sensitive(a->deshacer, !a->pendiente && v->doc && v->doc->deshacer.length);
    gtk_widget_set_sensitive(a->rehacer, !a->pendiente && v->doc && v->doc->rehacer.length);
    bool ajustar = colocando(v);
    gtk_widget_set_visible(a->herramientas, !ajustar);
    gtk_widget_set_visible(a->ajuste, ajustar);
    const char *salida = ajustar ? T("Cancelar el movimiento (Esc)") :
                         a->pendiente ? T("Cancelar la anotación") : T("Hecho (Esc)");
    nombre_accesible(a->cerrar, salida);
    gtk_widget_set_tooltip_text(a->cerrar, salida);
    const char *s = ajustar ? T("Arrastra o usa las flechas. Intro para aplicar") :
                    a->pendiente ? T("Preparando la anotación. Esc para cancelar") : T(utiles[a->activo].indicacion);
    gtk_label_set_text(GTK_LABEL(a->indicacion), s ? s : "");
    gtk_widget_set_visible(a->indicacion, !!s);
    char *nombre = g_strdup_printf(T("Color de %s"), T(utiles[util_color(a)].nombre));
    gtk_widget_set_tooltip_text(a->color, nombre);
    nombre_accesible(a->color, nombre);
    g_free(nombre);
    gtk_widget_queue_draw(a->muestra);
    estado_flotante(v);
}

static void activar_util(ventana *v, kv_nota_clase clase) {
    anotador *a = &v->notas;
    cancelar_posicion(v);
    cancelar_trazo(v);
    a->activo = clase;
    if (clase) {
        v->mano = false;
        gtk_widget_show(a->barra);
        anunciar(v->hoja, T(utiles[clase].indicacion));
    }
    estado_anotador(v);
    if (v->marco) gtk_widget_grab_focus(v->hoja);
}

void cerrar_anotador(ventana *v) {
    anotador *a = &v->notas;
    if (a->pendiente) g_cancellable_cancel(a->pendiente);
    g_clear_object(&a->pendiente);
    a->temporal = false;
    if (a->editor) gtk_widget_destroy(a->editor);
    cancelar_posicion(v);
    cancelar_trazo(v);
    a->seleccion_tactil = false;
    a->activo = KV_NOTA_OTRA;
    if (!v->marco) return;
    gtk_widget_hide(a->barra);
    estado_anotador(v);
}

bool salir_anotador(ventana *v) {
    anotador *a = &v->notas;
    if (cancelar_posicion(v)) {
        gtk_widget_grab_focus(v->hoja);
        anunciar(v->hoja, T("Movimiento cancelado"));
        return true;
    }
    if (a->pendiente) {
        g_cancellable_cancel(a->pendiente);
        terminar_anotacion(v);
        anunciar(v->hoja, T("Anotación cancelada"));
    } else if (a->trazo) cancelar_trazo(v);
    else if (a->activo) {
        if (v->seleccionando) quitar_seleccion(v);
        activar_util(v, KV_NOTA_OTRA);
    } else if (gtk_widget_get_visible(a->barra)) {
        cerrar_anotador(v);
        gtk_widget_grab_focus(v->hoja);
    } else return false;
    return true;
}

void elegir_util(ventana *v, kv_nota_clase clase) {
    if (v->presentacion || !permite_editar(v)) return;
    anotador *a = &v->notas;
    cursor ini, fin;
    if (clase && clase <= KV_NOTA_ICONO && limites_seleccion(v, &ini, &fin)) {
        activar_util(v, KV_NOTA_OTRA);
        if (clase == KV_NOTA_ICONO) comentar_seleccion(v);
        else marcar_seleccion(v, clase, a->colores[clase], NULL);
        return;
    }
    if (clase) quitar_seleccion(v);
    activar_util(v, a->activo == clase ? KV_NOTA_OTRA : clase);
}

void aplicar_util(ventana *v) {
    kv_nota_clase clase = v->notas.activo;
    if (clase >= KV_NOTA_RESALTADO && clase <= KV_NOTA_TACHADO)
        marcar_seleccion(v, clase, v->notas.colores[clase], NULL);
}

bool colocar_nota(ventana *v, double x, double y) {
    kv_nota_clase clase = v->notas.activo;
    if (clase != KV_NOTA_ICONO && clase != KV_NOTA_TEXTO) return false;
    int p;
    float px, py;
    if (x < 0 && y < 0) {
        p = kv_vista_pagina(v->doc->vista);
        kv_doc_tam(v->doc->pdf, p, &px, &py);
        px /= 2;
        py /= 2;
    } else if (!kv_vista_a_pagina(v->doc->vista, x*v->escala, y*v->escala, &p, &px, &py)) return true;
    activar_util(v, KV_NOTA_OTRA);
    nueva_nota(v, p, px, py, clase);
    return true;
}

void cancelar_trazo(ventana *v) {
    v->notas.goma = false;
    if (!v->notas.trazo) return;
    g_clear_pointer(&v->notas.trazo, g_array_unref);
    if (v->marco) gtk_widget_queue_draw(v->hoja);
}

bool iniciar_trazo(ventana *v, double x, double y) {
    anotador *a = &v->notas;
    if (!v->doc || v->en_gesto || a->activo != KV_NOTA_TRAZO) return false;
    cancelar_trazo(v);
    kv_punto q;
    if (!kv_vista_a_pagina(v->doc->vista, x*v->escala, y*v->escala, &a->pagina, &q.x, &q.y)) return true;
    a->trazo = g_array_sized_new(FALSE, FALSE, sizeof(kv_punto), 128);
    g_array_append_val(a->trazo, q);
    gtk_widget_queue_draw(v->hoja);
    return true;
}

void mover_trazo(ventana *v, double x, double y, bool fin) {
    anotador *a = &v->notas;
    if (!a->trazo || !v->doc) return;
    int p;
    kv_punto q;
    if (kv_vista_a_pagina(v->doc->vista, x*v->escala, y*v->escala, &p, &q.x, &q.y) && p == a->pagina) {
        kv_punto prev = g_array_index(a->trazo, kv_punto, a->trazo->len-1);
        if (hypot(q.x-prev.x, q.y-prev.y) > .08) g_array_append_val(a->trazo, q);
    } else fin = true;
    if (fin) {
        kv_nota_nueva nota = {.pagina=a->pagina, .clase=KV_NOTA_TRAZO, .color=a->colores[KV_NOTA_TRAZO],
                              .puntos=(kv_punto *)a->trazo->data, .n_puntos=(int)a->trazo->len,
                              .grosor=GROSOR_LAPIZ, .opacidad=1};
        agregar_nota(v, &nota);
        cancelar_trazo(v);
    } else gtk_widget_queue_draw(v->hoja);
}

/* La goma del lápiz quita trazos enteros; lo demás no lo toca. Entre dos avisos del lápiz se mira cada pocos píxeles: si
 * va deprisa, se los saltaría. */
static void quitar_trazos(ventana *v, double x, double y) {
    int p;
    kv_punto q;
    kv_vista *a = v->doc->vista;
    if (!kv_vista_a_pagina(a, x*v->escala, y*v->escala, &p, &q.x, &q.y)) return;
    float margen = 6.f*v->escala/(v->densidad*kv_vista_zoom_actual(a));
    const kv_nota *notas;
    capa *c = capa_de(v->doc, p);
    for (int i = c ? notas_pagina(v->doc, c, &notas)-1 : -1; i >= 0; i--) {
        if (notas[i].clase != KV_NOTA_TRAZO || !notas[i].id || !sobre_nota(notas+i, q.x, q.y, margen)) continue;
        modificar_nota(v, p, notas[i].id, NULL, -1, true);
        anunciar(v->hoja, T("Anotación eliminada. Ctrl+Z para deshacer"));
        return;
    }
}

bool iniciar_goma(ventana *v, double x, double y) {
    anotador *a = &v->notas;
    if (!v->doc || v->en_gesto || a->activo != KV_NOTA_TRAZO) return false;
    cancelar_trazo(v);
    a->goma = true;
    a->goma_x = x;
    a->goma_y = y;
    quitar_trazos(v, x, y);
    return true;
}

void mover_goma(ventana *v, double x, double y, bool fin) {
    anotador *a = &v->notas;
    if (!a->goma || !v->doc) return;
    int n = CLAMP((int)ceil(hypot(x-a->goma_x, y-a->goma_y)/5), 1, 200);
    double x0 = a->goma_x, y0 = a->goma_y;
    for (int i = 1; i <= n; i++) quitar_trazos(v, x0+(x-x0)*i/n, y0+(y-y0)*i/n);
    a->goma_x = x;
    a->goma_y = y;
    a->goma = !fin;
}

/* Lo que se puede hacer con el texto seleccionado, en el orden de Android. El mismo para la barra que sale junto a la
 * selección y para el menú del botón derecho o Mayús+F10. */
enum { COPIAR = -1, BUSCAR = -2, TODA = -3 };
static const struct { int que, color; const char *nombre; } acciones[] = {
    {COPIAR, -1, "Copiar"},
    {KV_NOTA_RESALTADO, 0xffdc38, "Resaltar en amarillo"}, {KV_NOTA_RESALTADO, 0x7ed87e, "Resaltar en verde"},
    {KV_NOTA_RESALTADO, 0x7cc0ff, "Resaltar en azul"}, {KV_NOTA_RESALTADO, 0xff8fbc, "Resaltar en rosa"},
    {KV_NOTA_SUBRAYADO, -1, "Subrayar"}, {KV_NOTA_TACHADO, -1, "Tachar"}, {KV_NOTA_ICONO, -1, "Comentar"},
    {BUSCAR, -1, "Buscar"}, {TODA, -1, "Toda la página"}
};

static void elegir_en_menu(GtkWidget *item, ventana *v) {
    int i = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item), "accion"));
    if (acciones[i].que != TODA) ocultar_acciones(v);
    gtk_widget_grab_focus(v->hoja);
    switch (acciones[i].que) {
    case COPIAR: copiar_seleccion(v); break;
    case BUSCAR: buscar_seleccion(v); break;
    case TODA: seleccionar_pagina(v); break;
    case KV_NOTA_RESALTADO: marcar_seleccion(v, KV_NOTA_RESALTADO, acciones[i].color, NULL); break;
    default: elegir_util(v, (kv_nota_clase)acciones[i].que);
    }
}

static gboolean pintar_circulo(GtkWidget *w, cairo_t *cr, gpointer datos) {
    int rgb = GPOINTER_TO_INT(datos);
    double x = gtk_widget_get_allocated_width(w)/2., y = gtk_widget_get_allocated_height(w)/2.;
    cairo_arc(cr, x, y, MIN(x, y)-1, 0, 2*G_PI);
    cairo_set_source_rgb(cr, ((rgb>>16)&255)/255., ((rgb>>8)&255)/255., (rgb&255)/255.);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, .3);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    return FALSE;
}

static GtkWidget *circulo(int rgb, int lado) {
    GtkWidget *w = gtk_drawing_area_new();
    gtk_widget_set_size_request(w, lado, lado);
    gtk_widget_set_valign(w, GTK_ALIGN_CENTER);
    g_signal_connect(w, "draw", G_CALLBACK(pintar_circulo), GINT_TO_POINTER(rgb));
    return w;
}

/* No bloquea la página: se puede volver a los tiradores o ampliar la selección sin cerrarla antes. */
GtkWidget *acciones_tactiles(ventana *v) {
    GtkWidget *pop = gtk_popover_new(v->hoja);
    gtk_popover_set_modal(GTK_POPOVER(pop), FALSE);
    nombre_accesible(pop, T("Acciones de la selección"));
    GtkWidget *rejilla = gtk_grid_new();
    gtk_container_add(GTK_CONTAINER(pop), rejilla);
    bool dedo = v->dedo.tiradores, editar = v->doc->guardable == KV_OK, estrecha = v->ancho < 620*v->escala;
    int lado = dedo ? 44 : 32, col = 0, fila = 0;
    for (int i = 0; i < (int)G_N_ELEMENTS(acciones); i++) {
        int que = acciones[i].que;
        if (que > 0 && !editar) continue;
        if (estrecha && editar && que == KV_NOTA_SUBRAYADO) { fila = 1; col = 0; }
        const char *nombre = T(acciones[i].nombre), *icono = que > 0 ? utiles[que].icono : NULL;
        GtkWidget *b;
        if (acciones[i].color >= 0) {
            b = gtk_button_new();
            gtk_container_add(GTK_CONTAINER(b), circulo(acciones[i].color, 22));
        } else b = icono ? boton_simbolo(icono) : gtk_button_new_with_label(nombre);
        dar_clase(b, "kv-plano");
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        gtk_widget_set_size_request(b, lado, lado);
        nombre_accesible(b, nombre);
        if (icono || acciones[i].color >= 0) gtk_widget_set_tooltip_text(b, nombre);
        g_object_set_data(G_OBJECT(b), "accion", GINT_TO_POINTER(i));
        g_signal_connect(b, "clicked", G_CALLBACK(elegir_en_menu), v);
        gtk_grid_attach(GTK_GRID(rejilla), b, col++, fila, 1, 1);
    }
    return pop;
}

void menu_seleccion(ventana *v, const GdkEvent *ev) {
    cursor a, b;
    if (!limites_seleccion(v, &a, &b)) return;
    GtkWidget *menu = gtk_menu_new();
    gtk_menu_attach_to_widget(GTK_MENU(menu), v->hoja, NULL);
    ocultar_acciones(v);
    for (int i = 0; i < (int)G_N_ELEMENTS(acciones); i++) {
        if (acciones[i].que > 0 && v->doc->guardable != KV_OK) continue;
        GtkWidget *item = gtk_menu_item_new_with_label(T(acciones[i].nombre));
        if (acciones[i].color >= 0) {
            GtkWidget *nombre = g_object_ref(gtk_bin_get_child(GTK_BIN(item))), *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
            gtk_container_remove(GTK_CONTAINER(item), nombre);
            gtk_container_add(GTK_CONTAINER(fila), circulo(acciones[i].color, 16));
            gtk_container_add(GTK_CONTAINER(fila), nombre);
            gtk_container_add(GTK_CONTAINER(item), fila);
            nombre_accesible(item, T(acciones[i].nombre));
            g_object_unref(nombre);
        }
        g_object_set_data(G_OBJECT(item), "accion", GINT_TO_POINTER(i));
        g_signal_connect(item, "activate", G_CALLBACK(elegir_en_menu), v);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    }
    g_signal_connect_swapped(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), menu);
    gtk_widget_show_all(menu);
    if (ev) gtk_menu_popup_at_pointer(GTK_MENU(menu), ev);
    else gtk_menu_popup_at_widget(GTK_MENU(menu), v->hoja, GDK_GRAVITY_CENTER, GDK_GRAVITY_CENTER, NULL);
}

static void alternar(GtkButton *b, ventana *v) {
    (void)b;
    anotador *a = &v->notas;
    if (a->ajustando) return;
    if (colocando(v)) {
        if (GTK_WIDGET(b) == a->cerrar) salir_anotador(v);
        else { estado_anotador(v); preparando_anotacion(v); }
        return;
    }
    if (gtk_widget_get_visible(a->barra)) {
        if (a->pendiente) {
            if (GTK_WIDGET(b) == a->cerrar) salir_anotador(v);
            else {
                estado_anotador(v);
                preparando_anotacion(v);
            }
            return;
        }
        cerrar_anotador(v);
    } else if (!v->presentacion && permite_editar(v)) {
        gtk_widget_show(a->barra);
        estado_anotador(v);
    } else estado_anotador(v);
    if (v->doc) gtk_widget_grab_focus(v->hoja);
}

static void pulsar_util(GtkButton *b, ventana *v) {
    if (v->notas.ajustando) return;
    int i = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "clase"));
    elegir_util(v, (kv_nota_clase)i);
    estado_anotador(v);
}

typedef struct muestra { int rgb; const char *nombre; } muestra;
static const muestra paleta[] = {
    {0xffdc38, "Amarillo"}, {0x7ed87e, "Verde claro"}, {0x7cc0ff, "Azul claro"}, {0xff8fbc, "Rosa"},
    {0x245fbb, "Azul"}, {0xc43830, "Rojo"}, {0x2a8a4a, "Verde"}, {0x202020, "Negro"}
};

static gboolean dibujar_color(GtkWidget *w, cairo_t *cr, ventana *v) {
    anotador *a = &v->notas;
    int actual = a->colores[util_color(a)];
    int rgb = w == a->muestra ? actual : GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "rgb"));
    double x = gtk_widget_get_allocated_width(w)/2., y = gtk_widget_get_allocated_height(w)/2.;
    GdkRGBA color;
    gtk_style_context_get_color(gtk_widget_get_style_context(w), GTK_STATE_FLAG_NORMAL, &color);
    cairo_arc(cr, x, y, MIN(x, y)-2., 0, 2*G_PI);
    cairo_set_source_rgb(cr, ((rgb>>16)&255)/255., ((rgb>>8)&255)/255., (rgb&255)/255.);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, color.red, color.green, color.blue, .45);
    cairo_set_line_width(cr, 1.);
    cairo_stroke(cr);
    if (w != a->muestra && rgb == actual) {
        double contraste = ((rgb>>8)&255) > 160 ? .08 : 1.;
        cairo_set_source_rgb(cr, contraste, contraste, contraste);
        cairo_move_to(cr, x-4, y);
        cairo_line_to(cr, x-1, y+3);
        cairo_line_to(cr, x+5, y-4);
        cairo_set_line_width(cr, 2.);
        cairo_stroke(cr);
    }
    return FALSE;
}

static void cambiar_color(GtkButton *b, ventana *v) {
    anotador *a = &v->notas;
    kv_nota_clase clase = util_color(a);
    int rgb = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "rgb"));
    a->colores[clase] = rgb >= 0 ? rgb : utiles[clase].color;
    gtk_popover_popdown(gtk_menu_button_get_popover(GTK_MENU_BUTTON(a->color)));
    estado_anotador(v);
    gtk_widget_grab_focus(v->hoja);
}

static GtkWidget *boton_color(ventana *v) {
    anotador *a = &v->notas;
    GtkWidget *boton = gtk_menu_button_new();
    gtk_button_set_relief(GTK_BUTTON(boton), GTK_RELIEF_NONE);
    a->muestra = gtk_drawing_area_new();
    gtk_widget_set_size_request(a->muestra, 20, 20);
    g_signal_connect(a->muestra, "draw", G_CALLBACK(dibujar_color), v);
    GtkWidget *flecha = gtk_bin_get_child(GTK_BIN(boton));
    if (flecha) gtk_container_remove(GTK_CONTAINER(boton), flecha);
    gtk_container_add(GTK_CONTAINER(boton), a->muestra);
    GtkWidget *pop = gtk_popover_new(boton);
    GtkWidget *rejilla = gtk_grid_new();
    gtk_container_set_border_width(GTK_CONTAINER(rejilla), 8);
    gtk_grid_set_column_homogeneous(GTK_GRID(rejilla), TRUE);
    gtk_container_add(GTK_CONTAINER(pop), rejilla);
    for (int i = 0; i < (int)G_N_ELEMENTS(paleta); i++) {
        GtkWidget *b = gtk_button_new();
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        nombre_accesible(b, T(paleta[i].nombre));
        gtk_widget_set_tooltip_text(b, T(paleta[i].nombre));
        GtkWidget *punto = gtk_drawing_area_new();
        gtk_widget_set_size_request(punto, 24, 24);
        g_object_set_data(G_OBJECT(punto), "rgb", GINT_TO_POINTER(paleta[i].rgb));
        g_object_set_data(G_OBJECT(b), "rgb", GINT_TO_POINTER(paleta[i].rgb));
        g_signal_connect(punto, "draw", G_CALLBACK(dibujar_color), v);
        g_signal_connect(b, "clicked", G_CALLBACK(cambiar_color), v);
        gtk_container_add(GTK_CONTAINER(b), punto);
        gtk_grid_attach(GTK_GRID(rejilla), b, i%4, i/4, 1, 1);
    }
    GtkWidget *reset = gtk_button_new_with_label(T("Color predeterminado"));
    gtk_button_set_relief(GTK_BUTTON(reset), GTK_RELIEF_NONE);
    g_object_set_data(G_OBJECT(reset), "rgb", GINT_TO_POINTER(-1));
    g_signal_connect(reset, "clicked", G_CALLBACK(cambiar_color), v);
    gtk_grid_attach(GTK_GRID(rejilla), reset, 0, 2, 4, 1);
    gtk_widget_show_all(rejilla);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(boton), pop);
    return boton;
}

static GtkWidget *boton_util(const char *icono, const char *nombre, const char *ayuda) {
    GtkWidget *b = gtk_toggle_button_new();
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    if (icono) gtk_container_add(GTK_CONTAINER(b), simbolo(icono, GTK_ICON_SIZE_BUTTON));
    else gtk_button_set_label(GTK_BUTTON(b), nombre);
    nombre_accesible(b, ayuda);
    gtk_widget_set_tooltip_text(b, ayuda);
    return b;
}

/* La búsqueda cambia de extremo para dejar a la vista su resultado.
 * Si coincide con la barra de anotación, dejar sitio a ambas sin cambiar
 * la escala del documento ni depender del tema o el tamaño de letra. */
void situar_anotador(ventana *v) {
    GtkWidget *barra = v->notas.barra, *buscar = v->buscar;
    GtkAlign lado = gtk_widget_get_valign(barra);
    int margen = lado == GTK_ALIGN_START ? 10 : 18;
    if (gtk_widget_get_visible(buscar) && lado == gtk_widget_get_valign(buscar)) {
        int alto;
        gtk_widget_get_preferred_height(gtk_bin_get_child(GTK_BIN(buscar)), NULL, &alto);
        margen += alto + 12;
    }
    gtk_widget_set_margin_top(barra, lado == GTK_ALIGN_START ? margen : 0);
    gtk_widget_set_margin_bottom(barra, lado == GTK_ALIGN_END ? margen : 0);
}

static void mover_barra(GtkButton *boton, ventana *v) {
    GtkWidget *barra = v->notas.barra;
    bool arriba = gtk_widget_get_valign(barra) == GTK_ALIGN_END;
    gtk_widget_set_valign(barra, arriba ? GTK_ALIGN_START : GTK_ALIGN_END);
    const char *nombre = arriba ? T("Mover herramientas abajo") : T("Mover herramientas arriba");
    const char *icono = arriba ? "go-down-symbolic" : "go-up-symbolic";
    if (gtk_button_get_image(boton)) gtk_button_set_image(boton, simbolo(icono, GTK_ICON_SIZE_BUTTON));
    else gtk_button_set_label(boton, arriba ? "↓" : "↑");
    nombre_accesible(GTK_WIDGET(boton), nombre);
    gtk_widget_set_tooltip_text(GTK_WIDGET(boton), nombre);
    situar_anotador(v);
    estado_flotante(v);
}

void instalar_anotador(ventana *v, GtkWidget *contenedor) {
    anotador *a = &v->notas;
    a->alternar = gtk_toggle_button_new();
    gtk_button_set_relief(GTK_BUTTON(a->alternar), GTK_RELIEF_NONE);
    gtk_container_add(GTK_CONTAINER(a->alternar), icono("lapiz", 24));
    dar_clase(a->alternar, "kv-icono");
    nombre_accesible(a->alternar, T("Herramientas de anotación"));
    gtk_widget_set_tooltip_text(a->alternar, T("Herramientas de anotación"));
    g_signal_connect(a->alternar, "clicked", G_CALLBACK(alternar), v);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(v->barra), a->alternar);
    a->barra = gtk_event_box_new();
    gtk_widget_set_halign(a->barra, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(a->barra, GTK_ALIGN_END);
    gtk_widget_set_margin_bottom(a->barra, 18);
    gtk_style_context_add_class(gtk_widget_get_style_context(a->barra), "kv-busqueda");
    gtk_overlay_add_overlay(GTK_OVERLAY(contenedor), a->barra);
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 5);
    gtk_container_add(GTK_CONTAINER(a->barra), caja);
    a->indicacion = gtk_label_new("");
    gtk_widget_set_margin_start(a->indicacion, 6);
    gtk_widget_set_margin_end(a->indicacion, 6);
    gtk_widget_set_margin_top(a->indicacion, 2);
    gtk_container_add(GTK_CONTAINER(caja), a->indicacion);
    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_halign(fila, GTK_ALIGN_CENTER);
    atk_object_set_role(gtk_widget_get_accessible(fila), ATK_ROLE_TOOL_BAR);
    nombre_accesible(fila, T("Herramientas de anotación"));
    gtk_container_add(GTK_CONTAINER(caja), fila);
    a->herramientas = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_container_add(GTK_CONTAINER(fila), a->herramientas);
    a->ajuste = controles_posicion(v);
    gtk_container_add(GTK_CONTAINER(fila), a->ajuste);
    for (int i = KV_NOTA_RESALTADO; i <= KV_NOTA_TRAZO; i++) {
        const herramienta *u = &utiles[i];
        a->colores[i] = u->color;
        GtkWidget *b = a->util[i] = boton_util(u->icono, T(u->nombre), T(u->ayuda));
        g_object_set_data(G_OBJECT(b), "clase", GINT_TO_POINTER(i));
        g_signal_connect(b, "clicked", G_CALLBACK(pulsar_util), v);
        gtk_container_add(GTK_CONTAINER(a->herramientas), b);
    }
    a->insertar = boton_insertar(v);
    gtk_container_add(GTK_CONTAINER(a->herramientas), a->insertar);
    a->color = boton_color(v);
    gtk_container_add(GTK_CONTAINER(a->herramientas), a->color);
    gtk_container_add(GTK_CONTAINER(a->herramientas), gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    a->deshacer = boton(v, "edit-undo-symbolic", "Deshacer (Ctrl+Z)", "deshacer");
    a->rehacer = boton(v, "edit-redo-symbolic", "Rehacer (Ctrl+Mayús+Z)", "rehacer");
    gtk_container_add(GTK_CONTAINER(a->herramientas), a->deshacer);
    gtk_container_add(GTK_CONTAINER(a->herramientas), a->rehacer);
    a->mover = boton_simbolo("go-up-symbolic");
    gtk_button_set_relief(GTK_BUTTON(a->mover), GTK_RELIEF_NONE);
    nombre_accesible(a->mover, T("Mover herramientas arriba"));
    gtk_widget_set_tooltip_text(a->mover, T("Mover herramientas arriba"));
    g_signal_connect(a->mover, "clicked", G_CALLBACK(mover_barra), v);
    gtk_container_add(GTK_CONTAINER(fila), a->mover);
    a->cerrar = boton_simbolo("window-close-symbolic");
    gtk_button_set_relief(GTK_BUTTON(a->cerrar), GTK_RELIEF_NONE);
    g_signal_connect(a->cerrar, "clicked", G_CALLBACK(alternar), v);
    gtk_container_add(GTK_CONTAINER(fila), a->cerrar);
    gtk_widget_show_all(caja);
    gtk_widget_set_no_show_all(a->barra, TRUE);
    estado_anotador(v);
}
