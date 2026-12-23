/* SPDX-License-Identifier: AGPL-3.0-only */
/* El usuario elige siempre el destino y el límite. El PDF solo sugiere un
 * nombre. Nunca abrir el resultado ni tocar el destino si falla la lectura. */
#include "lector.h"
#include <fcntl.h>
#include <glib/gstdio.h>
#include <sys/statvfs.h>
#include <unistd.h>

typedef struct extraccion {
    char *ruta;
    int id;
    int64_t tope, escritos;
    kv_err error;
    bool mismo;
} extraccion;

static int64_t disponible(int fd) {
    struct statvfs fs;
    if (fstatvfs(fd, &fs) || !fs.f_frsize) return 0;
    if (fs.f_bavail > (uint64_t)INT64_MAX/fs.f_frsize) return INT64_MAX;
    return (int64_t)(fs.f_bavail*fs.f_frsize);
}

static void escribir(documento *d, gpointer datos) {
    extraccion *e = datos;
    e->mismo = mismo_fichero(d->ruta, e->ruta);
    if (e->mismo) return;
    char *dir = g_path_get_dirname(e->ruta);
    char *temp = g_build_filename(dir, ".kriptaview-XXXXXX", NULL);
    g_free(dir);
    e->error = KV_E_FICHERO;
    int fd = g_mkstemp_full(temp, O_RDWR | O_CLOEXEC, 0600);
    if (fd >= 0) {
        if (e->tope < 0) e->tope = disponible(fd);
        if (e->tope > 0) e->error = kv_doc_adjunto_guardar(d->pdf, e->id, fd, e->tope, &e->escritos);
        if (!e->error && fsync(fd)) e->error = KV_E_FICHERO;
        if (close(fd)) e->error = KV_E_FICHERO;
        if (!e->error && g_rename(temp, e->ruta)) e->error = KV_E_FICHERO;
        if (e->error) g_unlink(temp);
    }
    g_free(temp);
}

static void confirmar(ventana *v, documento *d, gpointer datos) {
    extraccion *e = datos;
    d->extrayendo = false;
    if (e->mismo) aviso(v, "Elige un nombre distinto para conservar el PDF.");
    else if (e->error == KV_E_ARGUMENTO && e->escritos == e->tope)
        aviso(v, "El adjunto supera el límite elegido. Vuelve a guardarlo con un límite mayor.");
    else if (e->error == KV_E_FICHERO) aviso(v, "No se pudo guardar el adjunto. Comprueba el espacio y los permisos.");
    else if (e->error) aviso(v, "No se pudo leer el adjunto.");
    else {
        char *tam = g_format_size(e->escritos);
        char *texto = g_strdup_printf("Adjunto guardado · %s", tam);
        aviso(v, texto);
        g_free(texto);
        g_free(tam);
    }
}

static void liberar(gpointer datos) {
    extraccion *e = datos;
    g_free(e->ruta);
    g_free(e);
}

void extraer_adjunto(ventana *v, int id, const char *ruta, gint64 tope) {
    documento *d = v->doc;
    if (!d || d->extrayendo || !ruta || !*ruta) return;
    extraccion *e = g_new0(extraccion, 1);
    e->id = id;
    e->ruta = g_canonicalize_filename(ruta, NULL);
    e->tope = tope;
    d->extrayendo = true;
    aviso(v, "Guardando el adjunto…");
    tarea(v, d, e, escribir, confirmar, liberar);
}

typedef struct destino {
    ventana *v;
    documento *d;
    GtkWidget *limite;
    int id;
} destino;

static void soltar_destino(gpointer datos) {
    destino *a = datos;
    dejar_documento(a->d);
    g_free(a);
}

static void elegir_destino(GtkDialog *dlg, int respuesta, destino *a) {
    if (respuesta == GTK_RESPONSE_ACCEPT && a->v->doc == a->d) {
        int i = gtk_combo_box_get_active(GTK_COMBO_BOX(a->limite));
        gint64 tope = i == 2 ? -1 : (gint64)(i == 1 ? 1024 : 256)*MIB;
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        extraer_adjunto(a->v, a->id, ruta, tope);
        g_free(ruta);
    }
    gtk_widget_destroy(GTK_WIDGET(dlg));
}

void proponer_adjunto(ventana *v, const kv_adjunto *a) {
    if (!v->doc || !a) return;
    if (v->doc->extrayendo) { aviso(v, "Ya se está guardando un adjunto."); return; }
    GtkWidget *dlg = gtk_file_chooser_dialog_new("Guardar adjunto", GTK_WINDOW(v->marco),
        GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancelar", GTK_RESPONSE_CANCEL, "_Guardar", GTK_RESPONSE_ACCEPT, NULL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkFileChooser *selector = GTK_FILE_CHOOSER(dlg);
    gtk_file_chooser_set_do_overwrite_confirmation(selector, TRUE);
    char *dir = g_path_get_dirname(v->doc->ruta);
    gtk_file_chooser_set_current_folder(selector, dir);
    g_free(dir);
    gtk_file_chooser_set_current_name(selector, a->nombre);

    GtkWidget *fila = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    char *tam = a->tam >= 0 ? g_format_size(a->tam) : NULL;
    char *s = tam ? g_strdup_printf("Tamaño indicado en el PDF · %s", tam) : NULL;
    GtkWidget *rotulo = gtk_label_new(s ? s : "El PDF no indica el tamaño");
    gtk_label_set_xalign(GTK_LABEL(rotulo), 0);
    gtk_box_pack_start(GTK_BOX(fila), rotulo, TRUE, TRUE, 0);
    g_free(s);
    g_free(tam);
    GtkWidget *etiqueta = gtk_label_new_with_mnemonic("_Límite");
    gtk_widget_set_margin_start(etiqueta, 16);
    GtkWidget *limite = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(limite), "256 MiB");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(limite), "1 GiB");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(limite), "Espacio disponible");
    gtk_combo_box_set_active(GTK_COMBO_BOX(limite), 0);
    gtk_label_set_mnemonic_widget(GTK_LABEL(etiqueta), limite);
    gtk_box_pack_start(GTK_BOX(fila), etiqueta, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fila), limite, FALSE, FALSE, 0);
    gtk_file_chooser_set_extra_widget(selector, fila);
    destino *e = g_new(destino, 1);
    *e = (destino){v, v->doc, limite, a->id};
    e->d->refs++;
    g_object_set_data_full(G_OBJECT(dlg), "destino", e, soltar_destino);
    g_signal_connect(dlg, "response", G_CALLBACK(elegir_destino), e);
    gtk_widget_show_all(dlg);
}
