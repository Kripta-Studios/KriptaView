/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVPintor.h"

@class KVVisor, KVLienzo;

@protocol KVVisorDelegado <NSObject>
- (void)visorCambio:(KVVisor *)v;                    /* página, zoom, modo, giro o tema */
- (void)visor:(KVVisor *)v saltoDesde:(int)pagina;   /* por un enlace, el índice o un número de página */
- (void)visor:(KVVisor *)v tirando:(NSRect)tirador;  /* de la barra de desplazamiento; NSZeroRect al soltarla */
- (void)visorHayDibujo:(KVVisor *)v;                 /* el motor ha terminado algo: quizá una miniatura */
- (void)visor:(KVVisor *)v aviso:(NSString *)texto;  /* lo que hay bajo el ratón; nil, nada */
- (void)visor:(KVVisor *)v decir:(NSString *)texto;  /* algo que ha pasado: un aviso que se va solo */
- (void)visor:(KVVisor *)v buscar:(NSString *)texto; /* desde el menú contextual */
- (BOOL)visor:(KVVisor *)v tecla:(NSEvent *)e;       /* YES: ya está atendida */
@end

/* Una hoja visible, en coordenadas del lienzo (puntos de pantalla, y hacia abajo). */
typedef struct KVHoja { int pagina; CGRect caja; } KVHoja;

/* El documento en pantalla.
 *
 * Un NSScrollView da la inercia, el rebote y las barras del sistema; kv_vista decide dónde cae cada página y
 * kv_teselas pinta en segundo plano en superficies IOSurface que se ponen tal cual como contenido de un CALayer.
 * Mientras las teselas a la vista no cambien, desplazarse no redibuja nada: solo se mueve el origen del recorte.
 * Las capas tienen coordenadas de documento; comprobado que son exactas al píxel a 10^9 puntos del origen. */
@interface KVVisor : NSScrollView
@property (nonatomic, weak) id<KVVisorDelegado> delegado;
@property (nonatomic, readonly) KVFichero *fichero;
@property (nonatomic, readonly) KVPintor *pintor;
@property (nonatomic, readonly) kv_vista *vista;
@property (nonatomic, readonly) KVLienzo *lienzo;
@property (nonatomic, readonly) double escala;       /* píxeles por punto de pantalla */
@property (nonatomic) kv_tema tema;
@property (nonatomic) BOOL presentacion;             /* fondo negro y sin sombras */
@property (nonatomic, readonly) BOOL enGesto;        /* el zoom o la ventana están cambiando */
@property (nonatomic, readonly) BOOL enMovimiento;           /* se está desplazando, aunque sea por animación */
@property (nonatomic) BOOL dormido;                  /* no se ve: suelta la memoria */
@property (nonatomic, readonly) kv_modo modo;
@property (nonatomic, readonly) int columnas;        /* las elegidas */
@property (nonatomic) BOOL dobleAncha;               /* de dos en dos si la ventana es apaisada, aunque se haya elegido una */
@property (nonatomic, readonly) BOOL portada;
@property (nonatomic, readonly) int pagina;
@property (nonatomic, readonly) const KVHoja *hojas; /* las visibles */
@property (nonatomic, readonly) int nHojas;

/* `estado`: el de otra sesión; nil, desde el principio. */
- (void)ponerFichero:(KVFichero *)f estado:(NSDictionary *)estado;
- (void)recargar:(KVFichero *)f;           /* el mismo documento, que ha cambiado: no se mueve de sitio */
/* Las páginas, dibujadas desde una copia con cambios sin guardar; lo demás sigue saliendo de `fichero`. */
- (void)dibujarCon:(KVFichero *)copia;
- (NSDictionary *)estado;
- (void)capasCambiadas;                    /* se han encendido o apagado: todo se vuelve a pedir */
- (void)cerrar;

- (void)irAPagina:(int)p;                  /* apunta en el historial */
- (void)irA:(const kv_destino *)d;
/* Que se vea `c` sin que lo tape `tapa` (en puntos, desde la esquina de arriba de lo visible). Devuelve dónde ha quedado. */
- (NSRect)mostrarPagina:(int)p caja:(kv_rect)c tapa:(NSRect)tapa;
- (void)pasarPagina:(int)n;                /* +1, -1: por filas */
- (void)atras;
- (void)adelante;
- (void)zoomPaso:(int)n;
- (void)zoomA:(double)z;
- (void)encuadrar:(kv_rect)caja pagina:(int)p desde:(NSPoint)punto; /* punto, en el lienzo */
- (void)ajustar:(kv_ajuste)a;
- (void)girar:(int)grados;
- (void)modo:(kv_modo)m columnas:(int)c portada:(BOOL)p;
- (void)desplazar:(double)dy horizontal:(double)dx; /* puntos, animado */
- (void)desplazarPantalla:(double)pantallas;        /* 1 = una pantalla menos un poco de contexto */
- (void)irAlPrincipio:(BOOL)principio;
- (void)gestoZoom:(NSEvent *)e;
- (void)fotograma;
@property (nonatomic, readonly) BOOL completo; /* no queda nada por pintar a la vista */

/* Del lienzo a la página y al revés. */
- (BOOL)punto:(NSPoint)p enPagina:(int *)pag x:(float *)x y:(float *)y;
- (CGPoint)puntoX:(float)x y:(float)y enHoja:(const KVHoja *)h;
@end
