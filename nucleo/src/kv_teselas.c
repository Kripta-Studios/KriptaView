/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los anticipos y las miniaturas se dibujan de uno en uno. Si una miniatura
 * tarda, un tercer hilo va haciendo las demás, y si tarda otra, espera. Si lo
 * que tarda además es una página, hace lo que se ve de las otras. Si hay dos páginas
 * a la vista van a la vez, o con pocos núcleos, cuando una tarda. Si lo que
 * tarda es la única que se ve, el segundo hilo hace mientras una vista rápida;
 * y en los documentos pesados se guardan vistas pequeñas de las vecinas, para
 * que al llegar a ellas haya algo que enseñar desde el principio. La interfaz
 * publica el encuadre más reciente y toma prestadas texturas terminadas. No se
 * dibuja, se libera memoria de la plataforma ni se llama a código ajeno bajo
 * el cerrojo. */
#include "kv_color.h"
#include "kv_espera.h"
#include "kv_hilo.h"
#include "kv_memoria.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { MAX_PEDIDOS = 192, MAX_MINIS = 32, MAX_CACHE = 384, SOLAPE = 2 };
enum { MAX_LENTAS = 16, MAX_PREVIAS = 24, MAX_FALTAN = 64, MAX_MEDIDAS = 16, ULTIMAS = 5, PACIENCIA = 250, DESCUIDO = 2000, LADO_BORRADOR = 512, LADO_RAPIDO = 288 };
enum { BORRADOR, VISIBLE, ADELANTO, MINIATURA, PREVIA };

/* Cuánto se espera a la imagen buena antes de pedir la rápida, y desde cuánto tarda en dibujarse lo que cabe en la
 * pantalla se preparan vistas de las vecinas. Por debajo, un documento ligero no hace trabajo de más ni pasa por borroso. */
#ifndef KV_ESPERA_BORRADOR
#define KV_ESPERA_BORRADOR 40.0
#endif
#ifndef KV_PAGINA_PESADA
#define KV_PAGINA_PESADA 25.0
#endif
/* Desde cuándo una miniatura no hace esperar a las demás, ni ella y una página a lo que se mira (ms). */
#ifndef KV_MINIATURA_LENTA
#define KV_MINIATURA_LENTA 1000.0
#endif
/* Hasta cuánto pudo tardar una para volver a hacerla mientras otra sigue atascada: es lo que esperaría una rápida que llegue justo después. */
#ifndef KV_LENTA_APARTE
#define KV_LENTA_APARTE 5000.0
#endif

typedef struct pedido {
    kv_pintar p;            /* incluye el solape, recortado a los límites de la página */
    int x, y, w, h;          /* región útil, sin solape */
    int clase, hoja;
    double distancia;
    unsigned version;        /* la del documento (capas) al pedirlo */
    double desde;            /* ms: no empezar antes; 0, ya */
} pedido;

typedef struct ausente { int pagina; double t; } ausente;

typedef struct entrada {
    pedido clave;
    void *textura;
    size_t bytes;
    bool prestada, necesaria;
    int falta;                  /* KV_INCOMPLETA o KV_SIMPLE: no es definitiva */
    bool vista, caduca;         /* si no es definitiva: ya se ha enseñado; hay que pedirla otra vez, y hasta que llegue sirve de fondo */
    struct entrada *sig;
} entrada;

typedef struct trabajador {
    kv_teselas *t;
    pthread_t hilo;
    int pagina;                 /* -1 cuando no está dibujando */
    pedido haciendo;
    struct timespec limite;     /* desde cuándo puede ayudar el compañero */
    double empezo;              /* ms */
} trabajador;

struct kv_teselas {
    kv_doc *doc;
    kv_plataforma plataforma;
    int paginas, hilos;
    long espera;                /* ms sin que ayude el segundo hilo */
    pthread_mutex_t mu;
    pthread_cond_t trabajo;
    trabajador equipo[2];
    pthread_cond_t otras;       /* para `aparte`, que no debe quedarse con un aviso de los demás */
    trabajador aparte;          /* solo si puede hacer falta: hay una miniatura en marcha, y algo más que hacer */
    bool parar, hay_apoyo, hay_aparte, sin_aparte;
    struct { int pagina; double ms; } lentas[MAX_LENTAS]; /* miniaturas que tardaron, y cuánto la última vez */
    int n_lentas;
    bool rapido, aplazar, veloz;
    bool por_devolver;          /* se ha dibujado algo desde la última vez que se devolvió memoria */
    struct timespec ocio;       /* cuándo hacerlo si no llega más trabajo */
    int primera;
    unsigned version;           /* la del último fotograma */
    double origen_y, reanudar;  /* ms */
    double movido;              /* ms: cuándo se movió el encuadre yendo rápido */
    double sin_afinar;          /* ms: desde cuándo no se afina nada por ir rápido; 0, no se va rápido */
    bool de_paso;               /* se afina sin dejar de ir rápido */
    double pantalla;            /* píxeles */
    int visibles;
    pedido cola[MAX_PEDIDOS], minis[MAX_MINIS], previas[MAX_PREVIAS];
    int n, n_mini, n_previas;
    bool en_marcha;             /* se está desplazando */
    int avisadas[MAX_FALTAN];   /* páginas a la vista de las que ya se ha dicho que les falta contenido */
    int n_avisadas;
    bool avisar;
    ausente faltan[MAX_FALTAN]; /* páginas a la vista sin nada que enseñar, y desde cuándo */
    int n_faltan;
    struct { int pagina; double ms; } medidas[MAX_MEDIDAS];  /* lo que tardó el último trozo de cada página */
    /* Lo que tarda este documento en llenar la pantalla: la mediana de lo último, que un tirón del sistema no la mueve.
     * La primera medida carga también con las letras y lo que comparten las páginas: sola, no cuenta si no es enorme. */
    double por_pagina[ULTIMAS], por_pixel[ULTIMAS]; /* ms */
    int n_costes;
    double coste, ritmo;
    /* La cabeza es la más reciente. Al expulsar una textura prestada se sigue
     * conservando hasta el próximo fotograma. Solo entonces pasa a «libres». */
    entrada *cache, *retiradas, *libres;
    int entradas;
    size_t bytes, tope;
};

static int minimo(int a, int b) { return a < b ? a : b; }
static int maximo(int a, int b) { return a > b ? a : b; }
static size_t minimo_z(size_t a, size_t b) { return a < b ? a : b; }

static double ahora_ms(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

static bool pequena(int clase) { return clase == BORRADOR || clase == PREVIA; }

static bool iguales(const pedido *a, const pedido *b) {
    const kv_pintar *p = &a->p, *q = &b->p;
    if (a->clase == PREVIA || b->clase == PREVIA) /* su tamaño no se sabe hasta dibujarla */
        return a->clase == b->clase && p->pagina == q->pagina && a->version == b->version &&
               p->giro == q->giro && p->tema == q->tema;
    if (p->pagina != q->pagina || p->ancho != q->ancho || a->version != b->version) return false;
    if (a->clase == MINIATURA || b->clase == MINIATURA)
        return a->clase == b->clase && p->tema == q->tema;
    return p->alto == q->alto && p->giro == q->giro && p->tema == q->tema &&
           p->x == q->x && p->y == q->y && p->w == q->w && p->h == q->h &&
           a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h;
}

static void apilar(entrada **lista, entrada *e) {
    e->sig = *lista;
    *lista = e;
}

static void soltar(kv_teselas *t, entrada *lista) {
    while (lista) {
        entrada *e = lista;
        lista = e->sig;
        t->plataforma.soltar(t->plataforma.ctx, e->textura);
        free(e);
    }
}

/* Mover al principio solo en un acierto. Los anticipos nunca desplazan algo
 * que la interfaz está usando. El límite cuenta el paso real de la plataforma. */
static entrada *buscar(kv_teselas *t, const pedido *p) {
    for (entrada **it = &t->cache; *it; it = &(*it)->sig) {
        entrada *e = *it;
        if (e->caduca || !iguales(&e->clave, p)) continue;
        *it = e->sig;
        apilar(&t->cache, e);
        return e;
    }
    return NULL;
}

static void quitar(kv_teselas *t, entrada **it) {
    entrada *e = *it;
    *it = e->sig;
    t->bytes -= e->bytes;
    t->entradas--;
    apilar(e->prestada ? &t->retiradas : &t->libres, e);
}

/* Lo que salió con poca memoria se repite una vez por visita: cuando deja de verse. Repetirlo a la vista sería no parar.
 * De una miniatura no se sabe si se ve: se repite cuando a su página ya no le falta nada. */
static void caducar(kv_teselas *t) {
    for (entrada *e = t->cache; e; e = e->sig)
        if (e->falta && e->vista && !e->necesaria) e->caduca = true;
}

/* Ya está `hecha`: sobra la que caducó, y su miniatura puede salir mejor. */
static void relevar(kv_teselas *t, const entrada *hecha) {
    for (entrada **it = &t->cache; *it;) {
        entrada *e = *it;
        if (e->caduca && iguales(&e->clave, &hecha->clave)) { quitar(t, it); continue; }
        if (!hecha->falta && e->falta && e->clave.clase == MINIATURA && e->clave.p.pagina == hecha->clave.p.pagina &&
            hecha->clave.clase != MINIATURA) e->caduca = true;
        it = &e->sig;
    }
}

static bool hacer_hueco(kv_teselas *t, size_t bytes, bool visible) {
    if (bytes > t->tope) return false;
    while (t->bytes > t->tope - bytes || (bytes && t->entradas >= MAX_CACHE)) {
        entrada **victima = NULL;
        for (entrada **it = &t->cache; *it; it = &(*it)->sig)
            if (!(*it)->necesaria && !(*it)->prestada) victima = it;
        if (!victima && visible) {
            for (entrada **it = &t->cache; *it; it = &(*it)->sig)
                if (!(*it)->necesaria) victima = it;
        }
        if (!victima && visible) {
            for (entrada **it = &t->cache; *it; it = &(*it)->sig) victima = it;
        }
        if (!victima) return false;
        quitar(t, victima);
    }
    return true;
}

static void devolver_prestamos(kv_teselas *t) {
    for (entrada *e = t->cache; e; e = e->sig) e->prestada = e->necesaria = false;
    while (t->retiradas) {
        entrada *e = t->retiradas;
        t->retiradas = e->sig;
        apilar(&t->libres, e);
    }
}

static int indice(const pedido *v, int n, const pedido *p) {
    for (int i = 0; i < n; i++) if (iguales(&v[i], p)) return i;
    return -1;
}

static bool antes(const pedido *a, const pedido *b) {
    return a->clase < b->clase || (a->clase == b->clase && a->distancia < b->distancia);
}

static double medida(const kv_teselas *t, int pagina) {
    int i = pagina % MAX_MEDIDAS;
    return t->medidas[i].pagina == pagina ? t->medidas[i].ms : -1;
}

/* ¿Puede ayudar con `p` este hilo mientras `otro` dibuja? Una operación del motor puede tardar segundos: solo se le
 * deja otra zona de la misma página si ya se ha visto que va deprisa. La vista rápida, en cambio, es para eso. */
static bool puede(const kv_teselas *t, const trabajador *otro, const pedido *p) {
    if (otro->pagina < 0) return true;
    if (p->hoja >= t->visibles || p->clase > VISIBLE) return false;
    if (p->p.pagina != otro->pagina) return true;
    if (pequena(p->clase)) return !pequena(otro->haciendo.clase);
    if (pequena(otro->haciendo.clase)) return true;
    double ms = medida(t, p->p.pagina);
    return t->hilos >= 4 && ms >= 0 && ms < KV_ESPERA_BORRADOR;
}

/* Desde cuándo se puede empezar `p`. La vista rápida que espera a ver si tarda la buena no se adelanta a las demás páginas
 * de un documento ligero solo porque aún no les haya tocado. */
static double turno(const kv_teselas *t, const trabajador *otro, const pedido *p) {
    /* de paso se afina de una en una, pero al parar no tiene por qué llegar otro fotograma que lo diga */
    if (t->de_paso && otro->pagina >= 0 && !pequena(p->clase) && !pequena(otro->haciendo.clase)) return fmax(t->reanudar, t->movido + 100);
    if (t->aplazar && !pequena(p->clase)) return t->reanudar;
    if (p->clase == BORRADOR && p->desde > 0 && t->n_costes > 1 && t->coste < KV_PAGINA_PESADA && otro->pagina != p->p.pagina)
        return p->desde + 2 * KV_ESPERA_BORRADOR;
    return p->desde;
}

static bool haciendose(const trabajador *q, const pedido *p) { return q->pagina >= 0 && iguales(&q->haciendo, p); }

static double tardo(const kv_teselas *t, int pagina) {
    for (int k = 0; k < t->n_lentas && k < MAX_LENTAS; k++)
        if (t->lentas[k].pagina == pagina) return t->lentas[k].ms;
    return 0;
}

static void apuntar_mini(kv_teselas *t, int pagina, double ms) {
    int k = 0;
    while (k < t->n_lentas && k < MAX_LENTAS && t->lentas[k].pagina != pagina) k++;
    const bool estaba = k < t->n_lentas && k < MAX_LENTAS;
    if (!estaba && ms <= KV_MINIATURA_LENTA) return;
    if (!estaba) k = t->n_lentas++ % MAX_LENTAS;
    t->lentas[k].pagina = pagina;
    t->lentas[k].ms = ms > KV_MINIATURA_LENTA ? ms : 0;
}

/* La última miniatura pedida que no esté haciendo nadie. Las que ya se sabe que tardan van al final, y solo si no pasan de `hasta` ms. */
static pedido *otra_mini(kv_teselas *t, double hasta) {
    pedido *lenta = NULL;
    for (int i = t->n_mini - 1; i >= 0; i--) {
        pedido *p = t->minis + i;
        if (haciendose(t->equipo, p) || haciendose(t->equipo + 1, p) || haciendose(&t->aparte, p)) continue;
        const double ms = tardo(t, p->p.pagina);
        if (!(ms > 0)) return p;
        if (!lenta && ms <= hasta) lenta = p;
    }
    return lenta;
}

/* Lo primero de la cola que se puede hacer mientras `otro` dibuja. Lo aplazado no estorba a las vistas pequeñas; `luego`: cuándo le toca.
 * `aparte`: nada de la página que ya tarda, ni su vista rápida, que podría tardar igual y quitar el sitio a las otras; ni de `evita`. */
static pedido *de_la_cola(kv_teselas *t, const trabajador *otro, double *luego, bool aparte, int evita) {
    pedido *mejor = NULL;
    double ahora = t->n || t->aplazar ? ahora_ms() : 0;
    *luego = 0;
    if (t->aplazar && ahora >= t->reanudar) t->aplazar = false;
    for (int i = 0; i < t->n; i++) {
        pedido *p = t->cola + i;
        if (!puede(t, otro, p) || haciendose(otro, p) || haciendose(&t->aparte, p) ||
            (aparte && (p->p.pagina == otro->pagina || p->p.pagina == evita))) continue;
        double desde = turno(t, otro, p);
        if (desde > ahora) {
            if (*luego == 0 || desde < *luego) *luego = desde;
            continue;
        }
        if (!mejor || antes(p, mejor)) mejor = p;
    }
    return mejor;
}

/* No se quita el trabajo en curso de la cola hasta publicarlo. Si durante
 * el dibujo llega otro encuadre, se coteja su clave con la nueva cola. */
static pedido *siguiente(kv_teselas *t, const trabajador *otro, double *luego) {
    pedido *mejor = de_la_cola(t, otro, luego, false, -1);
    if (mejor) return mejor;
    if (t->n_mini && t->aplazar) *luego = t->reanudar;
    else if (otro->pagina < 0 && (mejor = otra_mini(t, INFINITY))) return mejor;
    /* En marcha, la página que va a entrar corre tanta prisa como la que se está afinando. Dos a la vez, solo si se va
     * rápido: si se salta a otra, un hilo tiene que estar libre. Con una miniatura, que puede no acabar, nunca. */
    if (t->coste < KV_PAGINA_PESADA || (otro->pagina >= 0 && otro->haciendo.clase == MINIATURA)) return NULL;
    if (otro->pagina < 0 || (t->en_marcha && t->hilos >= 4 && (t->rapido || otro->haciendo.clase == VISIBLE)))
        for (int i = 0; i < t->n_previas; i++)
            if (t->previas[i].p.pagina >= 0 && t->previas[i].p.pagina != otro->pagina) return t->previas + i;
    return NULL;
}

static bool misma_hoja(const pedido *a, const pedido *b) {
    return a->p.pagina == b->p.pagina && a->p.giro == b->p.giro && a->p.tema == b->p.tema && a->version == b->version;
}

/* Con la página ya nítida, o con otra vista rápida suya, la rápida que quede en la cola no hace falta. */
static void sin_borrador(kv_teselas *t, const pedido *hecho) {
    if (!pequena(hecho->clase))
        for (int i = 0; i < t->n; i++)
            if (misma_hoja(&t->cola[i], hecho) && t->cola[i].clase == VISIBLE) return;
    for (int i = 0; i < t->n; i++)
        if (misma_hoja(&t->cola[i], hecho) && t->cola[i].clase == BORRADOR) t->cola[i--] = t->cola[--t->n];
    if (hecho->p.w == hecho->p.ancho && hecho->p.h == hecho->p.alto)
        for (int i = 0; i < t->n_previas; i++)
            if (misma_hoja(&t->previas[i], hecho)) t->previas[i].p.pagina = -1;
}

static double mediana(const double *v, int n) {
    double o[ULTIMAS] = {0};
    for (int i = 0; i < n; i++) {
        int j = i;
        for (; j && o[j-1] > v[i]; j--) o[j] = o[j-1];
        o[j] = v[i];
    }
    return o[(n-1) / 2];
}

static void anotar(kv_teselas *t, const pedido *p, double ms) {
    if (p->clase != VISIBLE && p->clase != ADELANTO) return;
    int i = p->p.pagina % MAX_MEDIDAS;
    t->medidas[i].pagina = p->p.pagina;
    t->medidas[i].ms = ms;
    double pixeles = (double)p->p.w * p->p.h, caben = fmin((double)p->p.ancho * p->p.alto, t->pantalla);
    i = t->n_costes++ % ULTIMAS;
    t->por_pagina[i] = ms * fmax(1, caben / pixeles);
    t->por_pixel[i] = ms / pixeles;
    int n = minimo(t->n_costes, ULTIMAS);
    if (n < 2 && t->por_pagina[0] < 4 * KV_PAGINA_PESADA) return;
    t->coste = mediana(t->por_pagina, n);
    t->ritmo = mediana(t->por_pixel, n);
}

static bool terminar(kv_teselas *t, pedido *p) {
    if (p->clase == PREVIA) {
        int i = indice(t->previas, t->n_previas, p);
        if (i >= 0) {
            t->n_previas--;
            memmove(t->previas + i, t->previas + i + 1, (size_t)(t->n_previas - i) * sizeof(*p));
        }
        return p->version == t->version; /* aunque ya no se pida: quizá sea la que se ve ahora */
    }
    if (p->clase == MINIATURA) {
        int i = indice(t->minis, t->n_mini, p);
        if (i < 0) return false;
        t->n_mini--;
        memmove(t->minis + i, t->minis + i + 1, (size_t)(t->n_mini - i) * sizeof(*p));
    } else {
        int i = indice(t->cola, t->n, p);
        if (i < 0 && p->clase == BORRADOR) {
            p->hoja = t->visibles; /* ya no se sabe si se ve */
            return p->version == t->version;
        }
        if (i < 0) return false;
        p->clase = t->cola[i].clase;
        p->hoja = t->cola[i].hoja;
        t->cola[i] = t->cola[--t->n];
    }
    return true;
}

/* Un error del motor no debe volver a encolarse en cada fotograma. La memoria
 * de la plataforma puede estar sin inicializar si falló la reserva al girar. */
static void papel(const kv_pintar *p, uint8_t *px, size_t paso) {
    uint32_t c = kv_tema_color(p->tema, 0xFFFFFF);
    uint8_t rojo = (uint8_t)(c >> 16), azul = (uint8_t)c;
    const uint8_t color[4] = {p->pixel == KV_RGBA ? rojo : azul, (uint8_t)(c >> 8), p->pixel == KV_RGBA ? azul : rojo, 255};
    for (int y = 0; y < p->h; y++, px += paso)
        for (int x = 0; x < p->w; x++) memcpy(px + 4 * x, color, 4);
}

static entrada *dibujar(kv_teselas *t, pedido *solicitud, size_t tope, bool en_paralelo) {
    kv_pintar *p = &solicitud->p;
    if (solicitud->clase == MINIATURA) {
        float ancho, alto;
        kv_doc_tam(t->doc, p->pagina, &ancho, &alto);
        if (!(ancho > 0) || !(alto > 0)) return NULL;
        double h = (double)p->ancho * alto / ancho;
        if (!isfinite(h) || h > 16384) return NULL;
        solicitud->h = p->h = p->alto = maximo(1, (int)(h + 0.5));
    } else if (solicitud->clase == PREVIA) {
        float ancho, alto;
        kv_doc_tam(t->doc, p->pagina, &ancho, &alto);
        if (!(ancho > 0) || !(alto > 0)) return NULL;
        bool tumbada = p->giro % 180 != 0;
        double a = tumbada ? alto : ancho, b = tumbada ? ancho : alto, r = p->ancho / fmax(a, b);
        solicitud->w = p->w = p->ancho = maximo(1, (int)(a * r + .5));
        solicitud->h = p->h = p->alto = maximo(1, (int)(b * r + .5));
    }
    if ((size_t)p->w > tope / 4 / (size_t)p->h) return NULL;
    p->pixel = t->plataforma.pixel;
    p->sin_valores = t->plataforma.sin_valores; /* la miniatura también: fondo() la enseña mientras llega la página */
    p->hilos = en_paralelo ? minimo(t->hilos, 4) : t->hilos;
    if (solicitud->clase == MINIATURA) {
        p->hilos = minimo(t->hilos, 2);
        if (p->prisa == KV_A_LA_VISTA) p->prisa = KV_MINIATURA;
    }
    if (solicitud->clase == BORRADOR) p->hilos = minimo(t->hilos, 4);
    if (solicitud->clase == PREVIA) p->hilos = minimo(t->hilos, en_paralelo ? 2 : 4);
    entrada *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    uint8_t *px = NULL;
    size_t paso = 0;
    void *ctx = t->plataforma.ctx;
    e->textura = t->plataforma.tomar(ctx, p->w, p->h, &px, &paso);
    if (!e->textura) { free(e); return NULL; }
    bool bien = px && paso >= (size_t)p->w * 4 && paso <= tope / (size_t)p->h;
    if (bien) e->falta = kv_doc_pintar(t->doc, p, px, paso);
    if (e->falta < 0) {
        papel(p, px, paso);
        e->falta = 0;
    }
    /* También se cierra la escritura de una superficie que no se publicará. */
    if (t->plataforma.lista) t->plataforma.lista(ctx, e->textura);
    /* Hay que retirar primero la solicitud de la cola. La plataforma puede
     * reintentar en cuanto reciba soltar, incluso si el paso era inválido. */
    e->bytes = bien ? paso * (size_t)p->h : 0;
    e->clave = *solicitud;
    if (e->clave.clase == PREVIA) e->clave.clase = BORRADOR; /* ya se sabe su tamaño */
    return e;
}

static struct timespec instante(double ms) {
    struct timespec t = { .tv_sec = (time_t)(ms / 1e3) };
    t.tv_nsec = (long)((ms - (double)t.tv_sec * 1e3) * 1e6);
    return t;
}

static bool plazo(struct timespec *fin, long ms) {
    if (clock_gettime(CLOCK_MONOTONIC, fin)) return false;
    fin->tv_nsec += ms * 1000000L;
    if (fin->tv_nsec >= 1000000000L) {
        fin->tv_nsec -= 1000000000L;
        fin->tv_sec++;
    }
    return true;
}

/* La última rueda o el último toque no siempre traen velocidad cero. La
 * espera solo rige hasta que se mueve el encuadre, transcurren 50 ms o se
 * pide la imagen definitiva expresamente. Un repintado no la prolonga.
 * Rápido es a cuatro pantallas por segundo o, en un documento pesado, cuando
 * no da tiempo a afinar lo que va entrando: insistir quitaría el sitio a las
 * vistas pequeñas de lo que llega, y se vería el papel en blanco. Aun así, de
 * cuando en cuando se afina una página: a menudo si va a dar tiempo a verla;
 * si no, solo para volver a medir, por si ya no cuesta tanto. */
static void movimiento(kv_teselas *t, const kv_fotograma *f, int n) {
    double pantallas = isfinite(f->velocidad) ? fabs(f->velocidad) / f->ventana_h : 0;
    t->pantalla = (double)f->ventana_w * f->ventana_h;
    double umbral = t->coste < KV_PAGINA_PESADA ? 4.0 : fmin(4.0, 1200.0 / (t->ritmo * t->pantalla));
    bool rapido = !f->en_gesto && n && f->n_visibles && pantallas >= umbral;
    t->veloz = pantallas >= 4.0;
    if (!rapido) {
        t->aplazar = t->de_paso = false;
        t->sin_afinar = 0;
    } else if (!t->rapido || t->primera != f->hojas[0].pagina || t->origen_y != f->hojas[0].y) {
        t->primera = f->hojas[0].pagina;
        t->origen_y = f->hojas[0].y;
        t->aplazar = true;
        double ahora = t->movido = ahora_ms();
        if (t->sin_afinar == 0) t->sin_afinar = ahora;
        double toca = t->sin_afinar + (pantallas < 2 * umbral ? PACIENCIA : DESCUIDO);
        t->de_paso = !t->veloz && toca < ahora + 50;
        t->reanudar = t->de_paso ? toca : ahora + 50;
    }
    t->rapido = rapido;
    t->en_marcha = isfinite(f->velocidad) && f->velocidad != 0;
    t->visibles = f->n_visibles;
}

/* Con el cerrojo, que se suelta mientras se dibuja, y `yo` ya apuntado. */
static void hacer(kv_teselas *t, trabajador *yo, pedido p, bool en_paralelo) {
    size_t tope = t->tope;
    double empieza = yo->empezo = ahora_ms();
    pthread_mutex_unlock(&t->mu);
    entrada *e = dibujar(t, &p, tope, en_paralelo);
    double tarda = ahora_ms() - empieza;
    pthread_mutex_lock(&t->mu);
    yo->pagina = -1;
    t->por_devolver = plazo(&t->ocio, 1000);
    bool avisar = false;
    bool vigente = terminar(t, &p);
    bool visible = p.clase <= VISIBLE && p.hoja < t->visibles;
    anotar(t, &p, tarda);
    if (p.clase == MINIATURA) apuntar_mini(t, p.p.pagina, tarda);
    if (p.clase == VISIBLE && t->sin_afinar > 0) t->sin_afinar = ahora_ms();
    if (vigente && e && e->bytes && !t->parar && hacer_hueco(t, e->bytes, visible)) {
        e->necesaria = visible;
        relevar(t, e);
        apilar(&t->cache, e);
        t->bytes += e->bytes;
        t->entradas++;
        if (p.clase != MINIATURA) sin_borrador(t, &p);
        avisar = visible || p.clase == MINIATURA;
        if (pequena(p.clase))
            for (int i = 0; i < t->n_faltan && !avisar; i++) avisar = t->faltan[i].pagina == p.p.pagina;
    } else if (e) apilar(&t->libres, e);
    /* el de aparte avisa siempre: quien devuelve la memoria es otro */
    if (t->n || t->n_mini || t->n_previas || t->libres || yo == &t->aparte) pthread_cond_signal(&t->trabajo);
    if (avisar && t->plataforma.repintar) {
        pthread_mutex_unlock(&t->mu);
        t->plataforma.repintar(t->plataforma.ctx);
        pthread_mutex_lock(&t->mu);
    }
}

/* Mientras una miniatura tarda, las demás. De las que ya se sabe que tardan, solo las que acaban pronto, y después de las rápidas.
 * Y si además tarda lo que hace el otro, primero lo que se ve de las demás páginas: no queda nadie para ellas. */
static void *apartado(void *ctx) {
    trabajador *yo = ctx;
    kv_teselas *t = yo->t;
    pthread_mutex_lock(&t->mu);
    while (!t->parar) {
        pedido *mini = NULL, *vista = NULL;
        double toca_mini = INFINITY, toca_vista = INFINITY;
        for (int i = 0; i < 2; i++) {
            const trabajador *lento = t->equipo + i, *otro = t->equipo + !i;
            if (lento->pagina < 0 || lento->haciendo.clase != MINIATURA) continue;
            const double toca = lento->empezo + KV_MINIATURA_LENTA;
            double luego = 0;
            /* la de la miniatura que tarda, para el final: seguramente tarde igual */
            if (otro->pagina >= 0) vista = de_la_cola(t, otro, &luego, true, lento->pagina);
            if (otro->pagina >= 0 && !vista && !(luego > 0)) vista = de_la_cola(t, otro, &luego, true, -1);
            if (vista || luego > 0) toca_vista = fmax(fmax(toca, otro->empezo + KV_MINIATURA_LENTA), vista ? 0 : luego);
            mini = otra_mini(t, KV_LENTA_APARTE);
            if (mini) toca_mini = t->aplazar ? fmax(toca, t->reanudar) : toca;
        }
        const double toca = fmin(toca_vista, toca_mini);
        if (!isfinite(toca)) {
            pthread_cond_wait(&t->otras, &t->mu);
            continue;
        }
        if (kv_cond_esperar(&t->mu, &t->otras, instante(toca))) continue;
        const bool se_mira = toca_vista <= fmax(toca, ahora_ms());
        if (se_mira && !vista) continue; /* le acaba de tocar */
        pedido p = se_mira ? *vista : *mini;
        p.p.prisa = se_mira ? KV_VISTA_APARTE : KV_MINIATURA_APARTE;
        yo->haciendo = p;
        yo->pagina = p.p.pagina;
        hacer(t, yo, p, true);
    }
    pthread_mutex_unlock(&t->mu);
    return NULL;
}

static void llamar_al_aparte(kv_teselas *t) {
    if (t->hay_aparte) {
        pthread_cond_signal(&t->otras);
    } else if (!t->sin_aparte) {
        t->hay_aparte = kv_hilo(&t->aparte.hilo, apartado, &t->aparte);
        t->sin_aparte = !t->hay_aparte;
    }
}

static void *trabajar(void *ctx) {
    trabajador *yo = ctx;
    kv_teselas *t = yo->t;
    trabajador *otro = t->equipo + (yo == t->equipo);
    pthread_mutex_lock(&t->mu);
    for (;;) {
        if (t->parar) break;
        if (t->libres) {
            entrada *lista = t->libres;
            t->libres = NULL;
            pthread_mutex_unlock(&t->mu);
            soltar(t, lista);
            pthread_mutex_lock(&t->mu);
            continue;
        }
        double luego;
        pedido *candidato = siguiente(t, otro, &luego);
        if (!candidato && luego > 0) {
            kv_cond_esperar(&t->mu, &t->trabajo, instante(luego));
            continue;
        }
        if (!candidato && !t->hay_aparte && !t->sin_aparte && otro->pagina >= 0 && otro->haciendo.clase == MINIATURA && otra_mini(t, KV_LENTA_APARTE)) {
            if (kv_cond_esperar(&t->mu, &t->trabajo, instante(otro->empezo + KV_MINIATURA_LENTA))) continue;
            llamar_al_aparte(t);
            continue;
        }
        if (!candidato && t->por_devolver && otro->pagina < 0) {
            if (kv_cond_esperar(&t->mu, &t->trabajo, t->ocio)) continue;
            t->por_devolver = false;
            const bool hay_aparte = t->hay_aparte;
            pthread_mutex_unlock(&t->mu);
            if (hay_aparte) kv_doc_recoger(t->doc);
            kv_devolver_memoria();
            pthread_mutex_lock(&t->mu);
            continue;
        }
        if (!candidato) {
            pthread_cond_wait(&t->trabajo, &t->mu);
            continue;
        }
        /* Al despertar se vuelven a comprobar tanto la cola como el plazo. */
        bool en_paralelo = otro->pagina >= 0;
        if (en_paralelo && kv_cond_esperar(&t->mu, &t->trabajo, otro->limite)) continue;
        pedido p = *candidato;
        yo->haciendo = p;
        yo->pagina = p.p.pagina;
        if (!plazo(&yo->limite, t->espera)) yo->limite = (struct timespec){0};
        if (en_paralelo && otro->haciendo.clase == MINIATURA) llamar_al_aparte(t); /* si tardan los dos, nadie más podría crearlo */
        /* Con una miniatura, el otro se despierta para ver si tarda; o ya hay quien lo mire. */
        const bool vigilar = p.clase == MINIATURA && otra_mini(t, KV_LENTA_APARTE);
        if (vigilar && t->hay_aparte) pthread_cond_signal(&t->otras);
        if (!en_paralelo && ((vigilar && !t->hay_aparte) || siguiente(t, yo, &luego) || luego > 0)) pthread_cond_signal(&t->trabajo);
        hacer(t, yo, p, en_paralelo);
    }
    pthread_mutex_unlock(&t->mu);
    return NULL;
}

kv_teselas *kv_teselas_nuevas(kv_doc *d, const kv_plataforma *p, size_t tope_bytes) {
    if (!d || !p || !p->tomar || !p->soltar) return NULL;
    kv_teselas *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->doc = d;
    t->paginas = kv_doc_paginas(d);
    t->plataforma = *p;
    t->tope = tope_bytes;
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    /* Dos aunque haya un núcleo: con uno solo, el motor tarda minutos en páginas que con dos hace en un segundo. */
    t->hilos = n < 2 ? 2 : n > 8 ? 8 : (int)n;
    /* El motor reparte mal una página entre muchos hilos: con núcleos de sobra, dos páginas a la vez acaban antes. */
    t->espera = t->hilos < 4 ? 100 : 0;
    if (pthread_mutex_init(&t->mu, NULL)) goto error;
    if (!kv_cond_iniciar(&t->trabajo)) goto error_mu;
    if (!kv_cond_iniciar(&t->otras)) goto error_trabajo;
    t->aparte.t = t;
    t->aparte.pagina = -1;
    for (int i = 0; i < MAX_MEDIDAS; i++) t->medidas[i].pagina = -1;
    for (int i = 0; i < 2; i++) {
        t->equipo[i].t = t;
        t->equipo[i].pagina = -1;
    }
    if (!kv_hilo(&t->equipo[0].hilo, trabajar, t->equipo)) goto error_cond;
    t->hay_apoyo = kv_hilo(&t->equipo[1].hilo, trabajar, t->equipo + 1);
    return t;
error_cond:
    pthread_cond_destroy(&t->otras);
error_trabajo:
    pthread_cond_destroy(&t->trabajo);
error_mu:
    pthread_mutex_destroy(&t->mu);
error:
    free(t);
    return NULL;
}

void kv_teselas_liberar(kv_teselas *t) {
    if (!t) return;
    pthread_mutex_lock(&t->mu);
    t->parar = true;
    pthread_cond_broadcast(&t->trabajo);
    pthread_cond_broadcast(&t->otras);
    pthread_mutex_unlock(&t->mu);
    pthread_join(t->equipo[0].hilo, NULL);
    if (t->hay_apoyo) pthread_join(t->equipo[1].hilo, NULL);
    if (t->hay_aparte) pthread_join(t->aparte.hilo, NULL); /* lo crean ellos, que ya han acabado */
    soltar(t, t->libres);
    soltar(t, t->retiradas);
    soltar(t, t->cache);
    pthread_cond_destroy(&t->otras);
    pthread_cond_destroy(&t->trabajo);
    pthread_mutex_destroy(&t->mu);
    free(t);
}

void kv_teselas_tope(kv_teselas *t, size_t tope_bytes) {
    if (!t) return;
    pthread_mutex_lock(&t->mu);
    if (tope_bytes < t->tope) t->n_previas = 0; /* no se ve o falta memoria: el próximo fotograma las vuelve a pedir */
    t->tope = tope_bytes;
    hacer_hueco(t, 0, true);
    if (t->libres) pthread_cond_signal(&t->trabajo);
    pthread_mutex_unlock(&t->mu);
}

/* El motor reserva hasta 16 bytes por píxel además de la salida. Limitar la
 * página completa a una fracción del presupuesto deja sitio para la anterior,
 * la siguiente y el cambio de escala. En zoom fuerte solo se recorre la región
 * visible, incluso si la página virtual mide millones de píxeles. */
static int lado_tesela(size_t tope) {
    int lado = 1024;
    while (lado > 32 && (size_t)lado * lado > tope / 32)
        lado /= 2;
    return lado;
}

static int acotar(double v, int max) {
    if (v <= 0) return 0;
    if (v >= max) return max;
    return (int)v;
}

static int ordenar(const void *x, const void *y) {
    const pedido *a = x, *b = y;
    return antes(a, b) ? -1 : antes(b, a) ? 1 : 0;
}

static int planificar(const kv_fotograma *f, int paginas, size_t tope, pedido *plan) {
    int n = 0, lado = lado_tesela(tope);
    double vw = f->ventana_w, vh = f->ventana_h;
    double velocidad = isfinite(f->velocidad) ? f->velocidad : 0;
    double margen = fmin(vh, fmax(vh * .33, fabs(velocidad) * .18));
    /* Si ni siquiera cabe una pantalla, se baja la resolución, en lugar de
     * repetir sin fin trabajos que se expulsarían unos a otros. */
    double escala = fmin(1.0, sqrt((double)tope / (8.0 * vw * vh)));
    size_t max_entera = tope / 16;
    if (max_entera > 2500000) max_entera = 2500000;
    int limite = minimo(f->n, MAX_PEDIDOS);
    for (int i = 0; i < limite && n < MAX_PEDIDOS; i++) {
        const kv_hoja *a = &f->hojas[i];
        if (a->pagina < 0 || a->pagina >= paginas || a->ancho <= 0 || a->alto <= 0 ||
            !isfinite(a->x) || !isfinite(a->y) || a->x >= vw || a->x + a->ancho <= 0) continue;
        int w = maximo(1, (int)floor(a->ancho * escala + .5));
        int h = maximo(1, (int)floor(a->alto * escala + .5));
        double sx = (double)w / a->ancho, sy = (double)h / a->alto;
        bool entera = w <= 8192 && h <= 8192 && (size_t)w <= max_entera / (size_t)h;
        int dx = entera ? w : lado, dy = entera ? h : lado;
        int x0 = acotar(-a->x * sx, w-1) / dx * dx;
        int x1 = acotar(ceil((vw-a->x) * sx), w);
        double arriba = velocidad < 0 ? margen : 0;
        double abajo = velocidad >= 0 ? margen : 0;
        int y0 = acotar((-arriba-a->y) * sy, h-1) / dy * dy;
        int y1 = acotar(ceil((vh+abajo-a->y) * sy), h);
        if (i >= f->n_visibles) {
            /* Una fila del lado más próximo de las hojas que anticipamos. */
            y0 = a->y >= 0 ? 0 : (h-1) / dy * dy;
            y1 = y0 + minimo(dy, h-y0);
        }
        for (int y = y0; y < y1 && n < MAX_PEDIDOS; ) {
            int alto = minimo(dy, h - y);
            for (int x = x0; x < x1 && n < MAX_PEDIDOS; ) {
                int ancho = minimo(dx, w - x);
                double l = a->x + x / sx, r = a->x + (x + ancho) / sx;
                double u = a->y + y / sy, b = a->y + (y + alto) / sy;
                bool visible = i < f->n_visibles && l < vw && r > 0 && u < vh && b > 0;
                double cx = (fmax(l, 0) + fmin(r, vw)) / 2 - vw / 2;
                double cy = (u + b) / 2 - vh / 2;
                double d = cx*cx + cy*cy;
                if (!visible && cy * velocidad < 0) d += 4 * vh * vh;
                int izq = minimo(x, SOLAPE), sup = minimo(y, SOLAPE);
                int der = minimo(w - x - ancho, SOLAPE), inf = minimo(h - y - alto, SOLAPE);
                plan[n++] = (pedido){
                    .p = { .pagina = a->pagina, .ancho = w, .alto = h, .giro = f->giro, .tema = f->tema,
                           .x = x - izq, .y = y - sup, .w = ancho + izq + der, .h = alto + sup + inf },
                    .x = x, .y = y, .w = ancho, .h = alto, .hoja = i,
                    .clase = visible ? VISIBLE : ADELANTO, .distancia = d };
                x += ancho;
            }
            y += alto;
        }
    }
    qsort(plan, (size_t)n, sizeof(*plan), ordenar);
    return n;
}

static kv_pieza pieza(entrada *e, const kv_hoja *hoja, unsigned version) {
    const pedido *a = &e->clave;
    const kv_pintar *p = &a->p;
    /* Cada frontera se calcula una sola vez en la misma cuadrícula. Dividir
     * al final conserva exactamente los extremos de una página completa. */
    double x0 = (double)a->x * hoja->ancho / p->ancho;
    double y0 = (double)a->y * hoja->alto / p->alto;
    double x1 = (double)(a->x + a->w) * hoja->ancho / p->ancho;
    double y1 = (double)(a->y + a->h) * hoja->alto / p->alto;
    e->prestada = true;
    return (kv_pieza){ .textura = e->textura,
        .u0 = (float)(a->x - p->x) / p->w, .v0 = (float)(a->y - p->y) / p->h,
        .u1 = (float)(a->x - p->x + a->w) / p->w, .v1 = (float)(a->y - p->y + a->h) / p->h,
        .x = hoja->x + x0, .y = hoja->y + y0, .w = x1 - x0, .h = y1 - y0,
        .nitida = p->ancho == hoja->ancho && p->alto == hoja->alto && a->version == version };
}

static bool sirve(const entrada *e, const kv_fotograma *f, const kv_hoja *h) {
    const pedido *a = &e->clave;
    const kv_pintar *p = &a->p;
    if (p->pagina != h->pagina || p->giro != f->giro || p->tema != f->tema || e->prestada) return false;
    double sx = (double)h->ancho / p->ancho, sy = (double)h->alto / p->alto;
    return h->x + sx*a->x < f->ventana_w && h->y + sy*a->y < f->ventana_h &&
           h->x + sx*(a->x+a->w) > 0 && h->y + sy*(a->y+a->h) > 0;
}

/* Reutilizamos la mejor hoja entera como fondo y, por encima, un solo nivel
 * de teselas de la escala anterior. El tema y la rotación deben coincidir.
 * Lo pintado con otras capas solo sirve si no hay nada con las de ahora. */
static int fondo(kv_teselas *t, const kv_fotograma *f, const kv_hoja *h, kv_pieza *out, int max, bool *cubre) {
    entrada *entera = NULL, *parcial = NULL;
    double d_entera = INFINITY, d_parcial = INFINITY;
    for (entrada *e = t->cache; e; e = e->sig) {
        const pedido *a = &e->clave;
        if (!sirve(e, f, h)) continue;
        double ratio = (double)a->p.ancho / h->ancho;
        double d = fmax(ratio, 1.0 / ratio) + (a->version == t->version ? 0 : 1e9);
        if (a->w == a->p.ancho && a->h == a->p.alto) {
            if (d < d_entera) { entera = e; d_entera = d; }
        } else if (d < d_parcial) { parcial = e; d_parcial = d; }
    }
    int n = 0;
    *cubre = entera != NULL;
    if (entera && n < max) out[n++] = pieza(entera, h, t->version);
    if (parcial && d_parcial < d_entera) {
        for (entrada *e = t->cache; e && n < max; e = e->sig) {
            if (e->clave.p.ancho == parcial->clave.p.ancho && e->clave.p.alto == parcial->clave.p.alto &&
                e->clave.version == parcial->clave.version && sirve(e, f, h)) out[n++] = pieza(e, h, t->version);
        }
    }
    return n;
}

/* Al alejar con la pinza o recorrer varias pantallas por segundo se pide
 * una escala baja y estable, independiente de la posición de los dedos. */
static void borrador(kv_teselas *t, const kv_fotograma *f, int i, size_t *queda, double desde) {
    const kv_hoja *a = f->hojas + i;
    if (a->pagina < 0 || a->pagina >= t->paginas || a->ancho <= 0 || a->alto <= 0 ||
        !isfinite(a->x) || !isfinite(a->y) || a->x >= f->ventana_w || a->x + a->ancho <= 0) return;
    int lado = minimo(t->veloz ? LADO_RAPIDO : LADO_BORRADOR, lado_tesela(t->tope));
    double r = fmin(1.0, (double)lado / maximo(a->ancho, a->alto));
    int w = maximo(1, (int)(a->ancho * r + .5)), h = maximo(1, (int)(a->alto * r + .5));
    pedido p = { .p = { .pagina = a->pagina, .ancho = w, .alto = h, .w = w, .h = h,
                         .giro = f->giro, .tema = f->tema },
                 .w = w, .h = h, .hoja = i, .clase = BORRADOR, .distancia = i, .version = t->version, .desde = desde };
    if (t->rapido) {
        double centro = a->y + a->alto * .5;
        double objetivo = (f->velocidad > 0 ? 1.15 : -.15) * f->ventana_h;
        p.distancia = fabs(centro - objetivo);
    }
    size_t bytes = (size_t)w * h * 4;
    int k = indice(t->cola, t->n, &p);
    if (k >= 0) {
        /* Una hoja pequeña ya se había pedido a tamaño definitivo. */
        if (desde == 0) t->cola[k] = p;
    } else if (bytes <= *queda && t->n < MAX_PEDIDOS && !buscar(t, &p)) {
        t->cola[t->n++] = p;
        *queda -= bytes;
    }
}

static bool completa(const entrada *e) {
    const kv_pintar *p = &e->clave.p;
    return p->w == p->ancho && p->h == p->alto;
}

/* Desde cuándo está a la vista y sin nada que enseñar. */
static double sin_nada(const kv_teselas *t, int pagina, double ahora) {
    for (int i = 0; i < t->n_faltan; i++) if (t->faltan[i].pagina == pagina) return t->faltan[i].t;
    return ahora;
}

/* Vistas pequeñas de las páginas de alrededor, dos por delante por cada una de atrás. Las que ya están se tocan para que
 * no se vayan mientras sean vecinas. Solo ocupan lo que dejan libre lo visible y lo adelantado, y un octavo del tope. */
static void pedir_previas(kv_teselas *t, const kv_fotograma *f, int visibles, size_t queda) {
    if (f->en_gesto || t->coste < KV_PAGINA_PESADA || !visibles) return;
    int lado = minimo(LADO_BORRADOR, lado_tesela(t->tope)), primera = t->paginas, ultima = -1;
    size_t bytes = (size_t)lado * lado * 4;
    int caben = minimo(MAX_PREVIAS, (int)fmin(MAX_PREVIAS, (double)(minimo_z(queda, t->tope / 8) / bytes)));
    for (int i = 0; i < visibles; i++) {
        primera = minimo(primera, f->hojas[i].pagina);
        ultima = maximo(ultima, f->hojas[i].pagina);
    }
    bool sube = f->velocidad < 0; /* en marcha no se mira atrás */
    int delante = 0, detras = 0;
    for (int k = 0; k < caben; k++) {
        int a = sube ? primera - 1 - delante : ultima + 1 + delante, b = sube ? ultima + 1 + detras : primera - 1 - detras;
        bool hay_a = a >= 0 && a < t->paginas, hay_b = b >= 0 && b < t->paginas;
        if (!hay_a && !hay_b) break;
        bool sigue = hay_a && (t->en_marcha || !hay_b || k % 3 != 2);
        if (!sigue && t->en_marcha) break;
        int pagina = sigue ? a : b;
        if (sigue) delante++; else detras++;
        entrada *hay = NULL;
        for (entrada **it = &t->cache; *it; it = &(*it)->sig) {
            entrada *e = *it;
            const kv_pintar *p = &e->clave.p;
            if (p->pagina != pagina || p->giro != f->giro || p->tema != f->tema || e->clave.version != t->version ||
                !completa(e) || maximo(p->w, p->h) < minimo(lado, LADO_RAPIDO)) continue;
            hay = e;
            *it = e->sig;
            apilar(&t->cache, e);
            break;
        }
        if (hay) continue;
        /* w provisional: el tamaño lo pone el hilo de dibujo, que puede mirar la página */
        t->previas[t->n_previas++] = (pedido){ .clase = PREVIA, .version = t->version,
            .p = { .pagina = pagina, .ancho = lado, .giro = f->giro, .tema = f->tema } };
    }
}

static void hay_que_avisar(kv_teselas *t, int pagina) {
    for (int i = 0; i < t->n_avisadas; i++) if (t->avisadas[i] == pagina) return;
    if (t->n_avisadas == MAX_FALTAN) return;
    t->avisadas[t->n_avisadas++] = pagina;
    t->avisar = true;
}

/* Las que ya no se ven, fuera: al volver a ellas se avisa otra vez. */
static void olvidar_avisos(kv_teselas *t, const kv_fotograma *f) {
    int n = 0;
    for (int i = 0; i < t->n_avisadas; i++)
        for (int k = 0; k < f->n_visibles; k++)
            if (f->hojas[k].pagina == t->avisadas[i]) { t->avisadas[n++] = t->avisadas[i]; break; }
    t->n_avisadas = n;
}

bool kv_teselas_avisar(kv_teselas *t) {
    if (!t) return false;
    pthread_mutex_lock(&t->mu);
    bool si = t->avisar;
    t->avisar = false;
    pthread_mutex_unlock(&t->mu);
    return si;
}

int kv_teselas_fotograma(kv_teselas *t, const kv_fotograma *f, kv_pieza *piezas, int tope) {
    if (!t || !f || (f->n > 0 && !f->hojas) || f->n < 0 ||
        f->n_visibles < 0 || f->n_visibles > f->n) return 0;
    if (!piezas || tope < 0) tope = 0;
    pedido plan[MAX_PEDIDOS];
    kv_pieza listas[MAX_PEDIDOS];
    bool incompleta[MAX_PEDIDOS] = {false};
    ausente faltan[MAX_FALTAN] = {{0}};
    int n = 0, listas_n = 0, fondos_n = 0, n_faltan = 0;
    double ahora = 0;
    pthread_mutex_lock(&t->mu);
    size_t presupuesto = t->tope;
    pthread_mutex_unlock(&t->mu);
    if (presupuesto && f->ventana_w > 0 && f->ventana_h > 0)
        n = planificar(f, t->paginas, presupuesto, plan);

    pthread_mutex_lock(&t->mu);
    devolver_prestamos(t);
    t->n = t->n_previas = 0;
    t->version = kv_doc_version(t->doc);
    movimiento(t, f, n);
    olvidar_avisos(t, f);
    size_t queda = t->tope;
    int anticipos = 0;
    for (int i = 0; i < n; i++) {
        pedido *p = plan + i;
        p->version = t->version;
        bool visible = p->clase == VISIBLE;
        if (!visible && (f->en_gesto || anticipos >= 3)) break;
        entrada *e = buscar(t, p);
        size_t bytes = e ? e->bytes : (size_t)p->p.w * 4 * (size_t)p->p.h;
        if (bytes > queda) {
            if (visible) incompleta[p->hoja] = true;
            continue;
        }
        queda -= bytes;
        if (!visible) anticipos++;
        if (e) {
            if (visible) {
                e->necesaria = e->vista = true;
                if (e->falta == KV_INCOMPLETA) hay_que_avisar(t, p->p.pagina);
                if (listas_n < tope) listas[listas_n++] = pieza(e, f->hojas + p->hoja, t->version);
            }
        } else {
            if (visible) incompleta[p->hoja] = true;
            if (!f->en_gesto && indice(t->cola, t->n, p) < 0) t->cola[t->n++] = *p;
        }
    }
    int visibles = minimo(f->n_visibles, MAX_PEDIDOS);
    for (int i = 0; i < visibles && fondos_n + listas_n < tope; i++) {
        if (!incompleta[i]) continue;
        bool cubre = false;
        fondos_n += fondo(t, f, f->hojas + i, piezas + fondos_n, tope - listas_n - fondos_n, &cubre);
        /* aunque haya teselas, nítidas o de otra escala: donde faltan se vería un hueco en blanco hasta que se pare */
        if (cubre) continue;
        if (ahora == 0) ahora = ahora_ms();
        double desde = 0, falta = sin_nada(t, f->hojas[i].pagina, ahora);
        if (n_faltan < MAX_FALTAN) { faltan[n_faltan].pagina = f->hojas[i].pagina; faltan[n_faltan++].t = falta; }
        /* Parado o a velocidad de lectura, solo si la buena tarda: ya, si las últimas páginas han tardado. */
        if (!f->en_gesto && !t->aplazar && t->coste < KV_ESPERA_BORRADOR) desde = falta + KV_ESPERA_BORRADOR;
        borrador(t, f, i, &queda, desde);
    }
    t->n_faltan = n_faltan;
    memcpy(t->faltan, faltan, sizeof(faltan));
    /* No competir con el texto que ya está delante del lector. A gran
     * velocidad importa el borde por el que entrará la próxima página. */
    if (t->aplazar) {
        for (int i = visibles; i < minimo(f->n, visibles + 4); i++) {
            const kv_hoja *a = f->hojas + i;
            if (f->velocidad > 0 ? a->y < f->ventana_h : a->y + a->alto > 0) continue;
            bool tiene = false;
            for (entrada *e = t->cache; e; e = e->sig) {
                const kv_pintar *p = &e->clave.p;
                if (p->pagina == a->pagina && p->giro == f->giro && p->tema == f->tema &&
                    e->clave.version == t->version && p->w == p->ancho && p->h == p->alto) { tiene = true; break; }
            }
            if (!tiene) borrador(t, f, i, &queda, 0);
        }
    }
    caducar(t);
    pedir_previas(t, f, visibles, queda);
    if (listas_n) memcpy(piezas + fondos_n, listas, (size_t)listas_n * sizeof(*piezas));
    if (t->n || t->n_previas || t->libres) pthread_cond_signal(&t->trabajo);
    if (t->n && t->hay_aparte) pthread_cond_signal(&t->otras);
    pthread_mutex_unlock(&t->mu);
    return fondos_n + listas_n;
}

void *kv_teselas_miniatura(kv_teselas *t, int pagina, int ancho, int *w, int *h) {
    return kv_teselas_miniatura_tema(t, pagina, ancho, KV_CLARO, w, h);
}

void *kv_teselas_miniatura_tema(kv_teselas *t, int pagina, int ancho, kv_tema tema, int *w, int *h) {
    if (w) *w = 0;
    if (h) *h = 0;
    if (!t || pagina < 0 || pagina >= t->paginas || ancho < 1 || ancho > 4096 || !kv_tema_vale(tema))
        return NULL;
    pedido p = { .clase = MINIATURA, .p = { .pagina = pagina, .ancho = ancho, .w = ancho, .tema = tema },
                 .w = ancho, .version = kv_doc_version(t->doc) };
    void *textura = NULL;
    pthread_mutex_lock(&t->mu);
    entrada *e = buscar(t, &p), *hay = e;
    if (!e) for (hay = t->cache; hay && !iguales(&hay->clave, &p); ) hay = hay->sig; /* caducada: mientras llega la nueva */
    if (hay) {
        hay->prestada = true;
        textura = hay->textura;
        if (w) *w = hay->clave.w;
        if (h) *h = hay->clave.h;
    }
    if (!e && t->tope && indice(t->minis, t->n_mini, &p) < 0) {
        if (t->n_mini == MAX_MINIS) {
            t->n_mini--;
            memmove(t->minis, t->minis + 1, (size_t)t->n_mini * sizeof(p));
        }
        t->minis[t->n_mini++] = p;
        pthread_cond_signal(&t->trabajo);
        if (t->hay_aparte) pthread_cond_signal(&t->otras);
    }
    pthread_mutex_unlock(&t->mu);
    return textura;
}
