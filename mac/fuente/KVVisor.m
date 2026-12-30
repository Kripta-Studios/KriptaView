/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVVisor.h"
#import "KVFormulario.h"
#import "KVNotas.h"

enum { HOJAS = 256, PIEZAS = 1024 };

/* ---------- capas ---------- */

@interface KVTesela : CALayer { @public float u[4]; BOOL usada; } @end
@implementation KVTesela @end

@interface KVPapel : CALayer { @public int pagina; BOOL usada; } @end
@implementation KVPapel @end

static CGColorRef gris(double v) { return [NSColor colorWithSRGBRed:v green:v blue:v alpha:1].CGColor; }

/* Píxeles de pantalla por punto tipográfico: a 100 %, una página mide en pantalla lo mismo que impresa. */
static double densidad(NSScreen *s, double escala) {
    double ppp = 110.0;
    NSNumber *n = s.deviceDescription[@"NSScreenNumber"];
    if (n) {
        CGSize mm = CGDisplayScreenSize(n.unsignedIntValue);
        double p = mm.width > 1.0 ? s.frame.size.width / mm.width * 25.4 : 0.0;
        if (p >= 72.0 && p <= 180.0) ppp = p; /* proyectores y pantallas que mienten: el valor de reserva */
    }
    return escala * ppp / 72.0;
}

@interface KVVisor ()
- (NSRect)limitar:(NSRect)r;
- (void)tirando:(BOOL)si;
@end

/* Mientras se arrastra, la ventana dice por qué página se va. */
@interface KVTirador : NSScroller { @public __weak KVVisor *visor; } @end
@implementation KVTirador
+ (BOOL)isCompatibleWithOverlayScrollers { return YES; }
- (void)trackKnob:(NSEvent *)e {
    [visor tirando:YES];
    [super trackKnob:e];
    [visor tirando:NO];
}
@end

/* Las filas más anchas que la ventana se pueden recorrer de lado; las demás no, aunque el lienzo sea tan ancho como la mayor. */
@interface KVRecorte : NSClipView { @public __weak KVVisor *visor; } @end
@implementation KVRecorte
- (NSRect)constrainBoundsRect:(NSRect)r { return [visor limitar:[super constrainBoundsRect:r]]; }
@end

@implementation KVVisor {
    CALayer *_capaPapel, *_capaTeselas;
    NSMutableArray<KVTesela *> *_teselas;
    NSMutableDictionary<NSNumber *, KVPapel *> *_papeles;
    kv_pieza *_piezas;
    KVHoja _visibles[HOJAS];

    double _origen;            /* píxeles: altura del documento que cae en y = 0 del lienzo */
    double _alto;              /* píxeles: lo que mide el lienzo */
    double _x0, _x1;           /* píxeles: entre dónde puede ir de lado con lo que hay a la vista */
    double _margen;            /* píxeles que tapa la barra de la ventana */
    int _vw, _vh;
    BOOL _colocando, _pintando;
    NSDictionary *_pendiente;  /* estado que se aplica cuando se conoce la ventana */
    BOOL _nueva;             /* tras recargar, aún no se ve todo lo nuevo */
    double _vieja;             /* hasta cuándo se dejan las teselas del documento anterior tras recargar */

    BOOL _gesto;
    double _movida;            /* último cambio de tamaño de la ventana */
    double _velocidad, _antesY, _antesT;

    id _reloj;                 /* CADisplayLink o NSTimer; solo mientras hay una animación */
    double _tick;
    BOOL _animaPos, _animaZoom;
    NSPoint _meta;
    double _z0, _z1, _zt;
    NSPoint _zc, _zd, _zp;     /* un punto en la ventana, a dónde va a parar y por dónde va */
    kv_ajuste _zAjuste;
    double _pasado;            /* desplazamiento de más en modo página, para pasar a la siguiente */
    BOOL _yaPaso, _tirando;
    int _enFila;

    int _dichaPagina;
    float _dichoZoom;
}

- (instancetype)initWithFrame:(NSRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    _teselas = [NSMutableArray new];
    _papeles = [NSMutableDictionary new];
    _piezas = calloc(PIEZAS, sizeof(kv_pieza));
    _columnas = _enFila = 1;
    _portada = YES;
    _dichaPagina = -1;

    KVRecorte *recorte = [[KVRecorte alloc] initWithFrame:self.bounds];
    recorte->visor = self;
    self.contentView = recorte;
    _lienzo = [[KVLienzo alloc] initConVisor:self];
    self.documentView = _lienzo;
    _capaPapel = [CALayer layer];
    _capaTeselas = [CALayer layer];
    _capaTeselas.zPosition = 1;
    [_lienzo.layer addSublayer:_capaPapel];
    [_lienzo.layer addSublayer:_capaTeselas];

    KVTirador *t = [[KVTirador alloc] initWithFrame:NSMakeRect(0, 0, 16, 100)];
    t->visor = self;
    self.verticalScroller = t;
    self.hasVerticalScroller = YES;
    self.hasHorizontalScroller = YES;
    self.autohidesScrollers = YES;
    self.scrollerStyle = NSScrollerStyleOverlay;
    self.drawsBackground = YES;
    self.horizontalScrollElasticity = NSScrollElasticityAutomatic;
    self.verticalScrollElasticity = NSScrollElasticityAllowed;
    self.usesPredominantAxisScrolling = YES;
    self.contentView.postsBoundsChangedNotifications = YES;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(recorteMovido:)
                                               name:NSViewBoundsDidChangeNotification object:self.contentView];
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    [self colores];
    return self;
}

- (void)dealloc {
    kv_vista_liberar(_vista);
    free(_piezas);
}

/* Las barras van siempre por encima: si restasen ancho, ajustar al ancho cambiaría según aparecen y desaparecen. */
- (void)setScrollerStyle:(NSScrollerStyle)e { (void)e; [super setScrollerStyle:NSScrollerStyleOverlay]; }

/* Arrastrar un PDF a la ventana lo abre. */
- (NSArray<NSURL *> *)ficheros:(id<NSDraggingInfo>)d {
    return [d.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES, NSPasteboardURLReadingContentsConformToTypesKey: @[@"com.adobe.pdf"]}];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)d { return [self ficheros:d].count ? NSDragOperationCopy : NSDragOperationNone; }
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)d { return d.draggingSourceOperationMask & NSDragOperationCopy; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)d {
    NSArray<NSURL *> *v = [self ficheros:d];
    for (NSURL *u in v) KVAbrir(u);
    return v.count > 0;
}

- (BOOL)enGesto { return _gesto || _animaZoom || _movida != 0; }
- (BOOL)enMovimiento { return self.enGesto || _animaPos || CACurrentMediaTime() - _antesT < 0.1; }
- (const KVHoja *)hojas { return _visibles; }
- (int)pagina { return _vista ? kv_vista_pagina(_vista) : 0; }

/* ---------- documento ---------- */

- (void)ponerFichero:(KVFichero *)f estado:(NSDictionary *)estado {
    [self pararAnimacion];
    kv_vista_liberar(_vista);
    _vista = kv_vista_nueva(f.doc);
    _pendiente = estado;
    _vw = _vh = 0;
    [self pintarDe:f recarga:NO];
    [self ventanaCambio];
}

- (void)recargar:(KVFichero *)f {
    KVFichero *antes = _fichero; /* vivo hasta que la vista deje de usarlo */
    if (!antes || _vw == 0 || !kv_vista_cambiar_doc(_vista, f.doc)) {
        [self ponerFichero:f estado:self.estado];
        return;
    }
    [self pararAnimacion];
    _vieja = CACurrentMediaTime() + 0.8;
    _nueva = YES;
    [self pintarDe:f recarga:YES];
    [self vistaCambio];
}

- (void)dibujarCon:(KVFichero *)f {
    if (!_fichero) return;
    _vieja = CACurrentMediaTime() + 0.8;
    _nueva = YES;
    [self pintorDe:f];
    [self ajustarTope];
    [self fotograma];
}

- (void)pintarDe:(KVFichero *)f recarga:(BOOL)recarga {
    _fichero = f;
    [self pintorDe:f];
    _dichaPagina = -1;
    [_lienzo documentoCambiado:recarga];
    [self ajustarTope];
    [self esperarTamanos:12];
}

- (void)pintorDe:(KVFichero *)f {
    [_pintor cerrar];
    _pintor = [[KVPintor alloc] initCon:f];
    __weak KVVisor *yo = self;
    _pintor.alRepintar = ^{
        [yo fotograma];
        [yo.delegado visorHayDibujo:yo];
    };
}

- (void)capasCambiadas {
    _nueva = YES;
    [_lienzo documentoCambiado:YES];
    [self fotograma];
}

- (void)cerrar {
    [self pararAnimacion];
    [_pintor cerrar];
    _pintor = nil;
    kv_vista_liberar(_vista);
    _vista = NULL;
    _fichero = nil;
    [_lienzo documentoCambiado:NO];
}

/* En documentos enormes los tamaños de página llegan poco a poco: la barra de desplazamiento se va corrigiendo. */
- (void)esperarTamanos:(int)veces {
    KVFichero *f = _fichero;
    __weak KVVisor *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        KVVisor *y = yo;
        if (!y || y.fichero != f) return;
        [y mirarTamano];
        if (veces > 1) [y esperarTamanos:veces - 1];
    });
}

- (NSDictionary *)estado {
    if (_pendiente) return _pendiente;
    if (!_vista || _vw == 0) return nil;
    int p;
    float x, y;
    kv_vista_a_pagina(_vista, _vw / 2.0, 0.0, &p, &x, &y);
    return @{@"pagina": @(p), @"x": @(x), @"y": @(y), @"zoom": @(kv_vista_zoom_actual(_vista)),
             @"ajuste": @(kv_vista_ajuste_actual(_vista)), @"modo": @(_modo), @"columnas": @(_columnas),
             @"portada": @(_portada), @"giro": @(kv_vista_giro_actual(_vista))};
}

static double num(NSDictionary *d, NSString *k, double si_no) {
    id v = d[k];
    double x = [v isKindOfClass:NSNumber.class] ? [v doubleValue] : si_no;
    return isfinite(x) ? x : si_no;
}

- (void)aplicarEstado:(NSDictionary *)e {
    _modo = num(e, @"modo", 0) == KV_PAGINA ? KV_PAGINA : KV_CONTINUO;
    _columnas = num(e, @"columnas", 1) == 2 ? 2 : 1;
    _portada = num(e, @"portada", 1) != 0;
    kv_vista_modo(_vista, _modo, _enFila = [self caben], _portada);
    kv_vista_giro(_vista, (int)num(e, @"giro", 0));
    int a = (int)num(e, @"ajuste", KV_AJUSTE_AUTO);
    if (a > KV_LIBRE && a <= KV_AJUSTE_AUTO) kv_vista_ajustar(_vista, (kv_ajuste)a);
    else kv_vista_zoom(_vista, (float)num(e, @"zoom", 1), 0, 0);
    int p = (int)fmin(fmax(num(e, @"pagina", 0), 0), _fichero.paginas - 1);
    kv_vista_ir_pagina(_vista, p);
    double x, y;
    kv_vista_a_pantalla(_vista, p, (float)num(e, @"x", 0), (float)num(e, @"y", 0), &x, &y);
    kv_vista_desplazar(_vista, x - _vw / 2.0, y, NULL, NULL);
}

/* ---------- ventana ---------- */

- (void)tile {
    [super tile];
    [self ventanaCambio];
}

- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    [self ventanaCambio];
}

- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    [self ventanaCambio];
}

- (void)viewDidChangeEffectiveAppearance {
    [super viewDidChangeEffectiveAppearance];
    [self colores];
    [self fotograma];
}

- (void)ventanaCambio {
    if (!_vista || !self.window || _colocando) return;
    _escala = self.window.backingScaleFactor;
    NSSize t = self.contentView.frame.size;
    double m = round(self.contentInsets.top * _escala);
    int w = (int)round(t.width * _escala), h = (int)round(t.height * _escala - m);
    if (w <= 0 || h <= 0) return;
    if (w == _vw && h == _vh && m == _margen) return;
    BOOL primera = _vw == 0;
    _vw = w;
    _vh = h;
    _margen = m;
    kv_vista_ventana(_vista, w, h, (float)densidad(self.window.screen ?: NSScreen.mainScreen, _escala));
    if (primera) {
        if (_pendiente) [self aplicarEstado:_pendiente];
        else kv_vista_modo(_vista, _modo, _enFila = [self caben], _portada);
        _pendiente = nil;
    } else { /* mientras cambia (o se pliega la barra lateral) se estira lo que hay */
        double ahora = _movida = CACurrentMediaTime();
        __weak KVVisor *yo = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 90 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
            KVVisor *y = yo;
            if (y && y->_movida == ahora) { y->_movida = 0; [y fotograma]; }
        });
        [self repartir];
    }
    [self ajustarTope];
    [self vistaCambio];
}

/* Cuántas páginas van en cada fila. */
- (int)caben {
    BOOL ancha = _dobleAncha && !_presentacion && _fichero.paginas > 1 && _vw > _vh * 1.2 && _vw / _escala >= 560;
    return _columnas == 2 || ancha ? 2 : 1;
}

- (void)repartir {
    if (_vista && _vw > 0 && _enFila != [self caben]) kv_vista_modo(_vista, _modo, _enFila = [self caben], _portada);
}

- (void)setDobleAncha:(BOOL)si {
    if (si == _dobleAncha) return;
    _dobleAncha = si;
    int era = _enFila;
    [self pararAnimacion];
    [self repartir];
    if (era != _enFila) [self vistaCambio];
}

/* Lo que cabe en unas seis pantallas; si no se ve, casi nada. */
- (void)ajustarTope {
    if (!_pintor.teselas) return;
    size_t t = (size_t)_vw * (size_t)_vh * 4 * 6;
    kv_teselas_tope(_pintor.teselas, _dormido ? (size_t)8 << 20 : MIN(MAX(t, (size_t)96 << 20), (size_t)768 << 20));
}

- (void)setDormido:(BOOL)d {
    if (d == _dormido) return;
    _dormido = d;
    [self ajustarTope];
    if (!d) [self fotograma];
    else kv_doc_soltar_memoria(_fichero.doc);
}

/* ---------- de kv_vista al NSScrollView ---------- */

- (void)vistaCambio {
    if (!_vista || _vw == 0) return;
    double x, y, ancho, a, b;
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    /* el tramo por el que se puede mover, que en modo página es solo la fila en curso */
    kv_vista_desplazar(_vista, 0, -1e15, NULL, NULL);
    kv_vista_posicion(_vista, NULL, &a, NULL, NULL);
    kv_vista_desplazar(_vista, 0, 1e15, NULL, NULL);
    kv_vista_posicion(_vista, NULL, &b, &ancho, NULL);
    kv_vista_poner(_vista, round(x), b - a >= 1.0 ? fmin(fmax(round(y), ceil(a)), floor(b)) : a);
    _origen = b - a >= 1.0 ? ceil(a) : a;
    _alto = (b - a >= 1.0 ? floor(b) - _origen : 0.0) + _vh;

    [self medirLado];

    _colocando = YES;
    NSSize t = NSMakeSize(floor(ancho) / _escala, _alto / _escala);
    if (!NSEqualSizes(_lienzo.frame.size, t)) [_lienzo setFrameSize:t];
    [self recolocar];
    _colocando = NO;
    [self fotograma];
}

- (void)medirLado {
    double x, y, a, b;
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    kv_vista_desplazar(_vista, -1e15, 0, NULL, NULL);
    kv_vista_posicion(_vista, &a, NULL, NULL, NULL);
    kv_vista_poner(_vista, x, y);
    kv_vista_desplazar(_vista, 1e15, 0, NULL, NULL);
    kv_vista_posicion(_vista, &b, NULL, NULL, NULL);
    kv_vista_poner(_vista, x, y);
    _x0 = ceil(a - 1e-6);
    _x1 = floor(b + 1e-6);
    BOOL fijo = _x1 - _x0 < 1.0;
    if (fijo) _x0 = _x1 = round(x);
    if (self.hasHorizontalScroller != !fijo) {
        self.hasHorizontalScroller = !fijo;
        self.horizontalScrollElasticity = fijo ? NSScrollElasticityNone : NSScrollElasticityAutomatic;
    }
}

- (NSRect)limitar:(NSRect)r {
    if (_vista && _vw > 0 && !_colocando) r.origin.x = fmin(fmax(r.origin.x, _x0 / _escala), _x1 / _escala);
    return r;
}

- (void)recolocar {
    double x, y;
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    NSPoint p = NSMakePoint(x / _escala, (y - _origen - _margen) / _escala);
    if (!NSEqualPoints(self.contentView.bounds.origin, p)) {
        [self.contentView scrollToPoint:p];
        [self reflectScrolledClipView:self.contentView];
    }
}

/* ¿Han llegado tamaños de página que cambian el alto? */
- (BOOL)mirarTamano {
    if (!_vista || _vw == 0 || _modo == KV_PAGINA) return NO;
    double alto;
    kv_vista_desplazar(_vista, 0, 0, NULL, NULL);
    kv_vista_posicion(_vista, NULL, NULL, NULL, &alto);
    if (fabs(fmax(alto, _vh) - _alto) < 2.0) return NO;
    [self vistaCambio];
    return YES;
}

- (void)recorteMovido:(NSNotification *)n {
    (void)n;
    if (_colocando || !_vista || _vw == 0) return;
    if ([self mirarTamano]) return;
    NSPoint o = self.contentView.bounds.origin;
    /* la rueda no pasa por constrainBoundsRect; más allá del lienzo, en cambio, es el rebote del sistema */
    double izq = _x0 > 0.0 ? _x0 / _escala : -INFINITY;
    double der = _x1 / _escala < _lienzo.frame.size.width - _vw / _escala - 1.0 ? _x1 / _escala : INFINITY;
    if (o.x < izq || o.x > der) {
        o.x = fmin(fmax(o.x, izq), der);
        _colocando = YES;
        [self.contentView setBoundsOrigin:o];
        _colocando = NO;
    }
    double x, y;
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    double qx = round(o.x * _escala), qy = round(o.y * _escala + _margen + _origen);
    if (_alto <= _vh) qy = y;
    kv_vista_desplazar(_vista, qx - x, fmin(fmax(qy, _origen), _origen + _alto - _vh) - y, NULL, NULL);
    [self medirLado];
    double ahora = CACurrentMediaTime(), dt = ahora - _antesT;
    kv_vista_posicion(_vista, NULL, &y, NULL, NULL);
    if (_tirando) [self dondeVa];
    if (dt > 0.0) _velocidad = dt < 0.1 ? _velocidad * 0.6 + (y - _antesY) / dt * 0.4 : 0.0;
    _antesY = y;
    _antesT = ahora;
    [self fotograma];
}

/* ---------- dibujo ---------- */

- (void)colores {
    [self.effectiveAppearance performAsCurrentDrawingAppearance:^{
        BOOL osc = [[self.effectiveAppearance bestMatchFromAppearancesWithNames:
                     @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqual:NSAppearanceNameDarkAqua];
        NSColor *c;
        if (self->_presentacion) c = NSColor.blackColor;
        else if (osc) c = [NSColor colorWithSRGBRed:.13 green:.13 blue:.14 alpha:1];
        else c = [NSColor colorWithSRGBRed:.915 green:.915 blue:.925 alpha:1];
        self.backgroundColor = c;
    }];
    [_papeles.allValues makeObjectsPerformSelector:@selector(removeFromSuperlayer)];
    [_papeles removeAllObjects];
}

- (KVPapel *)papelNuevo:(int)p {
    KVPapel *c = [KVPapel layer];
    c->pagina = p;
    c.backgroundColor = KVColor(kv_tema_color(_tema, 0xFFFFFF)).CGColor;
    if (!_presentacion) {
        c.shadowOpacity = kv_tema_es_oscuro(_tema) ? .6f : .16f;
        c.shadowRadius = 5;
        c.shadowOffset = CGSizeMake(0, 1.5);
        c.shadowColor = gris(0);
    }
    [_capaPapel addSublayer:c];
    return c;
}

- (void)fotograma {
    if (!_vista || _vw == 0 || !_pintor.teselas || _pintando) return;
    _pintando = YES; /* kv_vista puede corregir la disposición aquí dentro */
    kv_hoja h[HOJAS], cerca[HOJAS];
    double x, y;
    int n = kv_vista_hojas(_vista, _modo == KV_PAGINA ? 0.0 : _margen, h, HOJAS), nv = n;
    double v = CACurrentMediaTime() - _antesT < 0.1 ? _velocidad : 0.0;
    int nc = kv_vista_fotograma(_vista, _vh * 1.5, v, cerca, HOJAS, NULL);
    for (int i = 0; i < nc && n < HOJAS; i++) {
        BOOL esta = NO;
        for (int j = 0; j < nv && !esta; j++) esta = h[j].pagina == cerca[i].pagina;
        if (!esta) h[n++] = cerca[i];
    }
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    double dx = round(x), dy = y - _origen; /* de la ventana al lienzo, en píxeles enteros */
    if (_alto > _vh) dy = round(dy);

    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [self colocarPapeles:h n:nv dx:dx dy:dy];

    for (int i = 0; i < n; i++) h[i].y += _margen; /* para las teselas, la ventana incluye lo que tapa la barra */
    kv_fotograma f = {
        .hojas = h, .n = n, .n_visibles = nv, .ventana_w = _vw, .ventana_h = _vh + (int)_margen,
        .giro = kv_vista_giro_actual(_vista), .tema = _tema,
        .velocidad = v, .en_gesto = self.enGesto,
    };
    int k = kv_teselas_fotograma(_pintor.teselas, &f, _piezas, PIEZAS);
    BOOL falta = kv_teselas_avisar(_pintor.teselas);
    BOOL cubierto = _nueva && [self cubre:h n:nv piezas:k];
    if (_vieja == 0 || CACurrentMediaTime() > _vieja || cubierto) {
        _vieja = 0;
        [self colocarTeselas:k dx:dx dy:dy - _margen];
    }
    _completo = k > 0 && [self cubre:h n:nv piezas:k];
    [_lienzo colocarMarcas];
    if (cubierto) {
        _nueva = NO;
        [_lienzo.formulario dibujoListo];
        [_lienzo.notas dibujoListo];
    }
    [CATransaction commit];
    if (k > 0) {
        static dispatch_once_t una;
        dispatch_once(&una, ^{ KVMarca("primera tesela en su capa"); });
    }
    _pintando = NO;

    int p = kv_vista_pagina(_vista);
    float z = kv_vista_zoom_actual(_vista);
    if (p != _dichaPagina || z != _dichoZoom) {
        _dichaPagina = p;
        _dichoZoom = z;
        [_delegado visorCambio:self];
    }
    if (falta) [_delegado visor:self decir:L(@"A esta página le falta contenido: no hay memoria suficiente.")];
}

/* Tras recargar: ¿tiene ya algo que enseñar cada hoja visible? */
- (BOOL)cubre:(const kv_hoja *)h n:(int)n piezas:(int)k {
    for (int i = 0; i < n; i++) {
        double cx = h[i].x + h[i].ancho / 2.0, cy = fmin(fmax(h[i].y + h[i].alto / 2.0, 1.0), _vh + _margen - 1.0);
        BOOL si = NO;
        for (int j = 0; j < k && !si; j++) {
            const kv_pieza *z = &_piezas[j];
            si = z->nitida && cx >= z->x && cx <= z->x + z->w && cy >= z->y && cy <= z->y + z->h;
        }
        if (!si) return NO;
    }
    return YES;
}

- (void)colocarPapeles:(const kv_hoja *)h n:(int)n dx:(double)dx dy:(double)dy {
    for (KVPapel *c in _papeles.objectEnumerator) c->usada = NO;
    _nHojas = n;
    for (int i = 0; i < n; i++) {
        CGRect r = CGRectMake((h[i].x + dx) / _escala, (h[i].y + dy) / _escala, h[i].ancho / _escala, h[i].alto / _escala);
        _visibles[i] = (KVHoja){h[i].pagina, r};
        NSNumber *clave = @(h[i].pagina);
        KVPapel *c = _papeles[clave];
        if (!c) _papeles[clave] = c = [self papelNuevo:h[i].pagina];
        c->usada = YES;
        if (!CGRectEqualToRect(c.frame, r)) {
            c.frame = r;
            if (!_presentacion) {
                CGPathRef s = CGPathCreateWithRect(CGRectMake(0, 0, r.size.width, r.size.height), NULL);
                c.shadowPath = s;
                CGPathRelease(s);
            }
        }
    }
    NSMutableArray *fuera = nil;
    for (KVPapel *c in _papeles.objectEnumerator) if (!c->usada) [fuera ?: (fuera = [NSMutableArray new]) addObject:c];
    for (KVPapel *c in fuera) {
        [c removeFromSuperlayer];
        [_papeles removeObjectForKey:@(c->pagina)];
    }
}

- (void)colocarTeselas:(int)n dx:(double)dx dy:(double)dy {
    for (KVTesela *c in _teselas) c->usada = NO;
    KVTesela *de[PIEZAS];
    memset(de, 0, sizeof(de));
    /* primero, las que ya tienen su textura: así desplazarse no cambia el contenido de ninguna capa */
    for (int i = 0; i < n; i++) {
        const kv_pieza *z = &_piezas[i];
        id s = (__bridge id)KVSuperficie(z->textura);
        for (KVTesela *c in _teselas) {
            if (c->usada || c.contents != s || c->u[0] != z->u0 || c->u[1] != z->v0 || c->u[2] != z->u1 || c->u[3] != z->v1) continue;
            c->usada = YES;
            de[i] = c;
            break;
        }
    }
    NSUInteger libre = 0;
    for (int i = 0; i < n; i++) {
        const kv_pieza *z = &_piezas[i];
        KVTesela *c = de[i];
        if (!c) {
            while (libre < _teselas.count && _teselas[libre]->usada) libre++;
            if (libre < _teselas.count) {
                c = _teselas[libre];
            } else {
                c = [KVTesela layer];
                c.opaque = YES;
                c.edgeAntialiasingMask = 0; /* sin costuras entre vecinas */
                [_teselas addObject:c];
                [_capaTeselas addSublayer:c];
            }
            c->usada = YES;
            c.contents = (__bridge id)KVSuperficie(z->textura);
            c->u[0] = z->u0; c->u[1] = z->v0; c->u[2] = z->u1; c->u[3] = z->v1;
            c.contentsRect = CGRectMake(z->u0, z->v0, z->u1 - z->u0, z->v1 - z->v0);
        }
        CGRect r = CGRectMake((z->x + dx) / _escala, (z->y + dy) / _escala, z->w / _escala, z->h / _escala);
        if (!CGRectEqualToRect(c.frame, r)) c.frame = r;
        if (c.zPosition != i) c.zPosition = i;
        if (c.hidden) c.hidden = NO;
    }
    NSUInteger sobran = 0;
    for (NSUInteger i = _teselas.count; i-- > 0;) {
        KVTesela *c = _teselas[i];
        if (c->usada) continue;
        if (++sobran > 16) {
            [c removeFromSuperlayer];
            [_teselas removeObjectAtIndex:i];
        } else if (!c.hidden) {
            c.hidden = YES;
            c.contents = nil; /* suelta la superficie para que se pueda reutilizar */
        }
    }
}

/* ---------- coordenadas ---------- */

- (NSPoint)enVentana:(NSPoint)p { /* del lienzo a píxeles de la ventana de kv_vista */
    double x, y;
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    return NSMakePoint(p.x * _escala - x, p.y * _escala + _origen - y);
}

- (BOOL)punto:(NSPoint)p enPagina:(int *)pag x:(float *)x y:(float *)y {
    if (!_vista || _vw == 0) return NO;
    NSPoint q = [self enVentana:p];
    return kv_vista_a_pagina(_vista, q.x, q.y, pag, x, y);
}

- (CGPoint)puntoX:(float)px y:(float)py enHoja:(const KVHoja *)h {
    float w, a;
    kv_doc_tam(_fichero.doc, h->pagina, &w, &a);
    double fx = px / w, fy = py / a, t = fx;
    switch (kv_vista_giro_actual(_vista)) {
    case 90: fx = 1.0 - fy; fy = t; break;
    case 180: fx = 1.0 - fx; fy = 1.0 - fy; break;
    case 270: fx = fy; fy = 1.0 - t; break;
    default: break;
    }
    return CGPointMake(h->caja.origin.x + fx * h->caja.size.width, h->caja.origin.y + fy * h->caja.size.height);
}

/* ---------- órdenes ---------- */

- (void)irA:(const kv_destino *)d {
    if (!_vista) return;
    [self pararAnimacion];
    int p = self.pagina;
    kv_vista_ir(_vista, d);
    [self vistaCambio];
    if (_vw > 0 && p != self.pagina) [_delegado visor:self saltoDesde:p];
}

- (void)tirando:(BOOL)si {
    _tirando = si;
    [self dondeVa];
}

- (void)dondeVa {
    NSScroller *t = self.verticalScroller;
    [_delegado visor:self tirando:_tirando ? [t convertRect:[t rectForPart:NSScrollerKnob] toView:nil] : NSZeroRect];
}

- (void)irAPagina:(int)p {
    kv_destino d = {.pagina = MIN(MAX(p, 0), _fichero.paginas - 1), .x = NAN, .y = NAN, .zoom = 0};
    [self irA:&d];
}

- (NSRect)mostrarPagina:(int)p caja:(kv_rect)c tapa:(NSRect)tapa {
    if (!_vista || _vw == 0) return NSZeroRect;
    [self pararAnimacion];
    kv_vista_mostrar(_vista, p, c);
    NSRect r = [self caja:c dePagina:p];
    if (NSIntersectsRect(r, tapa)) { /* se ve, pero debajo de lo que flota: al tercio de arriba, como hace kv_vista_mostrar */
        kv_vista_desplazar(_vista, 0, r.origin.y * _escala - _vh / 3.0, NULL, NULL);
        r = [self caja:c dePagina:p];
    }
    [self vistaCambio];
    return r;
}

/* En puntos de la ventana, sin contar lo que tapa la barra. */
- (NSRect)caja:(kv_rect)c dePagina:(int)p {
    double x0, y0, x1, y1;
    kv_vista_a_pantalla(_vista, p, c.x0, c.y0, &x0, &y0);
    kv_vista_a_pantalla(_vista, p, c.x1, c.y1, &x1, &y1);
    return NSMakeRect(fmin(x0, x1) / _escala, fmin(y0, y1) / _escala, fabs(x1 - x0) / _escala, fabs(y1 - y0) / _escala);
}

- (void)pasarPagina:(int)n {
    if (!_vista) return;
    [self pararAnimacion];
    int p = self.pagina, paso = _enFila;
    if (paso == 2 && _portada && p == 0 && n > 0) paso = 1;
    p = MIN(MAX(p + n * paso, 0), _fichero.paginas - 1);
    kv_vista_ir_pagina(_vista, p);
    [self vistaCambio];
}

- (void)atras { [self pararAnimacion]; if (_vista && kv_vista_atras(_vista)) [self vistaCambio]; else NSBeep(); }
- (void)adelante { [self pararAnimacion]; if (_vista && kv_vista_adelante(_vista)) [self vistaCambio]; else NSBeep(); }

- (void)girar:(int)grados {
    if (!_vista) return;
    [self pararAnimacion];
    kv_vista_giro(_vista, kv_vista_giro_actual(_vista) + grados);
    [self vistaCambio];
    [_delegado visorCambio:self];
}

- (void)modo:(kv_modo)m columnas:(int)c portada:(BOOL)p {
    [self pararAnimacion];
    _modo = m;
    _columnas = c;
    _portada = p;
    if (!_vista) return;
    kv_vista_modo(_vista, m, _enFila = [self caben], p);
    [self vistaCambio];
    [_delegado visorCambio:self];
}

- (void)setTema:(kv_tema)t {
    if (t == _tema) return;
    _tema = t;
    [_lienzo.formulario refrescarTodo];
    [self colores];
    [self fotograma];
}

- (void)setPresentacion:(BOOL)p {
    _presentacion = p;
    [self colores];
    [self fotograma];
}

/* ---------- desplazamiento animado y zoom ---------- */

- (BOOL)sinAnimar {
    return !(self.window.occlusionState & NSWindowOcclusionStateVisible) ||
           NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
}

- (void)arrancarReloj {
    if (_reloj) return;
    _tick = CACurrentMediaTime();
    if (@available(macOS 14.0, *)) {
        CADisplayLink *l = [self displayLinkWithTarget:self selector:@selector(paso:)];
        l.preferredFrameRateRange = CAFrameRateRangeMake(60, 120, 120);
        [l addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        _reloj = l;
    } else {
        NSTimer *t = [NSTimer timerWithTimeInterval:1 / 120.0 target:self selector:@selector(paso:) userInfo:nil repeats:YES];
        [NSRunLoop.mainRunLoop addTimer:t forMode:NSRunLoopCommonModes];
        _reloj = t;
    }
}

- (void)pararReloj {
    [_reloj invalidate];
    _reloj = nil;
}

- (void)pararAnimacion {
    BOOL z = _animaZoom;
    _animaPos = _animaZoom = NO;
    [self pararReloj];
    if (z) [self fotograma];
}

- (void)paso:(id)r {
    (void)r;
    double ahora = CACurrentMediaTime(), dt = fmin(ahora - _tick, 0.05);
    _tick = ahora;
    if (_animaPos) {
        NSPoint o = self.contentView.bounds.origin;
        double k = 1.0 - exp(-dt / 0.055);
        NSPoint q = NSMakePoint(o.x + (_meta.x - o.x) * k, o.y + (_meta.y - o.y) * k);
        if (fabs(_meta.x - q.x) < 0.6 && fabs(_meta.y - q.y) < 0.6) {
            q = _meta;
            _animaPos = NO;
        }
        [self moverRecorte:q];
    }
    if (_animaZoom) {
        _zt = fmin(_zt + dt / 0.2, 1.0);
        double e = 1.0 - pow(1.0 - _zt, 3.0);
        [self ponerZoom:exp(log(_z0) + (log(_z1) - log(_z0)) * e) avance:e];
        if (_zt >= 1.0) [self acabarZoom];
        else [self vistaCambio];
    }
    if (!_animaPos && !_animaZoom) [self pararReloj];
}

- (void)moverRecorte:(NSPoint)q {
    q.x = round(q.x * _escala) / _escala;
    q.y = round(q.y * _escala) / _escala;
    [self.contentView scrollToPoint:q];
    [self reflectScrolledClipView:self.contentView];
}

- (void)irARecorte:(NSPoint)q {
    NSRect r = self.contentView.bounds;
    r.origin = q;
    q = [self.contentView constrainBoundsRect:r].origin;
    if (_animaZoom) [self pararAnimacion];
    if ([self sinAnimar]) { [self moverRecorte:q]; return; }
    _meta = q;
    _animaPos = YES;
    [self arrancarReloj];
}

- (void)desplazar:(double)dy horizontal:(double)dx {
    if (!_vista || _vw == 0) return;
    NSPoint o = _animaPos ? _meta : self.contentView.bounds.origin;
    double max = (_alto - _vh - _margen) / _escala, min = -_margen / _escala;
    if (_modo == KV_PAGINA && ((dy > 0 && o.y >= max - 1) || (dy < 0 && o.y <= min + 1))) {
        int p = self.pagina;
        [self pasarPagina:dy > 0 ? 1 : -1];
        if (dy < 0 && self.pagina != p) [self irAlPieDeFila];
        return;
    }
    [self irARecorte:NSMakePoint(o.x + dx, o.y + dy)];
}

- (void)irAlPieDeFila {
    kv_vista_desplazar(_vista, 0, 1e15, NULL, NULL);
    [self vistaCambio];
}

- (void)desplazarPantalla:(double)p {
    double alto = _vh / _escala;
    [self desplazar:p * fmax(alto - 40.0, alto * 0.8) horizontal:0];
}

- (void)irAlPrincipio:(BOOL)si {
    [self irAPagina:si ? 0 : _fichero.paginas - 1];
    if (!si && _vista) [self irAlPieDeFila];
}

- (void)ponerZoom:(double)z avance:(double)e {
    NSPoint q = NSMakePoint(_zc.x + (_zd.x - _zc.x) * e, _zc.y + (_zd.y - _zc.y) * e);
    kv_vista_zoom(_vista, (float)z, (float)_zp.x, (float)_zp.y);
    kv_vista_desplazar(_vista, _zp.x - q.x, _zp.y - q.y, NULL, NULL);
    _zp = q;
}

/* `d`: a qué punto de la ventana va a parar lo que ahora está en `c`. */
- (void)animarZoom:(double)z desde:(NSPoint)c hasta:(NSPoint)d ajuste:(kv_ajuste)a {
    [self pararAnimacion];
    _z0 = kv_vista_zoom_actual(_vista);
    _z1 = z;
    _zc = _zp = c;
    _zd = d;
    _zAjuste = a;
    _zt = 0;
    if ([self sinAnimar] || fabs(log(_z1 / _z0)) < 0.002) {
        [self acabarZoom];
        return;
    }
    _animaZoom = YES;
    [self arrancarReloj];
}

- (void)acabarZoom {
    _animaZoom = NO;
    [self ponerZoom:_z1 avance:1];
    if (_zAjuste != KV_LIBRE) kv_vista_ajustar(_vista, _zAjuste);
    [self vistaCambio];
}

/* A qué zoom llevaría una orden de kv_vista, sin quedarse en él. */
- (double)probar:(void (^)(void))orden {
    double x, y;
    float z = kv_vista_zoom_actual(_vista);
    kv_ajuste a = kv_vista_ajuste_actual(_vista);
    kv_vista_posicion(_vista, &x, &y, NULL, NULL);
    orden();
    double r = kv_vista_zoom_actual(_vista);
    if (a != KV_LIBRE) kv_vista_ajustar(_vista, a);
    else kv_vista_zoom(_vista, z, 0, 0);
    kv_vista_poner(_vista, x, y);
    return r;
}

- (void)zoomPaso:(int)n {
    if (!_vista || _vw == 0) return;
    if (_animaZoom) [self terminarYa];
    NSPoint c = NSMakePoint(_vw / 2.0, _vh / 2.0);
    kv_vista *v = _vista;
    [self animarZoom:[self probar:^{ kv_vista_zoom_paso(v, n, 0, 0); }] desde:c hasta:c ajuste:KV_LIBRE];
}

- (void)terminarYa {
    [self pararReloj];
    _animaPos = NO;
    [self acabarZoom];
}

- (void)zoomA:(double)z {
    if (!_vista || _vw == 0) return;
    NSPoint c = NSMakePoint(_vw / 2.0, _vh / 2.0);
    [self animarZoom:z desde:c hasta:c ajuste:KV_LIBRE];
}

- (void)encuadrar:(kv_rect)caja pagina:(int)p desde:(NSPoint)punto {
    if (!_vista || _vw == 0) return;
    int q;
    float px, py;
    double x, y;
    NSPoint c = [self enVentana:punto];
    kv_vista_a_pagina(_vista, c.x, c.y, &q, &px, &py);
    kv_vista *v = _vista;
    double *dx = &x, *dy = &y;
    double z = [self probar:^{
        kv_vista_encuadrar(v, p, caja, (float)c.x, (float)c.y);
        kv_vista_a_pantalla(v, q, px, py, dx, dy);
    }];
    [self animarZoom:z desde:c hasta:NSMakePoint(x, y) ajuste:KV_LIBRE];
}

- (void)ajustar:(kv_ajuste)a {
    if (!_vista || _vw == 0) return;
    if (_animaZoom) [self terminarYa];
    NSPoint c = NSMakePoint(_vw / 2.0, 0);
    kv_vista *v = _vista;
    [self animarZoom:[self probar:^{ kv_vista_ajustar(v, a); }] desde:c hasta:c ajuste:a];
}

- (void)gestoZoom:(NSEvent *)e {
    if (!_vista || _vw == 0) return;
    if (e.phase & NSEventPhaseBegan) { [self pararAnimacion]; _gesto = YES; }
    NSPoint c = [self enVentana:[_lienzo convertPoint:e.locationInWindow fromView:nil]];
    if (e.magnification != 0)
        kv_vista_zoom(_vista, (float)(kv_vista_zoom_actual(_vista) * fmax(1.0 + e.magnification, 0.2)), (float)c.x, (float)c.y);
    if (e.phase & (NSEventPhaseEnded | NSEventPhaseCancelled)) _gesto = NO;
    [self vistaCambio];
}

- (void)scrollWheel:(NSEvent *)e {
    if (_animaPos || _animaZoom) [self pararAnimacion];
    if (e.modifierFlags & NSEventModifierFlagCommand && _vista) { /* como en los navegadores */
        double k = e.hasPreciseScrollingDeltas ? e.scrollingDeltaY * 0.005 : e.scrollingDeltaY * 0.1;
        NSPoint c = [self enVentana:[_lienzo convertPoint:e.locationInWindow fromView:nil]];
        if (k == 0 || e.momentumPhase != 0) return;
        kv_vista_zoom(_vista, (float)(kv_vista_zoom_actual(_vista) * exp(k)), (float)c.x, (float)c.y);
        _movida = 0;
        [self vistaCambio];
        return;
    }
    if (_modo == KV_PAGINA && [self pasaPagina:e]) return;
    [super scrollWheel:e];
}

/* Modo página: al llegar al borde, seguir desplazando pasa a la siguiente; una por gesto. */
- (BOOL)pasaPagina:(NSEvent *)e {
    if (e.phase & NSEventPhaseBegan) { _pasado = 0; _yaPaso = NO; }
    if (_yaPaso && (e.phase != 0 || e.momentumPhase != 0)) return YES;
    double dy = -e.scrollingDeltaY, y = self.contentView.bounds.origin.y;
    if (fabs(dy) <= fabs(e.scrollingDeltaX) || e.momentumPhase != 0) return NO;
    BOOL abajo = y >= (_alto - _vh - _margen) / _escala - 1, arriba = y <= -_margen / _escala + 1;
    if (!((dy > 0 && abajo) || (dy < 0 && arriba))) { _pasado = 0; return NO; }
    if (!e.hasPreciseScrollingDeltas) dy *= 40;
    _pasado = _pasado * dy < 0 ? dy : _pasado + dy;
    if (fabs(_pasado) < 40) return e.phase != 0;
    int p = self.pagina, s = _pasado > 0 ? 1 : -1;
    _pasado = 0;
    _yaPaso = e.phase != 0;
    [self pasarPagina:s];
    if (s < 0 && self.pagina != p) [self irAlPieDeFila];
    return YES;
}

@end
