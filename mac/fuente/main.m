/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVBienvenida.h"
#import "KVDocumento.h"
#import "KVGuion.h"
#import "KVMenus.h"
#import "KVVentana.h"

#include <sys/sysctl.h>

/* Milisegundos desde que se creó el proceso, no desde main(): cuenta también lo que tarda dyld. */
void KVMarca(const char *que) {
    static int activa = -1;
    static struct timeval nace;
    if (activa < 0) {
        activa = getenv("KV_TIEMPOS") != NULL;
        struct kinfo_proc p;
        size_t n = sizeof(p);
        int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
        if (activa && sysctl(mib, 4, &p, &n, NULL, 0) == 0) nace = p.kp_proc.p_starttime;
    }
    if (!activa) return;
    struct timeval t;
    gettimeofday(&t, NULL);
    fprintf(stderr, "%8.1f ms  %s\n", (double)(t.tv_sec - nace.tv_sec) * 1e3 + (double)(t.tv_usec - nace.tv_usec) / 1e3, que);
}

@interface KVAplicacion : NSObject <NSApplicationDelegate>
@end

@implementation KVAplicacion {
    dispatch_source_t _memoria;
}

- (void)applicationWillFinishLaunching:(NSNotification *)n {
    KVMarca("AppKit listo");
    KVPonerMenus();
}

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    KVMarca("arranque terminado");
    if (KVEnPrueba()) KVEmpezarGuion();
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
        (void)[KVControlador new]; /* el primero que se crea es el de la aplicación */
        if (KVEnPrueba()) a.activationPolicy = NSApplicationActivationPolicyAccessory;
        a.delegate = delegado;
        [a run];
    }
    return 0;
}
