/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <math.h>
#include <string.h>

typedef struct colores {
    modo_interfaz interfaz;
    kv_tema papel;
    unsigned personalizado;
    bool modificado;
} colores;

static colores *preferencias(ventana *v) {
    GtkApplication *app = gtk_window_get_application(GTK_WINDOW(v->marco));
    return g_object_get_data(G_OBJECT(app), "kv-colores");
}

static char *ruta_colores(void) {
    return g_build_filename(g_get_user_config_dir(), "kriptaview", "colores.ini", NULL);
}

static bool es_propio(kv_tema t) {
    return t == kv_tema_fondo_propio((unsigned)t & 0xffffff);
}

/* Una sola lectura al iniciar y una escritura al salir, fuera de los gestos de lectura. */
static void guardar_colores(GtkApplication *app, colores *c) {
    (void)app;
    if (!c->modificado) return;
    char *ruta = ruta_colores();
    char *dir = g_path_get_dirname(ruta);
    GKeyFile *f = g_key_file_new();
    g_key_file_set_integer(f, "vista", "aspecto", c->interfaz);
    g_key_file_set_integer(f, "vista", "papel", c->papel);
    g_key_file_set_integer(f, "vista", "personalizado", (int)c->personalizado);
    if (g_mkdir_with_parents(dir, 0700) || !g_key_file_save_to_file(f, ruta, NULL))
        g_printerr("No se pudieron guardar los colores de lectura.\n");
    g_key_file_unref(f);
    g_free(dir);
    g_free(ruta);
}

void iniciar_colores(GtkApplication *app) {
    colores *c = g_new0(colores, 1);
    c->personalizado = 0xdce9df;
    char *ruta = ruta_colores();
    GKeyFile *f = g_key_file_new();
    if (g_key_file_load_from_file(f, ruta, G_KEY_FILE_NONE, NULL)) {
        int a = g_key_file_get_integer(f, "vista", "aspecto", NULL);
        kv_tema t = (kv_tema)g_key_file_get_integer(f, "vista", "papel", NULL);
        GError *error = NULL;
        int rgb = g_key_file_get_integer(f, "vista", "personalizado", &error);
        if (!error && (unsigned)rgb <= 0xffffff) c->personalizado = (unsigned)rgb;
        g_clear_error(&error);
        if (a == INTERFAZ_CLARA || a == INTERFAZ_OSCURA) c->interfaz = (modo_interfaz)a;
        if (t == KV_OSCURO || t == KV_SEPIA || t == KV_INVERTIR || es_propio(t)) c->papel = t;
    }
    g_key_file_unref(f);
    g_free(ruta);
    g_object_set_data_full(G_OBJECT(app), "kv-colores", c, g_free);
    g_signal_connect(app, "shutdown", G_CALLBACK(guardar_colores), c);
}

kv_tema papel_inicial(ventana *v) {
    return preferencias(v)->papel;
}

void cambiar_papel(ventana *v, kv_tema t) {
    if (!v->doc) return;
    colores *c = preferencias(v);
    c->papel = v->doc->tema = t;
    if (es_propio(t)) c->personalizado = kv_tema_color(t, 0xffffff);
    c->modificado = true;
    gtk_widget_queue_draw(v->miniaturas);
    gtk_widget_queue_draw(v->hoja);
}

GdkRGBA color_gdk(unsigned rgb) {
    return (GdkRGBA){((rgb >> 16) & 255)/255., ((rgb >> 8) & 255)/255., (rgb & 255)/255., 1};
}

int color_elegido(GtkWidget *selector) {
    GdkRGBA c;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(selector), &c);
    return ((int)lround(c.red*255)<<16) | ((int)lround(c.green*255)<<8) | (int)lround(c.blue*255);
}

/* El tema de GtkSettings es común a todas las ventanas. Un proveedor local
 * solo afecta a su widget, así que hay que incluir cabecera, controles
 * internos y menús. El cambio no toca los estilos personales de GTK. */
static void dar_estilo(GtkWidget *w, gpointer datos) {
    GtkStyleProvider *nuevo = datos;
    GtkStyleProvider *antes = g_object_get_data(G_OBJECT(w), "kv-estilo");
    if (antes == nuevo) return;
    GtkStyleContext *c = gtk_widget_get_style_context(w);
    if (antes) gtk_style_context_remove_provider(c, antes);
    /* GTK 3 instala la hoja del escritorio en la prioridad de GtkSettings.
     * Por encima quedan los estilos de la aplicación y los del usuario. */
    if (nuevo) gtk_style_context_add_provider(c, nuevo, GTK_STYLE_PROVIDER_PRIORITY_SETTINGS+1);
    g_object_set_data(G_OBJECT(w), "kv-estilo", nuevo);
    if (GTK_IS_CONTAINER(w)) gtk_container_forall(GTK_CONTAINER(w), dar_estilo, nuevo);
    if (GTK_IS_MENU_BUTTON(w)) {
        GtkPopover *p = gtk_menu_button_get_popover(GTK_MENU_BUTTON(w));
        if (p) dar_estilo(GTK_WIDGET(p), nuevo);
    }
    if (GTK_IS_WINDOW(w)) {
        GtkWidget *barra = gtk_window_get_titlebar(GTK_WINDOW(w));
        if (barra) dar_estilo(barra, nuevo);
    }
}

static bool contraste(const char *nombre) {
    if (!nombre) return false;
    char *s = g_ascii_strdown(nombre, -1);
    bool si = strstr(s, "contrast") != NULL;
    g_free(s);
    return si;
}

static void al_cambiar_tema(GtkSettings *ajustes, GParamSpec *propiedad, GtkWidget *w) {
    (void)propiedad;
    if (gtk_widget_in_destruction(w)) return;
    modo_interfaz a = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "kv-aspecto"));
    char *nombre = NULL;
    g_object_get(ajustes, "gtk-theme-name", &nombre, NULL);
    if (contraste(nombre) || contraste(g_getenv("GTK_THEME"))) a = INTERFAZ_SISTEMA;
    g_free(nombre);
    GtkStyleProvider *proveedor = NULL;
    if (a != INTERFAZ_SISTEMA)
        proveedor = GTK_STYLE_PROVIDER(gtk_css_provider_get_named("Adwaita", a == INTERFAZ_OSCURA ? "dark" : NULL));
    dar_estilo(w, proveedor);
}

void tema_ventana(ventana *v, GtkWidget *w) {
    GtkSettings *s = gtk_widget_get_settings(w);
    if (!g_object_get_data(G_OBJECT(w), "kv-vigila-tema")) {
        g_signal_connect_object(s, "notify::gtk-theme-name", G_CALLBACK(al_cambiar_tema), w, 0);
        g_object_set_data(G_OBJECT(w), "kv-vigila-tema", GINT_TO_POINTER(1));
    }
    g_object_set_data(G_OBJECT(w), "kv-aspecto", GINT_TO_POINTER(preferencias(v)->interfaz));
    al_cambiar_tema(s, NULL, w);
}

void cambiar_aspecto(ventana *v, modo_interfaz a) {
    colores *c = preferencias(v);
    c->interfaz = a;
    c->modificado = true;
    GtkApplication *app = gtk_window_get_application(GTK_WINDOW(v->marco));
    for (GList *l = gtk_application_get_windows(app); l; l = l->next) {
        tema_ventana(v, l->data);
        gtk_widget_queue_draw(l->data);
    }
}

static void aceptar_color(GtkWidget *dialogo, int respuesta, ventana *v) {
    if (respuesta == GTK_RESPONSE_OK && v->doc) {
        unsigned rgb = (unsigned)color_elegido(dialogo);
        cambiar_papel(v, kv_tema_fondo_propio(rgb));
    }
    gtk_widget_destroy(dialogo);
}

static void elegir_color(ventana *v) {
    GtkWidget *dlg = gtk_color_chooser_dialog_new("Color de la página", GTK_WINDOW(v->marco));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dlg), TRUE);
    gtk_window_set_modal(GTK_WINDOW(dlg), TRUE);
    GdkRGBA inicial = color_gdk(preferencias(v)->personalizado);
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(dlg), FALSE);
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(dlg), &inicial);
    g_signal_connect(dlg, "response", G_CALLBACK(aceptar_color), v);
    tema_ventana(v, dlg);
    gtk_widget_show(dlg);
}

typedef enum ajuste_color { INTERFAZ, PAPEL, PERSONALIZADO } ajuste_color;
typedef struct opcion_color { const char *nombre; ajuste_color clase; int valor; } opcion_color;

static const opcion_color opciones[] = {
    { "Sistema", INTERFAZ, INTERFAZ_SISTEMA },
    { "Claro", INTERFAZ, INTERFAZ_CLARA },
    { "Oscuro", INTERFAZ, INTERFAZ_OSCURA },
    { "Colores originales", PAPEL, KV_CLARO },
    { "Sepia", PAPEL, KV_SEPIA },
    { "Gris oscuro", PAPEL, KV_OSCURO },
    { "Invertir (fondo negro)", PAPEL, KV_INVERTIR },
    { "Fondo personalizado…", PERSONALIZADO, 0 }
};

static const opcion_color *opcion_de(GtkWidget *b) {
    return &opciones[GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(b), "kv-opcion"))];
}

static void marcar_color(GtkWidget *b, ventana *v) {
    if (!v->doc) return;
    const opcion_color *p = opcion_de(b);
    kv_tema t = v->doc->tema;
    bool activo;
    if (p->clase == INTERFAZ) activo = preferencias(v)->interfaz == (modo_interfaz)p->valor;
    else if (p->clase == PERSONALIZADO) activo = es_propio(t);
    else activo = t == (kv_tema)p->valor;
    g_object_set(b, "active", activo, NULL);
}

static void escoger_color(GtkWidget *b, ventana *v) {
    const opcion_color *p = opcion_de(b);
    if (p->clase == INTERFAZ) cambiar_aspecto(v, (modo_interfaz)p->valor);
    else if (p->clase == PERSONALIZADO) elegir_color(v);
    else cambiar_papel(v, (kv_tema)p->valor);
}

GtkWidget *menu_colores(ventana *v) {
    GtkWidget *caja = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_container_set_border_width(GTK_CONTAINER(caja), 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(caja), "kv-menu");
    GtkWidget *volver = gtk_model_button_new();
    g_object_set(volver, "text", "Aspecto y color", "menu-name", "main", "inverted", TRUE, "centered", TRUE, NULL);
    gtk_container_add(GTK_CONTAINER(caja), volver);
    for (guint i = 0; i < G_N_ELEMENTS(opciones); ++i) {
        const opcion_color *p = &opciones[i];
        if (!i || (opciones[i-1].clase == INTERFAZ && p->clase == PAPEL)) {
            GtkWidget *titulo = gtk_label_new(i ? "Color de la página" : "Aspecto");
            gtk_widget_set_halign(titulo, GTK_ALIGN_START);
            gtk_widget_set_margin_start(titulo, 6);
            gtk_widget_set_margin_top(titulo, 6);
            gtk_style_context_add_class(gtk_widget_get_style_context(titulo), "kv-seccion");
            gtk_container_add(GTK_CONTAINER(caja), titulo);
        }
        GtkWidget *b = gtk_model_button_new();
        g_object_set(b, "text", p->nombre, "role", GTK_BUTTON_ROLE_RADIO, NULL);
        g_object_set_data(G_OBJECT(b), "kv-opcion", GUINT_TO_POINTER(i));
        g_signal_connect(b, "map", G_CALLBACK(marcar_color), v);
        g_signal_connect(b, "clicked", G_CALLBACK(escoger_color), v);
        gtk_container_add(GTK_CONTAINER(caja), b);
    }
    gtk_widget_show_all(caja);
    return caja;
}
