/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los colores y las piezas de la interfaz, iguales en todas las plataformas (android/res/values/colores.xml). */
#import "KVComun.h"

typedef enum KVTonos {
    TonoAcento = 0, TonoSobreAcento, TonoAcentoSuave, TonoSobreAcentoSuave, TonoSuperficie, TonoSuperficieAlta,
    TonoSuperficieMasAlta, TonoTexto, TonoTextoSuave, TonoContorno, TonoError, TonoNinguno
} KVTonos;
/* Claro u oscuro según donde se dibuje; con contraste alto, los del sistema. */
NSColor *KVTono(KVTonos t);

NSImage *KVSimbolo(NSString *nombre, NSString *texto, CGFloat cuerpo);
NSTextField *KVRotulo(NSString *s, CGFloat cuerpo, KVTonos t, BOOL medio);
/* `s` en `lineas` renglones de ese ancho; lo que sobre se quita del medio, que en un nombre es lo que menos dice. */
NSString *KVEncoger(NSString *s, NSFont *f, CGFloat ancho, int lineas);
void KVAnunciar(NSString *s); /* a VoiceOver */

/* Botón plano con las esquinas redondas: se aclara al pasar por encima y al pulsarlo. */
@interface KVBoton : NSButton
@property (nonatomic) KVTonos fondo, tinta;
@property (nonatomic) CGFloat radio, alto, lados; /* lados: hueco a izquierda y derecha */
@property (nonatomic, copy) void (^al)(void);
+ (instancetype)titulo:(NSString *)t simbolo:(NSString *)s al:(void (^)(void))al;
+ (instancetype)icono:(NSString *)s texto:(NSString *)t al:(void (^)(void))al; /* solo el icono; `texto`, para la ayuda y VoiceOver */
@end

/* Una opción entre varias, en una fila. */
@interface KVSelector : NSView
@property (nonatomic) NSInteger elegida; /* ponerla no avisa */
- (instancetype)initConTextos:(NSArray<NSString *> *)t simbolos:(NSArray<NSString *> *)s rotulo:(NSString *)rotulo al:(void (^)(NSInteger))al;
@end

/* El dibujo del icono, de un color: una hoja con el ojo de una cerradura. */
@interface KVDibujo : NSView @end
