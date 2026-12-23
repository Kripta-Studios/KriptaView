/* SPDX-License-Identifier: AGPL-3.0-only */
/* Historial común a anotaciones y formulario. Los datos de cada apunte son
 * inmutables: el historial, la vista y una impresión pueden compartirlos. */
#include "lector.h"
#include <glib/gstdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct apunte {
    gint refs;
    int id;                         /* negativo hasta que se guarda una nota nueva */
    kv_nota_nueva nueva;
    kv_nota_renglones *renglones;
    imagen_nota *imagen;
    kv_nota_cambio cambio;          /* id positivo: la anotación venía del PDF */
    kv_rect destino;                /* si se movió, cambio.caja apunta aquí */
} apunte;

struct foto_edicion {
    guint64 revision, aspecto, revision_campos;
    GHashTable *campos;
    GPtrArray *apuntes;
};

static void soltar_apunte(gpointer datos) {
    apunte *a = datos;
    if (!g_atomic_int_dec_and_test(&a->refs)) return;
    free(a->renglones);
    soltar_imagen(a->imagen);
    g_free((char *)a->nueva.texto);
    g_free((char *)a->nueva.autor);
    g_free((kv_cuad *)a->nueva.cuadros);
    g_free((kv_punto *)a->nueva.puntos);
    g_free((int *)a->nueva.tramos);
    g_free((char *)a->cambio.texto);
    g_free(a);
}

static GPtrArray *compartir(GPtrArray *v, bool solo_anteriores) {
    if (!v || !v->len) return NULL;
    GPtrArray *r = g_ptr_array_new_with_free_func(soltar_apunte);
    for (guint i = 0; i < v->len; i++) {
        apunte *a = g_ptr_array_index(v, i);
        if (solo_anteriores && a->id < 0) continue;
        g_atomic_int_inc(&a->refs);
        g_ptr_array_add(r, a);
    }
    return r;
}

foto_edicion *tomar_foto(documento *d) {
    foto_edicion *f = g_new0(foto_edicion, 1);
    f->revision = d->revision;
    f->aspecto = d->aspecto;
    f->revision_campos = d->revision_campos;
    f->campos = copiar_cambios(d);
    f->apuntes = compartir(d->apuntes, false);
    return f;
}

void soltar_foto(foto_edicion *f) {
    if (!f) return;
    if (f->campos) g_hash_table_unref(f->campos);
    if (f->apuntes) g_ptr_array_unref(f->apuntes);
    g_free(f);
}

static void vaciar(GQueue *q) {
    while (!g_queue_is_empty(q)) soltar_foto(g_queue_pop_head(q));
}

void soltar_edicion(documento *d) {
    if (d->cambios) g_hash_table_unref(d->cambios);
    if (d->calculados) g_hash_table_unref(d->calculados);
    if (d->apuntes) g_ptr_array_unref(d->apuntes);
    vaciar(&d->deshacer);
    vaciar(&d->rehacer);
}

bool permite_editar(ventana *v) {
    if (!v->doc || preparando_anotacion(v)) return false;
    kv_err error = v->doc->guardable;
    if (error == KV_OK) return true;
    aviso(v, error == KV_E_CONTRASENA ? "No se pueden guardar cambios con este tipo de cifrado." :
                                        "Este documento no admite guardar cambios.");
    return false;
}

kv_err guardar_foto(documento *d, const foto_edicion *f, const char *ruta, int fd) {
    if (!f->campos && (!f->apuntes || !f->apuntes->len)) return kv_doc_copiar(d->pdf, ruta, fd);
    kv_edicion ed = {0};
    kv_cambio *campos = valores_campos(f->campos, &ed.n_campos);
    ed.campos = campos;
    guint n = f->apuntes ? f->apuntes->len : 0;
    kv_nota_nueva *nuevas = g_new(kv_nota_nueva, n);
    kv_nota_cambio *notas = g_new(kv_nota_cambio, n);
    for (guint i = 0; i < n; i++) {
        const apunte *a = g_ptr_array_index(f->apuntes, i);
        if (a->id < 0) nuevas[ed.n_nuevas++] = a->nueva;
        else notas[ed.n_notas++] = a->cambio;
    }
    ed.nuevas = nuevas;
    ed.notas = notas;
    kv_err e = kv_doc_guardar(d->pdf, &ed, ruta, fd);
    g_free(campos);
    g_free(nuevas);
    g_free(notas);
    return e;
}

/* Imprimir la edición o volver a abrir el original con una contraseña, aun
 * si ya se sustituyó el fichero. Quitar el nombre antes de escribir. */
static kv_doc *abrir_temporal(documento *d, const foto_edicion *f, const char *clave, int64_t largo, kv_err *error) {
    *error = KV_E_FICHERO;
    char *nombre = NULL;
    int fd = g_file_open_tmp("kriptaview-XXXXXX", &nombre, NULL);
    if (fd < 0) return NULL;
    bool anonimo = g_unlink(nombre) == 0;
    g_free(nombre);
    kv_doc *pdf = NULL;
    if (anonimo) {
        if (largo > 0) *error = kv_doc_copiar_firmado(d->pdf, largo, NULL, fd);
        else *error = f ? guardar_foto(d, f, NULL, fd) : kv_doc_copiar(d->pdf, NULL, fd);
    }
    if (*error == KV_OK) {
        if (lseek(fd, 0, SEEK_SET) < 0) *error = KV_E_FICHERO;
        else if (clave) pdf = kv_doc_abrir_clave(NULL, fd, clave, error);
        else pdf = kv_doc_abrir_como(d->pdf, NULL, fd, error);
    }
    close(fd);
    return pdf;
}

kv_doc *abrir_foto(documento *d, const foto_edicion *f, kv_err *error) {
    return abrir_temporal(d, f, NULL, 0, error);
}

kv_doc *abrir_firmado(documento *d, int64_t largo, kv_err *error) {
    if (largo <= 0) { *error = KV_E_ARGUMENTO; return NULL; }
    return abrir_temporal(d, NULL, NULL, largo, error);
}

kv_doc *abrir_original_con_clave(documento *d, const char *clave, kv_err *error) {
    return abrir_temporal(d, NULL, clave, 0, error);
}

/* Las notas que ya estaban en el documento forman parte del dibujo del
 * motor. Cambiar o quitar una requiere volver a generar el fondo. Nunca
 * tapar la nota con un rectángulo blanco que borraría también el texto. */
typedef struct fondo {
    int refs;
    guint espera;
    documento *d;
    foto_edicion *foto;
    kv_doc *pdf;
    kv_teselas *teselas;
} fondo;

static void renovar_fondo(ventana *v);
static void soltar_fondo(gpointer datos);

static void preparar_fondo(documento *d, gpointer datos) {
    fondo *f = datos;
    if (f->foto->aspecto) {
        kv_err e;
        f->pdf = abrir_foto(d, f->foto, &e);
        if (!f->pdf) return;
        /* La primera consulta puede leer el PDF. Prepararla en este hilo
         * para poder aplicar el estado más reciente al entregar el fondo. */
        kv_capa *lista = NULL;
        int n = kv_doc_capas(f->pdf, &lista);
        kv_capas_liberar(lista, n);
    }
    kv_plataforma p = plataforma_cairo(d->avisos);
    f->teselas = kv_teselas_nuevas(f->pdf ? f->pdf : d->pdf, &p, 96*MIB);
}

void cambiar_capa_fondo(documento *d, int id, bool encendida) {
    kv_doc *copias[] = {d->fondo, d->relevo ? d->relevo->pdf : NULL};
    for (guint i = 0; i < G_N_ELEMENTS(copias); i++) {
        if (!copias[i]) continue;
        if (id) kv_doc_capa_poner(copias[i], id, encendida);
        else kv_doc_capas_reponer(copias[i]);
    }
}

void descartar_relevo(documento *d) {
    fondo *f = d->relevo;
    if (!f) return;
    if (f->espera) g_source_remove(f->espera);
    d->relevo = NULL;
    d->preparando_fondo = false;
    soltar_fondo(f);
}

static void cambiar_fondo(ventana *v) {
    documento *d = v->doc;
    fondo *f = d->relevo;
    kv_doc *viejo = d->fondo;
    kv_teselas *anteriores = d->teselas;
    d->fondo = f->pdf;
    d->teselas = f->teselas;
    f->pdf = viejo;
    f->teselas = anteriores;
    d->aspecto_visible = d->aspecto;
    descartar_relevo(d);
    gtk_widget_queue_draw(v->miniaturas);
}

static gboolean agotar_espera(gpointer datos) {
    ventana *v = datos;
    v->doc->relevo->espera = 0;
    cambiar_fondo(v);
    gtk_widget_queue_draw(v->hoja);
    return G_SOURCE_REMOVE;
}

int piezas_relevo(ventana *v, const kv_fotograma *f, kv_pieza *p, int tope) {
    fondo *siguiente = v->doc->relevo;
    int n = kv_teselas_fotograma(siguiente->teselas, f, p, tope);
    if (!cubre_vista(f, p, n)) return -1;
    cambiar_fondo(v);
    return n;
}

static void presentar_fondo(ventana *v, documento *d, gpointer datos) {
    fondo *f = datos;
    d->preparando_fondo = false;
    if (f->foto->aspecto != d->aspecto) { renovar_fondo(v); return; }
    GArray *estado = tomar_visibilidad(d);
    bool listo = f->teselas && (!f->pdf || aplicar_visibilidad(f->pdf, estado));
    if (estado) g_array_unref(estado);
    if (!listo) {
        aviso(v, "No se pudo actualizar la vista de las anotaciones. Los cambios siguen en el historial.");
        return;
    }
    /* Solo durante el relevo conviven dos juegos de teselas. Una ventana
     * oculta o una página que el motor no consiga dibujar no deben retener
     * el anterior indefinidamente ni impedir ver los cambios siguientes. */
    d->preparando_fondo = true;
    d->relevo = f;
    f->refs++;
    f->espera = g_timeout_add(600, agotar_espera, v);
    /* No esperar al próximo ciclo del compositor para pedir la primera
     * imagen. Dejar las páginas de alrededor para el pintado ordinario. */
    kv_hoja hojas[64];
    int visibles = 0;
    kv_vista_fotograma(d->vista, 0, v->vy, hojas, G_N_ELEMENTS(hojas), &visibles);
    kv_fotograma actual = {.hojas=hojas, .n=visibles, .n_visibles=visibles,
                           .ventana_w=v->ancho, .ventana_h=v->alto, .giro=kv_vista_giro_actual(d->vista),
                           .tema=d->tema, .velocidad=v->vy, .en_gesto=v->en_gesto};
    kv_teselas_fotograma(f->teselas, &actual, NULL, 0);
    gtk_widget_queue_draw(v->hoja);
}

static void retirar_fondo(documento *d, gpointer datos) {
    (void)d;
    fondo *f = datos;
    if (f->teselas) kv_teselas_liberar(f->teselas);
    if (f->pdf) kv_doc_cerrar(f->pdf);
    soltar_foto(f->foto);
    g_free(f);
}

static void soltar_fondo(gpointer datos) {
    fondo *f = datos;
    if (--f->refs) return;
    /* Retener d y su buzón hasta que los hilos del fondo viejo salgan. */
    retirar_teselas(f->d, f, retirar_fondo);
}

static void renovar_fondo(ventana *v) {
    documento *d = v->doc;
    if (d->relevo && d->relevo->foto->aspecto != d->aspecto) descartar_relevo(d);
    if (d->preparando_fondo || d->aspecto_visible == d->aspecto) return;
    fondo *f = g_new0(fondo, 1);
    f->refs = 1;
    f->d = d;
    f->foto = g_new0(foto_edicion, 1);
    f->foto->apuntes = compartir(d->apuntes, true);
    f->foto->aspecto = d->aspecto;
    d->preparando_fondo = true;
    tarea(v, d, f, preparar_fondo, presentar_fondo, soltar_fondo);
}

void antes_de_editar(documento *d) {
    vaciar(&d->rehacer);
    g_queue_push_head(&d->deshacer, tomar_foto(d));
    if (d->deshacer.length > 100) soltar_foto(g_queue_pop_tail(&d->deshacer));
}

void terminar_edicion(ventana *v, bool cambia_fondo) {
    documento *d = v->doc;
    bool vacio = (!d->cambios || !g_hash_table_size(d->cambios)) && (!d->apuntes || !d->apuntes->len);
    d->revision = vacio ? 0 : ++d->secuencia;
    if (cambia_fondo) d->aspecto = d->revision;
    renovar_fondo(v);
    actualizar_estado(v);
}

void deshacer_edicion(ventana *v, bool rehacer) {
    documento *d = v->doc;
    if (!d || preparando_anotacion(v)) return;
    GQueue *de = rehacer ? &d->rehacer : &d->deshacer;
    GQueue *a = rehacer ? &d->deshacer : &d->rehacer;
    foto_edicion *f = g_queue_pop_head(de);
    if (!f) { aviso(v, rehacer ? "Nada que rehacer." : "Nada que deshacer."); return; }
    foto_edicion *actual = g_new(foto_edicion, 1);
    *actual = (foto_edicion){d->revision, d->aspecto, d->revision_campos, d->cambios, d->apuntes};
    g_queue_push_head(a, actual);
    d->revision = f->revision;
    d->aspecto = f->aspecto;
    d->cambios = f->campos;
    d->apuntes = f->apuntes;
    d->revision_campos = f->revision_campos;
    g_free(f);
    if (actual->revision_campos != d->revision_campos) recalcular(v);
    renovar_fondo(v);
    actualizar_estado(v);
    anunciar(v->hoja, rehacer ? "Cambio rehecho" : "Cambio deshecho");
}

static void *duplicar(const void *src, int n, gsize tam) {
    if (!src || n <= 0) return NULL;
    void *p = g_malloc_n((gsize)n, tam);
    memcpy(p, src, (gsize)n*tam);
    return p;
}

static void abarcar(kv_rect *c, float x, float y) {
    c->x0 = fminf(c->x0, x); c->x1 = fmaxf(c->x1, x);
    c->y0 = fminf(c->y0, y); c->y1 = fmaxf(c->y1, y);
}

static kv_punto *copiar_tinta(const kv_punto *p, int n, kv_rect origen, const kv_rect *destino) {
    kv_punto *r = duplicar(p, n, sizeof(kv_punto));
    if (r && destino) {
        float dx = destino->x0-origen.x0, dy = destino->y0-origen.y0;
        for (int i = 0; i < n; i++) { r[i].x += dx; r[i].y += dy; }
    }
    return r;
}

static apunte *nuevo(ventana *v, const kv_nota_nueva *q, int id, const kv_rect *destino, imagen_nota *imagen) {
    if (q->clase == KV_NOTA_SELLO && !imagen) return NULL;
    kv_nota_renglones *renglones = NULL;
    if (q->clase == KV_NOTA_TEXTO) {
        const char *error = disponer_texto(v->doc->pdf, q, true, &renglones);
        if (error) { aviso(v, error); return NULL; }
    }
    apunte *a = g_new0(apunte, 1);
    a->refs = 1;
    a->id = id;
    kv_nota_nueva *n = &a->nueva;
    *n = *q;
    a->imagen = retener_imagen(imagen);
    n->imagen = imagen ? &imagen->original : NULL;
    a->renglones = renglones;
    if (renglones) n->caja = renglones->caja;
    n->texto = g_strdup(q->texto);
    n->autor = g_strdup(q->autor);
    n->cuadros = duplicar(q->cuadros, q->n_cuadros, sizeof(kv_cuad));
    n->puntos = copiar_tinta(q->puntos, q->n_puntos, q->caja, destino);
    n->tramos = duplicar(q->tramos, q->n_tramos, sizeof(int));
    kv_rect *c = &n->caja;
    if (n->n_cuadros) {
        *c = (kv_rect){G_MAXFLOAT, G_MAXFLOAT, -G_MAXFLOAT, -G_MAXFLOAT};
        for (int i = 0; i < n->n_cuadros; i++)
            for (int j = 0; j < 4; j++) abarcar(c, n->cuadros[i].x[j], n->cuadros[i].y[j]);
    } else if (n->n_puntos) {
        *c = (kv_rect){G_MAXFLOAT, G_MAXFLOAT, -G_MAXFLOAT, -G_MAXFLOAT};
        for (int i = 0; i < n->n_puntos; i++) abarcar(c, n->puntos[i].x, n->puntos[i].y);
        float margen = fmaxf(2, n->grosor/2);
        c->x0 -= margen; c->x1 += margen; c->y0 -= margen; c->y1 += margen;
    } else if (n->clase == KV_NOTA_ICONO) {
        c->x1 = c->x0+24;
        c->y1 = c->y0+24;
    }
    return a;
}

static void agregar_lote(ventana *v, const kv_nota_nueva *notas, int n, imagen_nota *imagen) {
    if (!notas || n <= 0 || !permite_editar(v)) return;
    documento *d = v->doc;
    GPtrArray *lote = g_ptr_array_new_with_free_func(soltar_apunte);
    for (int i = 0; i < n; i++) {
        apunte *a = nuevo(v, notas+i, --d->id_apunte, NULL, imagen);
        if (!a) { g_ptr_array_unref(lote); return; }
        g_ptr_array_add(lote, a);
    }
    antes_de_editar(d);
    if (!d->apuntes) d->apuntes = lote;
    else {
        for (guint i = 0; i < lote->len; i++) g_ptr_array_add(d->apuntes, g_ptr_array_index(lote, i));
        g_ptr_array_set_free_func(lote, NULL);
        g_ptr_array_unref(lote);
    }
    terminar_edicion(v, false);
}

void agregar_notas(ventana *v, const kv_nota_nueva *notas, int n) {
    agregar_lote(v, notas, n, NULL);
}

void agregar_sello(ventana *v, int pagina, kv_rect caja, imagen_nota *imagen) {
    kv_nota_nueva q = {.pagina=pagina, .clase=KV_NOTA_SELLO, .caja=caja, .opacidad=1};
    agregar_lote(v, &q, 1, imagen);
}

void agregar_nota(ventana *v, const kv_nota_nueva *nota) {
    agregar_notas(v, nota, 1);
}

/* Cada anotación del PDF figura a lo sumo una vez en la edición incremental.
 * Las que se añaden y se borran antes de guardar no llegan al fichero. */
static bool cambiar_nota(ventana *v, int pagina, int id, const char *texto, int color, bool borrar,
                         const kv_rect *destino) {
    if (!id || !permite_editar(v)) return false;
    documento *d = v->doc;
    if (!d->apuntes) d->apuntes = g_ptr_array_new_with_free_func(soltar_apunte);
    guint i = 0;
    apunte *anterior = NULL;
    for (; i < d->apuntes->len; i++) {
        apunte *a = g_ptr_array_index(d->apuntes, i);
        if (a->id == id && (id < 0 || a->cambio.pagina == pagina)) { anterior = a; break; }
    }
    if (id < 0 && !anterior) return false;
    apunte *a = NULL;
    if (id < 0) {
        if (!borrar) {
            kv_nota_nueva q = anterior->nueva;
            if (texto) q.texto = texto;
            if (color >= 0) q.color = color;
            if (destino && q.clase != KV_NOTA_TRAZO) q.caja = *destino;
            a = nuevo(v, &q, id, destino, anterior->imagen);
            if (!a) return false;
        }
    } else {
        const kv_nota_cambio *antes = anterior ? &anterior->cambio : NULL;
        a = g_new0(apunte, 1);
        a->refs = 1;
        a->id = id;
        a->cambio = (kv_nota_cambio){.pagina=pagina, .id=id, .borrar=borrar,
                                    .color=color >= 0 || !antes ? color : antes->color,
                                    .texto=g_strdup(texto || !antes ? texto : antes->texto)};
        if (!destino && antes) destino = antes->caja;
        if (destino && !borrar) {
            a->destino = *destino;
            a->cambio.caja = &a->destino;
        }
    }
    antes_de_editar(d);
    if (anterior) g_ptr_array_remove_index(d->apuntes, i);
    if (a) g_ptr_array_insert(d->apuntes, (gint)i, a);
    terminar_edicion(v, id > 0);
    return true;
}

void modificar_nota(ventana *v, int pagina, int id, const char *texto, int color, bool borrar) {
    cambiar_nota(v, pagina, id, texto, color, borrar, NULL);
}

bool mover_nota(ventana *v, int pagina, int id, kv_rect caja) {
    return cambiar_nota(v, pagina, id, NULL, -1, false, &caja);
}

/* La capa posee las notas originales. La lista derivada solo contiene
 * referencias y se usa en la interfaz hasta que vuelva a cambiar la revisión. */
int notas_pagina(documento *d, capa *c, const kv_nota **notas) {
    if (!d->apuntes || !d->apuntes->len) {
        *notas = c->notas;
        return c->n_notas;
    }
    if (!c->notas_visibles) c->notas_visibles = g_array_new(FALSE, FALSE, sizeof(kv_nota));
    GArray *lista = c->notas_visibles;
    if (c->revision_notas != d->revision) {
        g_array_set_size(lista, 0);
        if (c->tinta_movida) g_ptr_array_set_size(c->tinta_movida, 0);
        if (c->n_notas) g_array_append_vals(lista, c->notas, c->n_notas);
        for (guint i = 0; i < d->apuntes->len; i++) {
            const apunte *a = g_ptr_array_index(d->apuntes, i);
            if (a->id < 0) {
                const kv_nota_nueva *q = &a->nueva;
                if (q->pagina != c->pagina) continue;
                kv_nota n = {.caja=q->caja, .clase=q->clase, .id=a->id,
                             .color=a->imagen ? -1 : q->color, .recolorea=!a->imagen,
                             .opacidad=q->opacidad, .autor=(char *)q->autor, .texto=(char *)q->texto,
                             .cuadros=(kv_cuad *)q->cuadros, .n_cuadros=q->n_cuadros,
                             .puntos=(kv_punto *)q->puntos, .tramos=(int *)q->tramos,
                             .n_puntos=q->n_puntos, .n_tramos=q->n_tramos, .grosor=q->grosor};
                g_array_append_val(lista, n);
            } else if (a->cambio.pagina == c->pagina) {
                for (guint j = lista->len; j > 0; j--) {
                    kv_nota *n = &g_array_index(lista, kv_nota, j-1);
                    if (n->id != a->id) continue;
                    if (a->cambio.borrar) { g_array_remove_index(lista, j-1); continue; }
                    if (a->cambio.texto) n->texto = (char *)a->cambio.texto;
                    if (a->cambio.color >= 0) n->color = a->cambio.color;
                    if (a->cambio.caja) {
                        /* El historial solo guarda la caja. Reconstruir los puntos
                         * para el ratón una vez por revisión y solo si se ve. */
                        if (n->puntos && n->n_puntos) {
                            if (!c->tinta_movida) c->tinta_movida = g_ptr_array_new_with_free_func(g_free);
                            n->puntos = copiar_tinta(n->puntos, n->n_puntos, n->caja, a->cambio.caja);
                            g_ptr_array_add(c->tinta_movida, n->puntos);
                        }
                        n->caja = *a->cambio.caja;
                    }
                }
            }
        }
        c->revision_notas = d->revision;
    }
    *notas = (const kv_nota *)lista->data;
    return (int)lista->len;
}

/* Un comentario de varias líneas no ocupa los espacios entre sus cuadros.
 * Tampoco se debe interceptar un clic en el hueco de un trazo en forma de U. */
static bool dentro_cuadro(const kv_cuad *q, float x, float y) {
    int signo = 0;
    for (int i = 0; i < 4; i++) {
        int j = (i+1)%4;
        double p = (q->x[j]-q->x[i])*(double)(y-q->y[i]) - (q->y[j]-q->y[i])*(double)(x-q->x[i]);
        if (!p) continue;
        int s = p > 0 ? 1 : -1;
        if (signo && signo != s) return false;
        signo = s;
    }
    return signo != 0;
}

static bool cerca_segmento(kv_punto a, kv_punto b, float x, float y, double r) {
    double dx = b.x-a.x, dy = b.y-a.y, l2 = dx*dx+dy*dy;
    double t = l2 ? CLAMP(((x-a.x)*dx+(y-a.y)*dy)/l2, 0., 1.) : 0.;
    double u = x-a.x-t*dx, v = y-a.y-t*dy;
    return u*u+v*v <= r*r;
}

bool sobre_nota(const kv_nota *n, float x, float y, float margen) {
    kv_rect c = n->caja;
    if (c.x1 <= c.x0 || c.y1 <= c.y0) return false;
    bool tinta = n->puntos && n->n_puntos > 0;
    float r = tinta ? margen+n->grosor/2 : 0;
    if (x < c.x0-r || x > c.x1+r || y < c.y0-r || y > c.y1+r) return false;
    if (n->cuadros && n->n_cuadros > 0) {
        for (int i = 0; i < n->n_cuadros; i++)
            if (dentro_cuadro(n->cuadros+i, x, y)) return true;
        return false;
    }
    if (!tinta) return true;
    int k = 0;
    for (int i = 0; i < MAX(1, n->n_tramos); i++) {
        int cuantos = n->n_tramos && n->tramos ? n->tramos[i] : n->n_puntos;
        if (cuantos <= 0 || cuantos > n->n_puntos-k) break;
        int fin = k+cuantos;
        kv_punto a = n->puntos[k];
        for (; k < fin; k++) {
            kv_punto b = n->puntos[k];
            if (cerca_segmento(a, b, x, y, r)) return true;
            a = b;
        }
    }
    return false;
}

static void tinta(cairo_t *cr, const kv_punto *p, int n, double grosor) {
    if (n <= 0) return;
    cairo_set_line_width(cr, grosor);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, p->x, p->y);
    for (int i = 0; i < n; i++) cairo_line_to(cr, p[i].x, p[i].y);
}

static void color_nota(cairo_t *cr, int rgb, double opacidad) {
    cairo_set_source_rgba(cr, ((rgb>>16)&255)/255., ((rgb>>8)&255)/255., (rgb&255)/255., opacidad);
}

void dibujar_sellos(documento *d, int pagina, cairo_t *cr) {
    for (guint i = 0; d->apuntes && i < d->apuntes->len; i++) {
        const apunte *a = g_ptr_array_index(d->apuntes, i);
        if (a->imagen && a->nueva.pagina == pagina)
            pintar_imagen(cr, a->imagen, a->nueva.caja, 1.);
    }
}

void dibujar_apuntes(ventana *v, int pagina, cairo_t *cr, double unidad) {
    documento *d = v->doc;
    double x0, y0, x1, y1;
    cairo_clip_extents(cr, &x0, &y0, &x1, &y1);
    for (guint i = 0; d->apuntes && i < d->apuntes->len; i++) {
        const apunte *a = g_ptr_array_index(d->apuntes, i);
        const kv_nota_nueva *q = &a->nueva;
        if (a->id >= 0 || q->pagina != pagina || q->clase == KV_NOTA_ICONO || a->imagen) continue;
        if (q->caja.x0 > x1 || q->caja.x1 < x0 || q->caja.y0 > y1 || q->caja.y1 < y0) continue;
        cairo_save(cr);
        color_nota(cr, q->color, q->opacidad > 0 ? q->opacidad : 1.);
        if (q->clase == KV_NOTA_TRAZO) {
            for (int j = 0, k = 0; j < MAX(1, q->n_tramos); j++) {
                int n = q->n_tramos ? q->tramos[j] : q->n_puntos;
                if (n <= 0 || n > q->n_puntos-k) break;
                tinta(cr, q->puntos+k, n, q->grosor > 0 ? q->grosor : 1.);
                k += n;
            }
            cairo_stroke(cr);
        } else if (q->clase == KV_NOTA_TEXTO) {
            dibujar_renglones(cr, a->renglones, q->cuerpo);
        } else if (q->clase == KV_NOTA_RESALTADO) {
            cairo_set_operator(cr, d->tema == KV_OSCURO ? CAIRO_OPERATOR_SCREEN : CAIRO_OPERATOR_MULTIPLY);
            for (int j = 0; j < q->n_cuadros; j++) {
                const kv_cuad *c = &q->cuadros[j];
                cairo_move_to(cr, c->x[0], c->y[0]);
                for (int k = 1; k < 4; k++) cairo_line_to(cr, c->x[k], c->y[k]);
                cairo_close_path(cr);
            }
            cairo_fill(cr);
        } else {
            double t = q->clase == KV_NOTA_TACHADO ? .5 : .94;
            for (int j = 0; j < q->n_cuadros; j++) {
                const kv_cuad *c = &q->cuadros[j];
                double h = hypot(c->x[3]-c->x[0], c->y[3]-c->y[0]);
                cairo_set_line_width(cr, MAX(unidad, h*.07));
                cairo_move_to(cr, (1-t)*c->x[0]+t*c->x[3], (1-t)*c->y[0]+t*c->y[3]);
                cairo_line_to(cr, (1-t)*c->x[1]+t*c->x[2], (1-t)*c->y[1]+t*c->y[2]);
                cairo_stroke(cr);
            }
        }
        cairo_restore(cr);
    }
    if (v->notas.trazo && v->notas.pagina == pagina) {
        cairo_save(cr);
        color_nota(cr, v->notas.colores[KV_NOTA_TRAZO], 1.);
        tinta(cr, (const kv_punto *)v->notas.trazo->data, (int)v->notas.trazo->len, GROSOR_LAPIZ);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
}
