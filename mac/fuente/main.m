/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVAcerca.h"
#import "KVDocumento.h"
#import "KVInicio.h"
#ifdef KV_GUION
#import "KVGuion.h"
#endif
#import "KVLetras.h"
#import "KVMenus.h"
#import "KVOrdenes.h"
#import "KVVentana.h"

static NSMutableArray<void (^)(void)> *esperan;
static BOOL yaHay, saliendo;

BOOL KVSaliendo(void) { return saliendo; }

void KVTrasPrimerFotograma(void (^hacer)(void)) {
    if (yaHay) hacer();
    else [esperan ?: (esperan = [NSMutableArray new]) addObject:[hacer copy]];
}

void KVPrimerFotogramaListo(void) {
    if (yaHay) return;
    yaHay = YES;
    for (void (^h)(void) in esperan) h();
    esperan = nil;
}

@interface KVApp : NSApplication
@end
@implementation KVApp
/* Sin ventanas no hay nada que poner al día, y la primera vez carga el dictado y las herramientas de escritura. */
- (void)updateWindows { if (yaHay) [super updateWindows]; }
- (void)terminate:(id)s {
    saliendo = YES;
    [super terminate:s];
    saliendo = NO; /* se ha cancelado */
}
@end

@interface KVAplicacion : NSObject <NSApplicationDelegate, NSMenuItemValidation, KVOrdenesAplicacion>
@end

@implementation KVAplicacion {
    dispatch_source_t _memoria;
}

- (void)applicationWillFinishLaunching:(NSNotification *)n {
    NSApplication *a = n.object;
    KVMarca("AppKit listo");
    if (!KVEnPrueba()) [self vestir];
    /* con los menús ya puestos, AppKit carga aquí las herramientas de escritura, el dictado… antes de abrir nada */
    KVTrasPrimerFotograma(^{
        KVPonerMenus();
        for (NSWindow *w in a.windows) if (w.visible && !w.excludedFromWindowsMenu) [a changeWindowsItem:w title:w.title filename:NO];
        KVMarca("menús");
    });
}

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    KVMarca("arranque terminado");
    /* por si no hay ninguna página que esperar */
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ KVPrimerFotogramaListo(); });
#ifdef KV_GUION
    if (KVEnPrueba()) KVEmpezarGuion();
#endif
    _memoria = dispatch_source_create(DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, 0,
        DISPATCH_MEMORYPRESSURE_WARN | DISPATCH_MEMORYPRESSURE_CRITICAL, dispatch_get_main_queue());
    dispatch_source_set_event_handler(_memoria, ^{
        for (KVDocumento *d in NSDocumentController.sharedDocumentController.documents)
            if (d.fichero) kv_doc_soltar_memoria(d.fichero.doc);
    });
    dispatch_resume(_memoria);
}

/* El aspecto de la aplicación, que no cambia el de las páginas: 0, el del sistema; 1, claro; 2, oscuro. */
- (void)vestir {
    NSInteger a = [NSUserDefaults.standardUserDefaults integerForKey:@"aspecto"];
    NSApp.appearance = a == 1 ? [NSAppearance appearanceNamed:NSAppearanceNameAqua]
                     : a == 2 ? [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua] : nil;
}

- (void)ponerAspecto:(NSMenuItem *)i {
    [NSUserDefaults.standardUserDefaults setInteger:i.tag forKey:@"aspecto"];
    [self vestir];
}

- (void)inicio:(id)s { KVEnsenarInicio(); }
- (void)acercaDe:(id)s { KVEnsenarAcerca(); }
- (void)atajos:(id)s { KVEnsenarAtajos(); }

- (BOOL)validateMenuItem:(NSMenuItem *)i {
    if (i.action == @selector(ponerAspecto:)) i.state = i.tag == [NSUserDefaults.standardUserDefaults integerForKey:@"aspecto"];
    return YES;
}

/* Por el camino de siempre, AppKit carga otro marco para abrir varios documentos a la vez con su animación. */
- (void)application:(NSApplication *)a openFiles:(NSArray<NSString *> *)v {
    for (NSString *f in v) KVAbrir([NSURL fileURLWithPath:f]);
    [a replyToOpenOrPrint:NSApplicationDelegateReplySuccess];
}

- (BOOL)applicationSupportsSecureRestorableState:(NSApplication *)a { return YES; }
- (BOOL)applicationShouldOpenUntitledFile:(NSApplication *)a { return !KVEnPrueba(); }
- (BOOL)applicationOpenUntitledFile:(NSApplication *)a { KVEnsenarInicio(); dispatch_async(dispatch_get_main_queue(), ^{ KVPrimerFotogramaListo(); }); return YES; }
- (BOOL)applicationShouldHandleReopen:(NSApplication *)a hasVisibleWindows:(BOOL)si { return !si; }

- (void)applicationWillTerminate:(NSNotification *)n {
    for (KVDocumento *d in NSDocumentController.sharedDocumentController.documents) [d guardarPosicion];
}

- (void)applicationDidResignActive:(NSNotification *)n { /* por si acaba de mala manera */
    for (KVDocumento *d in NSDocumentController.sharedDocumentController.documents) [d guardarPosicion];
}

@end

int main(void) {
    @autoreleasepool {
        KVMarca("main");
        KVLetrasDelSistema();
        static KVAplicacion *delegado;
        delegado = [KVAplicacion new];
        NSApplication *a = KVApp.sharedApplication;
        KVMarca("NSApplication");
        (void)[KVControlador new]; /* el primero que se crea es el de la aplicación */
        KVMarca("controlador");
        if (KVEnPrueba()) a.activationPolicy = NSApplicationActivationPolicyAccessory;
        a.delegate = delegado;
        [a run];
    }
    return 0;
}
