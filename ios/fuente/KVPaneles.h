/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los paneles: una hoja que sube desde abajo en el iPhone y un globo junto al botón en el iPad. */
#import "KVComun.h"
#import "KVFirmas.h"

NS_ASSUME_NONNULL_BEGIN

@interface KVHoja : UIViewController
@property (nonatomic, copy, nullable) dispatch_block_t alCerrar;    /* también si la cierra el usuario */
/* `alta`: ocupa casi toda la pantalla y el contenido se desplaza por su cuenta. Si no, lo que mida, y se desplaza si no cabe. */
- (instancetype)initCon:(UIView *)contenido nombre:(NSString *)nombre alta:(BOOL)alta;
/* `detras`: se sigue viendo y tocando lo de detrás, sin velo. */
- (void)salirDe:(UIView *)origen caja:(CGRect)caja detras:(BOOL)detras;
@end

@interface KVPanelPaginas : UIView
@property (nonatomic, copy) void (^alPagina)(int p);
@property (nonatomic, copy) void (^alEntrada)(KVEntrada *e);
@property (nonatomic, copy) void (^alQuitarMarca)(int p);
@property (nonatomic, readonly) NSInteger pestana;
- (instancetype)initCon:(KVDoc *)d actual:(int)p etiquetas:(nullable NSArray *)e indice:(nullable NSArray<KVEntrada *> *)i
                 marcas:(KVMarcas *)m pestana:(NSInteger)cual alLeer:(void (^)(NSArray<KVEntrada *> *))leido;
- (void)repintar;                               /* han llegado miniaturas */
- (void)sinPestanas;                            /* las pone quien lo lleva dentro */
- (void)ensenar:(NSInteger)cual;
- (void)actual:(int)p;                          /* se ha pasado a otra página: se marca y se deja a la vista */
@end

/* El del iPad, fijo a un lado de la página: páginas, índice y marcadores y, si el documento los tiene, capas y adjuntos. */
@interface KVLateral : UIView
@property (nonatomic, readonly, nullable) KVPanelPaginas *paginas;
@property (nonatomic, readonly) NSInteger pestana;          /* 0 páginas, 1 índice, 2 marcadores, 3 capas, 4 adjuntos */
@property (nonatomic, copy) void (^alPestana)(NSInteger i);
@property (nonatomic, copy) UIView *_Nullable (^contenido)(NSInteger i);    /* las capas y los adjuntos, al pedirlos */
@property (nonatomic, copy) void (^alAncho)(CGFloat w, BOOL fin);
- (void)poner:(nullable KVPanelPaginas *)p capas:(BOOL)capas adjuntos:(BOOL)adjuntos;
- (BOOL)hay:(NSInteger)i;
- (void)ensenar:(NSInteger)i;
- (void)arriba:(CGFloat)y izquierda:(CGFloat)x;             /* lo que tapan las barras y el sistema */
@end

/* Ajustes de lectura. */
UIView *KVPanelAjustes(void (^alTema)(int tema), void (^alModo)(void), void (^alGirar)(void));
UIView *KVPanelCapas(KVDoc *d, void (^alCambiar)(void));
UIView *KVPanelAdjuntos(NSArray<KVAdjunto *> *v, void (^al)(KVAdjunto *a));
UIView *KVPanelFirmas(NSArray<KVFirma *> *v, void (^alPagina)(int p));
UIView *KVPanelPropiedades(NSArray<NSArray<NSString *> *> *v);   /* nombre y valor */
/* `escribir`: hay también «Escribir otro valor…», que da nil. */
UIView *KVPanelOpciones(NSString *_Nullable titulo, NSArray<NSString *> *v, NSString *_Nullable puesta, BOOL escribir, void (^al)(NSString *_Nullable s));

/* Círculo de color, para elegirlo. */
UIImage *KVCirculo(int color, CGFloat lado, BOOL puesto);
NSString *KVNombreColor(int color);

/* Los atajos de teclado, por grupos: @[grupo, tecla, acción, tecla, acción...]. */
UIView *KVPanelAtajos(NSArray<NSArray<NSString *> *> *v);

NS_ASSUME_NONNULL_END
