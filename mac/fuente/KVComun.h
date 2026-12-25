/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que usan todos los ficheros de la aplicación de macOS. */
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include "kv.h"

/* Las claves de Localizable.strings son el propio texto en español. */
#define L(s) NSLocalizedString(s, nil)

/* Prueba sin interacción (KVGuion.m): no se guarda nada y no se roba el foco. */
#ifdef KV_GUION
BOOL KVEnPrueba(void);
/* Prueba que sí guarda la posición (KV_GUARDAR=1). */
BOOL KVSinGuardar(void);
/* Con KV_TIEMPOS=1, escribe en stderr los milisegundos desde que nació el proceso. */
void KVMarca(const char *que);
#else
#define KVEnPrueba() NO
#define KVSinGuardar() NO
#define KVMarca(que) ((void)0)
#endif

/* Lo que no hace falta para ver la primera página (menús…): se hace en cuanto está en pantalla. En main.m. */
void KVTrasPrimerFotograma(void (^hacer)(void));
void KVPrimerFotogramaListo(void);

/* Abre un documento en su ventana y, si no se puede, lo dice. En KVDocumento.m. */
void KVAbrir(NSURL *u);

/* Se está saliendo: cerrar el último documento no enseña el inicio. En main.m. */
BOOL KVSaliendo(void);

/* La tecla sin modificadores; 0 si no da ningún carácter o da varios. */
static inline unichar KVTecla(NSEvent *e) {
    return e.charactersIgnoringModifiers.length == 1 ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
}

static inline dispatch_queue_t KVFondo(void) { return dispatch_get_global_queue(QOS_CLASS_UTILITY, 0); }

static inline NSColor *KVColor(uint32_t rgb) { /* 0xRRGGBB, como en kv.h */
    return [NSColor colorWithSRGBRed:(rgb >> 16 & 255) / 255.0 green:(rgb >> 8 & 255) / 255.0 blue:(rgb & 255) / 255.0 alpha:1];
}

static inline NSString *KVTexto(char *utf8) { /* y libera */
    if (!utf8) return nil;
    NSString *s = [NSString stringWithUTF8String:utf8];
    free(utf8);
    return s;
}
