/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFichero.h"

/* Un documento que se ha abierto antes, y por dónde iba. */
@interface KVReciente : NSObject
@property (nonatomic, readonly) NSURL *url;
@property (nonatomic, readonly) NSString *nombre, *detalle; /* «Página 3 de 12 · hace 5 minutos» */
@property (nonatomic, readonly) double avance;              /* de 0 a 1; -1 si no se sabe */
@end

/* Por dónde iba cada documento, sus marcadores y su portada. Todo, en el hilo principal salvo lo que diga otra cosa.
 * Se enseñan los últimos cien. Al quitar uno, o cuando hay demasiados, solo quedan sus marcadores. */
@interface KVRecientes : NSObject
/* Lo guardado de ese fichero o, si ha cambiado de sitio, del que se llamaba y medía igual; nil si no hay nada. */
+ (NSDictionary *)de:(NSURL *)u;
/* `e` añade lo suyo a lo que había. */
+ (void)apuntar:(NSDictionary *)e de:(NSURL *)u;
+ (void)quitar:(NSURL *)u;
+ (void)vaciar;
+ (NSArray<NSURL *> *)ultimos:(NSUInteger)n; /* para un menú: sin mirar si siguen ahí */
/* Los que siguen en su sitio, el último primero. Mirarlo puede tardar en un disco de red: va por detrás. */
+ (void)leer:(void (^)(NSArray<KVReciente *> *))listo;
/* La primera página de `f`, para la lista. `otra`: ha cambiado. */
+ (void)portada:(KVFichero *)f de:(NSURL *)u otra:(BOOL)otra;
+ (void)sinPortada:(NSURL *)u;
+ (NSImage *)portadaDe:(NSURL *)u; /* bloquea: fuera del principal */
@end
