/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir el documento, las barras y las órdenes. */
#include "aplicacion.h"

#include <commdlg.h>
#include <shellapi.h>

Lector lec;

bool vista_tecla(WPARAM k, bool mayus);
void vista_paso(int sentido);
void vista_cada_fotograma();

/* ==================== Abrir ==================== */

static unsigned intento;       /* para no hacer caso a uno que ya se ha dejado */
static Txt clave_de;           /* el fichero que espera contraseña */
static double tecleado;        /* última señal de que hay alguien leyendo */

static void leer_piezas(Doc *d);

static void abierto(Doc *d, kv_err e, Reciente *r) {
    lec.abriendo = 0;
    if (!d) {
        lec.error = e;
        if (e == KV_E_CONTRASENA) {
            lec.error = KV_OK;
            Dialogo &q = dialogo_nuevo(T_contrasena_titulo, forma(t(T_contrasena_texto), static_cast<const wchar_t *>(lec.nombre)), T_abrir_corto, T_cancelar, [](int k) {
                Campo &c = campo(N_CAMPO_CLAVE);
                if (k == 0) {
                    char *s = a8(c.s);
                    Txt ruta = lec.ruta;
                    clave_de = lec.ruta;
                    lector_abrir(ruta, s);
                    SecureZeroMemory(s, strlen(s));
                    free(s);
                } else {
                    clave_de = L"";
                    lector_cerrar();
                }
                if (c.s.s) SecureZeroMemory(c.s.s, size_t(c.s.largo()) * sizeof(wchar_t));
                campo_poner(N_CAMPO_CLAVE, L"", false);
            });
            q.campo = N_CAMPO_CLAVE;
            q.fijo = true;
            if (!clave_de.vacio() && !wcscmp(clave_de, lec.ruta)) q.error = t(T_contrasena_mal);
            Campo &c = campo(N_CAMPO_CLAVE);
            c.clave = true;
            c.pista = T_contrasena;
            dialogo_abrir();
        }
        reciente_soltar(*r);
        delete r;
        repintar();
        return;
    }
    clave_de = L"";
    lec.doc = d;
    lec.vista = kv_vista_nueva(d->d);
    reciente_copiar(lec.ficha, *r);
    reciente_soltar(*r);
    delete r;
    lec.ficha.ruta = lec.ruta;
    lec.ficha.nombre = lec.nombre;
    lec.ficha.tam = lec.tam;
    lec.ficha.visible = true;
    lec.ficha.fecha = ahora_ms();
    lec.ficha.paginas = d->paginas;
    vista_empezar();
    vista_recordar(lec.ficha);
    lector_apuntar(false);
    leer_piezas(d);
    accesible_foco();
    repintar();
}

/* Lo que no hace falta para ver la primera página, después */
static void leer_piezas(Doc *d) {
    doc_tomar(d);
    struct R { bool guardable, capas; char **et; kv_adjunto *ad; int n, rasgos; } *r = new R();
    fondo([d, r] {
        r->guardable = kv_doc_guardable(d->d) == KV_OK;
        bool hay = false;
        r->et = static_cast<char **>(pedir(size_t(d->paginas) * sizeof(char *)));
        for (int i = 0; i < d->paginas; i++) {
            r->et[i] = kv_doc_etiqueta(d->d, i);
            hay |= r->et[i] != nullptr;
            if (i == 0 && !hay) break; /* o todas o ninguna */
        }
        if (!hay) {
            free(r->et);
            r->et = nullptr;
        }
        kv_capa *c;
        int n = kv_doc_capas(d->d, &c);
        for (int i = 0; i < n; i++) r->capas |= c[i].id != 0;
        kv_capas_liberar(c, n);
        r->n = kv_doc_adjuntos(d->d, -1, &r->ad);
        r->rasgos = kv_doc_rasgos(d->d);
    }, [d, r] {
        d->guardable = r->guardable;
        d->etiquetas = r->et;
        d->capas = r->capas;
        d->adjuntos = r->ad;
        d->n_adjuntos = r->n;
        d->firmas = r->rasgos & KV_DOC_FIRMADO ? 1 : 0;
        doc_dejar(d);
        delete r;
        repintar();
    });
}

void lector_abrir(const wchar_t *ruta, const char *clave) {
    Txt entera = ruta_entera(ruta);
    encima_fuera();
    lector_apuntar(false);
    lec.ruta = entera;
    lec.nombre = nombre_de(entera);
    lec.error = KV_OK;
    lec.abriendo = reloj();
    pantalla = V_LECTOR;
    vt.foco = N_DOC;
    titulo_ventana(lec.nombre);
    unsigned yo = ++intento;
    struct A { Txt ruta; char *clave; Doc *d; kv_err e; int64_t tam; Reciente *r; } *a = new A();
    a->ruta = entera;
    a->clave = clave ? _strdup(clave) : nullptr;
    a->r = new Reciente();
    a->r->modo = -1;
    fondo([a] {
        fichero_tam(a->ruta, &a->tam);
        a->e = KV_OK;
        a->d = doc_abrir(a->ruta, a->clave, nullptr, &a->e);
        if (a->clave) {
            SecureZeroMemory(a->clave, strlen(a->clave));
            free(a->clave);
        }
        if (a->d) reciente_buscar(a->ruta, a->tam, a->r);
    }, [a, yo] {
        if (yo != intento) {
            doc_cerrar(a->d);
            reciente_soltar(*a->r);
            delete a->r;
        } else {
            lec.tam = a->tam;
            abierto(a->d, a->e, a->r);
        }
        delete a;
    });
    SetTimer(vt.h, 2, 260, nullptr); /* la rueda de espera sale si tarda más de un cuarto de segundo */
    repintar();
}

void lector_cambiado() {
    if (!lec.doc || lec.doc->cambio_dicho || dialogo_abierto() || !kv_doc_cambiado(lec.doc->d)) return;
    lec.doc->cambio_dicho = true;
    bool pendiente = edicion_hay() || guardando() || guardar_a_medias();
    Dialogo &q = dialogo_nuevo(T_cambiado_titulo, t(pendiente ? T_cambiado_con_cambios : T_cambiado_texto), pendiente ? T_cerrar : T_reabrir, T_cancelar, [](int k) {
        if (k != 0 || edicion_hay() || guardando() || guardar_a_medias()) return;
        Txt ruta = lec.ruta;
        lector_cerrar();
        lector_abrir(ruta);
    });
    q.fijo = true;
    dialogo_abrir();
}

void lector_portada() {
    if (!lec.doc || lec.doc->protegido) return;
    Doc *d = lec.doc;
    Txt *r = new Txt(lec.ruta);
    doc_tomar(d);
    fondo([d, r] {
        portada_hacer(d->d, *r, true);
        doc_dejar(d);
    }, [r] { delete r; }, SAL_DEJA);
}

/* Recuerda por dónde va. `ya`: sin otro hilo, que el programa se acaba. */
void lector_apuntar(bool ya) {
    if (!lec.doc || !lec.vista) return;
    vista_apuntar(lec.ficha);
    lec.ficha.fecha = ahora_ms();
    if (ya) {
        reciente_apuntar(lec.ficha);
        return;
    }
    Reciente *r = new Reciente();
    reciente_copiar(*r, lec.ficha);
    fondo([r] { reciente_apuntar(*r); }, [r] {
        reciente_soltar(*r);
        delete r;
    });
}

void lector_cerrar() {
    intento++;
    if (lec.doc) lector_apuntar(true); /* que el inicio ya lo tenga */
    busqueda_cerrar();
    panel_soltar();
    hoja_cerrar();
    pags_vaciar();
    edicion_olvidar();
    guardar_olvidar();
    if (lec.vista) kv_vista_liberar(lec.vista);
    doc_cerrar(lec.viejo);
    doc_cerrar(lec.doc);
    lec.vista = nullptr;
    lec.doc = lec.viejo = nullptr;
    lec.abriendo = 0;
    lec.error = KV_OK;
    lec.sel = false;
    lec.mano = M_LEER;
    ponte_completa(false);
    titulo_ventana(nullptr);
    ir_a(V_INICIO);
}

void ir_a(Pantalla p) {
    pantalla = p;
    vt.foco = p == V_LECTOR ? unsigned(N_DOC) : 0;
    if (p == V_INICIO) inicio_leer();
    accesible_foco();
    repintar();
}

bool lector_puede_cerrar_ya() {
    nota_a_medias();
    if (!edicion_hay() && !guardando() && !guardar_a_medias()) return true;
    ShutdownBlockReasonCreate(vt.h, t(T_guardar_titulo));
    mandar(O_CERRAR_VENTANA);
    return false;
}

void lector_descansar() {
    if (!lec.doc) return;
    Doc *d = lec.doc;
    doc_tomar(d);
    fondo([d] { kv_doc_soltar_memoria(d->d); }, [d] { doc_dejar(d); });
}

/* El documento recién guardado ocupa el sitio del que había. */
void lector_relevar(Doc *nuevo) {
    if (!kv_vista_cambiar_doc(lec.vista, nuevo->d)) return;
    doc_cerrar(lec.viejo);
    lec.viejo = lec.doc;
    lec.viejo_hasta = reloj() + 1.5;
    lec.doc = nuevo;
    nuevo->guardable = true;
    lec.sel = false;
    campos_otro_doc();
    hoja_cerrar();
    pags_vaciar();
    panel_soltar();
    leer_piezas(nuevo);
    busqueda_otra_vez();
    repintar();
}

void lector_cambian_las_capas() {
    lec.sel = false;
    pags_vaciar();
    busqueda_otra_vez();
    repintar();
}

void lector_cambian_las_notas() { repintar(); }

/* ==================== Pantalla completa ==================== */

void lector_completa(bool si) {
    tecleado = reloj();
    if (!si && lec.presenta) {
        lec.presenta = false;
        vista_modo();
        if (lec.vista) kv_vista_ajustar(lec.vista, KV_AJUSTE_ANCHO);
    }
    if (!si) SetThreadExecutionState(ES_CONTINUOUS);
}

/* A pantalla completa la pantalla no se apaga hasta 10 minutos después de la última señal de vida */
void pantalla_despierta() {
    static double ultima;
    static float x, y;
    double ya = reloj();
    if (vt.mx != x || vt.my != y) tecleado = ya;
    x = vt.mx;
    y = vt.my;
    if (!vt.completa || ya - ultima < 20) return;
    ultima = ya;
    if (ya - tecleado < 600) SetThreadExecutionState(ES_DISPLAY_REQUIRED);
}

/* ==================== Montar ==================== */

void lector_fotograma() {
    if (!lec.doc) return;
    vista_cada_fotograma();
    pantalla_despierta();
    static double desde;
    static Doc *de;
    if (de != lec.doc) {
        de = lec.doc;
        desde = reloj();
        SetTimer(vt.h, 6, 1250, nullptr);
    }
    static Doc *hecha;
    if (reloj() - desde > 1.2 && hecha != lec.doc) {
        hecha = lec.doc;
        lector_portada();
    }
}

static void documento_pieza(const Pieza &p) { vista_dibujar(p); }

static void rueda_de_espera(const Pieza &p) {
    float x = (p.c.left + p.c.right) / 2, y = (p.c.top + p.c.bottom) / 2, r = 20;
    double k = vt.animaciones ? fmod(reloj() * 0.9, 1) : 0;
    vt.d->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), r, r), pincel(color(C_MAS_ALTA)), 4);
    ID2D1PathGeometry *g = nullptr;
    ID2D1GeometrySink *s = nullptr;
    if (SUCCEEDED(fabrica()->CreatePathGeometry(&g)) && SUCCEEDED(g->Open(&s))) {
        float a = float(k * 6.2832);
        s->BeginFigure(D2D1::Point2F(x + r * cosf(a), y + r * sinf(a)), D2D1_FIGURE_BEGIN_HOLLOW);
        s->AddArc(D2D1::ArcSegment(D2D1::Point2F(x + r * cosf(a + 1.6f), y + r * sinf(a + 1.6f)), D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
        s->EndFigure(D2D1_FIGURE_END_OPEN);
        s->Close();
        s->Release();
        vt.d->DrawGeometry(g, pincel(color(C_ACENTO)), 4);
    }
    if (g) g->Release();
    animar();
}

static bool marcada(int p) {
    for (int i = 0; i < lec.ficha.n_marcas; i++) if (lec.ficha.marcas[i] == p) return true;
    return false;
}

static void alternar_marca(int p) {
    Reciente &r = lec.ficha;
    bool estaba = marcada(p);
    int *v = static_cast<int *>(pedir(size_t(r.n_marcas + 1) * sizeof(int))), n = 0;
    for (int i = 0; i < r.n_marcas; i++) {
        if (!estaba && r.marcas[i] > p && (n == 0 || v[n - 1] < p)) v[n++] = p;
        if (r.marcas[i] != p) v[n++] = r.marcas[i];
    }
    if (!estaba && (n == 0 || v[n - 1] < p)) v[n++] = p;
    free(r.marcas);
    r.marcas = v;
    r.n_marcas = n;
    avisar(forma(t(estaba ? T_desmarcada : T_marcada), static_cast<const wchar_t *>(etiqueta(lec.doc, p))));
    lector_apuntar(false);
}

static void barra_de_arriba() {
    capa(K_BARRA);
    Pieza &f = pieza(0, R_NADA, caja(0, 0, vt.w, 56));
    f.fondo = C_ALTA;
    f.marcas = P_COGIBLE;
    p_icono(N_BARRA + 1, 8, 8, I_atras, t(T_atras), O_ATRAS);
    float x = vt.w - 48;
    p_icono(N_BARRA + 9, x, 8, I_mas, t(T_mas), O_MAS);
    if (lec.doc) {
        int p = kv_vista_pagina(lec.vista);
        p_icono(N_BARRA + 8, x -= 40, 8, I_buscar, t(T_buscar), O_BUSCAR);
        bool si = marcada(p);
        Pieza &m = p_icono(N_BARRA + 7, x -= 40, 8, si ? I_marcado : I_marcador, t(si ? T_desmarcar : T_marcar), O_MARCADOR);
        if (si) {
            m.color = C_ACENTO;
            m.marcas |= P_PUESTA;
        }
        if (edicion_hay() || guardando() || guardar_a_medias()) {
            const wchar_t *s = t(T_guardar);
            float w = medir(s, 15, true, 0).width + 32;
            Pieza &g = p_boton(N_BARRA + 6, caja(x -= w + 4, 8, w, 40), s, O_GUARDAR);
            if (guardando()) g.marcas |= P_APAGADA;
        }
    }
    Pieza &q = p_texto(caja(56, 8, x - 64, 40), lec.nombre, 16, C_TEXTO, P_CORTE_MEDIO | P_MEDIO);
    q.rol = R_TITULO;
}

/* La barra flotante: páginas, ajustes y zoom */
static void barra_de_abajo() {
    capa(K_BARRA);
    float cx = (lec.sitio.left + lec.sitio.right) / 2, y = lec.sitio.bottom - 16 - 48;
    double ya = reloj();
    static float a = 1;
    static double antes;
    bool esconde = lec.barra_fuera || (vt.completa && ya - lec.quieto_desde < 0.8) || (lec.quieto_desde > 0 && ya - lec.quieto_desde < 0.8 && fabs(lec.vy) > 400 * vt.escala);
    if (vt.foco == N_CAMPO_PAGINA) esconde = false;
    float meta = esconde ? 0 : 1, dt = float(entre(0.004, ya - antes, 0.05));
    antes = ya;
    a = vt.animaciones ? a + (meta - a) * (1 - expf(-dt * 14)) : meta;
    if (fabsf(a - meta) < 0.02f) a = meta;
    else animar();
    if (lec.quieto_desde > 0 && ya - lec.quieto_desde < 0.9) SetTimer(vt.h, 7, 900, nullptr);
    int p = kv_vista_pagina(lec.vista);
    Txt et = etiqueta(lec.doc, p);
    wchar_t num[16];
    _snwprintf(num, 16, L"%d", p + 1);
    if (a < 0.5f) { /* solo por qué página va */
        Txt s = forma(t(T_pagina_corta), static_cast<const wchar_t *>(et), lec.doc->paginas);
        float w = medir(s, 13, true, 0).width + 28;
        Pieza &e = pieza(0, R_ESTADO, caja(cx - w / 2, lec.sitio.bottom - 16 - 32, w, 32));
        e.fondo = C_ALTA;
        e.radio = 16;
        e.texto = dura(s);
        e.tam = 13;
        e.alfa = 1 - 2 * a;
        e.marcas = P_CENTRO | P_MEDIO | P_SOMBRA;
        return;
    }
    float alfa = 2 * a - 1;
    int de = vt.piezas.n;
    Txt total = wcscmp(et, num) ? forma(L"· %ls / %d", num, lec.doc->paginas) : forma(L"/ %d", lec.doc->paginas);
    Campo &c = campo(N_CAMPO_PAGINA);
    if (vt.foco != N_CAMPO_PAGINA && wcscmp(c.s, et)) campo_poner(N_CAMPO_PAGINA, et, false);
    c.al_intro = [](Campo &k, bool) {
        Txt s = recortado(k.s);
        int cual = -1;
        for (int i = 0; lec.doc->etiquetas && i < lec.doc->paginas && cual < 0; i++) {
            Txt e = etiqueta(lec.doc, i);
            if (CompareStringOrdinal(e, -1, s, -1, TRUE) == CSTR_EQUAL) cual = i;
        }
        wchar_t *fin;
        long n = wcstol(s, &fin, 10);
        if (cual < 0 && fin != s.s && !*fin && n >= 1 && n <= lec.doc->paginas) cual = int(n) - 1;
        if (cual < 0) {
            k.error = true;
            avisar(t(T_pagina_no_vale));
            return;
        }
        enfocar(N_DOC);
        vista_ir_pagina(cual, true);
    };
    float wc = entre(40.f, medir(c.s, 15, true, 0).width + 24, 120.f), wt = medir(total, 15, false, 0).width + 10;
    bool zoom = lec.sitio.right - lec.sitio.left > 420;
    float w = 8 + 40 + 4 + wc + wt + 4 + 40 + 8 + (zoom ? 9 + 40 + 60 + 40 : 0), x = floorf(cx - w / 2);
    Pieza &f = pieza(0, R_NADA, caja(x, y, w, 48));
    f.fondo = C_ALTA;
    f.radio = 24;
    f.marcas = P_SOMBRA | P_COGIBLE;
    x += 8;
    Pieza &pa = p_icono(N_BARRA + 20, x, y + 4, I_paginas, t(T_paginas_indice), O_PANEL);
    if (ajustes.panel) {
        pa.marcas |= P_PUESTA;
        pa.color = C_ACENTO;
    }
    x += 44;
    Pieza &k = pieza(N_CAMPO_PAGINA, R_CAMPO, caja(x, y + 8, wc, 32));
    k.fondo = C_MAS_ALTA;
    k.radio = 8;
    k.margen = 6;
    k.marcas = P_CENTRO;
    k.nombre = t(T_ir_a_pagina);
    x += wc + 6;
    p_texto(caja(x, y, wt, 48), total, 15, C_TEXTO);
    x += wt - 2;
    p_icono(N_BARRA + 21, x, y + 4, I_ajustes, t(T_vista), O_AJUSTES);
    x += 44;
    if (zoom) {
        Pieza &r = pieza(0, R_NADA, caja(x, y + 12, 1, 24));
        r.fondo = C_CONTORNO;
        x += 5;
        Pieza &m1 = p_icono(N_BARRA + 22, x, y + 4, I_NADA, t(T_t_alejar), O_ALEJAR);
        m1.texto = L"−";
        m1.tam = 20;
        m1.marcas = P_CENTRO;
        x += 40;
        Pieza &z = p_boton(N_BARRA + 23, caja(x, y + 6, 60, 36), forma(L"%d %%", int(kv_vista_zoom_actual(lec.vista) * 100 + 0.5f)), O_ZOOM_MENU);
        z.color = C_TEXTO;
        z.tam = 14;
        z.nombre = dura(forma(L"%ls: %ls", t(T_zoom), z.texto));
        x += 60;
        Pieza &m2 = p_icono(N_BARRA + 24, x, y + 4, I_NADA, t(T_t_acercar), O_ACERCAR);
        m2.texto = L"+";
        m2.tam = 20;
        m2.marcas = P_CENTRO;
    }
    for (int i = de; i < vt.piezas.n; i++) vt.piezas[i].alfa = alfa;
}

static void boton_volver(float abajo) {
    if (lec.volver_a < 0) return;
    double queda = lec.volver_hasta - reloj();
    if (queda <= 0) {
        lec.volver_a = -1;
        return;
    }
    SetTimer(vt.h, 8, UINT(queda * 1000) + 20, nullptr);
    capa(K_BARRA);
    Txt s = forma(t(T_volver_a), static_cast<const wchar_t *>(etiqueta(lec.doc, lec.volver_a)));
    float w = medir(s, 14, true, 0).width + 72, x = (lec.sitio.left + lec.sitio.right - w) / 2;
    Pieza &p = pieza(N_BARRA + 30, R_BOTON, caja(x, abajo - 44, w, 44));
    p.texto = p.nombre = dura(s);
    p.icono = I_volver;
    p.tam = 14;
    p.marcas = P_MEDIO | P_SOMBRA;
    p.margen = 14;
    p.radio = 22;
    p.fondo = C_ACENTO_SUAVE;
    p.color = C_SOBRE_ACENTO_SUAVE;
    p.orden = O_VOLVER;
}

/* El tirador del borde derecho, con «Página N» al arrastrarlo */
static void tirador() {
    double y, alto;
    kv_vista_posicion(lec.vista, nullptr, &y, nullptr, &alto);
    double recorrido = alto - lec.ph + 72 * vt.escala;
    if (recorrido < 4 || lec.presenta) return;
    capa(K_BARRA);
    float h = lec.sitio.bottom - lec.sitio.top - 8, largo = mayor(36.f, h * float(lec.ph / (alto + 1)));
    float ty = lec.sitio.top + 4 + (h - largo) * float(entre(0., y / recorrido, 1.));
    bool cogido = vt.pulsada == N_BARRA + 40;
    Pieza &p = pieza(N_BARRA + 40, R_DESLIZADOR, caja(lec.sitio.right - 14, lec.sitio.top, 14, lec.sitio.bottom - lec.sitio.top));
    p.nombre = t(T_desplazar);
    p.tope = 1000;
    p.valor = float(1000 * entre(0., y / recorrido, 1.));
    p.alfa = ty;
    p.margen = largo;
    p.pinta = [](const Pieza &q) {
        bool viva = vt.pulsada == q.id || vt.encima == q.id;
        float w = viva ? 8 : 4;
        vt.d->FillRoundedRectangle(D2D1::RoundedRect(caja(q.c.right - w - 3, q.alfa, w, q.margen), w / 2, w / 2), pincel(color(vt.pulsada == q.id ? C_ACENTO : C_SUAVE, viva ? 0.9f : 0.5f)));
    };
    if (!cogido) return;
    Txt s = forma(t(T_pagina_n), static_cast<const wchar_t *>(etiqueta(lec.doc, kv_vista_pagina(lec.vista))));
    float w = medir(s, 14, true, 0).width + 28;
    Pieza &b = pieza(0, R_ESTADO, caja(lec.sitio.right - 24 - w, entre(lec.sitio.top + 4, ty + largo / 2 - 18, lec.sitio.bottom - 40), w, 36));
    b.fondo = C_ACENTO;
    b.color = C_SOBRE_ACENTO;
    b.texto = dura(s);
    b.tam = 14;
    b.radio = 18;
    b.marcas = P_CENTRO | P_MEDIO;
}

/* En los deslizadores de color el valor va de lado; aquí, de arriba abajo */
static bool arrastrar_tirador(unsigned id, float v) {
    if (id != N_BARRA + 40) return false;
    double y, alto;
    kv_vista_posicion(lec.vista, nullptr, &y, nullptr, &alto);
    double recorrido = alto - lec.ph + 72 * vt.escala, k;
    if (vt.pulsada == id && vt.my >= 0) k = (vt.my - lec.sitio.top - 20) / (lec.sitio.bottom - lec.sitio.top - 40);
    else k = v / 1000;
    vista_quieta();
    double x;
    kv_vista_posicion(lec.vista, &x, nullptr, nullptr, nullptr);
    kv_vista_poner(lec.vista, x, entre(0., k, 1.) * recorrido);
    return true;
}

static void barra_de_lapiz() {
    capa(K_BARRA);
    float y = lec.sitio.bottom - 16 - 48, cx = (lec.sitio.left + lec.sitio.right) / 2;
    if (lec.mano == M_NOTA) {
        const wchar_t *s = t(T_toca_nota);
        float w = medir(s, 15, true, 0).width + 76, x = floorf(cx - w / 2);
        Pieza &f = pieza(0, R_ESTADO, caja(x, y, w - 40, 48));
        f.texto = s;
        f.margen = 20;
        f.marcas = P_MEDIO | P_COGIBLE;
        f.pinta = [](const Pieza &q) {
            vt.d->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(q.c.left, q.c.top, q.c.right + 40, q.c.bottom), 24, 24), pincel(color(C_ALTA)));
        };
        p_icono(N_BARRA + 50, x + w - 44, y + 4, I_cerrar, t(T_cancelar), O_LAPIZ_ACABAR);
        return;
    }
    static const int V[] = {0x245fbb, 0xc43830, 0x2a8a4a, 0x202020};
    static const Id N[] = {T_azul, T_rojo, T_verde, T_negro};
    float w = 16 + 4 * 40 + 3 * 40 + 8, x = floorf(cx - w / 2);
    Pieza &f = pieza(0, R_NADA, caja(x, y, w, 48));
    f.fondo = C_ALTA;
    f.radio = 24;
    f.marcas = P_SOMBRA | P_COGIBLE;
    x += 8;
    for (int i = 0; i < 4; i++, x += 40) {
        Pieza &p = pieza(N_BARRA + 51 + unsigned(i), R_OPCION, caja(x, y + 4, 40, 40));
        p.nombre = t(N[i]);
        p.radio = 20;
        p.orden = O_LAPIZ_COLOR;
        p.dato = V[i];
        p.valor = float(V[i]);
        if (lec.lapiz == V[i]) p.marcas = P_PUESTA;
        p.pinta = [](const Pieza &q) {
            D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F((q.c.left + q.c.right) / 2, (q.c.top + q.c.bottom) / 2), 12, 12);
            vt.d->FillEllipse(e, pincel(rgb(uint32_t(q.valor))));
            vt.d->DrawEllipse(e, pincel(color(q.marcas & P_PUESTA ? C_TEXTO : C_CONTORNO)), q.marcas & P_PUESTA ? 3.f : 1.f);
        };
    }
    Pieza &d = p_icono(N_BARRA + 56, x + 4, y + 4, I_deshacer, t(T_deshacer), O_DESHACER);
    if (!edicion_puede(false)) d.marcas |= P_APAGADA;
    Pieza &r = p_icono(N_BARRA + 57, x + 44, y + 4, I_rehacer, t(T_rehacer), O_REHACER);
    if (!edicion_puede(true)) r.marcas |= P_APAGADA;
    p_icono(N_BARRA + 58, x + 84, y + 4, I_hecho, t(T_hecho), O_LAPIZ_ACABAR);
}

void montar_lector() {
    bool barras = !vt.completa || (vt.my >= 0 && vt.my < 60 && !lec.presenta) || busqueda_abierta() || !lec.doc;
    float arriba = vt.completa ? 0 : 56, izq = 0;
    bool panel = ajustes.panel && lec.doc && !lec.presenta, encima = panel && vt.w < 760;
    if (panel && !encima) izq = 280;
    if (lec.doc && busqueda_abierta()) arriba += 52;
    D2D1_RECT_F sitio = D2D1::RectF(izq, arriba, vt.w, vt.h_);
    vista_medidas(sitio);
    if (lec.doc) {
        kv_vista_margenes(lec.vista, 12, 0, lec.presenta ? 0 : 72, 0);
        Pieza &d = pieza(N_DOC, R_DOCUMENTO, sitio);
        d.nombre = t(T_documento);
        d.pinta = documento_pieza;
        tirador();
        if (lec.mano != M_LEER) barra_de_lapiz();
        else if (campo_abierto()) campo_montar(sitio.left, sitio.bottom, sitio.right - sitio.left);
        else if (!lec.presenta) barra_de_abajo();
        if (lec.mano == M_LEER && !campo_abierto()) boton_volver(sitio.bottom - 76);
        if (busqueda_abierta()) {
            capa(K_BARRA);
            busqueda_montar(sitio.left, arriba - 52, vt.w - sitio.left);
        }
    } else if (lec.error != KV_OK) {
        float w = menor(vt.w - 48, 420.f), x = (vt.w - w) / 2, y = vt.h_ * 0.35f;
        const wchar_t *s = t(lec.error == KV_E_FICHERO ? T_err_fichero : lec.error == KV_E_MEMORIA ? T_err_memoria :
                             lec.error == KV_E_PROTECCION ? T_err_proteccion : T_err_formato);
        Pieza &q = p_texto(caja(x, y, w, 30), t(T_err_titulo), 20, C_TEXTO, P_CENTRO | P_MEDIO);
        q.rol = R_TITULO;
        p_texto(caja(x, y + 40, w, 66), s, 15, C_SUAVE, P_CENTRO | P_LINEAS | P_ARRIBA);
        float bw = medir(t(T_abrir_otro), 15, true, 0).width + 48;
        p_boton(N_BARRA + 60, caja((vt.w - bw) / 2, y + 112, bw, 44), t(T_abrir_otro), O_ABRIR, 0, true);
    } else if (lec.abriendo > 0 && reloj() - lec.abriendo > 0.25) {
        Pieza &e = pieza(0, R_ESTADO, sitio);
        e.nombre = t(T_cargando);
        e.pinta = rueda_de_espera;
    }
    if (barras) barra_de_arriba();
    if (panel) {
        capa(K_PANEL);
        panel_montar(D2D1::RectF(0, vt.completa ? 0 : 56, menor(280.f, vt.w - 40), vt.h_));
    }
}

void lector_deslizador(unsigned id, float v, bool fin) {
    if (lec.doc && arrastrar_tirador(id, v)) return;
    hoja_orden(O_COLOR, (intptr_t(id) << 32) | (intptr_t(int(v * 1000)) << 1) | fin);
}

/* ==================== Órdenes ==================== */

static void menu_mas() {
    Menu &m = menu_nuevo();
    Pieza *p = pieza_de(N_BARRA + 9);
    if (lec.doc) {
        if (lec.doc->guardable) {
            m.poner(T_dibujar, O_DIBUJAR, 0, L"Ctrl+Mayús+P");
            m.poner(T_anadir_nota, O_NOTA, 0, L"Ctrl+Mayús+M");
        }
        m.poner(T_compartir, O_COMPARTIR).raya = lec.doc->guardable;
        m.poner(T_mostrar_carpeta, O_MOSTRAR_CARPETA);
        m.poner(T_imprimir, O_IMPRIMIR, 0, L"Ctrl+P");
        m.poner(T_guardar_como, O_GUARDAR_COPIA, 0, L"Ctrl+Mayús+S");
        if (lec.doc->capas) m.poner(T_capas, O_CAPAS);
        if (lec.doc->n_adjuntos) m.poner(T_adjuntos, O_ADJUNTOS);
        if (lec.doc->firmas > 0) m.poner(T_firmas, O_FIRMAS, 0, L"F12");
        m.poner(T_propiedades, O_PROPIEDADES, 0, L"Ctrl+I");
        m.poner(vt.completa ? T_salir_completa : T_pantalla_completa, O_COMPLETA, 0, L"F11");
    }
    m.poner(T_abrir_otro, O_ABRIR, 0, L"Ctrl+O").raya = lec.doc != nullptr;
    m.poner(T_atajos, O_ATAJOS, 0, L"F1");
    m.poner(T_acerca, O_ACERCA);
    menu_abrir(p ? p->c.right : vt.w - 8, p ? p->c.bottom + 4 : 60, true);
}

static void menu_zoom() {
    Menu &m = menu_nuevo();
    kv_ajuste a = kv_vista_ajuste_actual(lec.vista);
    m.poner(T_t_ajustar, O_AJUSTAR_ANCHO, 0, L"Ctrl+9").puesta = a == KV_AJUSTE_ANCHO;
    m.poner(T_ajustar_pagina, O_AJUSTAR_PAGINA, 0, L"Ctrl+8").puesta = a == KV_AJUSTE_PAGINA;
    static const int V[] = {50, 75, 100, 125, 150, 200, 300, 400};
    for (int i = 0; i < 8; i++) {
        Opcion &o = m.poner(T_NADA, O_ZOOM, V[i], V[i] == 100 ? L"Ctrl+0" : nullptr);
        o.texto = forma(L"%d %%", V[i]);
        o.raya = !i;
        o.puesta = a == KV_LIBRE && fabsf(kv_vista_zoom_actual(lec.vista) * 100 - float(V[i])) < 0.5f;
    }
    Pieza *p = pieza_de(N_BARRA + 23);
    menu_abrir(p ? p->c.left - 40 : 100, p ? p->c.top - 4 : 100);
}

static void abrir_fuera(const wchar_t *uri) {
    /* el núcleo solo da http, https, ftp, mailto y tel; se vuelve a mirar por si acaso */
    static const wchar_t *const VALEN[] = {L"http://", L"https://", L"ftp://", L"mailto:", L"tel:"};
    bool vale = false;
    for (const wchar_t *v : VALEN) vale |= !_wcsnicmp(uri, v, wcslen(v));
#ifdef KV_PRUEBAS_UI
    prueba_fuera = forma(L"enlace %ls", uri);
    if (vale) return;
#endif
    if (!vale || reinterpret_cast<INT_PTR>(ShellExecuteW(vt.h, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL)) <= 32) avisar(t(T_sin_aplicacion), true);
}

void otra_ventana(const wchar_t *ruta) {
#ifdef KV_PRUEBAS_UI
    prueba_fuera = forma(L"ventana %ls", ruta);
    if (vt.h) return;
#endif
    wchar_t *yo = static_cast<wchar_t *>(pedir(32768 * sizeof(wchar_t)));
    GetModuleFileNameW(nullptr, yo, 32768);
    Txt orden = forma(L"\"%ls\" \"%ls\"", yo, ruta);
    STARTUPINFOW s = {};
    s.cb = sizeof(s);
    PROCESS_INFORMATION p;
    if (CreateProcessW(yo, orden.s, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) {
        AllowSetForegroundWindow(p.dwProcessId);
        CloseHandle(p.hProcess);
        CloseHandle(p.hThread);
    }
    free(yo);
}

/* Con uno ya abierto, se vea o no, en otra ventana; si no, en esta */
void abrir_ruta(const wchar_t *ruta) {
    if (lec.doc || lec.abriendo > 0) otra_ventana(ruta);
    else lector_abrir(ruta);
}

static void cerrar_ventana() {
    lector_apuntar(true);
    guardar_olvidar();
    DestroyWindow(vt.h);
}

void mandar(int orden, intptr_t dato) {
    if (menu_abierto() && orden != O_MENU_RECIENTE) menu_cerrar();
    tecleado = reloj();
    bool doc = lec.doc != nullptr;
    switch (orden) {
    case O_CERRAR_MENU: return;
    case O_CERRAR_HOJA: hoja_cerrar(); return;
    case O_DIALOGO: dialogo_cerrar(int(dato)); return;
    case O_ED_CORTAR: case O_ED_COPIAR: case O_ED_PEGAR: case O_ED_TODO: campo_orden(orden); return;
    /* ---------- el inicio y la aplicación ---------- */
    case O_ABRIR: {
        Txt r;
        if (elegir_pdf(&r)) abrir_ruta(r);
        return;
    }
    case O_ABRIR_RECIENTE: {
        Txt r = reciente_ruta(int(dato));
        abrir_ruta(r);
        return;
    }
    case O_MENU_RECIENTE: reciente_menu(int(dato & 0xffffff), dato >> 30 & 1); return;
    case O_QUITAR_RECIENTE: reciente_fuera(int(dato)); return;
    case O_COMPARTIR_RECIENTE: compartir(reciente_ruta(int(dato))); return;
    case O_CARPETA_RECIENTE: mostrar_en_carpeta(reciente_ruta(int(dato))); return;
    case O_ASPECTO: {
        Menu &m = menu_nuevo();
        static const Id N[] = {T_aspecto_sistema, T_aspecto_claro, T_aspecto_oscuro};
        for (int i = 0; i < 3; i++) m.poner(N[i], O_PONER_ASPECTO, i).puesta = ajustes.aspecto == i;
        Pieza *p = pieza_de(10);
        if (p) menu_abrir(p->c.right, p->c.bottom + 4, true);
        return;
    }
    case O_PONER_ASPECTO:
        ajustes.aspecto = int(dato);
        ajustes_escribir();
        tema_leer();
        return;
    case O_ACERCA: acerca_abrir(0); return;
    case O_AVISO: acerca_abrir(int(dato)); return;
    case O_CODIGO: abrir_fuera(L"https://github.com/Kripta-Studios/KriptaView"); return;
    case O_ATAJOS: hoja_atajos(); return;
    case O_CERRAR_VENTANA: con_cambios(T_descartar, cerrar_ventana); return;
    case O_ATRAS:
        if (pantalla == V_ACERCA) acerca_atras();
        else con_cambios(T_descartar, lector_cerrar);
        return;
    case O_COMPLETA: ponte_completa(!vt.completa); return;
    case O_MAS: menu_mas(); return;
    default: break;
    }
    if (!doc || pantalla != V_LECTOR) return;
    if (panel_orden(orden, dato) || hoja_orden(orden, dato)) {
        repintar();
        return;
    }
    switch (orden) {
    /* ---------- moverse ---------- */
    case O_SIGUIENTE: vista_paso(1); break;
    case O_ANTERIOR: vista_paso(-1); break;
    case O_INICIO: vista_ir_pagina(0, false); break;
    case O_FIN:
        vista_ir_pagina(lec.doc->paginas - 1, false);
        kv_vista_desplazar(lec.vista, 0, 1e9, nullptr, nullptr);
        break;
    case O_IR_PAGINA: vista_ir_pagina(int(dato), true); break;
    case O_SALTO_ATRAS: case O_VOLVER:
        vista_quieta();
        kv_vista_atras(lec.vista);
        lec.volver_a = -1;
        break;
    case O_SALTO_ADELANTE:
        vista_quieta();
        kv_vista_adelante(lec.vista);
        break;
    case O_PEDIR_PAGINA:
        lec.barra_fuera = false;
        lec.quieto_desde = 0;
        campo_poner(N_CAMPO_PAGINA, etiqueta(lec.doc, kv_vista_pagina(lec.vista)), true);
        vt.foco = N_CAMPO_PAGINA;
        accesible_foco();
        break;
    /* ---------- ver ---------- */
    case O_ACERCAR: vista_zoom(1.25); break;
    case O_ALEJAR: vista_zoom(0.8); break;
    case O_ZOOM_MENU: menu_zoom(); break;
    case O_ZOOM: vista_zoom(double(dato) / 100 / kv_vista_zoom_actual(lec.vista)); break;
    case O_TAM_REAL: vista_zoom(1 / double(kv_vista_zoom_actual(lec.vista))); break;
    case O_AJUSTAR_ANCHO: vista_ajustar(KV_AJUSTE_ANCHO); break;
    case O_AJUSTAR_PAGINA: vista_ajustar(KV_AJUSTE_PAGINA); break;
    case O_AJUSTES: hoja_ajustes(); break;
    case O_GIRAR: case O_GIRAR_IZQ:
        vista_quieta();
        kv_vista_giro(lec.vista, (kv_vista_giro_actual(lec.vista) + (orden == O_GIRAR ? 90 : 270)) % 360);
        break;
    case O_DISPOSICION:
        ajustes.modo = lec.ficha.modo = int(dato);
        ajustes_escribir();
        vista_modo();
        break;
    case O_CONTINUO_O_PAGINA: mandar(O_DISPOSICION, (lec.ficha.modo >= 0 ? lec.ficha.modo : ajustes.modo) == 1 ? 0 : 1); break;
    case O_UNA_O_DOS: mandar(O_DISPOSICION, (lec.ficha.modo >= 0 ? lec.ficha.modo : ajustes.modo) == 2 ? 0 : 2); break;
    case O_DOBLE_ANCHA: ajustes.doble_ancha = !ajustes.doble_ancha; ajustes_escribir(); vista_modo(); break;
    case O_PORTADA: ajustes.portada = !ajustes.portada; ajustes_escribir(); vista_modo(); break;
    case O_CAMBIAR_COLORES:
        ajustes.color_pagina = ajustes.color_pagina >= KV_INVERTIR ? KV_CLARO : ajustes.color_pagina + 1;
        ajustes_escribir();
        break;
    case O_PRESENTAR:
        if (lec.mano != M_LEER) mandar(O_LAPIZ_ACABAR);
        busqueda_cerrar();
        lec.presenta = !lec.presenta;
        ponte_completa(lec.presenta);
        vista_modo();
        kv_vista_ajustar(lec.vista, lec.presenta ? KV_AJUSTE_PAGINA : KV_AJUSTE_ANCHO);
        break;
    /* ---------- buscar y copiar ---------- */
    case O_BUSCAR: busqueda_abrir(nullptr); break;
    case O_BUSCAR_SELECCION: busqueda_abrir(seleccion_texto(200)); break;
    case O_BUSCAR_SIG: busqueda_paso(1); break;
    case O_BUSCAR_ANT: busqueda_paso(-1); break;
    case O_BUSCAR_CERRAR: busqueda_cerrar(); break;
    case O_BUSCAR_OPCIONES: {
        Pieza *p = pieza_de(N_BARRA + 74);
        busqueda_menu(p ? p->c.right : 100, p ? p->c.bottom + 4 : 100);
        break;
    }
    case O_BUSCAR_OPCION: busqueda_opcion(int(dato)); break;
    case O_COPIAR: seleccion_copiar(); break;
    case O_TODO: seleccion_todo(false); break;
    case O_TODA_PAGINA: seleccion_todo(true); break;
    case O_ABRIR_ENLACE: abrir_fuera(reinterpret_cast<const wchar_t *>(dato)); break;
    case O_COPIAR_ENLACE: {
        const wchar_t *s = reinterpret_cast<const wchar_t *>(dato);
        if (portapapeles_poner(s, int(wcslen(s)))) avisar(t(T_copiado));
        break;
    }
    /* ---------- anotar ---------- */
    case O_RESALTAR: nota_marcar(KV_NOTA_RESALTADO, dato ? int(dato) : 0xffdc38); break;
    case O_SUBRAYAR: nota_marcar(KV_NOTA_SUBRAYADO, 0x2866cd); break;
    case O_TACHAR: nota_marcar(KV_NOTA_TACHADO, 0xc43830); break;
    case O_NOTA: nota_comentar(); break;
    case O_DIBUJAR:
        if (lec.mano == M_LAPIZ) mandar(O_LAPIZ_ACABAR);
        else if (!lec.doc->guardable) avisar(t(T_no_rellenable), true);
        else {
            campo_acabar();
            busqueda_cerrar();
            seleccion_quitar();
            lec.mano = M_LAPIZ;
            if (!lec.lapiz) lec.lapiz = 0x245fbb;
        }
        break;
    case O_LAPIZ_COLOR: lec.lapiz = int(dato); trazo_otro(); break;
    case O_LAPIZ_ACABAR:
        trazo_acabar(false);
        trazo_otro();
        lec.mano = M_LEER;
        enfocar(N_DOC);
        break;
    case O_DESHACER: deshacer(false); break;
    case O_REHACER: deshacer(true); break;
    case O_NOTA_COLOR: case O_NOTA_BORRAR: case O_NOTA_EDITAR: nota_orden(orden, dato); break;
    case O_CAMPO_OPCION: campo_opcion(int(dato)); break;
    case O_CAMPO_ANT: campo_seguir(-1); break;
    case O_CAMPO_SIG: campo_seguir(1); break;
    case O_CAMPO_HECHO: campo_acabar(); break;
    /* ---------- documento ---------- */
    case O_MARCADOR: alternar_marca(kv_vista_pagina(lec.vista)); break;
    case O_QUITAR_MARCADOR: alternar_marca(int(dato)); break;
    case O_GUARDAR: if (edicion_hay() || guardar_a_medias()) guardar(); break;
    case O_GUARDAR_COPIA: guardar_copia(); break;
    case O_IMPRIMIR: imprimir(); break;
    case O_MOSTRAR_CARPETA: mostrar_en_carpeta(lec.ruta); break;
    case O_COMPARTIR: con_cambios(T_sin_cambios, [] { compartir(lec.ruta); }); break;
    case O_ADJUNTO:
        if (dato >= 0 && dato < lec.doc->n_adjuntos) {
            hoja_cerrar();
            adjunto_guardar(lec.doc->adjuntos[dato].id, a16(lec.doc->adjuntos[dato].nombre));
        }
        break;
    default: break;
    }
    repintar();
}

/* ==================== Teclas (docs/ATAJOS.md) ==================== */

bool lector_tecla(WPARAM k, bool ctrl, bool mayus, bool alt) {
    tecleado = reloj();
    int o = O_NADA;
    intptr_t dato = 0;
    if (ctrl && alt) {
        if (k == 'G') o = O_PEDIR_PAGINA;
    } else if (alt) {
        o = k == VK_LEFT ? O_SALTO_ATRAS : k == VK_RIGHT ? O_SALTO_ADELANTE : k == VK_RETURN ? O_PROPIEDADES : O_NADA;
    } else if (ctrl) {
        switch (k) {
        case 'O': o = O_ABRIR; break;
        case 'W': o = O_CERRAR_VENTANA; break;
        case 'F': o = O_BUSCAR; break;
        case 'G': o = mayus ? O_BUSCAR_ANT : O_BUSCAR_SIG; break;
        case 'C': o = O_COPIAR; break;
        case 'A': o = mayus ? O_TODA_PAGINA : O_TODO; break;
        case 'P': o = mayus ? O_DIBUJAR : O_IMPRIMIR; break;
        case 'I': o = O_PROPIEDADES; break;
        case 'D': o = O_MARCADOR; break;
        case 'S': o = mayus ? O_GUARDAR_COPIA : O_GUARDAR; break;
        case 'H': o = mayus ? O_RESALTAR : O_NADA; break;
        case 'U': o = O_SUBRAYAR; break;
        case 'X': o = mayus ? O_TACHAR : O_NADA; break;
        case 'M': o = mayus ? O_NOTA : O_NADA; break;
        case 'Z': o = mayus ? O_REHACER : O_DESHACER; break;
        case 'Y': o = O_REHACER; break;
        case VK_OEM_PLUS: case VK_ADD: o = O_ACERCAR; break;
        case VK_OEM_MINUS: case VK_SUBTRACT: o = O_ALEJAR; break;
        case '0': case VK_NUMPAD0: o = O_TAM_REAL; break;
        case '9': case VK_NUMPAD9: o = O_AJUSTAR_ANCHO; break;
        case '8': case VK_NUMPAD8: o = O_AJUSTAR_PAGINA; break;
        case VK_PRIOR: o = O_ANTERIOR; break;
        case VK_NEXT: o = O_SIGUIENTE; break;
        case VK_HOME: o = O_INICIO; break;
        case VK_END: o = O_FIN; break;
        default: break;
        }
    } else {
        switch (k) {
        case VK_F1: o = O_ATAJOS; break;
        case VK_F3: o = mayus ? O_BUSCAR_ANT : O_BUSCAR_SIG; break;
        case VK_F4: o = O_PANEL; break;
        case VK_F5: o = O_PRESENTAR; break;
        case VK_F11: o = O_COMPLETA; break;
        case VK_F12: o = O_FIRMAS; break;
        case VK_APPS: case VK_F10:
            if (k == VK_F10 && !mayus) return false;
            if (lec.sel) seleccion_menu(vt.mx >= 0 ? vt.mx : 200, vt.mx >= 0 ? vt.my : 200);
            else menu_mas();
            return true;
        case VK_ESCAPE:
            if (campo_abierto()) o = O_CAMPO_HECHO;
            else if (trazo_en_marcha()) {
                trazo_acabar(false);
                return true;
            } else if (lec.mano != M_LEER) o = O_LAPIZ_ACABAR;
            else if (busqueda_abierta()) o = O_BUSCAR_CERRAR;
            else if (lec.sel) {
                seleccion_quitar();
                return true;
            } else if (lec.presenta) o = O_PRESENTAR;
            else if (vt.completa) o = O_COMPLETA;
            else if (vt.foco != N_DOC) {
                enfocar(N_DOC);
                return true;
            } else if (!lec.doc) o = O_ATRAS;
            else return false;
            break;
        default: break;
        }
        Pieza *p = pieza_de(vt.foco);
        if (!o && lec.doc && (!p || p->rol != R_CAMPO)) {
            switch (k) {
            case 'R': o = mayus ? O_GIRAR_IZQ : O_GIRAR; break;
            case 'C': o = O_CONTINUO_O_PAGINA; break;
            case 'D': o = mayus ? O_PORTADA : O_UNA_O_DOS; break;
            case 'I': o = O_CAMBIAR_COLORES; break;
            case VK_DIVIDE: o = O_BUSCAR; break;
            default: break;
            }
            /* «/» está en otra tecla según el teclado */
            if (!o && MapVirtualKeyW(UINT(k), MAPVK_VK_TO_CHAR) == (mayus ? L'7' : L'/')) o = O_BUSCAR;
            if (!o) return vista_tecla(k, mayus);
        }
    }
    if (!o) return false;
    mandar(o, dato);
    return true;
}

