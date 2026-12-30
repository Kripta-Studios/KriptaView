/* SPDX-License-Identifier: AGPL-3.0-only */
/* La página en pantalla: dibujarla, moverse, seleccionar y pulsar. */
#include "aplicacion.h"

static float densidad() { return vt.escala * 96 / 72; }
static bool lista() { return lec.doc && lec.vista; }

/* ==================== Sitios ==================== */

static double a_px(float x) { return double(x) * vt.escala - lec.px; }
static double a_py(float y) { return double(y) * vt.escala - lec.py; }

bool a_pagina(float x, float y, int *p, float *px, float *py) { return kv_vista_a_pagina(lec.vista, a_px(x), a_py(y), p, px, py); }

D2D1_RECT_F caja_en_ventana(int pagina, kv_rect c) {
    double x0, y0, x1, y1;
    kv_vista_a_pantalla(lec.vista, pagina, c.x0, c.y0, &x0, &y0);
    kv_vista_a_pantalla(lec.vista, pagina, c.x1, c.y1, &x1, &y1);
    return D2D1::RectF(float((menor(x0, x1) + lec.px) / vt.escala), float((menor(y0, y1) + lec.py) / vt.escala),
                       float((mayor(x0, x1) + lec.px) / vt.escala), float((mayor(y0, y1) + lec.py) / vt.escala));
}

/* De puntos de la página a píxeles del documento */
static D2D1_MATRIX_3X2_F matriz(int pagina) {
    double x, y, ax, ay, bx, by;
    kv_vista_a_pantalla(lec.vista, pagina, 0, 0, &x, &y);
    kv_vista_a_pantalla(lec.vista, pagina, 100, 0, &ax, &ay);
    kv_vista_a_pantalla(lec.vista, pagina, 0, 100, &bx, &by);
    return D2D1::Matrix3x2F(float((ax - x) / 100), float((ay - y) / 100), float((bx - x) / 100), float((by - y) / 100), float(x), float(y));
}

void vista_medidas(D2D1_RECT_F c) {
    int x = int(floorf(c.left * vt.escala + 0.5f)), y = int(floorf(c.top * vt.escala + 0.5f));
    int w = mayor(1, int(floorf(c.right * vt.escala + 0.5f)) - x), h = mayor(1, int(floorf(c.bottom * vt.escala + 0.5f)) - y);
    static float d;
    bool cambia = w != lec.pw || h != lec.ph || d != densidad();
    lec.sitio = c;
    lec.px = x;
    lec.py = y;
    if (!cambia || !lec.vista) return;
    d = densidad();
    lec.pw = w;
    lec.ph = h;
    /* medido con la disposición de antes, para seguir en el mismo sitio */
    kv_vista_ventana(lec.vista, w, h, d);
    vista_modo();
}

void vista_modo() {
    if (!lec.vista) return;
    int m = lec.ficha.modo >= 0 ? lec.ficha.modo : ajustes.modo;
    bool ancha = ajustes.doble_ancha && float(lec.pw) > float(lec.ph) * 1.2f && float(lec.pw) >= 560 * vt.escala && lec.doc->paginas > 1;
    kv_vista_modo(lec.vista, m == 1 || lec.presenta ? KV_PAGINA : KV_CONTINUO, !lec.presenta && (m == 2 || ancha) ? 2 : 1, ajustes.portada);
    repintar();
}

void vista_empezar() {
    lec.pw = lec.ph = 0;
    lec.pendiente_x = lec.pendiente_y = lec.vx = lec.vy = 0;
    lec.zoom_meta = 0;
    lec.volver_a = -1;
    vista_medidas(lec.sitio);
}

void vista_quieta() {
    lec.pendiente_x = lec.pendiente_y = lec.vx = lec.vy = 0;
    if (lec.zoom_meta > 0) kv_vista_zoom(lec.vista, float(lec.zoom_meta), float(lec.zoom_x), float(lec.zoom_y));
    lec.zoom_meta = 0;
}

/* El zoom con que la página ocupa el ancho */
static float zoom_ancho() {
    float z = kv_vista_zoom_actual(lec.vista);
    kv_ajuste a = kv_vista_ajuste_actual(lec.vista);
    if (a == KV_AJUSTE_ANCHO) return z;
    float w, h;
    int p = kv_vista_pagina(lec.vista);
    kv_doc_tam(lec.doc->d, p, &w, &h);
    if (kv_vista_giro_actual(lec.vista) % 180) w = h;
    return mayor(0.05f, (float(lec.pw) - 24 * mayor(1.f, densidad())) / (w * densidad()));
}

void vista_apuntar(Reciente &r) {
    float x, y;
    int p;
    /* si arriba del todo queda el hueco entre dos páginas, la que cuenta es la siguiente */
    if (!kv_vista_a_pagina(lec.vista, lec.pw / 2., 0, &p, &x, &y)) {
        kv_vista_a_pagina(lec.vista, lec.pw / 2., 14 * double(vt.escala), &p, &x, &y);
        if (!kv_vista_giro_actual(lec.vista)) y = 0;
    }
    r.pagina = p;
    r.y = mayor(0.f, y);
    r.zoom = kv_vista_ajuste_actual(lec.vista) == KV_AJUSTE_ANCHO ? 0 : kv_vista_zoom_actual(lec.vista) / zoom_ancho();
    r.giro = kv_vista_giro_actual(lec.vista);
    r.paginas = lec.doc->paginas;
}

void vista_recordar(const Reciente &r) {
    kv_vista_giro(lec.vista, r.giro);
    kv_vista_ajustar(lec.vista, KV_AJUSTE_ANCHO);
    if (r.zoom > 0 && fabsf(r.zoom - 1) > 0.02f) kv_vista_zoom(lec.vista, zoom_ancho() * r.zoom, float(lec.pw) / 2, 0);
    int p = entre(0, r.pagina, lec.doc->paginas - 1);
    kv_vista_ir_pagina(lec.vista, p);
    if (r.y > 0) { /* ese punto, arriba del todo */
        double x, y, x0, y0;
        kv_vista_a_pantalla(lec.vista, p, 0, r.y, &x, &y);
        kv_vista_posicion(lec.vista, &x0, &y0, nullptr, nullptr);
        kv_vista_poner(lec.vista, x0, y0 + y);
    }
}

/* ==================== Moverse ==================== */

static void salto_de(int antes) {
    if (kv_vista_pagina(lec.vista) == antes) return;
    lec.volver_a = antes;
    lec.volver_hasta = reloj() + 6;
}

void vista_ir_pagina(int p, bool salto) {
    if (!lista()) return;
    vista_quieta();
    p = entre(0, p, lec.doc->paginas - 1);
    int antes = kv_vista_pagina(lec.vista);
    if (salto) {
        kv_destino d = {p, NAN, NAN, 0};
        d.y = 0;
        kv_vista_ir(lec.vista, &d);
        salto_de(antes);
    } else {
        kv_vista_ir_pagina(lec.vista, p);
    }
    repintar();
}

void vista_ir(const kv_destino &d) {
    if (!lista() || d.pagina < 0) return;
    vista_quieta();
    int antes = kv_vista_pagina(lec.vista);
    kv_vista_ir(lec.vista, &d);
    salto_de(antes);
    repintar();
}

void vista_mostrar(int pagina, kv_rect c) {
    if (!lista()) return;
    vista_quieta();
    kv_vista_mostrar(lec.vista, pagina, c);
    repintar();
}

void vista_zoom(double factor, bool suave) {
    if (!lista()) return;
    double z = lec.zoom_meta > 0 ? lec.zoom_meta : kv_vista_zoom_actual(lec.vista);
    if (lec.zoom_meta <= 0) {
        lec.zoom_x = lec.pw / 2.;
        lec.zoom_y = lec.ph / 2.;
    }
    lec.zoom_meta = entre(0.05, z * factor, 64.);
    if (!suave || !vt.animaciones) vista_quieta();
    repintar();
}

void vista_ajustar(kv_ajuste a) {
    if (!lista()) return;
    vista_quieta();
    kv_vista_ajustar(lec.vista, a);
    repintar();
}

/* Pasar de página cuando ya no hay más que desplazar, en «Por páginas» */
static void pasar(int sentido) {
    int p = kv_vista_pagina(lec.vista);
    kv_vista_ir_pagina(lec.vista, p); /* la primera de la fila */
    kv_hoja h[8];
    int n = kv_vista_hojas(lec.vista, 0, h, 8), a = p;
    for (int i = 0; i < n; i++) a = sentido > 0 ? mayor(a, h[i].pagina) : menor(a, h[i].pagina);
    a += sentido;
    if (a < 0 || a >= lec.doc->paginas) return;
    kv_vista_ir_pagina(lec.vista, a);
    if (sentido < 0) kv_vista_desplazar(lec.vista, 0, 1e9, nullptr, nullptr);
}

static bool por_paginas() { return lec.presenta || (lec.ficha.modo >= 0 ? lec.ficha.modo : ajustes.modo) == 1; }

static double desplazar(double dx, double dy) {
    double rx = 0, ry = 0;
    kv_vista_desplazar(lec.vista, dx, dy, &rx, &ry);
    if (fabs(dy) > 0.5) lec.quieto_desde = reloj();
    return ry;
}

/* Lo que se mueve solo entre un fotograma y el siguiente */
static void mover() {
    static double antes;
    double ya = reloj(), dt = entre(0.001, ya - antes, 0.05);
    antes = ya;
    lec.gesto = false;
    if (lec.zoom_meta > 0) {
        double z = kv_vista_zoom_actual(lec.vista), k = vt.animaciones ? 1 - exp(-dt * 20) : 1;
        double q = z * pow(lec.zoom_meta / z, k);
        if (fabs(lec.zoom_meta / q - 1) < 0.003) {
            kv_vista_zoom(lec.vista, float(lec.zoom_meta), float(lec.zoom_x), float(lec.zoom_y));
            lec.zoom_meta = 0;
            repintar();
        } else {
            kv_vista_zoom(lec.vista, float(q), float(lec.zoom_x), float(lec.zoom_y));
            if (fabs(kv_vista_zoom_actual(lec.vista) - z) < 1e-6) lec.zoom_meta = 0; /* no da más */
            lec.gesto = true;
        }
        animar();
    }
    if (fabs(lec.pendiente_x) > 0.5 || fabs(lec.pendiente_y) > 0.5) {
        double k = vt.animaciones ? 1 - exp(-dt * 22) : 1, dx = lec.pendiente_x * k, dy = lec.pendiente_y * k;
        lec.pendiente_x -= dx;
        lec.pendiente_y -= dy;
        lec.vy = dy / dt;
        desplazar(dx, dy);
        if (fabs(lec.pendiente_x) <= 0.5 && fabs(lec.pendiente_y) <= 0.5) lec.pendiente_x = lec.pendiente_y = lec.vy = 0;
        animar();
    } else if (lec.vx != 0 || lec.vy != 0) { /* soltado en marcha */
        double r = desplazar(lec.vx * dt, lec.vy * dt);
        double f = exp(-dt * 2.6);
        lec.vx *= f;
        lec.vy *= f;
        if ((fabs(lec.vx) < 25 && fabs(lec.vy) < 25) || fabs(r) > 1) lec.vx = lec.vy = 0;
        animar();
    }
}

/* ==================== Dibujar ==================== */

static void cuadro(const kv_cuad &q, D2D1_COLOR_F c) {
    /* en puntos de la página, con su matriz puesta */
    if (fabsf(q.y[0] - q.y[1]) < 0.01f && fabsf(q.x[0] - q.x[3]) < 0.01f) {
        vt.d->FillRectangle(D2D1::RectF(q.x[0], q.y[0], q.x[2], q.y[2]), pincel(c));
        return;
    }
    ID2D1PathGeometry *g = nullptr;
    ID2D1GeometrySink *s = nullptr;
    if (SUCCEEDED(fabrica()->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&s))) {
        s->BeginFigure(D2D1::Point2F(q.x[0], q.y[0]), D2D1_FIGURE_BEGIN_FILLED);
        for (int i = 1; i < 4; i++) s->AddLine(D2D1::Point2F(q.x[i], q.y[i]));
        s->EndFigure(D2D1_FIGURE_END_CLOSED);
        s->Close();
        s->Release();
        vt.d->FillGeometry(g, pincel(c));
    }
    if (g) g->Release();
}

#ifdef KV_PRUEBAS_UI
/* Qué parte de las páginas que se ven está ya dibujada, y cuál a su tamaño */
double prueba_algo, prueba_nitido;
static void medir(const kv_fotograma &f, const kv_pieza *v, int n) {
    auto dentro = [&](double x, double y, double w, double h) {
        return mayor(0., menor(x + w, double(f.ventana_w)) - mayor(x, 0.)) * mayor(0., menor(y + h, double(f.ventana_h)) - mayor(y, 0.));
    };
    double todo = 0, algo = 0, bien = 0;
    for (int i = 0; i < f.n_visibles; i++) todo += dentro(f.hojas[i].x, f.hojas[i].y, f.hojas[i].ancho, f.hojas[i].alto);
    for (int i = 0; i < n; i++) (v[i].nitida ? bien : algo) += dentro(v[i].x, v[i].y, v[i].w, v[i].h);
    prueba_algo = todo > 0 ? menor(1., (algo + bien) / todo) : 0;
    prueba_nitido = todo > 0 ? menor(1., bien / todo) : 0;
}
#endif

static void piezas(Doc *d, bool debajo) {
    kv_fotograma f = {};
    f.hojas = lec.hojas;
    f.n = lec.n_hojas;
    f.n_visibles = lec.visibles;
    f.ventana_w = lec.pw;
    f.ventana_h = lec.ph;
    f.giro = kv_vista_giro_actual(lec.vista);
    f.tema = kv_tema(ajustes.color_pagina);
    f.velocidad = lec.vy;
    f.en_gesto = lec.gesto;
    if (debajo) f.n = f.n_visibles;
    static kv_pieza v[512];
    int n = kv_teselas_fotograma(d->teselas, &f, v, 512);
    if (!debajo && kv_teselas_avisar(d->teselas)) en_interfaz([] { avisar(t(T_falta_contenido), true); });
#ifdef KV_PRUEBAS_UI
    if (!debajo) medir(f, v, n);
#endif
    for (int i = 0; i < n; i++) {
        kv_pieza &p = v[i];
        Textura *t = static_cast<Textura *>(p.textura);
        ID2D1Bitmap *b = textura(t);
        if (!b) continue;
        double x = p.nitida ? floor(p.x + 0.5) : p.x, y = p.nitida ? floor(p.y + 0.5) : p.y;
        D2D1_RECT_F a = D2D1::RectF(float(x), float(y), float(x + p.w), float(y + p.h));
        D2D1_RECT_F de = D2D1::RectF(p.u0 * float(t->w), p.v0 * float(t->h), p.u1 * float(t->w), p.v1 * float(t->h));
        vt.d->DrawBitmap(b, a, 1, p.nitida ? D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, de);
    }
}

void vista_dibujar(const Pieza &) {
    if (!lista()) return;
    mover();
    double y0, alto;
    kv_vista_posicion(lec.vista, nullptr, &y0, nullptr, &alto);
    lec.n_hojas = kv_vista_fotograma(lec.vista, lec.gesto ? 0 : lec.ph * 1.5, lec.vy, lec.hojas, 64, &lec.visibles);
    doc_teselas(lec.doc);
    ID2D1DeviceContext *d = vt.d;
    d->PushAxisAlignedClip(lec.sitio, D2D1_ANTIALIAS_MODE_ALIASED);
    d->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    d->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED); /* las teselas van pegadas: sin esto se vería la junta */
    D2D1_MATRIX_3X2_F base = D2D1::Matrix3x2F::Translation(float(lec.px), float(lec.py));
    d->SetTransform(base);
    if (lec.presenta) d->FillRectangle(D2D1::RectF(0, 0, float(lec.pw), float(lec.ph)), pincel(D2D1::ColorF(0)));
    D2D1_COLOR_F papel = rgb(kv_tema_color(kv_tema(ajustes.color_pagina), 0xffffff));
    float u = floorf(mayor(1.f, vt.escala));
    for (int i = 0; i < lec.visibles; i++) {
        const kv_hoja &h = lec.hojas[i];
        float x = floorf(float(h.x) + 0.5f), y = floorf(float(h.y) + 0.5f);
        if (!lec.presenta) d->FillRectangle(D2D1::RectF(x - u, y - u, x + float(h.ancho) + u, y + float(h.alto) + u), pincel(color(C_CONTORNO)));
        d->FillRectangle(D2D1::RectF(x, y, x + float(h.ancho), y + float(h.alto)), pincel(papel));
    }
    if (lec.viejo) { /* recién guardado: el de antes, debajo hasta que el nuevo esté dibujado */
        if (reloj() < lec.viejo_hasta && lec.viejo->graficos == perdida) {
            piezas(lec.viejo, true);
            animar();
        } else {
            doc_cerrar(lec.viejo);
            lec.viejo = nullptr;
        }
    }
    piezas(lec.doc, false);
    int ven[8], n = 0;
    for (int i = 0; i < lec.visibles && n < 8; i++) ven[n++] = lec.hojas[i].pagina;
    if (fabs(lec.vy) < 6000 * vt.escala) pags_pedir(ven, n);
    d->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float z = kv_vista_zoom_actual(lec.vista) * densidad();
    for (int i = 0; i < lec.visibles; i++) {
        int p = lec.hojas[i].pagina;
        D2D1_MATRIX_3X2_F m = matriz(p) * *D2D1::Matrix3x2F::ReinterpretBaseType(&base);
        d->SetTransform(m);
        campos_dibujar(p);
        d->SetTransform(m);
        notas_dibujar(p, m, z);
        d->SetTransform(m);
        busqueda_dibujar(p, cuadro);
        int a, b;
        Pag *q = pag(p);
        if (q && q->texto && seleccion_en(p, &a, &b)) {
            static kv_cuad c[2048];
            int k = menor(kv_texto_cajas(q->texto, a, b, c, 2048), 2048);
            for (int j = 0; j < k; j++) cuadro(c[j], color(C_ACENTO, 0.28f));
            if (vt.tactil && lec.sel) { /* los tiradores */
                float r = 9 / z * vt.escala;
                if (k && (p == menor(lec.sa_p, lec.sc_p))) d->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c[0].x[3], c[0].y[3] + r), r, r), pincel(color(C_ACENTO)));
                if (k && (p == mayor(lec.sa_p, lec.sc_p))) d->FillEllipse(D2D1::Ellipse(D2D1::Point2F(c[k - 1].x[2], c[k - 1].y[2] + r), r, r), pincel(color(C_ACENTO)));
            }
        }
    }
    d->SetUnitMode(D2D1_UNIT_MODE_DIPS);
    d->SetTransform(D2D1::Matrix3x2F::Identity());
    d->PopAxisAlignedClip();
    if (!vt.pulsada && lec.vy != 0 && lec.pendiente_y == 0 && !vt.tactil) lec.vy = 0;
}

/* ==================== Selección ==================== */

void seleccion_quitar() {
    lec.sel = false;
    repintar();
}

static void ordenada(int *p0, int *i0, int *p1, int *i1) {
    bool alreves = lec.sc_p < lec.sa_p || (lec.sc_p == lec.sa_p && lec.sc_i < lec.sa_i);
    *p0 = alreves ? lec.sc_p : lec.sa_p;
    *i0 = alreves ? lec.sc_i : lec.sa_i;
    *p1 = alreves ? lec.sa_p : lec.sc_p;
    *i1 = alreves ? lec.sa_i : lec.sc_i;
}

Tramo seleccion_tramo() {
    Tramo r;
    ordenada(&r.p0, &r.i0, &r.p1, &r.i1);
    return r;
}

/* Qué parte de una página está seleccionada */
bool seleccion_en(int p, int *a, int *b) {
    if (!lec.sel) return false;
    int p0, i0, p1, i1;
    ordenada(&p0, &i0, &p1, &i1);
    if (p < p0 || p > p1) return false;
    Pag *q = pag(p);
    int n = q && q->texto ? kv_texto_n(q->texto) : 0;
    *a = p == p0 ? menor(i0, n) : 0;
    *b = p == p1 ? menor(i1, n) : n;
    return *b > *a;
}

void seleccion_todo(bool solo) {
    if (!lista()) return;
    int p = kv_vista_pagina(lec.vista);
    lec.sa_p = solo ? p : 0;
    lec.sa_i = 0;
    lec.sc_p = solo ? p : lec.doc->paginas - 1;
    lec.sc_i = INT_MAX;
    lec.sel = true;
    repintar();
}

static Txt juntar(kv_doc *d, int p0, int i0, int p1, int i1, int tope) {
    Vec<char> s;
    for (int p = p0; p <= p1; p++) {
        const kv_texto *x = kv_doc_texto(d, p);
        if (!x) continue;
        int n = kv_texto_n(x), a = p == p0 ? menor(i0, n) : 0, b = p == p1 ? menor(i1, n) : n;
        char *u = b > a ? kv_texto_utf8(x, a, b) : nullptr;
        kv_texto_soltar(x);
        if (!u) continue;
        size_t k = strlen(u);
        if (s.n && k) s.poner('\n');
        if (k < size_t(INT_MAX - s.n) / 2) {
            s.sitio(s.n + int(k) + 1);
            memcpy(s.v + s.n, u, k);
            s.n += int(k);
        }
        free(u);
        if (tope && s.n > tope) break;
    }
    s.poner(0);
    /* un guion de final de renglón no es de la palabra, y el Bloc de notas quiere \r\n */
    Txt w = a16(s.v);
    int n = w.largo(), k = 0;
    wchar_t *r = static_cast<wchar_t *>(pedir((size_t(n) * 2 + 1) * sizeof(wchar_t)));
    for (int i = 0; i < n; i++) {
        if (w[i] == 0xad && i + 1 < n && w[i + 1] == L'\n') i++;
        else if (w[i] == L'\n') {
            r[k++] = L'\r';
            r[k++] = L'\n';
        } else r[k++] = w[i];
    }
    Txt fin;
    fin.poner(r, k);
    free(r);
    return recortado(fin);
}

Txt seleccion_texto(int tope) {
    if (!lec.sel) return Txt();
    int p0, i0, p1, i1;
    ordenada(&p0, &i0, &p1, &i1);
    return juntar(lec.doc->d, p0, i0, p1, i1, tope);
}

void seleccion_copiar() {
    if (!lec.sel) return;
    struct C { Doc *d; int p0, i0, p1, i1; Txt s; } *c = new C();
    c->d = lec.doc;
    ordenada(&c->p0, &c->i0, &c->p1, &c->i1);
    doc_tomar(c->d);
    fondo([c] {
        c->s = juntar(c->d->d, c->p0, c->i0, c->p1, c->i1, 0);
        doc_dejar(c->d);
    }, [c] {
        if (!c->s.vacio() && portapapeles_poner(c->s, c->s.largo())) avisar(t(T_copiado));
        delete c;
    });
}

void seleccion_menu(float x, float y) {
    Menu &m = menu_nuevo();
    m.poner(T_copiar, O_COPIAR, 0, L"Ctrl+C");
    if (lec.doc->guardable) {
        static const int V[] = {0xffdc38, 0x7ed87e, 0x7cc0ff, 0xff8fbc};
        static const Id N[] = {T_amarillo, T_verde, T_azul, T_rosa};
        for (int i = 0; i < 4; i++) {
            Opcion &o = m.poner(T_NADA, O_RESALTAR, V[i], i ? nullptr : L"Ctrl+Mayús+H");
            o.texto = forma(t(T_resaltar_en), t(N[i]));
            o.circulo = V[i];
            o.raya = !i;
        }
        m.poner(T_subrayar, O_SUBRAYAR, 0, L"Ctrl+U");
        m.poner(T_tachar, O_TACHAR, 0, L"Ctrl+Mayús+X");
        m.poner(T_comentar, O_NOTA, 0, L"Ctrl+Mayús+M");
    }
    m.poner(T_buscar_seleccion, O_BUSCAR_SELECCION).raya = true;
    m.poner(T_seleccionar_todo, O_TODA_PAGINA, 0, L"Ctrl+Mayús+A");
    menu_abrir(x, y);
}

/* ==================== Qué hay debajo ==================== */

static const kv_enlace *enlace_en(Pag *p, float x, float y, float m) {
    const kv_enlace *r = nullptr;
    auto mira = [&](const kv_enlace *v, int n) {
        for (int i = 0; i < n; i++) if (x >= v[i].caja.x0 - m && x <= v[i].caja.x1 + m && y >= v[i].caja.y0 - m && y <= v[i].caja.y1 + m) r = &v[i];
    };
    mira(p->escritos, p->n_escritos);
    mira(p->enlaces, p->n_enlaces);
    return r;
}

static const kv_campo *campo_en(Pag *p, float x, float y, float m) {
    for (int i = p->n_campos - 1; i >= 0; i--) {
        const kv_campo &c = p->campos[i];
        if (campo_rellenable(c) && x >= c.caja.x0 - m && x <= c.caja.x1 + m && y >= c.caja.y0 - m && y <= c.caja.y1 + m) return &c;
    }
    return nullptr;
}

static const kv_adjunto *adjunto_en(Pag *p, float x, float y, float m) {
    for (int i = p->n_adjuntos - 1; i >= 0; i--) {
        const kv_adjunto &c = p->adjuntos[i];
        if (c.caja.x1 > c.caja.x0 && x >= c.caja.x0 - m && x <= c.caja.x1 + m && y >= c.caja.y0 - m && y <= c.caja.y1 + m) return &c;
    }
    return nullptr;
}

static LPCWSTR forma_cursor = IDC_ARROW;
LPCWSTR lector_cursor() { return forma_cursor; }

static void mirar(float x, float y) {
    forma_cursor = IDC_ARROW;
    int p;
    float a, b;
    if (!lista() || !a_pagina(x, y, &p, &a, &b)) return;
    if (lec.mano != M_LEER) {
        forma_cursor = IDC_CROSS;
        return;
    }
    Pag *q = pag(p);
    if (!q) return;
    const kv_campo *c = campo_en(q, a, b, 0);
    if (c) forma_cursor = c->tipo == KV_CAMPO_TEXTO ? IDC_IBEAM : IDC_HAND;
    else if (enlace_en(q, a, b, 0) || adjunto_en(q, a, b, 0) || nota_en(p, a, b, 0)) forma_cursor = IDC_HAND;
    else if (q->texto && kv_texto_car_en_punto(q->texto, a, b, 4) >= 0) forma_cursor = IDC_IBEAM;
}

void enlace_preguntar(const char *uri) {
    static Txt cual;
    cual = a16(uri);
    Dialogo &d = dialogo_nuevo(T_abrir_enlace, cual, T_abrir_corto, T_copiar_enlace, [](int k) {
        if (k == 0) mandar(O_ABRIR_ENLACE, reinterpret_cast<intptr_t>(static_cast<const wchar_t *>(cual)));
        else if (k == 1) mandar(O_COPIAR_ENLACE, reinterpret_cast<intptr_t>(static_cast<const wchar_t *>(cual)));
    });
    d.b[2] = T_cancelar;
    dialogo_abrir();
}

void pulsar_enlace(const kv_enlace &e) {
    if (e.uri) enlace_preguntar(e.uri);
    else vista_ir(e.destino);
}

/* Un clic o un toque sin arrastrar. false: ahí no había nada. */
static bool pulsar(float x, float y, float margen) {
    int p;
    float a, b;
    bool en = a_pagina(x, y, &p, &a, &b);
    if (lec.mano == M_NOTA) {
        if (en) nota_poner(p, a, b);
        return true;
    }
    Pag *q = en ? pag(p) : nullptr;
    if (!q) return false;
    margen *= vt.escala / (kv_vista_zoom_actual(lec.vista) * densidad());
    const kv_campo *c = campo_en(q, a, b, margen);
    if (c) return campo_usar(p, c->id);
    const kv_adjunto *j = adjunto_en(q, a, b, margen);
    if (j) {
        adjunto_guardar(j->id, a16(j->nombre));
        return true;
    }
    const kv_enlace *e = enlace_en(q, a, b, margen);
    if (e) {
        kv_enlace copia = *e;
        pulsar_enlace(copia);
        return true;
    }
    Ficha *f = nota_en(p, a, b, margen);
    if (f) {
        nota_ver(f);
        return true;
    }
    return false;
}

/* ==================== Ratón ==================== */

static struct { bool abajo, movido, enlace; float x, y; int clics, g0, g1, gp; bool lapiz; } rt;
static double ultimo_borde;

/* Amplía la selección hasta el punto, por letras, palabras o líneas */
static void ampliar(float x, float y) {
    int p;
    float a, b;
    a_pagina(x, y, &p, &a, &b);
    Pag *q = pag(p);
    if (!q || !q->texto) return;
    int i = kv_texto_en_punto(q->texto, a, b, -1);
    if (i < 0) return;
    if (rt.clics >= 2) {
        int d = i, h = i, c = kv_texto_car_en_punto(q->texto, a, b, 1e6f);
        if (c >= 0) (rt.clics == 2 ? kv_texto_palabra : kv_texto_linea)(q->texto, c, &d, &h);
        bool antes = p < rt.gp || (p == rt.gp && d < rt.g0);
        lec.sa_p = rt.gp;
        lec.sa_i = antes ? rt.g1 : rt.g0;
        i = antes ? d : p == rt.gp ? mayor(h, rt.g1) : h;
    }
    lec.sc_p = p;
    lec.sc_i = i;
    lec.sel = lec.sa_p != lec.sc_p || lec.sa_i != lec.sc_i;
    repintar();
}

static bool seleccionar_en(float x, float y, int clics) {
    int p, d, h;
    float a, b;
    a_pagina(x, y, &p, &a, &b);
    Pag *q = pag(p);
    int c = q && q->texto ? kv_texto_car_en_punto(q->texto, a, b, 12) : -1;
    if (c < 0) return false;
    (clics == 2 ? kv_texto_palabra : kv_texto_linea)(q->texto, c, &d, &h);
    lec.sa_p = lec.sc_p = rt.gp = p;
    lec.sa_i = rt.g0 = d;
    lec.sc_i = rt.g1 = h;
    lec.sel = h > d;
    repintar();
    return lec.sel;
}

/* `que`: 0 baja, 1 arrastra, 2 sube, 3 pasa por encima */
void lector_raton(int que, float x, float y, int clics, bool mayus) {
    if (que == 3) {
        mirar(x, y);
        if (lec.barra_fuera) {
            lec.barra_fuera = false;
            lec.quieto_desde = 0;
        }
        return;
    }
    if (!lista()) return;
    int p;
    float a, b;
    if (que == 0) {
        vista_quieta();
        lec.volver_hasta = menor(lec.volver_hasta, reloj() + 6);
        rt = {};
        rt.abajo = true;
        rt.x = x;
        rt.y = y;
        rt.clics = clics;
        campo_acabar();
        bool en = a_pagina(x, y, &p, &a, &b);
        if (lec.mano == M_LAPIZ) {
            if (en) trazo_empezar(p, a, b);
            rt.lapiz = en;
            return;
        }
        if (lec.mano == M_NOTA || lec.presenta) return;
        if (clics >= 2 && seleccionar_en(x, y, clics)) {
            rt.movido = true;
            return;
        }
        Pag *q = pag(p);
        int i = q && q->texto ? kv_texto_en_punto(q->texto, a, b, -1) : -1;
        if (mayus && lec.sel) {
            rt.clics = 1;
            ampliar(x, y);
            rt.movido = true;
            return;
        }
        lec.sel = false;
        lec.sa_p = p;
        lec.sa_i = mayor(i, 0);
        rt.enlace = i < 0;
    } else if (que == 1 && rt.abajo) {
        if (rt.lapiz) {
            float px, py;
            int k;
            a_pagina(x, y, &k, &px, &py);
            trazo_seguir(px, py);
            return;
        }
        if (lec.mano != M_LEER || lec.presenta) return;
        if (!rt.movido && fabsf(x - rt.x) < 4 && fabsf(y - rt.y) < 4) return;
        if (!rt.movido) { /* arrastrar desde un enlace selecciona su texto */
            rt.movido = true;
            lec.sel = true;
        }
        ampliar(x, y);
        /* por fuera del borde, la página sigue sola */
        float s = y < lec.sitio.top ? y - lec.sitio.top : y > lec.sitio.bottom ? y - lec.sitio.bottom : 0;
        if (s != 0 && reloj() - ultimo_borde > 0.012) {
            ultimo_borde = reloj();
            desplazar(0, entre(-40.f, s * 0.35f, 40.f) * vt.escala);
            animar();
        }
    } else if (que == 2 && rt.abajo) {
        rt.abajo = false;
        if (rt.lapiz) {
            trazo_acabar(true);
            return;
        }
        if (rt.movido) {
            if (lec.sel && rt.clics < 2) seleccion_menu(x + 4, y + 12);
            return;
        }
        if (lec.presenta) mandar(x < lec.sitio.left + (lec.sitio.right - lec.sitio.left) / 3 ? O_ANTERIOR : O_SIGUIENTE);
        else pulsar(x, y, 0);
    }
}

/* Mientras se arrastra por fuera no llegan mensajes si el ratón está quieto: lo pide cada fotograma */
static void seguir_arrastre() {
    if (rt.abajo && rt.movido && vt.pulsada == N_DOC && !rt.lapiz && vt.my >= 0 && (vt.my < lec.sitio.top || vt.my > lec.sitio.bottom)) lector_raton(1, vt.mx, vt.my, rt.clics, false);
}

void lector_menu(float x, float y) {
    if (!lista() || lec.presenta) return;
    int p, d, h;
    float a, b;
    bool en = a_pagina(x, y, &p, &a, &b);
    Pag *q = en ? pag(p) : nullptr;
    if (q) {
        const kv_enlace *e = enlace_en(q, a, b, 0);
        if (e && e->uri && !lec.sel) {
            static Txt cual;
            cual = a16(e->uri);
            Menu &m = menu_nuevo();
            m.poner(T_abrir_corto, O_ABRIR_ENLACE, reinterpret_cast<intptr_t>(static_cast<const wchar_t *>(cual)));
            m.poner(T_copiar_enlace, O_COPIAR_ENLACE, reinterpret_cast<intptr_t>(static_cast<const wchar_t *>(cual)));
            menu_abrir(x, y);
            return;
        }
        int i = q->texto ? kv_texto_car_en_punto(q->texto, a, b, 6) : -1;
        bool dentro = seleccion_en(p, &d, &h) && i >= d && i < h;
        if (!dentro && i >= 0) seleccionar_en(x, y, 2); /* la palabra de debajo, como los demás programas */
        else if (!dentro) lec.sel = false;
        if (lec.sel) {
            seleccion_menu(x, y);
            return;
        }
    }
    Menu &m = menu_nuevo();
    if (lec.doc->guardable) {
        m.poner(T_dibujar, O_DIBUJAR, 0, L"Ctrl+Mayús+P");
        m.poner(T_anadir_nota, O_NOTA, 0, L"Ctrl+Mayús+M");
    }
    m.poner(T_seleccionar_todo, O_TODA_PAGINA, 0, L"Ctrl+Mayús+A");
    m.poner(T_buscar, O_BUSCAR, 0, L"Ctrl+F");
    m.poner(T_propiedades, O_PROPIEDADES, 0, L"Ctrl+I").raya = true;
    menu_abrir(x, y);
}

void lector_rueda(float x, float y, float dx, float dy, bool ctrl) {
    if (!lista()) return;
    if (ctrl) {
        lec.pendiente_x = lec.pendiente_y = 0;
        double z = lec.zoom_meta > 0 ? lec.zoom_meta : kv_vista_zoom_actual(lec.vista);
        lec.zoom_x = a_px(x);
        lec.zoom_y = a_py(y);
        lec.zoom_meta = entre(0.05, z * pow(1.2, dy), 64.);
        if (fabsf(dy) < 0.9f || !vt.animaciones) { /* la pinza del panel de precisión ya viene suave */
            kv_vista_zoom(lec.vista, float(lec.zoom_meta), float(lec.zoom_x), float(lec.zoom_y));
            lec.zoom_meta = 0;
        }
        repintar();
        return;
    }
    UINT lineas = 3, letras_ = 3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lineas, 0);
    SystemParametersInfoW(SPI_GETWHEELSCROLLCHARS, 0, &letras_, 0);
    double k = lineas == WHEEL_PAGESCROLL ? lec.ph * 0.9 : lineas * 40. * vt.escala;
    double mx = dx * letras_ * 40. * vt.escala, my = -dy * k;
    if (por_paginas()) { /* al llegar al borde, un paso más de rueda pasa de página */
        static double resto, cuando;
        double rx, ry;
        double antes, luego;
        kv_vista_posicion(lec.vista, nullptr, &antes, nullptr, nullptr);
        kv_vista_desplazar(lec.vista, mx, my, &rx, &ry);
        kv_vista_posicion(lec.vista, nullptr, &luego, nullptr, nullptr);
        double ya = reloj();
        if (ya - cuando > 0.4 || fabs(luego - antes) > 0.5) resto = 0;
        cuando = ya;
        if (fabs(luego - antes) < 0.5) resto += dy;
        if (fabs(resto) >= 1) {
            pasar(resto < 0 ? 1 : -1);
            resto = 0;
            cuando = ya;
        }
        lec.quieto_desde = ya;
    } else if (vt.animaciones && (fabsf(dy) >= 0.9f || fabsf(dx) >= 0.9f)) {
        lec.pendiente_x += mx;
        lec.pendiente_y += my;
    } else {
        static double cuando;
        double ya = reloj();
        lec.vy = my / mayor(0.004, ya - cuando);
        cuando = ya;
        desplazar(mx, my);
    }
    repintar();
}

/* ==================== Teclado ==================== */

static bool flecha(double dx, double dy) {
    lec.pendiente_x += dx * 60 * vt.escala;
    lec.pendiente_y += dy * 60 * vt.escala;
    repintar();
    return true;
}

static void pantallada(int s) {
    double y, alto;
    kv_vista_posicion(lec.vista, nullptr, &y, nullptr, &alto);
    if (por_paginas()) {
        double rx, ry;
        kv_vista_desplazar(lec.vista, 0, s * lec.ph * 0.9, &rx, &ry);
        double luego;
        kv_vista_posicion(lec.vista, nullptr, &luego, nullptr, nullptr);
        if (fabs(luego - y) < 1) pasar(s);
    } else {
        lec.pendiente_y += s * lec.ph * 0.9;
    }
    repintar();
}

/* Las teclas que mueven la página. false: no es de estas. */
bool vista_tecla(WPARAM k, bool mayus) {
    if (!lista()) return false;
    double ancho;
    kv_vista_posicion(lec.vista, nullptr, nullptr, &ancho, nullptr);
    bool cabe = ancho <= lec.pw + 1;
    static double g;
    if (lec.mano == M_NOTA && k == VK_RETURN) { /* en el centro de lo que se ve */
        int p;
        float a, b;
        a_pagina((lec.sitio.left + lec.sitio.right) / 2, (lec.sitio.top + lec.sitio.bottom) / 2, &p, &a, &b);
        nota_poner(p, a, b);
        return true;
    }
    switch (k) {
    case VK_UP: case 'K': if (lec.presenta) { mandar(O_ANTERIOR); return true; } return flecha(0, -1);
    case VK_DOWN: case 'J': if (lec.presenta) { mandar(O_SIGUIENTE); return true; } return flecha(0, 1);
    case VK_LEFT: if (!cabe && !lec.presenta) return flecha(-1, 0); mandar(O_ANTERIOR); return true;
    case VK_RIGHT: if (!cabe && !lec.presenta) return flecha(1, 0); mandar(O_SIGUIENTE); return true;
    case 'N': mandar(O_SIGUIENTE); return true;
    case 'P': mandar(O_ANTERIOR); return true;
    case VK_PRIOR: pantallada(-1); return true;
    case VK_NEXT: pantallada(1); return true;
    case VK_SPACE: pantallada(mayus ? -1 : 1); return true;
    case VK_HOME: mandar(O_INICIO); return true;
    case VK_END: mandar(O_FIN); return true;
    case 'G':
        if (mayus) mandar(O_FIN);
        else if (reloj() - g < 0.6) mandar(O_INICIO);
        g = mayus ? 0 : reloj();
        return true;
    default: return false;
    }
}

void vista_paso(int sentido) {
    if (!lista()) return;
    vista_quieta();
    if (por_paginas()) {
        pasar(sentido);
        if (sentido < 0) kv_vista_ir_pagina(lec.vista, kv_vista_pagina(lec.vista));
    } else {
        int p = kv_vista_pagina(lec.vista), a = p;
        kv_hoja h[16];
        int n = kv_vista_hojas(lec.vista, 0, h, 16);
        double y = 0;
        for (int i = 0; i < n; i++) if (h[i].pagina == p) y = h[i].y;
        /* las de su misma fila, en la vista doble */
        for (int i = 0; i < n; i++) if (fabs(h[i].y - y) < 1 || (h[i].y < y + 1 && h[i].y + h[i].alto > y)) a = sentido > 0 ? mayor(a, h[i].pagina) : menor(a, h[i].pagina);
        kv_vista_ir_pagina(lec.vista, entre(0, a + sentido, lec.doc->paginas - 1));
    }
    repintar();
}

/* ==================== Dedos y lápiz ==================== */

static struct {
    float x, y, x0, y0, sep;
    double t, t0, ultimo_toque;
    float ux, uy;
    bool abajo, mueve, pinza, selecciona, hecho, lapiz, zoom_uno;
    double vx, vy;
    int tirador;
} dd;

static void doble_toque(float x, float y) {
    int p;
    float a, b;
    float z = kv_vista_zoom_actual(lec.vista), base = zoom_ancho();
    if (z > base * 1.05f || z < base * 0.95f) {
        kv_vista_ajustar(lec.vista, KV_AJUSTE_ANCHO);
        repintar();
        return;
    }
    kv_rect c;
    if (a_pagina(x, y, &p, &a, &b)) {
        Pag *q = pag(p);
        if (q && q->texto && kv_vista_giro_actual(lec.vista) == 0 && kv_texto_bloque(q->texto, a, b, &c)) {
            float k = float(lec.pw - 32 * vt.escala) / ((c.x1 - c.x0) * densidad());
            if (k > z * 1.25f && k < base * 4) {
                kv_vista_encuadrar(lec.vista, p, c, float(a_px(x)), float(a_py(y)));
                repintar();
                return;
            }
        }
    }
    lec.zoom_x = a_px(x);
    lec.zoom_y = a_py(y);
    lec.zoom_meta = base * 2.5;
    repintar();
}

/* ¿Se ha cogido un extremo de la selección? */
static bool cogido(float x, float y) {
    if (!lec.sel) return false;
    int p0, i0, p1, i1;
    ordenada(&p0, &i0, &p1, &i1);
    for (int k = 0; k < 2; k++) {
        Pag *q = pag(k ? p1 : p0);
        if (!q || !q->texto) continue;
        int d, h;
        kv_cuad c[256];
        if (!seleccion_en(q->pagina, &d, &h)) continue;
        int n = menor(kv_texto_cajas(q->texto, d, h, c, 256), 256);
        if (!n) continue;
        const kv_cuad &u = k ? c[n - 1] : c[0];
        double sx, sy;
        kv_vista_a_pantalla(lec.vista, q->pagina, k ? u.x[2] : u.x[3], k ? u.y[2] : u.y[3], &sx, &sy);
        if (hypot(a_px(x) - sx, a_py(y) - sy) > 28 * vt.escala) continue;
        /* el otro extremo se queda quieto */
        lec.sa_p = k ? p0 : p1;
        lec.sa_i = k ? i0 : i1;
        lec.sc_p = k ? p1 : p0;
        lec.sc_i = k ? i1 : i0;
        return true;
    }
    return false;
}

void lector_dedos(int que, float ax, float ay, float bx, float by, int n, bool lapiz, bool goma) {
    if (!lista()) return;
    double ya = reloj();
    float x = n > 1 ? (ax + bx) / 2 : ax, y = n > 1 ? (ay + by) / 2 : ay, sep = n > 1 ? hypotf(ax - bx, ay - by) : 0;
    int p;
    float a, b;
    bool en = a_pagina(x, y, &p, &a, &b);
    if (que == 3) {
        trazo_acabar(false);
        dd = {};
        return;
    }
    if (que == 0 && n == 1) {
        double ultimo = dd.ultimo_toque;
        float ux = dd.ux, uy = dd.uy;
        dd = {};
        dd.x = dd.x0 = x;
        dd.y = dd.y0 = y;
        dd.t = dd.t0 = ya;
        dd.abajo = true;
        dd.ultimo_toque = ultimo;
        dd.ux = ux;
        dd.uy = uy;
        vista_quieta();
        /* el lápiz dibuja siempre que esté puesto; un dedo, solo si no hay lápiz de verdad */
        if (goma || (lapiz && lec.mano == M_LAPIZ) || lec.mano == M_LAPIZ) {
            dd.lapiz = true;
            if (goma) borrar_en(p, a, b, 6);
            else if (en) trazo_empezar(p, a, b);
            return;
        }
        rt.clics = 1;
        dd.selecciona = cogido(x, y);
        dd.zoom_uno = ya - dd.ultimo_toque < 0.3 && hypotf(x - dd.ux, y - dd.uy) < 40;
        SetTimer(vt.h, 5, 520, nullptr);
        return;
    }
    if (que == 0 && n == 2) { /* dos dedos: mover y ampliar, también dibujando */
        trazo_acabar(false);
        dd.lapiz = dd.selecciona = dd.zoom_uno = false;
        dd.pinza = dd.mueve = true;
        dd.sep = mayor(sep, 1.f);
        dd.x = x;
        dd.y = y;
        dd.vx = dd.vy = 0;
        return;
    }
    if (que == 1) {
        if (dd.lapiz) {
            if (goma) borrar_en(p, a, b, 6);
            else trazo_seguir(a, b);
            return;
        }
        if (!dd.mueve && hypotf(x - dd.x0, y - dd.y0) < 8) return;
        if (!dd.mueve) {
            dd.mueve = true;
            dd.x = x;
            dd.y = y;
        }
        if (dd.selecciona) {
            ampliar(x, y - 24);
            dd.x = x;
            dd.y = y;
            return;
        }
        double dt = mayor(ya - dd.t, 0.001);
        if (dd.pinza && n > 1) {
            kv_vista_zoom(lec.vista, kv_vista_zoom_actual(lec.vista) * sep / mayor(dd.sep, 1.f), float(a_px(x)), float(a_py(y)));
            dd.sep = mayor(sep, 1.f);
            lec.gesto = true;
        }
        if (dd.zoom_uno) { /* doble toque y arrastrar: zoom con un dedo */
            kv_vista_zoom(lec.vista, kv_vista_zoom_actual(lec.vista) * expf((y - dd.y) * 0.008f), float(a_px(dd.x0)), float(a_py(dd.y0)));
            dd.y = y;
            return;
        }
        double mx = -(x - dd.x) * vt.escala, my = -(y - dd.y) * vt.escala;
        double r = desplazar(mx, my);
        dd.vx = dd.vx * 0.5 + mx / dt * 0.5;
        dd.vy = fabs(r) > 0.5 ? 0 : dd.vy * 0.5 + my / dt * 0.5;
        dd.x = x;
        dd.y = y;
        dd.t = ya;
        return;
    }
    if (que != 2) return;
    dd.abajo = n > 1;
    if (dd.lapiz) {
        trazo_acabar(true);
        return;
    }
    if (n > 1) { /* queda un dedo: que no dé un salto */
        dd.pinza = false;
        dd.x = bx;
        dd.y = by;
        dd.hecho = true;
        return;
    }
    KillTimer(vt.h, 5);
    if (dd.selecciona) {
        if (lec.sel) seleccion_menu(x, y + 24);
        return;
    }
    if (dd.mueve) {
        if (dd.zoom_uno) return;
        double ancho;
        kv_vista_posicion(lec.vista, nullptr, nullptr, &ancho, nullptr);
        if (por_paginas() && ancho <= lec.pw + 1 && fabsf(x - dd.x0) > 48 && fabsf(x - dd.x0) > 1.5f * fabsf(y - dd.y0)) mandar(x < dd.x0 ? O_SIGUIENTE : O_ANTERIOR);
        else if (ya - dd.t < 0.06 && !dd.hecho) {
            lec.vx = entre(-8000., dd.vx, 8000.);
            lec.vy = entre(-12000., dd.vy, 12000.);
            repintar();
        }
        return;
    }
    if (dd.hecho || ya - dd.t0 > 0.5) return;
    if (dd.zoom_uno) {
        dd.ultimo_toque = 0;
        doble_toque(x, y);
        return;
    }
    dd.ultimo_toque = ya;
    dd.ux = x;
    dd.uy = y;
    if (lec.sel) {
        seleccion_quitar();
        return;
    }
    if (pulsar(x, y, 8)) {
        dd.ultimo_toque = 0;
        return;
    }
    float u = (x - lec.sitio.left) / (lec.sitio.right - lec.sitio.left);
    if (por_paginas() && (u < 0.18f || u > 0.82f)) mandar(u < 0.5f ? O_ANTERIOR : O_SIGUIENTE);
    else {
        lec.barra_fuera = !lec.barra_fuera;
        lec.quieto_desde = 0;
    }
    repintar();
}

/* El dedo lleva medio segundo quieto: selecciona la palabra */
static void dedo_quieto() {
    if (!dd.abajo || dd.mueve || dd.lapiz || dd.selecciona || dd.hecho || reloj() - dd.t0 < 0.5 || lec.mano != M_LEER || vt.pulsada || !vt.tactil) return;
    dd.hecho = true;
    if (seleccionar_en(dd.x, dd.y, 2)) {
        dd.selecciona = true;
        dd.hecho = false;
        rt.clics = 2;
    }
}

void vista_cada_fotograma() {
    seguir_arrastre();
    dedo_quieto();
}
