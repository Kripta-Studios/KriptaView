/* SPDX-License-Identifier: AGPL-3.0-only */
#include "pruebas_gtk.h"

/* La espera y el dibujo usan el mismo fondo. La salida de impresión conserva el original. */
static void comprobar_papel(ventana *v) {
    const char *flujo = "0 g 2 2 16 16 re f 1 0 0 rg 22 2 16 16 re f\n"
                        "0 g BT /F 18 Tf 2 28 Td (Marea) Tj ET\n";
    char *contenido = g_strdup_printf("<< /Length %zu >>\nstream\n%sendstream", strlen(flujo), flujo);
    const char *obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 64 48] /Resources << /Font << /F 5 0 R >> >> /Contents 4 0 R >>",
        contenido, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>"
    };
    size_t n;
    uint8_t *pdf = pdf_de(obj, G_N_ELEMENTS(obj), &n);
    kv_doc *doc = pdf ? kv_doc_abrir_memoria(pdf, n, NULL) : NULL;
    COMPROBAR(doc, "abrir la lámina de color");
    kv_tema antes = v->doc->tema;
    kv_tema temas[] = {KV_CLARO, KV_SEPIA, KV_OSCURO, KV_INVERTIR,
                       kv_tema_fondo_propio(0), kv_tema_fondo_propio(0x173757), kv_tema_fondo_propio(0xf4c590)};
    kv_pintar p = {.ancho=64, .alto=48, .w=64, .h=48, .pixel=KV_BGRA, .hilos=1};
    uint32_t px[64*48] = {0}, original[64*48] = {0};
    for (guint i = 0; doc && i < G_N_ELEMENTS(temas); ++i) {
        cambiar_papel(v, temas[i]);
        p.tema = v->doc->tema;
        COMPROBAR(p.tema == temas[i] && !kv_doc_pintar(doc, &p, (uint8_t *)px, 64*4),
                  "dibujar la lámina con el color %u", i);
        unsigned fondo_rgb = kv_tema_color(p.tema, 0xffffff);
        COMPROBAR((px[40*64+56] & 0xffffff) == fondo_rgb &&
                  (px[40*64+10] & 0xffffff) == kv_tema_color(p.tema, 0) &&
                  (px[40*64+30] & 0xffffff) == kv_tema_color(p.tema, 0xff0000),
                  "papel, tinta y recuadro de color de la opción %u", i);
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1, 1);
        cairo_t *cr = cairo_create(s);
        color_papel(cr, p.tema);
        cairo_paint(cr);
        cairo_surface_flush(s);
        COMPROBAR((*(uint32_t *)cairo_image_surface_get_data(s) & 0xffffff) == fondo_rgb,
                  "el fondo a la espera de las piezas usa el papel %u", i);
        cairo_destroy(cr);
        cairo_surface_destroy(s);
        if (!i) {
            memcpy(original, px, sizeof(px));
            int tinta = 0;
            for (int j = 0; j < 24*64; ++j) tinta += (px[j] & 0xffffff) < 0x808080;
            COMPROBAR(tinta > 40, "Helvetica sin incrustar debe dejar letras visibles (%d píxeles)", tinta);
        }
    }
    p.tema = KV_CLARO;
    COMPROBAR(doc && !kv_doc_pintar(doc, &p, (uint8_t *)px, 64*4) && !memcmp(original, px, sizeof(px)),
              "el dibujo para imprimir conserva el original en otro modo de lectura");
    cambiar_papel(v, antes);
    if (doc) kv_doc_cerrar(doc);
    free(pdf);
    g_free(contenido);
}

static bool fondo(GtkWidget *w, GdkRGBA *c) {
    return gtk_style_context_lookup_color(gtk_widget_get_style_context(w), "theme_bg_color", c);
}

bool prueba_colores(ventana *v, ventana *otra) {
    GtkSettings *s = gtk_widget_get_settings(v->marco);
    kv_tema original = v->doc->tema;
    int pagina = kv_vista_pagina(otra->doc->vista);
    COMPROBAR(otra->doc->tema == original && original == KV_SEPIA, "usar el último papel al abrir una ventana");
    comprobar_papel(otra);
    gboolean oscuro, despues;
    g_object_get(s, "gtk-application-prefer-dark-theme", &oscuro, NULL);
    GdkRGBA inicio = {0}, actual = {0};
    bool comparar = fondo(v->barra, &inicio);
    cambiar_papel(otra, KV_OSCURO);
    g_object_get(s, "gtk-application-prefer-dark-theme", &despues, NULL);
    COMPROBAR(otra->doc->tema == KV_OSCURO && v->doc->tema == original && oscuro == despues,
              "oscurecer solo el papel de una ventana");
    COMPROBAR(!comparar || (fondo(otra->barra, &actual) && gdk_rgba_equal(&inicio, &actual)),
              "el papel no cambia el color de la cabecera");
    activar(otra, "tema");
    COMPROBAR(otra->doc->tema == KV_INVERTIR, "pasar de gris oscuro a inversión");
    activar(otra, "tema");
    COMPROBAR(otra->doc->tema == KV_CLARO, "volver a los colores originales con el teclado");
    if (!g_getenv("GTK_THEME")) {
        g_object_set(s, "gtk-theme-name", "Adwaita", NULL);
        cambiar_aspecto(otra, INTERFAZ_OSCURA);
        GtkWidget *pop = GTK_WIDGET(gtk_menu_button_get_popover(GTK_MENU_BUTTON(otra->menu)));
        GtkWidget *controles[] = {v->barra, otra->barra, otra->pagina, otra->miniaturas, pop};
        for (guint i = 0; i < G_N_ELEMENTS(controles); ++i) {
            GtkWidget *w = controles[i];
            COMPROBAR(w && fondo(w, &actual) && actual.red < .5 && actual.green < .5 && actual.blue < .5,
                      "oscurecer el control %u de la interfaz", i);
        }
        COMPROBAR(otra->doc->tema == KV_CLARO && v->doc->tema == original, "la interfaz oscura no invierte el papel");
        g_object_set(s, "gtk-theme-name", "HighContrast", NULL);
        COMPROBAR(!g_object_get_data(G_OBJECT(otra->barra), "kv-estilo") &&
                  !g_object_get_data(G_OBJECT(otra->pagina), "kv-estilo"), "respetar el alto contraste");
        g_object_set(s, "gtk-theme-name", "Adwaita", NULL);
        COMPROBAR(fondo(otra->barra, &actual) && actual.red < .5, "retomar el aspecto elegido");
        cambiar_aspecto(v, INTERFAZ_CLARA);
        COMPROBAR(fondo(otra->barra, &actual) && actual.red > .5, "forzar el aspecto claro");
        cambiar_aspecto(v, INTERFAZ_SISTEMA);
        gtk_settings_reset_property(s, "gtk-theme-name");
    }
    COMPROBAR(otra->doc->tema == KV_CLARO && kv_vista_pagina(otra->doc->vista) == pagina &&
              !g_object_get_data(G_OBJECT(otra->miniaturas), "kv-estilo"),
              "volver al aspecto del sistema sin mover la página");
    cambiar_aspecto(v, INTERFAZ_OSCURA);
    cambiar_papel(otra, kv_tema_fondo_propio(0x164056));
    return !fallos;
}
