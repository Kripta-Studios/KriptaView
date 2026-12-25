/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVLienzo.h"

/* Una anotación, del documento o por guardar. No cambia una vez creada: cambiarla da otra. En puntos de la página como se ve. */
@interface KVNota : NSObject {
@public
    int pagina, ident;           /* ident: kv_nota.id de las leídas; 0, no se puede cambiar */
    kv_nota_clase clase;
    int color;                   /* 0xRRGGBB; -1: no lo dice */
    float opacidad, grosor;
    kv_rect caja;
    NSString *autor, *texto, *fecha;
    NSData *cuadros;             /* kv_cuad */
    NSData *puntos, *tramos;     /* kv_punto, y cuántos tiene cada tramo (int) */
    BOOL recolorea;
}
- (NSString *)nombre;            /* «Resaltado de Ana» */
@end

/* Todo lo que se escribe de una vez en el fichero. Las notas las pone KVNotas y los campos, quien la pide. */
@interface KVEdicion : NSObject { @public NSArray<KVCambio *> *campos; }
- (BOOL)vacia;
- (kv_edicion)notas;             /* sin los campos; vale mientras viva este objeto */
@end

/* Las anotaciones que se han tocado: cómo están en el documento y cómo tienen que quedar.
 *
 * Las nuevas se dibujan aquí, en capas encima de la página y con los mismos trazos que kv_anotaciones.c. Las que ya estaban
 * forman parte del dibujo de la página: si se cambian o se borran, se dibuja desde una copia que ya lleva el cambio. */
@interface KVNotas : NSObject <KVOrdenesNotas, NSMenuItemValidation>
- (instancetype)initEn:(KVLienzo *)l;
@property (nonatomic, readonly) BOOL activo;    /* se está dibujando o eligiendo dónde va una nota */
@property (nonatomic, readonly) BOOL abierta;   /* la ficha de alguna */
- (void)colocar;                                /* en cada fotograma */
- (void)documentoCambiado:(BOOL)recarga;
- (void)dibujoListo;                            /* las páginas a la vista ya son las nuevas */

/* YES: ya está atendido. */
- (BOOL)raton:(NSEvent *)e;                     /* pulsar, arrastrar y soltar */
- (BOOL)tecla:(NSEvent *)e;
- (BOOL)cursorEn:(NSPoint)p;
- (void)pulsar:(NSPoint)p;                      /* un clic leyendo: abre la que haya */
- (void)alMenu:(NSMenu *)m;                     /* lo que se puede hacer con el texto seleccionado */
+ (void)goma:(BOOL)si;                          /* el lápiz de la tableta está del revés */

- (NSArray<KVNota *> *)de:(int)pagina;          /* como tienen que quedar; el mismo objeto mientras no cambien */
- (KVNota *)notaEn:(NSPoint)p;
- (void)abrir:(KVNota *)n;

- (KVEdicion *)edicion;                         /* lo que aún no está en el fichero */
- (void)guardadas:(KVEdicion *)e;               /* el documento que se va a poner ya las lleva */
- (void)olvidar;
@end

/* Resaltar en cada color; el primero, con ⇧⌘ y esa tecla. */
void KVNotasColores(NSMenu *m, NSString *tecla);
