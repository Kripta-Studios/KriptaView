/* SPDX-License-Identifier: AGPL-3.0-only */
/* Otro programa cambia el PDF mientras se anota: nada de lo hecho se pierde. Con las clases de la aplicación y una ventana
 * que no se llega a enseñar. */
#import "KVDocumento.h"
#import "KVNotas.h"
#import "KVVentana.h"
#import <objc/runtime.h>

/* lo que pone main.m */
void KVTrasPrimerFotograma(void (^hacer)(void)) { (void)hacer; }
void KVPrimerFotogramaListo(void) {}
BOOL KVSaliendo(void) { return NO; }

@class KVFicha;
@interface KVDocumento (Prueba)
- (KVNotas *)notas;
- (void)recargar;
@end
@interface KVNota (Prueba)
+ (instancetype)icono:(int)p x:(float)x y:(float)y ancho:(float)w alto:(float)h texto:(NSString *)t;
+ (instancetype)clase:(kv_nota_clase)c pagina:(int)p color:(int)rgb texto:(NSString *)t;
- (void)medir;
@end
@interface KVNotas (Prueba)
- (void)paso:(NSString *)nombre hacer:(void (^)(void))h;
- (id)anadir:(KVNota *)n;
- (KVFicha *)fichaDe:(KVNota *)n;
- (void)borrar:(KVFicha *)f;
- (void)cambiar:(KVFicha *)f color:(int)c texto:(NSString *)t nombre:(NSString *)n;
@end

static int fallos;
static void comprobar(BOOL bien, const char *caso, const char *que) {
    printf("%s · %s: %s\n", bien ? "bien " : "FALLA", caso, que);
    fallos += !bien;
}

static void girar(double s) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:s]]; }
static BOOL esperar(BOOL (^hecho)(void)) {
    for (int i = 0; i < 500 && !hecho(); i++) girar(0.02);
    return hecho();
}

static void pdf(NSURL *u, int paginas) {
    NSMutableData *d = [NSMutableData new];
    CGDataConsumerRef c = CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)d);
    CGRect r = CGRectMake(0, 0, 612, 792);
    CGContextRef x = CGPDFContextCreate(c, &r, NULL);
    for (int i = 0; i < paginas; i++) {
        CGPDFContextBeginPage(x, NULL);
        CGContextFillRect(x, CGRectMake(100, 100, 50 * (i + 1), 100));
        CGPDFContextEndPage(x);
    }
    CGPDFContextClose(x);
    CGContextRelease(x);
    CGDataConsumerRelease(c);
    [d writeToURL:u atomically:YES];
}

static KVNota *icono(NSString *t) { return [KVNota icono:0 x:100 y:100 ancho:612 alto:792 texto:t]; }
static KVNota *con(kv_nota_clase k) {
    KVNota *n = [KVNota clase:k pagina:0 color:0xE03030 texto:k == KV_NOTA_TEXTO ? @"escrito" : @""];
    if (k == KV_NOTA_TEXTO) n->caja = (kv_rect){50, 300, 200, 330};
    else if (k == KV_NOTA_TRAZO) {
        kv_punto p[] = {{50, 50}, {80, 90}, {140, 60}};
        int m = 3;
        n->grosor = 2;
        n->puntos = [NSData dataWithBytes:p length:sizeof(p)];
        n->tramos = [NSData dataWithBytes:&m length:sizeof(m)];
        [n medir];
    } else {
        kv_cuad q = {{100, 300, 100, 300}, {200, 200, 220, 220}};
        n->cuadros = [NSData dataWithBytes:&q length:sizeof(q)];
        [n medir];
    }
    return n;
}
static void anadir(KVDocumento *d, KVNota *n) { [d.notas paso:@"nota" hacer:^{ [d.notas anadir:n]; }]; }
static int cuantas(KVDocumento *d) {
    kv_edicion e = d.notas.edicion.notas;
    return e.n_nuevas + e.n_notas;
}
static KVNota *con_texto(KVDocumento *d, NSString *t) {
    for (KVNota *n in [d.notas de:0]) if ([n->texto isEqual:t]) return n;
    return nil;
}

static NSURL *sitio(NSString *n) { return [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[NSString stringWithFormat:@"recarga-%d-%@.pdf", getpid(), n]]; }

static KVDocumento *abrir(NSURL *u) {
    KVDocumento *d = [[KVDocumento alloc] initWithContentsOfURL:u ofType:@"com.adobe.pdf" error:NULL];
    if (!d) { printf("no abre %s\n", u.fileSystemRepresentation); exit(2); }
    [d makeWindowControllers];
    [d.ventana.window setContentSize:NSMakeSize(900, 1000)];
    [d.ventana.window.contentView layoutSubtreeIfNeeded];
    girar(0.1);
    return d;
}

static void guardar(KVDocumento *d, void (^luego)(void)) {
    __block BOOL ya = NO;
    [d saveToURL:d.fileURL ofType:@"com.adobe.pdf" forSaveOperation:NSSaveOperation completionHandler:^(NSError *e) {
        comprobar(!e, "guardar", "sin error");
        if (luego) luego(); /* ya se está volviendo a abrir */
        ya = YES;
    }];
    esperar(^{ return ya; });
}

/* `hacer` llega cuando la versión nueva ya se está abriendo, pero todavía se ve la de antes. */
static void durante(const char *caso, int pendientes, void (^hacer)(KVDocumento *d)) {
    NSURL *u = sitio(@"durante");
    pdf(u, 2);
    KVDocumento *d = abrir(u);
    anadir(d, icono(@"la que ya estaba"));
    KVFichero *f = d.fichero;
    guardar(d, nil);
    esperar(^{ return (BOOL)(d.fichero != f && con_texto(d, @"la que ya estaba") != nil); });
    comprobar(cuantas(d) == 0, caso, "empieza sin nada pendiente");
    f = d.fichero;
    girar(0.05);
    pdf(u, 3);
    [d recargar];
    hacer(d);
    girar(0.6);
    comprobar(cuantas(d) == pendientes, caso, "lo hecho sigue pendiente de guardar");
    comprobar(d.fichero == f, caso, "sigue en el documento en el que se hizo");
    comprobar(d.documentEdited, caso, "la ventana dice que hay cambios");
    for (int i = 0; i < pendientes; i++) [d.undoManager undo];
    comprobar(cuantas(d) == 0, caso, "deshacer lo quita");
    for (int i = 0; i < pendientes; i++) [d.undoManager redo];
    comprobar(cuantas(d) == pendientes, caso, "rehacer lo devuelve");
    [d close];
    [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
}

static void sin_nada(void) {
    NSURL *u = sitio(@"nada");
    pdf(u, 2);
    KVDocumento *d = abrir(u);
    pdf(u, 3);
    [d recargar];
    comprobar(esperar(^{ return (BOOL)(d.fichero.paginas == 3); }), "sin cambios", "se ve la versión nueva");
    /* cambia de sitio mientras se abre: vale lo que hay en el nuevo */
    NSURL *w = sitio(@"otro");
    pdf(w, 5);
    pdf(u, 4);
    [d recargar];
    d.fileURL = w;
    comprobar(esperar(^{ return (BOOL)(d.fichero.paginas == 5); }), "cambia de sitio", "se ve lo que hay en el sitio nuevo");
    girar(0.3);
    comprobar(d.fichero.paginas == 5, "cambia de sitio", "y no vuelve lo del anterior");
    [d close];
    [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
    [NSFileManager.defaultManager removeItemAtURL:w error:NULL];
}

/* A una ventana sin enseñar no se le puede poner una hoja: se hace como que la tiene. */
static NSWindow *puesta;
static NSWindow *la_hoja(id yo, SEL s) { return yo == puesta ? nil : puesta; }

/* Mientras se escribe un comentario no se cambia el documento de debajo: al acabar no habría dónde ponerlo. */
static void escribiendo(BOOL a_medias) {
    const char *caso = a_medias ? "se empieza a escribir durante la recarga" : "escribiendo un comentario";
    NSURL *u = sitio(@"escribiendo");
    pdf(u, 2);
    KVDocumento *d = abrir(u);
    KVFichero *f = d.fichero;
    IMP antes = method_setImplementation(class_getInstanceMethod(NSWindow.class, @selector(attachedSheet)), (IMP)la_hoja);
    if (!a_medias) puesta = [NSWindow new];
    pdf(u, 3);
    [d recargar];
    puesta = puesta ?: [NSWindow new];
    girar(0.8);
    comprobar(d.fichero == f, caso, "el documento espera");
    anadir(d, icono(@"escrita"));
    puesta = nil;
    girar(1.2);
    comprobar(d.fichero == f && cuantas(d) == 1, caso, "y lo escrito se conserva");
    method_setImplementation(class_getInstanceMethod(NSWindow.class, @selector(attachedSheet)), antes);
    [d close];
    [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
}

/* Tras guardar se vuelve a abrir lo guardado: lo que se añade entonces sigue pendiente, encima de lo nuevo. */
static void tras_guardar(void) {
    NSURL *u = sitio(@"guardar");
    pdf(u, 2);
    KVDocumento *d = abrir(u);
    KVFichero *f = d.fichero;
    anadir(d, icono(@"primera"));
    guardar(d, ^{ anadir(d, icono(@"segunda")); });
    comprobar(esperar(^{ return (BOOL)(d.fichero != f); }), "tras guardar", "se ve lo guardado");
    comprobar(cuantas(d) == 1 && con_texto(d, @"segunda"), "tras guardar", "la añadida mientras tanto sigue pendiente");
    comprobar(esperar(^{ return (BOOL)(con_texto(d, @"primera") != nil); }), "tras guardar", "y la guardada está en el documento");
    [d.undoManager undo];
    comprobar(cuantas(d) == 0, "tras guardar", "deshacer quita la segunda");
    [d close];
    [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
}

/* Si lo que queda no se puede abrir no se intenta sin parar, y en cuanto se arregla se ve. */
static void ilegible(void) {
    const char *caso = "queda ilegible";
    static int veces;
    Method m = class_getClassMethod(KVFichero.class, @selector(abrir:como:error:));
    IMP antes = method_getImplementation(m);
    method_setImplementation(m, imp_implementationWithBlock(^KVFichero *(Class c, NSURL *u, KVFichero *como, kv_err *e) {
        __atomic_add_fetch(&veces, 1, __ATOMIC_RELAXED); /* en segundo plano */
        return ((KVFichero *(*)(Class, SEL, NSURL *, KVFichero *, kv_err *))antes)(c, @selector(abrir:como:error:), u, como, e);
    }));
    NSURL *u = sitio(@"ilegible");
    pdf(u, 2);
    KVDocumento *d = abrir(u);
    [[@"esto no es nada\n%%EOF\n" dataUsingEncoding:NSUTF8StringEncoding] writeToURL:u atomically:YES];
    veces = 0;
    girar(3);
    int n = veces;
    comprobar(n > 0, caso, "se intenta");
    girar(3);
    comprobar(veces - n <= 2, caso, "cada vez menos");
    comprobar(d.fichero.paginas == 2, caso, "se sigue viendo lo de antes");
    pdf(u, 3);
    comprobar(esperar(^{ return (BOOL)(d.fichero.paginas == 3); }), caso, "arreglado, se ve");
    method_setImplementation(m, antes);
    [d close];
    [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
}

/* Justo mientras se abre hay otra cosa en el fichero, y luego vuelve lo de antes con su fecha: no puede pasar por lo abierto. */
static void otro_al_abrir(BOOL anotando) {
    const char *caso = anotando ? "otro contenido al abrir, y se anota" : "otro contenido al abrir";
    static int veces;
    veces = 0;
    NSURL *u = sitio(@"instante"), *w = sitio(@"intruso");
    pdf(u, 2);
    pdf(w, 3);
    NSData *bueno = [NSData dataWithContentsOfURL:u], *otro = [NSData dataWithContentsOfURL:w];
    NSDate *vieja = [NSDate dateWithTimeIntervalSince1970:1000000000];
    [NSFileManager.defaultManager setAttributes:@{NSFileModificationDate: vieja} ofItemAtPath:u.path error:NULL];
    Method m = class_getClassMethod(KVFichero.class, @selector(abrir:clave:como:error:));
    IMP antes = method_getImplementation(m);
    method_setImplementation(m, imp_implementationWithBlock(^KVFichero *(Class c, NSURL *x, const char *clave, KVFichero *como, kv_err *e) {
        BOOL primera = __atomic_fetch_add(&veces, 1, __ATOMIC_RELAXED) == 0;
        if (primera) [otro writeToURL:x options:0 error:NULL];
        KVFichero *f = ((KVFichero *(*)(Class, SEL, NSURL *, const char *, KVFichero *, kv_err *))antes)(c, @selector(abrir:clave:como:error:), x, clave, como, e);
        if (primera) {
            [bueno writeToURL:x options:0 error:NULL];
            [NSFileManager.defaultManager setAttributes:@{NSFileModificationDate: vieja} ofItemAtPath:x.path error:NULL];
        }
        return f;
    }));
    KVDocumento *d = [[KVDocumento alloc] initWithContentsOfURL:u ofType:@"com.adobe.pdf" error:NULL];
    comprobar(d.fichero.paginas == 3, caso, "se abre lo que había en ese instante");
    [d makeWindowControllers];
    comprobar(fabs([d.fileModificationDate timeIntervalSinceDate:vieja]) > 1, caso, "la fecha es la de lo que se abrió");
    if (anotando) {
        anadir(d, icono(@"mía"));
        girar(1.2);
        comprobar(d.fichero.paginas == 3 && cuantas(d) == 1, caso, "lo escrito no se pierde");
        comprobar(fabs([d.fileModificationDate timeIntervalSinceDate:vieja]) > 1, caso, "y al guardar se sabrá que es otro");
    } else {
        comprobar(esperar(^{ return (BOOL)(d.fichero.paginas == 2); }), caso, "enseguida se ve lo que hay");
        girar(1.2);
        comprobar(veces == 2 && fabs([d.fileModificationDate timeIntervalSinceDate:vieja]) < 0.01, caso, "y no se vuelve a abrir más");
    }
    method_setImplementation(m, antes);
    [d close];
    [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
    [NSFileManager.defaultManager removeItemAtURL:w error:NULL];
}

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        setenv("KV_GUION", "recarga", 1); /* no guarda recientes ni ajustes */
        NSApplication.sharedApplication.activationPolicy = NSApplicationActivationPolicyProhibited;
        (void)[KVControlador new];
        durante("una nota", 1, ^(KVDocumento *d) { anadir(d, icono(@"nueva")); });
        durante("subrayado, dibujo y texto", 3, ^(KVDocumento *d) {
            anadir(d, con(KV_NOTA_SUBRAYADO));
            anadir(d, con(KV_NOTA_TRAZO));
            anadir(d, con(KV_NOTA_TEXTO));
        });
        durante("borrar una", 1, ^(KVDocumento *d) { [d.notas borrar:[d.notas fichaDe:con_texto(d, @"la que ya estaba")]]; });
        durante("cambiar su comentario", 1, ^(KVDocumento *d) {
            [d.notas cambiar:[d.notas fichaDe:con_texto(d, @"la que ya estaba")] color:0xE03030 texto:@"otro" nombre:@"Editar"];
        });
        sin_nada();
        escribiendo(NO);
        escribiendo(YES);
        tras_guardar();
        ilegible();
        otro_al_abrir(NO);
        otro_al_abrir(YES);
        printf(fallos ? "%d fallos\n" : "todo bien\n", fallos);
    }
    return fallos != 0;
}
