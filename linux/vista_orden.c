/* SPDX-License-Identifier: AGPL-3.0-only */
/* La previsualización y la copia parten del mismo estado, incluso si hay
 * campos o anotaciones en curso. El PDF de la ventana no cambia de orden. */
#include "organizacion.h"
#include <math.h>

static void cerrar_compuesto(documento *d, gpointer datos) {
    (void)d;
    kv_doc_cerrar(datos);
}

void soltar_organizador(gpointer datos) {
    organizador *a = datos;
    if (--a->refs) return;
    if (a->compuesto) retirar_teselas(NULL, a->compuesto, cerrar_compuesto);
    if (a->vista) cairo_surface_destroy(a->vista);
    orden_olvidar(&a->historia);
    g_ptr_array_unref(a->pdfs);
    g_free(a);
}

typedef struct lectura_orden {
    organizador *a;
    foto_edicion *foto;
    kv_doc *compuesto;
    kv_err error;
    int rasgos;
} lectura_orden;

static void leer(documento *d, gpointer datos) {
    lectura_orden *l = datos;
    l->rasgos = kv_doc_rasgos(d->pdf);
    if (l->foto) l->compuesto = abrir_foto(d, l->foto, &l->error);
}

static void soltar_lectura(gpointer datos) {
    lectura_orden *l = datos;
    soltar_foto(l->foto);
    if (l->compuesto) retirar_teselas(NULL, l->compuesto, cerrar_compuesto);
    soltar_organizador(l->a);
    g_free(l);
}

static void recibir(ventana *v, documento *d, gpointer datos) {
    (void)v; (void)d;
    lectura_orden *l = datos;
    organizador *a = l->a;
    if (!a->dialogo) return;
    if (l->foto && !l->compuesto) {
        gtk_label_set_text(GTK_LABEL(a->pie), "Vista previa no disponible");
        mensaje_organizador(a, l->error == KV_E_LETRA ?
            "Hay caracteres que no se pueden dibujar. Revisa el texto añadido." :
            "No se pudo preparar la copia con los cambios del documento.");
        return;
    }
    origen_de(a, 0)->rasgos = l->rasgos;
    a->compuesto = g_steal_pointer(&l->compuesto);
    a->listo = true;
    estado_organizador(a);
}

void preparar_organizador(organizador *a) {
    lectura_orden *l = g_new0(lectura_orden, 1);
    a->refs++;
    l->a = a;
    documento *d = a->v->doc;
    if (d->revision) l->foto = tomar_foto(d);
    tarea(a->v, d, l, leer, recibir, soltar_lectura);
}

typedef struct muestra_orden {
    organizador *a;
    origen_orden *origen;
    int pagina;
    cairo_surface_t *s;
} muestra_orden;

/* Una sola superficie de hasta 768 × 768. Los giros de la copia se
 * aplican a esa superficie sin volver a pedir la página al motor. */
static void pintar(documento *d, gpointer datos) {
    muestra_orden *m = datos;
    kv_doc *pdf = m->origen->pdf;
    if (!pdf) pdf = m->a->compuesto ? m->a->compuesto : d->pdf;
    int pagina = m->pagina - m->origen->base;
    float w, h;
    kv_doc_tam(pdf, pagina, &w, &h);
    double z = 768. / MAX(w, h);
    int ancho = MAX(1, (int)lround(w*z)), alto = MAX(1, (int)lround(h*z));
    kv_pintar p = {.pagina=pagina, .ancho=ancho, .alto=alto, .w=ancho, .h=alto,
                  .pixel=KV_BGRA, .tema=KV_CLARO, .hilos=1};
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, ancho, alto);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); return; }
    cairo_surface_flush(s);
    if (kv_doc_pintar(pdf, &p, cairo_image_surface_get_data(s), (size_t)cairo_image_surface_get_stride(s))) {
        cairo_surface_destroy(s);
        return;
    }
    cairo_surface_mark_dirty(s);
    m->s = s;
}

static void soltar_muestra(gpointer datos) {
    muestra_orden *m = datos;
    if (m->s) cairo_surface_destroy(m->s);
    soltar_origen(m->origen);
    soltar_organizador(m->a);
    g_free(m);
}

static void entregar(ventana *v, documento *d, gpointer datos) {
    (void)v; (void)d;
    muestra_orden *m = datos;
    organizador *a = m->a;
    a->pintando = false;
    if (!a->dialogo) return;
    if (m->pagina == a->modelo->hojas[a->indice].pagina && m->origen == origen_de(a, m->pagina)) {
        if (a->vista) cairo_surface_destroy(a->vista);
        a->vista = g_steal_pointer(&m->s);
        a->pintada = m->pagina;
    }
    pedir_muestra(a);
}

static gboolean encargar(gpointer datos) {
    organizador *a = datos;
    a->espera = 0;
    muestra_orden *m = g_new0(muestra_orden, 1);
    a->refs++;
    m->a = a;
    m->pagina = a->modelo->hojas[a->indice].pagina;
    m->origen = origen_de(a, m->pagina);
    m->origen->refs++;
    a->pintando = true;
    tarea_previa(a->v, a->v->doc, m, pintar, entregar, soltar_muestra);
    return G_SOURCE_REMOVE;
}

void pedir_muestra(organizador *a) {
    if (!a->listo || a->escribiendo) return;
    kv_copiada h = a->modelo->hojas[a->indice];
    bool espera = a->pintada != h.pagina;
    origen_orden *f = origen_de(a, h.pagina);
    const char *estado = espera ? " · Cargando…" : a->vista ? "" : " · Sin vista previa";
    char *texto = numero_pdfs(a) > 1 ?
        g_strdup_printf("%s · Página %d · Giro %d°%s", f->rotulo, h.pagina-f->base+1, h.giro, estado) :
        g_strdup_printf("Original %d · Giro %d°%s", h.pagina+1, h.giro, estado);
    gtk_widget_set_tooltip_text(a->pie, texto);
    gtk_label_set_text(GTK_LABEL(a->pie), texto);
    nombre_accesible(a->papel, texto);
    g_free(texto);
    gtk_widget_queue_draw(a->papel);
    if (a->espera) g_source_remove(a->espera);
    a->espera = espera && !a->pintando ? g_timeout_add(65, encargar, a) : 0;
}

gboolean mostrar_muestra(GtkWidget *w, cairo_t *cr, organizador *a) {
    double ancho = gtk_widget_get_allocated_width(w), alto = gtk_widget_get_allocated_height(w);
    cairo_set_source_rgba(cr, .2, .24, .28, .12);
    cairo_paint(cr);
    kv_copiada h = a->modelo->hojas[a->indice];
    if (!a->vista || h.pagina != a->pintada || ancho < 26 || alto < 26) return TRUE;
    double x = cairo_image_surface_get_width(a->vista), y = cairo_image_surface_get_height(a->vista);
    bool lado = h.giro % 180 != 0;
    double z = MIN((ancho-24)/(lado ? y : x), (alto-24)/(lado ? x : y));
    cairo_translate(cr, ancho/2, alto/2);
    cairo_rotate(cr, h.giro*G_PI/180.);
    cairo_scale(cr, z, z);
    cairo_translate(cr, -x/2, -y/2);
    cairo_set_source_rgba(cr, 0, 0, 0, .13);
    cairo_rectangle(cr, -1/z, -1/z, x+2/z, y+3/z);
    cairo_fill(cr);
    cairo_set_source_surface(cr, a->vista, 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_rectangle(cr, 0, 0, x, y);
    cairo_fill(cr);
    return TRUE;
}

typedef struct escritura_orden {
    organizador *a;
    char *ruta;
    bool mismo;
    kv_err error;
} escritura_orden;

/* El primer documento puede incluir ediciones aún sin guardar. Las páginas
 * de los añadidos llevan números globales solo dentro del organizador. */
static kv_err escribir_uno(organizador *a, kv_doc *principal, const char *ruta) {
    origen_orden *f = a->primero;
    const orden *o = a->modelo;
    if (!f->base) return kv_doc_copiar_paginas(principal, o->hojas, o->n, ruta, -1);
    kv_copiada *hojas = g_try_new(kv_copiada, o->n);
    if (!hojas) return KV_E_MEMORIA;
    for (int i = 0; i < o->n; ++i) {
        hojas[i] = o->hojas[i];
        hojas[i].pagina -= f->base;
    }
    kv_err error = kv_doc_copiar_paginas(f->pdf, hojas, o->n, ruta, -1);
    g_free(hojas);
    return error;
}

static kv_err escribir_varios(organizador *a, kv_doc *principal, const char *ruta) {
    const orden *o = a->modelo;
    kv_doc **docs = g_try_new(kv_doc *, a->usados);
    kv_unida *hojas = g_try_new(kv_unida, o->n);
    if (!docs || !hojas) { g_free(docs); g_free(hojas); return KV_E_MEMORIA; }
    int n = numero_pdfs(a);
    for (int i = 0; i < n; ++i) {
        origen_orden *f = g_ptr_array_index(a->pdfs, i);
        if (f->destino >= 0) docs[f->destino] = i ? f->pdf : principal;
    }
    origen_orden *f = a->primero;
    for (int i = 0; i < o->n; ++i) {
        kv_copiada h = o->hojas[i];
        if (h.pagina < f->base || h.pagina >= f->base+f->paginas) f = origen_de(a, h.pagina);
        hojas[i] = (kv_unida){.doc=f->destino, .pagina=h.pagina-f->base, .giro=h.giro};
    }
    kv_err error = kv_doc_unir(docs, a->usados, hojas, o->n, ruta, -1);
    g_free(hojas);
    g_free(docs);
    return error;
}

static void escribir(documento *d, gpointer datos) {
    escritura_orden *e = datos;
    organizador *a = e->a;
    for (guint i = 0; i < a->pdfs->len && !e->mismo; ++i) {
        const origen_orden *f = g_ptr_array_index(a->pdfs, i);
        e->mismo = mismo_fichero(f->ruta, e->ruta);
    }
    if (e->mismo) { e->error = KV_E_ARGUMENTO; return; }
    kv_doc *pdf = a->compuesto ? a->compuesto : d->pdf;
    e->error = a->usados == 1 ? escribir_uno(a, pdf, e->ruta) : escribir_varios(a, pdf, e->ruta);
}

static void soltar_escritura(gpointer datos) {
    escritura_orden *e = datos;
    soltar_organizador(e->a);
    g_free(e->ruta);
    g_free(e);
}

static void confirmar(ventana *v, documento *d, gpointer datos) {
    escritura_orden *e = datos;
    organizador *a = e->a;
    d->guardando = a->escribiendo = false;
    actualizar_estado(v);
    if (e->error == KV_OK) {
        /* La copia puede excluir hojas con ediciones. El documento
         * completo conserva su revisión guardada y su historial. */
        g_free(d->ultima_copia);
        d->ultima_copia = g_steal_pointer(&e->ruta);
        d->copia_aparte = true;
        if (a->dialogo) gtk_widget_destroy(a->dialogo);
        aviso_copia(v);
        return;
    }
    const char *s = e->mismo ? "Elige un nombre distinto para conservar el original." :
        e->error == KV_E_MEMORIA ? "Falta memoria para guardar estas páginas." :
        e->error == KV_E_CONTRASENA ? "No se puede conservar la protección de este documento." :
        e->error == KV_E_FORMATO ? "No se pueden organizar las páginas de este documento." :
        "No se pudo guardar la copia. Comprueba el destino y sus permisos.";
    if (!a->dialogo) { aviso(v, s); return; }
    estado_organizador(a);
    mensaje_organizador(a, s);
    gtk_widget_grab_focus(a->guardar);
}

void copiar_orden_en(organizador *a, const char *ruta) {
    if (!a->dialogo || !a->listo || a->escribiendo || a->cargando || !ruta || !*ruta) return;
    documento *d = a->v->doc;
    if (d->guardando) {
        mensaje_organizador(a, "Ya se está guardando una copia.");
        return;
    }
    escritura_orden *e = g_new0(escritura_orden, 1);
    a->refs++;
    e->a = a;
    e->ruta = g_canonicalize_filename(ruta, NULL);
    d->guardando = a->escribiendo = true;
    if (a->espera) { g_source_remove(a->espera); a->espera = 0; }
    actualizar_estado(a->v);
    estado_organizador(a);
    mensaje_organizador(a, "Guardando la copia… Puedes cerrar esta ventana mientras termina.");
    tarea(a->v, d, e, escribir, confirmar, soltar_escritura);
}
