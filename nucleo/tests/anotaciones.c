/* SPDX-License-Identifier: AGPL-3.0-only */
/* Anotaciones: crear, cambiar y borrar, guardando en un fichero nuevo que se vuelve a abrir y se dibuja. */
#include <locale.h>
#include <unistd.h>

#include "prueba.h"

/* Tres páginas: derecha, girada 90 con /UserUnit 2 y girada 270. La primera, con anotaciones de otros programas. */
static const char *const OBJ[] = {
    "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [20 0 R] /DA (/Helv 0 Tf 0 g) >> >>",
    "<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 /MediaBox [0 0 300 300] >>",
    "<< /Type /Page /Parent 2 0 R /Contents 6 0 R /Annots 7 0 R >>",
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Rotate 90 /UserUnit 2 >>",
    "<< /Type /Page /Parent 2 0 R /Rotate 270 /Annots 7 0 R >>",
    "<< /Length 28 >>\nstream\n0 g 100 280 30 10 re f      \nendstream",
    "[8 0 R 9 0 R 10 0 R 11 0 R 12 0 R 13 0 R 14 0 R 15 0 R 16 0 R 17 0 R 18 0 R "
    "<< /Subtype /Highlight /Contents (suelta) /Rect [0 0 9 9] >> 19 0 R 20 0 R]",
    /* 8: en el orden de la norma y con ventana, respuesta, respuesta de la respuesta y marca de revisión */
    "<< /Subtype /Highlight /Rect [10 100 60 110] /QuadPoints [10 100 60 100 60 110 10 110] /C [0 1 0] /CA 0.5 /Popup 9 0 R /T (Eva) /M (D:20240131120000Z) >>",
    "<< /Subtype /Popup /Parent 8 0 R /Contents (de la ventana) /Rect [0 0 9 9] >>",
    "<< /Subtype /Text /IRT 8 0 R /Contents (respuesta) /Rect [10 100 20 110] >>",
    "<< /Subtype /Text /IRT 10 0 R /RT /R /Contents (otra) /Rect [10 100 20 110] >>",
    "<< /Subtype /Text /IRT 8 0 R /StateModel (Review) /State (Accepted) /Contents (Aceptado) /Rect [10 100 20 110] >>",
    "<< /Subtype /Square /IRT 8 0 R /RT /Group /Contents (del grupo) /Rect [70 100 80 110] >>",
    "<< /Subtype /Ink /InkList [[10 60 40 60] [] [50 50 50 60 60 60 60 50]] /BS << /W 4 >> /Rect [5 45 65 65] >>",
    "<< /Subtype /FreeText /Rect [100 40 200 80] /RD [40 5 5 5] /CL [102 42 130 60 140 60] /LE /OpenArrow /DA (0 0 1 rg /Cour 9 Tf) "
    "/DS (color:#00F) /RC (<body><p>Con <b>formato</b></p></body>) /C [1 1 0.5] /BS << /W 2 >> >>",
    "<< /Subtype /Underline /Rect [10 20 60 30] /QuadPoints [10 20 60 20 10 30 60 30] /F 128 /Contents (cerrada) /C [1 0 0] >>",
    "<< /Subtype /StrikeOut /Rect [10 20 60 30] /C [0 0 0 1] >>",
    "<< /Subtype /Text /Rect [250 10 250 10] /F 28 /Contents (vieja) /C [0.5] >>",
    "<< /Subtype /Highlight /Rect [0 0 1 1] /QuadPoints [1 (a) 3] /InkList 19 0 R /C 19 0 R /CA (x) >>",
    "<< /Subtype /Widget /FT /Tx /T (campo) /Rect [200 200 290 220] >>",
};
enum { N = sizeof(OBJ) / sizeof(*OBJ), LADO = 300 };

static char ruta[64], ruta2[64];
#ifdef KV_MOTOR_FUNDE
enum { FUNDE = 1 };
#else
enum { FUNDE = 0 }; /* este motor no funde lo que pinta un aspecto con la página */
#endif

static bool vale(const char *a, const char *b) { return a && b ? strcmp(a, b) == 0 : a == b; }

static const kv_nota *nota(const kv_nota *v, int n, int id) {
    for (int i = 0; i < n; i++)
        if (v[i].id == id) return &v[i];
    static const kv_nota nada = {.tipo = "", .texto = "(no está)", .color = -2};
    COMPROBAR(false, "falta la nota %d", id);
    return &nada;
}

static bool esta(kv_doc *d, int pagina, const char *texto) {
    kv_nota *v;
    int n = kv_doc_notas(d, pagina, &v);
    bool r = false;
    for (int i = 0; i < n; i++) r |= vale(v[i].texto, texto);
    kv_notas_liberar(v, n);
    return r;
}

static uint8_t px[LADO * LADO * 4];
static void pintar(kv_doc *d, int pagina) {
    float w, h;
    kv_doc_tam(d, pagina, &w, &h);
    kv_pintar p = {.pagina = pagina, .ancho = (int)w, .alto = (int)h, .w = LADO, .h = LADO, .hilos = 1};
    /* el motor escribe con printf dónde va cada aspecto, y con coma decimal no lo entiende */
    char idioma[64];
    snprintf(idioma, sizeof(idioma), "%s", setlocale(LC_NUMERIC, NULL));
    setlocale(LC_NUMERIC, "C");
    COMPROBAR(kv_doc_pintar(d, &p, px, LADO * 4) == 0, "pintar %d", pagina);
    setlocale(LC_NUMERIC, idioma);
}
static uint32_t pixel(int x, int y) {
    const uint8_t *q = px + (y * LADO + x) * 4;
    return (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
}
static bool parecido(uint32_t a, uint32_t b) { /* cada motor suaviza los bordes a su manera */
    for (int i = 0; i < 24; i += 8)
        if (abs((int)(a >> i & 255) - (int)(b >> i & 255)) > 60) return false;
    return true;
}
static int tinta(int x0, int y0, int x1, int y1, uint32_t color) { /* 0: lo que no sea blanco */
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) n += color ? parecido(pixel(x, y), color) : pixel(x, y) != 0xFFFFFF;
    return n;
}

static kv_cuad cuad(float x0, float y0, float x1, float y1) { return (kv_cuad){{x0, x1, x1, x0}, {y0, y0, y1, y1}}; }

static kv_doc *guardar_y_abrir(kv_doc *d, const kv_edicion *c, const char *r) {
    kv_err e = kv_doc_guardar(d, c, r, -1);
    COMPROBAR(e == KV_OK, "guardar: %d", e);
    kv_doc_cerrar(d);
    d = kv_doc_abrir(r, &e);
    COMPROBAR(d, "reabrir: %d", e);
    return d;
}

static bool mismo_cuadro(const kv_cuad *a, const kv_cuad *b) {
    bool r = true;
    for (int i = 0; i < 4; i++) r &= fabsf(a->x[i] - b->x[i]) < 0.01f && fabsf(a->y[i] - b->y[i]) < 0.01f;
    return r;
}

/* Los renglones que se anuncian son los que se escriben: se buscan en el fichero los «1 0 0 1 x y Tm <...> Tj». */
static void renglones(const uint8_t *pdf, size_t n) {
    static const kv_nota_nueva v[] = {
        {.clase = KV_NOTA_TEXTO, .caja = {20, 30, 90, 31}, .texto = "Una frase larga, con «comillas» y 5 €\r\n\nque se parte"},
        {.clase = KV_NOTA_TEXTO, .caja = {20, 30, 0, 0}, .texto = "Sin ancho\ny otra más larga que la primera", .cuerpo = 9.5f},
        {.clase = KV_NOTA_TEXTO, .caja = {200, 30, 0, 0}, .texto = "pegada al borde derecho de la página", .cuerpo = 20},
        {.clase = KV_NOTA_TEXTO, .caja = {20, 30, 200, 280}, .texto = "Sobra caja", .cuerpo = 30},
        {.pagina = 1, .clase = KV_NOTA_TEXTO, .caja = {20, 30, 80, 31}, .texto = "En una página girada, igual"},
        {.pagina = 2, .clase = KV_NOTA_TEXTO, .caja = {20, 30, 80, 31}, .texto = "Y en otra con escala"},
        {.pagina = 2, .clase = KV_NOTA_TEXTO, .caja = {20, 30, 0, 0}, .texto = "Y sin ancho"},
    };
    for (size_t i = 0; i < sizeof(v) / sizeof(*v); i++) {
        kv_err e;
        kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
        if (!d) abort();
        kv_nota_renglones *l;
        int id = 0;
        COMPROBAR(kv_nota_lineas(d, &v[i], &l) == KV_OK && l->n > 0, "renglones de %zu", i);
        d = guardar_y_abrir(d, &(kv_edicion){.nuevas = &v[i], .n_nuevas = 1, .ids = &id}, ruta);
        if (!d || !l) abort();
        kv_nota *w;
        int k = kv_doc_notas(d, v[i].pagina, &w);
        kv_rect c = nota(w, k, id)->caja;
        COMPROBAR(fabsf(c.x0 - l->caja.x0) < 0.02f && fabsf(c.y0 - l->caja.y0) < 0.02f && fabsf(c.x1 - l->caja.x1) < 0.02f &&
                      fabsf(c.y1 - l->caja.y1) < 0.02f, "caja de %zu: %g %g %g %g y no %g %g %g %g", i, (double)c.x0, (double)c.y0,
                  (double)c.x1, (double)c.y1, (double)l->caja.x0, (double)l->caja.y0, (double)l->caja.x1, (double)l->caja.y1);
        kv_notas_liberar(w, k);
        kv_doc_cerrar(d);

        FILE *f = fopen(ruta, "rb");
        char *b = calloc(1, n + 65536);
        if (!f || !b) abort();
        size_t m = fread(b, 1, n + 65535, f);
        fclose(f);
        int hay = 0;
        double u = 0.0; /* escala de la página, por el cuerpo de la letra */
        for (char *p = b + n; p < b + m; p++) {
            double z, x, y;
            char s[256] = "";
            if (memcmp(p, "/KvF ", 5) == 0 && sscanf(p, "/KvF %lf Tf", &z) == 1) u = (v[i].cuerpo > 0 ? (double)v[i].cuerpo : 12.0) / z;
            int t = 0;
            if (sscanf(p, "1 0 0 1 %lf %lf Tm <%n%255[0-9A-Fa-f]", &x, &y, &t, s) < 2 || t == 0) continue;
            if (++hay > l->n) break;
            const kv_nota_linea *r = &l->v[hay - 1];
            double alto = (double)(l->caja.y1 - l->caja.y0);
            COMPROBAR(fabs(x * u + (double)l->caja.x0 - (double)r->x) < 0.02 && fabs(alto - y * u + (double)l->caja.y0 - (double)r->y) < 0.02,
                      "renglón %d de %zu en %g, %g y no en %g, %g", hay, i, x, y, (double)r->x, (double)r->y);
            size_t letras = 0;
            for (const char *q = r->texto; *q; q++) letras += (*q & 0xC0) != 0x80;
            COMPROBAR(letras == strlen(s) / 2, "renglón %d de %zu: «%s» y no <%s>", hay, i, r->texto, s);
        }
        COMPROBAR(hay == l->n, "%zu: se escriben %d renglones y se anuncian %d", i, hay, l->n);
        if (i == 0) COMPROBAR(vale(l->v[2].texto, "«comillas»") && vale(l->v[3].texto, "y 5 €"), "«%s» «%s»", l->v[2].texto, l->v[3].texto);
        free(b);
        free(l);
    }
}

/* Si dice que admite otro color, se guarda; si no, no. */
static void recolorear(void) {
    static const char *const obj[] = {
        "<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 300 300] >>",
        "<< /Type /Page /Parent 2 0 R /Annots [4 0 R 5 0 R 6 0 R 7 0 R 8 0 R 9 0 R] >>",
        "<< /Subtype /Ink /Rect [10 10 50 50] /Contents (sin puntos) >>",
        "<< /Subtype /Ink /Rect [10 10 50 50] /InkList [[10 10 50 50]] >>",
        "<< /Subtype /FreeText /Rect [10 10 50 50] /Contents <FEFF65E5672C> >>",
        "<< /Subtype /FreeText /Rect [10 10 50 50] /Contents (cabe) >>",
        "<< /Subtype /Highlight /Rect [10 10 50 50] /Contents <FEFF65E5672C> >>",
        "<< /Subtype /Highlight /Rect [10 10 50 50] /F 64 /Contents (cerrada) >>",
    };
    static const bool bien[] = {false, true, false, true, true, false};
    size_t n;
    uint8_t *pdf = pdf_de(obj, 9, &n);
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_nota *w;
    int k = d ? kv_doc_notas(d, 0, &w) : 0;
    COMPROBAR(k == 6, "%d notas", k);
    for (int i = 0; i < k && k == 6; i++) {
        kv_nota_cambio c = {0, 4 + i, false, 0x00AA00, NULL, NULL};
        e = kv_doc_guardar(d, &(kv_edicion){.notas = &c, .n_notas = 1}, ruta, -1);
        COMPROBAR(w[i].recolorea == bien[i] && (e == KV_OK) == bien[i], "nota %d: %d, %d", 4 + i, w[i].recolorea, e);
    }
    if (k) kv_notas_liberar(w, k);
    if (d) kv_doc_cerrar(d);
    free(pdf);
}

static void crear(const uint8_t *pdf, size_t n) {
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    COMPROBAR(d, "abrir: %d", e);
    if (!d) return;
    /* dos renglones que se pisan; el segundo, de derecha a izquierda */
    const kv_cuad dos[2] = {cuad(90, 5, 140, 25), cuad(140, 20, 90, 35)}, uno = cuad(10, 50, 60, 70), otro = cuad(20, 40, 120, 60);
    const kv_punto pt[] = {{200, 40}, {210, 60}, {220, 40}, {230, 60}, {250, 80}, {260, 45}, {290, 45}};
    const int tramos[] = {4, 1, 2};
    kv_nota_nueva v[] = {
        {.clase = KV_NOTA_RESALTADO, .color = 0xFFFF00, .cuadros = dos, .n_cuadros = 2, .texto = "Ojo\r\nañadido 日本", .autor = "Íñigo\n"},
        {.clase = KV_NOTA_SUBRAYADO, .color = 0xFF0000, .cuadros = &uno, .n_cuadros = 1},
        {.clase = KV_NOTA_TACHADO, .color = 0x0000FF, .cuadros = &uno, .n_cuadros = 1, .opacidad = 0.5f},
        {.clase = KV_NOTA_ICONO, .color = 0xFFCC00, .caja = {150, 5, 0, 0}, .texto = "Una nota"},
        {.clase = KV_NOTA_TEXTO, .color = 0x008000, .caja = {150, 100, 220, 101}, .texto = "Texto (libre) en\nvarios renglones, €"},
        {.clase = KV_NOTA_TRAZO, .color = 0xFF00FF, .puntos = pt, .n_puntos = 7, .tramos = tramos, .n_tramos = 3, .grosor = 3},
        {.pagina = 1, .clase = KV_NOTA_SUBRAYADO, .color = 0xFF0000, .cuadros = &otro, .n_cuadros = 1},
        {.pagina = 1, .clase = KV_NOTA_TEXTO, .color = 0, .caja = {20, 100, 0, 0}, .texto = "IIIIIIIIII", .cuerpo = 20},
        {.pagina = 1, .clase = KV_NOTA_ICONO, .color = 0xFFCC00, .caja = {150, 10, 0, 0}},
        {.pagina = 2, .clase = KV_NOTA_TEXTO, .color = 0, .caja = {20, 100, 0, 0}, .texto = "IIIIIIIIII", .cuerpo = 20},
    };
    enum { NUEVAS = sizeof(v) / sizeof(*v) };
    int ids[NUEVAS];
    const kv_cambio campo = {20, "Relleno"};
    const kv_edicion c = {.campos = &campo, .n_campos = 1, .nuevas = v, .n_nuevas = NUEVAS, .ids = ids};
    d = guardar_y_abrir(d, &c, ruta);
    if (!d) return;

    FILE *f = fopen(ruta, "rb");
    uint8_t *copia = malloc(n);
    COMPROBAR(f && fread(copia, 1, n, f) == n && memcmp(copia, pdf, n) == 0, "el original, intacto");
    if (f) fclose(f);
    free(copia);

    kv_nota *w;
    int k = kv_doc_notas(d, 0, &w);
    const kv_nota *a = nota(w, k, ids[0]);
    COMPROBAR(a->clase == KV_NOTA_RESALTADO && a->color == 0xFFFF00 && a->opacidad == 1.0f && vale(a->tipo, "Highlight"), "resaltado");
    COMPROBAR(vale(a->texto, "Ojo\nañadido 日本") && vale(a->autor, "Íñigo"), "«%s» de «%s»", a->texto, a->autor);
    COMPROBAR(a->fecha && strlen(a->fecha) >= 20 && a->fecha[10] == 'T' && a->fecha[0] == '2', "fecha %s", a->fecha ? a->fecha : "-");
    COMPROBAR(a->caja.x0 == 90 && a->caja.y0 == 5 && a->caja.x1 == 140 && a->caja.y1 == 35, "caja del resaltado");
    const kv_cuad derecho = cuad(90, 20, 140, 35);
    COMPROBAR(a->n_cuadros == 2 && mismo_cuadro(&a->cuadros[0], &dos[0]) && mismo_cuadro(&a->cuadros[1], &derecho) && !a->puntos,
              "cuadros del resaltado: %d", a->n_cuadros);
    a = nota(w, k, ids[2]);
    COMPROBAR(a->clase == KV_NOTA_TACHADO && a->opacidad == 0.5f && !a->texto && !a->autor, "tachado");
    COMPROBAR(nota(w, k, ids[3])->caja.x1 - nota(w, k, ids[3])->caja.x0 == 24, "icono de 24");
    a = nota(w, k, ids[4]);
    COMPROBAR(a->color == 0x008000 && a->caja.x0 == 150 && a->caja.y0 == 100 && a->caja.x1 == 220 && a->caja.y1 > 140, "texto: hasta %g", (double)a->caja.y1);
    a = nota(w, k, ids[5]);
    bool igual = a->clase == KV_NOTA_TRAZO && a->n_puntos == 7 && a->n_tramos == 3 && memcmp(a->tramos, tramos, sizeof(tramos)) == 0;
    for (int i = 0; igual && i < 7; i++) igual = fabsf(a->puntos[i].x - pt[i].x) < 0.01f && fabsf(a->puntos[i].y - pt[i].y) < 0.01f;
    COMPROBAR(igual && fabsf(a->grosor - 3) < 0.01f && !a->cuadros, "trazo");
    kv_notas_liberar(w, k);

    pintar(d, 0);
    COMPROBAR(pixel(95, 10) == 0xFFFF00 && pixel(95, 23) == 0xFFFF00 && pixel(95, 32) == 0xFFFF00, "resaltado: %06X", pixel(95, 23));
    if (FUNDE) COMPROBAR(pixel(115, 15) == 0, "se ve lo de debajo: %06X", pixel(115, 15));
    COMPROBAR(tinta(10, 50, 60, 58, 0) == 0 && tinta(10, 64, 60, 72, 0xFF0000) >= 40, "subrayado, abajo");
    COMPROBAR(tinta(10, 58, 60, 64, 0) >= 45 && tinta(10, 58, 60, 64, 0x0000FF) == 0, "tachado, a medias y translúcido");
    COMPROBAR(tinta(150, 5, 170, 25, 0xFFCC00) > 100, "icono");
    bool letras = hay_letras();
    COMPROBAR(!letras || tinta(150, 100, 220, 145, 0) > 200, "texto");
    COMPROBAR(tinta(195, 35, 235, 65, 0xFF00FF) > 100 && tinta(248, 78, 252, 82, 0xFF00FF) >= 4, "trazo y punto");
    COMPROBAR(!letras || tinta(200, 80, 290, 100, 0) > 40, "el campo, en el mismo fichero");

    /* giradas, todo sale derecho según se mira */
    pintar(d, 1);
    COMPROBAR(tinta(20, 40, 120, 52, 0) == 0 && tinta(20, 54, 120, 62, 0xFF0000) >= 95, "subrayado en la girada");
    COMPROBAR(tinta(150, 10, 170, 30, 0xFFCC00) > 100, "icono en la girada");
    for (int p = 1; p < 3; p++) {
        k = kv_doc_notas(d, p, &w);
        if (p == 1) {
            a = nota(w, k, ids[6]);
            COMPROBAR(a->n_cuadros == 1 && mismo_cuadro(a->cuadros, &otro), "cuadros en la girada");
        }
        a = nota(w, k, ids[p == 1 ? 7 : 9]);
        COMPROBAR(fabsf(a->caja.x0 - 20) < 0.1f && fabsf(a->caja.y0 - 100) < 0.1f && a->caja.x1 > 70 && a->caja.x1 < 90 && a->caja.y1 < 135,
                  "texto en la página %d: %g %g", p, (double)a->caja.x1, (double)a->caja.y1);
        kv_notas_liberar(w, k);
        pintar(d, p);
        int palos = 0; /* diez íes: a media altura se cruzan diez */
        for (int x = 21; x < 90; x++) palos += pixel(x, 111) != 0xFFFFFF && pixel(x - 1, 111) == 0xFFFFFF;
        COMPROBAR(!letras || palos == 10, "derecho en la página %d: %d", p, palos);
    }
    COMPROBAR(esta(d, 2, "respuesta") && !esta(d, 2, "Una nota"), "la lista era de dos páginas, y solo cambia en una");
    kv_doc_cerrar(d);
}

static void cambiar(const uint8_t *pdf, size_t n) {
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    kv_nota *w;
    int k = kv_doc_notas(d, 0, &w), sin_id = 0;
    for (int i = 0; i < k; i++) sin_id += w[i].id == 0;
    COMPROBAR(k == 11 && sin_id == 3, "%d notas, %d sin id", k, sin_id); /* el cuadrado, la cerrada y la suelta */
    const kv_nota *a = nota(w, k, 8);
    COMPROBAR(a->color == 0x00FF00 && a->opacidad == 0.5f && vale(a->texto, "de la ventana") && vale(a->fecha, "2024-01-31T12:00:00Z"), "ajena");
    a = nota(w, k, 15);
    COMPROBAR(a->clase == KV_NOTA_TEXTO && a->color == 0x0000FF && vale(a->texto, "Con formato"), "texto ajeno: «%s»", a->texto);
    COMPROBAR(nota(w, k, 17)->color == 0 && nota(w, k, 14)->color == -1 && nota(w, k, 18)->color == 0x808080, "colores");
    kv_notas_liberar(w, k);

    /* lo que no vale no escribe nada */
    static const kv_nota_cambio malos[] = {
        {0, 13, false, 0xFF, NULL, NULL}, {0, 16, true, -1, NULL, NULL}, {0, 20, true, -1, NULL, NULL}, {0, 9, true, -1, NULL, NULL}, {0, 999, true, -1, NULL, NULL},
        {1, 8, true, -1, NULL, NULL}, {9, 8, true, -1, NULL, NULL}, {0, 8, false, 0x1000000, NULL, NULL}, {0, 15, false, -1, "", NULL}, {0, 0, true, -1, NULL, NULL},
        {-1, 8, true, -1, NULL, NULL}, {0, 3, true, -1, NULL, NULL},
    };
    remove(ruta2);
    for (size_t i = 0; i < sizeof(malos) / sizeof(*malos); i++) {
        const kv_nota_cambio dos[2] = {{0, 14, true, -1, NULL, NULL}, malos[i]};
        e = kv_doc_guardar(d, &(kv_edicion){.notas = dos, .n_notas = 2}, ruta2, -1);
        COMPROBAR(e == KV_E_ARGUMENTO && access(ruta2, F_OK) != 0, "malo %zu: %d", i, e);
    }
    const kv_cuad nan = cuad(0, 0, NAN, 5), lejos = cuad(0, 0, 1e30f, 5), nada = cuad(5, 5, 5, 5), bien = cuad(5, 5, 9, 9);
    const kv_punto pt[2] = {{1, 1}, {2, INFINITY}};
    const int tramos[2] = {1, 2};
    const kv_nota_nueva malas[] = {
        {.clase = KV_NOTA_OTRA, .cuadros = &bien, .n_cuadros = 1}, {.clase = (kv_nota_clase)8}, {.clase = KV_NOTA_RESALTADO},
        {.clase = KV_NOTA_RESALTADO, .cuadros = &nan, .n_cuadros = 1}, {.clase = KV_NOTA_TACHADO, .cuadros = &lejos, .n_cuadros = 1},
        {.clase = KV_NOTA_RESALTADO, .cuadros = &nada, .n_cuadros = 1}, {.clase = KV_NOTA_RESALTADO, .cuadros = &bien, .n_cuadros = -1},
        {.clase = KV_NOTA_RESALTADO, .cuadros = &bien, .n_cuadros = 1, .pagina = 3},
        {.clase = KV_NOTA_RESALTADO, .cuadros = &bien, .n_cuadros = 1, .color = -1},
        {.clase = KV_NOTA_RESALTADO, .cuadros = &bien, .n_cuadros = 1, .opacidad = NAN},
        {.clase = KV_NOTA_TEXTO, .texto = ""}, {.clase = KV_NOTA_TEXTO, .texto = "x", .cuerpo = -1}, {.clase = KV_NOTA_ICONO, .caja = {NAN, 0, 0, 0}},
        {.clase = KV_NOTA_TRAZO}, {.clase = KV_NOTA_TRAZO, .puntos = pt, .n_puntos = 2},
        {.clase = KV_NOTA_TRAZO, .puntos = pt, .n_puntos = 2, .tramos = tramos, .n_tramos = 2},
    };
    for (size_t i = 0; i < sizeof(malas) / sizeof(*malas); i++) {
        e = kv_doc_guardar(d, &(kv_edicion){.nuevas = &malas[i], .n_nuevas = 1}, ruta2, -1);
        COMPROBAR(e == KV_E_ARGUMENTO && access(ruta2, F_OK) != 0, "mala %zu: %d", i, e);
    }
    const kv_nota_nueva japones = {.clase = KV_NOTA_TEXTO, .texto = "日本"};
    COMPROBAR(kv_doc_guardar(d, &(kv_edicion){.nuevas = &japones, .n_nuevas = 1}, ruta2, -1) == KV_E_LETRA, "sin letra");

    kv_nota_renglones *l;
    COMPROBAR(kv_nota_lineas(d, &japones, &l) == KV_E_LETRA && !l, "renglones sin letra");

    /* varios a la misma se juntan */
    static const kv_nota_cambio v[] = {{0, 8, false, 0xFF0000, NULL, NULL}, {0, 8, false, -1, "nuevo", NULL}, {0, 14, false, 0x00FF00, NULL, NULL},
                                       {0, 15, false, 0xFF00FF, NULL, NULL}, {0, 17, false, 0xFF8000, "", NULL}, {0, 18, false, 0x00FFFF, "vieja y nueva", NULL},
                                       {0, 19, false, 0x0000FF, "rota", NULL}};
    d = guardar_y_abrir(d, &(kv_edicion){.notas = v, .n_notas = 7}, ruta);
    if (!d) return;
    k = kv_doc_notas(d, 0, &w);
    COMPROBAR(k == 11, "siguen siendo %d", k);
    a = nota(w, k, 8);
    COMPROBAR(a->color == 0xFF0000 && a->opacidad == 0.5f && vale(a->texto, "nuevo") && vale(a->autor, "Eva") && a->fecha && strncmp(a->fecha, "2024-01-31", 10) != 0, "cambiada");
    a = nota(w, k, 15);
    COMPROBAR(a->color == 0xFF00FF && vale(a->texto, "Con formato"), "texto cambiado: «%s»", a->texto);
    COMPROBAR(vale(nota(w, k, 18)->texto, "vieja y nueva") && nota(w, k, 18)->caja.x1 > nota(w, k, 18)->caja.x0, "icono sin tamaño");
    COMPROBAR(nota(w, k, 19)->color == 0x0000FF, "sin /QuadPoints que valgan, su /Rect");
    kv_notas_liberar(w, k);
    pintar(d, 0);
    COMPROBAR(tinta(10, 190, 60, 200, 0xFF8080) > 300, "resaltado a medias: %06X", pixel(50, 195));
    COMPROBAR(tinta(10, 238, 40, 242, 0x00FF00) > 60, "trazo de otro");
    COMPROBAR(tinta(140, 225, 195, 255, 0xFF00FF) > 100 && tinta(140, 225, 195, 255, 0xFFFF80) > 500, "texto de otro, con su borde y su fondo");
    COMPROBAR(tinta(102, 240, 130, 258, 0xFF00FF) > 10, "y su línea");

    /* al borrar se van la ventana y las respuestas; lo del grupo, que es de otra clase, no se toca */
    static const kv_nota_cambio b[] = {{0, 8, true, -1, NULL, NULL}, {0, 8, false, 0xFF, NULL, NULL}, {0, 14, false, 0xFF, NULL, NULL}, {0, 14, true, -1, NULL, NULL}};
    d = guardar_y_abrir(d, &(kv_edicion){.notas = b, .n_notas = 4}, ruta); /* sobre el que está abierto */
    if (!d) return;
    COMPROBAR(!esta(d, 0, "nuevo") && !esta(d, 0, "respuesta") && !esta(d, 0, "otra") && !esta(d, 0, "de la ventana"), "borrada con lo suyo");
    COMPROBAR(esta(d, 0, "del grupo") && esta(d, 0, "suelta") && esta(d, 0, "cerrada") && esta(d, 0, "vieja y nueva"), "lo demás sigue");
    COMPROBAR(esta(d, 2, "respuesta"), "y en la otra página, también");
    kv_doc_cerrar(d);
}

/* Muchas veces seguidas: los números de objeto crecen lo justo. */
static void seguidas(const uint8_t *pdf, size_t n) {
    kv_err e;
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    int id = 0;
    for (int i = 0; i < 25 && d; i++) {
        const kv_cuad c = cuad(10, (float)i * 10, 100, (float)i * 10 + 8);
        const kv_nota_nueva v = {.pagina = 1, .clase = KV_NOTA_RESALTADO, .color = 0x80FF80, .cuadros = &c, .n_cuadros = 1, .texto = "una"};
        const kv_nota_cambio q = {1, id, false, 0xFF8080, "otra", NULL};
        d = guardar_y_abrir(d, &(kv_edicion){.nuevas = &v, .n_nuevas = 1, .notas = &q, .n_notas = i > 0, .ids = &id}, i & 1 ? ruta : ruta2);
    }
    if (!d) return;
    kv_nota *w;
    int k = kv_doc_notas(d, 1, &w), bien = 0;
    for (int i = 0; i < k; i++) bien += vale(w[i].texto, i < 24 ? "otra" : "una") && w[i].color == (i < 24 ? 0xFF8080 : 0x80FF80);
    COMPROBAR(k == 25 && bien == 25, "%d, y bien %d", k, bien);
    COMPROBAR(id < N + 25 * 5, "el último objeto es el %d", id);
    kv_notas_liberar(w, k);
    kv_doc_cerrar(d);
}

/* 32 x 16, la mitad izquierda roja y la derecha azul. Con Exif, tumbado: derecho mide 16 x 32 y tiene el rojo arriba. */
static const char JPEG[] =
    "ffd8ffe000104a46494600010100000100010000ffdb0043001b12141714111b1716171e1c1b2028422b28252528513a3d3042605565645f555d5b6a"
    "7899816a7190735b5d85b586909ea3abadab6780bcc9baa6c799a8aba4ffdb0043011c1e1e2823284e2b2b4ea46e5d6ea4a4a4a4a4a4a4a4a4a4a4a4"
    "a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4a4ffc00011080010002003011100021101031101ffc40016"
    "0001010100000000000000000000000000000405ffc40014100100000000000000000000000000000000ffc400170101010101000000000000000000"
    "00000000060405ffc40014110100000000000000000000000000000000ffda000c03010002110311003f00cd6477c044aa4d80b52aa40112a93603ff"
    "d9";
static const uint8_t EXIF[] = "\xFF\xE1\x00\x25" "Exif\0\0" "II*\0\x08\0\0\0" "\x01\0" "\x12\x01\x03\0\x01\0\0\0\x06\0\0\0" "LUGAR";

static size_t hacer_jpeg(uint8_t *s, bool exif) {
    size_t n = 0;
    for (const char *p = JPEG; *p; p += 2) {
        unsigned x;
        sscanf(p, "%2x", &x);
        s[n++] = (uint8_t)x;
        if (n != 2 || !exif) continue;
        memcpy(s + n, EXIF, sizeof(EXIF) - 1);
        s[n + 3] = (uint8_t)(sizeof(EXIF) - 1 - 2);
        n += sizeof(EXIF) - 1;
    }
    memcpy(s + n, "VIDEO", 5);
    return n + 5;
}

static int veces(const char *r, size_t desde, const char *que) {
    FILE *f = fopen(r, "rb");
    static char b[1 << 18];
    if (!f) abort();
    size_t n = fread(b, 1, sizeof(b), f), k = strlen(que);
    int v = 0;
    fclose(f);
    for (size_t i = desde; i + k <= n; i++) v += memcmp(b + i, que, k) == 0;
    return v;
}

static bool caja_es(kv_doc *d, int pagina, int id, float x0, float y0, float x1, float y1) {
    kv_nota *w;
    int k = kv_doc_notas(d, pagina, &w);
    kv_rect c = nota(w, k, id)->caja;
    kv_notas_liberar(w, k);
    bool r = fabsf(c.x0 - x0) < 0.05f && fabsf(c.y0 - y0) < 0.05f && fabsf(c.x1 - x1) < 0.05f && fabsf(c.y1 - y1) < 0.05f;
    if (!r) fprintf(stderr, "caja de %d: %g %g %g %g\n", id, (double)c.x0, (double)c.y0, (double)c.x1, (double)c.y1);
    return r;
}

static void sellos(const uint8_t *pdf, size_t n) {
    enum { ROJO = 0xDC0000, AZUL = 0x0000DC, VERDE = 0x00A000 };
    static uint8_t foto[1024], recta[1024];
    uint8_t firma[20 * 10 * 4] = {0}; /* verde a la izquierda y transparente a la derecha */
    for (int i = 0; i < 20 * 10; i++)
        if (i % 20 < 10) memcpy(firma + i * 4, (uint8_t[4]){0, 0xA0, 0, 255}, 4);
    kv_imagen im[3] = {{.jpeg = foto, .n_jpeg = hacer_jpeg(foto, true)}, {.jpeg = recta, .n_jpeg = hacer_jpeg(recta, false)},
                       {.rgba = firma, .ancho = 20, .alto = 10}};
    static const int tam[3][2] = {{16, 32}, {32, 16}, {20, 10}};
    for (int i = 0; i < 3; i++) {
        int w = 0, h = 0;
        COMPROBAR(kv_imagen_tam(&im[i], &w, &h) && w == tam[i][0] && h == tam[i][1], "la imagen %d mide %d x %d", i, w, h);
    }
    for (int o = 1; o <= 9; o++) { /* las ocho orientaciones, y una que no existe */
        foto[2 + 4 + 6 + 8 + 2 + 8] = (uint8_t)o;
        int w = 0;
        COMPROBAR(kv_imagen_tam(&im[0], &w, NULL) && w == (o >= 5 && o <= 8 ? 16 : 32), "orientación %d", o);
    }
    foto[2 + 4 + 6 + 8 + 2 + 8] = 6;
    for (size_t i = 0; i < im[1].n_jpeg; i++) { /* cortado o con cualquier byte cambiado, no se sale */
        uint8_t *s = malloc(i ? i : 1), v = recta[i];
        memcpy(s, recta, i);
        (void)kv_imagen_tam(&(kv_imagen){.jpeg = s, .n_jpeg = i}, NULL, NULL);
        free(s);
        recta[i] = (uint8_t)(v ^ 0x55);
        (void)kv_imagen_tam(&im[1], NULL, NULL);
        recta[i] = v;
    }

    kv_err e;
    const kv_nota_nueva malos[] = {
        {.clase = KV_NOTA_SELLO, .caja = {10, 10, 30, 30}},
        {.clase = KV_NOTA_SELLO, .caja = {10, 10, 10, 30}, .imagen = &im[2]},
        {.clase = KV_NOTA_SELLO, .caja = {10, 10, NAN, 30}, .imagen = &im[2]},
        {.clase = KV_NOTA_SELLO, .caja = {10, 10, 30, 30}, .imagen = &(kv_imagen){.jpeg = pdf, .n_jpeg = n}},
        {.clase = KV_NOTA_SELLO, .caja = {10, 10, 30, 30}, .imagen = &(kv_imagen){.rgba = firma, .ancho = 0, .alto = 3}},
    };
    kv_doc *d = kv_doc_abrir_memoria(pdf, n, &e);
    for (size_t i = 0; i < sizeof(malos) / sizeof(*malos); i++)
        COMPROBAR(kv_doc_guardar(d, &(kv_edicion){.nuevas = &malos[i], .n_nuevas = 1}, ruta, -1) == KV_E_ARGUMENTO, "sello malo %zu", i);

    for (int p = 0; p < 3; p++) {
        kv_nota_nueva v[4] = {{.caja = {150, 100, 166, 0}, .imagen = &im[0], .texto = "Foto"}, {.caja = {150, 150, 182, 166}, .imagen = &im[1]},
                              {.caja = {150, 200, 190, 220}, .imagen = &im[2], .autor = "Ana"}, {.caja = {200, 100, 232, 164}, .imagen = &im[0]}};
        int id[4];
        for (int i = 0; i < 4; i++) {
            v[i].clase = KV_NOTA_SELLO;
            v[i].pagina = p;
        }
        d = guardar_y_abrir(d, &(kv_edicion){.nuevas = v, .n_nuevas = 4, .ids = id}, p & 1 ? ruta2 : ruta);
        const char *r = p & 1 ? ruta2 : ruta;
        COMPROBAR(veces(r, 0, "/DCTDecode") == 2 * (p + 1) && veces(r, 0, "/SMask") == p + 1, "cada imagen, una vez");
        COMPROBAR(!veces(r, 0, "LUGAR") && !veces(r, 0, "VIDEO"), "lo escondido no pasa");
        COMPROBAR(caja_es(d, p, id[0], 150, 100, 166, 132) && caja_es(d, p, id[2], 150, 200, 190, 220), "cajas en la %d", p);
        pintar(d, p);
        COMPROBAR(parecido(pixel(158, 108), ROJO) && parecido(pixel(158, 124), AZUL), "girada en la %d: %06x %06x", p, pixel(158, 108), pixel(158, 124));
        COMPROBAR(parecido(pixel(158, 158), ROJO) && parecido(pixel(174, 158), AZUL), "recta en la %d", p);
        COMPROBAR(parecido(pixel(160, 210), VERDE) && pixel(180, 210) == 0xFFFFFF, "firma en la %d: %06x %06x", p, pixel(160, 210), pixel(180, 210));
        COMPROBAR(parecido(pixel(216, 110), ROJO) && parecido(pixel(216, 154), AZUL), "la grande en la %d", p);

        /* mover, cambiar de tamaño y borrar */
        const kv_rect a = {20, 200, 0, 0}, b = {20, 240, 100, 280};
        const kv_nota_cambio malo = {p, id[0], false, 0xFF, NULL, NULL};
        COMPROBAR(kv_doc_guardar(d, &(kv_edicion){.notas = &malo, .n_notas = 1}, ruta, -1) == KV_E_ARGUMENTO, "un sello no tiene color");
        const kv_nota_cambio c[] = {{p, id[0], false, -1, NULL, &a}, {p, id[2], false, -1, "firma", &b}, {p, id[3], true, -1, NULL, NULL}};
        d = guardar_y_abrir(d, &(kv_edicion){.notas = c, .n_notas = 3}, p & 1 ? ruta : ruta2);
        COMPROBAR(caja_es(d, p, id[0], 20, 200, 36, 232) && caja_es(d, p, id[2], 20, 240, 100, 280), "movidos en la %d", p);
        pintar(d, p);
        COMPROBAR(parecido(pixel(28, 208), ROJO) && parecido(pixel(28, 224), AZUL) && pixel(158, 108) == 0xFFFFFF, "el movido, en la %d", p);
        COMPROBAR(parecido(pixel(40, 260), VERDE) && pixel(80, 260) == 0xFFFFFF && pixel(160, 210) == 0xFFFFFF, "el agrandado, en la %d", p);
        COMPROBAR(pixel(216, 110) == 0xFFFFFF && esta(d, p, "firma") && esta(d, p, "Foto"), "el borrado, en la %d", p);
    }
    kv_doc_cerrar(d);

    /* las demás clases */
    for (int p = 0; p < 3; p++) {
        const kv_punto pt[] = {{40, 160}, {60, 190}, {80, 160}};
        const kv_cuad q = cuad(200, 20, 250, 30);
        const kv_nota_nueva v[] = {
            {.pagina = p, .clase = KV_NOTA_ICONO, .caja = {150, 150, 0, 0}, .color = 0xFFFF00},
            {.pagina = p, .clase = KV_NOTA_TEXTO, .caja = {150, 200, 250, 201}, .color = 0xFF0000, .texto = "Una frase que se parte en dos"},
            {.pagina = p, .clase = KV_NOTA_TRAZO, .puntos = pt, .n_puntos = 3, .grosor = 4, .color = 0x0000FF},
            {.pagina = p, .clase = KV_NOTA_RESALTADO, .cuadros = &q, .n_cuadros = 1},
        };
        int id[4];
        d = guardar_y_abrir(kv_doc_abrir_memoria(pdf, n, &e), &(kv_edicion){.nuevas = v, .n_nuevas = 4, .ids = id}, ruta);
        kv_nota *w;
        int k = kv_doc_notas(d, p, &w);
        kv_rect t = nota(w, k, id[2])->caja, x = nota(w, k, id[1])->caja;
        kv_notas_liberar(w, k);
        const kv_rect a = {200, 100, 300, 300}, b = {20, 240, 200, 241}, c = {t.x0 + 100, t.y0 - 50, 0, 0};
        const kv_rect g = {100, 100, 100 + (t.x1 - t.x0) * 2, 100 + (t.y1 - t.y0) * 2};
        const kv_nota_cambio malo = {p, id[3], false, -1, NULL, &a};
        COMPROBAR(kv_doc_guardar(d, &(kv_edicion){.notas = &malo, .n_notas = 1}, ruta2, -1) == KV_E_ARGUMENTO, "un resaltado no se mueve");
        const kv_nota_cambio m[] = {{p, id[0], false, -1, NULL, &a}, {p, id[1], false, -1, NULL, &b}, {p, id[2], false, -1, NULL, &c}};
        d = guardar_y_abrir(d, &(kv_edicion){.notas = m, .n_notas = 3}, ruta2);
        COMPROBAR(caja_es(d, p, id[0], 200, 100, 224, 124), "icono movido en la %d", p);
        COMPROBAR(caja_es(d, p, id[2], t.x0 + 100, t.y0 - 50, t.x1 + 100, t.y1 - 50), "trazo movido en la %d", p);
        k = kv_doc_notas(d, p, &w);
        const kv_nota *z = nota(w, k, id[2]);
        COMPROBAR(z->n_puntos == 3 && fabsf(z->puntos[1].x - 160) < 0.05f && fabsf(z->puntos[1].y - 140) < 0.05f && z->color == 0x0000FF, "sus puntos");
        z = nota(w, k, id[1]);
        COMPROBAR(z->caja.x0 == 20 && fabsf(z->caja.x1 - 200) < 0.05f && z->caja.y1 - z->caja.y0 < (x.y1 - x.y0) * 0.7f && z->color == 0xFF0000, "texto ensanchado");
        kv_notas_liberar(w, k);
        pintar(d, p);
        COMPROBAR(tinta(20, 240, 200, 260, 0) > 100 && tinta(150, 200, 250, 235, 0) == 0, "el texto, en su sitio nuevo, en la %d", p);
        COMPROBAR(tinta(130, 105, 190, 145, 0x0000FF) > 100 && tinta(35, 155, 85, 195, 0) == 0, "el trazo, igual, en la %d", p);
        const kv_nota_cambio s = {p, id[2], false, -1, NULL, &g};
        d = guardar_y_abrir(d, &(kv_edicion){.notas = &s, .n_notas = 1}, ruta);
        k = kv_doc_notas(d, p, &w);
        z = nota(w, k, id[2]);
        COMPROBAR(z->n_puntos == 3 && z->caja.x1 - z->caja.x0 > (t.x1 - t.x0) * 1.8f && z->caja.x1 <= g.x1 + 1 && z->caja.y1 <= g.y1 + 1 &&
                      z->caja.x0 >= g.x0 - 1 && z->caja.y0 >= g.y0 - 1, "trazo agrandado en la %d: %g %g %g %g", p, (double)z->caja.x0,
                  (double)z->caja.y0, (double)z->caja.x1, (double)z->caja.y1);
        kv_notas_liberar(w, k);
        kv_doc_cerrar(d);
    }

    /* el texto ajeno que señala algo se mueve entero, y no cambia de tamaño */
    const kv_rect a = {80, 200, 90, 210};
    const kv_nota_cambio c = {0, 15, false, -1, NULL, &a};
    d = guardar_y_abrir(kv_doc_abrir_memoria(pdf, n, &e), &(kv_edicion){.notas = &c, .n_notas = 1}, ruta);
    COMPROBAR(caja_es(d, 0, 15, 80, 200, 180, 240) && veces(ruta, n, "/CL [82 62 110 80 120 80 ]") == 1, "el de la flecha");
    kv_doc_cerrar(d);
}

/* Con la tabla de referencias dañada, y además sin cabecera, se guarda la copia arreglada. */
static void danado(const uint8_t *pdf, size_t n) {
    for (int sin_cabecera = 0; sin_cabecera < 2; sin_cabecera++) {
        size_t desde = sin_cabecera ? 9 : 0, m = n - desde;
        uint8_t *mal = malloc(m), *copia = malloc(m + 9);
        memcpy(mal, pdf + desde, m);
        for (size_t i = m - 9; i > m - 40; i--)
            if (memcmp(mal + i, "startxref", 9) == 0) memset(mal + i + 10, '9', 2);
        FILE *f = fopen(ruta2, "wb");
        COMPROBAR(f && fwrite(mal, 1, m, f) == m, "escribir");
        if (f) fclose(f);
        kv_err e;
        kv_doc *d = kv_doc_abrir(ruta2, &e);
        COMPROBAR(d && kv_doc_guardable(d) == KV_OK, "abrir el dañado: %d", e);
        const kv_cuad c = cuad(10, 50, 60, 70);
        const kv_nota_nueva v = {.clase = KV_NOTA_RESALTADO, .color = 0xFFFF00, .cuadros = &c, .n_cuadros = 1, .texto = "arreglado"};
        const kv_cambio campo = {20, "Relleno"};
        for (int i = 0; i < 2 && d; i++)
            d = guardar_y_abrir(d, &(kv_edicion){.nuevas = &v, .n_nuevas = 1, .campos = &campo, .n_campos = 1}, ruta);
        kv_nota *w;
        int k = d ? kv_doc_notas(d, 0, &w) : 0, bien = 0;
        for (int i = 0; i < k; i++) bien += vale(w[i].texto, "arreglado");
        COMPROBAR(bien == 2 && kv_doc_paginas(d) == 3, "en el dañado, %d", bien);
        if (d) kv_notas_liberar(w, k);
        kv_doc_cerrar(d);
        f = fopen(ruta, "rb");
        size_t antes = sin_cabecera ? 9 : 0;
        COMPROBAR(f && fread(copia, 1, m + antes, f) == m + antes && memcmp(copia + antes, mal, m) == 0, "el original, dentro");
        if (f) fclose(f);
        free(copia);
        free(mal);
    }
}

int main(void) {
    const char *tmp = getenv("KV_PRUEBA_GUARDA");
    snprintf(ruta, sizeof(ruta), "%s/kv_anot_%d.pdf", tmp ? tmp : "/tmp", (int)getpid());
    snprintf(ruta2, sizeof(ruta2), "%s/kv_anot_%d_b.pdf", tmp ? tmp : "/tmp", (int)getpid());
    size_t n;
    uint8_t *pdf = pdf_de(OBJ, N, &n);
    crear(pdf, n);
    if (!tmp) {
        renglones(pdf, n);
        recolorear();
    }
    if (tmp) return fallos != 0; /* para mirar el resultado con otro lector */
    cambiar(pdf, n);
    seguidas(pdf, n);
    sellos(pdf, n);
    danado(pdf, n);
    free(pdf);
    if (!setlocale(LC_ALL, "es_ES.UTF-8")) setlocale(LC_ALL, "de_DE.UTF-8"); /* coma decimal */
    pdf = pdf_flujo(OBJ, N, &n);
    crear(pdf, n);
    cambiar(pdf, n);
    seguidas(pdf, n);
    sellos(pdf, n);
    free(pdf);
    remove(ruta);
    remove(ruta2);
    return fallos != 0;
}
