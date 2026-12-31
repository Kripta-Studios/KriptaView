/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVDocumento.h"
#import "KVExtras.h"
#import "KVFormulario.h"
#import "KVImpresion.h"
#import "KVInicio.h"
#import "KVNotas.h"
#import "KVOrdenes.h"
#import "KVRecientes.h"
#import "KVVentana.h"

@implementation KVControlador

- (NSString *)typeForContentsOfURL:(NSURL *)u error:(NSError **)e { (void)u; (void)e; return @"com.adobe.pdf"; }
- (NSArray *)documentClassNames { return @[@"KVDocumento"]; }
- (Class)documentClassForType:(NSString *)t { (void)t; return KVDocumento.class; }
/* La ventana se hace mientras el fichero se lee en otro hilo. */
- (void)openDocumentWithContentsOfURL:(NSURL *)u display:(BOOL)si completionHandler:(void (^)(NSDocument *, BOOL, NSError *))fin {
    KVInicioEspera(YES);
    [super openDocumentWithContentsOfURL:u display:si completionHandler:^(NSDocument *d, BOOL ya, NSError *e) {
        KVInicioEspera(NO);
        fin(d, ya, e);
    }];
    if (si && ![self documentForURL:u]) [KVVentana adelantar];
}
- (void)openDocument:(id)s { [self beginOpenPanelWithCompletionHandler:^(NSArray<NSURL *> *v) { for (NSURL *u in v) KVAbrir(u); }]; }
- (void)noteNewRecentDocumentURL:(NSURL *)u { if (!KVEnPrueba()) [super noteNewRecentDocumentURL:u]; }

@end

static void noSePuede(NSError *e, NSURL *u) {
    if ([e.domain isEqual:NSCocoaErrorDomain] && e.code == NSUserCancelledError) return;
    KVInicioSiNoQuedaNada();
    NSAlert *a = [NSAlert new];
    a.messageText = L(@"No se puede abrir el documento");
    a.informativeText = [NSString stringWithFormat:@"%@\n\n%@", u.lastPathComponent,
        [e.domain isEqual:@"KriptaView"] ? e.localizedRecoverySuggestion : L(@"El fichero ya no existe, o no se puede leer.")];
    [a addButtonWithTitle:L(@"Abrir otro documento")];
    [a addButtonWithTitle:L(@"Cerrar")].keyEquivalent = @"\e";
    if ([a runModal] == NSAlertFirstButtonReturn) [NSDocumentController.sharedDocumentController openDocument:nil];
}

void KVAbrir(NSURL *u) {
    [NSDocumentController.sharedDocumentController openDocumentWithContentsOfURL:u display:YES
        completionHandler:^(NSDocument *d, BOOL ya, NSError *e) { if (e) dispatch_async(dispatch_get_main_queue(), ^{ noSePuede(e, u); }); }];
}

@implementation KVDocumento {
    KVVigia *_vigia;
    BOOL _recargando;
    KVEdicion *_guardando;           /* los cambios que se están escribiendo */
    NSMutableIndexSet *_marcadores;
    KVFichero *_paraImprimir;        /* una copia con lo que aún no se ha guardado */
    BOOL _conClave;                  /* de lo protegido no queda ninguna imagen fuera del documento */
    BOOL _sinPreguntarFirma;         /* no está firmado, o ya se ha aceptado */
}

+ (BOOL)autosavesInPlace { return NO; }
+ (BOOL)canConcurrentlyReadDocumentsOfType:(NSString *)t { (void)t; return YES; }
+ (NSArray *)readableTypes { return @[@"com.adobe.pdf"]; }
+ (NSArray *)writableTypes { return @[@"com.adobe.pdf"]; }
- (NSString *)fileNameExtensionForType:(NSString *)t saveOperation:(NSSaveOperationType)o { (void)t; (void)o; return @"pdf"; }

- (void)updateChangeCount:(NSDocumentChangeType)c {
    [super updateChangeCount:c];
    if (self.documentEdited) kv_doc_asegurar(self.fichero.doc, NSTemporaryDirectory().fileSystemRepresentation);
    [self.ventana cambios];
}
- (void)updateChangeCountWithToken:(id)t forSaveOperation:(NSSaveOperationType)o {
    [super updateChangeCountWithToken:t forSaveOperation:o];
    [self.ventana cambios];
}

- (KVFormulario *)formulario { return self.ventana.visor.lienzo.formulario; }
- (KVNotas *)notas { return self.ventana.visor.lienzo.notas; }

/* Lo que aún no está en el fichero. */
- (KVEdicion *)edicion:(NSArray<KVCambio *> *)campos {
    KVEdicion *e = self.notas.edicion ?: [KVEdicion new];
    e->campos = campos;
    return e;
}

static NSError *errorDe(kv_err e, NSURL *u) {
    NSString *por = e == KV_E_FICHERO ? L(@"El fichero ya no existe, o no se puede leer.")
                  : e == KV_E_MEMORIA ? L(@"No hay memoria suficiente para abrirlo.")
                  : e == KV_E_PROTECCION ? L(@"Este tipo de protección no se admite.")
                  : L(@"No es un PDF, o está demasiado dañado para leerlo.");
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
    if (_fichero) [v.visor ponerFichero:_fichero estado:self.estadoInicial];
    KVMarca("fichero puesto");
    [self vigilar];
    [self fechar];
    if (_fichero) [self apuntarAbierto];
}

- (void)showWindows { [self.ventana ensenar]; }

- (KVVentana *)ventana { return self.windowControllers.firstObject; }

- (void)desbloquear:(NSString *)clave listo:(void (^)(BOOL otra))listo {
    NSURL *u = self.fileURL;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const char *c = clave.UTF8String;
        kv_err e = KV_OK;
        KVFichero *f = [KVFichero abrir:u clave:c ?: "" error:&e];
        dispatch_async(dispatch_get_main_queue(), ^{
            if (f) {
                BOOL otra = self->_fichero != nil;
                self->_fichero = f;
                self->_conClave = YES;
                [KVRecientes sinPortada:u];
                [self.notas olvidar];
                if (otra) [self.ventana.visor recargar:f];
                else [self.ventana.visor ponerFichero:f estado:self.estadoInicial];
                [self.ventana documentoListo:otra];
                [self fechar];
                [self apuntarAbierto];
            }
            listo(e == KV_E_CONTRASENA);
            if (f || e == KV_E_CONTRASENA) return;
            /* ya no está, o lo han cambiado mientras se escribía la contraseña */
            [self avisar:[NSAlert alertWithError:errorDe(e, u)] hacer:^(NSModalResponse r) {
                (void)r;
                if (!self->_fichero) [self close];
            }];
        });
    });
}

- (void)close {
    [self guardarPosicion];
    [self portada:NO]; /* si se cierra antes de que le toque */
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

/* Guardar encima de lo firmado, solo si se acepta. Se pregunta una vez por documento, también al guardar para cerrar. */
- (void)saveDocumentWithDelegate:(id)d didSaveSelector:(SEL)s contextInfo:(void *)x {
    KVFichero *f = _fichero;
    if (_sinPreguntarFirma || !f) {
        [super saveDocumentWithDelegate:d didSaveSelector:s contextInfo:x];
        return;
    }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        BOOL firmado = (kv_doc_rasgos(f.doc) & KV_DOC_FIRMADO) != 0;
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!firmado) {
                self->_sinPreguntarFirma = YES;
                [super saveDocumentWithDelegate:d didSaveSelector:s contextInfo:x];
                return;
            }
            NSAlert *a = [NSAlert new];
            a.messageText = L(@"Este documento está firmado");
            a.informativeText = L(@"La firma solo cubre el documento tal como estaba al firmarlo. Si guardas tus cambios en él, puede dejar de ser válida para quien la compruebe.");
            [a addButtonWithTitle:L(@"Guardar una copia…")];
            [a addButtonWithTitle:L(@"Guardar de todos modos")];
            [a addButtonWithTitle:L(@"Cancelar")].keyEquivalent = @"\e";
            [self avisar:a hacer:^(NSModalResponse r) {
                [a.window orderOut:nil]; /* el panel de guardar no cabe encima */
                if (r == NSAlertFirstButtonReturn) {
                    [self runModalSavePanelForSaveOperation:NSSaveAsOperation delegate:d didSaveSelector:s contextInfo:x];
                } else if (r == NSAlertSecondButtonReturn) {
                    self->_sinPreguntarFirma = YES;
                    [super saveDocumentWithDelegate:d didSaveSelector:s contextInfo:x];
                } else if (d && s) {
                    ((void (*)(id, SEL, NSDocument *, BOOL, void *))[d methodForSelector:s])(d, s, self, NO, x);
                }
            }];
        });
    });
}

- (BOOL)canAsynchronouslyWriteToURL:(NSURL *)u ofType:(NSString *)t forSaveOperation:(NSSaveOperationType)o { return YES; }

- (void)saveToURL:(NSURL *)u ofType:(NSString *)t forSaveOperation:(NSSaveOperationType)o completionHandler:(void (^)(NSError *))fin {
    [_vigia pausar];
    [super saveToURL:u ofType:t forSaveOperation:o completionHandler:^(NSError *e) {
        KVEdicion *v = self->_guardando;
        self->_guardando = nil;
        [self->_vigia reanudar];
        /* se vuelve a abrir para que dibujo, texto y búsqueda sean los de lo guardado */
        BOOL aqui = !e && (o == NSSaveOperation || o == NSSaveAsOperation);
        if (aqui && v && !v.vacia) {
            self->_sinPreguntarFirma = YES; /* este ya lleva cambios */
            [self recargarCon:v];
        }
        if (aqui) [self.ventana decir:L(@"Guardado")];
        fin(e ? [self noGuardado:e] : nil);
    }];
}

/* Lo que ha cambiado sigue en la ventana, y se ofrece llevarlo a otro sitio. */
- (NSError *)noGuardado:(NSError *)e {
    if ([e.domain isEqual:NSCocoaErrorDomain] && e.code == NSUserCancelledError) return e;
    NSString *por = [e.domain isEqual:@"KriptaView"] ? e.localizedRecoverySuggestion : L(@"No se ha podido escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro sitio.");
    return [NSError errorWithDomain:@"KriptaView" code:e.code userInfo:@{
        NSLocalizedDescriptionKey: L(@"No se ha guardado"), NSLocalizedRecoverySuggestionErrorKey: por, NSUnderlyingErrorKey: e,
        NSLocalizedRecoveryOptionsErrorKey: @[L(@"Guardar una copia…"), L(@"Cerrar")], NSRecoveryAttempterErrorKey: self}];
}
/* Después de que se vaya el aviso: el panel no cabe encima. Siempre NO: lo que se intentaba no se ha hecho. */
- (void)attemptRecoveryFromError:(NSError *)e optionIndex:(NSUInteger)i delegate:(id)d didRecoverSelector:(SEL)s contextInfo:(void *)x {
    if (d && s) ((void (*)(id, SEL, BOOL, void *))[d methodForSelector:s])(d, s, NO, x);
    if (i == 0) dispatch_async(dispatch_get_main_queue(), ^{ [self saveDocumentAs:nil]; });
}
- (BOOL)attemptRecoveryFromError:(NSError *)e optionIndex:(NSUInteger)i {
    if (i == 0) dispatch_async(dispatch_get_main_queue(), ^{ [self saveDocumentAs:nil]; });
    return NO;
}

- (BOOL)writeToURL:(NSURL *)u ofType:(NSString *)t forSaveOperation:(NSSaveOperationType)o originalContentsURL:(NSURL *)de error:(NSError **)err { /* fuera del hilo principal */
    KVEdicion *v = _guardando = [self edicion:self.formulario.cambiosParaGuardar]; /* el principal espera hasta la línea de abajo */
    KVFichero *f = _fichero;
    [self unblockUserInteraction];
    /* sin cambios, el original tal cual: también vale para los cifrados */
    if (v.vacia && de) return [NSFileManager.defaultManager copyItemAtURL:de toURL:u error:err];
    kv_err e = [f guardar:v en:u];
    if (e == KV_OK) return YES;
    NSString *por = e == KV_E_FICHERO ? L(@"No se ha podido escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro sitio.")
                  : e == KV_E_MEMORIA ? L(@"Falta memoria para guardar. Tus cambios siguen aquí: cierra otros programas y vuelve a intentarlo.")
                  : e == KV_E_CONTRASENA ? L(@"Este documento está protegido y no se puede modificar.")
                  : e == KV_E_CAMBIADO ? L(@"Otro programa ha cambiado este fichero y no queda copia de lo que abriste, así que tus cambios no se pueden guardar. Siguen a la vista por si quieres copiarlos.")
                  : e == KV_E_LETRA ? L(@"Algún texto lleva caracteres que no se pueden escribir en este documento.")
                  : L(@"El documento está dañado en alguna parte y no se han podido aplicar los cambios.");
    if (err) *err = [NSError errorWithDomain:@"KriptaView" code:e userInfo:@{NSLocalizedRecoverySuggestionErrorKey: por}];
    return NO;
}

- (BOOL)revertToContentsOfURL:(NSURL *)u ofType:(NSString *)t error:(NSError **)err {
    (void)u; (void)t; (void)err;
    [self.undoManager removeAllActions];
    [self.formulario olvidar];
    [self.notas olvidar];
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

/* NSDocument apunta la fecha del fichero por su cuenta, y puede no ser la de lo que se abrió: otro programa pudo cambiarlo justo
 * entonces y ponerlo luego como estaba. Vale la de lo abierto, para que al guardar se note; y se vuelve a mirar qué hay. */
- (void)fechar {
    int64_t tam, segundos, nanos;
    if (!_fichero || !kv_doc_fichero(_fichero.doc, &tam, &segundos, &nanos)) return;
    /* desde 2001, como la guarda el sistema: contada desde 1970 pierde décimas de microsegundo, y NSDocument pregunta por cualquier diferencia */
    NSDate *abierto = [NSDate dateWithTimeIntervalSinceReferenceDate:(double)(segundos - 978307200) + (double)nanos / 1e9];
    NSDate *dicha = self.fileModificationDate;
    if (dicha && fabs([abierto timeIntervalSinceDate:dicha]) < 0.001) return;
    self.fileModificationDate = abierto;
    [_vigia reintentar];
}

- (void)recargar {
    if (self.documentEdited) { /* no se pierde lo escrito; al guardar, NSDocument pregunta qué hacer */
        [self.ventana visor:self.ventana.visor aviso:L(@"El fichero ha cambiado en el disco")];
        return;
    }
    if (_fichero && self.windowForSheet.attachedSheet) { [_vigia reintentar]; return; } /* se está escribiendo una nota */
    [self recargarCon:nil];
}

/* `guardados`: los cambios que ya lleva el fichero, si lo hemos escrito nosotros. */
- (void)recargarCon:(KVEdicion *)guardados {
    if (_recargando) { [_vigia reintentar]; return; }
    if (!_fichero) return;
    _recargando = YES;
    NSURL *u = self.fileURL;
    KVFichero *antes = _fichero; /* si está protegido, su contraseña sigue valiendo */
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        kv_err e;
        KVFichero *f = [KVFichero abrir:u como:antes error:&e];
        if (f) KVLlevarCapas(antes, f);
        dispatch_async(dispatch_get_main_queue(), ^{
            self->_recargando = NO;
            if (!self->_vigia) return; /* cerrado entre tanto */
            if (!guardados && (self.documentEdited || self.undoManager.groupingLevel || self.windowForSheet.attachedSheet || ![u isEqual:self.fileURL])) {
                [self recargar]; /* mientras se leía se ha escrito algo, o se ha guardado en otro sitio */
                return;
            }
            if (f) {
                KVMarca("recargado");
                self->_fichero = f;
                if (guardados) {
                    [self.formulario guardados:guardados->campos];
                    [self.notas guardadas:guardados];
                } else {
                    [self.notas olvidar]; /* puede ser otro: lo que se sabía de las suyas ya no vale */
                }
                NSDate *fecha;
                [u removeCachedResourceValueForKey:NSURLContentModificationDateKey];
                if (!guardados && [u getResourceValue:&fecha forKey:NSURLContentModificationDateKey error:NULL]) self.fileModificationDate = fecha;
                [self fechar];
                [self.ventana.visor recargar:f];
                [self.ventana documentoListo:YES];
                [self portada:YES];
            } else if (e == KV_E_CONTRASENA) {
                [self.ventana pedirClave];
            } else {
                [self->_vigia reintentarMasTarde]; /* a medio escribir: se sigue viendo el anterior */
            }
        });
    });
}

/* ---------- última posición ---------- */

- (NSIndexSet *)marcadores {
    if (_marcadores) return _marcadores;
    _marcadores = [NSMutableIndexSet new];
    id v = [KVRecientes de:self.fileURL][@"marcadores"];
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

- (NSDictionary *)estadoInicial {
    NSDictionary *d = [KVRecientes de:self.fileURL];
    /* el que no se ha abierto nunca, con la última disposición que se eligió */
    return d[@"pagina"] ? d : KVSinGuardar() ? nil : [NSUserDefaults.standardUserDefaults dictionaryForKey:@"disposicion"];
}

- (void)guardarPosicion {
    NSMutableDictionary *e = [self.ventana.estado mutableCopy];
    if (!e || !_fichero) return;
    NSMutableArray *m = [NSMutableArray new];
    [self.marcadores enumerateIndexesUsingBlock:^(NSUInteger p, BOOL *no) { (void)no; [m addObject:@(p)]; }];
    e[@"marcadores"] = m;
    e[@"paginas"] = @(_fichero.paginas);
    [KVRecientes apuntar:e de:self.fileURL];
}

- (void)portada:(BOOL)otra { if (_fichero && !_conClave && self.fileURL) [KVRecientes portada:_fichero de:self.fileURL otra:otra]; }

/* Un momento después, para no estorbar a la primera página. */
- (void)apuntarAbierto {
    __weak KVDocumento *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1200 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        [yo guardarPosicion];
        [yo portada:NO];
    });
}

/* ---------- impresión ---------- */

/* Con cambios sin guardar se imprime una copia que ya los lleva. */
- (void)printDocumentWithSettings:(NSDictionary *)a showPrintPanel:(BOOL)panel delegate:(id)d didPrintSelector:(SEL)s contextInfo:(void *)x {
    KVEdicion *v = [self edicion:self.formulario.cambios];
    KVFichero *f = _fichero;
    _paraImprimir = nil;
    if (v.vacia || !f) {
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
