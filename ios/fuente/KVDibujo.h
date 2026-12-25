/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo que se ve encima de una página y aún no está en ella: campos rellenos, anotaciones sin guardar y resultados de la
 * búsqueda. Casi todo son trazados de Core Animation en puntos de la página: al moverla o ampliarla no se vuelven a dibujar. */
#import <UIKit/UIKit.h>
#import "KVDoc.h"

NS_ASSUME_NONNULL_BEGIN

typedef struct KVTinte {
    int tema;
    uint32_t papel;
    BOOL oscuro;
    float zoom;             /* aproximado: solo para bordes que no deben engordar */
} KVTinte;
KVTinte KVTinteDe(int tema, double zoom);

CAShapeLayer *KVForma(CGPathRef p, UIColor *_Nullable relleno, UIColor *_Nullable linea, CGFloat grosor);
/* Suave y pasando por todos los puntos (Catmull-Rom). */
void KVCurva(CGMutablePathRef s, const kv_punto *v, int n);
/* Los cuadriláteros, algo agrandados si `margen` > 0. */
CGPathRef KVRutaDeCuads(const kv_cuad *q, int n, CGFloat margen, CGFloat radio) CF_RETURNS_RETAINED;

/* Lo que no tapa la página, sino que se mezcla con ella: los resaltados. Core Animation no lo hace de una forma documentada
 * en iOS, así que se compone aquí con el dibujo de cada tesela. */
@interface KVMezcla : NSObject
@property (nonatomic, readonly) CGPathRef ruta;         /* en puntos de la página */
@property (nonatomic, readonly) uint32_t por, mas;      /* lo que hay debajo, por uno y más el otro */
@property (nonatomic, readonly) BOOL deshace;           /* al revés: menos uno y entre el otro */
@end
/* `parte` de esa superficie, en píxeles, con las mezclas encima. `m`: de puntos de la página a píxeles de la superficie. */
CGImageRef _Nullable KVMezclar(IOSurfaceRef s, CGRect parte, NSArray<KVMezcla *> *v, CGAffineTransform m) CF_RETURNS_RETAINED;

/* Una ficha pendiente, como quedará al guardarla: lo que va encima, en la capa, y lo que se mezcla, en la lista. */
void KVDibujarFicha(CALayer *en, NSMutableArray<KVMezcla *> *mezclas, KVFicha *f, KVTinte t);
/* Un campo rellenado y sin guardar. */
void KVDibujarCampo(CALayer *en, KVCampo *k, KVFormulario *f, KVTinte t);

NS_ASSUME_NONNULL_END
