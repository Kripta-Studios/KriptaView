/* SPDX-License-Identifier: AGPL-3.0-only */
/* El hilo de GTK nunca espera al motor, tampoco al sustituir un documento. */
#include "lector.h"
#include <string.h>

struct avisador {
    gint refs, pendiente;
    ventana *v;  /* solo lo consulta y lo desconecta el hilo de GTK */
};

typedef struct encargo {
    ventana *v;
    documento *d;
    gpointer datos;
    trabajo_fn ejecutar;
    fin_fn fin;
    GDestroyNotify limpiar;
    GApplication *retenida;
    guint espera;
} encargo;

void dejar_ventana(ventana *v) {
    if (v && --v->refs == 0) g_free(v);
}

static void en_fondo(GTask *t, gpointer origen, gpointer datos, GCancellable *cancelar) {
    (void)origen; (void)cancelar;
    encargo *e = datos;
    e->ejecutar(e->d, e->datos);
    g_task_return_boolean(t, TRUE);
}

static void en_interfaz(GObject *origen, GAsyncResult *r, gpointer datos) {
    (void)origen; (void)r;
    encargo *e = datos;
    ventana *v = e->v;
    if (e->espera) g_source_remove(e->espera);
    if (e->fin && v && v->marco && (!e->d || e->d == v->doc)) e->fin(v, e->d, e->datos);
    if (e->limpiar) e->limpiar(e->datos);
    dejar_documento(e->d);
    dejar_ventana(v);
    if (e->retenida) g_application_release(e->retenida);
    g_free(e);
}

static GTask *preparar(encargo datos) {
    encargo *e = g_new(encargo, 1);
    *e = datos;
    if (e->v) e->v->refs++;
    if (e->d) e->d->refs++;
    e->retenida = g_application_get_default();
    g_application_hold(e->retenida);
    GTask *t = g_task_new(NULL, NULL, en_interfaz, e);
    g_task_set_task_data(t, e, NULL);
    return t;
}

void tarea(ventana *v, documento *d, gpointer datos, trabajo_fn ejecutar, fin_fn fin, GDestroyNotify limpiar) {
    GTask *t = preparar((encargo){.v=v, .d=d, .datos=datos, .ejecutar=ejecutar, .fin=fin, .limpiar=limpiar});
    g_task_run_in_thread(t, en_fondo);
    g_object_unref(t);
}

/* Una llamada de dibujo no se puede interrumpir. Si sigue en marcha al
 * salir, dejar que termine mientras haya usuarios de la aplicación, sin
 * retener el proceso después de la última ventana y la última escritura.
 * Tanto el plazo como la devolución del encargo se atienden en GTK. */
static gboolean permitir_salida(gpointer datos) {
    encargo *e = datos;
    e->espera = 0;
    g_application_release(e->retenida);
    e->retenida = NULL;
    return G_SOURCE_REMOVE;
}

static GTask *preparar_dibujo(encargo datos) {
    GTask *t = preparar(datos);
    encargo *e = g_task_get_task_data(t);
    e->espera = g_timeout_add(200, permitir_salida, e);
    return t;
}

void tarea_previa(ventana *v, documento *d, gpointer datos, trabajo_fn ejecutar, fin_fn fin, GDestroyNotify limpiar) {
    GTask *t = preparar_dibujo((encargo){.v=v, .d=d, .datos=datos, .ejecutar=ejecutar, .fin=fin, .limpiar=limpiar});
    g_task_set_priority(t, G_PRIORITY_LOW);
    g_task_run_in_thread(t, en_fondo);
    g_object_unref(t);
}

static gpointer esperar_dibujo(gpointer datos) {
    GTask *t = datos;
    en_fondo(t, NULL, g_task_get_task_data(t), NULL);
    g_object_unref(t);
    return NULL;
}

void retirar_teselas(documento *d, gpointer datos, trabajo_fn ejecutar) {
    GTask *t = preparar_dibujo((encargo){.d=d, .datos=datos, .ejecutar=ejecutar});
    /* Las esperas largas no deben ocupar los hilos que abren otros PDF. */
    GThread *h = g_thread_try_new("kv-retirar", esperar_dibujo, t, NULL);
    if (h) g_thread_unref(h);
    else {
        g_task_run_in_thread(t, en_fondo);
        g_object_unref(t);
    }
}

static void dejar_aviso(gpointer datos) {
    avisador *a = datos;
    if (g_atomic_int_dec_and_test(&a->refs)) g_free(a);
}

static gboolean repintar(gpointer datos) {
    avisador *a = datos;
    g_atomic_int_set(&a->pendiente, 0);
    if (a->v) {
        actualizar_busqueda(a->v);
        gtk_widget_queue_draw(a->v->hoja);
        if (gtk_widget_get_mapped(a->v->miniaturas)) gtk_widget_queue_draw(a->v->miniaturas);
    }
    return G_SOURCE_REMOVE;
}

/* Puede llegar en medio de un cierre. Se retiene solo el buzón y se agrupan
 * todas las entregas que vayan a entrar en el mismo fotograma. */
void avisar_interfaz(void *ctx) {
    avisador *a = ctx;
    if (g_atomic_int_compare_and_exchange(&a->pendiente, 0, 1)) {
        g_atomic_int_inc(&a->refs);
        g_idle_add_full(G_PRIORITY_HIGH_IDLE, repintar, a, dejar_aviso);
    }
}

static void destruir(documento *ignorado, gpointer datos) {
    (void)ignorado;
    documento *d = datos;
    kv_teselas_liberar(d->teselas);
    if (d->fondo) kv_doc_cerrar(d->fondo);
    soltar_capas(d);
    soltar_capas_pdf(d);
    soltar_edicion(d);
    if (d->marcas) g_array_unref(d->marcas);
    if (d->indice) kv_indice_liberar(d->indice, d->n_indice);
    if (d->vista) kv_vista_liberar(d->vista);
    if (d->pdf) kv_doc_cerrar(d->pdf);
    dejar_aviso(d->avisos);
    g_free(d->ultima_copia);
    g_free(d->ruta);
    g_free(d);
}

void dejar_documento(documento *d) {
    if (d && --d->refs == 0) retirar_teselas(NULL, d, destruir);
}

void desconectar(ventana *v) {
    if (v->ajustar_barras) g_source_remove(v->ajustar_barras);
    v->ajustar_barras = 0;
    cerrar_lectura(v);
    if (v->organizador) gtk_widget_destroy(v->organizador);
    if (v->firmas) gtk_widget_destroy(v->firmas);
    detener_gestos(v);
    cerrar_busqueda(v);
    cerrar_interaccion(v);
    cerrar_anotador(v);
    limpiar_panel(v);
    if (!v->doc) return;
    /* Las disposiciones de Pango se crearon en el hilo de GTK. */
    for (guint i = 0; i < G_N_ELEMENTS(v->doc->capas); i++)
        if (v->doc->capas[i]) soltar_rotulos(v->doc->capas[i]);
    desconectar_marcas(v);
    descartar_relevo(v->doc);
    v->doc->avisos->v = NULL;
    dejar_documento(v->doc);
    v->doc = NULL;
}

typedef struct apertura {
    guint id;
    int pagina;
    documento *nuevo, *aparte;
    char *clave;
    bool con_clave;
    kv_err error;
    gint64 inicio;
} apertura;

void olvidar_clave(char *clave) {
    if (!clave) return;
    size_t n = strlen(clave);
    volatile char *s = clave;
    while (n) s[--n] = 0;
    g_free(clave);
}

static void liberar_apertura(gpointer datos) {
    apertura *a = datos;
    dejar_documento(a->nuevo);
    dejar_documento(a->aparte);
    olvidar_clave(a->clave);
    g_free(a);
}

static void cargar(documento *origen, gpointer datos) {
    apertura *a = datos;
    documento *d = a->nuevo;
    if (a->aparte) origen = a->aparte;
    a->con_clave = a->clave != NULL;
    if (d->version_firmada) d->pdf = abrir_firmado(origen, d->version_firmada, &a->error);
    else if (a->clave) d->pdf = kv_doc_abrir_clave(d->ruta, -1, a->clave, &a->error);
    else if (origen) d->pdf = kv_doc_abrir_como(origen->pdf, d->ruta, -1, &a->error);
    else d->pdf = kv_doc_abrir(d->ruta, &a->error);
    g_clear_pointer(&a->clave, olvidar_clave);
    if (!d->pdf) return;
    d->paginas = kv_doc_paginas(d->pdf);
    d->vista = kv_vista_nueva(d->pdf);
    if (!d->vista) { a->error = KV_E_MEMORIA; return; }
    kv_plataforma p = plataforma_cairo(d->avisos);
    d->teselas = kv_teselas_nuevas(d->pdf, &p, 96 * MIB);
    if (!d->teselas) a->error = KV_E_MEMORIA;
    d->guardable = kv_doc_guardable(d->pdf);
    leer_marcas(d);
}

typedef struct solicitud_clave {
    ventana *v;
    documento *d;
    GtkWidget *entrada;
    aceptar_clave_fn aceptar;
    gpointer datos;
    GDestroyNotify limpiar;
} solicitud_clave;

static void liberar_solicitud(gpointer datos) {
    solicitud_clave *s = datos;
    s->limpiar(s->datos);
    dejar_documento(s->d);
    dejar_ventana(s->v);
    g_free(s);
}

static void contestar_clave(GtkDialog *dlg, int respuesta, solicitud_clave *s) {
    GtkEntry *campo = GTK_ENTRY(s->entrada);
    if (respuesta == GTK_RESPONSE_OK && s->v->marco && s->v->doc == s->d)
        s->aceptar(s->v, gtk_entry_get_text(campo), s->datos);
    gtk_entry_set_text(campo, "");
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

void pedir_clave(ventana *v, const char *ruta, bool adjunto, bool reintento, aceptar_clave_fn aceptar,
                 gpointer datos, GDestroyNotify limpiar) {
    GtkWidget *dlg = gtk_dialog_new_with_buttons(adjunto ? "Adjunto protegido" : "Documento protegido",
        GTK_WINDOW(v->marco), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "_Cancelar", GTK_RESPONSE_CANCEL, adjunto ? "_Guardar" : "_Abrir", GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *caja = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(caja), 18);
    gtk_box_set_spacing(GTK_BOX(caja), 10);
    char *nombre = g_filename_display_basename(ruta);
    char *texto = g_strdup_printf(reintento ? "Contraseña incorrecta o cifrado no compatible.\n%s" :
                                  adjunto ? "Para guardar «%s», introduce la contraseña del PDF." :
                                            "Introduce la contraseña de «%s».", nombre);
    GtkWidget *etiqueta = gtk_label_new(texto);
    gtk_label_set_line_wrap(GTK_LABEL(etiqueta), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(etiqueta), 44);
    gtk_container_add(GTK_CONTAINER(caja), etiqueta);
    GtkWidget *entrada = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(entrada), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(entrada), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_activates_default(GTK_ENTRY(entrada), TRUE);
    nombre_accesible(entrada, "Contraseña del documento");
    gtk_container_add(GTK_CONTAINER(caja), entrada);
    solicitud_clave *s = g_new(solicitud_clave, 1);
    *s = (solicitud_clave){v, v->doc, entrada, aceptar, datos, limpiar};
    v->refs++;
    if (s->d) s->d->refs++;
    g_object_set_data_full(G_OBJECT(dlg), "solicitud", s, liberar_solicitud);
    g_signal_connect(dlg, "response", G_CALLBACK(contestar_clave), s);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(entrada);
    g_free(texto);
    g_free(nombre);
}

static void abrir_con_clave(ventana *v, const char *clave, gpointer ruta) {
    abrir(v, ruta, clave);
}

static void recordar(const char *ruta) {
    char *uri = g_filename_to_uri(ruta, NULL, NULL);
    if (!uri) return;
    char *grupos[] = { "KriptaView", NULL };
    GtkRecentData meta = { .mime_type = "application/pdf", .app_name = "KriptaView",
        .app_exec = "kriptaview %u", .groups = grupos };
    gtk_recent_manager_add_full(gtk_recent_manager_get_default(), uri, &meta);
    g_free(uri);
}

char *nombre_del_pdf(const documento *d) {
    char *base = g_filename_display_basename(d->ruta);
    if (!d->version_firmada) return base;
    char *s = g_strdup_printf("%s · Versión firmada", base);
    g_free(base);
    return s;
}

static bool conservar_lectura(documento *antes, documento *nuevo) {
    if (!antes || antes->version_firmada != nuevo->version_firmada) return false;
    if (g_str_equal(antes->ruta, nuevo->ruta)) {
        /* Las marcas pudieron cambiar mientras se abría la nueva versión.
         * Una copia con otro nombre conserva sus propias marcas. */
        g_array_unref(nuevo->marcas);
        nuevo->marcas = g_array_ref(antes->marcas);
    }
    if (!kv_vista_cambiar_doc(antes->vista, nuevo->pdf)) return false;
    kv_vista_liberar(nuevo->vista);
    nuevo->vista = g_steal_pointer(&antes->vista);
    nuevo->modo = antes->modo;
    nuevo->columnas = antes->columnas;
    nuevo->portada = antes->portada;
    nuevo->tema = antes->tema;
    return true;
}

static void listo(ventana *v, documento *origen, gpointer datos) {
    apertura *a = datos;
    if (a->id != v->abrir_id) return;
    gtk_spinner_stop(GTK_SPINNER(v->espera));
    gtk_widget_hide(v->espera);
    if (a->nuevo->version_firmada && a->error != KV_OK) {
        cargar_recientes(v);
        aviso(v, "No se pudo abrir la versión firmada. El documento original sigue intacto.");
        return;
    }
    if (a->error == KV_E_CONTRASENA) {
        pedir_clave(v, a->nuevo->ruta, false, a->con_clave, abrir_con_clave, g_strdup(a->nuevo->ruta), g_free);
        return;
    }
    if (a->error != KV_OK || !a->nuevo->teselas) {
        const char *razon = a->error == KV_E_MEMORIA ? "No hay suficiente memoria para abrir este documento." :
                            a->error == KV_E_FICHERO ? "No se puede leer el archivo. Comprueba la ruta y sus permisos." :
                            "No se pudo abrir el documento. Comprueba que sea un PDF válido.";
        if (!v->doc) cargar_recientes(v);
        aviso(v, razon);
        return;
    }
    if (preparando_anotacion(v)) return;
    if (v->presentacion) presentar(v, false);
    if (hay_cambios(v->doc)) {
        aviso(v, "Guarda los cambios antes de sustituir el documento.");
        return;
    }
    /* Quitar el foco de la entrada de página antes de traspasar la vista.
     * El evento de salida necesita consultar la página del documento viejo. */
    if (v->doc) gtk_widget_grab_focus(v->hoja);
    bool recarga = conservar_lectura(origen, a->nuevo);
    desconectar(v);
    documento *d = v->doc = a->nuevo;
    a->nuevo = NULL;
    d->avisos->v = v;
    if (!recarga) d->tema = papel_inicial(v);
    v->primera_pintura = true;
    v->t_apertura = a->inicio;
    v->pagina_anterior = -1;
    v->zoom_doble = 0;
    if (!recarga && !v->completa && v->barra_oculta) {
        v->barra_oculta = false;
        gtk_widget_show(v->barra);
    }
    gtk_widget_hide(v->aviso);
    char *nombre = nombre_del_pdf(d);
    char *titulo = g_strdup_printf("%s — KriptaView", nombre);
    gtk_window_set_title(GTK_WINDOW(v->marco), titulo);
    gtk_widget_set_tooltip_text(v->herramientas, nombre);
    g_free(titulo);
    g_free(nombre);
    gtk_stack_set_visible_child_name(GTK_STACK(v->pila), "documento");
    gtk_widget_show(v->herramientas);
    gtk_widget_show(v->alternar_panel);
    gtk_widget_show(v->lupa);
    gtk_widget_set_visible(v->notas.alternar, d->guardable == KV_OK);
    estado_anotador(v);
    gtk_widget_hide(v->guardar);
    gtk_widget_hide(v->boton_firmas);
    conectar_marcas(v);
    actualizar_indice(v);
    gtk_widget_set_sensitive(v->menu, TRUE);
    kv_vista_ventana(d->vista, v->ancho, v->alto, v->densidad);
    if (!recarga) kv_vista_ajustar(d->vista, KV_AJUSTE_AUTO);
    if (d->version_firmada && a->pagina >= 0 && a->pagina < d->paginas)
        kv_vista_ir_pagina(d->vista, a->pagina);
    actualizar(v);
    gtk_widget_grab_focus(v->hoja);
    if (d->version_firmada) aviso(v, "Estás viendo la versión firmada, anterior a los cambios del archivo.");
    else recordar(d->ruta);
}

static void iniciar_apertura(ventana *v, const char *ruta, const char *clave, documento *aparte,
                             int64_t version, int pagina) {
    apertura *a = g_new0(apertura, 1);
    a->inicio = g_get_monotonic_time();
    a->pagina = pagina;
    a->id = ++v->abrir_id;
    a->clave = g_strdup(clave);
    a->aparte = aparte;
    if (aparte) aparte->refs++;
    a->nuevo = g_new0(documento, 1);
    a->nuevo->refs = 1;
    a->nuevo->columnas = 1;
    a->nuevo->portada = true;
    a->nuevo->ruta = g_canonicalize_filename(ruta, NULL);
    a->nuevo->version_firmada = version;
    a->nuevo->avisos = g_new0(avisador, 1);
    a->nuevo->avisos->refs = 1;
    gtk_widget_show(v->espera);
    gtk_spinner_start(GTK_SPINNER(v->espera));
    /* Solo una recarga o la última copia de este documento comparten
     * la sesión de lectura. tarea() mantiene el original abierto. */
    documento *origen = v->doc;
    if (origen && !g_str_equal(origen->ruta, a->nuevo->ruta) &&
        g_strcmp0(origen->ultima_copia, a->nuevo->ruta)) origen = NULL;
    tarea(v, origen, a, cargar, listo, liberar_apertura);
}

void abrir(ventana *v, const char *ruta, const char *clave) {
    if (preparando_anotacion(v)) return;
    if (!ruta || !*ruta) { aviso(v, "Selecciona un archivo PDF local."); return; }
    if (hay_cambios(v->doc)) {
        char *destino = g_canonicalize_filename(ruta, NULL);
        bool recarga = g_str_equal(v->doc->ruta, destino);
        g_free(destino);
        if (recarga) {
            aviso(v, "Guarda una copia de los cambios antes de volver a cargar el documento.");
            return;
        }
        /* Una apertura nueva no sustituye un formulario a medio rellenar. */
        crear_ventana(gtk_window_get_application(GTK_WINDOW(v->marco)), ruta);
        return;
    }
    iniciar_apertura(v, ruta, clave, NULL, 0, -1);
}

/* Una copia de páginas tiene otra numeración. Se abre en su propia
 * ventana y nunca se le transfiere la vista del documento de partida. */
void abrir_copia_aparte(ventana *v) {
    documento *d = v->doc;
    if (!d || !d->ultima_copia || !d->copia_aparte) return;
    ventana *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(v->marco)), NULL);
    iniciar_apertura(otra, d->ultima_copia, NULL, d, 0, -1);
}

/* El nombre sigue identificando al original para impedir sobreescribirlo.
 * La ventana histórica usa una copia anónima y sus propios marcadores. */
void ver_version_firmada(ventana *v, int64_t largo, int pagina) {
    documento *d = v->doc;
    if (!d || largo < 1 || (d->version_firmada && largo >= d->version_firmada)) return;
    ventana *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(v->marco)), NULL);
    iniciar_apertura(otra, d->ruta, NULL, d, largo, pagina);
}

static void elegido(GtkDialog *dlg, int respuesta, ventana *v) {
    if (respuesta == GTK_RESPONSE_ACCEPT) {
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        abrir(v, ruta, NULL);
        g_free(ruta);
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

GtkWidget *selector_pdf(GtkWindow *padre, const char *ruta, const char *titulo, const char *accion) {
    GtkWidget *dlg = gtk_file_chooser_dialog_new(titulo, padre,
        GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancelar", GTK_RESPONSE_CANCEL, accion, GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    if (ruta) {
        char *carpeta = g_path_get_dirname(ruta);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), carpeta);
        g_free(carpeta);
    }
    GtkFileFilter *pdf = gtk_file_filter_new();
    gtk_file_filter_set_name(pdf, "Documentos PDF");
    gtk_file_filter_add_mime_type(pdf, "application/pdf");
    gtk_file_filter_add_pattern(pdf, "*.[Pp][Dd][Ff]");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), pdf);
    GtkFileFilter *todos = gtk_file_filter_new();
    gtk_file_filter_set_name(todos, "Todos los archivos");
    gtk_file_filter_add_pattern(todos, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), todos);
    return dlg;
}

void elegir(ventana *v) {
    GtkWidget *dlg = selector_pdf(GTK_WINDOW(v->marco), v->doc ? v->doc->ruta : NULL, "Abrir un PDF", "_Abrir");
    g_signal_connect(dlg, "response", G_CALLBACK(elegido), v);
    gtk_widget_show(dlg);
}

static void reciente(GtkButton *boton, ventana *v) {
    abrir(v, g_object_get_data(G_OBJECT(boton), "ruta"), NULL);
}

static gint mas_reciente(gconstpointer a, gconstpointer b) {
    GtkRecentInfo *const *ia = a, *const *ib = b;
    time_t ta = gtk_recent_info_get_modified(*ia);
    time_t tb = gtk_recent_info_get_modified(*ib);
    return ta < tb ? 1 : ta > tb ? -1 : 0;
}

void cargar_recientes(ventana *v) {
    GList *hijos = gtk_container_get_children(GTK_CONTAINER(v->recientes));
    for (GList *p = hijos; p; p = p->next) gtk_widget_destroy(p->data);
    g_list_free(hijos);
    GList *items = gtk_recent_manager_get_items(gtk_recent_manager_get_default());
    GPtrArray *locales = g_ptr_array_new();
    for (GList *it = items; it; it = it->next) {
        GtkRecentInfo *info = it->data;
        if (gtk_recent_info_is_local(info) && gtk_recent_info_has_application(info, "KriptaView"))
            g_ptr_array_add(locales, info);
    }
    g_ptr_array_sort(locales, mas_reciente);
    int cantidad = 0;
    for (guint i = 0; i < locales->len && cantidad < 5; i++) {
        GtkRecentInfo *info = g_ptr_array_index(locales, i);
        char *ruta = g_filename_from_uri(gtk_recent_info_get_uri(info), NULL, NULL);
        if (!ruta) continue;
        if (!cantidad++) {
            GtkWidget *titulo = gtk_label_new("Recientes");
            gtk_widget_set_halign(titulo, GTK_ALIGN_START);
            gtk_style_context_add_class(gtk_widget_get_style_context(titulo), "kv-seccion");
            gtk_box_pack_start(GTK_BOX(v->recientes), titulo, FALSE, FALSE, 4);
        }
        char *nombre = g_filename_display_basename(ruta);
        GtkWidget *b = gtk_button_new_with_label(nombre);
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        if (hay_icono("text-x-generic-symbolic"))
            gtk_button_set_image(GTK_BUTTON(b), simbolo("text-x-generic-symbolic", GTK_ICON_SIZE_BUTTON));
        gtk_button_set_always_show_image(GTK_BUTTON(b), TRUE);
        gtk_widget_set_tooltip_text(b, gtk_recent_info_get_display_name(info));
        g_object_set_data_full(G_OBJECT(b), "ruta", ruta, g_free);
        g_signal_connect(b, "clicked", G_CALLBACK(reciente), v);
        gtk_box_pack_start(GTK_BOX(v->recientes), b, FALSE, FALSE, 0);
        g_free(nombre);
    }
    g_ptr_array_unref(locales);
    g_list_free_full(items, (GDestroyNotify)gtk_recent_info_unref);
    gtk_widget_show_all(v->recientes);
}
