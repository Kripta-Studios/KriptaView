/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFichero.h"

/* Tabla de una columna sin cabecera, para el panel lateral. */
@interface KVTabla : NSTableView
@property (nonatomic, copy) void (^alPulsar)(NSInteger fila, BOOL borrar); /* Intro o las teclas de borrar, en la fila elegida */
@end
/* `t` dentro de su NSScrollView, sin fondo. */
NSScrollView *KVRollo(NSTableView *t);

/* Las capas del documento, para encenderlas y apagarlas. Hay que haberlas leído ya en otro hilo. */
@interface KVCapas : NSObject <NSTableViewDataSource, NSTableViewDelegate>
@property (nonatomic, readonly) NSScrollView *vista;
- (instancetype)initDe:(KVFichero *)f alCambiar:(void (^)(void))al;
@end
int KVCuantasCapas(KVFichero *f); /* bloquea */
void KVLlevarCapas(KVFichero *de, KVFichero *a); /* lo encendido y lo apagado no va en el fichero. Bloquea */

/* Un fichero que va dentro del documento. Solo se guarda donde diga el usuario: nunca se abre desde aquí. */
@interface KVAdjunto : NSObject
@property (nonatomic, readonly) int ident;
@property (nonatomic, readonly) NSString *nombre, *detalle; /* detalle: «descripción · tamaño» */
@property (nonatomic, readonly) kv_rect caja;
+ (NSArray<KVAdjunto *> *)de:(KVFichero *)f pagina:(int)p; /* -1, los del documento. Bloquea */
/* Pregunta dónde y lo escribe; `listo`, con lo que hay que decir. */
- (void)guardarDe:(KVFichero *)f junto:(NSWindow *)w listo:(void (^)(NSString *))listo;
- (void)escribirDe:(KVFichero *)f en:(NSURL *)u listo:(void (^)(NSString *))listo;
@end

@interface KVAdjuntos : NSObject <NSTableViewDataSource, NSTableViewDelegate>
@property (nonatomic, readonly) NSScrollView *vista;
- (instancetype)initCon:(NSArray<KVAdjunto *> *)v alPulsar:(void (^)(KVAdjunto *))al;
@end
