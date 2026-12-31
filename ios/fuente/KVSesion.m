/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVSesion.h"
#include <CommonCrypto/CommonDigest.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static NSFileManager *ficheros(void) { return NSFileManager.defaultManager; }

dispatch_queue_t KVColaSesiones(void) {
    static dispatch_queue_t c;
    static dispatch_once_t una;
    dispatch_once(&una, ^{ c = dispatch_queue_create("KVColaSesiones", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0)); });
    return c;
}
NSURL *KVSesiones(void) {
    static NSURL *c;
    static dispatch_once_t una;
    dispatch_once(&una, ^{
        c = [[ficheros() URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"sesiones"];
        [ficheros() createDirectoryAtURL:c withIntermediateDirectories:YES attributes:nil error:NULL];
        [c setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:NULL]; /* lo escrito en un documento no sale del teléfono */
    });
    return c;
}
static NSURL *suya(NSString *n) { return [KVSesiones() URLByAppendingPathComponent:n.lastPathComponent]; }
static NSURL *guardando(NSString *n) { return [suya(n) URLByAppendingPathExtension:@"guardando"]; }

static BOOL escribir(NSDictionary *x, NSURL *u) {
    NSData *q = [NSPropertyListSerialization dataWithPropertyList:x format:NSPropertyListBinaryFormat_v1_0 options:0 error:NULL];
    /* con lo escrito en el documento dentro: cifrado por el sistema mientras el teléfono está bloqueado */
    return [q writeToURL:u options:NSDataWritingAtomic | NSDataWritingFileProtectionCompleteUnlessOpen error:NULL];
}
static NSDictionary *leer(NSURL *u) {
    NSData *q = [NSData dataWithContentsOfURL:u];
    id x = q ? [NSPropertyListSerialization propertyListWithData:q options:0 format:NULL error:NULL] : nil;
    return [x isKindOfClass:NSDictionary.class] ? x : nil;
}
static NSArray *lista(NSDictionary *s, NSString *k) { return [s[k] isKindOfClass:NSArray.class] ? s[k] : @[]; }
static void borrar(NSString *n) {
    [ficheros() removeItemAtURL:suya(n) error:NULL];
    [ficheros() removeItemAtURL:guardando(n) error:NULL];
}

NSDictionary *KVSesionDe(KVApertura *ap, KVGuardado *g) {
    if (!g.hay && !g.notas.borrador && !g.enMarcha) return nil;
    return @{@"ruta": KVCompuesta(ap.url.path) ?: @"", @"nombre": ap.nombre, @"tamano": @(ap.huella.tam), @"ns": @(ap.huella.ns), @"campos": [g.formulario aLista], @"notas": [g.notas aLista]};
}
void KVSesionEscribir(NSString *n, NSDictionary *s) {
    dispatch_async(KVColaSesiones(), ^{
        if (s) escribir(s, suya(n));
        else borrar(n);
    });
}
void KVSesionPasar(NSString *n, NSDictionary *s, NSString *de) {
    dispatch_async(KVColaSesiones(), ^{
        if (!s || escribir(s, suya(n))) borrar(de);
    });
}
void KVSesionNoSeGuarda(NSString *n) { dispatch_async(KVColaSesiones(), ^{ [ficheros() removeItemAtURL:guardando(n) error:NULL]; }); }

/* Resumen de lo que hay en un fichero; nil si no se ha podido leer entero. */
static NSData *resumen(NSURL *u, int64_t *tam) {
    int fd = open(u.fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
    enum { TROZO = 1 << 18 };
    uint8_t *p = malloc(TROZO);
    ssize_t n = -1;
    CC_SHA256_CTX c;
    CC_SHA256_Init(&c);
    *tam = 0;
    if (fd >= 0 && p) while ((n = read(fd, p, TROZO)) > 0) {
        CC_SHA256_Update(&c, p, (CC_LONG)n);
        *tam += n;
    }
    free(p);
    if (fd >= 0) close(fd);
    NSMutableData *r = [NSMutableData dataWithLength:CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(r.mutableBytes, &c);
    return n == 0 ? r : nil;
}
void KVSesionGuardando(NSString *n, NSDictionary *s, NSURL *nuevo) {
    int64_t t = 0;
    NSData *r = s ? resumen(nuevo, &t) : nil;
    if (!r) return;
    NSDictionary *x = @{@"tamano": @(t), @"resumen": r, @"campos": lista(s, @"campos"), @"notas": lista(s, @"notas")};
    dispatch_sync(KVColaSesiones(), ^{ escribir(x, guardando(n)); });
}
NSString *KVSesionNombre(id n) {
    id s = [n isKindOfClass:NSString.class] && [n length] ? leer(suya(n))[@"nombre"] : nil;
    return [s isKindOfClass:NSString.class] ? s : nil;
}
NSString *KVSesionRuta(id n) {
    id s = [n isKindOfClass:NSString.class] && [n length] ? leer(suya(n))[@"ruta"] : nil;
    return [s isKindOfClass:NSString.class] ? s : nil;
}
void KVSesionesLimpiar(NSSet<NSString *> *salvo) {
    for (NSURL *u in [ficheros() contentsOfDirectoryAtURL:KVSesiones() includingPropertiesForKeys:@[NSURLContentModificationDateKey] options:0 error:NULL]) {
        NSDate *d = nil;
        if ([salvo containsObject:u.lastPathComponent.stringByDeletingPathExtension]) continue;
        if ([u getResourceValue:&d forKey:NSURLContentModificationDateKey error:NULL] && d.timeIntervalSinceNow < -30 * 86400) [ficheros() removeItemAtURL:u error:NULL];
    }
}

/* ==================== Recuperar ==================== */

static BOOL esCampo(id x) { return [x isKindOfClass:NSArray.class] && [x count] == 5 && [x[0] isKindOfClass:NSString.class] && [x[4] isKindOfClass:NSString.class]; }
static BOOL esNota(id x) { return [x isKindOfClass:NSArray.class] && [x count] == 4 && [x[3] isKindOfClass:NSString.class]; }
static BOOL iguales(kv_rect a, kv_rect b) { return fabsf(a.x0 - b.x0) + fabsf(a.y0 - b.y0) + fabsf(a.x1 - b.x1) + fabsf(a.y1 - b.y1) < 1; }

/* Lo mismo dibujado, aunque al escribirlo se redondeara (kv_cuad y kv_punto son todo float). */
static BOOL cerca(NSData *a, NSData *b) {
    if (a.length != b.length) return NO;
    const float *x = a.bytes, *y = b.bytes;
    for (NSUInteger i = 0; i < a.length / sizeof(float); i++) if (fabsf(x[i] - y[i]) > 0.1f) return NO;
    return YES;
}
/* La caja, solo si no hay otra cosa: al escribir una raya se le deja aire alrededor. */
static BOOL mismaForma(KVNota *a, KVNota *b) { return a.clase == b.clase && cerca(a.cuadros, b.cuadros) && cerca(a.puntos, b.puntos) && (a.cuadros.length || a.puntos.length || iguales(a.caja, b.caja)); }
/* Las palabras: los tabuladores y los saltos de línea se escriben a la manera del PDF. */
static NSString *palabras(NSString *s) {
    NSMutableArray *v = [NSMutableArray new];
    for (NSString *x in [s ?: @"" componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]) if (x.length) [v addObject:x];
    return [v componentsJoinedByString:@" "];
}
static BOOL dicenLoMismo(KVNota *a, KVNota *b) { return a.color == b.color && [palabras(a.texto) isEqualToString:palabras(b.texto)]; }
static double fecha(NSString *n) {
    NSDate *d = nil;
    [suya(n) getResourceValue:&d forKey:NSURLContentModificationDateKey error:NULL];
    return d.timeIntervalSince1970;
}

@implementation KVRecuperable

/* Por la ruta o, si ha cambiado (pasa al actualizar la aplicación, con lo que está en su carpeta), por el nombre y la huella. */
static BOOL conHuella(NSDictionary *s, KVApertura *ap) { return [s[@"tamano"] isEqual:@(ap.huella.tam)] && [s[@"ns"] isEqual:@(ap.huella.ns)]; }
static BOOL esDe(NSDictionary *s, KVApertura *ap) { return [s[@"ruta"] isEqual:KVCompuesta(ap.url.path)] || ([s[@"nombre"] isEqual:ap.nombre] && conHuella(s, ap)); }

+ (NSArray<KVRecuperable *> *)para:(KVApertura *)ap propia:(NSString *)propia salvo:(NSSet<NSString *> *)salvo {
    NSMutableArray *v = [NSMutableArray new];
    dispatch_sync(KVColaSesiones(), ^{}); /* lo que se estuviera escribiendo */
    NSArray *todas = [[ficheros() contentsOfDirectoryAtPath:KVSesiones().path error:NULL] sortedArrayUsingComparator:^(NSString *a, NSString *b) { return [@(fecha(b)) compare:@(fecha(a))]; }];
    for (NSString *n in todas) {
        BOOL mia = [n isEqualToString:propia];
        if (n.pathExtension.length || (!mia && [salvo containsObject:n])) continue;
        NSDictionary *s = leer(suya(n));
        if (!s || !(mia || esDe(s, ap))) continue;
        KVRecuperable *r = [self new];
        r->_fichero = n;
        r->_campos = lista(s, @"campos");
        r->_notas = lista(s, @"notas");
        r->_perdidos = @[];
        if (!conHuella(s, ap)) {
            NSDictionary *g = leer(guardando(n));
            int64_t t = 0;
            if (g && [g[@"tamano"] isEqual:@(ap.huella.tam)] && [g[@"resumen"] isEqual:resumen(ap.url, &t)]) {
                [r quitar:g];
                [r ajustar:ap.doc.d];
            } else {
                r->_cambiado = YES;
            }
        }
        if (r->_campos.count || r->_notas.count || r->_perdidos.count) [v addObject:r];
        else dispatch_sync(KVColaSesiones(), ^{ borrar(n); });
    }
    return v;
}
/* El documento ya lleva dentro lo de `g`: queda lo que se cambiara después. */
- (void)quitar:(NSDictionary *)g {
    NSMutableDictionary *c = [NSMutableDictionary new], *m = [NSMutableDictionary new];
    for (id x in lista(g, @"campos")) if (esCampo(x)) c[x[0]] = x;
    for (id x in lista(g, @"notas")) if (esNota(x)) m[x[3]] = x;
    NSMutableArray *campos = [NSMutableArray new], *notas = [NSMutableArray new];
    for (id x in _campos) if (esCampo(x) && ![c[x[0]] isEqual:x]) [campos addObject:x];
    for (id x in _notas) {
        if (!esNota(x)) continue;
        NSArray *y = m[x[3]];
        [m removeObjectForKey:x[3]];
        if (!y) [notas addObject:x];
        else if (![y[2] isEqual:x[2]]) [notas addObject:@[@0, y[2], x[2], x[3]]];
    }
    for (NSArray *y in m.allValues) [notas addObject:@[@0, y[2], y[1], y[3]]]; /* se deshizo mientras se guardaba */
    _campos = campos;
    _notas = notas;
}
- (void)ajustar:(kv_doc *)d {
    int n = kv_doc_paginas(d);
    NSMutableArray<NSString *> *perdidos = [NSMutableArray new];
    /* campos */
    NSMutableDictionary<NSString *, NSArray *> *faltan = [NSMutableDictionary new];
    for (id x in _campos) if (esCampo(x)) faltan[x[0]] = x;
    NSMutableArray *campos = [NSMutableArray new];
    for (int p = 0; p < n && faltan.count; p++) @autoreleasepool {
        for (KVCampo *c in [KVCampo leer:d pagina:p]) {
            NSArray *x = c.nombre.length ? faltan[c.nombre] : nil; /* sin nombre no hay cómo saber si es el mismo */
            if (!x || !c.rellenable || c.marcable != [x[2] boolValue]) continue;
            NSString *s = x[4];
            if (c.marcable ? ![c.valor isEqualToString:s] : c.c->tipo != KV_CAMPO_TEXTO && !c.escribible && ![c.opciones containsObject:s]) continue;
            [faltan removeObjectForKey:c.nombre];
            BOOL ya = c.marcable ? (BOOL)c.c->marcado == [x[3] boolValue] : [c.valor isEqualToString:s];
            if (!ya) [campos addObject:@[c.nombre, @(c.c->id), x[2], x[3], s]];
        }
    }
    for (NSString *k in faltan) {
        [perdidos addObject:KVDecirCampo(k, [faltan[k][2] boolValue], faltan[k][4])];
    }
    /* notas */
    NSMutableArray *notas = [NSMutableArray new];
    for (id x in _notas) @autoreleasepool {
        KVNota *antes = esNota(x) ? [KVNota deLista:x[1]] : nil, *ahora = esNota(x) ? [KVNota deLista:x[2]] : nil, *q = nil;
        if (!antes && !ahora) continue;
        int p = (antes ?: ahora).pagina;
        NSArray<KVNota *> *hay = p >= 0 && p < n ? [KVNota leer:d pagina:p] : @[];
        if (antes) for (KVNota *z in hay) {
            if (!z.cambiable || !mismaForma(z, antes)) continue;
            if (!q || z.num == antes.num) q = z;
        }
        if (q) {
            if (ahora && mismaForma(q, ahora) && dicenLoMismo(q, ahora)) continue;
            NSMutableDictionary *t = [[ahora aLista] mutableCopy];
            t[@"num"] = @(q.num);
            [notas addObject:@[@(q.num), [q aLista], t ?: @NO, x[3]]];
            continue;
        }
        if (!ahora) continue; /* había que borrarla, y ya no está */
        BOOL ya = NO;
        for (KVNota *z in hay) ya |= mismaForma(z, ahora) && dicenLoMismo(z, ahora);
        if (ya) continue;
        if (ahora.completa && p >= 0 && p < n) {
            NSMutableDictionary *t = [[ahora aLista] mutableCopy];
            t[@"num"] = @0;
            [notas addObject:@[@0, @NO, t, x[3]]];
        } else {
            [perdidos addObject:ahora.texto ?: @""];
        }
    }
    _campos = campos;
    _notas = notas;
    _perdidos = [_perdidos arrayByAddingObjectsFromArray:perdidos];
}
@end
