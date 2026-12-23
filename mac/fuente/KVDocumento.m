/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVDocumento.h"
#import "KVBienvenida.h"
#import "KVFormulario.h"
#import "KVImpresion.h"
#import "KVVentana.h"

static NSString *const KVPosiciones = @"posiciones";
enum { MAX_POSICIONES = 400 };

@implementation KVControlador

- (NSString *)typeForContentsOfURL:(NSURL *)u error:(NSError **)e { (void)u; (void)e; return @"com.adobe.pdf"; }
- (NSArray *)documentClassNames { return @[@"KVDocumento"]; }
- (Class)documentClassForType:(NSString *)t { (void)t; return KVDocumento.class; }
/* La ventana se hace mientras el fichero se lee en otro hilo. */
- (void)openDocumentWithContentsOfURL:(NSURL *)u display:(BOOL)si completionHandler:(void (^)(NSDocument *, BOOL, NSError *))fin {
    [super openDocumentWithContentsOfURL:u display:si completionHandler:fin];
    if (si && ![self documentForURL:u]) [KVVentana adelantar];
}
- (void)noteNewRecentDocumentURL:(NSURL *)u { if (!KVEnPrueba()) [super noteNewRecentDocumentURL:u]; }

@end

void KVAbrir(NSURL *u) {
    [NSDocumentController.sharedDocumentController openDocumentWithContentsOfURL:u display:YES
        completionHandler:^(NSDocument *d, BOOL ya, NSError *e) { if (e) [NSApp presentError:e]; }];
}

@implementation KVDocumento {
    KVVigia *_vigia;
    BOOL _recargando;
    NSArray<KVCambio *> *_guardando; /* los cambios que se están escribiendo */
    NSMutableIndexSet *_marcadores;
    KVFichero *_paraImprimir;        /* una copia con lo que aún no se ha guardado */
}

+ (BOOL)autosavesInPlace { return NO; }
+ (BOOL)canConcurrentlyReadDocumentsOfType:(NSString *)t { (void)t; return YES; }
+ (NSArray *)readableTypes { return @[@"com.adobe.pdf"]; }
+ (NSArray *)writableTypes { return @[@"com.adobe.pdf"]; }
- (NSString *)fileNameExtensionForType:(NSString *)t saveOperation:(NSSaveOperationType)o { (void)t; (void)o; return @"pdf"; }

- (KVFormulario *)formulario { return self.ventana.visor.lienzo.formulario; }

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
    KVMarca("a por la ventana");
    KVVentana *v = [KVVentana nueva];
    KVMarca("KVVentana");
    [self addWindowController:v];
    [v prepararPara:self];
    if (_fichero) [v.visor ponerFichero:_fichero estado:self.posicionGuardada];
    KVMarca("fichero puesto");
    [self vigilar];
}

- (void)showWindows { [self.ventana ensenar]; }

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

/* ---------- guardar ---------- */

- (BOOL)validateUserInterfaceItem:(id<NSValidatedUserInterfaceItem>)i {
    if (i.action == @selector(saveDocument:) || i.action == @selector(revertDocumentToSaved:)) return self.documentEdited;
    if (i.action == @selector(saveDocumentAs:)) return _fichero != nil;
    return [super validateUserInterfaceItem:i];
}

- (BOOL)canAsynchronouslyWriteToURL:(NSURL *)u ofType:(NSString *)t forSaveOperation:(NSSaveOperationType)o { return YES; }

- (void)saveToURL:(NSURL *)u ofType:(NSString *)t forSaveOperation:(NSSaveOperationType)o completionHandler:(void (^)(NSError *))fin {
    [_vigia pausar];
    [super saveToURL:u ofType:t forSaveOperation:o completionHandler:^(NSError *e) {
        NSArray *v = self->_guardando;
        self->_guardando = nil;
        [self->_vigia reanudar];
        /* se vuelve a abrir para que dibujo, texto y búsqueda sean los de lo guardado */
        if (!e && v.count && (o == NSSaveOperation || o == NSSaveAsOperation)) [self recargarCon:v];
        fin(e);
    }];
}

- (BOOL)writeToURL:(NSURL *)u ofType:(NSString *)t forSaveOperation:(NSSaveOperationType)o originalContentsURL:(NSURL *)de error:(NSError **)err { /* fuera del hilo principal */
    NSArray *v = _guardando = self.formulario.cambiosParaGuardar; /* el principal espera hasta la línea de abajo */
    KVFichero *f = _fichero;
    [self unblockUserInteraction];
    /* sin cambios, el original tal cual: también vale para los cifrados */
    if (!v.count && de) return [NSFileManager.defaultManager copyItemAtURL:de toURL:u error:err];
    kv_err e = [f guardar:v en:u];
    if (e == KV_OK) return YES;
    NSString *por = e == KV_E_FICHERO ? L(@"No se puede escribir en ese sitio.")
                  : e == KV_E_MEMORIA ? L(@"No hay memoria suficiente.")
                  : e == KV_E_CONTRASENA ? L(@"Está protegido de una forma que no se sabe escribir.")
                  : L(@"El formulario está dañado o no admite uno de los valores.");
    if (err) *err = [NSError errorWithDomain:@"KriptaView" code:e userInfo:@{
        NSLocalizedDescriptionKey: [NSString stringWithFormat:L(@"No se ha podido guardar «%@»."), self.displayName],
        NSLocalizedRecoverySuggestionErrorKey: por}];
    return NO;
}

- (BOOL)revertToContentsOfURL:(NSURL *)u ofType:(NSString *)t error:(NSError **)err {
    (void)u; (void)t; (void)err;
    [self.undoManager removeAllActions];
    [self.formulario olvidar];
    [self updateChangeCount:NSChangeCleared];
    [self recargarCon:nil];
    return YES;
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
    if (self.documentEdited) { /* no se pierde lo escrito; al guardar, NSDocument pregunta qué hacer */
        [self.ventana visor:self.ventana.visor aviso:L(@"El fichero ha cambiado en el disco")];
        return;
    }
    [self recargarCon:nil];
}

/* `guardados`: los cambios que ya lleva el fichero, si lo hemos escrito nosotros. */
- (void)recargarCon:(NSArray<KVCambio *> *)guardados {
    if (_recargando) { [_vigia reintentar]; return; }
    if (!_fichero) return;
    _recargando = YES;
    NSURL *u = self.fileURL;
    KVFichero *antes = _fichero; /* si está protegido, su contraseña sigue valiendo */
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        kv_err e;
        KVFichero *f = [KVFichero abrir:u como:antes error:&e];
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_recargando = NO;
            if (!self->_vigia) return; /* cerrado entre tanto */
            if (f) {
                KVMarca("recargado");
                self->_fichero = f;
                if (guardados) [self.formulario guardados:guardados];
                NSDate *fecha;
                [u removeCachedResourceValueForKey:NSURLContentModificationDateKey];
                if (!guardados && [u getResourceValue:&fecha forKey:NSURLContentModificationDateKey error:NULL]) self.fileModificationDate = fecha;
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

- (NSIndexSet *)marcadores {
    if (_marcadores) return _marcadores;
    _marcadores = [NSMutableIndexSet new];
    id v = self.posicionGuardada[@"marcadores"];
    for (id p in [v isKindOfClass:NSArray.class] ? v : @[])
        if ([p isKindOfClass:NSNumber.class] && [p integerValue] >= 0 && [p integerValue] < INT_MAX) [_marcadores addIndex:[p unsignedIntegerValue]];
    return _marcadores;
}

- (void)alternarMarcador:(int)p {
    if (!_fichero || p < 0 || p >= _fichero.paginas) return;
    if ([self.marcadores containsIndex:(NSUInteger)p]) [_marcadores removeIndex:(NSUInteger)p];
    else [_marcadores addIndex:(NSUInteger)p];
    [self guardarPosicion];
}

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
    NSMutableArray *m = [NSMutableArray new];
    [self.marcadores enumerateIndexesUsingBlock:^(NSUInteger p, BOOL *no) { (void)no; [m addObject:@(p)]; }];
    if (m.count) e[@"marcadores"] = m;
    NSUserDefaults *u = NSUserDefaults.standardUserDefaults;
    NSMutableDictionary *t = [[u dictionaryForKey:KVPosiciones] mutableCopy] ?: [NSMutableDictionary new];
    t[ruta] = e;
    if (t.count > MAX_POSICIONES) {
        /* primero los que no tienen marcadores: esos no se pierden por abrir otros */
        NSArray *k = [t keysSortedByValueUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
            BOOL ma = a[@"marcadores"] != nil, mb = b[@"marcadores"] != nil;
            return ma != mb ? (ma ? NSOrderedDescending : NSOrderedAscending) : [a[@"fecha"] compare:b[@"fecha"]];
        }];
        [t removeObjectsForKeys:[k subarrayWithRange:NSMakeRange(0, t.count - MAX_POSICIONES)]];
    }
    [u setObject:t forKey:KVPosiciones];
}

/* ---------- impresión ---------- */

/* Con cambios sin guardar se imprime una copia que ya los lleva. */
- (void)printDocumentWithSettings:(NSDictionary *)a showPrintPanel:(BOOL)panel delegate:(id)d didPrintSelector:(SEL)s contextInfo:(void *)x {
    NSArray *v = self.formulario.cambios;
    KVFichero *f = _fichero;
    _paraImprimir = nil;
    if (!v.count || !f) {
        [super printDocumentWithSettings:a showPrintPanel:panel delegate:d didPrintSelector:s contextInfo:x];
        return;
    }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSURL *u = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingString:@".pdf"]];
        KVFichero *copia = [f guardar:v en:u] == KV_OK ? [KVFichero abrir:u como:f error:NULL] : nil;
        [NSFileManager.defaultManager removeItemAtURL:u error:NULL];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!copia) {
                [self preguntarOriginal:^(BOOL si) {
                    if (si) [super printDocumentWithSettings:a showPrintPanel:panel delegate:d didPrintSelector:s contextInfo:x];
                    else if (d && s) ((void (*)(id, SEL, NSDocument *, BOOL, void *))[d methodForSelector:s])(d, s, self, NO, x);
                }];
                return;
            }
            self->_paraImprimir = copia;
            [super printDocumentWithSettings:a showPrintPanel:panel delegate:d didPrintSelector:s contextInfo:x];
        });
    });
}

- (void)avisar:(NSAlert *)a hacer:(void (^)(NSModalResponse))hacer {
    NSWindow *w = self.windowForSheet;
    if (w) [a beginSheetModalForWindow:w completionHandler:hacer];
    else hacer([a runModal]);
}

/* Sin la copia, lo impreso no llevaría lo que se ha escrito: solo si se acepta. */
- (void)preguntarOriginal:(void (^)(BOOL))hacer {
    NSAlert *a = [NSAlert new];
    a.messageText = L(@"No se han podido preparar los cambios para imprimirlos");
    a.informativeText = L(@"Se puede imprimir el documento original, sin lo que has cambiado y aún no has guardado.");
    [a addButtonWithTitle:L(@"Cancelar")];
    [a addButtonWithTitle:L(@"Imprimir el original")];
    [self avisar:a hacer:^(NSModalResponse r) { hacer(r == NSAlertSecondButtonReturn); }];
}

- (NSPrintOperation *)printOperationWithSettings:(NSDictionary *)ajustes error:(NSError **)err {
    if (!_fichero) {
        if (err) *err = [NSError errorWithDomain:NSCocoaErrorDomain code:NSUserCancelledError userInfo:nil];
        return nil;
    }
    NSPrintInfo *i = [self.printInfo copy];
    [i.dictionary addEntriesFromDictionary:ajustes ?: @{}];
    return [KVImpresion operacionDe:_paraImprimir ?: _fichero info:i titulo:self.displayName pagina:self.ventana.visor.pagina alFallar:^(int p) {
        NSAlert *a = [NSAlert new];
        a.messageText = [NSString stringWithFormat:L(@"No se ha podido dibujar la página %d"), p + 1];
        a.informativeText = L(@"Se ha anulado la impresión para que no salga en blanco.");
        [self avisar:a hacer:^(NSModalResponse r) { (void)r; }];
    }];
}

@end
