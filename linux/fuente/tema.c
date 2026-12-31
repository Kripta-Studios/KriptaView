/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <math.h>
#include <string.h>

preferencias *ajustes_de(ventana *v) {
    GtkApplication *app = gtk_window_get_application(GTK_WINDOW(v->marco));
    return g_object_get_data(G_OBJECT(app), "kv-colores");
}

static char *ruta_colores(void) {
    return g_build_filename(g_get_user_config_dir(), "kriptaview", "colores.ini", NULL);
}

bool es_propio(kv_tema t) {
    return t == kv_tema_fondo_propio((unsigned)t & 0xffffff);
}

/* Una sola lectura al iniciar y una escritura al salir, fuera de los gestos de lectura. */
static void guardar_colores(GtkApplication *app, preferencias *c) {
    (void)app;
    if (!c->modificado) return;
    char *ruta = ruta_colores();
    char *dir = g_path_get_dirname(ruta);
    GKeyFile *f = g_key_file_new();
    g_key_file_set_integer(f, "vista", "aspecto", c->interfaz);
    g_key_file_set_integer(f, "vista", "papel", c->papel);
    g_key_file_set_integer(f, "vista", "personalizado", (int)c->personalizado);
    g_key_file_set_integer(f, "vista", "modo", c->modo);
    g_key_file_set_boolean(f, "vista", "doble", c->doble);
    g_key_file_set_boolean(f, "vista", "portada", c->portada);
    g_key_file_set_boolean(f, "vista", "doble_ancha", c->doble_ancha);
    g_key_file_set_integer(f, "vista", "pestana", c->pestana);
    if (g_mkdir_with_parents(dir, 0700) || !g_key_file_save_to_file(f, ruta, NULL))
        g_printerr("No se pudieron guardar los ajustes de lectura.\n");
    g_key_file_unref(f);
    g_free(dir);
    g_free(ruta);
}

void iniciar_colores(GtkApplication *app) {
    preferencias *c = g_new0(preferencias, 1);
    c->personalizado = 0xc7edcc;
    c->portada = true;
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
        if (g_key_file_get_integer(f, "vista", "modo", NULL) == KV_PAGINA) c->modo = KV_PAGINA;
        c->doble = g_key_file_get_boolean(f, "vista", "doble", NULL);
        c->portada = g_key_file_get_boolean(f, "vista", "portada", &error) || error;
        g_clear_error(&error);
        c->doble_ancha = g_key_file_get_boolean(f, "vista", "doble_ancha", NULL);
        c->pestana = CLAMP(g_key_file_get_integer(f, "vista", "pestana", NULL), 0, 2);
    }
    g_key_file_unref(f);
    g_free(ruta);
    g_object_set_data_full(G_OBJECT(app), "kv-colores", c, g_free);
    g_signal_connect(app, "shutdown", G_CALLBACK(guardar_colores), c);
}

kv_tema papel_inicial(ventana *v) {
    return ajustes_de(v)->papel;
}

unsigned color_propio(ventana *v) {
    return ajustes_de(v)->personalizado;
}

modo_interfaz aspecto_elegido(ventana *v) {
    return ajustes_de(v)->interfaz;
}

void cambiar_papel(ventana *v, kv_tema t) {
    if (!v->doc) return;
    preferencias *c = ajustes_de(v);
    c->papel = v->doc->tema = t;
    if (es_propio(t)) c->personalizado = kv_tema_color(t, 0xffffff);
    c->modificado = true;
    gtk_widget_queue_draw(v->miniaturas);
    gtk_widget_queue_draw(v->hoja);
}

/* Los colores de android/res/values/colores.xml y de su versión nocturna. */
enum { CLARO = 1, OSCURO };
static const struct { const char *nombre; unsigned rgb[2]; } paleta[] = {
    {"sobre_acento_suave", {0x1c1d4f, 0xe1e0ff}}, {"acento_suave", {0xe1e0ff, 0x33378a}},
    {"sobre_acento", {0xffffff, 0x1b1f72}}, {"acento", {0x4a4fa3, 0xc0c2ff}},
    {"superficie_mas_alta", {0xe4e1ec, 0x2e2d35}}, {"superficie_alta", {0xf0edf7, 0x1f1f25}},
    {"superficie", {0xfbf8ff, 0x131318}}, {"texto_suave", {0x5c5b66, 0xb0adb9}}, {"texto", {0x1b1b21, 0xe5e1e9}},
    {"contorno", {0xc8c5d0, 0x47464f}}, {"error", {0xba1a1a, 0xffb4ab}}, {"mesa", {0xe3e2e8, 0x0e0e11}}
};

static int variante(ventana *v) {
    return v->marco ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(v->marco), "kv-variante")) : 0;
}

/* NULL con un tema de alto contraste: entonces mandan los colores del escritorio. */
const GdkRGBA *color_kv(ventana *v, const char *papel) {
    static GdkRGBA colores[G_N_ELEMENTS(paleta)];
    int cual = variante(v);
    for (guint i = 0; cual && i < G_N_ELEMENTS(paleta); i++) {
        if (strcmp(paleta[i].nombre, papel)) continue;
        colores[i] = color_gdk(paleta[i].rgb[cual-1]);
        return &colores[i];
    }
    return NULL;
}

/* Formas y tamaños. Las letras van en puntos para que sigan el tamaño que se haya elegido en el escritorio. */
static const char formas[] =
    ".kv-titulo {font-size: 24pt; font-weight: 400;}"
    ".kv-nombre {font-size: 12pt;}"
    ".kv-detalle {font-size: 9.75pt;}"
    ".kv-parrafo {font-size: 11.25pt;}"
    ".kv-aviso-grande {font-size: 15pt;}"
    ".kv-documento {font-size: 12.75pt; font-weight: 500;}"
    ".kv-seccion {font-size: 9.75pt; font-weight: 500;}"
    ".kv-lectura {font-size: 13pt;}"
    ".kv-tecla {padding: 2px 6px; border-radius: 4px; background-color: alpha(currentColor,0.07);}"
    ".kv-orden header button, .kv-orden header button:disabled {color: @theme_fg_color; opacity: 1;}"
    ".kv .kv-pestanas button {min-width: 46px; padding: 5px 6px;}"
    ".kv .kv-pestanas.kv-compactas button {min-width: 22px; padding: 6px 6px;}"
    ".kv headerbar {min-height: 48px; padding: 0 6px;}"
    ".kv headerbar button.kv-icono, .kv-flota button.kv-icono {min-width: 26px; min-height: 26px; padding: 5px; border-radius: 20px;}"
    ".kv-menu button, .kv-menu modelbutton {padding: 5px 10px; min-height: 25px; border-radius: 8px;}"
    ".kv-busqueda {background-color: @theme_bg_color; color: @theme_fg_color;"
    "    border: 1px solid alpha(currentColor,0.24); border-radius: 16px;}"
    ".kv-busqueda button {min-width: 22px; min-height: 24px; padding: 3px 5px; border-radius: 16px;}"
    ".kv-flota {background-color: @theme_bg_color; color: @theme_fg_color; border: 1px solid alpha(currentColor,0.24);"
    "    border-radius: 28px; padding: 4px 8px; margin: 6px; box-shadow: 0 2px 5px alpha(black,0.22);}"
    ".kv-flota entry {min-height: 26px; padding: 3px 6px; border-radius: 13px;}"
    ".kv-flota entry:not(:focus):not(:hover) {background-color: transparent; background-image: none;"
    "    border-color: transparent; box-shadow: none;}"
    ".kv-flota.kv-chica {border-radius: 14px; padding: 3px 12px;}"
    "button.kv-flota {padding: 8px 18px 8px 12px;}"
    "button.kv-abrir {min-height: 38px; padding: 8px 22px 8px 16px; border-radius: 16px; font-size: 11.25pt; font-weight: 500;"
    "    box-shadow: 0 2px 6px alpha(black,0.25);}"
    ".kv-recientes flowboxchild {border-radius: 20px; padding: 10px;}"
    ".kv-recientes progressbar trough, .kv-recientes progressbar progress {min-height: 3px; border-radius: 2px; border: none;}"
    ".kv-ausente {opacity: 0.55;}"
    ".kv-velo {background-color: rgba(0,0,0,0.4);}"
    ".kv-hoja {background-color: @theme_bg_color; border-radius: 28px 28px 0 0;}"
    ".kv-asa {min-width: 32px; min-height: 4px; border-radius: 2px; background-color: alpha(currentColor,0.35);}"
    ".kv .kv-fila {padding: 10px 7px 10px 3px; min-height: 28px; border-radius: 12px; font-size: 11.25pt;}"
    ".kv-selector button {padding: 6px 8px; min-height: 28px; font-size: 9.75pt;}"
    ".kv-tono trough {background-image: linear-gradient(to right, #f00, #ff0, #0f0, #0ff, #00f, #f0f, #f00);}"
    ".kv-tono highlight {background: none; border-color: transparent;}"
    ".kv-marcador-puesto {color: @theme_selected_bg_color;}";

/* Los colores. Cada regla se carga dos veces, bajo la clase del aspecto claro y la del oscuro. */
static const char pintura[] =
    "&.background, &dialog.background {background-color: $superficie; color: $texto;}"
    "& headerbar, &dialog headerbar {background: $superficie_alta; color: $texto; border-color: $contorno; box-shadow: none; text-shadow: none;}"
    "&.kv-en-inicio headerbar {background: $superficie; border-color: transparent;}"
    "& headerbar button.kv-icono, & .kv-flota button.kv-icono, & .kv-plano {background: none; border-color: transparent;"
    "    box-shadow: none; text-shadow: none; -gtk-icon-shadow: none; color: $texto;}"
    "& headerbar button.kv-icono:hover, & headerbar button.kv-icono:checked, & .kv-flota button.kv-icono:hover,"
    "& .kv-flota button.kv-icono:checked, & .kv-plano:hover {background: $superficie_mas_alta;}"
    "& headerbar button.kv-icono:disabled, & .kv-flota button.kv-icono:disabled {color: alpha($texto,0.38);}"
    "& headerbar button.kv-icono:focus, & .kv-flota button:focus, & .kv-plano:focus {outline-color: $acento; outline-style: solid; outline-width: 2px;}"
    "& headerbar button.kv-marcador-puesto, & headerbar button.kv-marcador-puesto:hover {color: $acento;}"
    "& popover.background {background-color: $superficie_alta; color: $texto; border-color: $contorno;}"
    "& popover modelbutton:hover, & .kv-menu button:hover {background: $superficie_mas_alta; color: $texto;}"
    "& .kv-flota, & .kv-busqueda {background-color: $superficie_alta; background-image: none; color: $texto; border-color: $contorno; text-shadow: none;}"
    "& .kv-flota.kv-acento {background-color: $acento_suave; color: $sobre_acento_suave; border-color: transparent;}"
    "& .kv-flota.kv-acento:hover {background-color: shade($acento_suave,0.96);}"
    "& .kv-flota.kv-burbuja {background-color: $acento; color: $sobre_acento; border-color: transparent;}"
    "& button.kv-abrir {background-image: none; background-color: $acento_suave; color: $sobre_acento_suave; border-color: transparent; text-shadow: none;}"
    "& button.kv-abrir:hover {background-color: shade($acento_suave,0.96);}"
    "& button.kv-abrir:focus {outline-color: $acento; outline-style: solid; outline-width: 2px;}"
    "& .kv-inicio, & .kv-inicio viewport, & .kv-lateral {background-color: $superficie; color: $texto;}"
    "& .kv-lateral {border-right: 1px solid $contorno;}"
    "& .kv-lateral treeview, & .kv-lateral treeview.view {background-color: $superficie; color: $texto;}"
    "& .kv-lateral treeview.view:hover {background-color: $superficie_alta;}"
    "& .kv-lateral treeview.view:selected {background-color: $superficie_mas_alta; color: $texto;}"
    "& .kv-suave, & .kv-seccion {color: $texto_suave;}"
    "& .kv-recientes flowboxchild {background-color: transparent; color: $texto; outline: none;}"
    "& .kv-recientes flowboxchild:hover {background-color: $superficie_alta;}"
    "& .kv-recientes flowboxchild:focus {outline-color: $acento; outline-style: solid; outline-width: 2px; outline-offset: -2px;}"
    "& .kv-recientes flowboxchild:active {background-color: $superficie_mas_alta;}"
    "& .kv-busqueda button:checked {background: $acento_suave; color: $sobre_acento_suave; border-color: transparent; box-shadow: none;}"
    "& .kv-recientes progressbar trough {background: $superficie_mas_alta;}"
    "& .kv-recientes progressbar progress {background: $acento;}"
    "& .kv-hoja, & .kv-hoja viewport {background-color: $superficie; color: $texto;}"
    "& .kv-asa {background-color: $contorno;}"
    "& .kv-selector button {background: $superficie_mas_alta; color: $texto; border-color: transparent; box-shadow: none; text-shadow: none;}"
    "& .kv-selector button:checked {background: $acento_suave; color: $sobre_acento_suave;}"
    "& .kv-selector button:focus {outline-color: $acento; outline-style: solid; outline-width: 2px;}"
    "& .kv-pestanas button {background: none; color: $texto_suave; border-color: transparent; box-shadow: none; text-shadow: none; border-radius: 0;}"
    "& .kv-pestanas button:checked {color: $acento; box-shadow: inset 0 -3px $acento;}"
    "& .kv-texto-acento {color: $acento;}"
    "& switch:checked {background: $acento; border-color: $acento;}"
    "& scale highlight {background-color: $acento; border-color: $acento;}"
    "& .kv-tono highlight {background: none; border-color: transparent;}"
    "& .kv-error {color: $error;}"
    "& infobar, & infobar.info > revealer > box, & infobar.info {background-color: $superficie_mas_alta; background-image: none; color: $texto; border-color: $contorno; text-shadow: none;}"
    "& infobar label {color: $texto;}";

static void anadir_regla(GString *s, int cual) {
    const char *raiz = cual == CLARO ? ".kv-claro" : ".kv-oscuro";
    for (const char *p = pintura; *p; p++) {
        if (*p == '&') {
            /* «&dialog» es la propia ventana, si es un diálogo. */
            if (g_str_has_prefix(p+1, "dialog")) { g_string_append_printf(s, "dialog%s", raiz); p += 6; }
            else g_string_append(s, raiz);
        } else if (*p == '$') {
            for (guint i = 0; i < G_N_ELEMENTS(paleta); i++) {
                if (!g_str_has_prefix(p+1, paleta[i].nombre)) continue;
                g_string_append_printf(s, "#%06x", paleta[i].rgb[cual-1]);
                p += strlen(paleta[i].nombre);
                break;
            }
        } else g_string_append_c(s, *p);
    }
}

void cargar_estilo(void) {
    GString *s = g_string_new(formas);
    anadir_regla(s, CLARO);
    anadir_regla(s, OSCURO);
    GtkCssProvider *css = gtk_css_provider_new();
    GError *error = NULL;
    if (!gtk_css_provider_load_from_data(css, s->str, (gssize)s->len, &error)) g_critical("estilo: %s", error->message);
    g_clear_error(&error);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    g_string_free(s, TRUE);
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
    bool alto = contraste(nombre) || contraste(g_getenv("GTK_THEME"));
    if (alto) a = INTERFAZ_SISTEMA;
    g_free(nombre);
    GtkStyleProvider *proveedor = NULL;
    if (a != INTERFAZ_SISTEMA)
        proveedor = GTK_STYLE_PROVIDER(gtk_css_provider_get_named("Adwaita", a == INTERFAZ_OSCURA ? "dark" : NULL));
    dar_estilo(w, proveedor);
    int cual = 0;
    GtkStyleContext *c = gtk_widget_get_style_context(w);
    if (!alto) {
        GdkRGBA fondo;
        cual = gtk_style_context_lookup_color(c, "theme_bg_color", &fondo) &&
               fondo.red+fondo.green+fondo.blue < 1.5 ? OSCURO : CLARO;
    }
    g_object_set_data(G_OBJECT(w), "kv-variante", GINT_TO_POINTER(cual));
    if (cual == CLARO) gtk_style_context_add_class(c, "kv-claro");
    else gtk_style_context_remove_class(c, "kv-claro");
    if (cual == OSCURO) gtk_style_context_add_class(c, "kv-oscuro");
    else gtk_style_context_remove_class(c, "kv-oscuro");
}

/* Lo que se añade después de abrir la ventana: paneles, menús y filas. */
void tema_parte(ventana *v, GtkWidget *w) {
    dar_estilo(w, g_object_get_data(G_OBJECT(v->marco), "kv-estilo"));
}

void tema_ventana(ventana *v, GtkWidget *w) {
    GtkSettings *s = gtk_widget_get_settings(w);
    if (!g_object_get_data(G_OBJECT(w), "kv-vigila-tema")) {
        g_signal_connect_object(s, "notify::gtk-theme-name", G_CALLBACK(al_cambiar_tema), w, G_CONNECT_AFTER);
        g_signal_connect_object(s, "notify::gtk-application-prefer-dark-theme", G_CALLBACK(al_cambiar_tema), w, G_CONNECT_AFTER);
        g_object_set_data(G_OBJECT(w), "kv-vigila-tema", GINT_TO_POINTER(1));
    }
    g_object_set_data(G_OBJECT(w), "kv-aspecto", GINT_TO_POINTER(ajustes_de(v)->interfaz));
    al_cambiar_tema(s, NULL, w);
}

void cambiar_aspecto(ventana *v, modo_interfaz a) {
    preferencias *c = ajustes_de(v);
    c->interfaz = a;
    c->modificado = true;
    GtkApplication *app = gtk_window_get_application(GTK_WINDOW(v->marco));
    for (GList *l = gtk_application_get_windows(app); l; l = l->next) {
        tema_ventana(v, l->data);
        gtk_widget_queue_draw(l->data);
    }
}
