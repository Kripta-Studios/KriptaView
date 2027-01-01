/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVPagina.h"
#import "KVComun.h"
#import "KVDibujo.h"
#import <UIKit/UIGestureRecognizerSubclass.h>
#include "KVFisica.h"
#include "encuadre.h"

enum { HOJAS = 256, PIEZAS = 1024, CUADS = 1024 };
typedef NS_ENUM(int, Anima) { NADA = 0, INERCIA, ZOOM, LADO, DESPLAZA };
typedef NS_ENUM(int, Manejo) { M_NADA = 0, M_TIRADOR, M_PALABRAS, M_RATON };

/* ==================== Selección ==================== */

@implementation KVSeleccion {
    int _ancla0, _ancla1;   /* lo que se seleccionó al empezar: arrastrando sin soltar, siempre está dentro */
    int _fijo;              /* mientras se arrastra un tirador, el extremo que se queda quieto */
}
- (instancetype)init {
    if ((self = [super init])) _pagina = -1;
    return self;
}
- (BOOL)hay { return _pagina >= 0 && _hasta > _desde; }
- (void)quitar {
    _pagina = -1;
    _desde = _hasta = 0;
}
- (void)empezar:(int)p desde:(int)a hasta:(int)b {
    _pagina = p;
    _desde = _ancla0 = a;
    _hasta = _ancla1 = b;
}
- (BOOL)poner:(int)a hasta:(int)b {
    if (a == _desde && b == _hasta) return NO;
    _desde = a;
    _hasta = b;
    return YES;
}
- (BOOL)extender:(int)a hasta:(int)b { return [self poner:MIN(_ancla0, a) hasta:MAX(_ancla1, b)]; }
- (void)tomarTirador:(BOOL)inicio { _fijo = inicio ? _hasta : _desde; }
- (BOOL)moverTirador:(int)i de:(int)n {
    i = MAX(0, MIN(i, n));
    if (i == _fijo) return NO; /* nunca vacía: con los dos tiradores juntos no se sabría cuál es cuál */
    return [self poner:MIN(_fijo, i) hasta:MAX(_fijo, i)];
}
@end

/* ==================== Dibujar a mano ==================== */

/* Un tramo mientras se hace, en puntos de la página en la que empezó. Junta los que están demasiado cerca. */
@interface KVTramo : NSObject {
@public
    int pagina;
    float paso, ancho, alto;
    kv_punto ultimo;
    NSMutableData *v;
}
@end
@implementation KVTramo
- (int)n { return (int)(v.length / sizeof(kv_punto)); }
- (void)punto:(kv_punto)p {
    ultimo = (kv_punto){MAX(0, MIN(p.x, ancho)), MAX(0, MIN(p.y, alto))}; /* fuera de la página no se dibuja */
    const kv_punto *z = v.length ? (const kv_punto *)v.bytes + self.n - 1 : NULL;
    if (!z || hypotf(ultimo.x - z->x, ultimo.y - z->y) >= paso) [v appendBytes:&ultimo length:sizeof(ultimo)];
}
/* Con el último donde se levantó. */
- (NSData *)acabar {
    const kv_punto *z = (const kv_punto *)v.bytes + self.n - 1;
    if (v.length && (z->x != ultimo.x || z->y != ultimo.y)) [v appendBytes:&ultimo length:sizeof(ultimo)];
    return [v copy];
}
- (float)lejos {
    const kv_punto *q = v.bytes;
    float d = 0;
    for (int i = 1; i < self.n; i++) d = MAX(d, hypotf(q[i].x - q[0].x, q[i].y - q[0].y));
    return d;
}
@end

/* El primer dedo o el lápiz, desde que toca y con todos los puntos que da el panel. */
@interface KVGestoLapiz : UIGestureRecognizer
@property (nonatomic, copy) BOOL (^empieza)(UITouch *t);
@property (nonatomic, copy) void (^puntos)(NSArray<UITouch *> *t);
@property (nonatomic, copy) BOOL (^estorba)(void);     /* ha llegado otro dedo: ¿era un pellizco? */
@property (nonatomic, copy) void (^acaba)(BOOL bien);
@end
@implementation KVGestoLapiz {
    UITouch *_el;
}
- (void)touchesBegan:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
    (void)e;
    if (_el) {
        if (_el.type != UITouchTypePencil && _estorba()) [self dejar];
        for (UITouch *t in s) [self ignoreTouch:t forEvent:e];
        return;
    }
    UITouch *t = s.anyObject;
    if (s.count > 1 || self.state != UIGestureRecognizerStatePossible || !_empieza(t)) {
        if (self.state == UIGestureRecognizerStatePossible) self.state = UIGestureRecognizerStateFailed;
        return;
    }
    _el = t;
    self.state = UIGestureRecognizerStateBegan;
    _puntos(@[t]);
}
- (void)dejar {
    _el = nil;
    _acaba(NO);
    self.state = UIGestureRecognizerStateCancelled;
}
- (void)touchesMoved:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
    if (!_el || ![s containsObject:_el]) return;
    _puntos([e coalescedTouchesForTouch:_el] ?: @[_el]);
    self.state = UIGestureRecognizerStateChanged;
}
- (void)touchesEnded:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
    (void)e;
    if (!_el || ![s containsObject:_el]) return;
    _puntos(@[_el]);
    _el = nil;
    _acaba(YES);
    self.state = UIGestureRecognizerStateEnded;
}
- (void)touchesCancelled:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
    (void)e;
    if (_el && [s containsObject:_el]) [self dejar];
}
- (void)reset {
    [super reset];
    _el = nil;
}
@end

/* CADisplayLink retiene a quien avisa: así no retiene a la vista. */
@interface KVSalto : NSObject
@property (nonatomic, copy) void (^al)(CADisplayLink *);
@end
@implementation KVSalto
+ (instancetype)con:(void (^)(CADisplayLink *))b {
    KVSalto *p = [self new];
    p.al = b;
    return p;
}
- (void)paso:(CADisplayLink *)r { _al(r); }
@end

/* ==================== Lo de encima de una hoja ==================== */

/* En puntos de la página: al moverla solo cambia la transformación. Se rehace cuando cambia el sello. */
@interface KVEncima : CALayer
@property (nonatomic) int pagina;
@property (nonatomic, copy) NSString *sello;
@property (nonatomic, strong) NSMutableArray<KVMezcla *> *mezclas;
@property (nonatomic) CGRect caja;                      /* lo que ocupan */
@property (nonatomic) unsigned version;
@property (nonatomic, strong) CALayer *fijo;            /* campos, notas y hallazgos */
@property (nonatomic, strong) CAShapeLayer *seleccion, *trazo;
@end
@implementation KVEncima
- (id<CAAction>)actionForKey:(NSString *)k { (void)k; return nil; }
@end

@interface KVPagina () <UIGestureRecognizerDelegate, UIPointerInteractionDelegate, UIPencilInteractionDelegate, UIScrollViewDelegate>
@end

@implementation KVPagina {
    kva_encuadre *_e;
    BOOL _conVentana;
    CGFloat _escala;            /* píxeles por punto */
    CGSize _tam;                /* en píxeles, la de la última disposición */
    CGFloat _sup, _inf, _borde;
    int _columnas;              /* 0: aún no se le ha dicho al documento */
    BOOL _portada, _haySitio;
    int _sitio;                 /* por dónde se iba antes de cambiar de tamaño */
    float _sitioY;

    /* fotograma */
    kv_hoja *_hojas;
    kv_pieza *_piezas;
    kv_cuad *_cuads;
    int _nh, _np;                       /* hojas y piezas del último fotograma */
    CALayer *_papeles, *_teselas, *_mezclas, *_bordes, *_encimas, *_tiradores;
    NSDictionary<NSString *, id> *_mezcladas;   /* las del último fotograma */
    unsigned _versiones;
    NSMutableDictionary<NSNumber *, KVEncima *> *_encima;
    CALayer *_gota[2];
    CAShapeLayer *_marcoCampo;
    NSUInteger _versionCampos;

    /* movimiento */
    CADisplayLink *_reloj;
    CFTimeInterval _ultimo;
    Anima _anima;
    kvf_eje _x, _y;
    double _lado, _de, _a, _hecho, _focoX, _focoY, _zoomFinal, _movido, _velocidad;
    CFTimeInterval _inicio, _dura;
    kv_ajuste _ajusteFinal;

    /* dedos */
    UIPanGestureRecognizer *_pan;
    UIPinchGestureRecognizer *_pellizco;
    UITapGestureRecognizer *_toque, *_secundario;
    UILongPressGestureRecognizer *_doble, *_largo, *_tirador, *_raton;
    KVGestoLapiz *_lapiz;
    BOOL _arrastrando, _zoomRapido, _freno, _rueda;
    CGFloat _rapidoY, _rapidoY0;
    CGPoint _rapido0;
    int _eje;                   /* 0 sin decidir, 1 vertical, 2 horizontal, 3 libre */
    CGPoint _toqueEn;
    int _clics;
    double _ruedaDeMas;

    /* selección */
    Manejo _manejo;
    CGPoint _manejoEn, _agarre;
    BOOL _faltaTexto;
    id _lupa;
    UISelectionFeedbackGenerator *_tacto;

    /* anotaciones */
    KVMano _mano;
    int _colorLapiz;
    KVTramo *_tramo;
    BOOL _borrando;

    /* relevo */
    KVDoc *_siguiente;
    KVTextos *_textosSiguiente;
    dispatch_block_t _alRelevar;
    UIScrollView *_arribaDelTodo;
}

- (instancetype)initWithFrame:(CGRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    _hojas = calloc(HOJAS, sizeof(*_hojas));
    _piezas = calloc(PIEZAS, sizeof(*_piezas));
    _cuads = calloc(CUADS, sizeof(*_cuads));
    _escala = 1;
    _seleccion = [KVSeleccion new];
    _encima = [NSMutableDictionary new];
    _papeles = [CALayer layer];
    _teselas = [CALayer layer];
    _bordes = [CALayer layer];
    _encimas = [CALayer layer];
    _mezclas = [CALayer layer];
    _tiradores = [CALayer layer];
    for (CALayer *c in @[_papeles, _teselas, _mezclas, _bordes, _encimas, _tiradores]) [self.layer addSublayer:c];
    self.clipsToBounds = YES;
    self.multipleTouchEnabled = YES;
    [self gestos];
    [self tirarGotas];
    /* tocar la barra de estado lleva al principio: el sistema solo se lo dice a una UIScrollView */
    _arribaDelTodo = [[UIScrollView alloc] initWithFrame:CGRectMake(0, 0, 1, 1)];
    _arribaDelTodo.contentSize = CGSizeMake(1, 100);
    _arribaDelTodo.contentOffset = CGPointMake(0, 50);
    _arribaDelTodo.delegate = self;
    _arribaDelTodo.userInteractionEnabled = NO;
    _arribaDelTodo.isAccessibilityElement = NO;
    [self addSubview:_arribaDelTodo];
    _tacto = [UISelectionFeedbackGenerator new];
    return self;
}
- (void)dealloc {
    [_reloj invalidate];
    kva_liberar(_e);
    free(_hojas);
    free(_piezas);
    free(_cuads);
}
- (BOOL)scrollViewShouldScrollToTop:(UIScrollView *)s {
    (void)s;
    [self alPrincipio];
    return NO;
}
- (BOOL)canBecomeFirstResponder { return YES; } /* para las teclas */
- (UIView *)inputView { return KVSinTeclado(self); }

/* ==================== Documento ==================== */

- (void)poner:(KVDoc *)d textos:(KVTextos *)t {
    [self parar];
    [self quitarSeleccion];
    kva_liberar(_e);
    _e = d ? kva_nuevo(d.d) : NULL;
    _doc = _e ? d : nil;
    _textos = t;
    _conVentana = NO;
    _columnas = 0;
    _hallazgos = nil;
    _nh = _np = 0;
    [self vaciarCapas];
    [self ventana];
    [self accesibleReiniciar];
    [self setNeedsLayout];
}
- (void)vaciarCapas {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (CALayer *c in @[_papeles, _teselas, _mezclas, _bordes, _encimas]) c.sublayers = nil;
    [CATransaction commit];
    [_encima removeAllObjects];
}
- (BOOL)listo { return _e && _conVentana; }
- (void)repintar { [self setNeedsLayout]; }

- (void)setTema:(int)t {
    _tema = t;
    [self setNeedsLayout];
}
- (void)traitCollectionDidChange:(UITraitCollection *)antes {
    [super traitCollectionDidChange:antes];
    [self tirarGotas];
    for (KVEncima *k in _encima.allValues) k.sello = nil;
    [self setNeedsLayout];
}

- (void)rellenosArriba:(CGFloat)s abajo:(CGFloat)i borde:(CGFloat)b {
    if (s == _sup && i == _inf && b == _borde) return;
    _sup = s;
    _inf = i;
    _borde = b;
    if (_conVentana) [self ventana];
}
- (void)ventana {
    if (!_e || _tam.width < 1 || _tam.height < 1) return;
    [self parar];
    kva_ventana(_e, (int)_tam.width, (int)_tam.height, round(_sup * _escala), round(_inf * _escala), round(_borde * _escala));
    _conVentana = YES;
    [self movida];
}

- (void)modo:(kv_modo)m columnas:(int)n portada:(BOOL)portada {
    BOOL antes = _haySitio;
    _haySitio = NO;
    if (!self.listo || (m == _modo && n == _columnas && portada == _portada)) return;
    [self parar];
    if (!antes) _sitio = [self altura:&_sitioY];
    int p = _sitio;
    float y = _sitioY;
    BOOL otro = m != _modo;
    _modo = m;
    _columnas = n;
    _portada = portada;
    kva_modo(_e, m, n, portada);
    if (otro || kv_vista_ajuste_actual(_e->v) != KV_LIBRE) kv_vista_ajustar(_e->v, self.ajusteBase);
    if (m == KV_PAGINA) kva_ir_pagina(_e, p);
    else kva_restaurar(_e, p, y);
    [self movida];
}
- (void)setGiro:(int)g {
    _giro = ((g % 360) + 360) % 360;
    if (!self.listo) return;
    [self parar];
    kva_giro(_e, _giro);
    [self movida];
}

/* ==================== Relevo ==================== */

- (void)relevar:(KVDoc *)d textos:(KVTextos *)t hecho:(dispatch_block_t)hecho {
    [self acabarRelevo];
    _siguiente = d;
    _textosSiguiente = t;
    _alRelevar = [hecho copy];
    __weak KVPagina *yo = self;
    t.alLlegar = ^(int p) { (void)p; [yo setNeedsLayout]; };
    d.alRepintar = ^{ [yo setNeedsLayout]; };
    [self performSelector:@selector(acabarRelevo) withObject:nil afterDelay:2.5]; /* con la pantalla apagada no se dibuja */
    [self setNeedsLayout];
}
- (void)acabarRelevo {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(acabarRelevo) object:nil];
    if (!_siguiente) return;
    KVDoc *d = _siguiente;
    _siguiente = nil;
    [self quitarSeleccion];
    BOOL sitio = self.listo && kva_cambiar_doc(_e, d.d);
    _doc = d;
    _textos = _textosSiguiente;
    _textosSiguiente = nil;
    _hallazgos = nil;
    _editado = nil;
    for (KVEncima *k in _encima.allValues) k.sello = nil;
    if (!sitio) { /* sin memoria para conservarlo: por el principio */
        kva_liberar(_e);
        _e = kva_nuevo(d.d);
        _conVentana = NO;
        _columnas = 0;
        [self ventana];
        [_oyente alCambiarTamano];
    }
    [self accesibleReiniciar];
    dispatch_block_t r = _alRelevar;
    _alRelevar = nil;
    r();
    [self movida];
}
/* ¿Tiene ya el nuevo dibujado lo que se está viendo? Lo pide con el encuadre de ahora. */
- (BOOL)calentar { return [self nitidaEn:_siguiente]; }
- (BOOL)nitida { return self.listo && [self nitidaEn:_doc]; }
- (BOOL)llena { return self.listo && [self cubren:_np hojas:_nh nitidas:NO]; }
- (BOOL)nitidaEn:(KVDoc *)d {
    int vis = 0;
    kva_hojas(_e, 0, 0, _hojas, HOJAS, &vis);
    kv_fotograma f = {.hojas = _hojas, .n = vis, .n_visibles = vis, .ventana_w = _e->vw, .ventana_h = _e->vh, .giro = kv_vista_giro_actual(_e->v),
        .tema = (kv_tema)_tema};
    return [self cubren:kv_teselas_fotograma(d.teselas, &f, _piezas, PIEZAS) hojas:vis nitidas:YES];
}
- (BOOL)cubren:(int)m hojas:(int)vis nitidas:(BOOL)si {
    double falta = 0;
#define DENTRO(q, w, h) (fmax(0, fmin((q).x + (w), _e->vw) - fmax((q).x, 0)) * fmax(0, fmin((q).y + (h), _e->vh) - fmax((q).y, 0)))
    for (int i = 0; i < vis; i++) falta += DENTRO(_hojas[i], _hojas[i].ancho, _hojas[i].alto);
    if (falta <= 0) return NO;
    double toda = falta;
    for (int i = 0; i < m; i++) if ((_piezas[i].nitida || !si) && _piezas[i].textura) falta -= DENTRO(_piezas[i], _piezas[i].w, _piezas[i].h);
    return falta <= toda * 0.005;
}

/* ==================== Dibujo ==================== */

/* Algo ha cambiado: avisa y pide un fotograma. Las barras y la página cambian en la misma transacción. */
- (void)movida {
    [_oyente alMover];
    if (_seleccion.hay) [_oyente alCambiarCajaSeleccion];
    [self accesibleMovida];
    [self setNeedsLayout];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    CGFloat k = self.window ? self.window.screen.scale : self.traitCollection.displayScale;
    if (k < 1) k = 1;
    CGSize t = CGSizeMake(round(self.bounds.size.width * k), round(self.bounds.size.height * k));
    if (!CGSizeEqualToSize(t, _tam) || k != _escala) {
        /* se mide antes de cambiar: con la ventana nueva y la disposición vieja, el documento puede no llegar hasta aquí */
        _haySitio = self.listo && _tam.width > 0;
        if (_haySitio) _sitio = [self altura:&_sitioY];
        _tam = t;
        _escala = k;
        [self tirarGotas];
        [self ventana];
        [_oyente alCambiarTamano];
    }
    if (self.window) [self fotograma];
}

static CGPathRef nada(void) {
    static CGPathRef p;
    static dispatch_once_t una;
    dispatch_once(&una, ^{ p = CGPathCreateMutable(); });
    return p;
}
static CALayer *capa(CALayer *en, NSUInteger i) {
    if (i < en.sublayers.count) return en.sublayers[i];
    CALayer *c = [CALayer layer];
    c.anchorPoint = CGPointZero;
    [en addSublayer:c];
    return c;
}
static void sobran(CALayer *en, NSUInteger n) {
    NSArray *v = en.sublayers;
    for (NSUInteger i = n; i < v.count; i++) {
        CALayer *c = v[i];
        c.hidden = YES;
        c.contents = nil; /* que no retenga la textura */
    }
    for (NSUInteger i = v.count; i > n + 24; i--) [(CALayer *)v[i - 1] removeFromSuperlayer];
}
static void colocar(CALayer *c, double x, double y, double w, double h) {
    c.hidden = NO;
    c.bounds = CGRectMake(0, 0, w, h);
    c.position = CGPointMake(x, y);
}

- (void)fotograma {
    if (!self.listo) return;
    BOOL gesto = _pellizco.state == UIGestureRecognizerStateChanged || _zoomRapido || _anima == ZOOM;
    int vis = 0, n = kva_hojas(_e, 1.5 * _e->vh, _velocidad, _hojas, HOJAS, &vis);
    kv_fotograma f = {.hojas = _hojas, .n = n, .n_visibles = vis, .ventana_w = _e->vw, .ventana_h = _e->vh, .giro = kv_vista_giro_actual(_e->v),
        .tema = (kv_tema)_tema, .velocidad = _velocidad, .en_gesto = gesto};
    int m = _np = kv_teselas_fotograma(_doc.teselas, &f, _piezas, PIEZAS);
    _nh = vis;
    double k = 1 / _escala, tx = -round(_x.tira) * k, ty = -round(_y.tira) * k;
    KVTinte tinte = KVTinteDe(_tema, exp2(round(log2(kv_vista_zoom_actual(_e->v)) * 2) / 2));
    UIColor *papel = KVDeRGB(tinte.papel, 1), *borde = tinte.oscuro ? [UIColor colorWithWhite:1 alpha:0.16] : [UIColor colorWithWhite:0 alpha:0.11];

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    CGAffineTransform mueve = CGAffineTransformMakeTranslation(tx, ty);
    for (CALayer *c in @[_papeles, _teselas, _mezclas, _bordes, _encimas, _tiradores]) c.affineTransform = mueve;
    for (int i = 0; i < vis; i++) {
        const kv_hoja *h = &_hojas[i];
        CALayer *a = capa(_papeles, (NSUInteger)i), *b = capa(_bordes, (NSUInteger)i);
        colocar(a, h->x * k, h->y * k, h->ancho * k, h->alto * k);
        colocar(b, h->x * k, h->y * k, h->ancho * k, h->alto * k);
        a.backgroundColor = papel.CGColor;
        b.borderColor = borde.CGColor;
        b.borderWidth = k;
    }
    sobran(_papeles, (NSUInteger)vis);
    sobran(_bordes, (NSUInteger)vis);
    NSUInteger util = 0;
    for (int i = 0; i < m; i++) {
        const kv_pieza *q = &_piezas[i];
        if (!q->textura) continue;
        CALayer *c = capa(_teselas, util++);
        IOSurfaceRef s = KVSuperficie(q->textura);
        colocar(c, q->x * k, q->y * k, q->w * k, q->h * k);
        /* la misma superficie puede traer otro dibujo: si no se quita antes, Core Animation creería que nada ha cambiado */
        NSNumber *semilla = @(IOSurfaceGetSeed(s));
        if (c.contents != (__bridge id)s || ![[c valueForKey:@"semilla"] isEqual:semilla]) {
            c.contents = nil;
            c.contents = (__bridge id)s;
            [c setValue:semilla forKey:@"semilla"];
        }
        c.contentsRect = CGRectMake(q->u0, q->v0, q->u1 - q->u0, q->v1 - q->v0);
        c.magnificationFilter = c.minificationFilter = q->nitida ? kCAFilterNearest : kCAFilterLinear;
        c.opaque = YES;
    }
    sobran(_teselas, util);

    int ids[HOJAS];
    for (int i = 0; i < vis; i++) ids[i] = _hojas[i].pagina;
    if (fabs(_velocidad) < 2200 * _escala) [_textos pedir:ids cuantas:vis actual:kv_vista_pagina(_e->v)];
    [self encimas:ids n:vis tinte:tinte];
    [self mezclar:ids n:vis piezas:m];
    [self gotas];
    [CATransaction commit];

    if (_doc.leFaltaContenido) dispatch_async(dispatch_get_main_queue(), ^{ [self->_oyente alFaltar]; });
    if (_reloj.isPaused) _velocidad = 0;
    if (_siguiente) {
        BOOL ya = [self calentar];
        ya &= [_textosSiguiente pedir:ids cuantas:vis actual:kv_vista_pagina(_e->v)];
        if (ya) dispatch_async(dispatch_get_main_queue(), ^{ [self acabarRelevo]; });
    }
}

/* Los resaltados sin guardar, sobre cada tesela que tocan: solo se componen al cambiar ellos o el dibujo de la tesela. */
- (void)mezclar:(const int *)ids n:(int)n piezas:(int)m {
    NSUInteger util = 0;
    NSMutableDictionary *quedan = nil;
    double k = 1 / _escala;
    for (int i = 0; i < n; i++) {
        KVEncima *e = _encima[@(ids[i])];
        if (!e.mezclas.count || CGRectIsEmpty(e.caja)) continue;
        CGAffineTransform vista = e.affineTransform;
        CGRect caja = CGRectApplyAffineTransform(e.caja, vista);
        for (int j = 0; j < m; j++) {
            const kv_pieza *q = &_piezas[j];
            CGRect r = CGRectMake(q->x * k, q->y * k, q->w * k, q->h * k);
            if (!q->textura || !CGRectIntersectsRect(r, caja)) continue;
            IOSurfaceRef s = KVSuperficie(q->textura);
            double W = IOSurfaceGetWidth(s), H = IOSurfaceGetHeight(s), px = q->u0 * W, py = q->v0 * H, ex = (q->u1 - q->u0) * W / r.size.width, ey = (q->v1 - q->v0) * H / r.size.height;
            CGAffineTransform aSup = CGAffineTransformMake(ex, 0, 0, ey, px - r.origin.x * ex, py - r.origin.y * ey);
            CGRect parte = CGRectIntersection(CGRectIntegral(CGRectApplyAffineTransform(CGRectIntersection(r, caja), aSup)), CGRectMake(floor(px), floor(py), ceil(q->u1 * W) - floor(px), ceil(q->v1 * H) - floor(py)));
            if (CGRectIsEmpty(parte)) continue;
            NSString *clave = [NSString stringWithFormat:@"%p %u %u %g %g %g %g", (void *)s, IOSurfaceGetSeed(s), e.version, parte.origin.x, parte.origin.y, parte.size.width, parte.size.height];
            id im = _mezcladas[clave];
            if (!im) im = CFBridgingRelease(KVMezclar(s, parte, e.mezclas, CGAffineTransformConcat(vista, aSup)));
            if (!im) continue;
            if (!quedan) quedan = [NSMutableDictionary new];
            quedan[clave] = im;
            CGRect d = CGRectApplyAffineTransform(parte, CGAffineTransformInvert(aSup));
            CALayer *c = capa(_mezclas, util++);
            colocar(c, d.origin.x, d.origin.y, d.size.width, d.size.height);
            if (c.contents != im) c.contents = im;
            c.magnificationFilter = c.minificationFilter = q->nitida ? kCAFilterNearest : kCAFilterLinear;
            c.opaque = YES;
        }
    }
    sobran(_mezclas, util);
    _mezcladas = quedan;
}

/* De puntos de la página a puntos de esta vista. */
- (CGAffineTransform)aVista:(int)p {
    double x0, y0, x1, y1, x2, y2, k = 1 / _escala;
    kva_a_pantalla(_e, p, 0, 0, &x0, &y0);
    kva_a_pantalla(_e, p, 100, 0, &x1, &y1);
    kva_a_pantalla(_e, p, 0, 100, &x2, &y2);
    return CGAffineTransformMake((x1 - x0) / 100 * k, (y1 - y0) / 100 * k, (x2 - x0) / 100 * k, (y2 - y0) / 100 * k, x0 * k, y0 * k);
}

- (void)encimas:(const int *)ids n:(int)n tinte:(KVTinte)t {
    NSMutableSet *van = [NSMutableSet new];
    for (int i = 0; i < n; i++) {
        NSNumber *clave = @(ids[i]);
        [van addObject:clave];
        KVEncima *k = _encima[clave];
        if (!k) {
            k = _encima[clave] = [KVEncima layer];
            k.pagina = ids[i];
            k.anchorPoint = CGPointZero;
            k.fijo = [CALayer layer];
            [k addSublayer:k.fijo];
            [_encimas addSublayer:k];
        }
        k.affineTransform = [self aVista:ids[i]];
        KVPaginaLeida *p = [_textos pagina:ids[i]];
        kv_hallazgo h = _hallazgos ? _hallazgos.actual : (kv_hallazgo){-1, 0, 0};
        NSString *sello = [NSString stringWithFormat:@"%p %lu %lu %lu %d.%d %d %g %d", p, (unsigned long)_versionCampos, (unsigned long)_notas.version,
            (unsigned long)(_hallazgos ? _hallazgos.version + 1 : 0), h.pagina == ids[i] ? h.desde : -1, h.pagina == ids[i], t.tema, t.zoom, _doc.guardable];
        if (![k.sello isEqualToString:sello]) {
            k.sello = sello;
            [self rehacer:k leida:p tinte:t];
        }
        [self seleccionEn:k leida:p];
    }
    for (NSNumber *c in _encima.allKeys) {
        if ([van containsObject:c]) continue;
        [_encima[c] removeFromSuperlayer];
        [_encima removeObjectForKey:c];
    }
}
- (void)rehacer:(KVEncima *)k leida:(KVPaginaLeida *)p tinte:(KVTinte)t {
    k.fijo.sublayers = nil;
    k.mezclas = [NSMutableArray new];
    k.version = ++_versiones;
    UIColor *velo = [[KVPintura(KVAcento) resolvedColorWithTraitCollection:self.traitCollection] colorWithAlphaComponent:0.094];
    CGMutablePathRef velos = CGPathCreateMutable();
    /* un adjunto puede no traer dibujo: se marca como un campo, que también se toca */
    for (KVEnlace *e in p.enlaces) if (e.adjunto) CGPathAddRect(velos, NULL, CGRectMake(e.caja.x0, e.caja.y0, e.caja.x1 - e.caja.x0, e.caja.y1 - e.caja.y0));
    if (_formulario && _doc.guardable) {
        for (KVCampo *c in p.campos) {
            if ([_formulario distinto:c]) KVDibujarCampo(k.fijo, c, _formulario, t);
            if (c.rellenable) CGPathAddRect(velos, NULL, CGRectMake(c.caja.x0, c.caja.y0, c.caja.x1 - c.caja.x0, c.caja.y1 - c.caja.y0));
        }
    }
    if (!CGPathIsEmpty(velos)) {
        CAShapeLayer *c = KVForma(velos, velo, nil, 0);
        [k.fijo addSublayer:c];
    }
    CGPathRelease(velos);
    for (KVFicha *f in _notas.fichas) if (f.pendiente && f.pagina == k.pagina) KVDibujarFicha(k.fijo, k.mezclas, f, t);
    k.caja = CGRectNull;
    for (KVMezcla *m in k.mezclas) k.caja = CGRectUnion(k.caja, CGPathGetPathBoundingBox(m.ruta));
    const kv_texto *x = p.texto;
    if (!_hallazgos || !x) return;
    kv_hallazgo v[512];
    int n = [_hallazgos de:k.pagina en:v tope:512];
    kv_hallazgo a = _hallazgos.actual;
    for (int i = 0; i < n; i++) {
        int m = MIN(CUADS, kv_texto_cajas(x, v[i].desde, v[i].hasta, _cuads, CUADS));
        BOOL este = a.pagina == k.pagina && a.desde == v[i].desde;
        CGPathRef r = KVRutaDeCuads(_cuads, m, 1, 1.5);
        [k.fijo addSublayer:KVForma(r, KVPintura(este ? KVHallazgoActual : KVHallazgo), nil, 0)];
        CGPathRelease(r);
    }
}

- (void)seleccionEn:(KVEncima *)k leida:(KVPaginaLeida *)p {
    BOOL si = _seleccion.hay && _seleccion.pagina == k.pagina && p.texto;
    if (!si) {
        [k.seleccion removeFromSuperlayer];
        k.seleccion = nil;
        return;
    }
    int n = MIN(CUADS, kv_texto_cajas(p.texto, _seleccion.desde, _seleccion.hasta, _cuads, CUADS));
    CGPathRef r = KVRutaDeCuads(_cuads, n, 0, 0);
    if (!k.seleccion) {
        k.seleccion = KVForma(nada(), [[KVPintura(KVAcento) resolvedColorWithTraitCollection:self.traitCollection] colorWithAlphaComponent:0.3], nil, 0);
        [k addSublayer:k.seleccion];
    }
    if (!CGPathEqualToPath(r, k.seleccion.path)) k.seleccion.path = r;
    CGPathRelease(r);
}

/* Los tiradores, como los del sistema: una barra del alto del renglón con una bola, arriba al principio y abajo al final. */
- (void)tirarGotas {
    for (int i = 0; i < 2; i++) {
        [_gota[i] removeFromSuperlayer];
        _gota[i] = nil;
    }
    [_marcoCampo removeFromSuperlayer];
    _marcoCampo = nil;
}
- (void)gotas {
    kv_cuad a, z;
    BOOL si = _manejo != M_RATON && [self extremos:&a fin:&z];
    CGColorRef color = [KVPintura(KVAcento) resolvedColorWithTraitCollection:self.traitCollection].CGColor;
    for (int i = 0; i < 2; i++) {
        if (!si) {
            _gota[i].hidden = YES;
            continue;
        }
        if (!_gota[i]) {
            _gota[i] = [CALayer layer];
            CALayer *palo = [CALayer layer], *bola = [CALayer layer];
            palo.backgroundColor = bola.backgroundColor = color;
            bola.bounds = CGRectMake(0, 0, 12, 12);
            bola.cornerRadius = 6;
            [_gota[i] addSublayer:palo];
            [_gota[i] addSublayer:bola];
            [_tiradores addSublayer:_gota[i]];
        }
        CGPoint p = [self punto:i == 0 ? a.x[0] : z.x[1] y:i == 0 ? a.y[0] : z.y[1] en:_seleccion.pagina];
        CGPoint q = [self punto:i == 0 ? a.x[3] : z.x[2] y:i == 0 ? a.y[3] : z.y[2] en:_seleccion.pagina];
        CGFloat alto = hypot(p.x - q.x, p.y - q.y);
        _gota[i].hidden = NO;
        _gota[i].position = CGPointMake((p.x + q.x) / 2, (p.y + q.y) / 2);
        _gota[i].affineTransform = CGAffineTransformMakeRotation(atan2(q.y - p.y, q.x - p.x) - M_PI_2);
        _gota[i].sublayers[0].frame = CGRectMake(-1, -alto / 2, 2, alto);
        _gota[i].sublayers[1].position = CGPointMake(0, i == 0 ? -alto / 2 - 5 : alto / 2 + 5);
    }
    if (_editado && [self seVe:_editado.pagina]) {
        if (!_marcoCampo) {
            _marcoCampo = KVForma(nada(), nil, [UIColor colorWithCGColor:color], 2);
            [_tiradores addSublayer:_marcoCampo];
        }
        CGPathRef r = CGPathCreateWithRect([self cajaDe:_editado.caja en:_editado.pagina], NULL);
        _marcoCampo.path = r;
        _marcoCampo.hidden = NO;
        CGPathRelease(r);
    } else {
        _marcoCampo.hidden = YES;
    }
}
/* El primer y el último renglón de lo seleccionado. */
- (BOOL)extremos:(kv_cuad *)a fin:(kv_cuad *)z {
    const kv_texto *t = _seleccion.hay ? [_textos texto:_seleccion.pagina] : NULL;
    int n = t ? MIN(CUADS, kv_texto_cajas(t, _seleccion.desde, _seleccion.hasta, _cuads, CUADS)) : 0;
    if (!n || ![self seVe:_seleccion.pagina]) return NO;
    *a = _cuads[0];
    *z = _cuads[n - 1];
    return YES;
}
- (CGPoint)punto:(double)x y:(double)y en:(int)p {
    double a = 0, b = 0;
    kva_a_pantalla(_e, p, x, y, &a, &b);
    return CGPointMake((a - _x.tira) / _escala, (b - _y.tira) / _escala);
}
- (CGRect)cajaDe:(kv_rect)c en:(int)p {
    if (!self.listo) return CGRectNull;
    CGPoint a = [self punto:c.x0 y:c.y0 en:p], b = [self punto:c.x1 y:c.y1 en:p];
    return CGRectMake(MIN(a.x, b.x), MIN(a.y, b.y), fabs(a.x - b.x), fabs(a.y - b.y));
}
/* La página que hay ahí y el punto de ella; -1 si es la mesa (y en `cerca`, la más próxima). */
- (int)pagina:(CGPoint)p punto:(kv_punto *)q cerca:(int *)cerca {
    int g = 0;
    BOOL si = kva_a_pagina(_e, p.x * _escala + _x.tira, p.y * _escala + _y.tira, &g, &q->x, &q->y);
    if (cerca) *cerca = g;
    return si ? g : -1;
}
- (double)zoom { return _e ? kv_vista_zoom_actual(_e->v) / _escala : 1; } /* puntos de pantalla por punto de página */
- (kv_ajuste)ajuste { return _e ? kv_vista_ajuste_actual(_e->v) : KV_LIBRE; }

/* ==================== Animación ==================== */

static CFTimeInterval ya(void) { return CACurrentMediaTime(); }

- (void)pedirPaso {
    if (!_reloj) {
        /* sin retenerse a través del reloj */
        __weak KVPagina *yo = self;
        _reloj = [CADisplayLink displayLinkWithTarget:[KVSalto con:^(CADisplayLink *r) { [yo paso:r]; }] selector:@selector(paso:)];
        _reloj.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);
        _reloj.paused = YES;
        [_reloj addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
    if (!_reloj.isPaused) return;
    _ultimo = 0;
    _reloj.paused = NO;
}
- (void)paso:(CADisplayLink *)r {
    CFTimeInterval ahora = r.targetTimestamp, dt = _ultimo ? ahora - _ultimo : r.duration;
    _ultimo = ahora;
    if (!self.listo) {
        r.paused = YES;
        return;
    }
    dt = MIN(dt, 0.05); /* tras un parón no se salta de golpe */
    BOOL sigue = NO;
    if (_anima == INERCIA) sigue = [self pasoInercia:dt];
    else if (_anima == ZOOM) sigue = [self pasoZoom:ahora];
    else if (_anima == LADO) sigue = [self pasoLado:ahora];
    else if (_anima == DESPLAZA) sigue = [self pasoDesplaza:ahora];
    if (_manejo != M_NADA) sigue |= [self pasoBorde:dt];
    _velocidad = dt > 0 ? _movido / dt : 0;
    _movido = 0;
    if (!sigue && !_arrastrando && !_zoomRapido) r.paused = YES;
    [self movida];
}
- (void)willMoveToWindow:(UIWindow *)w {
    [super willMoveToWindow:w];
    if (w) return;
    [self parar];
    [_reloj invalidate]; /* se queda con esto */
    _reloj = nil;
}

- (void)empezar:(double)de a:(double)a dura:(double)s anima:(Anima)que {
    _de = de;
    _a = a;
    _inicio = ya();
    _dura = UIAccessibilityIsReduceMotionEnabled() && que != DESPLAZA ? 0.001 : s;
    _anima = que;
    [self pedirPaso];
}
- (double)valor:(CFTimeInterval)t acaba:(BOOL *)fin {
    double k = (t - _inicio) / _dura;
    *fin = k >= 1;
    return *fin ? _a : _de + (_a - _de) * kvf_curva(k);
}

- (void)parar {
    if (_anima == ZOOM) [self acabarZoom];
    if (_e && (_anima == LADO || _e->lado != 0)) _e->lado = 0;
    _lado = 0;
    kvf_parar(&_x);
    kvf_parar(&_y);
    _anima = NADA;
}

/* Desplaza el documento; en rx y ry, lo que no ha podido. */
- (void)desplazar:(double)dx y:(double)dy rx:(double *)rx ry:(double *)ry {
    kv_vista_desplazar(_e->v, dx, dy, rx, ry);
    _movido += dy - *ry;
}
- (BOOL)hayRecorridoY {
    double p, t;
    kva_recorrido(_e, &p, &t);
    return _modo == KV_PAGINA || t > 0;
}
- (BOOL)hayRecorridoX {
    double w;
    kv_vista_posicion(_e->v, NULL, NULL, &w, NULL);
    return w > _e->vw + 0.5;
}

- (BOOL)pasoInercia:(double)dt {
    double dx = kvf_paso(&_x, dt), dy = kvf_paso(&_y, dt), rx, ry;
    [self desplazar:dx y:dy rx:&rx ry:&ry];
    if (_y.fase == KVF_INERCIA && fabs(ry) > 0.5) {
        if (self.hayRecorridoY) kvf_choque(&_y);
        else kvf_parar(&_y);
    }
    if (_x.fase == KVF_INERCIA && fabs(rx) > 0.5) {
        if (self.hayRecorridoX) kvf_choque(&_x);
        else kvf_parar(&_x);
    }
    if (_x.fase == KVF_QUIETO && _y.fase == KVF_QUIETO) {
        _anima = NADA;
        return NO;
    }
    return YES;
}

- (void)desplazarSuave:(CGFloat)d {
    if (!self.listo) return;
    double falta = 0;
    if (_anima == DESPLAZA) falta = _a - _hecho; /* se suma a lo que quedaba */
    else [self parar];
    _hecho = 0;
    [self empezar:0 a:falta + d * _escala dura:0.22 anima:DESPLAZA];
}
- (BOOL)pasoDesplaza:(CFTimeInterval)t {
    BOOL fin;
    double v = [self valor:t acaba:&fin], d = v - _hecho, rx, ry;
    _hecho = v;
    [self desplazar:0 y:d rx:&rx ry:&ry];
    if (fin || fabs(ry) > 0.5) _anima = NADA;
    return _anima != NADA;
}

- (kv_ajuste)ajusteBase { return _modo == KV_PAGINA ? KV_AJUSTE_PAGINA : KV_AJUSTE_ANCHO; }

- (void)animarZoom:(double)z x:(double)x y:(double)y ajuste:(kv_ajuste)a {
    [self parar];
    _zoomFinal = z;
    _focoX = x;
    _focoY = y;
    _ajusteFinal = a;
    [self empezar:log(kv_vista_zoom_actual(_e->v)) a:log(z) dura:0.28 anima:ZOOM];
}
- (BOOL)pasoZoom:(CFTimeInterval)t {
    BOOL fin;
    double z = exp([self valor:t acaba:&fin]);
    if (fin) {
        [self acabarZoom];
        _anima = NADA;
        return NO;
    }
    kv_vista_zoom(_e->v, (float)z, (float)_focoX, (float)_focoY);
    return YES;
}
- (void)acabarZoom {
    kv_vista_zoom(_e->v, (float)_zoomFinal, (float)_focoX, (float)_focoY);
    if (_ajusteFinal != KV_LIBRE) kv_vista_ajustar(_e->v, _ajusteFinal);
    _ajusteFinal = KV_LIBRE;
}

- (void)animarLado:(double)a {
    [self parar];
    _e->lado = _lado = a;
    [self empezar:a a:0 dura:0.26 anima:LADO];
}
- (BOOL)pasoLado:(CFTimeInterval)t {
    BOOL fin;
    _e->lado = _lado = [self valor:t acaba:&fin];
    if (fin) {
        _e->lado = _lado = 0;
        _anima = NADA;
    }
    return !fin;
}

/* En modo página, la animación sigue desde donde estuviera el arrastre. */
- (BOOL)pasarPagina:(int)pasos {
    int p = self.listo ? kva_vecina(_e, pasos) : -1;
    if (p < 0) return NO;
    double l = _lado;
    [self parar];
    [self quitarSeleccion];
    kva_ir_pagina(_e, p);
    if (_modo == KV_PAGINA) [self animarLado:l + (pasos > 0 ? 1 : -1) * _tam.width];
    [self movida];
    return YES;
}
- (void)irPagina:(int)p {
    if (!self.listo) return;
    _haySitio = NO; /* si acaba de cambiar de tamaño, ya no hay que volver */
    [self parar];
    kva_ir_pagina(_e, MAX(0, MIN(p, _doc.paginas - 1)));
    [self movida];
}
- (void)ir:(kv_destino)d {
    if (!self.listo || d.pagina < 0) return;
    _haySitio = NO; /* si acaba de cambiar de tamaño, ya no hay que volver */
    [self parar];
    int de = kv_vista_pagina(_e->v);
    if (d.zoom > 0) d.zoom = 0; /* un zoom fijo se pensó para un monitor: aquí se conserva el que haya */
    kv_vista_ir(_e->v, &d);
    kv_ajuste a = kv_vista_ajuste_actual(_e->v);
    if (_modo == KV_PAGINA && a != KV_LIBRE) kv_vista_ajustar(_e->v, a); /* cada fila, con su propio ajuste */
    [_oyente alSaltarDesde:de];
    [self movida];
}
- (BOOL)volverDelSalto {
    if (!self.listo) return NO;
    [self parar];
    BOOL si = kv_vista_atras(_e->v);
    [self movida];
    return si;
}
- (BOOL)adelante {
    if (!self.listo) return NO;
    [self parar];
    BOOL si = kv_vista_adelante(_e->v);
    [self movida];
    return si;
}
- (void)alPrincipio { [self irPagina:0]; }
- (void)alFinal {
    double p, t;
    if (!self.listo) return;
    kva_recorrido(_e, &p, &t);
    [self ponerRecorrido:t];
}
- (void)recorrido:(double *)p total:(double *)t {
    *p = *t = 0;
    if (self.listo) kva_recorrido(_e, p, t);
}
- (void)ponerRecorrido:(double)p {
    if (!self.listo) return;
    [self parar];
    double antes, t;
    kva_recorrido(_e, &antes, &t);
    kva_poner_recorrido(_e, p);
    /* en un salto así no compensa adelantar páginas; la velocidad se lo dice al núcleo */
    _movido += p - antes;
    [self pedirPaso];
    [self movida];
}
- (int)finDeFila {
    int p = self.listo ? kva_vecina(_e, 1) : -1;
    return p < 0 ? _doc.paginas : p;
}
/* ¿Queda página por ver en ese sentido (modo página)? */
- (BOOL)cabeMas:(int)sentido {
    double rx, ry, z, w;
    kv_vista_desplazar(_e->v, 0, sentido * 2, &rx, &ry);
    BOOL si = fabs(ry) < 1;
    kv_vista_desplazar(_e->v, 0, -(sentido * 2 - ry), &z, &w);
    return si;
}
- (void)avanzar:(int)s {
    if (!self.listo) return;
    if (_modo == KV_PAGINA && ![self cabeMas:s]) [self pasarPagina:s];
    else [self desplazarSuave:s * (self.bounds.size.height - _borde) * 0.88];
}
- (void)aUnLado:(int)s { [self aUnLado:s pasando:YES]; }
- (void)aUnLado:(int)s pasando:(BOOL)si {
    if (!self.listo) return;
    if (!self.hayRecorridoX) {
        if (si) [self pasarPagina:s];
        return;
    }
    double rx, ry;
    kv_vista_desplazar(_e->v, s * 72 * _escala, 0, &rx, &ry);
    [self movida];
}

/* ==================== Zoom ==================== */

- (double)zoomEntre:(double)z { return MAX(kva_zoom_ajuste(_e, KV_AJUSTE_PAGINA) * 0.5, MIN(z, 24 * _escala)); }
- (void)zoomPor:(double)k en:(CGPoint)p {
    double z = [self zoomEntre:kv_vista_zoom_actual(_e->v) * k];
    kv_vista_zoom(_e->v, (float)z, (float)(p.x * _escala), (float)(p.y * _escala));
}
- (void)zoomSuave:(double)k {
    if (!self.listo) return;
    if (_anima == ZOOM) k *= _zoomFinal / kv_vista_zoom_actual(_e->v); /* varias pulsaciones seguidas se suman */
    [self animarZoom:[self zoomEntre:kv_vista_zoom_actual(_e->v) * k] x:_tam.width / 2 y:_tam.height / 2 ajuste:KV_LIBRE];
}
- (void)ajustarA:(kv_ajuste)a {
    if (self.listo) [self animarZoom:kva_zoom_ajuste(_e, a) x:_tam.width / 2 y:_tam.height / 3 ajuste:a];
}
- (void)zoomA:(double)z {
    if (self.listo) [self animarZoom:[self zoomEntre:z * _escala] x:_tam.width / 2 y:_tam.height / 2 ajuste:KV_LIBRE];
}
/* La columna de texto que hay debajo, a lo ancho; si ya está ampliado, vuelve al ajuste. */
- (void)dobleToque:(CGPoint)p {
    double z = kv_vista_zoom_actual(_e->v), base = kva_zoom_ajuste(_e, self.ajusteBase), x = p.x * _escala, y = p.y * _escala;
    if (z > base * 1.05 || z < base * 0.95) {
        [self animarZoom:base x:x y:y ajuste:self.ajusteBase];
        return;
    }
    kv_punto q;
    int g = [self pagina:p punto:&q cerca:NULL];
    double meta = base * 2.5, fx = x;
    const kv_texto *t = g >= 0 ? [_textos texto:g] : NULL;
    kv_rect c;
    if (t && _giro == 0 && kv_texto_bloque(t, q.x, q.y, &c)) {
        double k = (_tam.width - 32 * _escala) / MAX(1, c.x1 - c.x0);
        /* si la columna ya casi ocupa el ancho, ampliarla no aportaría nada: se amplía al doble donde se toca */
        if (k > z * 1.25) {
            meta = MIN(k, base * 4);
            double cx;
            kva_a_pantalla(_e, g, (c.x0 + c.x1) / 2, q.y, &cx, NULL);
            fx = kvf_foco(cx, _tam.width / 2, meta / z);
        }
    }
    [self animarZoom:meta x:fx y:y ajuste:KV_LIBRE];
}
/* Al soltar cerca del ajuste, o por debajo de él, se queda en el ajuste. */
- (void)asentarZoom:(CGPoint)p {
    double z = kv_vista_zoom_actual(_e->v), base = kva_zoom_ajuste(_e, self.ajusteBase), pag = kva_zoom_ajuste(_e, KV_AJUSTE_PAGINA);
    if (fabs(z / base - 1) < 0.06 || (z < base && z < pag)) [self animarZoom:base x:p.x * _escala y:p.y * _escala ajuste:self.ajusteBase];
}

/* ==================== Gestos ==================== */

- (void)gestos {
    _pan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(arrastra:)];
    _pan.allowedScrollTypesMask = UIScrollTypeMaskAll;
    _pellizco = [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(pellizca:)];
    _toque = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(toca:)];
    _secundario = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(secundario:)];
    _secundario.buttonMaskRequired = UIEventButtonMaskSecondary;
    _secundario.allowedTouchTypes = @[@(UITouchTypeIndirectPointer)]; /* el botón solo se mira con ratón: sin esto, valdría también el dedo */
    /* doble toque, y sin levantar el segundo, zoom con un dedo */
    _doble = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(doble:)];
    _doble.numberOfTapsRequired = 1;
    _doble.minimumPressDuration = 0;
    _largo = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(mantiene:)];
    _largo.minimumPressDuration = 0.4;
    _tirador = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(tira:)];
    _tirador.minimumPressDuration = 0;
    _raton = [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(raton:)];
    _raton.minimumPressDuration = 0;
    _raton.allowedTouchTypes = @[@(UITouchTypeIndirectPointer)];
    _lapiz = [[KVGestoLapiz alloc] initWithTarget:nil action:nil];
    _lapiz.enabled = NO;
    __weak KVPagina *yo = self;
    _lapiz.empieza = ^BOOL(UITouch *t) { return [yo trazoEmpieza:t]; };
    _lapiz.puntos = ^(NSArray<UITouch *> *v) { [yo trazoSigue:v]; };
    _lapiz.estorba = ^BOOL { return [yo trazoEstorba]; };
    _lapiz.acaba = ^(BOOL si) { [yo trazoAcaba:si]; };
    for (UIGestureRecognizer *g in @[_pan, _pellizco, _toque, _secundario, _doble, _largo, _tirador, _raton, _lapiz]) {
        g.delegate = self;
        g.cancelsTouchesInView = NO;
        g.delaysTouchesEnded = NO;
        [self addGestureRecognizer:g];
    }
    [self addInteraction:[[UIPointerInteraction alloc] initWithDelegate:self]];
    UIPencilInteraction *l = [UIPencilInteraction new];
    l.delegate = self;
    [self addInteraction:l];
}
- (void)gestoAntes:(UIGestureRecognizer *)g { [_pan requireGestureRecognizerToFail:g]; }

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)a shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)b {
    NSArray *v = @[_pan, _pellizco, _lapiz];
    return [v containsObject:a] && [v containsObject:b];
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer *)g shouldReceiveTouch:(UITouch *)t {
    if (!self.listo) return NO;
    CGPoint p = [t locationInView:self];
    if (g == _tirador) return _mano == KVLeer && t.type != UITouchTypeIndirectPointer && [self tiradorEn:p] >= 0;
    if (_mano == KVLeer && t.type != UITouchTypeIndirectPointer && [self tiradorEn:p] >= 0) return NO;
    BOOL raton = _mano == KVLeer && !_presentacion && t.type == UITouchTypeIndirectPointer && [self ratonSelecciona:p];
    if (g == _raton) {
        _clics = (int)MAX(1u, t.tapCount);
        return raton;
    }
    return !raton || g == _secundario;
}
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)g {
    if (!self.listo) return NO;
    if (g == _pan) return !_zoomRapido && _doble.state != UIGestureRecognizerStateBegan && _doble.state != UIGestureRecognizerStateChanged && _manejo == M_NADA;
    if (g == _pellizco) return !_zoomRapido && _manejo == M_NADA;
    if (g == _doble && _presentacion) return NO;
    if (g == _largo) return _mano == KVLeer && !_arrastrando && _pellizco.numberOfTouches < 2;
    return YES;
}
/* Al poner el dedo, lo que se movía solo se para; y ese toque no hace nada más. */
- (void)touchesBegan:(NSSet<UITouch *> *)s withEvent:(UIEvent *)e {
    [super touchesBegan:s withEvent:e];
    if (e.allTouches.count > s.count) return;
    _freno = _anima == INERCIA && fabs(_x.v) + fabs(_y.v) > 60 * _escala;
    if (_anima != INERCIA && _anima != DESPLAZA) return;
    if (_anima == INERCIA) {
        /* a mitad de un rebote se queda como está: si no hay arrastre, sigue al soltar */
        if (_x.fase == KVF_MUELLE || _y.fase == KVF_MUELLE) return;
        kvf_parar(&_x);
        kvf_parar(&_y);
    }
    _anima = NADA;
}

/* ---------- arrastrar ---------- */

- (void)arrastra:(UIPanGestureRecognizer *)g {
    if (!self.listo) return;
    CGPoint d = [g translationInView:self], v = [g velocityInView:self];
    BOOL solo = _pellizco.state != UIGestureRecognizerStateBegan && _pellizco.state != UIGestureRecognizerStateChanged;
    if (g.state == UIGestureRecognizerStateBegan) {
        _rueda = g.numberOfTouches == 0;
        _ruedaDeMas = 0;
        _eje = g.numberOfTouches > 1 ? 3 : fabs(d.y) > 1.7 * fabs(d.x) ? 1 : fabs(d.x) > 1.7 * fabs(d.y) ? 2 : 3;
        if (_anima != LADO) {
            kvf_eje x = _x, y = _y;
            [self parar];
            _x = x;
            _y = y;
        } else {
            _anima = NADA; /* se retoma el paso de página donde vaya */
        }
        kvf_tomar(&_x, _tam.width);
        kvf_tomar(&_y, _tam.height);
        _arrastrando = YES;
        [_oyente alEmpezarArrastre];
        if (!_rueda) d = CGPointZero; /* trae la holgura entera: aplicarla daría un salto */
    }
    [g setTranslation:CGPointZero inView:self];
    if (g.numberOfTouches > 1) _eje = 3;
    if (g.state == UIGestureRecognizerStateBegan || g.state == UIGestureRecognizerStateChanged) {
        if (_rueda && (g.modifierFlags & (UIKeyModifierControl | UIKeyModifierCommand))) {
            [self zoomPor:exp(d.y / 180) en:[g locationInView:self]];
        } else {
            if (_eje == 1 && solo) d.x = 0;
            if (_eje == 2 && solo) d.y = 0;
            [self arrastrar:-d.x * _escala y:-d.y * _escala];
        }
        [self pedirPaso];
        return;
    }
    if (g.state != UIGestureRecognizerStateEnded && g.state != UIGestureRecognizerStateCancelled) return;
    _arrastrando = NO;
    BOOL mal = g.state == UIGestureRecognizerStateCancelled;
    if (_anima == ZOOM) return;
    if (_e->lado != 0) {
        int s = _lado > 0 ? -1 : 1; /* hacia dónde se iba */
        BOOL pasa = !mal && (fabs(v.x) > 150 ? v.x * _lado > 0 : fabs(_lado) > _tam.width * 0.4);
        if (!pasa || ![self pasarPagina:s]) [self animarLado:_lado];
        return;
    }
    if (mal || (_rueda && (g.modifierFlags & (UIKeyModifierControl | UIKeyModifierCommand)))) v = CGPointZero;
    if (_eje == 1 || !self.hayRecorridoX) v.x = 0;
    if (_eje == 2) v.y = 0;
    BOOL sigue = kvf_soltar(&_x, -v.x * _escala, 50 * _escala);
    sigue |= kvf_soltar(&_y, -v.y * _escala, 50 * _escala);
    if (!sigue) return;
    _anima = INERCIA;
    [self pedirPaso];
}

/* El contenido sigue al dedo; lo que no se puede mover estira el borde o empieza a pasar página. */
- (void)arrastrar:(double)dx y:(double)dy {
    if (_modo == KV_PAGINA && _lado != 0) { /* lo primero, deshacer el paso de página empezado */
        double nuevo = _lado - dx;
        if (nuevo * _lado < 0) {
            dx = -nuevo;
            nuevo = 0;
        } else {
            dx = 0;
        }
        _e->lado = _lado = nuevo;
    }
    double rx, ry;
    dx = kvf_arrastrar(&_x, dx, _tam.width);
    dy = kvf_arrastrar(&_y, dy, _tam.height);
    [self desplazar:dx y:dy rx:&rx ry:&ry];
    if (fabs(ry) > 0.01 && _eje != 2 && self.hayRecorridoY) {
        if (_rueda && _modo == KV_PAGINA) { /* con la rueda no se estira: se pasa de página */
            _ruedaDeMas += ry;
            if (fabs(_ruedaDeMas) > 40 * _escala) {
                [self pasarPagina:_ruedaDeMas > 0 ? 1 : -1];
                _ruedaDeMas = 0;
            }
        } else {
            kvf_sobra(&_y, ry, _tam.height);
        }
    }
    if (fabs(rx) <= 0.01) return;
    if (_modo == KV_PAGINA && kva_vecina(_e, rx > 0 ? 1 : -1) >= 0) _e->lado = _lado -= rx;
    else if (_modo == KV_PAGINA || self.hayRecorridoX) kvf_sobra(&_x, rx, _tam.width);
}

- (void)pellizca:(UIPinchGestureRecognizer *)g {
    if (!self.listo) return;
    CGPoint p = [g locationInView:self];
    if (g.state == UIGestureRecognizerStateBegan) {
        [self parar];
        _rapido0 = p;
        [_oyente alEmpezarArrastre];
    } else if (g.state == UIGestureRecognizerStateChanged) {
        if (g.numberOfTouches == 1) return; /* al levantar uno, el centro salta */
        _rapido0 = p;
    } else {
        if (g.state == UIGestureRecognizerStateEnded) [self asentarZoom:_rapido0];
        [self setNeedsLayout];
        return;
    }
    [self zoomPor:g.scale en:p];
    g.scale = 1;
    [self pedirPaso];
}

- (void)doble:(UILongPressGestureRecognizer *)g {
    if (!self.listo) return;
    CGPoint p = [g locationInView:self];
    switch (g.state) {
        case UIGestureRecognizerStateBegan:
            [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(tocaDeVerdad) object:nil];
            _rapido0 = p;
            _rapidoY = _rapidoY0 = p.y;
            _zoomRapido = NO;
            break;
        case UIGestureRecognizerStateChanged:
            if (_pellizco.numberOfTouches > 1 || _mano != KVLeer) break;
            if (!_zoomRapido && fabs(p.y - _rapidoY0) > 10) {
                _zoomRapido = YES;
                _rapidoY = p.y;
                [self parar];
            }
            if (!_zoomRapido) break;
            [self zoomPor:exp((p.y - _rapidoY) / 130) en:_rapido0];
            _rapidoY = p.y;
            [self pedirPaso];
            break;
        case UIGestureRecognizerStateEnded:
            if (_zoomRapido) {
                _zoomRapido = NO;
                [self asentarZoom:_rapido0];
                [self movida];
            } else if (_mano != KVPonerNota && _mano != KVLapiz && !_seleccion.hay) {
                [self dobleToque:p];
            }
            break;
        default:
            _zoomRapido = NO;
            [self setNeedsLayout];
            break;
    }
}

/* ---------- tocar ---------- */

- (void)toca:(UITapGestureRecognizer *)g {
    if (!self.listo) return;
    if (_freno) {
        _freno = NO;
        return;
    }
    _toqueEn = [g locationInView:self];
    [self becomeFirstResponder];
    if (_mano == KVLeer && !_seleccion.hay) {
        KVCampo *c = [self campoEn:_toqueEn margen:10];
        KVEnlace *e = c ? nil : [self enlaceEn:_toqueEn margen:6];
        if (c || e) {
            [self pulsar:c ?: e];
            return;
        }
    }
    /* lo demás espera, por si es el primero de dos: así se puede ampliar sobre un resaltado */
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(tocaDeVerdad) object:nil];
    if (_mano == KVPonerNota || _seleccion.hay || _presentacion) [self tocaDeVerdad];
    else [self performSelector:@selector(tocaDeVerdad) withObject:nil afterDelay:0.27];
}
- (void)tocaDeVerdad {
    if (!self.listo) return;
    CGPoint p = _toqueEn;
    if (_mano == KVPonerNota) {
        kv_punto q;
        int g = [self pagina:p punto:&q cerca:NULL];
        if (g >= 0) [_oyente alPonerNota:g punto:q];
        return;
    }
    if (_mano != KVLeer) return;
    if (_presentacion) {
        [self pasarPagina:p.x < self.bounds.size.width / 3 ? -1 : 1];
        return;
    }
    if (_seleccion.hay) {
        [self quitarSeleccion];
        return;
    }
    if ([self pulsarNota:p margen:6]) return;
    /* en modo página, los bordes pasan página */
    if (_modo == KV_PAGINA && !self.hayRecorridoX) {
        CGFloat w = self.bounds.size.width, b = w * 0.18;
        if (p.x < b && [self pasarPagina:-1]) return;
        if (p.x > w - b && [self pasarPagina:1]) return;
    }
    [_oyente alTocar];
}
- (KVCampo *)campoEn:(CGPoint)p margen:(CGFloat)m {
    kv_punto q;
    int g = _formulario ? [self pagina:p punto:&q cerca:NULL] : -1;
    return g < 0 ? nil : [_textos campoEn:g punto:q margen:(float)(m / self.zoom)];
}
- (KVEnlace *)enlaceEn:(CGPoint)p margen:(CGFloat)m {
    kv_punto q;
    int g = [self pagina:p punto:&q cerca:NULL];
    return g < 0 ? nil : [_textos enlaceEn:g punto:q margen:(float)(m / self.zoom)];
}
- (BOOL)pulsarNota:(CGPoint)p margen:(CGFloat)m {
    kv_punto q;
    int g = [self pagina:p punto:&q cerca:NULL];
    KVPaginaLeida *t = g < 0 ? nil : [_textos pagina:g];
    KVFicha *f = t ? [_notas en:g notas:t.notas seGuarda:_doc.guardable punto:q margen:(float)(m / self.zoom)] : nil;
    if (f) [_oyente alPulsarNota:f];
    return f != nil;
}
- (void)pulsar:(id)x {
    if ([x isKindOfClass:KVCampo.class]) [_oyente alPulsarCampo:x];
    else if ([x isKindOfClass:KVEnlace.class]) [_oyente alPulsarEnlace:x];
    else if ([x isKindOfClass:KVNota.class]) {
        for (KVFicha *f in _notas.fichas) {
            if (f.ahora == x) {
                [_oyente alPulsarNota:f];
                return;
            }
        }
        [_oyente alPulsarNota:[_notas ficha:x]];
    }
}

/* ==================== Selección ==================== */

- (void)mantiene:(UILongPressGestureRecognizer *)g {
    CGPoint p = [g locationInView:self];
    if (_presentacion) {
        if (g.state == UIGestureRecognizerStateBegan) [_oyente alDejarPresentacion];
        return;
    }
    if (g.state == UIGestureRecognizerStateBegan) {
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(tocaDeVerdad) object:nil];
        _manejoEn = p;
        [_tacto prepare];
        [self seleccionarEn:p];
    } else if (g.state == UIGestureRecognizerStateChanged) {
        _manejoEn = p;
        if (_manejo != M_NADA) [self manejar];
    } else {
        _faltaTexto = NO;
        [self acabarManejo];
    }
}
- (void)seleccionarEn:(CGPoint)p {
    kv_punto q;
    int g = [self pagina:p punto:&q cerca:NULL];
    if (g < 0) return;
    const kv_texto *t = [_textos texto:g];
    if (!t) { /* se selecciona al llegar, si el dedo sigue ahí */
        _faltaTexto = YES;
        [_textos pedir:g];
        return;
    }
    int i = kv_texto_car_en_punto(t, q.x, q.y, 14), a = 0, b = 0;
    if (i < 0) return;
    kv_texto_palabra(t, i, &a, &b);
    if (b <= a) return;
    [_seleccion empezar:g desde:a hasta:b];
    _textos.fijada = g;
    _manejo = M_PALABRAS;
    _agarre = CGPointZero;
    [[[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium] impactOccurred];
    [_oyente alSeleccionar:YES];
    [self movida];
}
- (void)seleccionarPagina {
    if (!self.listo) return;
    int p = _seleccion.hay ? _seleccion.pagina : kv_vista_pagina(_e->v);
    const kv_texto *t = [_textos texto:p];
    if (!t || !kv_texto_n(t)) return;
    [_seleccion empezar:p desde:0 hasta:kv_texto_n(t)];
    _textos.fijada = p;
    [_oyente alSeleccionar:YES];
    [self movida];
}
- (void)quitarSeleccion {
    if (_seleccion.pagina < 0) return;
    BOOL habia = _seleccion.hay;
    [_seleccion quitar];
    _textos.fijada = -1;
    if (habia) [_oyente alSeleccionar:NO];
    [self setNeedsLayout];
}
- (NSString *)textoSeleccionado {
    const kv_texto *t = _seleccion.hay ? [_textos texto:_seleccion.pagina] : NULL;
    NSString *s = t ? KVCadena(kv_texto_utf8(t, _seleccion.desde, _seleccion.hasta)) : nil;
    return s ? KVTextoParaCopiar(s) : @"";
}
- (NSData *)cuadrosSeleccion {
    const kv_texto *t = _seleccion.hay ? [_textos texto:_seleccion.pagina] : NULL;
    int n = t ? kv_texto_cajas(t, _seleccion.desde, _seleccion.hasta, NULL, 0) : 0;
    if (n <= 0) return nil;
    NSMutableData *d = [NSMutableData dataWithLength:(NSUInteger)n * sizeof(kv_cuad)];
    kv_texto_cajas(t, _seleccion.desde, _seleccion.hasta, d.mutableBytes, n);
    return d;
}
- (CGRect)cajaSeleccion {
    const kv_texto *t = _seleccion.hay && self.listo ? [_textos texto:_seleccion.pagina] : NULL;
    int n = t ? MIN(CUADS, kv_texto_cajas(t, _seleccion.desde, _seleccion.hasta, _cuads, CUADS)) : 0;
    CGRect r = CGRectNull;
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 4; k++) {
            CGPoint p = [self punto:_cuads[i].x[k] y:_cuads[i].y[k] en:_seleccion.pagina];
            r = CGRectUnion(r, CGRectMake(p.x, p.y, 0.01, 0.01));
        }
    }
    return CGRectIsNull(r) ? r : CGRectIntersection(CGRectInset(r, 0, -12), self.bounds);
}
/* 0 o 1: el tirador que se puede agarrar desde ahí; -1, ninguno. */
- (int)tiradorEn:(CGPoint)p {
    kv_cuad a, z;
    if (_manejo == M_RATON || !_gota[0] || _gota[0].hidden || ![self extremos:&a fin:&z]) return -1;
    CGFloat mejor = 28;
    int cual = -1;
    for (int i = 0; i < 2; i++) {
        CGPoint q = i == 0 ? [self punto:a.x[0] y:a.y[0] en:_seleccion.pagina] : [self punto:z.x[2] y:z.y[2] en:_seleccion.pagina];
        CGFloat d = hypot(p.x - q.x, p.y - q.y);
        if (d < mejor) {
            mejor = d;
            cual = i;
        }
    }
    return cual;
}
- (void)tira:(UILongPressGestureRecognizer *)g {
    CGPoint p = [g locationInView:self];
    if (g.state == UIGestureRecognizerStateBegan) {
        kv_cuad a, z;
        int i = [self tiradorEn:p];
        if (i < 0 || ![self extremos:&a fin:&z]) return;
        [self parar];
        [_seleccion tomarTirador:i == 0];
        _manejo = M_TIRADOR;
        /* el punto que manda está en mitad de la línea, no bajo el dedo */
        const kv_cuad *q = i == 0 ? &a : &z;
        int k = i == 0 ? 0 : 1, m = i == 0 ? 3 : 2;
        CGPoint c = [self punto:(q->x[k] + q->x[m]) / 2 y:(q->y[k] + q->y[m]) / 2 en:_seleccion.pagina];
        _agarre = CGPointMake(c.x - p.x, c.y - p.y);
        _manejoEn = p;
        [_tacto prepare];
        [_oyente alCambiarCajaSeleccion];
        if (@available(iOS 17.0, *)) _lupa = [UITextLoupeSession beginLoupeSessionAtPoint:c fromSelectionWidgetView:nil inView:self];
    } else if (g.state == UIGestureRecognizerStateChanged) {
        _manejoEn = p;
        if (_manejo == M_TIRADOR) [self manejar];
    } else {
        [self acabarManejo];
    }
}
- (void)manejar {
    [self aplicarManejo];
    [self pedirPaso]; /* por si está junto a un borde */
}
- (void)aplicarManejo {
    const kv_texto *t = [_textos texto:_seleccion.pagina];
    if (!t) return;
    CGPoint p = CGPointMake(_manejoEn.x + _agarre.x, _manejoEn.y + _agarre.y);
    kv_punto q;
    int g, n = kv_texto_n(t), i;
    [self pagina:p punto:&q cerca:&g];
    if (g != _seleccion.pagina) i = g < _seleccion.pagina ? 0 : n; /* la selección es de una página */
    else i = kv_texto_en_punto(t, q.x, q.y, -1);
    if (i < 0) return;
    BOOL cambia;
    if (_manejo == M_PALABRAS) {
        int a = 0, b = 0;
        if (_clics == 3) kv_texto_linea(t, MIN(i, n - 1), &a, &b);
        else kv_texto_palabra(t, MIN(i, n - 1), &a, &b);
        cambia = [_seleccion extender:a hasta:b];
    } else {
        cambia = [_seleccion moverTirador:i de:n];
    }
    if (cambia) {
        if (_manejo != M_RATON) [_tacto selectionChanged];
        [self setNeedsLayout];
    }
    if (@available(iOS 17.0, *)) {
        kv_cuad a, z;
        if (_lupa && _manejo == M_TIRADOR && [self extremos:&a fin:&z]) [(UITextLoupeSession *)_lupa moveToPoint:p withCaretRect:CGRectNull trackingCaret:NO];
    }
}
/* Con el dedo junto al borde de arriba o de abajo, el documento se desplaza solo. */
- (BOOL)pasoBorde:(double)dt {
    CGFloat zona = 56, d = 0, h = self.bounds.size.height;
    if (_manejoEn.y < zona + _sup) d = _manejoEn.y - zona - _sup;
    else if (_manejoEn.y > h - zona - _inf) d = _manejoEn.y - h + zona + _inf;
    if (d == 0) return NO;
    double rx, ry;
    [self desplazar:0 y:MAX(-1, MIN(1, d / zona)) * 840 * _escala * dt rx:&rx ry:&ry];
    [self aplicarManejo];
    return fabs(ry) < 0.5;
}
- (void)acabarManejo {
    BOOL habia = _manejo != M_NADA;
    _manejo = M_NADA;
    if (@available(iOS 17.0, *)) [(UITextLoupeSession *)_lupa invalidate];
    _lupa = nil;
    if (habia && _seleccion.hay) [_oyente alSeleccionar:YES];
    [self setNeedsLayout];
}
- (BOOL)manejando { return _manejo != M_NADA; }

/* ---------- ratón ---------- */

- (BOOL)ratonSelecciona:(CGPoint)p {
    kv_punto q;
    int g = [self pagina:p punto:&q cerca:NULL];
    const kv_texto *t = g < 0 || [self campoEn:p margen:0] || [self enlaceEn:p margen:0] ? NULL : [_textos texto:g];
    return t && kv_texto_en_punto(t, q.x, q.y, 4) >= 0;
}
/* Empieza en texto: lo selecciona. Doble clic, la palabra; triple, la línea. */
- (void)raton:(UILongPressGestureRecognizer *)g {
    CGPoint p = [g locationInView:self];
    if (g.state == UIGestureRecognizerStateBegan) {
        [self becomeFirstResponder];
        [self parar];
        [self quitarSeleccion];
        kv_punto q;
        int k = [self pagina:p punto:&q cerca:NULL];
        const kv_texto *t = k < 0 ? NULL : [_textos texto:k];
        int i = t ? kv_texto_en_punto(t, q.x, q.y, 4) : -1, a = 0, b = 0;
        if (i < 0) return;
        _clics = (_clics - 1) % 3 + 1;
        int car = _clics == 1 ? -1 : kv_texto_car_en_punto(t, q.x, q.y, 4);
        if (car >= 0) {
            if (_clics == 2) kv_texto_palabra(t, car, &a, &b);
            else kv_texto_linea(t, car, &a, &b);
            [_seleccion empezar:k desde:a hasta:b];
            _manejo = M_PALABRAS;
        } else {
            [_seleccion empezar:k desde:i hasta:i];
            [_seleccion tomarTirador:NO];
            _manejo = M_RATON;
        }
        _textos.fijada = k;
        _agarre = CGPointZero;
        _manejoEn = p;
        [self setNeedsLayout];
    } else if (g.state == UIGestureRecognizerStateChanged) {
        _manejoEn = p;
        if (_manejo != M_NADA) [self manejar];
    } else {
        BOOL vacia = !_seleccion.hay && _manejo == M_RATON;
        [self acabarManejo];
        _clics = 1;
        if (!vacia) return;
        [self quitarSeleccion];
        if (g.state == UIGestureRecognizerStateEnded && ![self pulsarNota:p margen:0]) [_oyente alTocar];
    }
}
/* Lo que hay bajo el otro botón del ratón: el enlace o, si es texto, la palabra, que queda seleccionada. */
- (KVEnlace *)senalar:(CGPoint)p {
    KVEnlace *e = _seleccion.hay ? nil : [self enlaceEn:p margen:0];
    if (!e && !_seleccion.hay && [self ratonSelecciona:p]) [self seleccionarEn:p];
    _manejo = M_NADA;
    return e;
}
- (void)secundario:(UITapGestureRecognizer *)g {
    if (_mano != KVLeer || !self.listo) return;
    CGPoint p = [g locationInView:self];
    if (_presentacion) {
        [self pasarPagina:-1];
        return;
    }
    [self becomeFirstResponder];
    KVEnlace *e = [self senalar:p];
    if (_seleccion.hay) [_oyente alSeleccionar:YES];
    else [_oyente alSecundario:p enlace:e];
}
- (UIPointerRegion *)pointerInteraction:(UIPointerInteraction *)i regionForRequest:(UIPointerRegionRequest *)r defaultRegion:(UIPointerRegion *)z {
    (void)i;
    if (!self.listo) return nil;
    CGPoint p = r.location;
    NSString *que = @"flecha";
    if (_mano == KVLeer) {
        KVCampo *c = [self campoEn:p margen:0];
        KVEnlace *e = c ? nil : [self enlaceEn:p margen:0];
        if (c || e) {
            kv_punto q;
            return [UIPointerRegion regionWithRect:[self cajaDe:c ? c.caja : e.caja en:[self pagina:p punto:&q cerca:NULL]] identifier:@"mano"];
        }
        if ([self ratonSelecciona:p]) que = @"texto";
    }
    (void)z;
    return [UIPointerRegion regionWithRect:CGRectMake(p.x - 1, p.y - 1, 2, 2) identifier:que];
}
- (UIPointerStyle *)pointerInteraction:(UIPointerInteraction *)i styleForRegion:(UIPointerRegion *)r {
    (void)i;
    if ([r.identifier isEqual:@"texto"]) return [UIPointerStyle styleWithShape:[UIPointerShape beamWithPreferredLength:20 axis:UIAxisVertical] constrainedAxes:UIAxisNeither];
    if ([r.identifier isEqual:@"mano"]) return [UIPointerStyle styleWithShape:[UIPointerShape shapeWithRoundedRect:CGRectInset(r.rect, -2, -2) cornerRadius:4] constrainedAxes:UIAxisNeither];
    return [UIPointerStyle systemPointerStyle];
}

/* ==================== Anotaciones ==================== */

- (void)mano:(KVMano)m color:(int)color {
    if (m != KVLeer) {
        [self parar];
        [self quitarSeleccion];
    }
    _mano = m;
    _colorLapiz = color;
    _tramo = nil;
    _goma = NO;
    [_notas acabarDibujo];
    [self repartirDedos];
    [self setNeedsLayout];
}
/* Dibujando, un dedo dibuja y dos mueven la página; en cuanto se usa un lápiz, dibuja solo él. */
- (void)repartirDedos {
    BOOL dibuja = _mano == KVLapiz;
    _lapiz.enabled = dibuja;
    _pan.minimumNumberOfTouches = dibuja && !_conLapiz ? 2 : 1;
    NSArray *todos = @[@(UITouchTypeDirect), @(UITouchTypeIndirect), @(UITouchTypeIndirectPointer), @(UITouchTypePencil)];
    _pan.allowedTouchTypes = dibuja ? [todos subarrayWithRange:NSMakeRange(0, 3)] : todos;
}
- (void)camposCambiados {
    _versionCampos++;
    [self setNeedsLayout];
}
- (void)setEditado:(KVCampo *)c {
    _editado = c;
    [self setNeedsLayout];
}

- (BOOL)trazoEmpieza:(UITouch *)t {
    BOOL lapiz = t.type == UITouchTypePencil;
    kv_punto q;
    int p = self.listo ? [self pagina:[t locationInView:self] punto:&q cerca:NULL] : -1;
    if (lapiz && !_conLapiz) {
        _conLapiz = YES;
        [self repartirDedos];
        [_oyente alUsarLapiz];
    }
    if (p < 0 || (_conLapiz && t.type == UITouchTypeDirect)) return NO;
    [self parar];
    _borrando = _goma;
    _tramo = [KVTramo new];
    _tramo->pagina = p;
    _tramo->paso = (float)((lapiz ? 0.7 : 2.5) / self.zoom);
    _tramo->v = [NSMutableData new];
    kv_doc_tam(_doc.d, p, &_tramo->ancho, &_tramo->alto);
    return YES;
}
- (void)trazoSigue:(NSArray<UITouch *> *)v {
    if (!_tramo || !self.listo) return;
    CGAffineTransform m = CGAffineTransformInvert([self aVista:_tramo->pagina]);
    for (UITouch *t in v) {
        CGPoint p = CGPointApplyAffineTransform([t preciseLocationInView:self], m);
        kv_punto q = {(float)p.x, (float)p.y};
        if (!_borrando) {
            [_tramo punto:q];
            continue;
        }
        KVPaginaLeida *g = [_textos pagina:_tramo->pagina];
        KVFicha *f = g ? [_notas en:g.n notas:g.notas seGuarda:YES punto:q margen:(float)(6 / self.zoom)] : nil;
        if (!f || f.ahora.clase != KV_NOTA_TRAZO || !f.ahora.puntos) continue;
        [_notas borrar:f];
        [_oyente alCambiarNotas];
    }
    [self pintarTrazo];
}
/* Sin esperar al fotograma: es lo que más se nota al escribir. */
- (void)pintarTrazo {
    KVEncima *k = _encima[@(_tramo ? _tramo->pagina : -1)];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (!_tramo || _borrando || !k) {
        for (KVEncima *x in _encima.allValues) {
            [x.trazo removeFromSuperlayer];
            x.trazo = nil;
        }
    } else {
        CGMutablePathRef r = CGPathCreateMutable();
        KVCurva(r, _tramo->v.bytes, _tramo.n);
        if (!k.trazo) {
            k.trazo = KVForma(nada(), nil, KVDeRGB(kv_tema_color((kv_tema)_tema, (uint32_t)_colorLapiz), 1), KV_GROSOR);
            [k addSublayer:k.trazo];
        }
        k.trazo.path = r;
        CGPathRelease(r);
    }
    [CATransaction commit];
}
- (BOOL)trazoEstorba { return _tramo && !_borrando && _tramo.lejos * self.zoom < 24; } /* era el primer dedo de un pellizco */
- (void)trazoAcaba:(BOOL)si {
    KVTramo *t = _tramo;
    if (si && t && !_borrando) {
        [_notas trazar:t->pagina color:_colorLapiz grosor:KV_GROSOR puntos:[t acabar]];
        [self fotograma]; /* antes de quitar el de encima, que no parpadee */
        [_oyente alCambiarNotas];
    }
    _tramo = nil;
    [self pintarTrazo];
    [self setNeedsLayout];
}
- (void)pencilInteractionDidTap:(UIPencilInteraction *)i {
    (void)i;
    if (_mano != KVLapiz || UIPencilInteraction.preferredTapAction == UIPencilPreferredActionIgnore) return;
    _goma = !_goma;
    [_oyente alUsarLapiz];
}

/* ==================== Posición ==================== */

- (int)pagina { return self.listo ? kv_vista_pagina(_e->v) : 0; }
- (int)altura:(float *)y {
    int g = 0;
    float x = 0, v = 0;
    kva_a_pagina(_e, _e->vw / 2.0, _e->rv, &g, &x, &v);
    *y = MAX(0, v);
    return g;
}
- (float)zoomRelativo {
    if (!self.listo || kv_vista_ajuste_actual(_e->v) != KV_LIBRE) return 0;
    return (float)(kv_vista_zoom_actual(_e->v) / kva_zoom_ajuste(_e, self.ajusteBase));
}
- (void)restaurar:(int)p y:(float)y zoom:(float)z {
    if (!self.listo) return;
    _haySitio = NO; /* si acaba de cambiar de tamaño, ya no hay que volver */
    [self parar];
    kv_vista_ajustar(_e->v, self.ajusteBase);
    p = MAX(0, MIN(p, _doc.paginas - 1));
    if (_modo == KV_PAGINA) kva_ir_pagina(_e, p); /* el ajuste es el de esa fila */
    if (z > 0 && fabsf(z - 1) > 0.02f) kv_vista_zoom(_e->v, (float)(kva_zoom_ajuste(_e, self.ajusteBase) * z), (float)_tam.width / 2, 0);
    kva_restaurar(_e, p, y);
    [self movida];
}
- (void)mostrar:(int)p caja:(kv_rect)c {
    if (!self.listo) return;
    _haySitio = NO; /* si acaba de cambiar de tamaño, ya no hay que volver */
    [self parar];
    kva_mostrar(_e, p, c);
    [self movida];
}
- (void)asomar:(KVCampo *)c arriba:(CGFloat)a abajo:(CGFloat)b {
    if (!self.listo) return;
    CGRect r = [self cajaDe:c.caja en:c.pagina];
    if (CGRectGetMaxX(r) > self.bounds.size.width || r.origin.x < 0) {
        double rx, ry;
        kv_vista_desplazar(_e->v, (r.origin.x - 24) * _escala, 0, &rx, &ry);
        [self movida];
    }
    CGFloat aire = 16;
    if (r.origin.y >= a + aire && CGRectGetMaxY(r) <= b - aire) return;
    [self desplazarSuave:r.origin.y - a - MAX(aire, (b - a - r.size.height) / 2)];
}
- (int)visibles:(int *)v tope:(int)n {
    n = MIN(n, _nh);
    for (int i = 0; i < n; i++) v[i] = _hojas[i].pagina;
    return n;
}
- (BOOL)seVe:(int)p {
    for (int i = 0; i < _nh; i++) if (_hojas[i].pagina == p) return YES;
    return NO;
}
- (void)hayTexto:(int)p {
    _encima[@(p)].sello = nil;
    [self accesibleReiniciar];
    [self setNeedsLayout];
    kv_punto q;
    if (_faltaTexto && _largo.state == UIGestureRecognizerStateBegan && [self pagina:_manejoEn punto:&q cerca:NULL] == p) {
        _faltaTexto = NO;
        [self seleccionarEn:_manejoEn];
    }
}
@end
