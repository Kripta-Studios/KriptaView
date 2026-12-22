/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFichero.h"
#import <IOSurface/IOSurface.h>

/* kv_teselas sobre superficies IOSurface: el motor pinta en la misma memoria que lee la GPU, sin copias. */
@interface KVPintor : NSObject
@property (nonatomic, readonly) kv_teselas *teselas;
@property (nonatomic, copy) void (^alRepintar)(void); /* hilo principal */
- (instancetype)initCon:(KVFichero *)f;
- (void)cerrar; /* no espera */
@end

/* La superficie de una textura de las que da kv_teselas. */
IOSurfaceRef KVSuperficie(void *textura);
