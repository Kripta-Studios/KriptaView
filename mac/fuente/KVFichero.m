/* SPDX-License-Identifier: AGPL-3.0-only */
/* El núcleo no lee el PDF original, sino un clon (o una copia en memoria si es pequeño): ver kv_doc.c. Aquí se cubre el
 * caso que queda: un fichero grande en un volumen que no permite clonarlo, y al que otro programa le quita un trozo. */
#import "KVNotas.h"

#include <fcntl.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <sys/stat.h>

/* Leer una página que ya no existe mataría el proceso: se rellena con ceros. */
static void alFaltarPagina(int senal, siginfo_t *info, void *ctx) {
    (void)ctx;
    uintptr_t pag = (uintptr_t)getpagesize(), p = (uintptr_t)info->si_addr & ~(pag - 1);
    if (mmap((void *)p, pag, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, -1, 0) == MAP_FAILED)
        signal(senal, SIG_DFL);
}

static void protegerDeTruncados(const char *ruta) {
    struct stat f, t;
    if (stat(ruta, &f) != 0 || stat(NSTemporaryDirectory().fileSystemRepresentation, &t) != 0) return;
    if (f.st_dev == t.st_dev || f.st_size <= 16 << 20) return;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        struct sigaction a = {.sa_sigaction = alFaltarPagina, .sa_flags = SA_SIGINFO};
        sigaction(SIGBUS, &a, NULL);
    });
}

@implementation KVCambio @end

@implementation KVFichero {
    atomic_bool _etiquetas; /* leídas */
    atomic_int _rellenable; /* 0: sin saber; 1, sí; -1, no */
}

- (BOOL)rellenable {
    if (!atomic_load(&_rellenable)) atomic_store(&_rellenable, kv_doc_guardable(_doc) == KV_OK ? 1 : -1);
    return self.editable;
}
- (BOOL)editable { return atomic_load(&_rellenable) > 0; }

- (kv_err)guardar:(KVEdicion *)ed en:(NSURL *)url {
    NSArray<KVCambio *> *v = ed->campos;
    size_t n = v.count;
    kv_cambio *c = calloc(n + 1, sizeof(*c));
    if (!c) return KV_E_MEMORIA;
    for (size_t i = 0; i < n; i++) {
        const char *s = v[i]->valor.UTF8String;
        c[i] = (kv_cambio){v[i]->ident, !v[i]->boton ? s ?: "" : !v[i]->valor ? "" : s && *s ? s : "Yes"};
    }
    kv_edicion todo = ed.notas;
    todo.campos = c;
    todo.n_campos = (int)n;
    kv_err e = kv_doc_guardar(_doc, &todo, url.fileSystemRepresentation, -1);
    free(c);
    return e;
}

- (NSString *)etiqueta:(int)p { return atomic_load(&_etiquetas) ? KVTexto(kv_doc_etiqueta(_doc, p)) : nil; }

+ (instancetype)abrir:(NSURL *)url clave:(const char *)clave error:(kv_err *)err { return [self abrir:url clave:clave como:nil error:err]; }
+ (instancetype)abrir:(NSURL *)url como:(KVFichero *)de error:(kv_err *)err { return [self abrir:url clave:NULL como:de error:err]; }

+ (instancetype)abrir:(NSURL *)url clave:(const char *)clave como:(KVFichero *)de error:(kv_err *)err {
    kv_err e = KV_E_FICHERO;
    kv_doc *d = NULL;
    const char *ruta = url.isFileURL ? url.fileSystemRepresentation : NULL;
    if (ruta) {
        protegerDeTruncados(ruta);
        d = clave ? kv_doc_abrir_clave(ruta, -1, clave, &e) : kv_doc_abrir_como(de.doc, ruta, -1, &e);
    }
    if (err) *err = e;
    if (!d) return nil;
    KVFichero *f = [self new];
    f->_doc = d;
    f->_paginas = kv_doc_paginas(d);
    dispatch_async(KVFondo(), ^{ /* la primera lectura tarda; las demás, no */
        free(kv_doc_etiqueta(f.doc, 0));
        atomic_store(&f->_etiquetas, true);
        (void)f.rellenable;
    });
    return f;
}

- (void)dealloc {
    kv_doc *d = _doc;
    if (d) dispatch_async(KVFondo(), ^{ kv_doc_cerrar(d); });
}

@end

/* ==================== Vigilancia ==================== */

@implementation KVVigia {
    NSURL *_url;
    void (^_aviso)(void);
    dispatch_source_t _fuente;
    struct stat _visto;      /* lo último de lo que se avisó */
    NSUInteger _turno;       /* invalida las esperas anteriores */
    CFTimeInterval _desde;   /* primer cambio aún sin avisar */
    BOOL _parado, _pausado;
    int _intentos;          /* desde el último cambio */
}

- (instancetype)initConURL:(NSURL *)url aviso:(void (^)(void))aviso {
    if ((self = [super init])) {
        _url = url;
        _aviso = [aviso copy];
        stat(url.fileSystemRepresentation, &_visto);
        [self vigilar];
    }
    return self;
}

- (void)dealloc { if (_fuente) dispatch_source_cancel(_fuente); }

- (void)parar {
    _parado = YES;
    _turno++;
    if (_fuente) dispatch_source_cancel(_fuente);
    _fuente = nil;
}

- (BOOL)vigilar {
    if (_fuente) dispatch_source_cancel(_fuente);
    _fuente = nil;
    int fd = open(_url.fileSystemRepresentation, O_EVTONLY | O_CLOEXEC);
    if (fd < 0) return NO;
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, (uintptr_t)fd,
        DISPATCH_VNODE_WRITE | DISPATCH_VNODE_EXTEND | DISPATCH_VNODE_DELETE | DISPATCH_VNODE_RENAME,
        dispatch_get_main_queue());
    __weak KVVigia *yo = self;
    dispatch_source_set_event_handler(s, ^{ [yo cambio]; });
    dispatch_source_set_cancel_handler(s, ^{ close(fd); });
    dispatch_resume(s);
    _fuente = s;
    return YES;
}

- (void)pausar { _pausado = YES; _turno++; }

- (void)reanudar {
    _pausado = NO;
    _desde = 0;
    stat(_url.fileSystemRepresentation, &_visto);
    [self vigilar];
}

- (void)cambio {
    if (_pausado) return;
    if (_intentos > 0) _intentos = 0, _desde = 0; /* lo escriben ahora: la espera de antes no cuenta */
    if (_desde == 0) _desde = CACurrentMediaTime();
    [self mirarEn:0.15];
}

- (void)reintentarEn:(double)s {
    memset(&_visto, 0, sizeof(_visto));
    if (_desde == 0) _desde = CACurrentMediaTime();
    [self mirarEn:s];
}
- (void)reintentar { [self reintentarEn:0.5]; }
- (void)reintentarMasTarde { [self reintentarEn:MIN(0.5 * (1 << MIN(_intentos++, 6)), 30.0)]; }

- (void)mirarEn:(double)s {
    if (_parado) return;
    NSUInteger t = ++_turno;
    __weak KVVigia *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        KVVigia *y = yo;
        if (y && y->_turno == t) [y mirar];
    });
}

/* ¿Acaba en %%EOF? Un PDF a medio escribir se podría abrir «reparado», con menos páginas. */
static BOOL terminado(const char *ruta, off_t n) {
    char fin[1025] = {0};
    int fd = open(ruta, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NO;
    ssize_t k = pread(fd, fin, 1024, n > 1024 ? n - 1024 : 0);
    close(fd);
    return k > 0 && memmem(fin, (size_t)k, "%%EOF", 5) != NULL;
}

- (void)mirar {
    const char *ruta = _url.fileSystemRepresentation;
    struct stat st;
    double espera = CACurrentMediaTime() - _desde;
    if (stat(ruta, &st) != 0) { /* lo han borrado: quizá para escribirlo de nuevo */
        [self mirarEn:espera < 10.0 ? 0.25 : 2.0];
        return;
    }
    [self vigilar]; /* puede ser otro fichero con el mismo nombre */
    if (st.st_ino == _visto.st_ino && st.st_size == _visto.st_size &&
        st.st_mtimespec.tv_sec == _visto.st_mtimespec.tv_sec &&
        st.st_mtimespec.tv_nsec == _visto.st_mtimespec.tv_nsec) {
        _desde = 0;
        return;
    }
    if (st.st_size == 0 || (espera < 3.0 && !terminado(ruta, st.st_size))) {
        [self mirarEn:0.2];
        return;
    }
    _visto = st;
    _desde = 0;
    _aviso();
}

@end
