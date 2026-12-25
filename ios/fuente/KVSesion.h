/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los cambios sin guardar de cada ventana, en `sesiones/`, para cuando se cierre la aplicación. Los que nadie reclama se
 * ofrecen al volver a abrir ese documento, y a los 30 días se borran. Sin interfaz: se prueba en ios/pruebas. */
#import "KVFichero.h"

NS_ASSUME_NONNULL_BEGIN

NSURL *KVSesiones(void);                    /* la carpeta */

/* Donde se leen y se escriben, en orden. No es KVFicheros(): recientes puede esperar ahí a un sitio que no responde. */
dispatch_queue_t KVColaSesiones(void);

/* Lo pendiente de una ventana; nil si no hay nada. Mientras se guarda, aunque no quede nada: haberlo deshecho cuenta. Hilo
 * de interfaz. */
NSDictionary *_Nullable KVSesionDe(KVApertura *ap, KVGuardado *g);
/* Estas tres no esperan. */
void KVSesionEscribir(NSString *n, NSDictionary *_Nullable s);                      /* nil: la borra */
void KVSesionPasar(NSString *n, NSDictionary *_Nullable s, NSString *de);           /* y borra `de`, solo si `n` ha quedado escrita */
void KVSesionNoSeGuarda(NSString *n);                                               /* olvida lo de KVSesionGuardando */
/* Antes de poner `nuevo` en su sitio: si la aplicación se cierra justo entonces, al volver se reconoce el fichero y no se
 * ofrece otra vez lo que ya lleva dentro. `s`: lo que se está guardando. Bloquea. */
void KVSesionGuardando(NSString *n, NSDictionary *_Nullable s, NSURL *nuevo);

/* Cambios de antes para un documento que se acaba de abrir. */
@interface KVRecuperable : NSObject
@property (nonatomic, readonly) NSString *fichero;
@property (nonatomic, readonly) BOOL cambiado;              /* el documento ya no es el mismo: que decida quien los hizo */
@property (nonatomic, readonly) NSArray *campos, *notas;    /* para `deLista:` */
@property (nonatomic, readonly) NSArray<NSString *> *perdidos; /* lo escrito que ya no tiene sitio en el documento */
/* Los que hay para `ap`, del más nuevo al más viejo, sin mirar los de `salvo`; `propia`, la de esta ventana, aunque no lo parezca. Bloquea. */
+ (NSArray<KVRecuperable *> *)para:(KVApertura *)ap propia:(nullable NSString *)propia salvo:(NSSet<NSString *> *)salvo;
/* En un documento que ha cambiado los números son otros: busca cada campo por su nombre y cada nota por lo que es. Bloquea. */
- (void)ajustar:(kv_doc *)d;
@end

/* El documento de esa sesión, si quedaron cambios. */
NSString *_Nullable KVSesionNombre(id _Nullable n);
NSString *_Nullable KVSesionRuta(id _Nullable n);
/* Borra las de hace más de 30 días, salvo esas. Bloquea. */
void KVSesionesLimpiar(NSSet<NSString *> *salvo);

NS_ASSUME_NONNULL_END
