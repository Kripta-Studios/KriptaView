/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir y guardar ficheros de otras aplicaciones, y los documentos recientes. Sin interfaz: se prueba en ios/pruebas. */
#import "KVDoc.h"

NS_ASSUME_NONNULL_BEGIN

/* ---------- recientes ---------- */

/* Con `alternarDe:`, en su hilo, que es el principal; `object`, el KVMarcas. */
extern NSNotificationName const KVMarcasHanCambiado;
/* Marcadores de un documento, compartidos por todas las ventanas que lo tengan abierto. Cada cambio da una lista nueva, y
 * así se puede escribir en otro hilo la de antes. */
@interface KVMarcas : NSObject
@property (atomic, copy) NSIndexSet *paginas;
- (BOOL)hayDe:(int)desde a:(int)hasta;          /* en [desde, hasta): en doble página, las dos que se ven */
- (void)alternarDe:(int)desde a:(int)hasta;     /* quita los que haya o, si no hay ninguno, marca la primera */
- (void)unir:(NSIndexSet *)v;
@end

@interface KVReciente : NSObject
@property (nonatomic, copy) NSString *ruta, *nombre;
@property (nonatomic, copy, nullable) NSData *permiso;  /* para volver a abrirlo; nil: solo se recuerda la posición */
@property (nonatomic) int64_t tamano;
@property (nonatomic) double fecha;                     /* segundos desde 1970 */
@property (nonatomic) int paginas, pagina, giro;
@property (nonatomic) int leida;                        /* la que decía la barra: `pagina` puede ser la que asomaba por detrás de ella */
@property (nonatomic) float y;                          /* altura de la página (puntos) que quedaba arriba */
@property (nonatomic) float zoom;                       /* 0: ajustado; si no, respecto a ese ajuste */
@property (atomic, strong) KVMarcas *marcas;
@property (nonatomic, readonly) NSString *clave;        /* nombre de fichero para su miniatura */
@property (nonatomic, readonly) float avance;           /* de 0 a 1 */
- (nullable NSURL *)url;                                /* puede bloquear: pregunta a quien lo guarda */
@end

/* Documentos abiertos y por dónde iba cada uno, sus miniaturas y los ajustes de lectura. */
@interface KVAlmacen : NSObject
@property (class, readonly) KVAlmacen *comun;
- (instancetype)initEn:(NSURL *)carpeta;
/* Bloquean la primera vez. */
- (NSArray<KVReciente *> *)visibles;
- (nullable KVReciente *)buscar:(NSString *)ruta nombre:(NSString *)n tamano:(int64_t)t;
/* En su cola, y tal como está ahora; el aviso, en el hilo principal. */
- (void)apuntar:(KVReciente *)x;
- (void)quitar:(KVReciente *)x;
@property (nonatomic, copy, nullable) dispatch_block_t alCambiar;
- (NSURL *)miniaturaDe:(KVReciente *)x;
- (void)hacerMiniatura:(KVDoc *)d de:(KVReciente *)x otra:(BOOL)otra; /* de la primera página. Bloquea */
- (BOOL)escribir;                                       /* en el acto */
@end

/* ---------- abrir ---------- */

typedef struct KVHuella { int64_t tam, ns; } KVHuella;  /* de un fichero, para saber si otro lo ha cambiado */
KVHuella KVHuellaDe(NSURL *u);

@interface KVApertura : NSObject
@property (nonatomic, readonly) NSURL *url;
@property (nonatomic, readonly) NSString *nombre;
@property (nonatomic, readonly) int64_t tamano;
@property (nonatomic, strong, nullable) KVDoc *doc;
@property (nonatomic, strong, nullable) KVReciente *entrada;
@property (nonatomic, readonly) BOOL protegido;         /* con contraseña: no se le hace miniatura */
@property (nonatomic, readonly) BOOL escribible;        /* se puede guardar en el mismo sitio */
@property (nonatomic, readonly) KVHuella huella;
- (instancetype)initCon:(NSURL *)u;
/* Bloquea; si el fichero está en la nube, lo trae. `clave`, acabada en cero: se borra aquí. */
- (kv_err)abrir:(nullable NSMutableData *)clave almacen:(KVAlmacen *)a;
/* Una nueva para `u`, donde se acaba de guardar ese documento, con los mismos marcadores. Bloquea. */
- (KVApertura *)mudadaA:(NSURL *)u doc:(KVDoc *)d almacen:(KVAlmacen *)a;
/* Pasa a ser la otra, que ya no vale. Hilo de interfaz. */
- (void)tomar:(KVApertura *)otra;
- (void)tocada:(KVHuella)h;                             /* la hemos cambiado nosotros, sin llegar a guardar */
@end

/* ---------- guardar ---------- */

typedef NS_ENUM(NSInteger, KVGuardar) {
    KVGuardadoBien = 0,
    KVGuardarNucleo,        /* no se ha podido escribir el documento: `error` */
    KVGuardarSinSitio,      /* disco lleno, sin permiso, solo lectura... */
    KVGuardarCambiado,      /* otro lo ha cambiado desde que se abrió */
    KVGuardarCortado,       /* se ha quedado a medias y no se ha podido deshacer: está en el diario */
};

/* Pone `nuevo` en el sitio de `destino`, que queda entero de una versión o de la otra, pase lo que pase. `antes`: cómo
 * estaba al abrirlo; NULL, no se mira. Vuelve con la de ahora si se ha guardado, o si se ha tenido que escribir encima y no ha salido. Bloquea. */
KVGuardar KVColocar(NSURL *nuevo, NSURL *destino, KVHuella *_Nullable antes, NSURL *diario);
/* Lo mismo donde no se deja sustituir el fichero, solo escribir en él: con la versión nueva y la de antes apuntadas en
 * `diario`, para acabar o deshacer aunque se corte a mitad. */
KVGuardar KVEscribirEncima(NSURL *nuevo, NSURL *destino, NSURL *diario);
/* Al arrancar: acaba lo que se cortó, empezando por lo último, y solo si el fichero sigue a medias: si otro lo ha cambiado
 * después, no se toca. Entonces, y cuando en una semana no se ha podido leer, la versión que se guardaba va a `rescate` con
 * otro nombre. Devuelve cuántos ha acabado; en `rescatados`, esos nombres. */
int KVAcabarPendientes(NSURL *diario, NSURL *rescate, NSMutableArray<NSString *> *_Nullable rescatados);
NSURL *KVDiario(void);
extern double KVEsperaSitio; /* segundos que se espera a quien guarda el fichero antes de decir que no se puede */
/* Rutas y nombres, siempre así al guardarlos y al compararlos: el mismo fichero da la «ñ» en un carácter o en dos según de dónde
 * salga su URL. */
NSString *_Nullable KVCompuesta(NSString *_Nullable s);
/* Eso mismo una sola vez y aparte, con el diario de la aplicación. */
void KVAcabarAntes(void);
/* Espera a que acabe si `u` puede ser uno de los que quedaron a medias, 20 segundos como mucho: quien guarda otro puede no
 * responder. Bloquea. */
void KVAcabarAntesDe(NSURL *u);
void KVRescatados(void (^al)(NSArray<NSString *> *nombres)); /* si algo ha ido a Documents, una sola vez, en el hilo principal */
/* `base` recortada hasta que con `cola` quepa en un nombre de fichero. */
NSString *KVNombreCon(NSString *base, NSString *cola);
/* El nombre que se lee de un fichero, como hay que escribirlo en una ruta. */
NSString *KVNombreFichero(NSString *n);
/* Para las pruebas: se llama con lo que lleva escrito encima. */
extern void (^_Nullable KVAlEscribir)(int64_t escritos);

/* Los cambios pendientes de un documento y cómo se guardan. El documento abierto lee de una foto fija de su fichero, así
 * que nunca se escribe en ella: se escribe entero en un temporal, se comprueba que se abre, se pone en su sitio y releva al
 * viejo en la pantalla. Si algo falla, el fichero sigue como estaba y los cambios, en la ventana. */
@interface KVGuardado : NSObject
@property (nonatomic, readonly) KVFormulario *formulario;
@property (nonatomic, readonly) KVAnotaciones *notas;
@property (nonatomic, readonly) BOOL enMarcha, hay;
/* Cambia el documento que se ve por este y, hecho el cambio, llama a `hecho`. */
@property (nonatomic, copy, nullable) void (^relevar)(KVDoc *nuevo, dispatch_block_t hecho);
@property (nonatomic, copy, nullable) void (^alGuardar)(KVGuardar que, kv_err error);
/* En otro hilo, con la versión nueva ya escrita aparte y antes de ponerla en su sitio. */
@property (nonatomic, copy, nullable) void (^antesDeColocar)(NSURL *nuevo);
- (void)guardar:(KVApertura *)ap almacen:(KVAlmacen *)a aunqueHayaCambiado:(BOOL)si;
/* Escribe la copia en un temporal con ese nombre, para llevarla con el selector del sistema; nil si no se ha podido (y se
 * avisa por alGuardar). Después, `llevada:` con el sitio, o nil si se ha cancelado. */
- (void)prepararCopia:(KVApertura *)ap nombre:(NSString *)n lista:(void (^)(NSURL *_Nullable temporal))lista;
- (void)llevada:(nullable NSURL *)sitio almacen:(KVAlmacen *)a;
@end

NS_ASSUME_NONNULL_END
