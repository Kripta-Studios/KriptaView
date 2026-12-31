/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFichero.h"

#import <ImageIO/ImageIO.h>
#include <TargetConditionals.h>
#include <copyfile.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

#if TARGET_OS_MACCATALYST || TARGET_OS_OSX
#define PERMISO_CREAR NSURLBookmarkCreationWithSecurityScope
#define PERMISO_LEER NSURLBookmarkResolutionWithSecurityScope
#else
#define PERMISO_CREAR 0
#define PERMISO_LEER 0
#endif

static NSFileManager *ficheros(void) { return NSFileManager.defaultManager; }
NSString *KVCompuesta(NSString *s) { return s.precomposedStringWithCanonicalMapping; }

static NSData *permisoPara(NSURL *u) {
    return [u bookmarkDataWithOptions:PERMISO_CREAR includingResourceValuesForKeys:nil relativeToURL:nil error:NULL]
        ?: [u bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:NULL];
}
static NSURL *urlDe(NSData *permiso) {
    if (!permiso) return nil;
    return [NSURL URLByResolvingBookmarkData:permiso options:PERMISO_LEER relativeToURL:nil bookmarkDataIsStale:NULL error:NULL]
        ?: [NSURL URLByResolvingBookmarkData:permiso options:0 relativeToURL:nil bookmarkDataIsStale:NULL error:NULL];
}

/* ==================== Recientes ==================== */

NSNotificationName const KVMarcasHanCambiado = @"KVMarcasHanCambiado";
@implementation KVMarcas
- (instancetype)init {
    if ((self = [super init])) _paginas = [NSIndexSet new];
    return self;
}
static NSRange tramo(int desde, int hasta) { return NSMakeRange((NSUInteger)MAX(0, desde), (NSUInteger)MAX(0, hasta - MAX(0, desde))); }
- (BOOL)hayDe:(int)desde a:(int)hasta { return [self.paginas intersectsIndexesInRange:tramo(desde, hasta)]; }
- (void)alternarDe:(int)desde a:(int)hasta {
    @synchronized (self) {
        NSMutableIndexSet *v = [self.paginas mutableCopy];
        if ([self hayDe:desde a:hasta]) [v removeIndexesInRange:tramo(desde, hasta)];
        else [v addIndex:(NSUInteger)MAX(0, desde)];
        self.paginas = v;
    }
    [NSNotificationCenter.defaultCenter postNotificationName:KVMarcasHanCambiado object:self];
}
- (void)unir:(NSIndexSet *)o {
    @synchronized (self) {
        NSMutableIndexSet *v = [self.paginas mutableCopy];
        [v addIndexes:o];
        self.paginas = v;
    }
}
@end

@implementation KVReciente
- (instancetype)init {
    if ((self = [super init])) {
        _ruta = _nombre = @"";
        _tamano = -1;
        _marcas = [KVMarcas new];
    }
    return self;
}
- (NSString *)clave {
    uint64_t h = 14695981039346656037u;
    for (const char *s = _ruta.UTF8String; s && *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211u;
    return [NSString stringWithFormat:@"%016llx", h];
}
- (float)avance { return _paginas <= 1 ? 1 : (float)_leida / (float)(_paginas - 1); }
- (NSURL *)url { return urlDe(_permiso); }
- (KVReciente *)copia { /* con los mismos marcadores, que los comparten las ventanas */
    KVReciente *x = self.soloMarcas;
    x.permiso = _permiso;
    x.fecha = _fecha;
    x.paginas = _paginas;
    x.pagina = _pagina;
    x.leida = _leida;
    x.giro = _giro;
    x.y = _y;
    x.zoom = _zoom;
    return x;
}
/* El mismo nombre y el mismo tamaño, pero los dos ficheros siguen ahí: no es el mismo que se ha movido. Puede bloquear. */
- (BOOL)esOtroQue:(NSString *)ruta {
    NSURL *u = self.url;
    if (!u) return NO;
    BOOL si = [u startAccessingSecurityScopedResource];
    struct stat a, b;
    BOOL otro = stat(u.fileSystemRepresentation, &a) == 0 && stat(ruta.fileSystemRepresentation, &b) == 0 && (a.st_dev != b.st_dev || a.st_ino != b.st_ino);
    if (si) [u stopAccessingSecurityScopedResource];
    return otro;
}
- (KVReciente *)soloMarcas { /* lo justo para devolverle sus marcadores si se vuelve a abrir */
    KVReciente *x = [KVReciente new];
    x.ruta = _ruta;
    x.nombre = _nombre;
    x.tamano = _tamano;
    x.marcas = self.marcas;
    return x;
}
- (NSDictionary *)aLista {
    NSMutableArray *m = [NSMutableArray new];
    [self.marcas.paginas enumerateIndexesUsingBlock:^(NSUInteger i, BOOL *b) { (void)b; [m addObject:@(i)]; }];
    NSMutableDictionary *d = [@{@"ruta": _ruta, @"nombre": _nombre, @"tamano": @(_tamano), @"fecha": @(_fecha), @"paginas": @(_paginas),
        @"pagina": @(_pagina), @"leida": @(_leida), @"y": @(_y), @"zoom": @(_zoom), @"giro": @(_giro), @"marcas": m} mutableCopy];
    d[@"permiso"] = _permiso;
    return d;
}
+ (KVReciente *)deLista:(NSDictionary *)d {
    if (![d isKindOfClass:NSDictionary.class] || ![d[@"ruta"] isKindOfClass:NSString.class] || ![d[@"nombre"] isKindOfClass:NSString.class]) return nil;
    KVReciente *x = [self new];
    x.ruta = d[@"ruta"];
    x.nombre = d[@"nombre"];
    x.permiso = [d[@"permiso"] isKindOfClass:NSData.class] ? d[@"permiso"] : nil;
    x.tamano = [d[@"tamano"] longLongValue];
    x.fecha = [d[@"fecha"] doubleValue];
    x.paginas = [d[@"paginas"] intValue];
    x.pagina = MAX(0, [d[@"pagina"] intValue]);
    x.leida = MAX(0, [d[@"leida"] ?: d[@"pagina"] intValue]);
    x.y = [d[@"y"] floatValue];
    x.zoom = [d[@"zoom"] floatValue];
    x.giro = [d[@"giro"] intValue];
    NSMutableIndexSet *m = [NSMutableIndexSet new];
    for (NSNumber *n in [d[@"marcas"] isKindOfClass:NSArray.class] ? d[@"marcas"] : @[])
        if ([n isKindOfClass:NSNumber.class] && n.longLongValue >= 0 && n.longLongValue < INT32_MAX) [m addIndex:n.unsignedIntegerValue];
    x.marcas.paginas = m;
    return x;
}
@end

@implementation KVAlmacen {
    NSURL *_carpeta;
    NSMutableArray<KVReciente *> *_lista; /* nil: sin leer. Con @synchronized(self) */
}
/* Se enseñan los TOPE últimos; de los demás solo quedan, sin enseñarse, los marcadores. */
enum { TOPE = 100, TOPE_MARCADOS = 1000 };

+ (KVAlmacen *)comun {
    static KVAlmacen *a;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        a = [[self alloc] initEn:[ficheros() URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject];
    });
    return a;
}
- (instancetype)initEn:(NSURL *)carpeta {
    if ((self = [super init])) _carpeta = carpeta;
    return self;
}
- (NSURL *)fichero { return [_carpeta URLByAppendingPathComponent:@"recientes.plist"]; }
- (NSMutableArray<KVReciente *> *)lista {
    if (_lista) return _lista;
    _lista = [NSMutableArray new];
    NSData *d = [NSData dataWithContentsOfURL:self.fichero];
    id v = d ? [NSPropertyListSerialization propertyListWithData:d options:0 format:NULL error:NULL] : nil;
    for (id q in [v isKindOfClass:NSArray.class] ? v : @[]) {
        KVReciente *x = [KVReciente deLista:q];
        if (x && _lista.count < TOPE_MARCADOS) [_lista addObject:x];
    }
    return _lista;
}
/* Uno nuevo que sustituye al anterior: si se corta a medias, sigue valiendo el de antes. */
- (BOOL)escribir {
    NSMutableArray *v = [NSMutableArray new];
    @synchronized (self) { for (KVReciente *x in self.lista) [v addObject:x.aLista]; }
    [ficheros() createDirectoryAtURL:_carpeta withIntermediateDirectories:YES attributes:nil error:NULL];
    NSData *d = [NSPropertyListSerialization dataWithPropertyList:v format:NSPropertyListBinaryFormat_v1_0 options:0 error:NULL];
    return [d writeToURL:self.fichero options:NSDataWritingAtomic error:NULL];
}
- (NSArray<KVReciente *> *)visibles {
    NSMutableArray *v = [NSMutableArray new];
    @synchronized (self) { for (KVReciente *x in self.lista) if (x.permiso) [v addObject:x]; }
    return v;
}
- (KVReciente *)buscar:(NSString *)ruta nombre:(NSString *)n tamano:(int64_t)t {
    NSMutableArray<KVReciente *> *v = [NSMutableArray new];
    @synchronized (self) {
        for (KVReciente *x in self.lista) if ([x.ruta isEqualToString:ruta]) return x;
        if (t > 0) for (KVReciente *x in self.lista) if (x.tamano == t && [x.nombre isEqualToString:n]) [v addObject:x];
    }
    for (KVReciente *x in v) if (![x esOtroQue:ruta]) return x;
    return nil;
}
- (void)retirar:(NSUInteger)i {
    KVReciente *y = _lista[i];
    if (y.marcas.paginas.count && i < TOPE_MARCADOS) _lista[i] = y.soloMarcas;
    else [_lista removeObjectAtIndex:i];
}
- (void)poner:(KVReciente *)x { /* la primera, y sin repetidas */
    NSMutableArray<KVReciente *> *fuera = [NSMutableArray new], *iguales = [NSMutableArray new];
    NSMutableSet<NSString *> *otros = [NSMutableSet new];
    @synchronized (self) {
        for (KVReciente *y in self.lista) if (y.tamano > 0 && y.tamano == x.tamano && [y.nombre isEqualToString:x.nombre] && ![y.ruta isEqualToString:x.ruta]) [iguales addObject:y];
    }
    for (KVReciente *y in iguales) if ([y esOtroQue:x.ruta]) [otros addObject:y.ruta];
    @synchronized (self) {
        NSMutableArray<KVReciente *> *l = self.lista;
        for (NSUInteger i = l.count; i-- > 0; ) {
            KVReciente *y = l[i];
            if (y == x || [y.ruta isEqualToString:x.ruta]) {
                [l removeObjectAtIndex:i];
            } else if (y.tamano > 0 && y.tamano == x.tamano && [y.nombre isEqualToString:x.nombre] && ![otros containsObject:y.ruta]) {
                if (y.permiso && !x.permiso) { /* se queda la que se puede reabrir, con los mismos marcadores */
                    y.marcas = x.marcas;
                    continue;
                }
                [x.marcas unir:y.marcas.paginas];
                y.marcas = x.marcas;
                [fuera addObject:y];
                [l removeObjectAtIndex:i];
            }
        }
        [l insertObject:x atIndex:0];
        for (NSUInteger i = l.count; i-- > TOPE; ) {
            KVReciente *y = l[i];
            if (y.marcas.paginas.count && !y.permiso && i < TOPE_MARCADOS) continue;
            [fuera addObject:y];
            [self retirar:i];
        }
    }
    for (KVReciente *y in fuera) if (![y.clave isEqualToString:x.clave]) [ficheros() removeItemAtURL:[self miniaturaDe:y] error:NULL];
}
- (void)avisar { dispatch_async(dispatch_get_main_queue(), ^{ if (self.alCambiar) self.alCambiar(); }); }
- (void)apuntar:(KVReciente *)vivo {
    KVReciente *x = vivo.copia; /* la suya sigue cambiando mientras se escribe */
    dispatch_async(KVFicheros(), ^{
        [self poner:x];
        [self escribir];
        [self avisar];
    });
}
- (void)quitar:(KVReciente *)x {
    dispatch_async(KVFicheros(), ^{
        @synchronized (self) {
            for (NSUInteger i = self.lista.count; i-- > 0; ) if ([self->_lista[i].ruta isEqualToString:x.ruta]) [self retirar:i];
        }
        [ficheros() removeItemAtURL:[self miniaturaDe:x] error:NULL];
        [self escribir];
        [self avisar];
    });
}
- (NSURL *)miniaturaDe:(KVReciente *)x {
    return [[_carpeta URLByAppendingPathComponent:@"miniaturas"] URLByAppendingPathComponent:[x.clave stringByAppendingString:@".jpg"]];
}
- (void)hacerMiniatura:(KVDoc *)d de:(KVReciente *)x otra:(BOOL)otra {
    NSURL *u = [self miniaturaDe:x];
    if (!otra && [ficheros() fileExistsAtPath:u.path]) return;
    float w = 0, h = 0;
    kv_doc_tam(d.d, 0, &w, &h);
    CGImageRef im = KVPortada(d, 240, MAX(80, MIN(480, (int)lroundf(240 * h / w))));
    if (!im) return;
    [ficheros() createDirectoryAtURL:u.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:NULL];
    NSMutableData *s = [NSMutableData new];
    CGImageDestinationRef a = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)s, CFSTR("public.jpeg"), 1, NULL);
    if (a) {
        CGImageDestinationAddImage(a, im, (__bridge CFDictionaryRef)@{(id)kCGImageDestinationLossyCompressionQuality: @0.82});
        if (CGImageDestinationFinalize(a)) [s writeToURL:u options:NSDataWritingAtomic error:NULL];
        CFRelease(a);
    }
    CGImageRelease(im);
    [self avisar];
}
@end

/* ==================== Abrir ==================== */

static KVHuella huella(const struct stat *st) {
    return (KVHuella){st->st_size, (int64_t)st->st_mtimespec.tv_sec * 1000000000 + st->st_mtimespec.tv_nsec};
}
KVHuella KVHuellaDe(NSURL *u) {
    struct stat st;
    return stat(u.fileSystemRepresentation, &st) == 0 ? huella(&st) : (KVHuella){-1, 0};
}

@implementation KVApertura {
    BOOL _conPermiso;
}
- (instancetype)initCon:(NSURL *)u {
    if (!(self = [super init])) return nil;
    _conPermiso = [u startAccessingSecurityScopedResource];
    _url = u;
    NSString *n = nil;
    [u getResourceValue:&n forKey:NSURLLocalizedNameKey error:NULL];
    if (!u.pathExtension.length || ![n.pathExtension.lowercaseString isEqualToString:u.pathExtension.lowercaseString]) n = u.lastPathComponent;
    _nombre = n.length ? KVCompuesta(n) : @"PDF";
    return self;
}
- (void)dealloc { if (_conPermiso) [_url stopAccessingSecurityScopedResource]; }

- (kv_err)abrir:(NSMutableData *)clave almacen:(KVAlmacen *)a {
    __block int fd = -1;
    /* quien guarda el fichero (iCloud y otros) lo trae si no está aquí */
    if (_url.isFileURL) [[[NSFileCoordinator alloc] initWithFilePresenter:nil] coordinateReadingItemAtURL:_url options:0 error:NULL
        byAccessor:^(NSURL *u) { fd = open(u.fileSystemRepresentation, O_RDONLY | O_CLOEXEC); }];
    if (fd < 0) {
        if (clave) [clave resetBytesInRange:NSMakeRange(0, clave.length)];
        return KV_E_FICHERO;
    }
    _protegido = clave != nil;
    kv_err e = KV_OK;
    self.doc = [KVDoc abrirFd:fd clave:clave como:nil error:&e];
    close(fd);
    if (!_doc) return e;
    int64_t tam = 0, segundos = 0, nanos = 0;
    kv_doc_fichero(_doc.d, &tam, &segundos, &nanos); /* el que se ha leído: mirado aparte podría ser ya otro */
    _huella = (KVHuella){tam, segundos * 1000000000 + nanos};
    _tamano = tam;
    [self apuntarEn:a];
    return KV_OK;
}
- (KVApertura *)mudadaA:(NSURL *)u doc:(KVDoc *)d almacen:(KVAlmacen *)a {
    KVApertura *n = [[KVApertura alloc] initCon:u];
    n->_doc = d;
    n->_protegido = _protegido;
    n->_huella = KVHuellaDe(u);
    n->_tamano = MAX(0, n->_huella.tam);
    [n apuntarEn:a];
    if ([KVCompuesta(u.path) isEqualToString:KVCompuesta(_url.path)]) {
        n->_entrada.marcas = _entrada.marcas;
    } else { /* la copia empieza con los mismos y va aparte */
        n->_entrada.marcas = [KVMarcas new];
        n->_entrada.marcas.paginas = _entrada.marcas.paginas;
    }
    return n;
}
- (void)tomar:(KVApertura *)o {
    if (_conPermiso) [_url stopAccessingSecurityScopedResource];
    _conPermiso = o->_conPermiso;
    o->_conPermiso = NO;
    _url = o->_url;
    _nombre = o->_nombre;
    _tamano = o->_tamano;
    _doc = o->_doc;
    _entrada = o->_entrada;
    _escribible = o->_escribible;
    _huella = o->_huella;
}
- (void)tocada:(KVHuella)h { _huella = h; }
/* La entrada de recientes: la que hubiera, con su posición, o una nueva. */
- (void)apuntarEn:(KVAlmacen *)a {
    NSNumber *si = nil;
    [_url getResourceValue:&si forKey:NSURLIsWritableKey error:NULL];
    _escribible = _doc.guardable && (si ? si.boolValue : access(_url.fileSystemRepresentation, W_OK) == 0);
    KVReciente *x = [a buscar:KVCompuesta(_url.path) nombre:_nombre tamano:_tamano], *y = [KVReciente new];
    if (x) {
        y.pagina = MIN(x.pagina, _doc.paginas - 1);
        y.leida = MIN(x.leida, _doc.paginas - 1);
        y.y = x.y;
        y.zoom = x.zoom;
        y.giro = x.giro;
        y.marcas = x.marcas;
    }
    y.ruta = KVCompuesta(_url.path);
    y.nombre = _nombre;
    y.tamano = _tamano;
    y.paginas = _doc.paginas;
    y.fecha = NSDate.date.timeIntervalSince1970;
    y.permiso = permisoPara(_url);
    _entrada = y;
}
@end

/* ==================== Poner en su sitio ==================== */

void (^KVAlEscribir)(int64_t);

static BOOL iguales(NSURL *a, NSURL *b) {
    int x = open(a.fileSystemRepresentation, O_RDONLY | O_CLOEXEC), y = open(b.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    enum { TROZO = 1 << 18 };
    uint8_t *p = malloc(TROZO * 2);
    BOOL si = x >= 0 && y >= 0 && p;
    for (off_t o = 0; si; ) {
        ssize_t n = pread(x, p, TROZO, o), m = 0;
        while (n > 0 && m < n) {
            ssize_t k = pread(y, p + TROZO + m, (size_t)(n - m), o + m);
            if (k <= 0) break;
            m += k;
        }
        si = n >= 0 && (n == 0 ? pread(y, p, 1, o) == 0 : m == n && memcmp(p, p + TROZO, (size_t)n) == 0);
        if (n <= 0) break;
        o += n;
    }
    free(p);
    if (x >= 0) close(x);
    if (y >= 0) close(y);
    return si;
}

static BOOL alDisco(NSURL *u) {
    int fd = open(u.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NO;
    BOOL si = fsync(fd) == 0;
    close(fd);
    return si;
}

static BOOL copiar(NSURL *de, NSURL *a) {
    return copyfile(de.fileSystemRepresentation, a.fileSystemRepresentation, NULL, COPYFILE_DATA | COPYFILE_CLONE | COPYFILE_EXCL) == 0 && alDisco(a) && iguales(de, a);
}

/* Lo de dentro de `de`, encima de `a`, que sigue siendo el mismo fichero. */
static BOOL volcar(NSURL *de, NSURL *a, BOOL avisar) {
    int x = open(de.fileSystemRepresentation, O_RDONLY | O_CLOEXEC), y = open(a.fileSystemRepresentation, O_WRONLY | O_CLOEXEC);
    static const size_t TROZO = 1 << 18;
    uint8_t *p = malloc(TROZO);
    struct stat st;
    BOOL si = x >= 0 && y >= 0 && p && fstat(x, &st) == 0;
    off_t o = 0;
    for (ssize_t n; si && (n = pread(x, p, TROZO, o)) != 0; ) {
        if (n < 0) si = NO;
        for (ssize_t k = 0; si && k < n; ) {
            ssize_t m = pwrite(y, p + k, (size_t)(n - k), o + k);
            if (m <= 0) si = NO;
            else k += m;
        }
        o += MAX((ssize_t)0, n);
        if (si && avisar && KVAlEscribir) KVAlEscribir(o);
    }
    si = si && o == st.st_size && ftruncate(y, o) == 0 && fsync(y) == 0; /* leído a medias no se recorta: aún se puede reconocer y acabar */
    free(p);
    if (x >= 0) close(x);
    if (y >= 0) close(y);
    return si && iguales(de, a);
}

NSURL *KVDiario(void) {
    return [[ficheros() URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"pendientes"];
}

static void tirarApunte(NSURL *c) { /* primero «sitio»: sin él, lo demás no vale */
    [ficheros() removeItemAtURL:[c URLByAppendingPathComponent:@"sitio"] error:NULL];
    [ficheros() removeItemAtURL:c error:NULL];
}
static NSArray<NSURL *> *apuntes(NSURL *diario) {
    return [ficheros() contentsOfDirectoryAtURL:diario includingPropertiesForKeys:nil options:0 error:NULL] ?: @[];
}
/* El nombre que tenía el fichero al apuntarlo, sin ir a buscarlo. */
static NSString *nombreEn(NSData *permiso) {
    id s = [NSURL resourceValuesForKeys:@[NSURLNameKey] fromBookmarkData:permiso][NSURLNameKey];
    return [s isKindOfClass:NSString.class] ? KVCompuesta(s) : nil;
}
static BOOL elMismo(NSURL *a, NSURL *b) {
    struct stat x, y;
    if (stat(a.fileSystemRepresentation, &x) == 0 && stat(b.fileSystemRepresentation, &y) == 0) return x.st_dev == y.st_dev && x.st_ino == y.st_ino;
    return [a.URLByStandardizingPath isEqual:b.URLByStandardizingPath];
}
/* Lo que quedó a medias de ese mismo fichero. */
static NSArray<NSURL *> *apuntesDe(NSURL *destino, NSURL *diario) {
    NSMutableArray *v = [NSMutableArray new];
    for (NSURL *c in apuntes(diario)) {
        NSData *permiso = [NSData dataWithContentsOfURL:[c URLByAppendingPathComponent:@"sitio"]];
        NSString *n = permiso ? nombreEn(permiso) : nil;
        if (n && ![n isEqualToString:KVCompuesta(destino.lastPathComponent)]) continue; /* ir a buscar otro puede tardar lo que quiera quien lo guarda */
        NSURL *u = urlDe(permiso);
        if (u && elMismo(u, destino)) [v addObject:c];
    }
    return v;
}
/* `destino` ya está entero: lo que quedara a medias de antes no se tiene que acabar. */
static void olvidarApuntes(NSURL *diario, NSURL *destino) {
    for (NSURL *c in apuntesDe(destino, diario)) tirarApunte(c);
}
/* Escribir a través de quien guarda el fichero. Si no contesta en KVEsperaSitio segundos se deja, y `con` no llega a ejecutarse; una vez
 * empezado, no se corta. */
double KVEsperaSitio = 25;
static void coordinar(NSURL *u, NSFileCoordinatorWritingOptions como, void (^con)(NSURL *)) {
    NSFileCoordinator *k = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
    dispatch_block_t dejarlo = dispatch_block_create(0, ^{ [k cancel]; });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(KVEsperaSitio * NSEC_PER_SEC)), dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), dejarlo);
    [k coordinateWritingItemAtURL:u options:como error:NULL byAccessor:^(NSURL *z) {
        dispatch_block_cancel(dejarlo);
        con(z);
    }];
    dispatch_block_cancel(dejarlo);
}
/* Qué hay ahora donde se estaba escribiendo. A medias: cada byte, de una de las dos versiones y en su sitio, que es lo que
 * deja una escritura cortada o su vuelta atrás. Si no se puede leer entero no se sabe, y no se decide nada. */
typedef enum { HAY_NUEVO, HAY_MEDIAS, HAY_OTRO, HAY_NOSESABE } KVHallado;
static KVHallado mirar(NSURL *hay, NSURL *nuevo, NSURL *antes) {
    enum { TROZO = 1 << 18 };
    int f[3] = {open(hay.fileSystemRepresentation, O_RDONLY | O_CLOEXEC), open(nuevo.fileSystemRepresentation, O_RDONLY | O_CLOEXEC), open(antes.fileSystemRepresentation, O_RDONLY | O_CLOEXEC)};
    struct stat st[3];
    uint8_t *p = malloc(TROZO * 3);
    BOOL bien = p != NULL;
    for (int i = 0; i < 3; i++) bien = bien && f[i] >= 0 && fstat(f[i], &st[i]) == 0;
    BOOL medias = bien && st[0].st_size >= MIN(st[1].st_size, st[2].st_size) && st[0].st_size <= MAX(st[1].st_size, st[2].st_size), igual = medias && st[0].st_size == st[1].st_size;
    for (off_t o = 0; bien && medias && o < st[0].st_size; ) {
        ssize_t n[3] = {0, 0, 0};
        for (int i = 0; i < 3 && bien; i++) for (ssize_t k; n[i] < TROZO && (k = pread(f[i], p + i * TROZO + n[i], (size_t)(TROZO - n[i]), o + n[i])) != 0; n[i] += k) if (k < 0) {
            bien = NO;
            break;
        }
        bien = bien && n[0] > 0;
        for (ssize_t k = 0; bien && medias && k < n[0]; k++) {
            BOOL a = k < n[1] && p[k] == p[TROZO + k];
            igual = igual && a;
            medias = a || (k < n[2] && p[k] == p[2 * TROZO + k]);
        }
        o += n[0];
    }
    free(p);
    for (int i = 0; i < 3; i++) if (f[i] >= 0) close(f[i]);
    return !bien ? HAY_NOSESABE : !medias ? HAY_OTRO : igual ? HAY_NUEVO : HAY_MEDIAS;
}
NSString *KVNombreCon(NSString *base, NSString *cola) {
    while (base.length > 1 && strlen(base.fileSystemRepresentation) + strlen(cola.fileSystemRepresentation) > NAME_MAX)
        base = [base substringToIndex:[base rangeOfComposedCharacterSequenceAtIndex:base.length - 1].location];
    return [base stringByAppendingString:cola];
}
static uint64_t nodoDe(NSURL *u) {
    struct stat st;
    return stat(u.fileSystemRepresentation, &st) == 0 ? st.st_ino : 0;
}
/* Una copia aparte, con el nombre del fichero y «(recuperado)». */
static NSString *rescatar(NSURL *n, NSString *nombre, NSURL *rescate) {
    NSString *base = nombre.stringByDeletingPathExtension.length ? nombre.stringByDeletingPathExtension : @"PDF";
    [ficheros() createDirectoryAtURL:rescate withIntermediateDirectories:YES attributes:nil error:NULL];
    for (int i = 1; i < 100; i++) {
        NSString *s = KVNombreCon(base, [NSString stringWithFormat:i == 1 ? @" (%@).pdf" : @" (%@ %d).pdf", NSLocalizedString(@"recuperado", nil), i]);
        NSURL *u = [rescate URLByAppendingPathComponent:s];
        if ([ficheros() fileExistsAtPath:u.path]) continue;
        if (copiar(n, u)) return s;
        [ficheros() removeItemAtURL:u error:NULL];
        return nil;
    }
    return nil;
}

KVGuardar KVEscribirEncima(NSURL *nuevo, NSURL *destino, NSURL *diario) {
    NSURL *c = [diario URLByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSURL *n = [c URLByAppendingPathComponent:@"nuevo"], *v = [c URLByAppendingPathComponent:@"antes"], *q = [c URLByAppendingPathComponent:@"sitio"];
    int fd = open(destino.fileSystemRepresentation, O_WRONLY | O_CLOEXEC); /* antes de nada, si se puede */
    if (fd < 0) return KVGuardarSinSitio;
    close(fd);
    NSData *permiso = permisoPara(destino);
    BOOL bien = permiso && [ficheros() createDirectoryAtURL:c withIntermediateDirectories:YES attributes:nil error:NULL] && copiar(nuevo, n) && copiar(destino, v)
        && [@(nodoDe(destino)).stringValue writeToURL:[c URLByAppendingPathComponent:@"nodo"] atomically:YES encoding:NSUTF8StringEncoding error:NULL]
        && [permiso writeToURL:q options:NSDataWritingAtomic error:NULL] && alDisco(q); /* con «sitio» apuntado, ya se puede cortar */
    if (bien && !volcar(nuevo, destino, YES)) {
        bien = NO;
        if (!volcar(v, destino, NO)) return KVGuardarCortado; /* ni una ni otra: el diario se queda, y se intentará al arrancar */
    }
    tirarApunte(c);
    if (bien) olvidarApuntes(diario, destino);
    /* deshecho, pero lo que había ya estaba a medias de otra vez */
    return bien ? KVGuardadoBien : apuntesDe(destino, diario).count ? KVGuardarCortado : KVGuardarSinSitio;
}

/* Del más nuevo al más viejo: si hay dos del mismo fichero, vale el último. */
static NSArray<NSURL *> *porFecha(NSArray<NSURL *> *v) {
    int64_t (^cuando)(NSURL *) = ^(NSURL *c) { return KVHuellaDe([c URLByAppendingPathComponent:@"sitio"]).ns; };
    return [v sortedArrayUsingComparator:^(NSURL *a, NSURL *b) { return [@(cuando(b)) compare:@(cuando(a))]; }];
}
int KVAcabarPendientes(NSURL *diario, NSURL *rescate, NSMutableArray<NSString *> *rescatados) {
    int hechos = 0;
    NSMutableArray<NSURL *> *esperan = [NSMutableArray new];
    for (NSURL *c in porFecha(apuntes(diario))) {
        NSURL *n = [c URLByAppendingPathComponent:@"nuevo"], *v = [c URLByAppendingPathComponent:@"antes"], *q = [c URLByAppendingPathComponent:@"sitio"];
        NSData *permiso = [NSData dataWithContentsOfURL:q];
        if (!permiso || ![ficheros() fileExistsAtPath:n.path]) { /* se cortó antes de tocar nada, o ya lo ha acabado uno más nuevo */
            tirarApunte(c);
            continue;
        }
        NSURL *u = urlDe(permiso);
        BOOL otroAntes = NO;
        for (NSURL *x in esperan) otroAntes |= u && elMismo(x, u);
        if (otroAntes) continue; /* primero, el más nuevo */
        BOOL si = [u startAccessingSecurityScopedResource];
        __block KVHallado hay = HAY_NOSESABE;
        if (u) coordinar(u, NSFileCoordinatorWritingForMerging, ^(NSURL *z) {
            hay = mirar(z, n, v);
            /* el de antes, entero y en otro fichero: alguien ha puesto su copia al verlo roto */
            uint64_t nodo = strtoull([NSString stringWithContentsOfURL:[c URLByAppendingPathComponent:@"nodo"] encoding:NSUTF8StringEncoding error:NULL].UTF8String ?: "0", NULL, 10);
            if (hay == HAY_MEDIAS && nodo && nodo != nodoDe(z) && iguales(z, v)) hay = HAY_OTRO;
            if (hay != HAY_MEDIAS) return;
            if (volcar(n, z, NO)) hay = HAY_NUEVO;
            else volcar(v, z, NO); /* al menos, entero; la nueva se vuelve a intentar */
        });
        if (hay == HAY_NUEVO) {
            hechos++;
            tirarApunte(c);
            olvidarApuntes(diario, u);
        }
        if (si) [u stopAccessingSecurityScopedResource];
        if (hay == HAY_NUEVO) continue;
        NSDate *d = nil;
        [q getResourceValue:&d forKey:NSURLContentModificationDateKey error:NULL];
        NSString *s = nil;
        if (hay == HAY_OTRO || d.timeIntervalSinceNow <= -7 * 86400) {
            NSString *nombre = u.lastPathComponent ?: nombreEn(permiso);
            s = rescatar(n, nombre ?: @"PDF", rescate);
        }
        if (s) {
            [rescatados addObject:s];
            tirarApunte(c);
        } else if (u) { /* quien lo guarda no está disponible ahora */
            [esperan addObject:u];
        }
    }
    return hechos;
}

static dispatch_group_t acabando;
static NSMutableArray<NSString *> *rescatados;
static NSArray *porAcabar; /* los nombres de esos ficheros; NSNull si no se sabe */
void KVAcabarAntes(void) {
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        acabando = dispatch_group_create();
        rescatados = [NSMutableArray new];
        NSMutableArray *v = [NSMutableArray new];
        for (NSURL *c in apuntes(KVDiario())) {
            NSData *q = [NSData dataWithContentsOfURL:[c URLByAppendingPathComponent:@"sitio"]];
            if (q) [v addObject:nombreEn(q) ?: (id)NSNull.null];
        }
        porAcabar = v;
        dispatch_group_async(acabando, KVFondo(), ^{ KVAcabarPendientes(KVDiario(), [ficheros() URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject, rescatados); });
    });
}
void KVAcabarAntesDe(NSURL *u) {
    KVAcabarAntes();
    if ([porAcabar containsObject:KVCompuesta(u.lastPathComponent) ?: @""] || [porAcabar containsObject:NSNull.null]) dispatch_group_wait(acabando, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC));
}
void KVRescatados(void (^al)(NSArray<NSString *> *)) {
    KVAcabarAntes();
    dispatch_group_notify(acabando, dispatch_get_main_queue(), ^{
        NSArray *v = [rescatados copy];
        [rescatados removeAllObjects];
        if (v.count) al(v);
    });
}

KVGuardar KVColocar(NSURL *nuevo, NSURL *destino, KVHuella *antes, NSURL *diario) {
    __block KVGuardar r = KVGuardarSinSitio;
    coordinar(destino, NSFileCoordinatorWritingForReplacing, ^(NSURL *u) {
            KVHuella h = KVHuellaDe(u);
            if (antes && h.tam >= 0 && (h.tam != antes->tam || h.ns != antes->ns)) {
                r = KVGuardarCambiado;
                return;
            }
            /* a un fichero de solo lectura se le puede cambiar el sitio por otro, pero no es lo que quiere quien lo puso así */
            if (h.tam >= 0 && access(u.fileSystemRepresentation, W_OK) != 0) return;
            NSError *e = nil;
            NSURL *c = [ficheros() URLForDirectory:NSItemReplacementDirectory inDomain:NSUserDomainMask appropriateForURL:u create:YES error:&e];
            NSURL *t = [c URLByAppendingPathComponent:u.lastPathComponent];
            BOOL copiado = c && copiar(nuevo, t);
            if (copiado && [ficheros() replaceItemAtURL:u withItemAtURL:t backupItemName:nil options:0 resultingItemURL:NULL error:&e]) r = KVGuardadoBien;
            /* si ha fallado cuando ya había apartado el de antes, dice dónde está: puede ser en esa carpeta */
            NSURL *apartado = r == KVGuardadoBien ? nil : e.userInfo[@"NSFileOriginalItemLocationKey"];
            if (apartado && h.tam >= 0 && KVHuellaDe(u).tam < 0) [ficheros() moveItemAtURL:apartado toURL:u error:NULL];
            if (c && (h.tam < 0 || KVHuellaDe(u).tam >= 0)) [ficheros() removeItemAtURL:c error:NULL];
            /* hay sitios que dejan escribir en el fichero y no poner otro en su lugar */
            if (r != KVGuardadoBien && h.tam >= 0 && (copiado || !c)) {
                r = KVEscribirEncima(nuevo, u, diario);
                if (antes) *antes = KVHuellaDe(u); /* aunque se haya deshecho, la fecha es otra, y la hemos cambiado nosotros */
            }
            else if (r == KVGuardadoBien) {
                olvidarApuntes(diario, u);
                if (antes) *antes = KVHuellaDe(u); /* antes de soltarlo: después ya puede ser la de otro */
            }
        });
    return r;
}

/* ==================== Guardar ==================== */

@implementation KVGuardado {
    /* la copia que espera sitio */
    NSURL *_temporal;
    KVEdicion *_edicion;
    KVApertura *_ap;
    KVDoc *_nuevo;
}
- (instancetype)init {
    if ((self = [super init])) {
        _formulario = [KVFormulario new];
        _notas = [KVAnotaciones new];
    }
    return self;
}
- (BOOL)hay { return _formulario.hay || _notas.hay; }

/* El documento con los cambios, en un temporal, y ya abierto. Bloquea. */
static KVDoc *escribir(KVEdicion *e, KVDoc *viejo, NSURL *u, kv_err *err) {
    [ficheros() createDirectoryAtURL:u.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:NULL];
    *err = e.vacia ? kv_doc_copiar(viejo.d, u.fileSystemRepresentation, -1) : [e escribir:viejo.d en:u.path];
    if (*err) return nil;
    int fd = open(u.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    KVDoc *d = fd < 0 ? nil : [KVDoc abrirFd:fd clave:nil como:viejo error:err];
    if (fd >= 0) close(fd);
    if (!d && !*err) *err = KV_E_FICHERO;
    if (d) [KVCapa llevarDe:viejo.d a:d.d]; /* lo encendido y lo apagado no va en el fichero */
    return d;
}
static NSURL *temporal(NSString *nombre) {
    NSURL *c = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[NSString stringWithFormat:@"guardado-%d-%@", getpid(), NSUUID.UUID.UUIDString]];
    return [c URLByAppendingPathComponent:KVNombreFichero(nombre)];
}
NSString *KVNombreFichero(NSString *n) { return [n stringByReplacingOccurrencesOfString:@"/" withString:@":"]; }
static void borrar(NSURL *t) { if (t) [ficheros() removeItemAtURL:t.URLByDeletingLastPathComponent error:NULL]; }

- (void)acabar:(KVGuardar)que error:(kv_err)err {
    _enMarcha = NO;
    if (que != KVGuardadoBien) {
        [_formulario noGuardados];
        [_notas noGuardadas];
    }
    if (_alGuardar) _alGuardar(que, err);
}
/* Ya está en su sitio: pasa a ser el documento abierto. */
- (void)relevar:(KVApertura *)nueva edicion:(KVEdicion *)e ap:(KVApertura *)ap {
    KVDoc *viejo = ap.doc, *d = nueva.doc;
    dispatch_block_t hecho = ^{
        [e guardada];
        [ap tomar:nueva];
        [viejo parar];
        [self acabar:KVGuardadoBien error:KV_OK];
    };
    if (_relevar) _relevar(d, hecho);
    else hecho();
}
- (void)guardar:(KVApertura *)ap almacen:(KVAlmacen *)a aunqueHayaCambiado:(BOOL)si {
    if (_enMarcha) return;
    _enMarcha = YES;
    KVEdicion *e = [[KVEdicion alloc] initConFormulario:_formulario notas:_notas];
    KVDoc *viejo = ap.doc;
    __block KVHuella h = ap.huella;
    NSURL *t = temporal(@"nuevo.pdf"), *destino = ap.url;
    void (^antes)(NSURL *) = _antesDeColocar;
    dispatch_async(KVFondo(), ^{
        kv_err err = KV_OK;
        KVDoc *d = escribir(e, viejo, t, &err);
        if (d && antes) antes(t);
        if (si) h = KVHuellaDe(destino);
        KVGuardar que = d ? KVColocar(t, destino, &h, KVDiario()) : err == KV_E_FICHERO ? KVGuardarSinSitio : KVGuardarNucleo;
        borrar(t);
        KVApertura *nueva = que == KVGuardadoBien ? [ap mudadaA:destino doc:d almacen:a] : nil;
        [nueva tocada:h];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (nueva) [self relevar:nueva edicion:e ap:ap];
            else {
                if (que == KVGuardarSinSitio || que == KVGuardarCortado) [ap tocada:h];
                [self acabar:que error:err];
            }
        });
    });
}
- (void)prepararCopia:(KVApertura *)ap nombre:(NSString *)n lista:(void (^)(NSURL *))lista {
    if (_enMarcha) return;
    _enMarcha = YES;
    KVEdicion *e = [[KVEdicion alloc] initConFormulario:_formulario notas:_notas];
    KVDoc *viejo = ap.doc;
    NSURL *t = temporal(n);
    dispatch_async(KVFondo(), ^{
        kv_err err = KV_OK;
        KVDoc *d = escribir(e, viejo, t, &err);
        if (!d) borrar(t);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (d) {
                self->_temporal = t;
                self->_edicion = e;
                self->_ap = ap;
                self->_nuevo = d;
            } else {
                [self acabar:err == KV_E_FICHERO ? KVGuardarSinSitio : KVGuardarNucleo error:err];
            }
            lista(d ? t : nil);
        });
    });
}
- (void)llevada:(NSURL *)sitio almacen:(KVAlmacen *)a {
    NSURL *t = _temporal;
    KVEdicion *e = _edicion;
    KVApertura *ap = _ap;
    KVDoc *d = _nuevo;
    if (!t) return;
    _temporal = nil;
    _edicion = nil;
    _ap = nil;
    _nuevo = nil;
    if (!sitio) { /* cancelada: todo sigue como estaba, y no es un error */
        borrar(t);
        [_formulario noGuardados];
        [_notas noGuardadas];
        _enMarcha = NO;
        return;
    }
    dispatch_async(KVFondo(), ^{
        KVApertura *nueva = [ap mudadaA:sitio doc:d almacen:a];
        borrar(t);
        dispatch_async(dispatch_get_main_queue(), ^{ [self relevar:nueva edicion:e ap:ap]; });
    });
}
@end
