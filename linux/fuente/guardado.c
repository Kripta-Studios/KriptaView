/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar en el propio fichero y las preguntas de antes de salir con cambios. */
#include "lector.h"
#include <string.h>

typedef struct en_sitio {
    foto_edicion *foto;
    guint64 revision;
    tras_guardar luego;
    huella h;
    kv_err error;
    sitio_err r;
    bool firmado; /* no se ha tocado: antes hay que preguntar */
} en_sitio;

typedef struct escritura { documento *d; const foto_edicion *foto; kv_err error; } escritura;

/* Antes de sustituir nada se vuelve a abrir lo escrito, como lo abriría cualquiera. */
static bool escribir_pdf(void *ctx, int fd) {
    escritura *e = ctx;
    e->error = guardar_foto(e->d, e->foto, NULL, fd);
    if (e->error != KV_OK) return false;
    kv_err err = KV_OK;
    kv_doc *pdf = kv_doc_abrir_como(e->d->pdf, NULL, fd, &err);
    bool bien = pdf && kv_doc_paginas(pdf) == e->d->paginas;
    if (pdf) kv_doc_cerrar(pdf);
    if (!bien) e->error = err == KV_OK ? KV_E_FORMATO : err;
    return bien;
}

static void escribir(documento *d, gpointer datos) {
    en_sitio *g = datos;
    escritura e = {d, g->foto, KV_OK};
    g->firmado = !d->firma_aceptada && (kv_doc_rasgos(d->pdf) & KV_DOC_FIRMADO);
    if (g->firmado) return;
    g->h = d->huella;
    g->r = sustituir_fichero(d->ruta, &g->h, escribir_pdf, &e);
    g->error = e.error;
}

static void soltar(gpointer datos) {
    en_sitio *g = datos;
    soltar_foto(g->foto);
    g_free(g);
}

void terminar_despues(ventana *v, tras_guardar luego) {
    if (luego == CERRAR_VENTANA) gtk_widget_destroy(v->marco);
    else if (luego == IR_AL_INICIO) volver_al_inicio(v);
    else if (luego == ENSENAR_CARPETA && v->doc) ensenar_en_carpeta(v, v->doc->ruta);
}

static void al_fallo(GtkDialog *dlg, int respuesta, ventana *v) {
    tras_guardar luego = (tras_guardar)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dlg), "luego"));
    gtk_widget_destroy(GTK_WIDGET(dlg));
    if (respuesta == GTK_RESPONSE_ACCEPT) guardar_copia(v, luego);
}

static GtkWidget *pregunta(ventana *v, GtkMessageType tipo, const char *titulo, const char *detalle, tras_guardar luego) {
    GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(v->marco), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                            tipo, GTK_BUTTONS_NONE, "%s", titulo);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dlg), "%s", detalle);
    g_object_set_data(G_OBJECT(dlg), "luego", GINT_TO_POINTER(luego));
    return dlg;
}

/* Los cambios siguen en la ventana, y siempre queda la salida de una copia. */
void no_guardado(ventana *v, const char *razon, tras_guardar luego) {
    GtkWidget *dlg = pregunta(v, GTK_MESSAGE_WARNING, T("No se ha guardado"), razon, luego);
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), T("_Cancelar"), GTK_RESPONSE_CANCEL, T("_Guardar una copia…"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    g_signal_connect(dlg, "response", G_CALLBACK(al_fallo), v);
    tema_ventana(v, dlg);
    gtk_widget_show(dlg);
}

static const char *razon_de(const en_sitio *g) {
    if (g->r == SITIO_CAMBIADO)
        return T("Otro programa ha cambiado este fichero o lo ha quitado de su sitio. No se ha tocado. "
                 "Tus cambios siguen aquí: puedes guardar una copia.");
    if (g->r == SITIO_SIN_PERMISO)
        return T("No se puede escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro.");
    if (g->r == SITIO_SIN_ESPACIO)
        return T("No queda espacio en el disco. El fichero está como estaba y tus cambios siguen aquí: "
                 "puedes guardar una copia en otro sitio.");
    if (g->r == SITIO_DATOS && g->error == KV_E_CAMBIADO)
        return T("Otro programa ha cambiado este fichero y no queda copia de lo que abriste, así que tus cambios no se pueden "
                 "guardar. Siguen a la vista por si quieres copiarlos.");
    if (g->r == SITIO_DATOS && g->error == KV_E_CONTRASENA) return T("Este documento está protegido y no se puede modificar.");
    if (g->r == SITIO_DATOS && g->error == KV_E_LETRA)
        return T("Algún texto lleva caracteres que no se pueden escribir en este documento.");
    if (g->r == SITIO_DATOS && g->error == KV_E_MEMORIA)
        return T("Falta memoria para guardar. Tus cambios siguen aquí: cierra otros programas y vuelve a intentarlo.");
    if (g->r == SITIO_DATOS && g->error != KV_E_FICHERO)
        return T("El documento está dañado en alguna parte y no se han podido aplicar los cambios.");
    return T("No se ha podido escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro sitio.");
}

static void al_decidir_firma(GtkDialog *dlg, int respuesta, ventana *v) {
    tras_guardar luego = (tras_guardar)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dlg), "luego"));
    gtk_widget_destroy(GTK_WIDGET(dlg));
    if (!v->doc) return;
    if (respuesta == GTK_RESPONSE_ACCEPT) guardar_copia(v, luego);
    else if (respuesta == GTK_RESPONSE_APPLY) {
        v->doc->firma_aceptada = true;
        guardar_cambios(v, luego);
    }
}

/* Lo firmado no se pierde, pero deja de ser la última versión del fichero. Se pregunta una vez por documento. */
static void preguntar_por_firma(ventana *v, tras_guardar luego) {
    GtkWidget *dlg = pregunta(v, GTK_MESSAGE_WARNING, T("Este documento está firmado"),
        T("La firma solo cubre el documento tal como estaba al firmarlo. Si guardas tus cambios en él, puede dejar de ser "
          "válida para quien la compruebe."), luego);
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), T("_Cancelar"), GTK_RESPONSE_CANCEL, T("Guardar de _todos modos"), GTK_RESPONSE_APPLY,
                           T("_Guardar una copia…"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    g_signal_connect(dlg, "response", G_CALLBACK(al_decidir_firma), v);
    tema_ventana(v, dlg);
    gtk_widget_show(dlg);
}

/* Otra escritura que también ocupa el documento, la de las páginas organizadas: si mientras tanto se pidió salir, ahora. */
void acabar_salida(ventana *v, documento *d, bool bien) {
    tras_guardar luego = (tras_guardar)d->tras;
    d->tras = SEGUIR;
    if (bien && luego != SEGUIR && v->doc == d) con_cambios(v, luego);
}

static void terminado(ventana *v, documento *d, gpointer datos) {
    en_sitio *g = datos;
    d->guardando = false;
    if (d->tras != SEGUIR) g->luego = (tras_guardar)d->tras;
    d->tras = SEGUIR;
    if (g->firmado) {
        actualizar_estado(v);
        preguntar_por_firma(v, g->luego);
        return;
    }
    if (g->r == SITIO_BIEN) {
        d->guardada = d->en_sitio = g->revision;
        d->huella = g->h;
        g_clear_pointer(&d->ultima_copia, g_free);
        d->copia_aparte = false;
    }
    actualizar_estado(v);
    if (g->r != SITIO_BIEN) { no_guardado(v, razon_de(g), g->luego); return; }
    apuntar_lectura(v, false);
    pedir_portada(v, true);
    if (g->luego != SEGUIR) con_cambios(v, g->luego);
    else if (hay_cambios(d)) aviso(v, T("Guardado. Hay cambios posteriores sin guardar."));
    else aviso(v, T("Guardado"));
}

void guardar_cambios(ventana *v, tras_guardar luego) {
    documento *d = v->doc;
    if (!d || preparando_anotacion(v)) return;
    if (d->guardando) { aviso(v, T("Ya se está guardando.")); return; }
    /* Una copia deja los cambios a salvo, pero el original sigue sin ellos. */
    if (d->escribible ? d->revision == d->en_sitio : !hay_cambios(d)) {
        if (luego == SEGUIR) aviso(v, T("No hay cambios que guardar."));
        else terminar_despues(v, luego);
        return;
    }
    if (!d->escribible) { guardar_copia(v, luego); return; }
    en_sitio *g = g_new0(en_sitio, 1);
    g->luego = luego;
    g->revision = d->revision;
    g->foto = tomar_foto(d);
    d->guardando = true;
    actualizar_estado(v);
    tarea(v, d, g, escribir, terminado, soltar);
}

static void al_responder(GtkDialog *dlg, int respuesta, ventana *v) {
    tras_guardar luego = (tras_guardar)GPOINTER_TO_INT(g_object_get_data(G_OBJECT(dlg), "luego"));
    gtk_widget_destroy(GTK_WIDGET(dlg));
    if (respuesta == GTK_RESPONSE_ACCEPT) guardar_cambios(v, luego);
    else if (respuesta == GTK_RESPONSE_REJECT) terminar_despues(v, luego);
}

void con_cambios(ventana *v, tras_guardar luego) {
    if (preparando_anotacion(v)) return;
    documento *d = v->doc;
    if (d && d->guardando) {
        d->tras = luego;
        aviso(v, T("Se está guardando. Se seguirá en cuanto acabe."));
        return;
    }
    if (!hay_cambios(d)) { terminar_despues(v, luego); return; }
    char *nombre = nombre_del_pdf(d), *detalle = g_strdup_printf(T("Hay cambios en «%s» que aún no están guardados."), nombre);
    GtkWidget *dlg = pregunta(v, GTK_MESSAGE_QUESTION, T("¿Guardar los cambios?"), detalle, luego);
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), luego == ENSENAR_CARPETA ? T("_Seguir sin ellos") : T("_Descartar"), GTK_RESPONSE_REJECT,
        T("_Cancelar"), GTK_RESPONSE_CANCEL, d->escribible ? T("_Guardar") : T("_Guardar una copia…"), GTK_RESPONSE_ACCEPT, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    g_signal_connect(dlg, "response", G_CALLBACK(al_responder), v);
    tema_ventana(v, dlg);
    gtk_widget_show(dlg);
    g_free(detalle);
    g_free(nombre);
}

gboolean confirmar_cierre(GtkWidget *w, GdkEvent *ev, ventana *v) {
    (void)w; (void)ev;
    if (preparando_anotacion(v)) return TRUE;
    if (!esta_ocupado(v->doc)) return FALSE;
    con_cambios(v, CERRAR_VENTANA);
    return TRUE;
}
