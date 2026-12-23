/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVDocumento.h"
#import "KVBienvenida.h"
#import "KVImpresion.h"
#import "KVVentana.h"

static NSString *const KVPosiciones = @"posiciones";
enum { MAX_POSICIONES = 400 };

@implementation KVControlador

- (NSString *)typeForContentsOfURL:(NSURL *)u error:(NSError **)e { (void)u; (void)e; return @"com.adobe.pdf"; }
- (NSArray *)documentClassNames { return @[@"KVDocumento"]; }
- (Class)documentClassForType:(NSString *)t { (void)t; return KVDocumento.class; }
- (void)noteNewRecentDocumentURL:(NSURL *)u { if (!KVEnPrueba()) [super noteNewRecentDocumentURL:u]; }

@end

@implementation KVDocumento {
    KVVigia *_vigia;
    BOOL _recargando;
}

+ (BOOL)autosavesInPlace { return NO; }
+ (BOOL)canConcurrentlyReadDocumentsOfType:(NSString *)t { (void)t; return YES; }
+ (NSArray *)readableTypes { return @[@"com.adobe.pdf"]; }
+ (NSArray *)writableTypes { return @[]; }
- (BOOL)isDocumentEdited { return NO; }

static NSError *errorDe(kv_err e, NSURL *u) {
    NSString *por = e == KV_E_FICHERO ? L(@"No se puede leer el fichero.")
                  : e == KV_E_MEMORIA ? L(@"No hay memoria suficiente.")
                  : L(@"No es un PDF o está demasiado dañado.");
    return [NSError errorWithDomain:@"KriptaView" code:e userInfo:@{
        NSLocalizedDescriptionKey: [NSString stringWithFormat:L(@"No se ha podido abrir «%@»."), u.lastPathComponent],
        NSLocalizedRecoverySuggestionErrorKey: por,
    }];
}

- (BOOL)readFromURL:(NSURL *)u ofType:(NSString *)t error:(NSError **)err { /* fuera del hilo principal */
    (void)t;
    kv_err e;
    _fichero = [KVFichero abrir:u clave:NULL error:&e];
    KVMarca("documento abierto");
    if (_fichero || e == KV_E_CONTRASENA) return YES; /* la contraseña la pide la ventana */
    if (err) *err = errorDe(e, u);
    return NO;
}

- (void)makeWindowControllers {
    KVVentana *v = [KVVentana new];
    [self addWindowController:v];
    [v prepararPara:self];
    if (_fichero) [v.visor ponerFichero:_fichero estado:self.posicionGuardada];
    [self vigilar];
}

- (void)showWindows {
    KVQuitarBienvenida();
    if (KVEnPrueba()) [self.ventana.window orderBack:nil];
    else [super showWindows];
    KVMarca("ventana en pantalla");
}

- (KVVentana *)ventana { return self.windowControllers.firstObject; }

- (void)desbloquear:(NSString *)clave listo:(void (^)(BOOL))listo {
    NSURL *u = self.fileURL;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const char *c = clave.UTF8String;
        KVFichero *f = [KVFichero abrir:u clave:c ?: "" error:NULL];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (f) {
                BOOL otra = self->_fichero != nil;
                self->_fichero = f;
                if (otra) [self.ventana.visor recargar:f];
                else [self.ventana.visor ponerFichero:f estado:self.posicionGuardada];
                [self.ventana documentoListo:otra];
            }
            listo(f != nil);
        });
    });
}

- (void)close {
    [self guardarPosicion];
    [_vigia parar];
    _vigia = nil;
    [super close];
    _fichero = nil;
}

/* ---------- recarga ---------- */

- (void)setFileURL:(NSURL *)u {
    BOOL otra = ![u isEqual:self.fileURL];
    [super setFileURL:u];
    if (otra && _vigia) dispatch_async(dispatch_get_main_queue(), ^{ [self vigilar]; });
}

- (void)vigilar {
    [_vigia parar];
    __weak KVDocumento *yo = self;
    _vigia = self.fileURL ? [[KVVigia alloc] initConURL:self.fileURL aviso:^{ [yo recargar]; }] : nil;
}

- (void)recargar {
    if (_recargando) { [_vigia reintentar]; return; }
    if (!_fichero) return;
    _recargando = YES;
    NSURL *u = self.fileURL;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        kv_err e;
        KVFichero *f = [KVFichero abrir:u clave:NULL error:&e];
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_recargando = NO;
            if (!self->_vigia) return; /* cerrado entre tanto */
            if (f) {
                self->_fichero = f;
                [self.ventana.visor recargar:f];
                [self.ventana documentoListo:YES];
            } else if (e == KV_E_CONTRASENA) {
                [self.ventana pedirClave];
            } else {
                [self->_vigia reintentar]; /* a medio escribir: se sigue viendo el anterior */
            }
        });
    });
}

/* ---------- última posición ---------- */

- (NSDictionary *)posicionGuardada {
    if (KVSinGuardar() || !self.fileURL.path) return nil;
    NSDictionary *d = [NSUserDefaults.standardUserDefaults dictionaryForKey:KVPosiciones][self.fileURL.path];
    return [d isKindOfClass:NSDictionary.class] ? d : nil;
}

- (void)guardarPosicion {
    NSMutableDictionary *e = [self.ventana.estado mutableCopy];
    NSString *ruta = self.fileURL.path;
    if (!e || !ruta || KVSinGuardar()) return;
    e[@"fecha"] = NSDate.date;
    NSUserDefaults *u = NSUserDefaults.standardUserDefaults;
    NSMutableDictionary *t = [[u dictionaryForKey:KVPosiciones] mutableCopy] ?: [NSMutableDictionary new];
    t[ruta] = e;
    if (t.count > MAX_POSICIONES) {
        NSArray *k = [t keysSortedByValueUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) { return [a[@"fecha"] compare:b[@"fecha"]]; }];
        [t removeObjectsForKeys:[k subarrayWithRange:NSMakeRange(0, t.count - MAX_POSICIONES)]];
    }
    [u setObject:t forKey:KVPosiciones];
}

/* ---------- impresión ---------- */

- (NSPrintOperation *)printOperationWithSettings:(NSDictionary *)ajustes error:(NSError **)err {
    if (!_fichero) {
        if (err) *err = [NSError errorWithDomain:NSCocoaErrorDomain code:NSUserCancelledError userInfo:nil];
        return nil;
    }
    NSPrintInfo *i = [self.printInfo copy];
    [i.dictionary addEntriesFromDictionary:ajustes ?: @{}];
    return [KVImpresion operacionDe:_fichero info:i titulo:self.displayName pagina:self.ventana.visor.pagina];
}

@end
