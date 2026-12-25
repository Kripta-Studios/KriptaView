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

NS_ASSUME_NONNULL_END
