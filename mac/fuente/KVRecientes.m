/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVRecientes.h"

/* Las posiciones van sin enseñarse más allá de los cien; los que tienen marcadores, hasta mil. */
static NSString *const Clave = @"posiciones";
enum { VISTOS = 100, POSICIONES = 400, MARCADOS = 1000 };

@implementation KVReciente
- (instancetype)initCon:(NSDictionary *)d ruta:(NSString *)r {
    if (!(self = [super init])) return nil;
    _url = [NSURL fileURLWithPath:r isDirectory:NO];
    _nombre = r.lastPathComponent;
    int p = [d[@"pagina"] intValue], n = [d[@"paginas"] intValue];
    _avance = n > 1 ? fmin(p / (double)(n - 1), 1) : n == 1 ? 1 : -1;
    NSDate *f = d[@"fecha"];
    double hace = -f.timeIntervalSinceNow;
    static NSRelativeDateTimeFormatter *hora;
    if (!hora) {
        hora = [NSRelativeDateTimeFormatter new];
        hora.locale = [NSLocale localeWithLocaleIdentifier:NSBundle.mainBundle.preferredLocalizations.firstObject ?: @"es"];
    }
    NSString *cuando = fabs(hace) < 60 ? L(@"Ahora mismo") : [hora localizedStringForDate:f relativeToDate:NSDate.date];
    _detalle = [NSString stringWithFormat:@"%@ · %@", n > 0 ? [NSString stringWithFormat:L(@"Página %d de %d"), p + 1, n]
                                                            : [NSString stringWithFormat:L(@"Página %@"), @(p + 1).stringValue], cuando];
    return self;
}
@end

@implementation KVRecientes

static NSDictionary *todos(void) { return KVSinGuardar() ? @{} : [NSUserDefaults.standardUserDefaults dictionaryForKey:Clave] ?: @{}; }
static BOOL marcado(NSDictionary *d) { return [d[@"marcadores"] isKindOfClass:NSArray.class] && [d[@"marcadores"] count]; }

static NSNumber *tamano(NSURL *u) {
    NSNumber *n;
    [u removeCachedResourceValueForKey:NSURLFileSizeKey];
    return [u getResourceValue:&n forKey:NSURLFileSizeKey error:NULL] ? n : nil;
}

/* Bajo qué ruta está lo suyo. */
+ (NSString *)clave:(NSURL *)u en:(NSDictionary *)t {
    if ([t[u.path] isKindOfClass:NSDictionary.class]) return u.path;
    NSNumber *n = tamano(u);
    NSString *mejor = nil;
    for (NSString *r in n.longLongValue > 0 ? t : nil) {
        NSDictionary *d = t[r];
        if (![d isKindOfClass:NSDictionary.class] || ![d[@"tamano"] isEqual:n] || ![r.lastPathComponent isEqual:u.lastPathComponent]) continue;
        if (!mejor || [d[@"fecha"] compare:t[mejor][@"fecha"]] == NSOrderedDescending) mejor = r;
    }
    return mejor;
}

+ (NSDictionary *)de:(NSURL *)u {
    if (KVSinGuardar() || !u.path) return nil;
    NSDictionary *t = todos();
    NSString *k = [self clave:u en:t];
    return k ? t[k] : nil;
}

+ (void)apuntar:(NSDictionary *)e de:(NSURL *)u {
    if (KVSinGuardar() || !u.path) return;
    NSMutableDictionary *t = [todos() mutableCopy];
    NSString *k = [self clave:u en:t];
    NSMutableDictionary *d = k ? [t[k] mutableCopy] : [NSMutableDictionary new];
    [d addEntriesFromDictionary:e];
    if (![d[@"marcadores"] count]) [d removeObjectForKey:@"marcadores"];
    [d removeObjectForKey:@"quitado"];
    d[@"fecha"] = NSDate.date;
    NSNumber *n = tamano(u);
    if (n) d[@"tamano"] = n;
    if (k && ![k isEqual:u.path]) {
        [t removeObjectForKey:k];
        [self soltarPortada:k];
    }
    t[u.path] = d;
    [self podar:t];
    [NSUserDefaults.standardUserDefaults setObject:t forKey:Clave];
}

/* Primero se van los que no tienen marcadores: esos no se pierden por abrir otros. */
+ (void)podar:(NSMutableDictionary *)t {
    if (t.count <= POSICIONES) return;
    NSArray *k = [t keysSortedByValueUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        BOOL ma = marcado(a), mb = marcado(b);
        return ma != mb ? (ma ? NSOrderedDescending : NSOrderedAscending) : [a[@"fecha"] compare:b[@"fecha"]];
    }];
    for (NSString *r in k) {
        if (t.count <= (marcado(t[r]) ? MARCADOS : POSICIONES)) break;
        [t removeObjectForKey:r];
        [self soltarPortada:r];
    }
}

+ (void)quitar:(NSURL *)u {
    if (KVSinGuardar()) return;
    NSMutableDictionary *t = [todos() mutableCopy];
    NSDictionary *d = t[u.path];
    [self soltarPortada:u.path];
    if (!d) return;
    if (marcado(d)) {
        NSMutableDictionary *m = [NSMutableDictionary new];
        for (NSString *k in @[@"marcadores", @"fecha", @"tamano"]) if (d[k]) m[k] = d[k];
        m[@"quitado"] = @YES;
        t[u.path] = m;
    } else {
        [t removeObjectForKey:u.path];
    }
    [NSUserDefaults.standardUserDefaults setObject:t forKey:Clave];
    /* el sistema no deja quitar uno: se rehace su lista, que es la del Dock */
    NSDocumentController *c = NSDocumentController.sharedDocumentController;
    NSArray<NSURL *> *v = c.recentDocumentURLs;
    if (![v containsObject:u]) return;
    [c clearRecentDocuments:nil];
    for (NSURL *x in v.reverseObjectEnumerator) if (![x isEqual:u]) [c noteNewRecentDocumentURL:x];
}

+ (void)vaciar {
    if (KVSinGuardar()) return;
    for (NSString *r in todos()) [self quitar:[NSURL fileURLWithPath:r isDirectory:NO]];
    [NSDocumentController.sharedDocumentController clearRecentDocuments:nil];
}

/* Las rutas, la última primero. */
static NSArray<NSString *> *orden(NSDictionary *t) {
    NSMutableArray *v = [NSMutableArray new];
    for (NSString *r in t) {
        NSDictionary *d = t[r];
        if ([d isKindOfClass:NSDictionary.class] && !d[@"quitado"] && [d[@"fecha"] isKindOfClass:NSDate.class]) [v addObject:r];
    }
    return [v sortedArrayUsingComparator:^NSComparisonResult(NSString *a, NSString *b) { return [t[b][@"fecha"] compare:t[a][@"fecha"]]; }];
}

+ (NSArray<NSURL *> *)ultimos:(NSUInteger)n {
    NSMutableArray *u = [NSMutableArray new];
    for (NSString *r in orden(todos())) if (u.count < n) [u addObject:[NSURL fileURLWithPath:r isDirectory:NO]];
    return u;
}

+ (void)leer:(void (^)(NSArray<KVReciente *> *))listo {
    NSDictionary *t = todos();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSArray *v = orden(t);
        NSMutableArray *hay = [NSMutableArray new];
        for (NSString *r in v) {
            if (hay.count == VISTOS) break;
            if (access(r.fileSystemRepresentation, R_OK) == 0) [hay addObject:r];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            NSMutableArray *x = [NSMutableArray new];
            for (NSString *r in hay) [x addObject:[[KVReciente alloc] initCon:t[r] ruta:r]];
            listo(x);
        });
    });
}

/* ---------- portadas ---------- */

+ (NSURL *)sitio:(NSString *)ruta {
    uint64_t h = 1469598103934665603u;
    for (const char *s = ruta.UTF8String; s && *s; s++) h = (h ^ (uint8_t)*s) * 1099511628211u;
    NSURL *a = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    return [a URLByAppendingPathComponent:[NSString stringWithFormat:@"KriptaView/portadas/%016llx.jpg", h] isDirectory:NO];
}

+ (void)soltarPortada:(NSString *)ruta {
    NSURL *s = [self sitio:ruta];
    dispatch_async(KVFondo(), ^{ [NSFileManager.defaultManager removeItemAtURL:s error:NULL]; });
}

+ (void)sinPortada:(NSURL *)u { if (!KVSinGuardar() && u.path) [self soltarPortada:u.path]; }

+ (NSImage *)portadaDe:(NSURL *)u { return [[NSImage alloc] initWithContentsOfURL:[self sitio:u.path]]; }

+ (void)portada:(KVFichero *)f de:(NSURL *)u otra:(BOOL)otra {
    if (KVSinGuardar() || !u.path) return;
    NSURL *s = [self sitio:u.path];
    dispatch_async(KVFondo(), ^{
        if (!otra && [NSFileManager.defaultManager fileExistsAtPath:s.path]) return;
        float a, b;
        kv_doc_tam(f.doc, 0, &a, &b);
        int w = 240, h = (int)fmin(fmax(round(w * b / a), 80), 480);
        NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h bitsPerSample:8 samplesPerPixel:4
            hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w * 4 bitsPerPixel:32];
        kv_pintar p = {.ancho = w, .alto = h, .w = w, .h = h, .pixel = KV_RGBA, .hilos = 2, .prisa = KV_PORTADA};
        if (!r || kv_doc_pintar(f.doc, &p, r.bitmapData, (size_t)w * 4) != 0) return;
        r = [r bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace] ?: r;
        NSData *d = [r representationUsingType:NSBitmapImageFileTypeJPEG properties:@{NSImageCompressionFactor: @.82}];
        [NSFileManager.defaultManager createDirectoryAtURL:s.URLByDeletingLastPathComponent withIntermediateDirectories:YES
            attributes:@{NSFilePosixPermissions: @0700} error:NULL];
        [d writeToURL:s options:NSDataWritingAtomic error:NULL];
    });
}

@end
