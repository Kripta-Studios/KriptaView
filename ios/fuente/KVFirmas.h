/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las firmas digitales de un documento, contadas para enseñarlas: si cuadran con el fichero y, aparte, si el certificado
 * llega a una autoridad de las que conoce el sistema. Sin interfaz y sin red. */
#import <Foundation/Foundation.h>
#include "kv.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, KVConfianza) { KVSinComprobar, KVConocida, KVDesconocida, KVFueraDeFecha };

@interface KVFirma : NSObject
@property (nonatomic, readonly) kv_firma_estado estado;
@property (nonatomic, readonly) int marcas, pagina;             /* página -1: no se ve */
@property (nonatomic, readonly) KVConfianza titular, sello;
@property (nonatomic, readonly) NSString *clase, *titulo, *texto;
@property (nonatomic, readonly) NSArray<NSArray<NSString *> *> *datos;  /* nombre y valor */
/* Bloquea: lee el fichero entero por cada firma. nil: no se ha podido leer. */
+ (nullable NSArray<KVFirma *> *)leer:(kv_doc *)d;
@end

NS_ASSUME_NONNULL_END
