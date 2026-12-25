/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que hay en las páginas y lo que el usuario cambia en ellas: enlaces, adjuntos, capas, campos y anotaciones. Solo
 * Foundation: se prueba sin pantalla (ios/pruebas). Las coordenadas, en puntos de la página como se ve. */
#import <Foundation/Foundation.h>
#include "kv.h"

NS_ASSUME_NONNULL_BEGIN

/* Una cadena del núcleo; la libera. */
NSString *_Nullable KVCadena(char *_Nullable s);

/* Algo que se puede tocar en una página. */
@interface KVCaja : NSObject
@property (nonatomic) kv_rect caja;
- (float)distanciaA:(kv_punto)p;
/* La más cercana al punto de las que valen; si varias se tapan, la última, que es la de encima. */
+ (nullable id)en:(NSArray *)v punto:(kv_punto)p margen:(float)margen vale:(BOOL (^_Nullable)(id))vale;
@end

/* ---------- formato ---------- */

/* Fecha de los metadatos: ISO 8601, entera o hasta donde llegue (2024, 2024-01...), o la de los PDF. */
NSDate *_Nullable KVFecha(NSString *_Nullable s);
/* Página (desde 0) que pide el usuario: un número o la etiqueta de la página (NSNull, sin ella). -1 si no hay. */
int KVPaginaPedida(NSString *s, int paginas, NSArray *_Nullable etiquetas);
/* Solo se abren fuera direcciones que un PDF puede llevar sin peligro. */
BOOL KVEnlaceSeguro(NSString *uri);
NSString *KVTextoParaCopiar(NSString *s);
/* Texto cortado a mano a un ancho fijo: une las líneas de cada párrafo, que en una pantalla estrecha se volverían a partir. */
NSString *KVReunir(NSString *s);
/* De `n` cosas seguidas, la primera de las `tope` que se atienden para que `actual` quede en medio. */
int KVPrimera(int n, int actual, int tope);

/* ---------- adjuntos, enlaces y capas ---------- */

/* Un fichero que va dentro del documento. Solo se guarda donde diga el usuario: nunca se abre desde aquí. */
@interface KVAdjunto : KVCaja
@property (nonatomic) int num;
@property (nonatomic, copy) NSString *nombre;
@property (nonatomic, copy, nullable) NSString *descripcion;
@property (nonatomic) int64_t largo;    /* en bytes, según el documento; -1 si no lo dice */
+ (NSArray<KVAdjunto *> *)leer:(kv_doc *)d pagina:(int)p;   /* p -1: los del documento. Bloquea */
@end
/* Lo más que se escribe de un adjunto: uno que dice ser pequeño puede descomprimirse en algo enorme. */
enum { KV_TOPE_ADJUNTO = 1 << 30 };

@interface KVEnlace : KVCaja
@property (nonatomic) kv_destino destino;
@property (nonatomic, copy, nullable) NSString *uri;
@property (nonatomic, strong, nullable) KVAdjunto *adjunto;  /* si es un fichero de dentro, y no un enlace */
@end

@interface KVEntrada : NSObject         /* del índice */
@property (nonatomic, copy) NSString *titulo;
@property (nonatomic) int nivel;
@property (nonatomic) BOOL abierta, conHijas;
@property (nonatomic) kv_destino destino;
@property (nonatomic, copy, nullable) NSString *uri;
+ (NSArray<KVEntrada *> *)leer:(kv_doc *)d;                 /* bloquea */
@end

@interface KVCapa : NSObject
@property (nonatomic) int num, nivel, grupo;                /* num 0: es un rótulo */
@property (nonatomic) BOOL encendida, bloqueada, aparte;
@property (nonatomic, copy) NSString *nombre;
+ (NSArray<KVCapa *> *)leer:(kv_doc *)d;                    /* bloquea la primera vez; después, no */
/* Deja las de otra versión del mismo documento como están en esta. */
+ (void)llevarDe:(kv_doc *)de a:(kv_doc *)a;
@end

/* ---------- formularios ---------- */

@interface KVRenglon : NSObject
@property (nonatomic, copy) NSString *texto;
@property (nonatomic) float x, base, ancho;
@end

/* El texto de un campo, colocado como lo dejará el núcleo al guardar (kv_formularios.c): los mismos renglones en el mismo
 * sitio y con los anchos de Helvetica o de Courier, aunque en pantalla se dibuje con la letra del sistema. En puntos y
 * desde la esquina de arriba a la izquierda del campo, con el texto derecho. */
@interface KVLetra : NSObject
@property (nonatomic) float cuerpo, paso, elegida;          /* elegida: en una lista, dónde empieza la suya; -1, no hay */
@property (nonatomic) BOOL rojo;
@property (nonatomic, strong) NSMutableArray<KVRenglon *> *renglones;
@end

@interface KVCampo : KVCaja
@property (nonatomic, readonly) const kv_campo *c;          /* los datos del núcleo, mientras viva */
@property (nonatomic, readonly) int pagina;
@property (nonatomic, readonly) NSString *nombre, *valor;
@property (nonatomic, readonly) NSArray<NSString *> *opciones;
@property (nonatomic, readonly) BOOL rellenable, marcable, escribible, variasLineas;
@property (nonatomic, readonly) NSString *clave;            /* los que la comparten son el mismo campo */
@property (nonatomic, readonly) NSString *etiqueta;         /* cómo llamarlo ante quien lo rellena */
@property (nonatomic, readonly) float ancho, alto;          /* con el texto derecho */
- (KVLetra *)componer:(NSString *)valor;
+ (NSArray<KVCampo *> *)leer:(kv_doc *)d pagina:(int)p;     /* bloquea */
@end

@interface KVCambio : NSObject
@property (nonatomic, readonly) int num;
@property (nonatomic, readonly) NSString *valor;            /* texto u opción; en casillas y radios, lo que representa la marcada */
@property (nonatomic, readonly) BOOL marcable, marca;
@end

/* «campo: lo escrito», o lo que haya de las dos cosas. */
NSString *KVDecirCampo(NSString *clave, BOOL marcable, NSString *valor);

/* Lo que se ha rellenado y aún no se ha guardado. Los campos con el mismo nombre son uno solo repetido por el documento, o
 * un grupo del que se marca una opción, así que hay como mucho un cambio por nombre. Solo del hilo de interfaz. */
@interface KVFormulario : NSObject
@property (nonatomic, readonly) BOOL hay;
/* Los totales que cambian con lo rellenado (kv_doc_calcular), por nombre de campo: los escribe el núcleo al guardar. */
@property (nonatomic, copy, nullable) NSDictionary<NSString *, NSString *> *calculados;
- (BOOL)marcado:(KVCampo *)c;
- (NSString *)valor:(KVCampo *)c;
- (BOOL)distinto:(KVCampo *)c;          /* ¿se ve otra cosa que lo que hay en el documento? */
- (BOOL)pulsar:(KVCampo *)c de:(NSArray<KVCampo *> *)pagina; /* casilla o radio. NO: no cambia nada */
- (void)escribir:(NSString *)s en:(KVCampo *)c;
/* Para guardar: lo que hay que escribir; después, `guardados` o `noGuardados`. */
- (NSArray<KVCambio *> *)foto;
- (NSArray<KVCambio *> *)cambios;
- (void)guardados;
- (void)noGuardados;
/* Por si el sistema cierra la aplicación, para una lista de propiedades: [clave, número, marcable, marca, valor]. */
- (NSArray *)aLista;
/* Lo que ya se haya cambiado aquí se queda como está; devuelve, para decirlo, lo que por eso no se ha puesto. */
- (NSArray<NSString *> *)deLista:(NSArray *)v;
@end

/* ---------- anotaciones ---------- */

enum { KV_AMARILLA = 0xffd85c, KV_SUBRAYAR = 0x2866cd, KV_TACHAR = 0xc43830 };
/* Los de resaltar y los demás; el primero, el que se usa si no se elige. */
extern const int KV_CLAROS[4], KV_VIVOS[4];
#define KV_GROSOR 2.0f

/* Una anotación, del documento o por guardar. No se modifica: cambiarla da otra. */
@interface KVNota : KVCaja
@property (nonatomic, readonly) int pagina, num, color;     /* num: su id si ya está en el documento. color -1: no lo dice */
@property (nonatomic, readonly) kv_nota_clase clase;
@property (nonatomic, readonly) float opacidad, grosor;
@property (nonatomic, readonly, nullable) NSString *autor, *texto, *fecha;
@property (nonatomic, readonly, nullable) NSData *cuadros;  /* kv_cuad: resaltado, subrayado y tachado */
@property (nonatomic, readonly, nullable) NSData *puntos;   /* kv_punto de todos los tramos, y cuántos tiene cada uno */
@property (nonatomic, readonly, nullable) NSData *tramos;
@property (nonatomic, readonly) BOOL conTexto, marca, completa, cambiable, recolorea;
+ (instancetype)marca:(kv_nota_clase)k pagina:(int)p color:(int)color cuadros:(NSData *)q texto:(nullable NSString *)s;
+ (instancetype)iconoEn:(int)p punto:(kv_punto)x ancho:(float)w alto:(float)h texto:(NSString *)s;
+ (instancetype)trazoEn:(int)p color:(int)color grosor:(float)g puntos:(NSData *)v;
- (KVNota *)conTramo:(NSData *)v;
- (KVNota *)conColor:(int)color texto:(nullable NSString *)s;
- (BOOL)tocable:(BOOL)seGuarda;
- (BOOL)mismoDibujo:(KVNota *)n;
/* Los colores entre los que se elige; el primero, el de su clase. */
+ (NSArray<NSNumber *> *)coloresDe:(kv_nota_clase)k;
+ (NSArray<KVNota *> *)leer:(kv_doc *)d pagina:(int)p;      /* bloquea */
- (NSDictionary *)aLista;
+ (nullable KVNota *)deLista:(id)d;
@end

/* Una anotación de principio a fin, aunque al guardarla cambie de sitio en el fichero. */
@interface KVFicha : NSObject
@property (nonatomic, readonly, nullable) KVNota *antes;    /* en el documento abierto; nil si no está */
@property (nonatomic, readonly, nullable) KVNota *ahora;    /* como se quiere; nil si se ha borrado */
@property (nonatomic, readonly) BOOL pendiente;
@property (nonatomic, readonly) int pagina;
@property (nonatomic, readonly) NSString *clave;            /* la misma si pasa por el fichero de sesión */
@end

/* Las que se han tocado: cómo están en el documento y cómo tienen que quedar. Lo pendiente de guardar es la diferencia,
 * así que da igual en qué orden se cambie, se deshaga o se guarde. Solo del hilo de interfaz. */
@interface KVAnotaciones : NSObject
@property (nonatomic, readonly) NSArray<KVFicha *> *fichas;
@property (nonatomic, readonly) BOOL hay, puedeDeshacer, puedeRehacer;
@property (nonatomic, readonly) NSUInteger version;         /* cambia con cada cambio: para no volver a dibujarlas en vano */
- (KVFicha *)ficha:(KVNota *)n;                             /* la de una leída del documento */
- (nullable KVNota *)ahora:(KVNota *)n;                     /* una leída, como tiene que quedar; nil si se ha borrado */
- (nullable KVFicha *)en:(int)pagina notas:(NSArray<KVNota *> *)delDocumento seGuarda:(BOOL)si punto:(kv_punto)p margen:(float)m;
- (NSArray<KVFicha *> *)nuevas:(int)pagina;
- (KVFicha *)anadir:(KVNota *)n;
- (void)cambiar:(KVFicha *)f color:(int)color texto:(nullable NSString *)s;
- (void)borrar:(KVFicha *)f;
/* Un tramo a mano. Los que se hacen seguidos, con el mismo color y en la misma página, son una sola anotación. */
- (void)trazar:(int)pagina color:(int)color grosor:(float)g puntos:(NSData *)v;
- (void)acabarDibujo;
- (int)deshacer;                                            /* la página en la que ha cambiado algo, o -1 */
- (int)rehacer;
- (void)noGuardadas;
/* La que se está escribiendo, que aún no cuenta: solo va en `aLista`. `f`, si es de una que ya estaba; nil, ya no hay. */
- (void)borrador:(nullable KVNota *)n de:(nullable KVFicha *)f clave:(nullable NSString *)clave;
@property (nonatomic, readonly, nullable) KVNota *borrador;
/* Cada una, [número, antes, ahora, clave], con @NO donde no hay. */
- (NSArray *)aLista;
/* Sin las que caigan fuera. Las que ya se hayan cambiado aquí se quedan como están; devuelve los textos que por eso no se han
 * puesto. */
- (NSArray<NSString *> *)deLista:(NSArray *)v paginas:(int)n;
@end

/* ---------- guardar ---------- */

/* Los cambios que se escriben de una vez en un documento nuevo, tal como estaban al empezar. */
@interface KVEdicion : NSObject
@property (nonatomic, readonly) BOOL vacia;
- (instancetype)initConFormulario:(KVFormulario *)f notas:(KVAnotaciones *)a; /* hilo de interfaz */
- (kv_err)escribir:(kv_doc *)d en:(NSString *)ruta;                           /* bloquea */
/* En el hilo de interfaz, cuando el documento abierto ya es el nuevo. */
- (void)guardada;
@end

NS_ASSUME_NONNULL_END
