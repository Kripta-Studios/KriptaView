/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que se recuerda de cada documento: por dónde se iba, cómo se veía y su portada. Los marcadores siguen en sus propios
 * ficheros. La lista se lee una vez, en el hilo que la necesite primero, y se escribe siempre fuera del hilo de GTK. */
#include "lector.h"
#include "kv_hilo.h"
#include <glib/gstdio.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

enum { VISIBLES = 100, GUARDADOS = 1000, ANCHO_PORTADA = 240 };

static GMutex mu, mu_fichero;
static GPtrArray *lista; /* el último abierto, primero */
static bool nueva;       /* no había fichero: es la primera vez que se usa esta versión */
static bool intocable;   /* hay uno que no se entiende ni se ha podido apartar: no se escribe encima */
static guint version, escrita;
static gint escribiendo;

void soltar_reciente(gpointer datos) {
    reciente *r = datos;
    if (!r) return;
    g_free(r->ruta);
    g_free(r->nombre);
    g_free(r);
}

static reciente *copiar(const reciente *r) {
    reciente *q = g_new(reciente, 1);
    *q = *r;
    q->ruta = g_strdup(r->ruta);
    q->nombre = g_strdup(r->nombre);
    return q;
}

static char *fichero(void) {
    return g_build_filename(g_get_user_data_dir(), "kriptaview", "recientes.ini", NULL);
}

static char *identidad(const char *ruta) {
    return g_compute_checksum_for_string(G_CHECKSUM_SHA256, ruta, -1);
}

char *ruta_portada(const char *ruta) {
    char *id = identidad(ruta), *nombre = g_strconcat(id, ".png", NULL);
    char *s = g_build_filename(g_get_user_cache_dir(), "kriptaview", "portadas", nombre, NULL);
    g_free(nombre);
    g_free(id);
    return s;
}

/* Con lo que quede de una que se cortó a medio escribir. */
static void borrar_portada(const char *ruta) {
    char *s = ruta_portada(ruta), *carpeta = g_path_get_dirname(s), *nombre = g_path_get_basename(s);
    g_unlink(s);
    GDir *d = g_dir_open(carpeta, 0, NULL);
    for (const char *otro; d && (otro = g_dir_read_name(d));) {
        if (!g_str_has_prefix(otro, nombre)) continue;
        char *resto = g_build_filename(carpeta, otro, NULL);
        g_unlink(resto);
        g_free(resto);
    }
    if (d) g_dir_close(d);
    g_free(nombre);
    g_free(carpeta);
    g_free(s);
}

static int entero(GKeyFile *f, const char *grupo, const char *clave, int minimo, int maximo) {
    int x = g_key_file_get_integer(f, grupo, clave, NULL);
    return CLAMP(x, minimo, maximo);
}

static double decimal(GKeyFile *f, const char *grupo, const char *clave, double minimo, double maximo) {
    double x = g_key_file_get_double(f, grupo, clave, NULL);
    return isfinite(x) ? CLAMP(x, minimo, maximo) : 0;
}

/* Con el cerrojo echado. Un fichero dañado o de otra versión no impide abrir nada: se toma lo que se entienda. */
static void leer(void) {
    if (lista) return;
    lista = g_ptr_array_new_with_free_func(soltar_reciente);
    char *ruta = fichero();
    GKeyFile *f = g_key_file_new();
    GError *error = NULL;
    nueva = !g_key_file_load_from_file(f, ruta, G_KEY_FILE_NONE, &error);
    if (nueva && !g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
        /* Se aparta, por si alguien puede recuperar algo de él, y se empieza otro. */
        char *aparte = g_strconcat(ruta, ".aparte", NULL); /* solo la última: también dice qué se ha leído */
        intocable = g_rename(ruta, aparte) != 0;
        g_printerr("No se pudo leer la lista de documentos recientes. Se empieza otra.\n"); /* sin el motivo: cita la línea */
        g_free(aparte);
    }
    g_clear_error(&error);
    char **grupos = g_key_file_get_groups(f, NULL);
    for (char **g = grupos; *g && lista->len < GUARDADOS; g++) {
        char *uri = g_key_file_get_string(f, *g, "uri", NULL);
        char *camino = uri ? g_filename_from_uri(uri, NULL, NULL) : NULL;
        g_free(uri);
        if (!camino) continue;
        reciente *r = g_new0(reciente, 1);
        r->ruta = camino;
        r->nombre = g_filename_display_basename(camino);
        r->tam = g_key_file_get_int64(f, *g, "tamano", NULL);
        r->fecha = g_key_file_get_int64(f, *g, "fecha", NULL);
        r->paginas = entero(f, *g, "paginas", 0, G_MAXINT);
        r->pagina = entero(f, *g, "pagina", 0, G_MAXINT);
        r->x = (float)decimal(f, *g, "lado", -1e6, 1e6);
        r->y = (float)decimal(f, *g, "altura", -1e6, 1e6);
        r->zoom = (float)decimal(f, *g, "zoom", 0, 1000);
        r->ajuste = (kv_ajuste)entero(f, *g, "ajuste", KV_LIBRE, KV_AJUSTE_AUTO);
        r->giro = entero(f, *g, "giro", 0, 270)/90*90;
        r->modo = (kv_modo)entero(f, *g, "modo", KV_CONTINUO, KV_PAGINA);
        r->columnas = entero(f, *g, "columnas", 0, 2);
        r->portada = g_key_file_get_boolean(f, *g, "portada", NULL);
        r->visible = g_key_file_get_boolean(f, *g, "visible", NULL);
        g_ptr_array_add(lista, r);
    }
    g_strfreev(grupos);
    g_key_file_unref(f);
    g_free(ruta);
}

static GKeyFile *componer(void) {
    GKeyFile *f = g_key_file_new();
    for (guint i = 0; i < lista->len; i++) {
        const reciente *r = g_ptr_array_index(lista, i);
        char *uri = g_filename_to_uri(r->ruta, NULL, NULL);
        if (!uri) continue;
        char *g = identidad(r->ruta);
        g_key_file_set_string(f, g, "uri", uri);
        g_key_file_set_int64(f, g, "tamano", r->tam);
        g_key_file_set_int64(f, g, "fecha", r->fecha);
        g_key_file_set_integer(f, g, "paginas", r->paginas);
        g_key_file_set_integer(f, g, "pagina", r->pagina);
        g_key_file_set_double(f, g, "lado", (double)r->x);
        g_key_file_set_double(f, g, "altura", (double)r->y);
        g_key_file_set_double(f, g, "zoom", (double)r->zoom);
        g_key_file_set_integer(f, g, "ajuste", r->ajuste);
        g_key_file_set_integer(f, g, "giro", r->giro);
        g_key_file_set_integer(f, g, "modo", r->modo);
        g_key_file_set_integer(f, g, "columnas", r->columnas);
        g_key_file_set_boolean(f, g, "portada", r->portada);
        g_key_file_set_boolean(f, g, "visible", r->visible);
        g_free(g);
        g_free(uri);
    }
    return f;
}

/* Cada pasada escribe lo último que haya. Si mientras tanto cambia algo, da otra. */
static void escribir(documento *d, gpointer datos) {
    (void)d; (void)datos;
    g_mutex_lock(&mu_fichero);
    for (;;) {
        g_mutex_lock(&mu);
        guint esta = version;
        bool falta = lista && !intocable && esta != escrita;
        GKeyFile *f = falta ? componer() : NULL;
        if (!falta) g_atomic_int_set(&escribiendo, 0);
        g_mutex_unlock(&mu);
        if (!falta) break;
        char *ruta = fichero(), *carpeta = g_path_get_dirname(ruta);
        if (g_mkdir_with_parents(carpeta, 0700) || !g_key_file_save_to_file(f, ruta, NULL))
            g_printerr("No se pudo guardar la lista de documentos recientes.\n");
        g_key_file_unref(f);
        g_free(carpeta);
        g_free(ruta);
        g_mutex_lock(&mu);
        escrita = esta;
        g_mutex_unlock(&mu);
    }
    g_mutex_unlock(&mu_fichero);
}

static void encargar_escritura(void) {
    if (g_atomic_int_compare_and_exchange(&escribiendo, 0, 1)) tarea(NULL, NULL, NULL, escribir, NULL, NULL);
}

/* El mismo documento es el que está en el mismo sitio o, si se ha movido, el que se llama y ocupa igual. */
static int posicion(const char *ruta, const char *nombre, gint64 tam) {
    int parecido = -1;
    for (guint i = 0; i < lista->len; i++) {
        const reciente *r = g_ptr_array_index(lista, i);
        if (!strcmp(r->ruta, ruta)) return (int)i;
        if (parecido < 0 && nombre && tam > 0 && r->tam == tam && !g_strcmp0(r->nombre, nombre)) parecido = (int)i;
    }
    return parecido;
}

reciente *buscar_reciente(const char *ruta, gint64 tam) {
    char *nombre = g_filename_display_basename(ruta);
    g_mutex_lock(&mu);
    leer();
    int i = posicion(ruta, nombre, tam);
    reciente *r = i < 0 ? NULL : copiar(g_ptr_array_index(lista, i));
    g_mutex_unlock(&mu);
    g_free(nombre);
    return r;
}

/* `r` pasa a la lista, delante si se acaba de abrir. `antes`: dónde estaba el mismo documento, si ya no está allí. */
void poner_reciente(reciente *r, const char *antes, bool delante) {
    g_mutex_lock(&mu);
    leer();
    int i = posicion(r->ruta, NULL, 0);
    guint sitio = delante || i < 0 ? 0 : (guint)i;
    /* Si se ha quitado de la lista mientras seguía abierto, solo vuelve a ella abriéndolo otra vez. */
    if (i >= 0 && !delante) r->visible = ((const reciente *)g_ptr_array_index(lista, i))->visible;
    if (i >= 0) g_ptr_array_remove_index(lista, (guint)i);
    g_ptr_array_insert(lista, (int)sitio, r);
    int viejo = antes ? posicion(antes, NULL, 0) : -1;
    if (viejo >= 0 && strcmp(antes, r->ruta)) g_ptr_array_remove_index(lista, (guint)viejo);
    while (lista->len > GUARDADOS) {
        borrar_portada(((const reciente *)g_ptr_array_index(lista, lista->len-1))->ruta);
        g_ptr_array_set_size(lista, (int)lista->len-1);
    }
    version++;
    g_mutex_unlock(&mu);
    encargar_escritura();
}

/* Se conserva por dónde se iba, por si se vuelve a abrir. */
void quitar_reciente(const char *ruta) {
    g_mutex_lock(&mu);
    leer();
    int i = posicion(ruta, NULL, 0);
    if (i >= 0) {
        reciente *r = g_ptr_array_index(lista, i);
        r->visible = false;
        version++;
    }
    g_mutex_unlock(&mu);
    borrar_portada(ruta);
    encargar_escritura();
}

GPtrArray *recientes_visibles(void) {
    GPtrArray *v = g_ptr_array_new_with_free_func(soltar_reciente);
    g_mutex_lock(&mu);
    leer();
    for (guint i = 0; i < lista->len && v->len < VISIBLES; i++) {
        const reciente *r = g_ptr_array_index(lista, i);
        if (r->visible) g_ptr_array_add(v, copiar(r));
    }
    g_mutex_unlock(&mu);
    return v;
}

/* Las versiones anteriores solo usaban la lista del escritorio. Se toma una vez, para no empezar de cero. */
void heredar_recientes(GPtrArray *antiguos) {
    g_mutex_lock(&mu);
    leer();
    bool toca = nueva && antiguos->len;
    for (guint i = 0; toca && i < antiguos->len; i++) {
        const reciente *r = g_ptr_array_index(antiguos, i);
        if (posicion(r->ruta, NULL, 0) < 0) g_ptr_array_add(lista, copiar(r));
    }
    if (toca) version++;
    nueva = false;
    g_mutex_unlock(&mu);
    if (toca) encargar_escritura();
}

bool falta_heredar(void) {
    g_mutex_lock(&mu);
    leer();
    bool si = nueva;
    g_mutex_unlock(&mu);
    return si;
}

/* Para las pruebas: olvidar la copia en memoria cuando ya no quede nada por escribir. */
void olvidar_recientes(void) {
    g_mutex_lock(&mu_fichero);
    g_mutex_lock(&mu);
    g_clear_pointer(&lista, g_ptr_array_unref);
    nueva = intocable = false;
    escrita = version;
    g_mutex_unlock(&mu);
    g_mutex_unlock(&mu_fichero);
}

void apuntar_lectura(ventana *v, bool recien_abierto) {
    documento *d = v->doc;
    if (v->apunte_id) g_source_remove(v->apunte_id);
    v->apunte_id = 0;
    if (!d || !d->vista || d->version_firmada || !d->apuntable) return;
    kv_vista *a = d->vista;
    kv_modo modo = v->presentacion ? v->modo_antes : d->modo;
    reciente *r = g_new0(reciente, 1);
    r->ruta = g_strdup(d->ruta);
    r->nombre = g_filename_display_basename(d->ruta);
    r->tam = d->huella.tam;
    r->fecha = recien_abierto || !d->abierto_en ? g_get_real_time()/G_USEC_PER_SEC : d->abierto_en;
    d->abierto_en = r->fecha;
    r->paginas = d->paginas;
    r->pagina = kv_vista_pagina(a);
    /* El punto que queda arriba, en la medida de la página en curso. Puede caer fuera de ella, en la anterior. */
    cairo_matrix_t m;
    double x = v->ancho/2., y = 0;
    if (!v->presentacion && matriz_pagina(a, r->pagina, &m) && cairo_matrix_invert(&m) == CAIRO_STATUS_SUCCESS) {
        cairo_matrix_transform_point(&m, &x, &y);
        r->x = (float)x;
        r->y = (float)y;
    }
    r->ajuste = v->presentacion ? v->ajuste_antes : kv_vista_ajuste_actual(a);
    if (r->ajuste == KV_LIBRE) r->zoom = v->presentacion ? v->zoom_antes : kv_vista_zoom_actual(a);
    r->giro = kv_vista_giro_actual(a);
    r->modo = modo;
    r->columnas = d->doble ? 2 : 1;
    r->portada = d->portada;
    r->visible = true;
    char *antes = recien_abierto ? g_steal_pointer(&d->ruta_antes) : NULL;
    poner_reciente(r, antes, recien_abierto);
    if (antes) borrar_portada(antes);
    g_free(antes);
    if (recien_abierto) en_los_inicios(v, cargar_recientes);
}

/* El mismo punto de la página queda arriba, aunque la ventana tenga ahora otro tamaño. */
void retomar_lectura(ventana *v, const reciente *r) {
    documento *d = v->doc;
    kv_vista *a = d->vista;
    int p = CLAMP(r->pagina, 0, d->paginas-1);
    kv_vista_giro(a, r->giro);
    if (r->ajuste != KV_LIBRE) kv_vista_ajustar(a, r->ajuste);
    else if (r->zoom > 0) kv_vista_zoom(a, r->zoom, v->ancho/2.f, 0);
    kv_vista_ir_pagina(a, p);
    if (p != r->pagina || (r->x == 0 && r->y == 0)) return;
    double x, y;
    kv_vista_a_pantalla(a, p, r->x, r->y, &x, &y);
    kv_vista_desplazar(a, r->ajuste == KV_LIBRE ? x-v->ancho/2. : 0, y, NULL, NULL);
}

static gboolean al_descansar(gpointer datos) {
    ventana *v = datos;
    v->apunte_id = 0;
    apuntar_lectura(v, false);
    return G_SOURCE_REMOVE;
}

/* Si la sesión se corta, se pierden como mucho los últimos segundos de lectura. */
void prever_apunte(ventana *v) {
    if (!v->apunte_id && v->doc && v->doc->apuntable) v->apunte_id = g_timeout_add_seconds(8, al_descansar, v);
}

typedef struct retrato {
    kv_doc *pdf;
    const char *documento;
    char *ruta;
} retrato;

/* Con el cerrojo, para que no llegue después de haberlo quitado de la lista. */
static bool colgar_portada(const retrato *t, const char *parcial) {
    g_mutex_lock(&mu);
    leer();
    int i = posicion(t->documento, NULL, 0);
    bool bien = i >= 0 && ((const reciente *)g_ptr_array_index(lista, i))->visible && !g_rename(parcial, t->ruta);
    g_mutex_unlock(&mu);
    return bien;
}

static void *retratar(void *datos) {
    retrato *t = datos;
    float w, h;
    kv_doc_tam(t->pdf, 0, &w, &h);
    int alto = (int)lround(ANCHO_PORTADA*(double)h/(double)w);
    alto = CLAMP(alto, 80, 480);
    kv_pintar p = {.ancho=ANCHO_PORTADA, .alto=MAX(1, (int)lround(ANCHO_PORTADA*(double)h/(double)w)),
                   .w=ANCHO_PORTADA, .h=alto, .pixel=KV_BGRA, .tema=KV_CLARO, .hilos=2, .prisa=KV_PORTADA};
    p.h = MIN(alto, p.alto);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, p.w, p.h);
    if (cairo_surface_status(s) == CAIRO_STATUS_SUCCESS) {
        cairo_surface_flush(s);
        int fallo = kv_doc_pintar(t->pdf, &p, cairo_image_surface_get_data(s), (size_t)cairo_image_surface_get_stride(s));
        cairo_surface_mark_dirty(s);
        static gint cuenta; /* dos ventanas pueden retratar el mismo a la vez */
        char *carpeta = g_path_get_dirname(t->ruta);
        char *parcial = g_strdup_printf("%s.%d-%d", t->ruta, (int)getpid(), g_atomic_int_add(&cuenta, 1));
        if (fallo || g_mkdir_with_parents(carpeta, 0700) ||
            cairo_surface_write_to_png(s, parcial) != CAIRO_STATUS_SUCCESS || !colgar_portada(t, parcial)) g_unlink(parcial);
        g_free(parcial);
        g_free(carpeta);
    }
    cairo_surface_destroy(s);
    return NULL;
}

typedef struct portada {
    ventana *v;
    bool del_fichero; /* si se acaba de guardar, la primera página ya no es la del PDF que está abierto */
} portada;

static void hacer_portada(documento *d, gpointer datos) {
    kv_err e;
    bool del_fichero = ((portada *)datos)->del_fichero;
    kv_doc *pdf = del_fichero ? kv_doc_abrir_como(d->pdf, d->ruta, -1, &e) : d->pdf;
    if (!pdf) return;
    retrato t = {pdf, d->ruta, ruta_portada(d->ruta)};
    pthread_t hilo; /* con la pila que pide el motor */
    if (kv_hilo(&hilo, retratar, &t)) pthread_join(hilo, NULL);
    g_free(t.ruta);
    if (del_fichero) kv_doc_cerrar(pdf);
}

/* La portada recién hecha se ve en su tarjeta, también en las otras ventanas que estén en el inicio. */
static void soltar_portada(gpointer datos) {
    portada *p = datos;
    if (p->v->marco && !p->v->doc) refrescar_portadas(p->v);
    en_los_inicios(p->v, refrescar_portadas);
    dejar_ventana(p->v);
    g_free(p);
}

void pedir_portada(ventana *v, bool del_fichero) {
    documento *d = v->doc;
    if (!d || d->version_firmada || !d->apuntable) return;
    d->con_portada = true;
    if (d->protegido) { borrar_portada(d->ruta); return; }
    portada *p = g_new(portada, 1);
    *p = (portada){v, del_fichero};
    v->refs++;
    tarea_previa(v, d, p, hacer_portada, NULL, soltar_portada);
}
