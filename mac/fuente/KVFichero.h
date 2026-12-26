/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"

/* El valor nuevo de un campo del formulario. No cambia una vez creado. */
@interface KVCambio : NSObject {
@public
    NSString *clave; /* el nombre del campo */
    int ident;       /* kv_campo.id */
    BOOL boton;      /* casilla o radio */
    NSString *valor; /* en un botón, nil es sin marcar y lo demás, el valor que representa */
}
@end

@class KVEdicion;

/* Un kv_doc con cuenta de referencias: se cierra en segundo plano cuando ya no lo usa nadie. */
@interface KVFichero : NSObject
@property (nonatomic, readonly) kv_doc *doc;
@property (nonatomic, readonly) int paginas;
/* Etiqueta de la página («iv», «A-3»); nil si no tiene o si aún no se han leído. No bloquea. */
- (NSString *)etiqueta:(int)pagina;
/* ¿Se puede escribir una copia con cambios? No, si va cifrado de una forma que no conocemos o está dañado. Bloquea la primera vez. */
- (BOOL)rellenable;
@property (nonatomic, readonly) BOOL editable; /* lo mismo sin bloquear: NO mientras no se sepa */
/* Escribe en `url` el documento con los cambios: el único sitio desde el que se guarda. Bloquea. */
- (kv_err)guardar:(KVEdicion *)e en:(NSURL *)url;
/* Bloquea. `clave` puede ser NULL; no se guarda. */
+ (instancetype)abrir:(NSURL *)url clave:(const char *)clave error:(kv_err *)err;
/* Lo guardado desde `de`, o el mismo fichero cambiado, sin volver a pedir la contraseña. */
+ (instancetype)abrir:(NSURL *)url como:(KVFichero *)de error:(kv_err *)err;
@end

/* Avisa, en el hilo principal, cuando el fichero ha cambiado y parece terminado de escribir. */
@interface KVVigia : NSObject
- (instancetype)initConURL:(NSURL *)url aviso:(void (^)(void))aviso;
/* Lo que había no se pudo abrir: volver a intentarlo dentro de un momento. */
- (void)reintentar;
- (void)reintentarMasTarde;   /* no se ha podido abrir: cada vez espera más, hasta que vuelva a cambiar */
- (void)parar;
/* Mientras guardamos nosotros: lo que haya al reanudar se da por visto. */
- (void)pausar;
- (void)reanudar;
@end
