/* SPDX-License-Identifier: AGPL-3.0-only */
/* La numeración interna es continua. La interfaz enseña siempre el PDF y
 * su número local, aunque se hayan intercalado páginas de varios libros. */
#include "organizacion.h"
#include <stdlib.h>

static void cerrar(documento *d, gpointer datos) {
    (void)d;
    kv_doc_cerrar(datos);
}

void soltar_origen(gpointer datos) {
    origen_orden *f = datos;
    if (!f || --f->refs) return;
    if (f->pdf) tarea_previa(NULL, NULL, f->pdf, cerrar, NULL, NULL);
    g_free(f->ruta);
    g_free(f->rotulo);
    g_free(f);
}

static origen_orden *origen(const char *ruta, int indice, int base) {
    origen_orden *f = g_new0(origen_orden, 1);
    f->refs = 1;
    f->indice = indice;
    f->base = base;
    f->ruta = g_canonicalize_filename(ruta, NULL);
    char *nombre = g_filename_display_basename(f->ruta);
    g_strdelimit(nombre, "\r\n\t", ' ');
    f->rotulo = g_strdup_printf("%d · %s", indice+1, nombre);
    g_free(nombre);
    return f;
}

void iniciar_origenes(organizador *a) {
    origen_orden *f = origen(a->v->doc->ruta, 0, 0);
    f->paginas = a->modelo->originales;
    if (a->v->doc->version_firmada) {
        char *base = f->rotulo;
        f->rotulo = g_strconcat(base, T(" · Versión firmada"), NULL);
        g_free(base);
    }
    a->pdfs = g_ptr_array_new_with_free_func(soltar_origen);
    g_ptr_array_add(a->pdfs, f);
    a->primero = f;
    a->usados = 1;
}

origen_orden *origen_de(const organizador *a, int pagina) {
    int i = 0, n = (int)a->pdfs->len;
    while (i+1 < n) {
        int m = i+(n-i)/2;
        origen_orden *f = g_ptr_array_index(a->pdfs, m);
        if (pagina < f->base) n = m;
        else i = m;
    }
    return g_ptr_array_index(a->pdfs, i);
}

/* Al deshacer, las últimas fuentes se reservan para rehacer. No deben
 * aparecer en el selector de intervalos ni en el documento de salida. */
int numero_pdfs(const organizador *a) {
    return origen_de(a, a->modelo->originales-1)->indice+1;
}

/* Un documento sin páginas en la lista tampoco debe aportar propiedades,
 * adjuntos ni destinos. Se calcula al editar, nunca al mover el cursor. */
void actualizar_origenes(organizador *a) {
    const orden *o = a->modelo;
    int n = numero_pdfs(a);
    for (int i = 0; i < n; ++i) {
        origen_orden *f = g_ptr_array_index(a->pdfs, i);
        f->destino = !o->omitidas || n == 1 ? 0 : -1;
    }
    if (o->omitidas && n > 1) {
        int faltan = n;
        origen_orden *f = g_ptr_array_index(a->pdfs, 0);
        for (int i = 0; i < o->n && faltan; ++i) {
            int p = o->hojas[i].pagina;
            if (p < f->base || p >= f->base+f->paginas) f = origen_de(a, p);
            if (f->destino < 0) { f->destino = 0; faltan--; }
        }
    }
    a->usados = 0;
    for (int i = 0; i < n; ++i) {
        origen_orden *f = g_ptr_array_index(a->pdfs, i);
        if (f->destino < 0) continue;
        f->destino = a->usados++;
        if (!f->destino) a->primero = f;
    }
}

typedef struct incorporacion {
    organizador *a;
    origen_orden *nuevo;
    orden *modelo;
    const char *error;
    bool repetido;
} incorporacion;

/* La lista permanece inmóvil durante la apertura. Comparar ficheros, leer
 * el catálogo y componer los números de página también se hace aquí. */
static void abrir_origen(documento *d, gpointer datos) {
    incorporacion *i = datos;
    origen_orden *f = i->nuevo;
    organizador *a = i->a;
    /* La ventana histórica conserva la ruta del original para protegerlo
     * al guardar. Al añadirla expresamente se pide la versión de disco. */
    for (int k = d->version_firmada ? 1 : 0; k < f->indice; k++) {
        origen_orden *p = g_ptr_array_index(a->pdfs, k);
        if (!mismo_fichero(p->ruta, f->ruta)) continue;
        char todas[48];
        g_snprintf(todas, sizeof(todas), "1-%d", p->paginas);
        i->repetido = true;
        i->modelo = orden_desde_pdf(a->modelo, p->base, p->paginas, todas, true, &i->error);
        return;
    }
    if (f->indice >= 1024) {
        i->error = "El organizador admite hasta 1.024 PDF a la vez.";
        return;
    }
    kv_err error;
    f->pdf = kv_doc_abrir(f->ruta, &error);
    if (!f->pdf) {
        i->error = error == KV_E_CONTRASENA ? "Este PDF requiere contraseña. Ábrelo como documento principal." :
                   error == KV_E_PROTECCION ? "Este tipo de protección no se admite." :
                   error == KV_E_MEMORIA ? "Falta memoria para abrir el PDF." :
                   "No se pudo abrir el PDF que quieres añadir.";
        return;
    }
    f->paginas = kv_doc_paginas(f->pdf);
    f->rasgos = kv_doc_rasgos(f->pdf);
    if (f->rasgos & KV_DOC_PROTEGIDO) {
        i->error = "Para conservar la protección de este PDF, ábrelo como documento principal.";
        return;
    }
    i->modelo = orden_agregar_pdf(a->modelo, f->paginas, &i->error);
}

static void soltar_incorporacion(gpointer datos) {
    incorporacion *i = datos;
    soltar_origen(i->nuevo);
    free(i->modelo);
    soltar_organizador(i->a);
    g_free(i);
}

static void recibir_origen(ventana *v, documento *d, gpointer datos) {
    (void)v; (void)d;
    incorporacion *i = datos;
    organizador *a = i->a;
    a->cargando = false;
    if (!a->dialogo) return;
    if (!i->modelo) {
        estado_organizador(a);
        mensaje_organizador(a, T(i->error));
        gtk_widget_grab_focus(a->agregar);
        return;
    }
    if (!i->repetido) {
        /* Se puede estar añadiendo un PDF distinto después de deshacer.
         * Una dirección de página reutilizada ya no identifica la imagen. */
        if (a->pintada >= i->nuevo->base) a->pintada = -1;
        a->base = -TRAMO;
        g_ptr_array_set_size(a->pdfs, i->nuevo->indice);
        g_ptr_array_add(a->pdfs, g_steal_pointer(&i->nuevo));
    }
    registrar_orden(a, g_steal_pointer(&i->modelo), NULL);
}

void agregar_pdf(organizador *a, const char *ruta) {
    if (!a->dialogo || !a->listo || a->cargando || a->escribiendo || !ruta || !*ruta) return;
    incorporacion *i = g_new0(incorporacion, 1);
    i->a = a;
    a->refs++;
    i->nuevo = origen(ruta, numero_pdfs(a), a->modelo->originales);
    a->cargando = true;
    estado_organizador(a);
    mensaje_organizador(a, T("Abriendo el PDF…"));
    tarea_previa(a->v, a->v->doc, i, abrir_origen, recibir_origen, soltar_incorporacion);
}

static void respuesta(GtkDialog *dlg, int codigo, organizador *a) {
    if (codigo == GTK_RESPONSE_ACCEPT && a->dialogo) {
        char *ruta = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
        if (ruta) agregar_pdf(a, ruta);
        else mensaje_organizador(a, T("Elige un archivo del equipo."));
        g_free(ruta);
    }
    cerrar_selector(dlg);
}

void elegir_pdf_orden(organizador *a) {
    if (!a->listo || a->escribiendo || a->cargando) return;
    origen_orden *ultimo = g_ptr_array_index(a->pdfs, numero_pdfs(a)-1);
    GtkWidget *dlg = selector_pdf(GTK_WINDOW(a->dialogo), ultimo->ruta, T("Añadir un PDF al final"), T("_Añadir"));
    g_signal_connect(dlg, "response", G_CALLBACK(respuesta), a);
    gtk_widget_show(dlg);
}
