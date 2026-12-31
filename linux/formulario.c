/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los cambios pertenecen al documento, no a las páginas de la caché. Los
 * campos repetidos comparten el nombre completo. Para los anónimos se usa
 * el identificador de su widget. El PDF de partida nunca se sobrescribe. */
#include "lector.h"
#include <stdlib.h>
#include <string.h>
#include <glib/gstdio.h>

typedef struct valor {
    gint refs;
    int id;
    char *texto;
} valor;

static valor *nuevo_valor(int id, const char *texto) {
    valor *e = g_new(valor, 1);
    e->refs = 1;
    e->id = id;
    e->texto = g_strdup(texto ? texto : "");
    return e;
}

static void soltar_valor(gpointer datos) {
    valor *e = datos;
    if (!g_atomic_int_dec_and_test(&e->refs)) return;
    g_free(e->texto);
    g_free(e);
}

static GHashTable *tabla(void) {
    return g_hash_table_new_full(g_str_hash, g_str_equal, g_free, soltar_valor);
}

GHashTable *copiar_cambios(documento *d) {
    if (!d->cambios || !g_hash_table_size(d->cambios)) return NULL;
    GHashTable *copia = tabla();
    GHashTableIter i;
    gpointer k, v;
    g_hash_table_iter_init(&i, d->cambios);
    while (g_hash_table_iter_next(&i, &k, &v)) {
        valor *e = v;
        g_atomic_int_inc(&e->refs);
        g_hash_table_insert(copia, g_strdup(k), e);
    }
    return copia;
}

static const char *clave(const kv_campo *c, char id[32]) {
    if (*c->nombre) return c->nombre;
    g_snprintf(id, 32, "\001%d", c->id);
    return id;
}

static const valor *buscado(GHashTable *t, const kv_campo *c) {
    char id[32];
    return t ? g_hash_table_lookup(t, clave(c, id)) : NULL;
}

static bool casilla(const kv_campo *c) {
    return c->tipo == KV_CAMPO_CASILLA || c->tipo == KV_CAMPO_RADIO;
}

static bool marcado(const kv_campo *c, const valor *e) {
    if (!e) return c->marcado;
    if (!*e->texto) return false;
    return c->tipo == KV_CAMPO_RADIO ? c->id == e->id : !c->valor || !strcmp(e->texto, c->valor);
}

static bool editable(const kv_campo *c) {
    return c->id && !(c->marcas & (KV_CAMPO_SOLO_LECTURA | KV_CAMPO_CONTRASENA)) &&
           c->tipo != KV_CAMPO_FIRMA && c->tipo != KV_CAMPO_BOTON;
}

static const char *total_de(const documento *d, const kv_campo *k) {
    return d->calculados && (k->marcas & KV_CAMPO_CALCULADO) ?
           g_hash_table_lookup(d->calculados, k->nombre) : NULL;
}

estado_campo consultar_campo(const documento *d, const kv_campo *k) {
    const valor *e = buscado(d->cambios, k);
    const char *total = e ? NULL : total_de(d, k);
    return (estado_campo){
        .texto = e ? e->texto : total ? total : k->valor ? k->valor : "",
        .manual = e != NULL, .cambio = e || total, .editable = editable(k),
        .casilla = casilla(k), .marcado = casilla(k) && marcado(k, e),
        .espera = !e && (k->marcas & KV_CAMPO_CALCULADO) && d->calculando &&
                  d->cambios && g_hash_table_size(d->cambios)
    };
}

bool hay_cambios(const documento *d) {
    /* Volver al valor inicial también modifica una copia ya guardada. Pero si está como en su propio fichero, no falta nada. */
    return d && d->revision != d->guardada && !(d->escribible && d->revision == d->en_sitio);
}

/* Mientras se guarda no se sabe todavía si los cambios están a salvo. */
bool esta_ocupado(const documento *d) {
    return hay_cambios(d) || (d && d->guardando);
}

void actualizar_estado(ventana *v) {
    documento *d = v->doc;
    bool pendiente = hay_cambios(d), falta = d->escribible ? d->revision != d->en_sitio : pendiente;
    if (pendiente) kv_doc_asegurar(d->pdf, g_get_user_cache_dir()); /* no en /tmp, que puede estar en memoria */
    if ((pendiente || d->guardando) && gtk_widget_get_visible(v->abrir_copia)) {
        gtk_widget_hide(v->abrir_copia);
        gtk_widget_hide(v->aviso);
    }
    if (gtk_widget_get_visible(v->guardar) != falta) {
        gtk_widget_set_visible(v->guardar, falta);
        /* Una cabecera de tamaño fijo puede conservar la asignación de
         * 1 × 1 del botón oculto hasta el próximo cambio de ventana. */
        gtk_widget_queue_allocate(v->barra);
        gtk_widget_queue_allocate(v->marco);
    }
    gtk_widget_set_sensitive(v->guardar, !d->guardando);
    estado_anotador(v);
    char *nombre = nombre_del_pdf(d);
    char *titulo = g_strdup_printf("%s%s — KriptaView", pendiente ? "• " : "", nombre);
    gtk_window_set_title(GTK_WINDOW(v->marco), titulo);
    g_free(titulo);
    g_free(nombre);
    gtk_widget_queue_draw(v->hoja);
}

static bool sustituye_calculo(const documento *d, const kv_campo *k, bool manual) {
    /* Volver al valor inicial de un total también puede ser una corrección
     * manual si los otros campos ya producen un resultado distinto. */
    return (k->marcas & KV_CAMPO_CALCULADO) && d->cambios && g_hash_table_size(d->cambios) > (manual ? 1u : 0u);
}

void cambiar_campo(ventana *v, const kv_campo *c, const char *texto) {
    documento *d = v->doc;
    if (!d || !editable(c) || !texto || !permite_editar(v)) return;
    if (!d->cambios) d->cambios = tabla();
    char id[32];
    const char *k = clave(c, id);
    const valor *anterior = buscado(d->cambios, c);
    if (anterior && anterior->id == c->id && !strcmp(anterior->texto, texto)) return;
    bool igual = casilla(c) ? c->marcado == (*texto != 0) : !strcmp(c->valor ? c->valor : "", texto);
    if (sustituye_calculo(d, c, anterior != NULL)) igual = false;
    if (igual && !anterior) return;
    antes_de_editar(d);
    if (igual) g_hash_table_remove(d->cambios, k);
    else g_hash_table_replace(d->cambios, g_strdup(k), nuevo_valor(c->id, texto));
    terminar_edicion(v, false);
    d->revision_campos = d->revision;
    recalcular(v);
}

/* El diálogo retiene la capa, para que una actualización del encuadre no
 * invalide las opciones. Las listas largas se cargan en grupos pequeños. */
typedef struct editor {
    ventana *v;
    documento *d;
    capa *c;
    const kv_campo *campo;
    GtkWidget *control, *error, *muestra;
    guint cargar, anuncio;
    int hasta;
    char *inicial;
} editor;

static void soltar_editor(gpointer datos) {
    editor *e = datos;
    if (e->cargar) g_source_remove(e->cargar);
    if (e->anuncio) g_source_remove(e->anuncio);
    soltar_capa(e->c);
    g_free(e->inicial);
    g_free(e);
}

static gboolean opciones(gpointer datos) {
    editor *e = datos;
    int fin = MIN(e->campo->n_opciones, e->hasta+100);
    while (e->hasta < fin) {
        const char *s = e->campo->opciones[e->hasta];
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(e->control), s);
        if (!strcmp(e->inicial, s) && gtk_combo_box_get_active(GTK_COMBO_BOX(e->control)) < 0 &&
            !(e->campo->marcas & KV_CAMPO_EDITABLE)) gtk_combo_box_set_active(GTK_COMBO_BOX(e->control), e->hasta);
        e->hasta++;
    }
    if (e->hasta < e->campo->n_opciones) return G_SOURCE_CONTINUE;
    e->cargar = 0;
    return G_SOURCE_REMOVE;
}

static gboolean anunciar_formato(gpointer datos) {
    editor *e = datos;
    e->anuncio = 0;
    anunciar(e->muestra, gtk_label_get_text(GTK_LABEL(e->muestra)));
    return G_SOURCE_REMOVE;
}

static void ocultar_formato(GtkWidget *w, editor *e) {
    (void)w;
    if (e->anuncio) g_source_remove(e->anuncio);
    e->anuncio = 0;
}

static void mostrar_formato(GtkEntry *entrada, editor *e) {
    const char *s = gtk_entry_get_text(entrada);
    bool rojo;
    char *t = kv_campo_visto(e->campo, s, &rojo);
    char *mensaje = g_strdup_printf(T("Vista previa · %s%s"), t && *t ? t : T("vacío"), rojo ? T(" · negativo") : "");
    gtk_label_set_text(GTK_LABEL(e->muestra), mensaje);
    /* Leer una sola vez cuando se hace una pausa, no después de cada cifra. */
    if (gtk_widget_get_mapped(e->muestra)) {
        ocultar_formato(NULL, e);
        e->anuncio = g_timeout_add(550, anunciar_formato, e);
    }
    g_free(mensaje);
    free(t);
}

enum { ANTERIOR = 1, SIGUIENTE = 2 };

/* El que toca antes o después en la misma página. Las casillas no se abren: se marcan con un clic. */
static const kv_campo *vecino(const editor *e, int paso) {
    for (int i = (int)(e->campo-e->c->campos)+paso; i >= 0 && i < e->c->n_campos; i += paso) {
        const kv_campo *k = e->c->campos+i;
        if (editable(k) && !consultar_campo(e->d, k).casilla) return k;
    }
    return NULL;
}

static void respuesta_campo(GtkDialog *dlg, int respuesta, editor *e) {
    if ((respuesta != GTK_RESPONSE_OK && respuesta != ANTERIOR && respuesta != SIGUIENTE) || e->v->doc != e->d) {
        gtk_widget_destroy(GTK_WIDGET(dlg));
        return;
    }
    char *s;
    if (GTK_IS_COMBO_BOX_TEXT(e->control))
        s = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(e->control));
    else if (GTK_IS_TEXT_VIEW(e->control)) {
        GtkTextIter a, b;
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->control));
        gtk_text_buffer_get_bounds(buf, &a, &b);
        s = gtk_text_buffer_get_text(buf, &a, &b, FALSE);
    } else s = g_strdup(gtk_entry_get_text(GTK_ENTRY(e->control)));
    const kv_campo *k = e->campo;
    if (!s || (k->largo && g_utf8_strlen(s, -1) > k->largo)) {
        char *mensaje = s ? g_strdup_printf(T("Máximo de %d caracteres."), k->largo) : g_strdup(T("Elige una opción."));
        gtk_label_set_text(GTK_LABEL(e->error), mensaje);
        gtk_widget_show(e->error);
        g_free(mensaje);
        g_free(s);
        return;
    }
    ventana *v = e->v;
    capa *c = e->c;
    const kv_campo *otro = respuesta == GTK_RESPONSE_OK ? NULL : vecino(e, respuesta == ANTERIOR ? -1 : 1);
    g_atomic_int_inc(&c->refs);
    if (strcmp(s, e->inicial)) cambiar_campo(v, k, s);
    g_free(s);
    gtk_widget_destroy(GTK_WIDGET(dlg));
    if (otro) {
        kv_vista_mostrar(v->doc->vista, c->pagina, otro->caja);
        actualizar(v);
        editar_campo(v, c, otro);
    }
    soltar_capa(c);
}

bool permite_firma_visible(const documento *d, const kv_campo *k) {
    return d && d->guardable == KV_OK && k->tipo == KV_CAMPO_FIRMA && !k->marcado &&
           !(k->marcas & KV_CAMPO_SOLO_LECTURA) && k->caja.x0 < k->caja.x1 && k->caja.y0 < k->caja.y1;
}

void editar_campo(ventana *v, capa *c, const kv_campo *k) {
    if (!v->doc || !c || !k) return;
    if (!v->presentacion && k->tipo == KV_CAMPO_FIRMA && k->marcado) {
        ver_firmas(v, k->id, c->pagina);
        return;
    }
    if (!v->presentacion && permite_firma_visible(v->doc, k)) {
        dibujar_firma(v, c->pagina, k->caja);
        return;
    }
    if (!editable(k)) {
        const char *s = T("Este campo es de solo lectura.");
        if (k->tipo == KV_CAMPO_FIRMA)
            s = k->marcado ? T("El documento contiene una firma sin verificar.") : T("Espacio reservado para una firma.");
        else if (k->tipo == KV_CAMPO_BOTON) s = T("Este botón del formulario no está disponible.");
        else if (k->marcas & KV_CAMPO_CONTRASENA) s = T("No se admiten campos de contraseña.");
        aviso(v, s);
        return;
    }
    if (!permite_editar(v)) return;
    estado_campo estado = consultar_campo(v->doc, k);
    if (estado.casilla) {
        bool si = estado.marcado;
        if (k->tipo == KV_CAMPO_RADIO && si) return;
        cambiar_campo(v, k, si ? "" : k->valor && *k->valor ? k->valor : "Yes");
        return;
    }
    editor *e = g_new0(editor, 1);
    e->v = v;
    e->d = v->doc;
    e->campo = k;
    e->c = c;
    g_atomic_int_inc(&c->refs);
    e->inicial = g_strdup(estado.texto);
    GtkWidget *dlg = gtk_dialog_new_with_buttons(T("Rellenar formulario"), GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        T("_Cancelar"), GTK_RESPONSE_CANCEL, T("_Aplicar"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    if (vecino(e, -1) || vecino(e, 1)) {
        GtkWidget *b[] = {gtk_dialog_add_button(GTK_DIALOG(dlg), T("Campo anterior"), ANTERIOR),
                          gtk_dialog_add_button(GTK_DIALOG(dlg), T("Campo siguiente"), SIGUIENTE)};
        for (int i = 0; i < 2; i++) {
            GtkWidget *accion = gtk_widget_get_parent(b[i]);
            if (GTK_IS_BUTTON_BOX(accion)) {
                gtk_button_box_set_child_secondary(GTK_BUTTON_BOX(accion), b[i], TRUE);
                gtk_button_box_set_child_non_homogeneous(GTK_BUTTON_BOX(accion), b[i], TRUE);
            }
            gtk_widget_set_sensitive(b[i], vecino(e, i ? 1 : -1) != NULL);
        }
    }
    GtkWidget *caja = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(caja), 18);
    gtk_box_set_spacing(GTK_BOX(caja), 10);
    const char *nombre = k->rotulo && *k->rotulo ? k->rotulo : *k->nombre ? k->nombre : T("Campo de formulario");
    char *titulo = g_strdup_printf("%s%s", nombre, k->marcas & KV_CAMPO_OBLIGATORIO ? T(" (obligatorio)") : "");
    GtkWidget *rotulo = gtk_label_new(titulo);
    g_free(titulo);
    gtk_label_set_line_wrap(GTK_LABEL(rotulo), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(rotulo), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(rotulo), 42);
    gtk_label_set_xalign(GTK_LABEL(rotulo), 0);
    gtk_container_add(GTK_CONTAINER(caja), rotulo);
    GtkWidget *envoltorio = NULL;
    if (k->tipo == KV_CAMPO_LISTA || k->tipo == KV_CAMPO_DESPLEGABLE) {
        bool escribe = k->marcas & KV_CAMPO_EDITABLE;
        e->control = escribe ? gtk_combo_box_text_new_with_entry() : gtk_combo_box_text_new();
        if (escribe) {
            GtkWidget *entrada = gtk_bin_get_child(GTK_BIN(e->control));
            gtk_entry_set_text(GTK_ENTRY(entrada), e->inicial);
            gtk_entry_set_activates_default(GTK_ENTRY(entrada), TRUE);
        }
        if (opciones(e)) e->cargar = g_idle_add(opciones, e);
    } else if (k->marcas & KV_CAMPO_VARIAS_LINEAS) {
        e->control = gtk_text_view_new();
        gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(e->control), GTK_WRAP_WORD_CHAR);
        GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(e->control));
        gtk_text_buffer_set_text(buf, e->inicial, -1);
        envoltorio = gtk_scrolled_window_new(NULL, NULL);
        gtk_widget_set_size_request(envoltorio, 340, 140);
        gtk_container_add(GTK_CONTAINER(envoltorio), e->control);
    } else {
        e->control = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(e->control), e->inicial);
        gtk_entry_set_activates_default(GTK_ENTRY(e->control), TRUE);
        if (k->largo && k->largo <= 65535) gtk_entry_set_max_length(GTK_ENTRY(e->control), k->largo);
    }
    nombre_accesible(e->control, nombre);
    gtk_widget_set_size_request(e->control, 310, -1);
    gtk_box_pack_start(GTK_BOX(caja), envoltorio ? envoltorio : e->control, TRUE, TRUE, 0);
    if (k->formato && GTK_IS_ENTRY(e->control)) {
        e->muestra = gtk_label_new(NULL);
        gtk_label_set_xalign(GTK_LABEL(e->muestra), 0);
        gtk_label_set_max_width_chars(GTK_LABEL(e->muestra), 42);
        gtk_label_set_ellipsize(GTK_LABEL(e->muestra), PANGO_ELLIPSIZE_END);
        gtk_container_add(GTK_CONTAINER(caja), e->muestra);
        mostrar_formato(GTK_ENTRY(e->control), e);
        atk_object_add_relationship(gtk_widget_get_accessible(e->control), ATK_RELATION_DESCRIBED_BY,
                                    gtk_widget_get_accessible(e->muestra));
        g_signal_connect(e->control, "changed", G_CALLBACK(mostrar_formato), e);
        g_signal_connect(e->muestra, "destroy", G_CALLBACK(ocultar_formato), e);
    }
    if (k->marcas & KV_CAMPO_CALCULADO) {
        GtkWidget *aviso = gtk_label_new(T("Si cambias este valor, se usará en lugar del cálculo automático."));
        gtk_label_set_max_width_chars(GTK_LABEL(aviso), 42);
        gtk_label_set_line_wrap(GTK_LABEL(aviso), TRUE);
        gtk_label_set_xalign(GTK_LABEL(aviso), 0);
        gtk_container_add(GTK_CONTAINER(caja), aviso);
    }
    e->error = gtk_label_new(NULL);
    gtk_widget_set_no_show_all(e->error, TRUE);
    gtk_container_add(GTK_CONTAINER(caja), e->error);
    g_object_set_data_full(G_OBJECT(dlg), "editor", e, soltar_editor);
    g_signal_connect(dlg, "response", G_CALLBACK(respuesta_campo), e);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(e->control);
}

/* Una instantánea evita que lo escrito cambie a mitad de guardado o que
 * una modificación posterior se dé por guardada al terminar la anterior. */
typedef struct guardado {
    char *ruta;
    foto_edicion *foto;
    guint64 revision;
    tras_guardar luego;
    bool mismo;
    kv_err error;
} guardado;

kv_cambio *valores_campos(GHashTable *cambios, int *n) {
    *n = 0;
    if (!cambios) return NULL;
    kv_cambio *lista = g_new(kv_cambio, g_hash_table_size(cambios));
    GHashTableIter i;
    g_hash_table_iter_init(&i, cambios);
    gpointer dato;
    while (g_hash_table_iter_next(&i, NULL, &dato)) {
        const valor *e = dato;
        lista[(*n)++] = (kv_cambio){e->id, e->texto};
    }
    return lista;
}

bool mismo_fichero(const char *original, const char *destino) {
    GStatBuf src, dst;
    return !strcmp(original, destino) || (!g_stat(original, &src) && !g_stat(destino, &dst) &&
                                         src.st_dev == dst.st_dev && src.st_ino == dst.st_ino);
}

static void guardar(documento *d, gpointer datos) {
    guardado *g = datos;
    g->mismo = mismo_fichero(d->ruta, g->ruta);
    g->error = g->mismo ? KV_E_ARGUMENTO : guardar_foto(d, g->foto, g->ruta, -1);
}

static const char *razon_copia(const guardado *g) {
    if (g->mismo) return T("Elige un nombre distinto para conservar el original.");
    if (g->error == KV_E_CONTRASENA) return T("Este documento está protegido y no se puede modificar.");
    if (g->error == KV_E_LETRA) return T("Algún texto lleva caracteres que no se pueden escribir en este documento.");
    if (g->error == KV_E_MEMORIA)
        return T("Falta memoria para guardar. Tus cambios siguen aquí: cierra otros programas y vuelve a intentarlo.");
    if (g->error == KV_E_ARGUMENTO) return T("Revisa los valores del formulario y las anotaciones.");
    if (g->error == KV_E_CAMBIADO)
        return T("Otro programa ha cambiado este fichero y no queda copia de lo que abriste, así que tus cambios no se pueden "
             "guardar. Siguen a la vista por si quieres copiarlos.");
    return T("No se pudo guardar la copia. Comprueba el destino y sus permisos.");
}

static void confirmar(ventana *v, documento *d, gpointer datos) {
    guardado *g = datos;
    d->guardando = false;
    if (d->tras != SEGUIR) g->luego = (tras_guardar)d->tras;
    d->tras = SEGUIR;
    if (g->error == KV_OK) {
        d->guardada = g->revision;
        d->copia_aparte = false;
        g_free(d->ultima_copia);
        d->ultima_copia = g_steal_pointer(&g->ruta);
    }
    actualizar_estado(v);
    if (g->error != KV_OK && g->luego != SEGUIR) no_guardado(v, razon_copia(g), g->luego);
    else if (g->error != KV_OK) aviso(v, razon_copia(g));
    else if (g->luego != SEGUIR) con_cambios(v, g->luego);
    else if (hay_cambios(d)) aviso(v, T("Copia guardada. Hay cambios posteriores sin guardar."));
    else aviso_copia(v);
}

static void liberar_guardado(gpointer datos) {
    guardado *g = datos;
    g_free(g->ruta);
    soltar_foto(g->foto);
    g_free(g);
}

void guardar_en(ventana *v, const char *ruta, tras_guardar luego) {
    documento *d = v->doc;
    if (!d || d->guardando || !ruta || !*ruta) return;
    guardado *g = g_new0(guardado, 1);
    g->ruta = g_canonicalize_filename(ruta, NULL);
    g->luego = luego;
    g->revision = d->revision;
    g->foto = tomar_foto(d);
    d->guardando = true;
    actualizar_estado(v);
    tarea(v, d, g, guardar, confirmar, liberar_guardado);
}

static void elegir_destino(GtkDialog *dlg, int respuesta, ventana *v) {
    if (respuesta == GTK_RESPONSE_ACCEPT && v->doc == g_object_get_data(G_OBJECT(dlg), "documento")) {
        tras_guardar luego = (tras_guardar)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dlg), "luego"));
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        guardar_en(v, ruta, luego);
        g_free(ruta);
    }
    cerrar_selector(dlg);
}

/* Un nombre de fichero no pasa de 255 bytes: si el propuesto no cabe entero, se recorta por el final de una letra. */
char *nombre_copia(const char *ruta, const char *sufijo) {
    char *nombre = g_filename_display_basename(ruta), *ext = strrchr(nombre, '.');
    if (ext && !g_ascii_strcasecmp(ext, ".pdf")) *ext = 0;
    gsize cabe = 255-strlen(" - .pdf")-strlen(sufijo);
    if (strlen(nombre) > cabe) *g_utf8_find_prev_char(nombre, nombre+cabe+1) = 0;
    char *destino = g_strdup_printf("%s - %s.pdf", nombre, sufijo);
    g_free(nombre);
    return destino;
}

GtkWidget *selector_copia(GtkWindow *padre, const char *ruta, const char *titulo, const char *sufijo) {
    GtkWidget *dlg = gtk_file_chooser_dialog_new(titulo, padre,
        GTK_FILE_CHOOSER_ACTION_SAVE, T("_Cancelar"), GTK_RESPONSE_CANCEL, T("_Guardar"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkFileChooser *selector = GTK_FILE_CHOOSER(dlg);
    gtk_file_chooser_set_do_overwrite_confirmation(selector, TRUE);
    char *directorio = g_path_get_dirname(ruta);
    gtk_file_chooser_set_current_folder(selector, directorio);
    char *destino = nombre_copia(ruta, sufijo);
    gtk_file_chooser_set_current_name(selector, destino);
    g_free(directorio);
    g_free(destino);
    return dlg;
}

void guardar_copia(ventana *v, tras_guardar luego) {
    if (!v->doc) return;
    if (preparando_anotacion(v)) return;
    if (v->doc->guardando) { aviso(v, T("Ya se está guardando una copia.")); return; }
    GtkWidget *dlg = selector_copia(GTK_WINDOW(v->marco), v->doc->ruta, T("Guardar una copia"), T("copia"));
    if (v->doc->revision) {
        GtkWidget *advertencia = gtk_label_new(T("Las firmas existentes solo cubren el documento original."));
        gtk_label_set_line_wrap(GTK_LABEL(advertencia), TRUE);
        gtk_file_chooser_set_extra_widget(GTK_FILE_CHOOSER(dlg), advertencia);
    }
    g_object_set_data(G_OBJECT(dlg), "luego", GINT_TO_POINTER(luego));
    g_object_set_data(G_OBJECT(dlg), "documento", v->doc);
    g_signal_connect(dlg, "response", G_CALLBACK(elegir_destino), v);
    gtk_widget_show_all(dlg);
}
