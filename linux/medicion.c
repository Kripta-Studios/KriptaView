/* SPDX-License-Identifier: AGPL-3.0-only */
/* Se enlaza con los mismos objetos de Linux, sustituyendo solo main.
 * La señal after-paint mide las entregas de GTK, no la presentación en el monitor. */
#include "lector.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

typedef struct muestra {
    gint64 entrega, cuadro, plan, coste;
    double visible, cubierto, nitido;
    int piezas;
} muestra;

static struct banco {
    ventana *v;
    const char *ruta;
    int fase, n, asignaciones, cambios, alturas, dibujados;
    bool barra, pedido, disponible, terminado;
    gint64 t0, inicio, antes, ultimo, duracion, espera;
    double velocidad;
    muestra datos[8192];
} b;

static void unir(cairo_region_t *region, double x, double y, double w, double h, const kv_fotograma *f) {
    int a = (int)round(CLAMP(x, 0, f->ventana_w)), c = (int)round(CLAMP(x+w, 0, f->ventana_w));
    int z = (int)round(CLAMP(y, 0, f->ventana_h)), d = (int)round(CLAMP(y+h, 0, f->ventana_h));
    if (c <= a || d <= z) return;
    cairo_rectangle_int_t rect = {a, z, c-a, d-z};
    cairo_region_union_rectangle(region, &rect);
}

static double area(cairo_region_t *r) {
    double total = 0;
    for (int i = 0, n = cairo_region_num_rectangles(r); i < n; i++) {
        cairo_rectangle_int_t rect;
        cairo_region_get_rectangle(r, i, &rect);
        total += (double)rect.width*rect.height;
    }
    return total;
}

int __real_kv_teselas_fotograma(kv_teselas *, const kv_fotograma *, kv_pieza *, int);
int __wrap_kv_teselas_fotograma(kv_teselas *t, const kv_fotograma *f, kv_pieza *p, int tope) {
    gint64 t0 = g_get_monotonic_time();
    int n = __real_kv_teselas_fotograma(t,f,p,tope);
    gint64 t1 = g_get_monotonic_time();
    b.dibujados++;
    if (b.pedido && b.n < (int)G_N_ELEMENTS(b.datos)) {
        muestra *m = &b.datos[b.n];
        m->plan = t1-t0;
        m->piezas = n;
        cairo_region_t *vista = cairo_region_create(), *todo = cairo_region_create(), *bien = cairo_region_create();
        for (int i = 0; i < f->n_visibles; i++) {
            const kv_hoja *a = &f->hojas[i];
            unir(vista,a->x,a->y,a->ancho,a->alto,f);
        }
        for (int i = 0; i < n; i++) {
            unir(todo,p[i].x,p[i].y,p[i].w,p[i].h,f);
            if (p[i].nitida) unir(bien,p[i].x,p[i].y,p[i].w,p[i].h,f);
        }
        cairo_region_intersect(todo,vista);
        cairo_region_intersect(bien,vista);
        m->visible = area(vista);
        m->cubierto = area(todo);
        m->nitido = area(bien);
        cairo_region_destroy(vista);
        cairo_region_destroy(todo);
        cairo_region_destroy(bien);
        m->coste = g_get_monotonic_time()-t1;
        b.disponible = true;
    }
    return n;
}

static void antes(GdkFrameClock *reloj, gpointer ctx) {
    (void)reloj; (void)ctx;
    b.antes = g_get_monotonic_time();
}

static gboolean cerrar(gpointer ctx);

static void despues(GdkFrameClock *reloj, gpointer ctx) {
    (void)reloj; (void)ctx;
    if (!b.pedido || !b.disponible || b.n >= (int)G_N_ELEMENTS(b.datos)) return;
    muestra *m = &b.datos[b.n++];
    m->entrega = g_get_monotonic_time();
    m->cuadro = m->entrega-b.antes;
    b.disponible = false;
    b.pedido = b.fase == 3;
    if (b.pedido && m->visible > 0 && m->nitido == m->visible && m->entrega-b.inicio <= 5000000) {
        struct rusage ru;
        getrusage(RUSAGE_SELF, &ru);
        printf("RECUPERACION nitidez_ms=%.3f cuadros=%d rss_pico_kib=%ld\n",
               (m->entrega-b.inicio)/1000., b.n, ru.ru_maxrss);
        b.pedido = false;
        b.terminado = true;
        g_idle_add(cerrar, NULL);
    }
}

static int comparar(const void *p, const void *q) {
    double a = *(const double *)p, c = *(const double *)q;
    return (a>c)-(a<c);
}

static bool resumen(gint64 final) {
    static double intervalo[8192], duracion[8192], plan[8192], extra[8192];
    int n = b.n;
    if (n < 3) { fprintf(stderr, "No hay muestras suficientes (%d).\n", n); return false; }
    double v = 0, c = 0, nit = 0;
    int blanco = 0, parciales = 0;
    for (int i = 0; i < n; i++) {
        const muestra *m = &b.datos[i];
        if (i) intervalo[i-1] = (m->entrega-b.datos[i-1].entrega)/1000.;
        duracion[i] = m->cuadro/1000.;
        plan[i] = m->plan/1000.;
        extra[i] = m->coste/1000.;
        v += m->visible;
        c += m->cubierto;
        nit += m->nitido;
        blanco += m->visible && !m->piezas;
        parciales += m->cubierto < m->visible;
    }
    qsort(intervalo,n-1,sizeof(double),comparar);
    qsort(duracion,n,sizeof(double),comparar);
    qsort(plan,n,sizeof(double),comparar);
    qsort(extra,n,sizeof(double),comparar);
    struct rusage ru;
    getrusage(RUSAGE_SELF,&ru);
    /* Incluir también los huecos antes de la primera y después de la última entrega. */
    double s = (final-b.inicio)/1e6;
    double pausa = MAX(b.datos[0].entrega-b.inicio, final-b.datos[n-1].entrega)/1000.;
    printf("METRICA modo=%s n=%d duracion_s=%.3f fps=%.2f intervalo_p50_ms=%.2f intervalo_p95_ms=%.2f intervalo_p99_ms=%.2f pausa_max_ms=%.2f "
           "cuadro_p50_ms=%.3f cuadro_p95_ms=%.3f plan_p50_ms=%.3f plan_p95_ms=%.3f observador_p95_ms=%.3f "
           "papel_sin_pintar_pct=%.3f nitido_pct=%.3f cuadros_blancos=%d cuadros_con_huecos=%d rss_pico_kib=%ld\n",
           b.fase==1 ? "scroll" : "zoom", n, s, n/s, intervalo[(n-2)/2], intervalo[(n-2)*95/100],
           intervalo[(n-2)*99/100], MAX(pausa, intervalo[n-2]),
           duracion[n/2],duracion[n*95/100],plan[n/2],plan[n*95/100],extra[n*95/100],v ? 100.*(1.-c/v) : 0.,
           v ? 100.*nit/v : 0.,blanco,parciales,ru.ru_maxrss);
    fflush(stdout);
    return true;
}

static gboolean cerrar(gpointer ctx) {
    (void)ctx;
    if (b.v && b.v->marco) gtk_widget_destroy(b.v->marco);
    return G_SOURCE_REMOVE;
}

static gboolean expirar(gpointer ctx) {
    (void)ctx;
    if (b.v && !b.terminado) {
        fprintf(stderr, "La página no recuperó la nitidez en cinco segundos (%d entregas).\n", b.n);
        cerrar(NULL);
    }
    return G_SOURCE_REMOVE;
}

static gboolean cuadro(GtkWidget *hoja, GdkFrameClock *reloj, gpointer ctx) {
    (void)hoja; (void)reloj; (void)ctx;
    ventana *v = b.v;
    if (!v || !v->doc) return G_SOURCE_REMOVE;
    gint64 t = g_get_monotonic_time();
    if (t < b.espera) return G_SOURCE_CONTINUE;
    if (!b.inicio) b.inicio = b.ultimo = t;
    if (b.n >= (int)G_N_ELEMENTS(b.datos)) {
        fprintf(stderr, "Se agotó el espacio para muestras. Reduce la duración de la prueba.\n");
        g_idle_add(cerrar, NULL);
        return G_SOURCE_REMOVE;
    }
    if (t-b.inicio >= b.duracion) {
        if (!resumen(t)) {
            g_idle_add(cerrar, NULL);
            return G_SOURCE_REMOVE;
        }
        b.n = 0;
        b.pedido = b.disponible = false;
        if (++b.fase > 2) {
            /* El mismo final que pinza_fin. A partir de aquí solo redibujan los avisos del planificador. */
            b.pedido = true;
            b.inicio = g_get_monotonic_time();
            v->en_gesto = false;
            actualizar(v);
            g_timeout_add(5000, expirar, NULL);
            return G_SOURCE_REMOVE;
        }
        ir_a(v,0);
        activar(v,"pagina");
        v->vy = 0;
        b.inicio = 0;
        b.espera = t+600000;
        return G_SOURCE_CONTINUE;
    }
    double dt = (t-b.ultimo)/1e6;
    b.ultimo = t;
    b.pedido = true;
    if (b.fase == 1) {
        v->vy = b.velocidad*v->alto;
        v->t_rueda = g_get_monotonic_time();
        desplazar(v,0,dt*v->vy,false);
    } else {
        v->en_gesto = true;
        double z = .72+.97*(1.-cos(2.*G_PI*(t-b.inicio)/2400000.));
        kv_vista_zoom(v->doc->vista,(float)z,v->ancho*.5f,v->alto*.47f);
        actualizar(v);
    }
    return G_SOURCE_CONTINUE;
}

static void asignar(GtkWidget *w, GtkAllocation *rect, gpointer ctx) {
    (void)w; (void)rect; (void)ctx;
    b.asignaciones++;
}

static void cambio(GtkWidget *w, GParamSpec *prop, gpointer ctx) {
    (void)w; (void)prop; (void)ctx;
    b.cambios++;
}

static gboolean altura(gpointer ctx) {
    (void)ctx;
    static const int alturas[] = {930,957,963,967,971,976,992,1013};
    ventana *v=b.v;
    if (!v || !v->doc) return G_SOURCE_REMOVE;
    if (b.alturas) {
        printf("BARRA pedido=%d ancho=%d alto=%d zoom=%.6f visible=%d asignaciones=%d cambios=%d dibujos=%d\n",
               alturas[b.alturas-1],v->ancho,v->alto,kv_vista_zoom_actual(v->doc->vista),
               gtk_widget_get_visible(v->vertical),b.asignaciones,b.cambios,b.dibujados);
        fflush(stdout);
    }
    if (b.alturas == (int)G_N_ELEMENTS(alturas)) {
        b.terminado = true;
        return cerrar(NULL);
    }
    b.cambios = b.asignaciones = b.dibujados = 0;
    gtk_window_resize(GTK_WINDOW(v->marco),700,alturas[b.alturas++]);
    return G_SOURCE_CONTINUE;
}

static gboolean listo(gpointer ctx) {
    (void)ctx;
    ventana *v=b.v;
    if (!v) return G_SOURCE_REMOVE;
    if (g_get_monotonic_time()-b.t0 > 80000000) {
        fprintf(stderr,"No llegó la primera pieza en 80 segundos.\n");
        return cerrar(NULL);
    }
    if (!v->doc || v->primera_pintura) return G_SOURCE_CONTINUE;
    printf("PREPARADO ancho=%d alto=%d escala=%d paginas=%d espera_ms=%.2f velocidad=%.2f\n",v->ancho,v->alto,
           v->escala,v->doc->paginas,(g_get_monotonic_time()-b.t0)/1e3,b.velocidad);
    fflush(stdout);
    activar(v,"ancho");
    if (b.barra) {
        g_signal_connect(v->hoja,"size-allocate",G_CALLBACK(asignar),NULL);
        g_signal_connect(v->vertical,"notify::visible",G_CALLBACK(cambio),NULL);
        altura(NULL);
        g_timeout_add(700,altura,NULL);
    } else {
        GdkFrameClock *reloj = gtk_widget_get_frame_clock(v->hoja);
        g_signal_connect(reloj, "before-paint", G_CALLBACK(antes), NULL);
        g_signal_connect_after(reloj, "after-paint", G_CALLBACK(despues), NULL);
        b.fase = 1;
        b.espera = g_get_monotonic_time()+900000;
        gtk_widget_add_tick_callback(v->hoja,cuadro,NULL,NULL);
    }
    return G_SOURCE_REMOVE;
}

static void cerrado(GtkWidget *w, gpointer ctx) {
    (void)w; (void)ctx;
    b.v = NULL;
    b.pedido = false;
}

static void iniciar(GtkApplication *app, gpointer ctx) {
    (void)ctx;
    b.v = crear_ventana(app,b.ruta);
    g_signal_connect(b.v->marco, "destroy", G_CALLBACK(cerrado), NULL);
    g_timeout_add(10, listo, NULL);
}

static bool numero(const char *s, double *n) {
    char *fin;
    *n = g_ascii_strtod(s, &fin);
    return s != fin && !*fin && isfinite(*n) && *n > 0 && *n <= 100;
}

int main(int argc, char **argv) {
    b.barra = argc == 3 && !strcmp(argv[2], "barra");
    b.velocidad = 2.;
    double segundos = 4.;
    if (argc < 2 || argc > 4 || (argc >= 3 && !b.barra && !numero(argv[2], &b.velocidad)) ||
        (argc == 4 && !numero(argv[3], &segundos))) {
        fprintf(stderr, "Uso: kv_medicion documento.pdf [barra|alturas_por_segundo] [segundos_por_fase]\n");
        return 2;
    }
    b.ruta = argv[1];
    b.duracion = (gint64)(1e6*segundos);
    b.t0 = g_get_monotonic_time();
    g_setenv("KV_METRICAS", "1", TRUE);
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(iniciar), NULL);
    int r = g_application_run(G_APPLICATION(app), 1, argv);
    g_object_unref(app);
    return r ? r : !b.terminado;
}
