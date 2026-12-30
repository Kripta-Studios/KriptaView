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
        aviso_cambiado(a->v);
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
    g_strfreev(d->etiquetas);
    soltar_reciente(d->recuerdo);
    g_free(d->ruta_antes);
    g_free(d->ruta);
    g_free(d);
}

void dejar_documento(documento *d) {
    if (d && --d->refs == 0) retirar_teselas(NULL, d, destruir);
}

static void soltar_teselas(documento *ignorado, gpointer teselas) {
    (void)ignorado;
    kv_teselas_liberar(teselas);
}

void desconectar(ventana *v) {
    if (v->ajustar_barras) g_source_remove(v->ajustar_barras);
    v->ajustar_barras = 0;
    if (v->falta_id) g_source_remove(v->falta_id);
    v->falta_id = 0;
    cerrar_lectura(v);
    if (v->organizador) gtk_widget_destroy(v->organizador);
    if (v->firmas) gtk_widget_destroy(v->firmas);
    detener_gestos(v);
    cerrar_busqueda(v);
    cerrar_interaccion(v);
    cerrar_anotador(v);
    apuntar_lectura(v, false);
    if (v->doc && v->marco && !v->doc->con_portada) pedir_portada(v, false);
    quitar_volver(v);
    limpiar_panel(v);
    if (!v->doc) return;
    /* Las disposiciones de Pango se crearon en el hilo de GTK. */
    for (guint i = 0; i < G_N_ELEMENTS(v->doc->capas); i++)
        if (v->doc->capas[i]) soltar_rotulos(v->doc->capas[i]);
    desconectar_marcas(v);
    descartar_relevo(v->doc);
    v->doc->avisos->v = NULL;
    /* La portada y otros encargos retienen el documento. Mientras, que no siga dibujando lo que ya nadie ve. */
    if (v->doc->teselas) retirar_teselas(v->doc, v->doc->teselas, soltar_teselas);
    v->doc->teselas = NULL;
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
    d->protegido = a->clave || (origen && origen->protegido);
    /* Antes de abrir: si alguien cambia el fichero mientras se lee, al guardar se sabrá. */
    d->apuntable = leer_huella(d->ruta, &d->huella) && !d->version_firmada;
    if (d->version_firmada) d->pdf = abrir_firmado(origen, d->version_firmada, &a->error);
    else if (a->clave) d->pdf = kv_doc_abrir_clave(d->ruta, -1, a->clave, &a->error);
    else if (origen) d->pdf = kv_doc_abrir_como(origen->pdf, d->ruta, -1, &a->error);
    else d->pdf = kv_doc_abrir(d->ruta, &a->error);
    g_clear_pointer(&a->clave, olvidar_clave);
    if (!d->pdf) return;
    if (!es_lo_abierto(&d->huella, d->pdf)) d->apuntable = false; /* se podrá guardar una copia */
    d->paginas = kv_doc_paginas(d->pdf);
    d->vista = kv_vista_nueva(d->pdf);
    if (!d->vista) { a->error = KV_E_MEMORIA; return; }
    kv_plataforma p = plataforma_cairo(d->avisos);
    d->teselas = kv_teselas_nuevas(d->pdf, &p, TOPE_TESELAS);
    if (!d->teselas) a->error = KV_E_MEMORIA;
    d->guardable = kv_doc_guardable(d->pdf);
    d->escribible = d->apuntable && d->guardable == KV_OK && puede_escribirse(d->ruta);
    if (d->apuntable) {
        d->recuerdo = buscar_reciente(d->ruta, d->huella.tam);
        /* Se ha movido o ha cambiado de nombre la carpeta: con él vienen sus marcadores. */
        if (d->recuerdo && strcmp(d->recuerdo->ruta, d->ruta) && !g_file_test(d->recuerdo->ruta, G_FILE_TEST_EXISTS))
            d->ruta_antes = g_strdup(d->recuerdo->ruta);
    }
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
    else if (s->v->marco && !s->v->doc) mostrar_inicio(s->v);
    gtk_entry_set_text(campo, "");
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

void pedir_clave(ventana *v, const char *ruta, bool adjunto, bool reintento, aceptar_clave_fn aceptar,
                 gpointer datos, GDestroyNotify limpiar) {
    GtkWidget *dlg = gtk_dialog_new_with_buttons(T("Hace falta la contraseña"),
        GTK_WINDOW(v->marco), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        T("_Cancelar"), GTK_RESPONSE_CANCEL, adjunto ? T("_Guardar") : T("_Abrir"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *caja = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(caja), 18);
    gtk_box_set_spacing(GTK_BOX(caja), 10);
    char *nombre = g_filename_display_basename(ruta);
    char *explica = g_strdup_printf(adjunto ? T("Para guardar «%s» hace falta la contraseña del PDF.") :
                                              T("«%s» está protegido. La contraseña no se guarda en ningún sitio."), nombre);
    char *mensaje = reintento ? g_strdup_printf(T("La contraseña no es correcta.\n%s"), explica) : g_strdup(explica);
    g_free(explica);
    GtkWidget *etiqueta = gtk_label_new(mensaje);
    gtk_label_set_line_wrap(GTK_LABEL(etiqueta), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(etiqueta), 44);
    gtk_container_add(GTK_CONTAINER(caja), etiqueta);
    GtkWidget *entrada = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(entrada), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(entrada), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_activates_default(GTK_ENTRY(entrada), TRUE);
    gtk_entry_set_placeholder_text(GTK_ENTRY(entrada), T("Contraseña"));
    nombre_accesible(entrada, T("Contraseña del documento"));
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
    g_free(mensaje);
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
    char *s = g_strdup_printf(T("%s · Versión firmada"), base);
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
    nuevo->doble = antes->doble;
    nuevo->tema = antes->tema;
    nuevo->abierto_en = antes->abierto_en;
    return true;
}

static gboolean asentar(gpointer datos) {
    ventana *v = datos;
    v->apunte_id = 0;
    apuntar_lectura(v, false);
    pedir_portada(v, false);
    pedir_etiquetas(v);
    return G_SOURCE_REMOVE;
}

/* Como se dejó este documento o, si no se conoce, como se esté leyendo lo demás. */
static void disponer(ventana *v, documento *d) {
    const preferencias *p = ajustes_de(v);
    const reciente *r = d->recuerdo;
    bool visto = r && r->columnas > 0;
    d->tema = papel_inicial(v);
    d->modo = visto ? r->modo : p->modo;
    d->doble = visto ? r->columnas == 2 : p->doble;
    d->portada = visto ? r->portada : p->portada;
    aplicar_disposicion(v, true);
    kv_vista_ajustar(d->vista, KV_AJUSTE_AUTO);
    if (visto) retomar_lectura(v, r);
}

static void listo(ventana *v, documento *origen, gpointer datos) {
    apertura *a = datos;
    if (a->id != v->abrir_id) return;
    gtk_spinner_stop(GTK_SPINNER(v->espera));
    gtk_widget_hide(v->espera);
    if (a->nuevo->version_firmada && a->error != KV_OK) {
        mostrar_error(v, T("No se pudo abrir la versión firmada. El documento original sigue intacto."));
        return;
    }
    if (a->error == KV_E_CONTRASENA) {
        pedir_clave(v, a->nuevo->ruta, false, a->con_clave, abrir_con_clave, g_strdup(a->nuevo->ruta), g_free);
        return;
    }
    if (a->error != KV_OK || !a->nuevo->teselas) {
        mostrar_error(v, a->error == KV_E_MEMORIA ? T("No hay memoria suficiente para abrirlo.") :
                         a->error == KV_E_FICHERO ? T("El fichero ya no existe, o no se puede leer.") :
                         a->error == KV_E_PROTECCION ? T("Este tipo de protección no se admite.") :
                         T("No es un PDF, o está demasiado dañado para leerlo."));
        return;
    }
    if (preparando_anotacion(v)) return;
    if (v->presentacion) presentar(v, false);
    cerrar_hoja(v); /* si no, el foco se iría detrás de ella */
    if (esta_ocupado(v->doc)) {
        aviso(v, T("Guarda los cambios antes de sustituir el documento."));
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
    gtk_label_set_text(GTK_LABEL(v->titulo), nombre);
    char *camino = g_filename_display_name(d->ruta);
    gtk_widget_set_tooltip_text(v->titulo, camino);
    g_free(camino);
    g_free(titulo);
    g_free(nombre);
    ver_documento(v);
    gtk_widget_set_visible(v->notas.alternar, d->guardable == KV_OK);
    const char *guardar = d->escribible ? T("Guardar") : T("Guardar una copia");
    gtk_button_set_label(GTK_BUTTON(v->guardar), guardar);
    gtk_widget_set_tooltip_text(v->guardar, d->escribible ? T("Guardar los cambios (Ctrl+S)") :
                                T("Guardar una copia con los cambios (Ctrl+S)"));
    estado_anotador(v);
    gtk_widget_hide(v->guardar);
    gtk_widget_hide(v->boton_firmas);
    conectar_marcas(v);
    actualizar_indice(v);
    kv_vista_ventana(d->vista, v->ancho, v->alto, v->densidad);
    if (!recarga) disponer(v, d);
    v->flotante_oculta = false;
    estado_flotante(v);
    encajar_flotante(v);
    if (d->version_firmada && a->pagina >= 0 && a->pagina < d->paginas)
        kv_vista_ir_pagina(d->vista, a->pagina);
    actualizar(v);
    gtk_widget_grab_focus(v->hoja);
    if (d->version_firmada) {
        aviso(v, T("Estás viendo la versión firmada, anterior a los cambios del archivo."));
        pedir_etiquetas(v);
        return;
    }
    recordar(d->ruta);
    heredar_escritorio(); /* antes de escribir la lista por primera vez */
    apuntar_lectura(v, true);
    /* Cuando ya se está leyendo: la portada y las etiquetas no compiten con la primera página. */
    if (v->apunte_id) g_source_remove(v->apunte_id);
    v->apunte_id = g_timeout_add(1200, asentar, v);
}

static gboolean ver_espera(gpointer datos) {
    ventana *v = datos;
    v->espera_id = 0;
    gtk_widget_set_opacity(v->espera, 1);
    return G_SOURCE_REMOVE;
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
    /* Abrir suele tardar menos que un parpadeo: la rueda solo se ve si pasa de un cuarto de segundo. */
    gtk_widget_set_opacity(v->espera, 0);
    gtk_widget_show(v->espera);
    gtk_spinner_start(GTK_SPINNER(v->espera));
    if (v->espera_id) g_source_remove(v->espera_id);
    v->espera_id = g_timeout_add(250, ver_espera, v);
    /* Solo una recarga o la última copia de este documento comparten
     * la sesión de lectura. tarea() mantiene el original abierto. */
    documento *origen = v->doc;
    if (origen && !g_str_equal(origen->ruta, a->nuevo->ruta) &&
        g_strcmp0(origen->ultima_copia, a->nuevo->ruta)) origen = NULL;
    tarea(v, origen, a, cargar, listo, liberar_apertura);
}

void abrir(ventana *v, const char *ruta, const char *clave) {
    if (preparando_anotacion(v)) return;
    if (!ruta || !*ruta) { aviso(v, T("Selecciona un archivo PDF local.")); return; }
    if (esta_ocupado(v->doc)) {
        char *destino = g_canonicalize_filename(ruta, NULL);
        bool recarga = g_str_equal(v->doc->ruta, destino);
        g_free(destino);
        if (recarga) {
            aviso(v, v->doc->guardando ? T("Ya se está guardando.") :
                                         T("Guarda una copia de los cambios antes de volver a cargar el documento."));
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

static gboolean destruir_selector(gpointer dlg) {
    gtk_widget_destroy(dlg);
    return G_SOURCE_REMOVE;
}

/* Desaparece en el acto. GTK 3 usa todavía su lista al acabar de leer la carpeta, así que se destruye un poco después. */
void cerrar_selector(GtkDialog *dlg) {
    gtk_widget_hide(GTK_WIDGET(dlg));
    g_timeout_add_full(G_PRIORITY_LOW, 1500, destruir_selector, g_object_ref(dlg), g_object_unref);
}

static void elegido(GtkDialog *dlg, int respuesta, ventana *v) {
    if (respuesta == GTK_RESPONSE_ACCEPT) {
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        abrir(v, ruta, NULL);
        g_free(ruta);
    }
    cerrar_selector(dlg);
}

GtkWidget *selector_pdf(GtkWindow *padre, const char *ruta, const char *titulo, const char *accion) {
    GtkWidget *dlg = gtk_file_chooser_dialog_new(titulo, padre,
        GTK_FILE_CHOOSER_ACTION_OPEN, T("_Cancelar"), GTK_RESPONSE_CANCEL, accion, GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    if (ruta) {
        char *carpeta = g_path_get_dirname(ruta);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dlg), carpeta);
        g_free(carpeta);
    }
    GtkFileFilter *pdf = gtk_file_filter_new();
    gtk_file_filter_set_name(pdf, T("Documentos PDF"));
    gtk_file_filter_add_mime_type(pdf, "application/pdf");
    gtk_file_filter_add_pattern(pdf, "*.[Pp][Dd][Ff]");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), pdf);
    GtkFileFilter *todos = gtk_file_filter_new();
    gtk_file_filter_set_name(todos, T("Todos los archivos"));
    gtk_file_filter_add_pattern(todos, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg), todos);
    return dlg;
}

void elegir(ventana *v) {
    GtkWidget *dlg = selector_pdf(GTK_WINDOW(v->marco), v->doc ? v->doc->ruta : NULL, T("Abrir un PDF"), T("_Abrir"));
    g_signal_connect(dlg, "response", G_CALLBACK(elegido), v);
    gtk_widget_show(dlg);
}
