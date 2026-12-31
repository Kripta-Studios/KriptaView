/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar. El original no se toca nunca: se escribe entero al lado y lo sustituye de una vez, ya acabado y en el disco. Si algo
 * falla, el fichero sigue como estaba, los cambios siguen en la ventana y se ofrece guardar una copia en otro sitio. */
#include "aplicacion.h"

extern "C" int kv_w_rename(const char *de, const char *a); /* sustituye de una vez, con los permisos y las marcas que tuviera */
extern "C" void kv_w_como(const char *este, const char *a); /* le pone a `a` los de `este` */

static bool en_marcha;
static void (*seguir)();       /* lo que se iba a hacer cuando se preguntó por los cambios */
static volatile LONG con_prisa; /* se quiere cerrar, o ir a otro documento, y se está guardando */
static bool firma_vista;      /* se puede escribir en él sin preguntar: se ha aceptado, o ya lleva cambios */
static Txt temporal;           /* el documento que se ve, con todo aplicado, que aún no está en su sitio */

bool guardando() { return en_marcha; }
bool guardar_a_medias() { return !temporal.vacio(); }

constexpr int E_CAMBIADO = 100, E_DIBUJANDO = 101; /* detrás de los de kv_err */
struct G {
    Doc *viejo, *nuevo;
    Edicion *e;
    Txt ruta, real;            /* donde se guarda, y el fichero que es si eso es un enlace */
    bool copia, aparte;
    int error;
    int64_t tam;
    Huella antes;              /* la del que se abrió */
};

static void acabar(G *g);

static void fallo(int error) {
    static int aplazado;
    if (dialogo_abierto()) { /* se está escribiendo un comentario: no se le quita de delante */
        aplazado = error;
        dialogo_despues([] { fallo(aplazado); });
        return;
    }
    Dialogo &d = dialogo_nuevo(T_no_guardado, t(error == KV_E_CONTRASENA ? T_no_rellenable : error == KV_E_LETRA ? T_no_guardado_letra :
                                                error == KV_E_FICHERO ? T_no_guardado_sitio : error == KV_E_MEMORIA ? T_no_guardado_memoria :
                                                error == KV_E_CAMBIADO ? T_no_guardado_perdido :
                                                error == E_DIBUJANDO ? T_no_guardado_dibujo :
                                                error == E_CAMBIADO ? T_no_guardado_cambiado : T_no_guardado_campos),
                               T_guardar_copia, T_cancelar, [](int k) {
        if (k == 0) guardar_copia();
        else seguir = nullptr;
    });
    d.fijo = true;
    dialogo_abrir();
}

/* ¿Es el mismo fichero que se abrió, y sin cambios desde entonces? */
bool fichero_huella(const wchar_t *ruta, Huella *h) {
    Txt r = ruta_larga(ruta);
    HANDLE f = CreateFileW(r, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION i;
    bool bien = GetFileInformationByHandle(f, &i);
    CloseHandle(f);
    if (!bien) return false;
    h->disco = i.dwVolumeSerialNumber;
    h->fichero = uint64_t(i.nFileIndexHigh) << 32 | i.nFileIndexLow;
    h->tam = uint64_t(i.nFileSizeHigh) << 32 | i.nFileSizeLow;
    h->fecha = uint64_t(i.ftLastWriteTime.dwHighDateTime) << 32 | i.ftLastWriteTime.dwLowDateTime;
    return true;
}

/* Un enlace simbólico se queda como está: se sustituye el fichero al que lleva */
static Txt sin_enlace(const wchar_t *ruta) {
    Txt r = ruta_larga(ruta), s = ruta;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(r, &d);
    if (h == INVALID_HANDLE_VALUE) return s;
    FindClose(h);
    if (!(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || d.dwReserved0 != IO_REPARSE_TAG_SYMLINK) return s;
    h = CreateFileW(r, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return s;
    wchar_t *q = static_cast<wchar_t *>(pedir(32768 * sizeof(wchar_t)));
    const DWORD n = GetFinalPathNameByHandleW(h, q, 32768, 0);
    CloseHandle(h);
    if (n && n < 32768) s = q;
    free(q);
    return s;
}

/* Al lado del que se va a sustituir; un nombre no pasa de 255 */
static Txt al_lado(const wchar_t *ruta) {
    Txt n = nombre_de(ruta), c;
    c.poner(ruta, int(wcslen(ruta)) - n.largo());
    if (n.largo() > 230) n.s[IS_HIGH_SURROGATE(n[229]) ? 229 : 230] = 0;
    return forma(L"%ls%ls.%08lx.tmp", static_cast<const wchar_t *>(c), static_cast<const wchar_t *>(n), GetCurrentProcessId() ^ GetTickCount());
}

/* En un disco FAT o en red no se puede sustituir un fichero mientras se tiene abierto: hay que soltarlo antes, o apartarlo */
static bool sustituye_abiertos(const wchar_t *ruta) {
    if (_wgetenv(L"KRIPTAVIEW_SIN_POSIX")) return false; /* para probarlo sin uno de esos discos */
    wchar_t raiz[MAX_PATH + 1];
    DWORD marcas = 0;
    return GetVolumePathNameW(ruta, raiz, MAX_PATH) && GetVolumeInformationW(raiz, nullptr, 0, nullptr, nullptr, &marcas, nullptr, 0) &&
           marcas & 0x400 /* FILE_SUPPORTS_POSIX_UNLINK_RENAME */;
}

static void llevar_capas(kv_doc *de, kv_doc *a) {
    kv_capa *v = nullptr, *w = nullptr;
    int n = kv_doc_capas(de, &v), m = kv_doc_capas(a, &w);
    for (int i = 0; i < n; i++) if (v[i].id && !v[i].encendida) kv_doc_capa_poner(a, v[i].id, false);
    for (int i = 0; i < n; i++) if (v[i].id && v[i].encendida) kv_doc_capa_poner(a, v[i].id, true);
    kv_capas_liberar(v, n);
    kv_capas_liberar(w, m);
}

static kv_err escribir(G *g, const wchar_t *donde) {
    char *r = a8(donde);
    bool nada = !g->e || (!g->e->campos.n && !g->e->nuevas.n && !g->e->notas.n);
    kv_edicion q = {};
    if (!nada) {
        q.campos = g->e->campos.v;
        q.n_campos = g->e->campos.n;
        q.nuevas = g->e->nuevas.v;
        q.n_nuevas = g->e->nuevas.n;
        q.notas = g->e->notas.v;
        q.n_notas = g->e->notas.n;
        q.ids = g->e->ids;
    }
    kv_err e = nada ? kv_doc_copiar(g->viejo->d, r, -1) : kv_doc_guardar(g->viejo->d, &q, r, -1);
    free(r);
    return e;
}

/* Otro programa lo ha cambiado desde que se abrió: encima se perdería lo suyo */
static bool ajeno(const G *g) {
    Huella h;
    return !g->copia && fichero_huella(g->ruta, &h) && memcmp(&h, &g->antes, sizeof(h));
}

static bool poner(const wchar_t *de, const wchar_t *a) {
    char *x = a8(de), *y = a8(a);
    const bool bien = !kv_w_rename(x, y);
    free(x);
    free(y);
    return bien;
}

/* «informe.pdf» → «informe (copia de seguridad).pdf», o con un número si ya hay una; vacío si no hay manera */
static Txt copia_de(const wchar_t *ruta) {
    Txt n = nombre_de(ruta), c;
    c.poner(ruta, int(wcslen(ruta)) - n.largo());
    const wchar_t *punto = wcsrchr(n, L'.');
    Txt ext = punto && wcslen(punto) < 10 ? punto : L"";
    int k = menor(n.largo() - ext.largo(), 200); /* un nombre no pasa de 255 */
    if (k && IS_HIGH_SURROGATE(n[k - 1])) k--;
    n.s[k] = 0;
    for (int i = 1; i < 100; i++) {
        Txt otra = i > 1 ? forma(L" %d", i) : Txt(L"");
        Txt r = forma(en_ingles ? L"%ls%ls (backup copy%ls)%ls" : L"%ls%ls (copia de seguridad%ls)%ls", static_cast<const wchar_t *>(c),
                      static_cast<const wchar_t *>(n), static_cast<const wchar_t *>(otra), static_cast<const wchar_t *>(ext));
        if (GetFileAttributesW(ruta_larga(r)) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return r;
    }
    return Txt();
}

/* Un dibujo no se puede interrumpir, y mientras dure alguno el documento de antes no se cierra. Con el original abierto no se
 * puede sustituir, pero sí cambiarle el nombre, y quien lo lee sigue leyendo lo mismo. */
static bool apartar(G *g, const wchar_t *de) {
    const wchar_t *a = g->real;
    const Txt copia = copia_de(a);
    if (copia.vacio()) return false;
    char *x = a8(a), *y = a8(de);
    kv_w_como(x, y); /* luego ya no habrá de quién tomarlos */
    free(x);
    free(y);
    return apartado_sustituir(de, a, copia, poner, [](void *p) { return ajeno(static_cast<G *>(p)); }, g);
}

struct Relevo {                /* de los dos hilos y, al acabar, de la interfaz */
    HANDLE cerrado = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    int faltan = 2;            /* que se cierre el de antes y que el nuevo esté en su sitio */
    bool bien = false, cambiado = false, dibujando = false;
};

static void relevo_menos(Relevo *r) {
    if (--r->faltan) return;
    if (r->cerrado) CloseHandle(r->cerrado);
    if (r->bien) fondo([] { apartados_revisar(); }, [] {}, SAL_ESPERA);
    delete r;
}

/* En otro hilo. Lo normal es que el de antes se cierre enseguida; pasado un rato, se aparta. Si no se puede, se espera, y se dice, pero no
 * para siempre: hay dibujos que no acaban, y mientras se guarda la ventana no se cierra. */
static void sustituir(G *g, Relevo *r, const wchar_t *de) {
    const bool libre = WaitForSingleObject(r->cerrado, 5000) == WAIT_OBJECT_0;
    if (!libre) {
        r->cambiado = ajeno(g);
        r->bien = !r->cambiado && apartar(g, de);
        if (!r->bien && !r->cambiado) r->cambiado = ajeno(g);
        if (!r->bien && !r->cambiado) {
            en_interfaz([] { avisar(t(T_guardar_espera), true); });
            const double de_aqui = reloj();
            while (!r->dibujando && WaitForSingleObject(r->cerrado, 0) != WAIT_OBJECT_0) {
                Sleep(100);
                r->dibujando = reloj() - de_aqui > (con_prisa ? 5 : 30);
            }
        }
    }
    if (!r->bien && !r->cambiado && !r->dibujando) {
        r->cambiado = ajeno(g);
        r->bien = !r->cambiado && poner(de, g->real);
    }
    if (r->bien && g->nuevo) fichero_huella(g->ruta, &g->nuevo->huella);
}

/* En otro hilo */
static void hacer(G *g) {
    Huella h;
    g->antes = g->viejo->huella;
    bool mismo = fichero_huella(g->ruta, &h) && h.disco == g->antes.disco && h.fichero == g->antes.fichero;
    if (ajeno(g)) {
        g->error = E_CAMBIADO;
        return;
    }
    g->real = sin_enlace(g->ruta);
    DWORD at = GetFileAttributesW(ruta_larga(g->real));
    if (at != INVALID_FILE_ATTRIBUTES && at & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY)) {
        g->error = KV_E_FICHERO;
        return;
    }
    g->aparte = mismo && !sustituye_abiertos(g->real);
    Txt donde = g->aparte || !g->copia ? al_lado(g->real) : g->real;
    g->error = escribir(g, donde);
    if (g->error != KV_OK) return;
    if (!g->copia && !g->aparte) { /* escribirlo tarda: se mira otra vez justo antes de sustituirlo */
        g->error = ajeno(g) ? E_CAMBIADO : poner(donde, g->real) ? KV_OK : KV_E_FICHERO;
        if (g->error != KV_OK) {
            DeleteFileW(ruta_larga(donde));
            return;
        }
        donde = g->real;
    }
    kv_err e = KV_OK;
    g->nuevo = doc_abrir(donde, nullptr, g->viejo, &e);
    if (g->nuevo) llevar_capas(g->viejo->d, g->nuevo->d);
    else g->error = e == KV_OK ? KV_E_FORMATO : e;
    if (g->aparte && g->nuevo) temporal = donde;
    else if (g->aparte) DeleteFileW(ruta_larga(donde));
    fichero_tam(donde, &g->tam);
}

static void borrar_temporal() {
    if (temporal.vacio()) return;
    DeleteFileW(ruta_larga(temporal));
    temporal = L"";
}

/* El documento que se ve ya es el nuevo, con lo que hubiera pendiente dentro */
static void relevar(G *g) {
    if (g->e) edicion_hecha(g->e->ids);
    lector_relevar(g->nuevo);
}

static void en_su_sitio(G *g) {
    firma_vista = true;
    if (wcscmp(lec.ruta, g->ruta)) {
        lec.ruta = g->ruta;
        lec.nombre = nombre_de(lec.ruta);
        lec.ficha.ruta = lec.ruta;
        lec.ficha.nombre = lec.nombre;
        titulo_ventana(lec.nombre);
    }
    lec.tam = lec.ficha.tam = g->tam;
    lector_apuntar(false);
    lector_portada();
}

/* Guardado: ahora, lo que se iba a hacer; pero mientras tanto se ha podido cambiar algo más */
static void lo_siguiente() {
    void (*f)() = seguir;
    seguir = nullptr;
    if (f) con_cambios(T_descartar, f);
}

static void lanzar(const wchar_t *ruta, bool copia) {
    if (en_marcha || !lec.doc) return;
    campo_acabar();
    en_marcha = true;
    InterlockedExchange(&con_prisa, seguir != nullptr);
    G *g = new G();
    g->viejo = lec.doc;
    g->ruta = ruta;
    g->copia = copia;
    g->e = edicion_hacer();
    doc_tomar(g->viejo);
    repintar();
    fondo([g] {
        hacer(g);
        doc_dejar(g->viejo);
    }, [g] { acabar(g); }, SAL_ESPERA);
}

static void acabar(G *g) {
    en_marcha = false;
    if (lec.doc != g->viejo) { /* se ha ido mientras tanto: lo escrito, escrito está */
        doc_cerrar(g->nuevo);
        borrar_temporal();
    } else if (g->error != KV_OK) {
        edicion_no();
        fallo(g->error);
    } else if (g->aparte) {
        /* primero se suelta el de antes; el nuevo se ve desde el temporal mientras se pone en su sitio */
        relevar(g);
        en_marcha = true;
        Doc *v = lec.viejo;
        lec.viejo = nullptr;
        Relevo *r = new Relevo();
        doc_cerrar(v, [](void *p) { relevo_menos(static_cast<Relevo *>(p)); }, r, r->cerrado);
        Txt *de = new Txt(temporal);
        fondo([g, r, de] { sustituir(g, r, *de); }, [g, r, de] {
            en_marcha = false;
            if (r->bien) {
                temporal = L"";
                en_su_sitio(g);
                avisar(t(T_guardado));
            } else fallo(r->cambiado ? E_CAMBIADO : r->dibujando ? E_DIBUJANDO : KV_E_FICHERO);
            if (r->bien) lo_siguiente();
            delete de;
            relevo_menos(r);
            delete g->e;
            delete g;
            repintar();
        }, SAL_ESPERA);
        repintar();
        return;
    } else {
        bool habia = g->e && (g->e->campos.n || g->e->nuevas.n || g->e->notas.n);
        if (habia || guardar_a_medias()) {
            relevar(g);
            borrar_temporal();
            en_su_sitio(g);
        } else { /* una copia de lo mismo: se sigue en el que estaba */
            edicion_hecha(g->e->ids);
            doc_cerrar(g->nuevo);
        }
        avisar(t(T_guardado));
        lo_siguiente();
    }
    delete g->e;
    delete g;
    repintar();
}

void guardar() {
    if (!lec.doc || en_marcha) return;
    if (guardar_a_medias()) guardar_copia();
    else if (firma_vista || !lec.doc->firmas) lanzar(lec.ruta, false);
    else if (lec.doc->firmas < 0) { /* recién abierto, aún no se sabe */
        Doc *d = lec.doc;
        doc_tomar(d);
        int *r = new int;
        fondo([d, r] { *r = kv_doc_rasgos(d->d) & KV_DOC_FIRMADO ? 1 : 0; }, [d, r] {
            d->firmas = *r;
            delete r;
            const bool es = d == lec.doc;
            doc_dejar(d);
            if (es) guardar();
        });
    } else {
        Dialogo &d = dialogo_nuevo(T_firmado_titulo, t(T_firmado_texto), T_guardar_copia, T_guardar_igual, [](int k) {
            if (k == 0) guardar_copia();
            else if (k == 1) {
                firma_vista = true;
                lanzar(lec.ruta, false);
            } else seguir = nullptr;
        });
        d.b[2] = T_cancelar;
        dialogo_abrir();
    }
}

void guardar_copia() {
    if (!lec.doc || en_marcha) return;
    Txt r;
    /* «informe.pdf» → «informe (copia).pdf»: aceptar sin mirar no debe caer sobre el original */
    Txt n = lec.nombre;
    int k = n.largo();
    if (k > 4 && !_wcsicmp(static_cast<const wchar_t *>(n) + k - 4, L".pdf")) n.s[k - 4] = 0;
    n = forma(en_ingles ? L"%ls (copy).pdf" : L"%ls (copia).pdf", static_cast<const wchar_t *>(n));
    if (elegir_sitio(n, true, carpeta_de(lec.ruta), &r)) lanzar(r, true);
    else seguir = nullptr;
}

/* Si hay cambios, pregunta antes de seguir */
void con_cambios(Id seguir_sin, void (*f)()) {
    nota_a_medias();
    if (en_marcha) { /* se está guardando: después */
        InterlockedExchange(&con_prisa, 1);
        seguir = f;
        return;
    }
    if (!edicion_hay() && !guardar_a_medias()) {
        f();
        return;
    }
    seguir = f;
    Dialogo &d = dialogo_nuevo(T_guardar_titulo, forma(t(T_guardar_texto), static_cast<const wchar_t *>(lec.nombre)), T_guardar, seguir_sin, [](int k) {
        if (k == 0) guardar();
        else {
            void (*q)() = seguir;
            seguir = nullptr;
            if (k == 1 && q) q();
        }
    });
    d.b[2] = T_cancelar;
    dialogo_abrir();
}

void guardar_olvidar() {
    seguir = nullptr;
    dialogo_despues(nullptr);
    firma_vista = false;
    borrar_temporal();
}
