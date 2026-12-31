/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los mismos iconos que en el teléfono: android/res/drawable/ic_*.xml, en una cuadrícula de 24 y con un trazo de 1,8.
 * Se dibujan con el color del texto del control. Así no dependen del tema de iconos ni de que haya cargador de SVG. */
#include "lector.h"
#include <math.h>
#include <string.h>

typedef enum pincel { LINEA = 1, RELLENO, AMBOS } pincel;
typedef struct trazado { const char *nombre; pincel modo; const char *d; } trazado;

static const trazado trazados[] = {
    {"abrir", LINEA, "M3.5,19V5.5h6l2,2.5h9V19z"},
    {"abrir", LINEA, "M12,11v5"},
    {"abrir", LINEA, "M9.5,13.5h5"},
    {"acercar", LINEA, "M5,12h14"},
    {"acercar", LINEA, "M12,5v14"},
    {"ajustes", LINEA, "M4,7h9"},
    {"ajustes", LINEA, "M17,7h3"},
    {"ajustes", LINEA, "M4,17h3"},
    {"ajustes", LINEA, "M11,17h9"},
    {"ajustes", LINEA, "M15,5a2,2 0 1,0 0,4a2,2 0 1,0 0,-4z"},
    {"ajustes", LINEA, "M9,15a2,2 0 1,0 0,4a2,2 0 1,0 0,-4z"},
    {"alejar", LINEA, "M5,12h14"},
    {"atras", LINEA, "M20,12H4.5"},
    {"atras", LINEA, "M11,5l-7,7l7,7"},
    {"bajar", LINEA, "M5.5,9l6.5,6.5l6.5,-6.5"},
    {"buscar", LINEA, "M10.5,4a6.5,6.5 0 1,0 0,13a6.5,6.5 0 1,0 0,-13z"},
    {"buscar", LINEA, "M15.3,15.3L20,20"},
    {"cerrar", LINEA, "M6,6l12,12"},
    {"cerrar", LINEA, "M18,6L6,18"},
    {"compartir", LINEA, "M12,15V4"},
    {"compartir", LINEA, "M8,7.5l4,-4l4,4"},
    {"compartir", LINEA, "M7,11H5.5v9h13v-9H17"},
    {"completa", LINEA, "M4,9V4h5"},
    {"completa", LINEA, "M15,4h5v5"},
    {"completa", LINEA, "M20,15v5h-5"},
    {"completa", LINEA, "M9,20H4v-5"},
    {"continua", LINEA, "M7,2.5v6.5h10V2.5"},
    {"continua", LINEA, "M7,21.5V13h10v8.5"},
    {"deshacer", LINEA, "M4.5,9h9.5a5,5 0 0,1 0,10h-4"},
    {"deshacer", LINEA, "M8.5,5L4.5,9l4,4"},
    {"doble", LINEA, "M3,5h9v14H3z"},
    {"doble", LINEA, "M12,5h9v14h-9z"},
    {"expandir", LINEA, "M9,6l6,6l-6,6"},
    {"girar", LINEA, "M19.5,12a7.5,7.5 0 1,1 -2.4,-5.5"},
    {"girar", LINEA, "M17.5,2.8v4h-4"},
    {"hecho", LINEA, "M5,12.5l4.5,4.5l9.5,-10"},
    {"imprimir", LINEA, "M7,8.5V4h10v4.5"},
    {"imprimir", LINEA, "M7,17H4V8.5h16V17h-3"},
    {"imprimir", LINEA, "M7,14h10v6H7z"},
    {"indice", LINEA, "M9,6h11"},
    {"indice", LINEA, "M9,12h11"},
    {"indice", LINEA, "M9,18h11"},
    {"indice", RELLENO, "M3.6,6a1.2,1.2 0 1,0 2.4,0a1.2,1.2 0 1,0 -2.4,0z"},
    {"indice", RELLENO, "M3.6,12a1.2,1.2 0 1,0 2.4,0a1.2,1.2 0 1,0 -2.4,0z"},
    {"indice", RELLENO, "M3.6,18a1.2,1.2 0 1,0 2.4,0a1.2,1.2 0 1,0 -2.4,0z"},
    {"lapiz", LINEA, "M4.5,19.5l1,-4.5L16,4.5l3.5,3.5L9,18.5z"},
    {"lapiz", LINEA, "M13.5,7l3.5,3.5"},
    {"info", LINEA, "M12,3.5a8.5,8.5 0 1,0 0,17a8.5,8.5 0 1,0 0,-17z"},
    {"info", LINEA, "M12,11v5"},
    {"info", RELLENO, "M10.9,8a1.1,1.1 0 1,0 2.2,0a1.1,1.1 0 1,0 -2.2,0z"},
    {"marcado", AMBOS, "M7,4.5h10v15l-5,-3.8l-5,3.8z"},
    {"marcador", LINEA, "M7,4.5h10v15l-5,-3.8l-5,3.8z"},
    {"mas", RELLENO, "M10.4,5.5a1.6,1.6 0 1,0 3.2,0a1.6,1.6 0 1,0 -3.2,0z"},
    {"mas", RELLENO, "M10.4,12a1.6,1.6 0 1,0 3.2,0a1.6,1.6 0 1,0 -3.2,0z"},
    {"mas", RELLENO, "M10.4,18.5a1.6,1.6 0 1,0 3.2,0a1.6,1.6 0 1,0 -3.2,0z"},
    {"pagina", LINEA, "M6.5,3.5h11v17h-11z"},
    {"paginas", LINEA, "M4.5,4.5h6v6h-6z"},
    {"paginas", LINEA, "M13.5,4.5h6v6h-6z"},
    {"paginas", LINEA, "M4.5,13.5h6v6h-6z"},
    {"paginas", LINEA, "M13.5,13.5h6v6h-6z"},
    {"quitar", LINEA, "M5,7h14"},
    {"quitar", LINEA, "M9.5,7V4.5h5V7"},
    {"quitar", LINEA, "M7,7l0.8,12.5h8.4L17,7"},
    {"rehacer", LINEA, "M19.5,9h-9.5a5,5 0 0,0 0,10h4"},
    {"rehacer", LINEA, "M15.5,5L19.5,9l-4,4"},
    {"subir", LINEA, "M5.5,15l6.5,-6.5l6.5,6.5"},
    {"volver", LINEA, "M9,5L4.5,9.5L9,14"},
    {"volver", LINEA, "M4.5,9.5H14a5,5 0 0,1 0,10H8"}
};

static double leer(const char **s) {
    while (**s == ' ' || **s == ',') (*s)++;
    char *fin;
    double x = g_ascii_strtod(*s, &fin);
    *s = fin;
    return x;
}

/* Arco de SVG sin girar y con los dos radios iguales, que es lo único que usan los iconos. */
static void arco(cairo_t *cr, double r, bool grande, bool horario, double x, double y) {
    double x0, y0;
    cairo_get_current_point(cr, &x0, &y0);
    double dx = (x-x0)/2, dy = (y-y0)/2, mitad = hypot(dx, dy);
    if (mitad < 1e-9) return;
    r = fmax(r, mitad);
    double h = sqrt(r*r - mitad*mitad)/mitad;
    if (grande == horario) h = -h;
    double cx = x0+dx-h*dy, cy = y0+dy+h*dx;
    double a = atan2(y0-cy, x0-cx), b = atan2(y-cy, x-cx);
    if (horario) cairo_arc(cr, cx, cy, r, a, b);
    else cairo_arc_negative(cr, cx, cy, r, a, b);
}

static void recorrer(cairo_t *cr, const char *s) {
    char orden = 'M';
    double x, y;
    cairo_new_path(cr);
    while (*s) {
        if (*s == ' ' || *s == ',') { s++; continue; }
        if (g_ascii_isalpha(*s)) {
            orden = *s++;
            if (orden == 'z' || orden == 'Z') cairo_close_path(cr);
            continue;
        }
        const char *antes = s;
        switch (orden) {
        case 'M': x = leer(&s); y = leer(&s); cairo_move_to(cr, x, y); orden = 'L'; break;
        case 'L': x = leer(&s); y = leer(&s); cairo_line_to(cr, x, y); break;
        case 'l': x = leer(&s); y = leer(&s); cairo_rel_line_to(cr, x, y); break;
        case 'h': cairo_rel_line_to(cr, leer(&s), 0); break;
        case 'v': cairo_rel_line_to(cr, 0, leer(&s)); break;
        case 'H': cairo_get_current_point(cr, &x, &y); cairo_line_to(cr, leer(&s), y); break;
        case 'V': cairo_get_current_point(cr, &x, &y); cairo_line_to(cr, x, leer(&s)); break;
        case 'A': case 'a': {
            double r = leer(&s);
            leer(&s);
            leer(&s);
            bool grande = leer(&s) != 0, horario = leer(&s) != 0;
            double x0 = 0, y0 = 0;
            if (orden == 'a') cairo_get_current_point(cr, &x0, &y0);
            x = leer(&s);
            y = leer(&s);
            arco(cr, r, grande, horario, x0+x, y0+y);
            break;
        }
        default: return;
        }
        if (s == antes) return;
    }
}

bool pintar_trazo(cairo_t *cr, const char *nombre, double lado) {
    bool hay = false;
    cairo_save(cr);
    cairo_scale(cr, lado/24., lado/24.);
    cairo_set_line_width(cr, 1.8);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    for (guint i = 0; i < G_N_ELEMENTS(trazados); i++) {
        const trazado *t = &trazados[i];
        if (strcmp(t->nombre, nombre)) continue;
        hay = true;
        recorrer(cr, t->d);
        if (t->modo & RELLENO) cairo_fill_preserve(cr);
        if (t->modo & LINEA) cairo_stroke(cr);
        cairo_new_path(cr);
    }
    cairo_restore(cr);
    return hay;
}

static gboolean dibujar(GtkWidget *w, cairo_t *cr, gpointer datos) {
    (void)datos;
    const char *nombre = g_object_get_data(G_OBJECT(w), "trazo");
    int lado = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "lado"));
    GtkStyleContext *c = gtk_widget_get_style_context(w);
    GdkRGBA color;
    gtk_style_context_get_color(c, gtk_style_context_get_state(c), &color);
    cairo_translate(cr, floor((gtk_widget_get_allocated_width(w)-lado)/2.), floor((gtk_widget_get_allocated_height(w)-lado)/2.));
    gdk_cairo_set_source_rgba(cr, &color);
    pintar_trazo(cr, nombre, lado);
    return FALSE;
}

GtkWidget *icono(const char *nombre, int lado) {
    GtkWidget *w = gtk_drawing_area_new();
    gtk_widget_set_has_window(w, FALSE);
    gtk_widget_set_size_request(w, lado, lado);
    g_object_set_data(G_OBJECT(w), "lado", GINT_TO_POINTER(lado));
    g_object_set_data_full(G_OBJECT(w), "trazo", g_strdup(nombre), g_free);
    g_signal_connect(w, "draw", G_CALLBACK(dibujar), NULL);
    return w;
}

void cambiar_icono(GtkWidget *w, const char *nombre) {
    if (!g_strcmp0(g_object_get_data(G_OBJECT(w), "trazo"), nombre)) return;
    g_object_set_data_full(G_OBJECT(w), "trazo", g_strdup(nombre), g_free);
    gtk_widget_queue_draw(w);
}

/* La misma página con la cerradura que el icono de la aplicación, de un solo color y centrada en un cuadrado. */
void pintar_emblema(cairo_t *cr, double lado) {
    cairo_save(cr);
    cairo_scale(cr, lado/640., lado/640.);
    cairo_translate(cr, -192, -192);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    recorrer(cr, "M356,236L556,236L556,324a64,64 0 0,0 64,64L708,388L708,748a40,40 0 0,1 -40,40L356,788a40,40 0 0,1 -40,-40"
                 "L316,276a40,40 0 0,1 40,-40zM512,444a76,76 0 0,1 42,139l26,109a14,14 0 0,1 -14,17L458,709"
                 "a14,14 0 0,1 -14,-17l26,-109a76,76 0 0,1 42,-139z");
    cairo_fill(cr);
    recorrer(cr, "M580,236l128,128L620,364a40,40 0 0,1 -40,-40z");
    cairo_fill(cr);
    cairo_restore(cr);
}
