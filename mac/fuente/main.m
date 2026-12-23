/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVBienvenida.h"
#import "KVDocumento.h"
#ifdef KV_GUION
#import "KVGuion.h"
#endif
#import "KVMenus.h"
#import "KVVentana.h"

@interface KVAplicacion : NSObject <NSApplicationDelegate>
@end

@implementation KVAplicacion {
    dispatch_source_t _memoria;
}

- (void)applicationWillFinishLaunching:(NSNotification *)n {
    KVMarca("AppKit listo");
    KVPonerMenus();
    KVMarca("menús");
}

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    KVMarca("arranque terminado");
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

- (BOOL)applicationSupportsSecureRestorableState:(NSApplication *)a { return YES; }
- (BOOL)applicationShouldOpenUntitledFile:(NSApplication *)a { return !KVEnPrueba(); }
- (BOOL)applicationOpenUntitledFile:(NSApplication *)a { KVEnsenarBienvenida(); return YES; }
- (BOOL)applicationShouldHandleReopen:(NSApplication *)a hasVisibleWindows:(BOOL)si { return !si; }

- (void)applicationWillTerminate:(NSNotification *)n {
    for (KVDocumento *d in NSDocumentController.sharedDocumentController.documents) [d guardarPosicion];
}

- (void)applicationDidResignActive:(NSNotification *)n { /* por si acaba de mala manera */
    for (KVDocumento *d in NSDocumentController.sharedDocumentController.documents) [d guardarPosicion];
}

@end

int main(int argc, char **argv) {
    @autoreleasepool {
        KVMarca("main");
        static KVAplicacion *delegado;
        delegado = [KVAplicacion new];
        NSApplication *a = NSApplication.sharedApplication;
        KVMarca("NSApplication");
        (void)[KVControlador new]; /* el primero que se crea es el de la aplicación */
        KVMarca("controlador");
        if (KVEnPrueba()) a.activationPolicy = NSApplicationActivationPolicyAccessory;
        a.delegate = delegado;
        [a run];
    }
    return 0;
}
