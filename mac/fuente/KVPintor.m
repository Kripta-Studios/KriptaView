/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVPintor.h"

#include <os/lock.h>
#include <stdatomic.h>

typedef struct superficie {
    IOSurfaceRef s;
    int w, h;
    bool abierta;
} superficie;

/* Superficies ya usadas, para no pedir memoria (y ponerla a cero) en cada tesela. */
enum { RESERVA = 12 };
static const size_t RESERVA_BYTES = 48u << 20;

@implementation KVPintor {
    KVFichero *_f;
    os_unfair_lock _cerrojo;
    superficie *_reserva[RESERVA];
    int _n;
    size_t _bytes;
    atomic_bool _avisado;
}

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
    KVPintor *p = (__bridge KVPintor *)ctx;
    superficie *t = NULL;
    os_unfair_lock_lock(&p->_cerrojo);
    for (int i = 0; i < p->_n; i++) {
        superficie *r = p->_reserva[i];
        if (r->w != w || r->h != h || IOSurfaceIsInUse(r->s)) continue;
        t = r;
        p->_reserva[i] = p->_reserva[--p->_n];
        p->_bytes -= peso(t);
        break;
    }
    os_unfair_lock_unlock(&p->_cerrojo);
    if (!t) {
        t = calloc(1, sizeof(*t));
        if (!t) return NULL;
        t->w = w;
        t->h = h;
        @autoreleasepool {
            t->s = IOSurfaceCreate((__bridge CFDictionaryRef) @{
                (id)kIOSurfaceWidth: @(w),
                (id)kIOSurfaceHeight: @(h),
                (id)kIOSurfaceBytesPerElement: @4,
                (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA'),
            });
        }
        if (!t->s) { free(t); return NULL; }
        /* sin esto, una pantalla de gama amplia enseñaría los colores saturados */
        IOSurfaceSetValue(t->s, kIOSurfaceColorSpace, sRGB());
    }
    IOSurfaceLock(t->s, 0, NULL);
    t->abierta = true;
    *px = IOSurfaceGetBaseAddress(t->s);
    *paso = IOSurfaceGetBytesPerRow(t->s);
    return t;
}

static void cerrarSuperficie(superficie *t) {
    if (!t->abierta) return;
    IOSurfaceUnlock(t->s, 0, NULL);
    t->abierta = false;
}

static void lista(void *ctx, void *textura) {
    (void)ctx;
    cerrarSuperficie(textura);
}

static void soltar(void *ctx, void *textura) {
    KVPintor *p = (__bridge KVPintor *)ctx;
    superficie *t = textura;
    if (!t) return;
    cerrarSuperficie(t);
    os_unfair_lock_lock(&p->_cerrojo);
    BOOL cabe = p->_n < RESERVA && p->_bytes + peso(t) <= RESERVA_BYTES;
    if (cabe) {
        p->_reserva[p->_n++] = t;
        p->_bytes += peso(t);
    }
    os_unfair_lock_unlock(&p->_cerrojo);
    if (cabe) return;
    CFRelease(t->s);
    free(t);
}

static void repintar(void *ctx) {
    KVPintor *p = (__bridge KVPintor *)ctx;
    if (atomic_exchange(&p->_avisado, true)) return; /* ya hay un aviso en camino */
    dispatch_async(dispatch_get_main_queue(), ^{
        atomic_store(&p->_avisado, false);
        if (p.alRepintar) p.alRepintar();
    });
}

- (instancetype)initCon:(KVFichero *)f {
    if (!(self = [super init])) return nil;
    _f = f;
    _cerrojo = OS_UNFAIR_LOCK_INIT;
    kv_plataforma pl = {
        .ctx = (__bridge void *)self, .tomar = tomar, .lista = lista, .soltar = soltar, .repintar = repintar,
        .pixel = KV_BGRA,
    };
    _teselas = kv_teselas_nuevas(f.doc, &pl, 256u << 20);
    return _teselas ? self : nil;
}

- (void)cerrar {
    kv_teselas *t = _teselas;
    _teselas = NULL;
    self.alRepintar = nil;
    if (!t) return;
    KVPintor *yo = self; /* vivo hasta que no quede ningún hilo de dibujo */
    dispatch_async(KVFondo(), ^{
        kv_teselas_liberar(t);
        (void)yo;
    });
}

- (void)dealloc {
    for (int i = 0; i < _n; i++) {
        CFRelease(_reserva[i]->s);
        free(_reserva[i]);
    }
}

@end
