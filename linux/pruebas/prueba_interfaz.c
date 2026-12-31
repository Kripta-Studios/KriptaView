/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un recorrido como el de quien usa el lector: inicio, abrir, leer, señalar, guardar, volver y seguir por donde se iba.
 * Pantalla aislada con Xvfb. Los documentos son copias de los de ejemplo, en una carpeta temporal. */
#include "pruebas_gtk.h"
#include <unistd.h>

typedef struct guion {
    ventana *v;
    char *carpeta, *uno, *clave, *malo;
    char *romano, *dos, *copia, *movido, *firmado;
    int paso, desde;
    gint64 plazo;
    float zoom;
    GBytes *antes;
} guion;

/* ==================== Ayudas ==================== */

static GtkWidget *dialogo(ventana *v) {
    GList *l = gtk_window_list_toplevels();
    GtkWidget *d = NULL;
    for (GList *p = l; p; p = p->next)
        if (GTK_IS_DIALOG(p->data) && gtk_widget_get_mapped(p->data) &&
            gtk_window_get_transient_for(p->data) == GTK_WINDOW(v->marco)) d = p->data;
    g_list_free(l);
    return d;
}

static void responder(guion *g, int respuesta) {
    GtkWidget *d = dialogo(g->v);
    COMPROBAR(d, "falta el diálogo en el paso %d", g->paso);
    if (d) gtk_dialog_response(GTK_DIALOG(d), respuesta);
}

static void tecla(GtkWidget *w, guint k, guint estado) {
    GdkEvent *e = gdk_event_new(GDK_KEY_PRESS);
    e->key.window = g_object_ref(gtk_widget_get_window(w));
    e->key.keyval = k;
    e->key.state = estado;
    gdk_event_set_device(e, gdk_seat_get_keyboard(gdk_display_get_default_seat(gtk_widget_get_display(w))));
    gboolean usado = FALSE;
    g_signal_emit_by_name(w, "key-press-event", e, &usado);
    COMPROBAR(usado, "tecla %s", gdk_keyval_name(k));
    gdk_event_free(e);
}

static const char *nombre_leido(GtkWidget *w) { return atk_object_get_name(gtk_widget_get_accessible(w)); }

static bool pantalla(ventana *v, const char *nombre) {
    return !g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(v->pila)), nombre);
}

static GtkWidget *tarjeta(ventana *v, int i) {
    return GTK_WIDGET(gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(v->recientes), i));
}

static bool dice(GtkWidget *w, const char *que) {
    const char *s = w ? nombre_leido(w) : NULL;
    return s && strstr(s, que);
}

static bool copiar(const char *de, const char *a) {
    char *b = NULL;
    gsize n;
    bool bien = g_file_get_contents(de, &b, &n, NULL) && g_file_set_contents(a, b, (gssize)n, NULL);
    g_free(b);
    return bien;
}

static GBytes *contenido(const char *ruta) {
    char *b = NULL;
    gsize n = 0;
    return g_file_get_contents(ruta, &b, &n, NULL) ? g_bytes_new_take(b, n) : NULL;
}

static bool tiene_nota(const char *ruta, int pagina, const char *s) {
    kv_err err;
    kv_doc *d = kv_doc_abrir(ruta, &err);
    kv_nota *notas = NULL;
    int n = d ? kv_doc_notas(d, pagina, &notas) : 0;
    bool si = false;
    for (int i = 0; i < n; i++) si |= !g_strcmp0(notas[i].texto, s);
    kv_notas_liberar(notas, n);
    if (d) kv_doc_cerrar(d);
    return si;
}

static void anotar(ventana *v, const char *s) {
    kv_nota_nueva nota = {.clase=KV_NOTA_ICONO, .caja={20, 20, 44, 44}, .color=0xffdc38, .texto=s};
    agregar_nota(v, &nota);
    COMPROBAR(hay_cambios(v->doc), "la nota «%s» cuenta como cambio", s);
}

/* ==================== Esperas ==================== */

static bool leyendo(guion *g) {
    documento *d = g->v->doc;
    return d && !g->v->primera_pintura && !d->guardando && !gtk_widget_get_visible(g->v->espera);
}
static bool vacia(guion *g) { return gtk_widget_get_visible(g->v->vacio); }
static bool una_tarjeta(guion *g) { return tarjeta(g->v, 0) && pantalla(g->v, "inicio"); }
static bool con_dialogo(guion *g) { return dialogo(g->v) != NULL; }
static bool con_error(guion *g) { return pantalla(g->v, "error"); }
static bool hoja_dentro(guion *g) { return gtk_revealer_get_child_revealed(GTK_REVEALER(g->v->hoja_abajo)); }
static bool hoja_fuera(guion *g) { return !gtk_widget_get_visible(g->v->hoja_abajo); }
static bool con_texto(guion *g) {
    capa *c = capa_de(g->v->doc, kv_vista_pagina(g->v->doc->vista));
    return leyendo(g) && c && c->texto;
}
static bool con_campos(guion *g) {
    capa *c = capa_de(g->v->doc, 7);
    return leyendo(g) && c && c->n_campos > 2;
}
static bool con_etiquetas(guion *g) { return leyendo(g) && g->v->doc->etiquetas; }
static bool con_portada(guion *g) {
    char *s = ruta_portada(g->uno);
    bool si = leyendo(g) && g->v->doc->con_portada && g_file_test(s, G_FILE_TEST_EXISTS);
    g_free(s);
    return si;
}
static bool asentada(guion *g) { return leyendo(g) && g->v->doc->con_portada; }
static bool ausente(guion *g) { return una_tarjeta(g) && dice(tarjeta(g->v, 0), "ya no está en su sitio"); }

/* ==================== Inicio y lectura ==================== */

static void empezar(guion *g) { (void)g; }

static void ver_vacia(guion *g) {
    ventana *v = g->v;
    COMPROBAR(pantalla(v, "inicio") && !gtk_widget_get_visible(v->recientes), "sin documento se ve el inicio, vacío");
    COMPROBAR(gtk_widget_get_visible(v->rotulo) && !gtk_widget_get_visible(v->salir) && !gtk_widget_get_visible(v->menu) &&
              gtk_widget_get_visible(v->boton_aspecto) && gtk_widget_get_visible(v->acerca),
              "la cabecera del inicio solo tiene lo suyo");
    abrir(v, g->uno, NULL);
}

static void ver_documento_abierto(guion *g) {
    ventana *v = g->v;
    COMPROBAR(pantalla(v, "documento") && !strcmp(gtk_label_get_text(GTK_LABEL(v->titulo)), "Cuaderno uno.pdf"),
              "el nombre del documento va en la cabecera");
    COMPROBAR(gtk_widget_get_visible(v->salir) && gtk_widget_get_visible(v->marcador) && gtk_widget_get_visible(v->lupa) &&
              !gtk_widget_get_visible(v->rotulo) && !gtk_widget_get_visible(v->guardar), "la cabecera del lector");
    COMPROBAR(gtk_widget_get_visible(v->flotante) && !gtk_widget_get_visible(v->etiqueta), "la barra de abajo, a la vista");
    desplazar(v, 0, 300, false);
    ver_flotante(v, false);
    COMPROBAR(gtk_widget_get_visible(v->etiqueta) && !gtk_revealer_get_reveal_child(GTK_REVEALER(v->flotante)),
              "al desplazarse queda la etiqueta");
    raton_en_hoja(v, v->raton_x, v->raton_y);
    COMPROBAR(v->flotante_oculta, "un aviso sin movimiento no trae la barra");
    raton_en_hoja(v, v->raton_x+30, v->raton_y);
    COMPROBAR(!v->flotante_oculta && !gtk_widget_get_visible(v->etiqueta), "al mover el ratón vuelve la barra");
    ver_flotante(v, false);
    tecla(v->marco, GDK_KEY_g, GDK_CONTROL_MASK | GDK_MOD1_MASK);
    COMPROBAR(!v->flotante_oculta && gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->pagina,
              "ir a la página con el teclado trae la barra");
    ver_flotante(v, false);
    COMPROBAR(!v->flotante_oculta, "la barra no se aparta con el foco dentro");
    gtk_entry_set_text(GTK_ENTRY(v->pagina), "99");
    g_signal_emit_by_name(v->pagina, "activate");
    COMPROBAR(kv_vista_pagina(v->doc->vista) == 0, "una página que no existe no mueve nada");
    gtk_widget_grab_focus(v->hoja);
}

static bool estrecha(guion *g) { return leyendo(g) && !gtk_widget_get_visible(g->v->pagina); }
static bool ancha(guion *g) { return leyendo(g) && gtk_widget_get_mapped(g->v->pagina) && gtk_widget_get_visible(g->v->boton_zoom); }

static bool con_menu(guion *g) {
    GtkPopover *pop = gtk_menu_button_get_popover(GTK_MENU_BUTTON(g->v->menu));
    return gtk_widget_get_mapped(GTK_WIDGET(pop));
}

static GtkWidget *fila_menu(GtkWidget *w, const char *accion) {
    if (!g_strcmp0(g_object_get_data(G_OBJECT(w), "accion"), accion)) return w;
    GtkWidget *hallada = NULL;
    GList *hijos = GTK_IS_CONTAINER(w) ? gtk_container_get_children(GTK_CONTAINER(w)) : NULL;
    for (GList *l = hijos; l && !hallada; l = l->next) hallada = fila_menu(l->data, accion);
    g_list_free(hijos);
    return hallada;
}

/* Lo que no admite un documento no se pierde para el siguiente. */
static void abrir_menu(guion *g) {
    ventana *v = g->v;
    GtkWidget *pop = GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(v->menu)));
    GtkWidget *dibujar = fila_menu(pop, "dibujar"), *capas = fila_menu(pop, "capas");
    v->doc->guardable = KV_E_CONTRASENA;
    gtk_widget_show(pop);
    COMPROBAR(dibujar && capas && !gtk_widget_get_visible(dibujar), "sin permiso no se ofrece dibujar");
    gtk_widget_hide(pop);
    v->doc->guardable = KV_OK;
    gtk_widget_show(v->opcionales.panel);
    gtk_widget_show(pop);
    COMPROBAR(gtk_widget_get_visible(dibujar) && gtk_widget_get_visible(capas), "al volver a abrir el menú, sí");
    gtk_widget_hide(pop);
    gtk_widget_hide(v->opcionales.panel);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(v->menu), TRUE);
}

static void estrechar(guion *g) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(g->v->menu), FALSE);
    activar(g->v, "panel");
    gtk_window_resize(GTK_WINDOW(g->v->marco), 420, 700);
}

static void ver_estrecha(guion *g) {
    ventana *v = g->v;
    COMPROBAR(gtk_widget_get_mapped(v->alternar_panel), "en una ventana estrecha queda el botón que cierra el panel");
    tecla(v->marco, GDK_KEY_g, GDK_CONTROL_MASK | GDK_MOD1_MASK);
    COMPROBAR(!gtk_widget_get_visible(v->lateral), "para escribir la página se cierra el panel");
    gtk_window_resize(GTK_WINDOW(v->marco), 1000, 760);
}

static void saltar(guion *g) {
    ventana *v = g->v;
    ir_a(v, 1);
    quitar_volver(v);
    saltar_a_pagina(v, 5);
    COMPROBAR(kv_vista_pagina(v->doc->vista) == 5 && gtk_widget_get_visible(v->volver) &&
              !strcmp(gtk_label_get_text(GTK_LABEL(v->volver_texto)), "Volver a la página 2"), "tras un salto se ofrece volver");
    gtk_button_clicked(GTK_BUTTON(v->volver));
    COMPROBAR(kv_vista_pagina(v->doc->vista) == 1 && !gtk_widget_get_visible(v->volver), "volver deshace el salto");
    marcar_pagina(v);
    COMPROBAR(pagina_marcada(v->doc, 1) && !strcmp(nombre_leido(v->marcador), "Quitar marcador"), "marcar desde la cabecera");
    ir_a(v, 2);
    COMPROBAR(!strcmp(nombre_leido(v->marcador), "Añadir marcador"), "el botón dice lo de la página en curso");
    ir_a(v, 1);
    gtk_button_clicked(GTK_BUTTON(v->marcador));
    COMPROBAR(!pagina_marcada(v->doc, 1), "el mismo botón lo quita");
    COMPROBAR(!gtk_widget_get_visible(v->pasos[1]), "en continuo no hay botones de pasar página");
    activar(v, "modo");
    COMPROBAR(gtk_widget_get_visible(v->pasos[0]) && gtk_widget_get_visible(v->pasos[1]), "por páginas, sí");
    gtk_button_clicked(GTK_BUTTON(v->pasos[1]));
    COMPROBAR(kv_vista_pagina(v->doc->vista) == 2, "pasar la página con el ratón");
    activar(v, "modo");
}

/* ==================== Panel de ajustes ==================== */

static void pedir_ajustes(guion *g) {
    gtk_widget_grab_focus(g->v->hoja);
    activar(g->v, "ajustes");
}

static void recorrer_ajustes(guion *g) {
    ventana *v = g->v;
    COMPROBAR(gtk_widget_get_visible(v->velo), "la página queda detrás del velo");
    GtkWidget *primero = gtk_window_get_focus(GTK_WINDOW(v->marco));
    int vueltas = 0, dentro = 0;
    for (int i = 0; i < 60 && !vueltas; i++) {
        tecla(v->marco, GDK_KEY_Tab, 0);
        GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
        dentro += foco && gtk_widget_is_ancestor(foco, v->hoja_abajo);
        vueltas += foco == primero;
        if (dentro != i+1) break;
    }
    COMPROBAR(vueltas == 1 && dentro > 6, "Tab da la vuelta sin salir del panel (%d paradas)", dentro);
    cambiar_papel(v, KV_SEPIA);
    COMPROBAR(v->doc->tema == KV_SEPIA && gtk_widget_get_visible(v->hoja_abajo), "el color cambia con el panel abierto");
    cambiar_papel(v, KV_CLARO);
    tecla(v->marco, GDK_KEY_Escape, 0);
    COMPROBAR(!gtk_widget_get_visible(v->velo) && gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->hoja,
              "Esc cierra el panel y devuelve el foco a la página");
    activar(v, "ajustes");
    activar(v, "buscar");
    COMPROBAR(!gtk_widget_get_visible(v->velo) && gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->consulta,
              "buscar con el panel abierto lo cierra y se puede escribir");
    cerrar_busqueda(v);
}

/* ==================== Selección y formulario ==================== */

static void ir_al_texto(guion *g) { ir_a(g->v, 2); }

static void elegir_texto(guion *g) {
    ventana *v = g->v;
    capa *c = capa_de(v->doc, 2);
    v->ancla = (cursor){2, 0};
    v->extremo = (cursor){2, MIN(9, kv_texto_n(c->texto))};
    v->seleccion = true;
    mostrar_acciones(v);
    COMPROBAR(v->dedo.acciones && gtk_widget_get_visible(v->dedo.acciones), "el menú sale junto a lo elegido");
    char *s = kv_texto_utf8(c->texto, 0, 9);
    ocultar_acciones(v);
    buscar_seleccion(v);
    char *buscado = g_strstrip(g_strdup(s ? s : ""));
    COMPROBAR(gtk_widget_get_visible(v->buscar) && *buscado &&
              !strcmp(gtk_entry_get_text(GTK_ENTRY(v->consulta)), buscado), "buscar lo elegido");
    g_free(buscado);
    free(s);
    cerrar_busqueda(v);
    quitar_seleccion(v);
    ir_a(v, 7);
}

static void rellenar(guion *g) {
    capa *c = capa_de(g->v->doc, 7);
    editar_campo(g->v, c, c->campos);
}

static void campo_siguiente(guion *g) {
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(dialogo(g->v)));
    char *primero = g_strdup(foco ? nombre_leido(foco) : NULL);
    responder(g, 2); /* «Campo siguiente» */
    GtkWidget *otro = dialogo(g->v);
    foco = otro ? gtk_window_get_focus(GTK_WINDOW(otro)) : NULL;
    COMPROBAR(foco && primero && g_strcmp0(nombre_leido(foco), primero), "pasar al campo siguiente sin cerrar");
    g_free(primero);
    COMPROBAR(!hay_cambios(g->v->doc), "pasar de campo sin escribir no cambia el documento");
    responder(g, GTK_RESPONSE_CANCEL);
}

/* ==================== Volver y seguir ==================== */

static void dejar(guion *g) {
    ventana *v = g->v;
    activar(v, "doble");
    kv_vista_giro(v->doc->vista, 90);
    kv_vista_zoom(v->doc->vista, 1.7f, 0, 0);
    ir_a(v, 3);
    g->zoom = kv_vista_zoom_actual(v->doc->vista);
    g->desde = kv_vista_pagina(v->doc->vista);
    tecla(v->marco, GDK_KEY_Home, GDK_MOD1_MASK);
}

static void ver_tarjeta(guion *g) {
    ventana *v = g->v;
    char *esperado = g_strdup_printf("Página %d de 8", g->desde+1);
    COMPROBAR(!v->doc && !tarjeta(v, 1) && dice(tarjeta(v, 0), "Cuaderno uno.pdf") && dice(tarjeta(v, 0), esperado) &&
              (dice(tarjeta(v, 0), "Ahora mismo") || dice(tarjeta(v, 0), "hace 1 minuto")),
              "la tarjeta dice por dónde se iba: «%s»", nombre_leido(tarjeta(v, 0)));
    g_free(esperado);
    COMPROBAR(!gtk_widget_get_mapped(v->vacio) && !gtk_widget_get_mapped(v->flotante) && !gtk_widget_get_mapped(v->etiqueta),
              "en el inicio no queda nada del documento");
    g_signal_emit_by_name(v->recientes, "child-activated", tarjeta(v, 0));
}

static void ver_retomado(guion *g) {
    documento *d = g->v->doc;
    COMPROBAR(kv_vista_pagina(d->vista) == g->desde && fabsf(kv_vista_zoom_actual(d->vista)-g->zoom) < .01f &&
              kv_vista_giro_actual(d->vista) == 90 && d->doble,
              "se sigue en la página %d (%d), zoom %.2f (%.2f), giro %d", kv_vista_pagina(d->vista), g->desde,
              (double)kv_vista_zoom_actual(d->vista), (double)g->zoom, kv_vista_giro_actual(d->vista));
    activar(g->v, "doble");
    kv_vista_giro(d->vista, 0);
    ajustar(g->v, KV_AJUSTE_ANCHO);
}

/* ==================== Guardar ==================== */

static void cambiar(guion *g) {
    anotar(g->v, "Primera");
    COMPROBAR(gtk_widget_get_visible(g->v->guardar) && !strcmp(gtk_button_get_label(GTK_BUTTON(g->v->guardar)), "Guardar"),
              "con cambios aparece «Guardar»");
    activar(g->v, "inicio");
}

static void cancelar_salida(guion *g) {
    responder(g, GTK_RESPONSE_CANCEL);
    COMPROBAR(g->v->doc && hay_cambios(g->v->doc), "cancelar no pierde nada");
    tecla(g->v->marco, GDK_KEY_s, GDK_CONTROL_MASK);
}

static void ver_guardado(guion *g) {
    ventana *v = g->v;
    COMPROBAR(!hay_cambios(v->doc) && !gtk_widget_get_visible(v->guardar) && !dialogo(v), "guardado en su sitio");
    COMPROBAR(tiene_nota(g->uno, kv_vista_pagina(v->doc->vista), "Primera") || tiene_nota(g->uno, 0, "Primera"),
              "la nota está en el fichero");
    /* Otro programa lo cambia mientras tanto. */
    FILE *f = fopen(g->uno, "ab");
    COMPROBAR(f && fputs("\n% ajeno\n", f) >= 0 && !fclose(f), "preparar el cambio ajeno");
    g->antes = contenido(g->uno);
    anotar(v, "Segunda");
    guardar_cambios(v, IR_AL_INICIO);
}

static void ver_rechazo(guion *g) {
    ventana *v = g->v;
    char *s = NULL;
    g_object_get(dialogo(v), "text", &s, NULL);
    COMPROBAR(!g_strcmp0(s, "No se ha guardado"), "se cuenta que no se ha guardado: «%s»", s ? s : "");
    g_free(s);
    COMPROBAR(gtk_dialog_get_widget_for_response(GTK_DIALOG(dialogo(v)), GTK_RESPONSE_ACCEPT), "y se ofrece la copia");
    responder(g, GTK_RESPONSE_CANCEL);
    GBytes *ahora = contenido(g->uno);
    COMPROBAR(ahora && g->antes && g_bytes_equal(ahora, g->antes), "el fichero ajeno no se toca");
    if (ahora) g_bytes_unref(ahora);
    COMPROBAR(v->doc && hay_cambios(v->doc), "los cambios siguen en la ventana");
    activar(v, "inicio");
}

static void descartar(guion *g) { responder(g, GTK_RESPONSE_REJECT); }

/* ==================== Recientes que ya no están ==================== */

static void quitar_fichero(guion *g) {
    COMPROBAR(!g->v->doc, "descartar vuelve al inicio");
    g_remove(g->uno);
    cargar_recientes(g->v);
}

static void abrir_ausente(guion *g) { g_signal_emit_by_name(g->v->recientes, "child-activated", tarjeta(g->v, 0)); }

static void ver_error(guion *g) {
    ventana *v = g->v;
    COMPROBAR(strstr(gtk_label_get_text(GTK_LABEL(v->motivo)), "ya no existe") && gtk_widget_get_visible(v->salir),
              "el error dice qué pasa y deja volver");
    abrir(v, g->malo, NULL);
}

static bool otro_error(guion *g) {
    return con_error(g) && strstr(gtk_label_get_text(GTK_LABEL(g->v->motivo)), "No es un PDF");
}

static void salir_del_error(guion *g) { gtk_button_clicked(GTK_BUTTON(g->v->salir)); }

static void quitar_tarjeta(guion *g) {
    COMPROBAR(!tarjeta(g->v, 1), "lo que no se ha podido abrir no entra en recientes");
    cargar_recientes(g->v); /* la lista que ya se está leyendo no la trae de vuelta */
    gtk_widget_grab_focus(tarjeta(g->v, 0));
    tecla(tarjeta(g->v, 0), GDK_KEY_Delete, 0);
}

static void ver_quitada(guion *g) {
    char *s = ruta_portada(g->uno);
    COMPROBAR(!g_file_test(s, G_FILE_TEST_EXISTS), "la portada se borra con su tarjeta");
    g_free(s);
    reciente *r = buscar_reciente(g->uno, 0);
    COMPROBAR(r && !r->visible, "se conserva por dónde se iba");
    soltar_reciente(r);
    abrir(g->v, g->clave, NULL);
}

/* ==================== Con contraseña y con etiquetas ==================== */

static void dar_clave(guion *g) {
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(dialogo(g->v)));
    COMPROBAR(GTK_IS_ENTRY(foco) && !gtk_entry_get_visibility(GTK_ENTRY(foco)), "la contraseña no se ve al escribirla");
    if (GTK_IS_ENTRY(foco)) gtk_entry_set_text(GTK_ENTRY(foco), "clavé");
    responder(g, GTK_RESPONSE_OK);
}

static void ver_protegido(guion *g) {
    char *s = ruta_portada(g->clave);
    COMPROBAR(g->v->doc->protegido && !g_file_test(s, G_FILE_TEST_EXISTS), "de un documento protegido no se guarda la portada");
    g_free(s);
    abrir(g->v, g->romano, NULL);
}

static void ver_etiquetas(guion *g) {
    ventana *v = g->v;
    char *n = nombre_pagina(v->doc, 1);
    COMPROBAR(!strcmp(n, "ii") && pagina_pedida(v->doc, " III ") == 2 && pagina_pedida(v->doc, "1") == 3 &&
              pagina_pedida(v->doc, "nada") == -1, "las páginas se llaman como en el documento (%s)", n);
    g_free(n);
    COMPROBAR(!geteuid() || (!v->doc->escribible && !strcmp(gtk_button_get_label(GTK_BUTTON(v->guardar)), "Guardar una copia")),
              "de uno de solo lectura se guarda una copia");
    quitar_reciente(g->romano);
    apuntar_lectura(v, false);
    reciente *r = buscar_reciente(g->romano, 0);
    COMPROBAR(r && !r->visible, "lo quitado de recientes no vuelve solo, aunque siga abierto");
    soltar_reciente(r);
    abrir(v, g->dos, NULL);
}

/* ==================== La copia y el original ==================== */

static bool el_segundo(guion *g) { return leyendo(g) && !strcmp(g->v->doc->ruta, g->dos); }

static void copiar_primero(guion *g) {
    ir_a(g->v, 3);
    marcar_pagina(g->v);
    anotar(g->v, "Tercera");
    guardar_en(g->v, g->copia, SEGUIR);
}

static void guardar_despues(guion *g) {
    ventana *v = g->v;
    COMPROBAR(v->doc->ultima_copia && !hay_cambios(v->doc) && tiene_nota(g->copia, 0, "Tercera"), "la copia lleva los cambios");
    activar(v, "deshacer");
    COMPROBAR(!hay_cambios(v->doc) && !gtk_widget_get_visible(v->guardar), "deshacer deja lo mismo que hay en el original");
    activar(v, "rehacer");
    COMPROBAR(gtk_widget_get_visible(v->guardar) && !tiene_nota(g->dos, 0, "Tercera"), "y el original sigue sin ellos");
    tecla(v->marco, GDK_KEY_s, GDK_CONTROL_MASK);
}

static void salir_guardando(guion *g) {
    ventana *v = g->v;
    COMPROBAR(tiene_nota(g->dos, 0, "Tercera") && !gtk_widget_get_visible(v->guardar), "después de la copia se guarda el original");
    anotar(v, "Cuarta");
    activar(v, "guardar");
    activar(v, "deshacer");
    activar(v, "inicio");
    COMPROBAR(v->doc && v->doc->guardando && !dialogo(v), "no se sale a mitad de guardar");
}

static void salir_guardado(guion *g) {
    COMPROBAR(!g->v->doc->guardando && tiene_nota(g->dos, 0, "Cuarta"), "se pregunta cuando ha acabado");
    responder(g, GTK_RESPONSE_REJECT);
}

static bool dos_tarjetas(guion *g) { return una_tarjeta(g) && tarjeta(g->v, 1); }

static void mover(guion *g) {
    ventana *v = g->v;
    COMPROBAR(!v->doc && dice(tarjeta(v, 0), "dos.pdf") && dice(tarjeta(v, 1), "con clave.pdf"), "las dos tarjetas");
    gtk_widget_grab_focus(tarjeta(v, 1));
    cargar_recientes(v);
    COMPROBAR(!g_rename(g->dos, g->movido), "mover el fichero");
}

static bool ya_releida(guion *g) { return dos_tarjetas(g) && dice(tarjeta(g->v, 0), "ya no está en su sitio"); }

static void abrir_movido(guion *g) {
    ventana *v = g->v;
    COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == tarjeta(v, 1), "releer la lista no mueve el foco a otro documento");
    abrir(v, g->movido, NULL);
}

static void ver_movido(guion *g) {
    documento *d = g->v->doc;
    COMPROBAR(kv_vista_pagina(d->vista) == 3 && pagina_marcada(d, 3), "la página y los marcadores van con el fichero");
    abrir(g->v, g->firmado, NULL);
}

/* ==================== Firmado ==================== */

static bool el_firmado(guion *g) { return asentada(g) && !strcmp(g->v->doc->ruta, g->firmado); }

static void cambiar_firmado(guion *g) {
    COMPROBAR(g->v->doc->escribible, "se puede escribir en el firmado");
    anotar(g->v, "Después de firmar");
    g_clear_pointer(&g->antes, g_bytes_unref);
    g->antes = contenido(g->firmado);
    activar(g->v, "guardar");
}

static void aceptar_firmado(guion *g) {
    GBytes *ahora = contenido(g->firmado);
    COMPROBAR(ahora && g_bytes_equal(ahora, g->antes) && hay_cambios(g->v->doc), "antes de tocar un documento firmado se pregunta");
    if (ahora) g_bytes_unref(ahora);
    responder(g, GTK_RESPONSE_APPLY);
}

static void ver_firmado(guion *g) {
    COMPROBAR(!hay_cambios(g->v->doc) && tiene_nota(g->firmado, 0, "Después de firmar"), "y si se acepta, se guarda en él");
    gsize n, m;
    GBytes *ahora = contenido(g->firmado);
    const char *a = g_bytes_get_data(g->antes, &n), *b = ahora ? g_bytes_get_data(ahora, &m) : NULL;
    COMPROBAR(b && m > n && !memcmp(a, b, n), "lo firmado sigue byte a byte al principio");
    if (ahora) g_bytes_unref(ahora);
    quitar_reciente(g->firmado);
}

/* ==================== Guion ==================== */

/* Cada paso espera a que se cumpla lo primero y entonces hace lo segundo. */
static const struct { const char *nombre; bool (*cuando)(guion *); void (*hacer)(guion *); } pasos[] = {
    {"inicio vacío", vacia, ver_vacia}, {"abrir", leyendo, ver_documento_abierto}, {"menú", leyendo, abrir_menu},
    {"estrechar", con_menu, estrechar},
    {"estrecha", estrecha, ver_estrecha}, {"saltar", ancha, saltar},
    {"pedir ajustes", leyendo, pedir_ajustes}, {"ajustes", hoja_dentro, recorrer_ajustes},
    {"cerrar ajustes", hoja_fuera, ir_al_texto}, {"selección", con_texto, elegir_texto}, {"formulario", con_campos, rellenar},
    {"campo siguiente", con_dialogo, campo_siguiente}, {"dejar", con_portada, dejar}, {"tarjeta", una_tarjeta, ver_tarjeta},
    {"retomar", leyendo, ver_retomado}, {"cambiar", leyendo, cambiar}, {"cancelar", con_dialogo, cancelar_salida},
    {"guardar", leyendo, ver_guardado}, {"cambio ajeno", con_dialogo, ver_rechazo}, {"descartar", con_dialogo, descartar},
    {"quitar el fichero", una_tarjeta, quitar_fichero}, {"ausente", ausente, abrir_ausente}, {"error", con_error, ver_error},
    {"no es un PDF", otro_error, salir_del_error}, {"volver del error", ausente, quitar_tarjeta},
    {"sin recientes", vacia, ver_quitada}, {"contraseña", con_dialogo, dar_clave}, {"protegido", asentada, ver_protegido},
    {"etiquetas", con_etiquetas, ver_etiquetas}, {"copia", el_segundo, copiar_primero}, {"original", leyendo, guardar_despues},
    {"salir guardando", leyendo, salir_guardando}, {"salir", con_dialogo, salir_guardado}, {"mover", dos_tarjetas, mover},
    {"releer", ya_releida, abrir_movido}, {"movido", asentada, ver_movido}, {"firmado", el_firmado, cambiar_firmado},
    {"aceptar", con_dialogo, aceptar_firmado}, {"guardar firmado", leyendo, ver_firmado}, {"fin", leyendo, empezar}
};

static gboolean avanzar(gpointer datos) {
    guion *g = datos;
    if (!fallos && !pasos[g->paso].cuando(g)) {
        if (g_get_monotonic_time() < g->plazo) return G_SOURCE_CONTINUE;
        ventana *v = g->v;
        COMPROBAR(false, "se ha agotado el tiempo en «%s» (documento %d, sin pintar %d, abriendo %d, pantalla %s)",
                  pasos[g->paso].nombre, v->doc != NULL, v->primera_pintura, gtk_widget_get_visible(v->espera),
                  gtk_stack_get_visible_child_name(GTK_STACK(v->pila)));
    }
    if (!fallos) {
        if (g_getenv("KV_TRAZA_GTK")) g_printerr("%s\n", pasos[g->paso].nombre);
        pasos[g->paso].hacer(g);
        g->plazo = g_get_monotonic_time()+20*SALTO*G_USEC_PER_SEC;
        if (!fallos && ++g->paso < (int)G_N_ELEMENTS(pasos)) return G_SOURCE_CONTINUE;
        if (fallos) fprintf(stderr, "Paso «%s».\n", pasos[g->paso].nombre);
    }
    gtk_widget_destroy(g->v->marco);
    return G_SOURCE_REMOVE;
}

static void comenzar(GtkApplication *app, guion *g) {
    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, "gtk-cursor-blink", FALSE, NULL);
    g->v = crear_ventana(app, NULL);
    g->plazo = g_get_monotonic_time()+20*G_USEC_PER_SEC;
    g_timeout_add(15, avanzar, g);
}

static char *preparar_romano(const char *ruta) {
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R /PageLabels << /Nums [0 << /S /r >> 3 << /S /D >>] >> >>",
        "<< /Type /Pages /Count 4 /Kids [3 0 R 4 0 R 5 0 R 6 0 R] /MediaBox [0 0 300 400] >>",
        "<< /Type /Page /Parent 2 0 R >>", "<< /Type /Page /Parent 2 0 R >>",
        "<< /Type /Page /Parent 2 0 R >>", "<< /Type /Page /Parent 2 0 R >>"
    };
    size_t n;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &n);
    COMPROBAR(g_file_set_contents(ruta, (char *)pdf, (gssize)n, NULL) && !g_chmod(ruta, 0444), "preparar las etiquetas");
    free(pdf);
    return g_strdup(ruta);
}

/* Una lista que no se entiende no se machaca: se aparta. */
static void lista_danada(const char *carpeta) {
    char *dentro = g_build_filename(carpeta, "kriptaview", NULL), *ini = g_build_filename(dentro, "recientes.ini", NULL);
    COMPROBAR(g_file_set_contents(ini, "esto [no es\nuna lista", -1, NULL), "estropear la lista");
    GPtrArray *a = recientes_visibles();
    COMPROBAR(!a->len && !g_file_test(ini, G_FILE_TEST_EXISTS), "se empieza otra");
    g_ptr_array_unref(a);
    olvidar_recientes();
    GDir *d = g_dir_open(dentro, 0, NULL);
    int apartadas = 0;
    for (const char *s; d && (s = g_dir_read_name(d));) apartadas += g_str_has_prefix(s, "recientes.ini.");
    if (d) g_dir_close(d);
    COMPROBAR(apartadas == 1, "la dañada se conserva (%d)", apartadas);
    g_free(ini);
    g_free(dentro);
}

int main(int argc, char **argv) {
    (void)argc;
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    guion g = {0};
    g.carpeta = g_dir_make_tmp("kriptaview-XXXXXX", NULL);
    if (!g.carpeta) return 1;
    g_setenv("XDG_DATA_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CONFIG_HOME", g.carpeta, TRUE);
    g_setenv("XDG_CACHE_HOME", g.carpeta, TRUE);
    g.uno = g_build_filename(g.carpeta, "Cuaderno uno.pdf", NULL);
    g.clave = g_build_filename(g.carpeta, "con clave.pdf", NULL);
    g.malo = g_build_filename(g.carpeta, "no es.pdf", NULL);
    char *romano = g_build_filename(g.carpeta, "romano.pdf", NULL);
    g.romano = preparar_romano(romano);
    g_free(romano);
    char *otra = g_build_filename(g.carpeta, "otra", NULL);
    g.dos = g_build_filename(g.carpeta, "dos.pdf", NULL);
    g.copia = g_build_filename(g.carpeta, "dos - copia.pdf", NULL);
    g.movido = g_build_filename(otra, "dos.pdf", NULL);
    g.firmado = g_build_filename(g.carpeta, "firmado.pdf", NULL);
    COMPROBAR(!g_mkdir(otra, 0700) && copiar(KV_CUADERNO, g.dos) && copiar(KV_PDF_DOS_FIRMAS, g.firmado), "preparar los otros dos");
    g_free(otra);
    COMPROBAR(copiar(KV_CUADERNO, g.uno) && copiar(KV_PDF_PROTEGIDO, g.clave) &&
              g_file_set_contents(g.malo, "esto no es un PDF", -1, NULL), "preparar los documentos");
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    /* Lo escrito se vuelve a leer desde cero, como al abrir la aplicación otro día. */
    olvidar_recientes();
    GPtrArray *a = recientes_visibles();
    const reciente *ultimo = a->len ? g_ptr_array_index(a, 0) : NULL;
    COMPROBAR(fallos || (a->len == 2 && !strcmp(ultimo->ruta, g.movido) && ultimo->paginas == 8),
              "la lista queda en el disco (%u)", a->len);
    g_ptr_array_unref(a);
    olvidar_recientes();
    if (!fallos) lista_danada(g.carpeta);
    vaciar(g.carpeta);
    if (g.antes) g_bytes_unref(g.antes);
    g_free(g.carpeta); g_free(g.uno); g_free(g.clave); g_free(g.malo); g_free(g.romano);
    g_free(g.dos); g_free(g.copia); g_free(g.movido); g_free(g.firmado);
    if (!fallos) puts("Interfaz: inicio, recientes, ajustes, selección, guardar y volver correctos.");
    return r || fallos ? 1 : 0;
}
