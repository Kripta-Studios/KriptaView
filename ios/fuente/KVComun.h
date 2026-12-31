/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las piezas con las que está hecha la interfaz: textos, colores, iconos, letra, botones y avisos. */
#import <UIKit/UIKit.h>
#import "KVFichero.h"

NS_ASSUME_NONNULL_BEGIN

/* ---------- textos ---------- */

NSString *L(NSString *clave);
#ifdef KV_GUION /* solo en las pruebas: lo recoge simulador.sh */
#define KVTraza(...) NSLog(@"kv: " __VA_ARGS__)
#else
#define KVTraza(...) ((void)0)
#endif
/* `inputView` de lo que recibe teclas pero no texto. Desde iOS 26, al abrir un menú sale el teclado de quien las
 * recibe. nil si no las recibe él: un campo de texto que tenga dentro conserva el suyo. */
UIView *_Nullable KVSinTeclado(UIResponder *r);
NSString *LF(NSString *clave, ...);                 /* con formato */
NSString *LN(NSString *clave, int n);               /* «1 página», «3 páginas» */
NSString *KVTamano(int64_t bytes);

/* ---------- colores (los de INTERFAZ_2.0.md) ---------- */

typedef NS_ENUM(NSInteger, KVColor) {
    KVAcento, KVSobreAcento, KVAcentoSuave, KVSobreAcentoSuave, KVPlano, KVPlanoAlto, KVPlanoMasAlto,
    KVTexto, KVTextoSuave, KVContorno, KVError, KVMesa, KVHallazgo, KVHallazgoActual, KVTransparente
};
UIColor *KVPintura(KVColor c);
UIColor *KVDeRGB(uint32_t rgb, CGFloat alfa);

/* ---------- letra e iconos ---------- */

UIFont *KVLetraDe(CGFloat puntos, BOOL medio);      /* crece con el tamaño de letra del sistema */
UIFont *KVLetraBarra(CGFloat p, BOOL fija);         /* la de los botones de las barras, que crece solo hasta donde caben */
UIFont *KVLetraFija(CGFloat puntos, BOOL medio);    /* con las cifras del mismo ancho */
/* Los de Android (ic_*), de 24 puntos si no se dice otra cosa; se tiñen. */
UIImage *_Nullable KVIconoDe(NSString *nombre);
UIImage *_Nullable KVIconoGrande(NSString *nombre, CGFloat lado);

/* ---------- piezas ---------- */

UILabel *KVRotulo(CGFloat puntos, KVColor color, BOOL medio);
UIButton *KVBotonIcono(NSString *icono, NSString *texto, void (^_Nullable al)(UIButton *b));
UIButton *KVBoton(NSString *texto, BOOL lleno, void (^al)(UIButton *b));
void KVFondoPulsable(UIButton *b, KVColor color, CGFloat radio);
UIStackView *KVFila(NSArray<UIView *> *v);
UIStackView *KVColumna(NSArray<UIView *> *v);
void KVPegar(UIView *dentro, UIView *fuera, UIEdgeInsets margen);   /* los cuatro bordes */
void KVAparecer(UIView *v, BOOL si, NSTimeInterval dura);
UIView *KVApartado(NSString *texto);

/* Una opción entre varias, en una fila. */
@interface KVSelector : UIControl
- (instancetype)initCon:(NSArray<NSString *> *)textos iconos:(nullable NSArray<NSString *> *)iconos elegido:(NSInteger)i al:(void (^)(NSInteger i))al;
@property (nonatomic) NSInteger elegido;
@end

/* Aviso corto que se va solo; VoiceOver lo lee. */
void KVAviso(UIView *en, NSString *_Nullable texto); /* con nil, quita el que haya */
/* Lo que, si hay que quitarlo de en medio, se da por hecho en vez de perderse. */
@protocol KVAcabable <NSObject>
- (void)acabarYa;
@end
/* Tiempo para acabar aunque se pase a otra aplicación; al terminar se llama a lo que devuelve. Hilo principal. */
dispatch_block_t KVSinCortar(void);
UIAlertAction *KVAccion(NSString *texto, UIAlertActionStyle estilo, void (^_Nullable al)(void));

/* ---------- ajustes de la aplicación ---------- */

@interface KVAjustes : NSObject
@property (class, nonatomic) NSInteger aspecto;     /* 0 sistema, 1 claro, 2 oscuro; cambia en el acto en todas las ventanas */
@property (class, nonatomic) int tema;              /* los colores de la página */
@property (class, nonatomic) uint32_t colorPropio;
@property (class, nonatomic) NSInteger modo;        /* 0 continua, 1 por páginas, 2 doble */
@property (class, nonatomic) BOOL dobleGirar, portada;
@property (class, nonatomic) NSInteger pestana;
/* El panel lateral del iPad: si está abierto, su pestaña y lo ancho que es. */
@property (class, nonatomic) BOOL lateral;
@property (class, nonatomic) NSInteger pestanaLateral;
@property (class, nonatomic) CGFloat anchoLateral;
+ (void)aplicarAspecto:(UIWindow *)w;
@end

NS_ASSUME_NONNULL_END
