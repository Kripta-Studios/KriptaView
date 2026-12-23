/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <string.h>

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
    kv_tema tema = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "kv-papel"));
    char *nombre = NULL;
    g_object_get(ajustes, "gtk-theme-name", &nombre, NULL);
    if (contraste(nombre) || contraste(g_getenv("GTK_THEME"))) tema = KV_CLARO;
    g_free(nombre);
    GtkStyleProvider *oscuro = NULL;
    if (tema == KV_OSCURO)
        oscuro = GTK_STYLE_PROVIDER(gtk_css_provider_get_named("Adwaita", "dark"));
    dar_estilo(w, oscuro);
    GtkStyleContext *c = gtk_widget_get_style_context(w);
    if (tema == KV_SEPIA) gtk_style_context_add_class(c, "kv-sepia");
    else gtk_style_context_remove_class(c, "kv-sepia");
}

void tema_ventana(ventana *v, GtkWidget *w) {
    kv_tema t = v->doc ? v->doc->tema : KV_CLARO;
    if (g_object_get_data(G_OBJECT(w), "kv-papel") == GINT_TO_POINTER(t)) return;
    GtkSettings *s = gtk_widget_get_settings(w);
    if (!g_object_get_data(G_OBJECT(w), "kv-vigila-tema")) {
        g_signal_connect_object(s, "notify::gtk-theme-name", G_CALLBACK(al_cambiar_tema), w, 0);
        g_object_set_data(G_OBJECT(w), "kv-vigila-tema", GINT_TO_POINTER(1));
    }
    g_object_set_data(G_OBJECT(w), "kv-papel", GINT_TO_POINTER(t));
    al_cambiar_tema(s, NULL, w);
}
