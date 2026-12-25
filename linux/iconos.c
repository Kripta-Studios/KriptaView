/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"

/* Sin el cargador SVG, GTK encuentra los nombres en el tema pero no puede
 * pintar los iconos. Comprobarlo al cargar el propio icono de la aplicación
 * evita abrir un archivo por cada botón. */
static bool con_svg;

void instalar_icono(const char *recurso) {
    GdkPixbuf *icono = gdk_pixbuf_new_from_resource_at_scale(recurso, 128, 128, TRUE, NULL);
    con_svg = icono != NULL;
    if (icono) { gtk_window_set_default_icon(icono); g_object_unref(icono); }
}

bool hay_icono(const char *nombre) {
    return con_svg && gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), nombre);
}

/* Cada control mantiene su nombre accesible y su atajo. El texto breve
 * sustituye solo al dibujo en escritorios con un tema incompleto. */
static const char *alternativa(const char *nombre) {
    static const struct { const char *icono, *texto; } lista[] = {
        {"document-open-symbolic", "Abrir"}, {"document-save-as-symbolic", "Guardar"},
        {"view-list-symbolic", "Panel"}, {"open-menu-symbolic", "☰"},
        {"edit-find-symbolic", "Buscar"}, {"view-more-symbolic", "…"},
        {"go-previous-symbolic", "←"}, {"go-next-symbolic", "→"},
        {"go-up-symbolic", "↑"}, {"go-down-symbolic", "↓"},
        {"zoom-out-symbolic", "−"}, {"zoom-in-symbolic", "+"},
        {"list-remove-symbolic", "−"}, {"list-add-symbolic", "+"},
        {"pan-down-symbolic", "▾"}, {"object-select-symbolic", "✓"},
        {"edit-undo-symbolic", "↶"}, {"edit-redo-symbolic", "↷"},
        {"object-rotate-left-symbolic", "↺"}, {"object-rotate-right-symbolic", "↻"},
        {"format-text-underline-symbolic", "Sub."}, {"format-text-strikethrough-symbolic", "Tachar"},
        {"chat-message-new-symbolic", "Nota"}, {"insert-text-symbolic", "Texto"},
        {"insert-image-symbolic", "Imagen"}, {"document-edit-symbolic", "Anotar"},
        {"window-close-symbolic", "×"}, {"application-certificate-symbolic", "Firmas"}
    };
    for (guint i = 0; i < G_N_ELEMENTS(lista); i++)
        if (g_str_equal(nombre, lista[i].icono)) return T(lista[i].texto);
    return "…";
}

GtkWidget *simbolo(const char *nombre, GtkIconSize tam) {
    if (hay_icono(nombre)) return gtk_image_new_from_icon_name(nombre, tam);
    return gtk_label_new(alternativa(nombre));
}

GtkWidget *boton_simbolo(const char *nombre) {
    if (hay_icono(nombre)) return gtk_button_new_from_icon_name(nombre, GTK_ICON_SIZE_BUTTON);
    return gtk_button_new_with_label(alternativa(nombre));
}
