/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que usan todos los ficheros de la aplicación de macOS. */
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include "kv.h"

/* Las claves de Localizable.strings son el propio texto en español. */
#define L(s) NSLocalizedString(s, nil)

/* Prueba sin interacción (KVGuion.m): no se guarda nada y no se roba el foco. */
BOOL KVEnPrueba(void);
/* Con KV_TIEMPOS=1, escribe en stderr los milisegundos desde que nació el proceso. */
void KVMarca(const char *que);

static inline dispatch_queue_t KVFondo(void) { return dispatch_get_global_queue(QOS_CLASS_UTILITY, 0); }

static inline NSString *KVTexto(char *utf8) { /* y libera */
    if (!utf8) return nil;
    NSString *s = [NSString stringWithUTF8String:utf8];
    free(utf8);
    return s;
}
