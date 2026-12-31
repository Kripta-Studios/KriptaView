/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVDoc.h"
#include "kv_hilo.h"

#import <IOSurface/IOSurface.h>
#include <os/lock.h>
#include <os/proc.h>
#include <stdatomic.h>
#include <unistd.h>

/* ==================== Hilos ==================== */

static dispatch_queue_t cola(const char *nombre, dispatch_queue_attr_t tipo, qos_class_t q) {
    return dispatch_queue_create(nombre, dispatch_queue_attr_make_with_qos_class(tipo, q, 0));
}
#define COLA(funcion, tipo, q) \
    dispatch_queue_t funcion(void) { \
        static dispatch_queue_t c; \
        static dispatch_once_t una; \
        dispatch_once(&una, ^{ c = cola(#funcion, tipo, q); }); \
        return c; \
    }
COLA(KVFondo, DISPATCH_QUEUE_CONCURRENT, QOS_CLASS_USER_INITIATED)
COLA(KVFicheros, DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY)
COLA(KVCierre, DISPATCH_QUEUE_CONCURRENT, QOS_CLASS_UTILITY)

void KVEnTexto(dispatch_block_t b) {
    static dispatch_queue_t c;
    static NSMutableArray *pila;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        c = cola("KVTexto", DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED);
        pila = [NSMutableArray new];
    });
    @synchronized (pila) { [pila addObject:b]; }
    dispatch_async(c, ^{
        dispatch_block_t x;
        @synchronized (pila) {
            x = pila.lastObject;
            [pila removeLastObject];
        }
        x();
    });
}

static void *hacer(void *b) {
    @autoreleasepool { ((__bridge dispatch_block_t)b)(); }
    return NULL;
}
void KVConPila(dispatch_block_t b) {
    pthread_t h;
    if (kv_hilo(&h, hacer, (__bridge void *)b)) pthread_join(h, NULL);
    else b();
}

/* ==================== Motor ==================== */

void KVPrepararMotor(NSString *carpeta) {
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        /* el motor cuenta con toda la memoria del aparato, y el sistema cierra la aplicación mucho antes: la mitad de lo que le queda */
#if TARGET_OS_IPHONE
        size_t libre = os_proc_available_memory();
#else
        size_t libre = 0;
#endif
        if (libre > 0) {
            char s[32];
            snprintf(s, sizeof(s), "%zu", MAX((size_t)128, MIN((size_t)2048, libre >> 21)));
            setenv("KRET_PDF_MEM_MB", s, 0);
        }
        if (carpeta) kv_fuentes(carpeta.fileSystemRepresentation);
    });
}

size_t KVTopeTexturas(void) {
    return (size_t)MAX(64ull << 20, MIN(256ull << 20, NSProcessInfo.processInfo.physicalMemory / 32));
}

/* ==================== Superficies ==================== */

typedef struct superficie {
    IOSurfaceRef s;
    int w, h;
    bool abierta;
} superficie;

/* kv_teselas sobre superficies IOSurface: el motor pinta en la misma memoria que lee la GPU, sin copias. Las ya usadas se
 * guardan, para no pedir memoria (y ponerla a cero) en cada tesela. */
enum { RESERVA = 12 };
static const size_t RESERVA_BYTES = 32u << 20;

@interface KVSuperficies : NSObject {
@public
    os_unfair_lock cerrojo;
    superficie *reserva[RESERVA];
    int n;
    size_t bytes;
    atomic_bool avisado;
    void (^aviso)(void);
}
@end
@implementation KVSuperficies
- (void)vaciar {
    superficie *v[RESERVA];
    os_unfair_lock_lock(&cerrojo);
    int m = n;
    memcpy(v, reserva, sizeof(v));
    n = 0;
    bytes = 0;
    os_unfair_lock_unlock(&cerrojo);
    for (int i = 0; i < m; i++) {
        CFRelease(v[i]->s);
        free(v[i]);
    }
}
- (void)dealloc { [self vaciar]; }
@end

IOSurfaceRef KVSuperficie(void *textura) { return ((superficie *)textura)->s; }
static size_t peso(const superficie *t) { return (size_t)t->w * (size_t)t->h * 4; }

static CFTypeRef sRGB(void) {
    static CFTypeRef c;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        CGColorSpaceRef e = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        c = CGColorSpaceCopyPropertyList(e);
        CGColorSpaceRelease(e);
    });
    return c;
}

static void *tomar(void *ctx, int w, int h, uint8_t **px, size_t *paso) {
    KVSuperficies *p = (__bridge KVSuperficies *)ctx;
    superficie *t = NULL;
    os_unfair_lock_lock(&p->cerrojo);
    for (int i = 0; i < p->n; i++) {
        superficie *r = p->reserva[i];
        if (r->w != w || r->h != h || IOSurfaceIsInUse(r->s)) continue;
        t = r;
        p->reserva[i] = p->reserva[--p->n];
        p->bytes -= peso(t);
        break;
    }
    os_unfair_lock_unlock(&p->cerrojo);
    if (!t) {
        t = calloc(1, sizeof(*t));
        if (!t) return NULL;
        t->w = w;
        t->h = h;
        @autoreleasepool {
            t->s = IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h),
                (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')});
        }
        if (!t->s) { free(t); return NULL; }
        IOSurfaceSetValue(t->s, kIOSurfaceColorSpace, sRGB()); /* si no, una pantalla de gama amplia enseñaría los colores saturados */
    }
    IOSurfaceLock(t->s, 0, NULL);
    t->abierta = true;
    *px = IOSurfaceGetBaseAddress(t->s);
    *paso = IOSurfaceGetBytesPerRow(t->s);
    return t;
}
static void lista(void *ctx, void *textura) {
    (void)ctx;
    superficie *t = textura;
    if (t->abierta) IOSurfaceUnlock(t->s, 0, NULL);
    t->abierta = false;
}
static void soltar(void *ctx, void *textura) {
    KVSuperficies *p = (__bridge KVSuperficies *)ctx;
    superficie *t = textura;
    if (!t) return;
    lista(ctx, t);
    os_unfair_lock_lock(&p->cerrojo);
    BOOL cabe = p->n < RESERVA && p->bytes + peso(t) <= RESERVA_BYTES;
    if (cabe) {
        p->reserva[p->n++] = t;
        p->bytes += peso(t);
    }
    os_unfair_lock_unlock(&p->cerrojo);
    if (cabe) return;
    CFRelease(t->s);
    free(t);
}
static void repintar(void *ctx) {
    KVSuperficies *p = (__bridge KVSuperficies *)ctx;
    if (atomic_exchange(&p->avisado, true)) return; /* ya hay un aviso en camino */
    dispatch_async(dispatch_get_main_queue(), ^{
        atomic_store(&p->avisado, false);
        if (p->aviso) p->aviso();
    });
}

/* ==================== Documento ==================== */

@implementation KVDoc {
    KVSuperficies *_superficies;
}
+ (instancetype)abrirFd:(int)fd clave:(NSMutableData *)clave como:(KVDoc *)de error:(kv_err *)err {
    kv_err e = KV_E_FICHERO;
    kv_doc *d = de ? kv_doc_abrir_como(de.d, NULL, fd, &e) : clave ? kv_doc_abrir_clave(NULL, fd, clave.bytes, &e) : kv_doc_abrir_fd(fd, &e);
    if (clave) memset_s(clave.mutableBytes, clave.length, 0, clave.length);
    *err = e;
    if (!d) return nil;
    KVDoc *y = [self new];
    y->_d = d;
    y->_paginas = kv_doc_paginas(d);
    y->_guardable = kv_doc_guardable(d) == KV_OK;
    KVSuperficies *s = y->_superficies = [KVSuperficies new];
    kv_plataforma p = {.ctx = (__bridge void *)s, .tomar = tomar, .lista = lista, .soltar = soltar, .repintar = repintar, .pixel = KV_BGRA};
    y->_teselas = kv_teselas_nuevas(d, &p, KVTopeTexturas());
    if (y->_teselas) return y;
    *err = KV_E_MEMORIA;
    return nil;
}
- (void)setAlRepintar:(dispatch_block_t)b {
    _alRepintar = [b copy];
    _superficies->aviso = _alRepintar;
}
- (NSString *)meta:(NSString *)clave {
    NSString *s = [KVCadena(kv_doc_meta(_d, clave.UTF8String)) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return s.length ? s : nil;
}
- (BOOL)cambiado { return kv_doc_cambiado(_d); }
- (void)asegurar { kv_doc_asegurar(_d, NSTemporaryDirectory().fileSystemRepresentation); }
- (BOOL)leFaltaContenido { return _teselas && kv_teselas_avisar(_teselas); }
- (void)tope:(size_t)bytes {
    if (_teselas) kv_teselas_tope(_teselas, bytes);
    if (bytes < 64u << 20) [_superficies vaciar];
}
- (void)parar {
    self.alRepintar = nil;
    kv_teselas *t = _teselas;
    _teselas = NULL;
    if (!t) return;
    dispatch_async(KVCierre(), ^{
        kv_teselas_liberar(t);
        (void)self; /* y las superficies, vivos hasta que no quede ningún hilo de dibujo */
    });
}
- (void)dealloc {
    kv_doc *d = _d;
    kv_teselas *t = _teselas;
    KVSuperficies *s = _superficies;
    if (!d) return;
    dispatch_async(KVCierre(), ^{
        if (t) kv_teselas_liberar(t);
        kv_doc_cerrar(d);
        (void)s;
    });
}
@end

static CGImageRef imagen(KVDoc *d, int pagina, int w, int h, kv_prisa prisa, int hilos) CF_RETURNS_RETAINED {
    __block uint8_t *px = calloc((size_t)w * (size_t)h, 4);
    if (!px) return NULL;
    __block int mal = 0;
    KVConPila(^{
        kv_pintar q = {.pagina = pagina, .ancho = w, .alto = h, .w = w, .h = h, .pixel = KV_RGBA, .prisa = prisa, .hilos = hilos};
        mal = kv_doc_pintar(d.d, &q, px, (size_t)w * 4);
    });
    CGImageRef r = NULL;
    if (!mal || mal == KV_SIMPLE) { /* con algo de menos, no: parecería buena */
        CGColorSpaceRef e = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CFDataRef datos = CFDataCreateWithBytesNoCopy(NULL, px, (CFIndex)w * h * 4, kCFAllocatorMalloc);
        CGDataProviderRef de = datos ? CGDataProviderCreateWithCFData(datos) : NULL;
        if (datos) px = NULL;
        r = CGImageCreate((size_t)w, (size_t)h, 8, 32, (size_t)w * 4, e, (CGBitmapInfo)kCGImageAlphaNoneSkipLast, de, NULL, false, kCGRenderingIntentDefault);
        if (de) CGDataProviderRelease(de);
        if (datos) CFRelease(datos);
        CGColorSpaceRelease(e);
    }
    free(px);
    return r;
}

CGImageRef KVImagenDePagina(KVDoc *d, int pagina, int w, int h) { return imagen(d, pagina, w, h, KV_A_LA_VISTA, 0); }
CGImageRef KVPortada(KVDoc *d, int w, int h) { return imagen(d, 0, w, h, KV_PORTADA, 2); }

/* ==================== Páginas leídas ==================== */

@implementation KVPaginaLeida {
@public
    BOOL lista, descartada; /* hilo de interfaz */
    uint64_t uso;
}
- (instancetype)initCon:(int)n {
    if ((self = [super init])) {
        _n = n;
        _enlaces = @[];
        _notas = @[];
        _campos = @[];
    }
    return self;
}
- (void)leer:(kv_doc *)d {
    _texto = kv_doc_texto(d, _n);
    NSMutableArray *v = [NSMutableArray new];
    kv_enlace *e = NULL, *t = NULL;
    int n = MAX(0, kv_doc_enlaces(d, _n, &e)), m = _texto ? MAX(0, kv_texto_enlaces(_texto, e, n, &t)) : 0;
    for (int i = 0; i < n + m; i++) {
        const kv_enlace *q = i < n ? &e[i] : &t[i - n];
        KVEnlace *x = [KVEnlace new];
        x.caja = q->caja;
        x.destino = q->destino;
        x.uri = q->uri ? @(q->uri) : nil;
        [v addObject:x];
    }
    if (e) kv_enlaces_liberar(e, n);
    if (t) kv_enlaces_liberar(t, m);
    for (KVAdjunto *a in [KVAdjunto leer:d pagina:_n]) {
        KVEnlace *x = [KVEnlace new];
        x.caja = a.caja;
        x.adjunto = a;
        [v addObject:x];
    }
    _enlaces = v;
    _notas = [KVNota leer:d pagina:_n];
    _campos = [KVCampo leer:d pagina:_n];
}
- (void)dealloc { if (_texto) kv_texto_soltar(_texto); }
@end

@implementation KVTextos {
    KVDoc *_doc;
    NSMutableDictionary<NSNumber *, KVPaginaLeida *> *_paginas;
    BOOL _cerrado;
    uint64_t _reloj;
}
/* Cuántas se guardan y cuántas de las que se ven se piden: con las páginas muy pequeñas caben más de las que se guardan, y
 * pedirlas todas sería leerlas sin fin. Sobra sitio para la de la selección y la de la búsqueda. */
enum { TOPE_PAGINAS = 24, A_LA_VEZ = 16 };

- (instancetype)initCon:(KVDoc *)d {
    if ((self = [super init])) {
        _doc = d;
        _paginas = [NSMutableDictionary new];
        _fijada = -1;
    }
    return self;
}
- (void)pedir:(int)n {
    KVPaginaLeida *p = _paginas[@(n)];
    if (p) {
        p->uso = ++_reloj;
        return;
    }
    if (_cerrado || n < 0 || n >= _doc.paginas) return;
    p = [[KVPaginaLeida alloc] initCon:n];
    p->uso = ++_reloj;
    _paginas[@(n)] = p;
    [self recortar:TOPE_PAGINAS];
    KVDoc *d = _doc;
    __weak KVTextos *yo = self;
    KVEnTexto(^{
        if (p->descartada) return; /* se lee sin cerrojo: si se cruza, se lee de más */
        [p leer:d.d];
        dispatch_async(dispatch_get_main_queue(), ^{
            KVTextos *y = yo;
            if (!y || y->_cerrado || p->descartada) return;
            p->lista = YES;
            if (y.alLlegar) y.alLlegar(n);
        });
    });
}
- (BOOL)pedir:(const int *)vistas cuantas:(int)n actual:(int)actual {
    int i = 0;
    while (i < n && vistas[i] < actual) i++;
    BOOL todas = YES;
    for (int k = i = KVPrimera(n, i, A_LA_VEZ); k < n && k < i + A_LA_VEZ; k++) {
        [self pedir:vistas[k]];
        todas &= [self pagina:vistas[k]] != nil;
    }
    return todas;
}
- (KVPaginaLeida *)pagina:(int)n {
    KVPaginaLeida *p = _paginas[@(n)];
    return p && p->lista ? p : nil;
}
- (const kv_texto *)texto:(int)n { return [self pagina:n].texto; }
- (KVEnlace *)enlaceEn:(int)n punto:(kv_punto)p margen:(float)m { return [KVCaja en:[self pagina:n].enlaces ?: @[] punto:p margen:m vale:nil]; }
- (KVCampo *)campoEn:(int)n punto:(kv_punto)p margen:(float)m {
    return [KVCaja en:[self pagina:n].campos ?: @[] punto:p margen:m vale:^BOOL(KVCampo *c) { return c.rellenable; }];
}
- (void)recortar:(NSUInteger)tope {
    while (_paginas.count > tope) {
        KVPaginaLeida *x = nil;
        for (KVPaginaLeida *p in _paginas.objectEnumerator) if (p.n != _fijada && (!x || p->uso < x->uso)) x = p;
        if (!x) return;
        x->descartada = YES;
        [_paginas removeObjectForKey:@(x.n)];
    }
}
- (void)vaciar {
    for (KVPaginaLeida *p in _paginas.objectEnumerator) p->descartada = YES;
    [_paginas removeAllObjects];
}
- (void)cerrar {
    _cerrado = YES;
    _alLlegar = nil;
    [self vaciar];
}
@end

/* ==================== Búsqueda ==================== */

/* Lo que ve el hilo de búsqueda: vive hasta que acaba. */
@interface KVAvisoBusqueda : NSObject {
@public
    atomic_bool enCamino, primero;
    void (^hacer)(void);
}
@end
@implementation KVAvisoBusqueda @end

@implementation KVHallazgos {
    kv_busqueda *_b;
    KVDoc *_doc;
    KVAvisoBusqueda *_aviso;
    BOOL _pendiente;    /* lo pedido aún no se sabe, porque falta por mirar alguna página de en medio */
    int _desdePagina, _desdeCar, _sentido;
}
static void hayHallazgos(void *ctx) {
    KVAvisoBusqueda *a = (__bridge KVAvisoBusqueda *)ctx;
    if (atomic_exchange(&a->enCamino, true)) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, atomic_exchange(&a->primero, false) ? 0 : 80 * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        atomic_store(&a->enCamino, false);
        if (a->hacer) a->hacer();
    });
}
- (instancetype)init {
    if ((self = [super init])) {
        _actual.pagina = -1;
        _numero = -1;
    }
    return self;
}
- (void)buscar:(NSString *)s opciones:(unsigned)o en:(KVDoc *)d desde:(int)pagina {
    [self acabar];
    KVAvisoBusqueda *a = [KVAvisoBusqueda new];
    atomic_store(&a->primero, true);
    __weak KVHallazgos *yo = self;
    a->hacer = ^{ if (yo.alEncontrar) yo.alEncontrar(); };
    _aviso = a;
    _b = kv_busqueda_nueva(d.d, s.UTF8String, o, pagina, hayHallazgos, (__bridge void *)a);
    if (!_b) return;
    _doc = d;
    [self pedir:pagina car:0 sentido:1];
}
/* Cerrarla espera a su hilo, así que se hace fuera; mientras tanto el documento sigue tomado. */
- (void)acabar {
    kv_busqueda *b = _b;
    KVDoc *d = _doc;
    KVAvisoBusqueda *a = _aviso;
    if (a) a->hacer = nil;
    _b = NULL;
    _doc = nil;
    _aviso = nil;
    _actual = (kv_hallazgo){-1, 0, 0};
    _numero = -1;
    _total = 0;
    _fin = _pendiente = NO;
    _version++;
    if (b) dispatch_async(KVCierre(), ^{
        kv_busqueda_cerrar(b);
        (void)d;
        (void)a;
    });
}
- (void)dealloc { [self acabar]; }
- (BOOL)buscando { return _b != NULL; }
- (BOOL)incompleta { return _b && kv_busqueda_sin_leer(_b) > 0; }
- (void)pedir:(int)pagina car:(int)car sentido:(int)s {
    _desdePagina = pagina;
    _desdeCar = car;
    _sentido = s;
    _pendiente = YES;
}
- (BOOL)mover:(int)paso desde:(int)vista {
    if (!_b) return NO;
    if (_actual.pagina < 0) [self pedir:vista car:0 sentido:paso];
    else [self pedir:_actual.pagina car:paso > 0 ? _actual.desde + 1 : _actual.desde sentido:paso];
    return [self poner];
}
- (BOOL)leer {
    if (!_b) return NO;
    bool fin = false;
    kv_busqueda_estado(_b, NULL, NULL, &fin);
    _fin = fin;
    return [self poner];
}
- (BOOL)poner {
    kv_hallazgo h = {-1, 0, 0};
    int n = -1, t = 0;
    BOOL hecho = _pendiente && kv_busqueda_cercano(_b, _desdePagina, _desdeCar, _sentido, &h, &n, &t) == KV_CERCA_SEGURO;
    if (hecho) {
        _actual = h;
        _pendiente = NO;
    }
    if (_actual.pagina >= 0) {
        kv_busqueda_cercano(_b, _actual.pagina, _actual.desde, 0, &h, &n, &t); /* él mismo: qué número tiene ahora */
        _numero = n;
        _total = t;
    } else {
        _numero = -1;
        kv_busqueda_estado(_b, &t, NULL, NULL);
        _total = t;
    }
    _version++;
    return hecho;
}
- (int)de:(int)pagina en:(kv_hallazgo *)v tope:(int)n { return _b ? kv_busqueda_pagina(_b, pagina, v, n) : 0; }
@end
