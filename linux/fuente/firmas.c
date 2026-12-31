/* SPDX-License-Identifier: AGPL-3.0-only */
/* Estado de las firmas del PDF abierto, siempre separado de las marcas
 * dibujadas a mano y de las ediciones pendientes de la ventana. */
#include "lector.h"
#include "confianza.h"

typedef struct autoridad {
    confianza titular, sello;
    bool historica;
} autoridad;

typedef struct resultados {
    kv_firma *datos;
    autoridad *emisores;
    int n;
} resultados;

typedef struct firmas {
    ventana *v;
    int campo, pagina;
    GtkWidget *dialogo, *elegir, *titulo, *cuerpo, *aviso, *detalle, *espera, *ir, *version, *comparar, *scroll;
    resultados r;
} firmas;

static bool tiempo_de(const char *iso, time_t *momento) {
    if (!iso || !*iso) return false;
    GDateTime *t = g_date_time_new_from_iso8601(iso, NULL);
    if (!t) return false;
    gint64 s = g_date_time_to_unix(t);
    g_date_time_unref(t);
    *momento = (time_t)s;
    return (gint64)*momento == s;
}

static autoridad consultar(almacen_local a, const kv_firma *f) {
    autoridad r = {0};
    time_t cuando;
    bool fecha = (f->marcas & KV_FIRMA_SELLO_TIEMPO) && tiempo_de(f->fecha, &cuando);
    if (f->marcas & KV_FIRMA_SOLO_FECHA) {
        r.sello = consultar_cadena(a, f->certificados, f->n_certificados, true, fecha ? &cuando : NULL);
        r.historica = fecha;
        return r;
    }
    /* La hora declarada por una persona no acredita la fecha. Solo se
     * toma la del sello si se puede confirmar su autoridad por separado. */
    if (fecha)
        r.sello = consultar_cadena(a, f->certificados_sello, f->n_certificados_sello, true, &cuando);
    r.historica = fecha && r.sello == CA_LOCAL;
    r.titular = consultar_cadena(a, f->certificados, f->n_certificados, false, r.historica ? &cuando : NULL);
    return r;
}

static void comprobar(documento *d, gpointer datos) {
    resultados *r = datos;
    r->n = kv_doc_firmas(d->pdf, &r->datos);
    if (r->n < 1) return;
    r->emisores = g_try_new0(autoridad, r->n);
    if (!r->emisores) return;
    almacen_local a = NULL;
    bool consultado = false;
    for (int i = 0; i < r->n; ++i) {
        const kv_firma *f = &r->datos[i];
        if (f->estado != KV_FIRMA_CUADRA || f->n_certificados < 1) continue;
        if (!consultado) { a = abrir_almacen(); consultado = true; }
        if (a) r->emisores[i] = consultar(a, f);
    }
    cerrar_almacen(a);
}

static void liberar(resultados *r) {
    if (r->datos) kv_firmas_liberar(r->datos, MAX(0, r->n));
    g_free(r->emisores);
}

static void soltar_resultados(gpointer datos) {
    liberar(datos);
    g_free(datos);
}

static void soltar_dialogo(gpointer datos) {
    firmas *p = datos;
    liberar(&p->r);
    g_free(p);
}

static const char *resumen(const kv_firma *f) {
    bool sello = f->marcas & KV_FIRMA_SOLO_FECHA;
    if (f->estado == KV_FIRMA_NO_CUADRA)
        return sello ? T("El sello de tiempo no coincide") : T("La firma no coincide");
    if (f->estado != KV_FIRMA_CUADRA)
        return sello ? T("No se pudo comprobar el sello de tiempo") : T("No se pudo comprobar la firma");
    if (f->marcas & KV_FIRMA_ENTERO)
        return sello ? T("El sello de tiempo cubre todo el archivo") : T("La firma coincide con el archivo completo");
    return sello ? T("El sello cubre una versión anterior") : T("La firma coincide con una versión anterior");
}

static const char *descripcion(const kv_firma *f) {
    bool sello = f->marcas & KV_FIRMA_SOLO_FECHA;
    if (f->estado == KV_FIRMA_NO_CUADRA)
        return T("Los datos no coinciden. No se puede atribuir este documento a la identidad indicada.");
    if (f->estado != KV_FIRMA_CUADRA)
        return T("Faltan datos o el formato de la firma no es compatible. No se ha confirmado la autoría.");
    if (sello) return f->marcas & KV_FIRMA_ENTERO ?
        T("El sello registra una fecha. No identifica al autor del documento.") :
        T("Se añadieron datos después del sello. El sello no identifica al autor del documento.");
    if (f->marcas & KV_FIRMA_ENTERO)
        return T("El contenido guardado coincide con lo firmado. La confianza en el certificado se indica aparte.");
    return T("Se añadieron datos después de firmar. Puedes comparar ambas versiones.");
}

static const char *autoridad_local(confianza c, bool entonces) {
    switch (c) {
    case CA_LOCAL: return entonces ? T("La cadena llega a una autoridad local de confianza en la fecha del sello.") :
                                    T("La cadena llega hoy a una autoridad de confianza de este equipo.");
    case CA_CORREO: return T("La cadena llega a una autoridad reconocida. "
                             "Incluye un uso para correo, sin indicar firma de documentos.");
    case CA_DESCONOCIDA: return T("No se pudo confirmar la autoridad en este equipo.");
    case CA_FECHA: return entonces ? T("Un certificado de la cadena no estaba vigente en la fecha del sello.") :
                                    T("Un certificado de la cadena no está vigente hoy.");
    case CA_USO: return T("El certificado no admite este uso.");
    case CA_REVOCADO: return T("La comprobación local indica que se ha revocado un certificado.");
    case CA_RECHAZADO: return T("La cadena de certificados no superó la comprobación local.");
    default: return T("Autoridad sin comprobar en este equipo.");
    }
}

static void dato(GtkGrid *g, int *i, const char *rotulo, const char *valor) {
    if (!valor || !*valor) return;
    char *s = g_utf8_make_valid(valor, -1);
    if (g_utf8_strlen(s, -1) > 1024) {
        char *corte = g_utf8_offset_to_pointer(s, 1023);
        *corte = 0;
        char *breve = g_strconcat(s, "…", NULL);
        g_free(s);
        s = breve;
    }
    fila_de_datos(g, (*i)++, rotulo, s);
    g_free(s);
}

static void fecha(GtkGrid *g, int *i, const char *rotulo, const char *iso) {
    if (!iso || !*iso) return;
    GDateTime *t = g_date_time_new_from_iso8601(iso, NULL);
    if (!t) { dato(g, i, rotulo, iso); return; }
    GDateTime *local = g_date_time_to_local(t);
    if (!local) { g_date_time_unref(t); dato(g, i, rotulo, iso); return; }
    char *texto = g_date_time_format(local, T("%d/%m/%Y · %H:%M:%S %Z"));
    dato(g, i, rotulo, texto);
    g_free(texto);
    g_date_time_unref(local);
    g_date_time_unref(t);
}

static void certificado(GtkGrid *g, int *i, const kv_firma *f, autoridad a) {
    bool sello = f->marcas & KV_FIRMA_SOLO_FECHA;
    bool con_hora = f->marcas & KV_FIRMA_SELLO_TIEMPO;
    if (f->marcas & KV_FIRMA_AUTOFIRMADA)
        dato(g, i, T("Certificado"), T("Autofirmado. Por sí solo no confirma la identidad."));
    if (f->marcas & KV_FIRMA_FUERA_DE_FECHA)
        dato(g, i, T("Vigencia"), T("El certificado no estaba en vigor en la fecha indicada."));
    if (f->marcas & KV_FIRMA_DEBIL)
        dato(g, i, T("Método"), T("Se utilizó un algoritmo antiguo o una clave corta."));
    if (!sello) dato(g, i, T("Autoridad"), autoridad_local(a.titular, a.historica));
    if (f->n_certificados > 0) {
        dato(g, i, sello ? T("Sellador") : T("Titular del certificado"), f->firmante);
        dato(g, i, T("Organización"), f->organizacion);
        dato(g, i, T("Emisor"), f->emisor);
    }
    fecha(g, i, con_hora || sello ? T("Fecha del sello") : T("Fecha declarada"), f->fecha);
    if (!sello && con_hora) dato(g, i, T("Sellador"), f->sellador);
    if (sello || con_hora) dato(g, i, T("Autoridad del sello"), autoridad_local(a.sello, sello ? a.historica : con_hora));
    if (f->marcas & KV_FIRMA_CERTIFICA) {
        const char *cambios = f->permite == 1 ? T("Ningún cambio.") : f->permite == 2 ? T("Rellenar y firmar.") :
                              f->permite == 3 ? T("Rellenar, firmar y anotar.") : T("No se conocen.");
        dato(g, i, T("Cambios permitidos"), cambios);
    }
    dato(g, i, T("Motivo"), f->motivo);
    dato(g, i, T("Lugar"), f->lugar);
    dato(g, i, T("Contacto"), f->contacto);
    fecha(g, i, T("Válido desde"), f->desde);
    fecha(g, i, T("Válido hasta"), f->hasta);
    dato(g, i, T("Alcance"), T("No se consultó por Internet si el certificado fue revocado."));
}

static void quitar_fila(GtkWidget *hijo, gpointer datos) {
    (void)datos;
    gtk_widget_destroy(hijo);
}

static void elegir_firma(GtkComboBox *c, firmas *p) {
    int k = gtk_combo_box_get_active(c);
    if (k < 0 || k >= p->r.n) return;
    const kv_firma *f = &p->r.datos[k];
    bool anterior = f->estado == KV_FIRMA_CUADRA && f->largo > 0 && !(f->marcas & KV_FIRMA_ENTERO);
    gtk_widget_set_visible(p->version, anterior);
    gtk_widget_set_visible(p->comparar, anterior);
    bool pagina = f->pagina >= 0 && f->pagina < p->v->doc->paginas;
    gtk_widget_set_visible(p->ir, pagina);
    gtk_label_set_text(GTK_LABEL(p->titulo), resumen(f));
    gtk_label_set_text(GTK_LABEL(p->cuerpo), descripcion(f));
    GtkGrid *g = GTK_GRID(p->detalle);
    gtk_container_foreach(GTK_CONTAINER(g), quitar_fila, NULL);
    int i = 0;
    if (f->estado == KV_FIRMA_CUADRA) {
        autoridad a = p->r.emisores ? p->r.emisores[k] : (autoridad){0};
        certificado(g, &i, f, a);
    }
    dato(g, &i, T("Campo"), f->nombre);
    if (pagina) {
        char numero[32];
        g_snprintf(numero, sizeof(numero), "%d", f->pagina+1);
        dato(g, &i, T("Página"), numero);
    }
    gtk_widget_show_all(p->detalle);
    gtk_widget_set_visible(p->scroll, i > 0);
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(p->scroll)), 0);
    anunciar(p->dialogo, resumen(f));
}

static void recibir(ventana *v, documento *d, gpointer datos) {
    resultados *r = datos;
    d->consultando_firmas = false;
    if (!v->firmas) return;
    firmas *p = g_object_get_data(G_OBJECT(v->firmas), "firmas");
    gtk_spinner_stop(GTK_SPINNER(p->espera));
    gtk_widget_hide(p->espera);
    if (r->n < 1) {
        const char *texto = r->n ? T("No se pudieron leer las firmas") : T("El archivo no contiene firmas digitales");
        gtk_label_set_text(GTK_LABEL(p->titulo), texto);
        gtk_label_set_text(GTK_LABEL(p->cuerpo), r->n ?
            T("No se ha podido comprobar si el documento está firmado.") :
            T("Una firma dibujada o insertada como imagen no acredita la autoría del PDF."));
        gtk_window_resize(GTK_WINDOW(p->dialogo), 590, 160);
        anunciar(p->dialogo, texto);
        return;
    }
    p->r = *r;
    *r = (resultados){0};
    int elegida = 0;
    for (int i = 0; i < p->r.n; i++) {
        const kv_firma *f = p->r.datos+i;
        char nombre[96];
        g_snprintf(nombre, sizeof(nombre), T("%d de %d · %s"), i+1, p->r.n,
                   f->marcas & KV_FIRMA_SOLO_FECHA ? T("Sello de tiempo") :
                   f->marcas & KV_FIRMA_CERTIFICA ? T("Certificación") : T("Firma digital"));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(p->elegir), nombre);
        if (p->campo > 0 && f->campo == p->campo && (f->pagina == p->pagina || f->pagina < 0)) elegida = i;
    }
    gtk_widget_set_visible(p->elegir, p->r.n > 1);
    gtk_combo_box_set_active(GTK_COMBO_BOX(p->elegir), elegida);
    if (gtk_widget_get_visible(p->scroll)) gtk_window_resize(GTK_WINDOW(p->dialogo), 640, 546);
    if (p->r.n > 1) gtk_widget_grab_focus(p->elegir);
}

static gboolean cambiar(GtkWidget *dlg, GdkEventKey *ev, firmas *p) {
    (void)dlg;
    if (!(ev->state & GDK_CONTROL_MASK) ||
        (ev->keyval != GDK_KEY_Page_Down && ev->keyval != GDK_KEY_Page_Up)) return FALSE;
    GtkComboBox *c = GTK_COMBO_BOX(p->elegir);
    int i = gtk_combo_box_get_active(c) + (ev->keyval == GDK_KEY_Page_Down ? 1 : -1);
    if (i >= 0 && i < p->r.n) gtk_combo_box_set_active(c, i);
    return TRUE;
}

enum { MOSTRAR_PAGINA = 1, MOSTRAR_VERSION, MOSTRAR_CAMBIOS };

static void respuesta(GtkDialog *dlg, int codigo, firmas *p) {
    ventana *v = p->v;
    int i = gtk_combo_box_get_active(GTK_COMBO_BOX(p->elegir));
    if (i >= 0 && i < p->r.n) {
        kv_firma *f = p->r.datos+i;
        if (codigo == MOSTRAR_PAGINA && f->pagina >= 0 && f->pagina < v->doc->paginas) ir_a(v, f->pagina);
        if (codigo == MOSTRAR_CAMBIOS && f->estado == KV_FIRMA_CUADRA && f->largo > 0 &&
            !(f->marcas & KV_FIRMA_ENTERO)) {
            comparar_firmado(v, f->largo);
            return;
        }
        if (codigo == MOSTRAR_VERSION && f->estado == KV_FIRMA_CUADRA && !(f->marcas & KV_FIRMA_ENTERO))
            ver_version_firmada(v, f->largo, f->pagina);
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

static void cerrar(GtkWidget *dlg, firmas *p) {
    if (p->v->firmas == dlg) p->v->firmas = NULL;
}

static GtkWidget *rotulo(GtkBox *c, const char *s, bool fuerte) {
    GtkWidget *w = gtk_label_new(s);
    gtk_label_set_line_wrap(GTK_LABEL(w), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(w), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(w), 0);
    gtk_label_set_max_width_chars(GTK_LABEL(w), 74);
    gtk_label_set_selectable(GTK_LABEL(w), TRUE);
    if (fuerte) {
        PangoAttrList *l = pango_attr_list_new();
        pango_attr_list_insert(l, pango_attr_weight_new(PANGO_WEIGHT_BOLD));
        pango_attr_list_insert(l, pango_attr_scale_new(1.15));
        gtk_label_set_attributes(GTK_LABEL(w), l);
        pango_attr_list_unref(l);
    }
    gtk_box_pack_start(c, w, FALSE, FALSE, 0);
    return w;
}

void ver_firmas(ventana *v, int campo, int pagina) {
    documento *d = v->doc;
    if (!d || v->presentacion) return;
    if (v->firmas) { gtk_window_present(GTK_WINDOW(v->firmas)); return; }
    firmas *p = g_new0(firmas, 1);
    p->v = v;
    p->campo = campo;
    p->pagina = pagina;
    GtkWidget *dlg = p->dialogo = v->firmas = gtk_dialog_new_with_buttons(T("Firmas digitales"), GTK_WINDOW(v->marco),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        T("_Ir a la página"), MOSTRAR_PAGINA, T("_Ver versión firmada"), MOSTRAR_VERSION,
        T("Co_mparar páginas…"), MOSTRAR_CAMBIOS, T("_Cerrar"), GTK_RESPONSE_CLOSE, NULL);
    p->ir = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), MOSTRAR_PAGINA);
    p->version = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), MOSTRAR_VERSION);
    p->comparar = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), MOSTRAR_CAMBIOS);
    /* Con cuatro acciones, el ancho de «Cerrar» no necesita igualar al
     * de «Ver versión firmada». Conservar las medidas de cada acción. */
    GtkWidget *acciones = gtk_widget_get_parent(p->comparar);
    if (GTK_IS_BUTTON_BOX(acciones)) {
        GtkButtonBox *b = GTK_BUTTON_BOX(acciones);
        gtk_button_box_set_child_non_homogeneous(b, p->ir, TRUE);
        gtk_button_box_set_child_non_homogeneous(b, gtk_dialog_get_widget_for_response(
            GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE), TRUE);
    }
    g_object_set_data_full(G_OBJECT(dlg), "firmas", p, soltar_dialogo);
    g_signal_connect(dlg, "destroy", G_CALLBACK(cerrar), p);
    g_signal_connect(dlg, "response", G_CALLBACK(respuesta), p);
    g_signal_connect(dlg, "key-press-event", G_CALLBACK(cambiar), p);
    GtkBox *c = GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg)));
    gtk_container_set_border_width(GTK_CONTAINER(c), 18);
    gtk_box_set_spacing(c, 10);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 590, 180);
    p->elegir = gtk_combo_box_text_new();
    nombre_accesible(p->elegir, T("Firma o sello de tiempo"));
    gtk_widget_set_tooltip_text(p->elegir, T("Cambiar de firma con Ctrl+Re Pág y Ctrl+Av Pág"));
    g_signal_connect(p->elegir, "changed", G_CALLBACK(elegir_firma), p);
    gtk_box_pack_start(c, p->elegir, FALSE, FALSE, 0);
    p->titulo = rotulo(c, T("Comprobando las firmas…"), true);
    p->cuerpo = rotulo(c, T("Puedes cerrar esta ventana mientras se lee el archivo."), false);
    gtk_label_set_width_chars(GTK_LABEL(p->cuerpo), 52);
    p->aviso = rotulo(c, T("Se comprueba el archivo abierto, sin las ediciones de esta ventana."), true);
    p->espera = gtk_spinner_new();
    gtk_box_pack_start(c, p->espera, FALSE, FALSE, 0);
    gtk_spinner_start(GTK_SPINNER(p->espera));
    GtkWidget *s = p->scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(s), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(s), TRUE);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(s), 175);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(s), 330);
    gtk_box_pack_start(c, s, TRUE, TRUE, 0);
    p->detalle = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(p->detalle), 10);
    gtk_grid_set_column_spacing(GTK_GRID(p->detalle), 18);
    gtk_container_set_border_width(GTK_CONTAINER(p->detalle), 6);
    gtk_container_add(GTK_CONTAINER(s), p->detalle);
    preparar_oculto(p->ir);
    preparar_oculto(p->version);
    preparar_oculto(p->comparar);
    preparar_oculto(p->scroll);
    preparar_oculto(p->elegir);
    if (!d->revision) preparar_oculto(p->aviso);
    tema_ventana(v, dlg);
    gtk_widget_show_all(dlg);
    gtk_widget_grab_focus(gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE));
    /* Si se cierra y vuelve a abrir en plena lectura, se aprovecha el
     * resultado del trabajo que ya está recorriendo este mismo PDF. */
    if (!d->consultando_firmas) {
        d->consultando_firmas = true;
        tarea_previa(v, d, g_new0(resultados, 1), comprobar, recibir, soltar_resultados);
    }
}
