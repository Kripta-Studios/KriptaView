/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que se dice cuando algo va mal: una protección que no se admite no pide la contraseña, y un fichero grande que otro
 * programa acorta mientras se lee no cierra el visor y ofrece volver a abrirlo. Lo que se anota mientras se abre la versión
 * nueva no se pierde. */
#include "pruebas_gtk.h"
#include <unistd.h>

enum { PAGINAS = 30, PROTEGIDO = 0, ABRIR, CORTADO, REABIERTO, ANOTADO, HECHO };

typedef struct guion {
    ventana *v;
    documento *antes;
    char *ruta, *protegido;
    int fase;
    gint64 limite;
} guion;

static void escribir(const char *ruta, const uint8_t *b, size_t n) {
    COMPROBAR(g_file_set_contents(ruta, (const char *)b, (gssize)n, NULL), "escribir %s", ruta);
}

/* `n` páginas; con `relleno`, más de los 16 MB que se copian al abrir. */
static uint8_t *hacer(int paginas, size_t relleno, size_t *n) {
    GPtrArray *obj = g_ptr_array_new_with_free_func(g_free);
    GString *hijos = g_string_new(NULL);
    for (int i = 0; i < paginas; i++) g_string_append_printf(hijos, "%d 0 R ", 5+i);
    g_ptr_array_add(obj, g_strdup("<< /Type /Catalog /Pages 2 0 R >>"));
    g_ptr_array_add(obj, g_strdup_printf("<< /Type /Pages /Count %d /Kids [%s] /MediaBox [0 0 400 400] >>", paginas, hijos->str));
    char *blancos = g_strnfill(relleno, ' ');
    g_ptr_array_add(obj, g_strdup_printf("<< /Length %zu >>\nstream\n%s\nendstream", relleno, blancos));
    g_ptr_array_add(obj, g_strdup("<< /Length 28 >>\nstream\n1 0 0 rg 0 0 400 400 re f    \nendstream"));
    for (int i = 0; i < paginas; i++) g_ptr_array_add(obj, g_strdup("<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>"));
    uint8_t *b = pdf_de((const char *const *)obj->pdata, (int)obj->len, n);
    g_free(blancos);
    g_string_free(hijos, TRUE);
    g_ptr_array_unref(obj);
    return b;
}

static void preparar(guion *g, const char *carpeta) {
    static const char *const obj[] = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] >>", "<< /Filter /Adobe.PubSec /V 4 >>"};
    size_t n;
    uint8_t *b = pdf_con(obj, 4, "/Encrypt 4 0 R", &n);
    g->protegido = g_build_filename(carpeta, "con certificado.pdf", NULL);
    escribir(g->protegido, b, n);
    free(b);
    b = hacer(PAGINAS, 17u << 20, &n);
    g->ruta = g_build_filename(carpeta, "grande.pdf", NULL);
    escribir(g->ruta, b, n);
    free(b);
}

static bool pregunta(void) {
    GList *todas = gtk_window_list_toplevels();
    bool hay = false;
    for (GList *l = todas; l; l = l->next) hay |= gtk_window_get_modal(l->data) && gtk_widget_get_visible(l->data);
    g_list_free(todas);
    return hay;
}

static gboolean avanzar(gpointer datos) {
    guion *g = datos;
    ventana *v = g->v;
    documento *d = v->doc;
    if (g_get_monotonic_time() > g->limite) {
        COMPROBAR(false, "se agota el plazo en la fase %d", g->fase);
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    if (gtk_widget_get_visible(v->espera)) return G_SOURCE_CONTINUE;
    if (g->fase == PROTEGIDO) {
        COMPROBAR(!d && !pregunta(), "una protección que no se admite no pide la contraseña");
        COMPROBAR(!g_strcmp0(gtk_stack_get_visible_child_name(GTK_STACK(v->pila)), "error") &&
                  !g_strcmp0(gtk_label_get_text(GTK_LABEL(v->motivo)), "Este tipo de protección no se admite."),
                  "decirlo: «%s»", gtk_label_get_text(GTK_LABEL(v->motivo)));
        abrir(v, g->ruta, NULL);
        g->fase = ABRIR;
    } else if (g->fase == ABRIR && d && !v->primera_pintura) {
        COMPROBAR(d->paginas == PAGINAS && !gtk_widget_get_mapped(v->reabrir), "abrir el grande");
        COMPROBAR(!truncate(g->ruta, 4096), "acortarlo");
        kv_vista_ir_pagina(d->vista, PAGINAS-1);
        actualizar(v);
        g->fase = CORTADO;
    } else if (g->fase == CORTADO && gtk_widget_get_mapped(v->reabrir)) {
        COMPROBAR(d && d->paginas == PAGINAS && !v->ocultar_id, "sigue abierto y el aviso no se va solo");
        gtk_widget_grab_focus(v->hoja);
        cambiar_foco(v, true);
        COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->reabrir, "se llega a él con el teclado");
        size_t n;
        uint8_t *b = hacer(3, 100, &n);
        escribir(g->ruta, b, n);
        free(b);
        g->antes = d;
        g->fase = REABIERTO;
        gtk_button_clicked(GTK_BUTTON(v->reabrir));
    } else if (g->fase == REABIERTO && d != g->antes && !v->primera_pintura) {
        COMPROBAR(d && d->paginas == 3 && !gtk_widget_get_mapped(v->aviso), "ver la versión nueva, ya sin aviso");
        size_t n;
        uint8_t *b = hacer(2, 100, &n);
        escribir(g->ruta, b, n);
        free(b);
        abrir(v, g->ruta, NULL);
        COMPROBAR(gtk_widget_get_visible(v->espera), "se está abriendo otra versión");
        agregar_nota(v, &(kv_nota_nueva){.clase = KV_NOTA_ICONO, .caja = {20, 20, 44, 44}, .color = 0xffdc38, .texto = "a la vez"});
        g->antes = d;
        g->fase = ANOTADO;
    } else if (g->fase == ANOTADO) {
        COMPROBAR(d == g->antes && d->paginas == 3 && hay_cambios(d), "la nota puesta mientras tanto sigue, en el documento en el que se puso");
        COMPROBAR(gtk_widget_get_mapped(v->aviso), "y se dice por qué no se ve la versión nueva");
        g->fase = HECHO;
        gtk_widget_destroy(v->marco);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void comenzar(GtkApplication *app, guion *g) {
    g->v = crear_ventana(app, NULL);
    g->limite = g_get_monotonic_time()+90*G_USEC_PER_SEC;
    abrir(g->v, g->protegido, NULL);
    g_timeout_add(5, avanzar, g);
}

int main(int argc, char **argv) {
    (void)argc;
    if (g_strcmp0(g_getenv("KV_PRUEBA_GTK"), "1") || g_strcmp0(g_getenv("GDK_BACKEND"), "x11")) {
        fputs("Usa el guion linux/pantalla.sh con Xvfb.\n", stderr);
        return 2;
    }
    char *carpeta = g_dir_make_tmp("kriptaview-XXXXXX", NULL);
    if (!carpeta) return 1;
    g_setenv("XDG_DATA_HOME", carpeta, TRUE);
    g_setenv("XDG_CONFIG_HOME", carpeta, TRUE);
    g_setenv("XDG_CACHE_HOME", carpeta, TRUE);
    guion g = {0};
    preparar(&g, carpeta);
    GtkApplication *app = nueva_aplicacion();
    g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(comenzar), &g);
    int r = g_application_run(G_APPLICATION(app), 1, argv);
    COMPROBAR(fallos || g.fase == HECHO, "terminó en la fase %d", g.fase);
    g_object_unref(app);
    olvidar_recientes();
    vaciar(carpeta);
    g_free(carpeta);
    g_free(g.ruta);
    g_free(g.protegido);
    if (!fallos) puts("Avisos: protección no admitida y fichero acortado mientras se lee y nota durante la recarga.");
    return r || fallos ? 1 : 0;
}
