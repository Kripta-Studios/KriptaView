/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"

/* Un kv_doc con cuenta de referencias: se cierra en segundo plano cuando ya no lo usa nadie. */
@interface KVFichero : NSObject
@property (nonatomic, readonly) kv_doc *doc;
@property (nonatomic, readonly) int paginas;
/* Etiqueta de la página («iv», «A-3»); nil si no tiene o si aún no se han leído. No bloquea. */
- (NSString *)etiqueta:(int)pagina;
/* Bloquea. `clave` puede ser NULL; no se guarda. */
+ (instancetype)abrir:(NSURL *)url clave:(const char *)clave error:(kv_err *)err;
@end

/* Avisa, en el hilo principal, cuando el fichero ha cambiado y parece terminado de escribir. */
@interface KVVigia : NSObject
- (instancetype)initConURL:(NSURL *)url aviso:(void (^)(void))aviso;
/* Lo que había no se pudo abrir: volver a intentarlo dentro de un momento. */
- (void)reintentar;
- (void)parar;
@end
