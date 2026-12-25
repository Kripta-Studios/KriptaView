/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVOrdenes.h"
#import "KVVisor.h"

@class KVDocumento, KVBuscador, KVLateral;

/* La ventana de un documento: barra, panel lateral, búsqueda, indicadores y órdenes de menú. */
@interface KVVentana : NSWindowController <NSWindowDelegate, NSToolbarDelegate, NSMenuItemValidation, KVVisorDelegado, KVOrdenesVentana>
@property (nonatomic, readonly) KVVisor *visor;
@property (nonatomic, readonly) KVBuscador *buscador;
@property (nonatomic, readonly) KVLateral *lateral;
+ (void)adelantar;       /* deja una hecha para el documento que se está abriendo */
+ (instancetype)nueva;
- (void)ensenar;         /* cuando la primera página está dibujada, o enseguida si tarda */
- (void)prepararPara:(KVDocumento *)d;
- (void)documentoListo:(BOOL)recarga;
- (void)pedirClave;
- (NSDictionary *)estado;
- (void)alternarPresentacion;
- (void)tema:(kv_tema)t;         /* de todas las ventanas */
- (void)dobleAncha:(BOOL)si;     /* también */
- (void)disponer:(kv_modo)m columnas:(int)c portada:(BOOL)p;
- (void)decir:(NSString *)s;     /* un aviso que se va solo */
- (void)cambios;                 /* quizá hay algo que guardar, o ya no */
@end

/* Fondo translúcido para lo que flota sobre el documento. */
NSView *KVCristal(NSView *contenido, CGFloat radio);
