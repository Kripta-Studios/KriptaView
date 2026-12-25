/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFormulario.h"
#import "KVNotas.h"

/* ---------- datos de una página ---------- */

@implementation KVDatos {
    KVFichero *_f;
    kv_enlace *_e;
    kv_nota *_no;
    kv_campo *_ca;
}
+ (instancetype)de:(int)p en:(KVFichero *)f { /* bloquea */
    KVDatos *d = [self new];
    d->_f = f;
    d->_texto = kv_doc_texto(f.doc, p);
    d->_nEnlaces = kv_doc_enlaces(f.doc, p, &d->_e);
    d->_nNotas = kv_doc_notas(f.doc, p, &d->_no);
    d->_nCampos = kv_doc_campos(f.doc, p, &d->_ca);
    if (d->_nCampos > 0 && !f.rellenable) { /* cifrado: se ve, pero no se podría guardar */
        kv_campos_liberar(d->_ca, d->_nCampos);
        d->_ca = NULL;
        d->_nCampos = 0;
    }
    NSMutableArray *v = [NSMutableArray new];
    for (KVAdjunto *a in [KVAdjunto de:f pagina:p]) if (a.caja.x1 > a.caja.x0 && a.caja.y1 > a.caja.y0) [v addObject:a];
    d->_adjuntos = v;
    return d;
}
- (const kv_campo *)campos { return _ca; }
- (const kv_enlace *)enlaces { return _e; }
- (const kv_nota *)notas { return _no; }
- (void)dealloc {
    if (_texto) kv_texto_soltar(_texto);
    if (_e) kv_enlaces_liberar(_e, _nEnlaces);
    if (_no) kv_notas_liberar(_no, _nNotas);
    if (_ca) kv_campos_liberar(_ca, _nCampos);
}
@end

/* ---------- marcas de una hoja ---------- */

@interface KVMarcas : NSObject { @public CAShapeLayer *seleccion, *hallazgos, *actual, *clips; NSUInteger version; CGSize tam; int giro; BOOL usada; } @end
@implementation KVMarcas @end

typedef struct lugar { int p, i; } lugar;
static BOOL antes(lugar a, lugar b) { return a.p < b.p || (a.p == b.p && a.i < b.i); }

@implementation KVLienzo {
    NSMutableDictionary<NSNumber *, KVMarcas *> *_marcas;
    NSUInteger _version;

    dispatch_queue_t _cola;
    NSMutableDictionary<NSNumber *, KVDatos *> *_datos;
    NSMutableDictionary<NSNumber *, NSMutableArray *> *_esperan; /* pedidas, y qué hacer cuando lleguen */
    BOOL _vaAPedir;

    BOOL _hay;
    lugar _a0, _a1, _foco;   /* el ancla es un tramo: una palabra o una línea con doble o triple clic */
    int _grano;              /* 1 carácter, 2 palabra, 3 línea */
    BOOL _arrastrando, _pulsado;
    NSPoint _donde;          /* del ratón, en la ventana */
    NSTimer *_rodar;

    NSData *_hallazgos;
    int _actual;

    NSString *_aviso;
    NSPopover *_globo;
    KVNota *_notaGlobo;
    kv_ajuste _ajusteAntes;  /* del doble toque */
    double _g;               /* cuándo se pulsó la primera g de «gg» */
}

- (instancetype)initConVisor:(KVVisor *)v {
    if (!(self = [super initWithFrame:NSMakeRect(0, 0, 100, 100)])) return nil;
    _visor = v;
    self.wantsLayer = YES;
    self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
    _marcas = [NSMutableDictionary new];
    _datos = [NSMutableDictionary new];
    _esperan = [NSMutableDictionary new];
    _actual = -1;
    _formulario = [[KVFormulario alloc] initEn:self];
    _notas = [[KVNotas alloc] initEn:self];
    _cola = dispatch_queue_create("texto", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
        owner:self userInfo:nil]];
    return self;
}

- (NSUndoManager *)undoManager { return [(NSDocument *)self.window.windowController.document undoManager]; }
- (void)undo:(id)s { (void)s; [self.undoManager undo]; } /* NSWindow miraría el suyo */
- (void)redo:(id)s { (void)s; [self.undoManager redo]; }
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
- (BOOL)wantsUpdateLayer { return YES; }
- (void)updateLayer { }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
/* Mientras se dibuja, un campo del formulario no se queda con el ratón. */
- (NSView *)hitTest:(NSPoint)p {
    NSView *v = [super hitTest:p];
    return v && _notas.activo ? self : v;
}
- (NSFocusRingType)focusRingType { return NSFocusRingTypeNone; }

- (void)documentoCambiado:(BOOL)recarga {
    [_datos removeAllObjects];
    [_esperan removeAllObjects];
    _hallazgos = nil;
    _actual = -1;
    [self quitarSeleccion];
    [self cerrarGlobo];
    [self avisar:nil];
    _version++;
    if (!recarga) for (NSNumber *k in _marcas.allKeys) [self quitarMarcas:k];
    [_formulario documentoCambiado:recarga];
    [_notas documentoCambiado:recarga];
    [self accesibleCambio];
}

/* ---------- texto y enlaces en segundo plano ---------- */

- (KVDatos *)datos:(int)p { return _datos[@(p)]; }

- (void)datos:(int)p listos:(void (^)(KVDatos *))hacer {
    KVFichero *f = _visor.fichero;
    if (!f || p < 0 || p >= f.paginas) return;
    NSNumber *k = @(p);
    if (_datos[k]) { if (hacer) hacer(_datos[k]); return; }
    if (_esperan[k]) { if (hacer) [_esperan[k] addObject:hacer]; return; }
    _esperan[k] = hacer ? [NSMutableArray arrayWithObject:hacer] : [NSMutableArray new];
    __weak KVLienzo *yo = self;
    dispatch_async(_cola, ^{
        KVDatos *d = [KVDatos de:p en:f];
        dispatch_async(dispatch_get_main_queue(), ^{ [yo llegan:d pagina:p de:f]; });
    });
}

- (void)llegan:(KVDatos *)d pagina:(int)p de:(KVFichero *)f {
    if (_visor.fichero != f) return;
    NSArray *hacer = _esperan[@(p)];
    [_esperan removeObjectForKey:@(p)];
    [self hacerSitio];
    _datos[@(p)] = d;
    for (void (^b)(KVDatos *) in hacer) b(d);
    _version++;
    [_formulario llegan:d pagina:p];
    [self marcasYa];
    [self accesibleTexto:p];
}

- (void)hacerSitio {
    if (_datos.count < 32) return;
    int p = _visor.pagina;
    NSNumber *lejos = nil;
    for (NSNumber *k in _datos)
        if (!lejos || abs(k.intValue - p) > abs(lejos.intValue - p)) lejos = k;
    [_datos removeObjectForKey:lejos];
}

/* Las hojas a la vista. Mientras se desplaza se espera: primero, el dibujo. */
- (void)pedirVisibles {
    BOOL falta = NO;
    for (int i = 0; i < _visor.nHojas && i < 12; i++) {
        NSNumber *k = @(_visor.hojas[i].pagina);
        falta |= !_datos[k] && !_esperan[k];
    }
    if (!falta || _vaAPedir) return;
    _vaAPedir = YES;
    __weak KVLienzo *yo = self;
    int64_t espera = _hallazgos || _hay ? 0 : 120 * NSEC_PER_MSEC;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, espera), dispatch_get_main_queue(), ^{
        KVLienzo *y = yo;
        if (!y) return;
        y->_vaAPedir = NO;
        for (int i = 0; i < y.visor.nHojas && i < 12; i++) [y datos:y.visor.hojas[i].pagina listos:nil];
    });
}

/* ---------- marcas: selección y hallazgos ---------- */

- (void)marcasYa {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [self colocarMarcas];
    [CATransaction commit];
}

- (void)quitarMarcas:(NSNumber *)k {
    KVMarcas *m = _marcas[k];
    [m->seleccion removeFromSuperlayer];
    [m->hallazgos removeFromSuperlayer];
    [m->actual removeFromSuperlayer];
    [m->clips removeFromSuperlayer];
    [_marcas removeObjectForKey:k];
}

- (CAShapeLayer *)marca:(CAShapeLayer *)c camino:(CGMutablePathRef)p color:(NSColor *)color hoja:(const KVHoja *)h {
    if (CGPathIsEmpty(p)) {
        c.path = NULL;
        return c;
    }
    if (!c) {
        c = [CAShapeLayer layer];
        c.zPosition = 2;
        [self.layer addSublayer:c];
    }
    c.frame = h->caja;
    c.path = p;
    __block CGColorRef col = NULL;
    [self.effectiveAppearance performAsCurrentDrawingAppearance:^{ col = CGColorRetain(color.CGColor); }];
    c.fillColor = col;
    CGColorRelease(col);
    return c;
}

- (void)tramo:(const kv_texto *)t desde:(int)a hasta:(int)b hoja:(const KVHoja *)h en:(CGMutablePathRef)camino {
    kv_cuad fijas[256], *v = fijas;
    int n = kv_texto_cajas(t, a, b, fijas, 256);
    if (n > 256) {
        v = malloc((size_t)n * sizeof(*v));
        if (!v) return;
        n = MIN(n, kv_texto_cajas(t, a, b, v, n));
    }
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 4; k++) {
            CGPoint q = [_visor puntoX:v[i].x[k] y:v[i].y[k] enHoja:h];
            q.x -= h->caja.origin.x;
            q.y -= h->caja.origin.y;
            if (k == 0) CGPathMoveToPoint(camino, NULL, q.x, q.y);
            else CGPathAddLineToPoint(camino, NULL, q.x, q.y);
        }
        CGPathCloseSubpath(camino);
    }
    if (v != fijas) free(v);
}

- (void)colocarMarcas {
    [self pedirVisibles];
    [_formulario colocar];
    [_notas colocar];
    BOOL clips = NO;
    for (int i = 0; i < _visor.nHojas && !clips; i++) clips = _datos[@(_visor.hojas[i].pagina)].adjuntos.count > 0;
    if (!_hay && !_hallazgos && !clips && _marcas.count == 0) return;
    int giro = _visor.vista ? kv_vista_giro_actual(_visor.vista) : 0;
    for (KVMarcas *m in _marcas.objectEnumerator) m->usada = NO;
    for (int i = 0; i < _visor.nHojas; i++) {
        const KVHoja *h = &_visor.hojas[i];
        NSNumber *k = @(h->pagina);
        KVMarcas *m = _marcas[k];
        if (!m) {
            if (!_hay && !_hallazgos && !_datos[k].adjuntos.count) continue;
            _marcas[k] = m = [KVMarcas new];
            m->version = NSUIntegerMax;
        }
        m->usada = YES;
        if (m->version == _version && CGSizeEqualToSize(m->tam, h->caja.size) && m->giro == giro) {
            if (m->seleccion && !CGRectEqualToRect(m->seleccion.frame, h->caja)) m->seleccion.frame = h->caja;
            if (m->hallazgos && !CGRectEqualToRect(m->hallazgos.frame, h->caja)) m->hallazgos.frame = h->caja;
            if (m->actual && !CGRectEqualToRect(m->actual.frame, h->caja)) m->actual.frame = h->caja;
            if (m->clips && !CGRectEqualToRect(m->clips.frame, h->caja)) m->clips.frame = h->caja;
            continue;
        }
        m->version = _version;
        m->tam = h->caja.size;
        m->giro = giro;
        CGMutablePathRef s = CGPathCreateMutable(), t = CGPathCreateMutable(), u = CGPathCreateMutable(), w = CGPathCreateMutable();
        const kv_texto *texto = _datos[k].texto;
        int a, b;
        if (texto && [self seleccionEn:h->pagina de:kv_texto_n(texto) desde:&a hasta:&b]) [self tramo:texto desde:a hasta:b hoja:h en:s];
        if (texto && _hallazgos) {
            const kv_hallazgo *v = _hallazgos.bytes;
            int n = (int)(_hallazgos.length / sizeof(*v)), lo = 0, hi = n;
            while (lo < hi) { int c = (lo + hi) / 2; if (v[c].pagina < h->pagina) lo = c + 1; else hi = c; }
            for (; lo < n && v[lo].pagina == h->pagina; lo++) [self tramo:texto desde:v[lo].desde hasta:v[lo].hasta hoja:h en:lo == _actual ? u : t];
        }
        for (KVAdjunto *x in _datos[k].adjuntos) { /* puede no traer dibujo: se marca como un campo, que también se pulsa */
            CGPoint p = [_visor puntoX:x.caja.x0 y:x.caja.y0 enHoja:h], q = [_visor puntoX:x.caja.x1 y:x.caja.y1 enHoja:h];
            CGPathAddRect(w, NULL, CGRectMake(fmin(p.x, q.x) - h->caja.origin.x, fmin(p.y, q.y) - h->caja.origin.y, fabs(p.x - q.x), fabs(p.y - q.y)));
        }
        m->clips = [self marca:m->clips camino:w color:[NSColor.controlAccentColor colorWithAlphaComponent:.12] hoja:h];
        m->seleccion = [self marca:m->seleccion camino:s color:[NSColor.controlAccentColor colorWithAlphaComponent:.30] hoja:h];
        m->hallazgos = [self marca:m->hallazgos camino:t color:[NSColor.systemYellowColor colorWithAlphaComponent:.42] hoja:h];
        m->actual = [self marca:m->actual camino:u color:[NSColor.systemOrangeColor colorWithAlphaComponent:.38] hoja:h];
        if (m->actual) { /* con borde, para que se distinga sin tapar el texto */
            m->actual.strokeColor = NSColor.systemOrangeColor.CGColor;
            m->actual.lineWidth = 1.5;
        }
        CGPathRelease(s);
        CGPathRelease(t);
        CGPathRelease(u);
        CGPathRelease(w);
    }
    for (NSNumber *k in _marcas.allKeys) if (!_marcas[k]->usada) [self quitarMarcas:k];
}

- (void)hallazgos:(const kv_hallazgo *)v n:(int)n actual:(int)actual {
    _hallazgos = n > 0 ? [NSData dataWithBytes:v length:(size_t)n * sizeof(*v)] : nil;
    _actual = actual;
    _version++;
    [self marcasYa];
}

/* ---------- selección ---------- */

- (BOOL)haySeleccion { return _hay && (antes(_a0, _a1) || antes(_foco, _a0) || antes(_a1, _foco)); }

- (void)extremos:(lugar *)a :(lugar *)b {
    *a = antes(_foco, _a0) ? _foco : _a0;
    *b = antes(_a1, _foco) ? _foco : _a1;
}

- (BOOL)seleccionEn:(int)p de:(int)n desde:(int *)desde hasta:(int *)hasta {
    if (!self.haySeleccion) return NO;
    lugar a, b;
    [self extremos:&a :&b];
    if (p < a.p || p > b.p) return NO;
    *desde = p == a.p ? MIN(a.i, n) : 0;
    *hasta = p == b.p ? MIN(b.i, n) : n;
    return *desde < *hasta;
}

- (void)quitarSeleccion {
    if (!_hay) return;
    _hay = NO;
    [self seleccionCambio];
}

- (void)seleccionCambio {
    _version++;
    [self marcasYa];
    NSAccessibilityPostNotification(self, NSAccessibilitySelectedTextChangedNotification);
}

- (void)selectAll:(id)s {
    (void)s;
    if (!_visor.fichero) return;
    _hay = YES;
    _grano = 1;
    _a0 = _a1 = (lugar){0, 0};
    _foco = (lugar){_visor.fichero.paginas - 1, INT_MAX};
    [self seleccionCambio];
}

- (void)textoSeleccionado:(void (^)(NSString *))listo {
    if (!self.haySeleccion) { listo(nil); return; }
    lugar a, b;
    [self extremos:&a :&b];
    KVFichero *f = _visor.fichero;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableString *s = [NSMutableString new];
        for (int p = a.p; p <= b.p; p++) {
            @autoreleasepool {
                const kv_texto *t = kv_doc_texto(f.doc, p);
                int n = kv_texto_n(t), i = p == a.p ? MIN(a.i, n) : 0, j = p == b.p ? MIN(b.i, n) : n;
                NSString *x = i < j ? KVTexto(kv_texto_utf8(t, i, j)) : nil;
                if (x.length) {
                    if (s.length) [s appendString:[s hasSuffix:@"\n"] ? @"" : @"\n"];
                    [s appendString:x];
                }
                if (t) kv_texto_soltar(t);
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{ listo(s); });
    });
}

- (void)cuadrosSeleccionados:(void (^)(NSDictionary<NSNumber *, NSData *> *))listo {
    if (!self.haySeleccion) { listo(@{}); return; }
    lugar a, b;
    [self extremos:&a :&b];
    KVFichero *f = _visor.fichero;
    __weak KVLienzo *yo = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSMutableDictionary *d = [NSMutableDictionary new];
        for (int p = a.p; p <= b.p; p++) {
            @autoreleasepool {
                const kv_texto *t = kv_doc_texto(f.doc, p);
                int n = kv_texto_n(t), i = p == a.p ? MIN(a.i, n) : 0, j = p == b.p ? MIN(b.i, n) : n;
                int k = t && i < j ? kv_texto_cajas(t, i, j, NULL, 0) : 0;
                NSMutableData *v = [NSMutableData dataWithLength:(size_t)MAX(k, 0) * sizeof(kv_cuad)];
                if (k > 0 && kv_texto_cajas(t, i, j, v.mutableBytes, k) > 0) d[@(p)] = v;
                if (t) kv_texto_soltar(t);
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{ if (yo.visor.fichero == f) listo(d); });
    });
}

- (NSString *)textoSeleccionadoYa {
    NSMutableString *s = [NSMutableString new];
    for (NSNumber *k in [_datos.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        const kv_texto *t = _datos[k].texto;
        int a, b;
        if (t && [self seleccionEn:k.intValue de:kv_texto_n(t) desde:&a hasta:&b]) {
            if (s.length) [s appendString:@"\n"];
            [s appendString:KVTexto(kv_texto_utf8(t, a, b)) ?: @""];
        }
    }
    return s.length ? s : nil;
}

- (void)copy:(id)q {
    (void)q;
    if (!self.haySeleccion) { NSBeep(); return; }
    [self textoSeleccionado:^(NSString *s) {
        if (!s.length) { NSBeep(); return; }
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard writeObjects:@[s]];
    }];
}

/* El tramo (palabra, línea o nada) que hay en un punto de la página. */
static void grano(const kv_texto *t, int g, int i, int *a, int *b) {
    *a = *b = i;
    if (g == 2) kv_texto_palabra(t, i, a, b);
    else if (g == 3) kv_texto_linea(t, i, a, b);
}

- (void)empezar:(NSPoint)p veces:(int)veces {
    int pag;
    float x, y;
    if (![_visor punto:p enPagina:&pag x:&x y:&y] && !_visor.vista) return;
    int g = veces >= 3 ? 3 : veces;
    __weak KVLienzo *yo = self;
    [self datos:pag listos:^(KVDatos *d) {
        KVLienzo *s = yo;
        int i = !s || !d.texto ? -1 : g == 1 ? kv_texto_en_punto(d.texto, x, y, -1.0f) : kv_texto_car_en_punto(d.texto, x, y, 12.0f);
        if (i < 0) { [s quitarSeleccion]; return; }
        int a, b;
        grano(d.texto, g, i, &a, &b);
        s->_grano = g;
        s->_a0 = (lugar){pag, a};
        s->_a1 = s->_foco = (lugar){pag, b};
        s->_hay = YES;
        [s seleccionCambio];
        if (s->_arrastrando) [s seguir];
    }];
}

/* Lleva la selección hasta donde está el ratón. */
- (void)seguir {
    if (!_hay) return;
    int pag;
    float x, y;
    [_visor punto:[self convertPoint:_donde fromView:nil] enPagina:&pag x:&x y:&y];
    if (!_visor.vista) return;
    __weak KVLienzo *yo = self;
    [self datos:pag listos:^(KVDatos *d) {
        KVLienzo *s = yo;
        if (!s || !s->_hay) return;
        int i = d.texto ? kv_texto_en_punto(d.texto, x, y, -1.0f) : -1, a, b;
        if (i < 0) { /* página sin texto: entera o nada, según por dónde se venga */
            lugar f = {pag, pag > s->_a0.p ? INT_MAX : 0};
            s->_foco = f;
        } else {
            grano(d.texto, s->_grano, i, &a, &b);
            s->_foco = antes((lugar){pag, a}, s->_a0) ? (lugar){pag, a} : (lugar){pag, b};
        }
        [s seleccionCambio];
    }];
}

/* ---------- ratón ---------- */

- (const kv_enlace *)enlaceEn:(NSPoint)p pagina:(int *)pagina {
    float x, y;
    int pag;
    if (![_visor punto:p enPagina:&pag x:&x y:&y]) return NULL;
    KVDatos *d = _datos[@(pag)];
    if (pagina) *pagina = pag;
    for (int i = d.nEnlaces - 1; i >= 0; i--) {
        kv_rect c = d.enlaces[i].caja;
        if (x >= c.x0 && x <= c.x1 && y >= c.y0 && y <= c.y1) return &d.enlaces[i];
    }
    return NULL;
}

- (KVAdjunto *)adjuntoEn:(NSPoint)p {
    float x, y;
    int pag;
    if (![_visor punto:p enPagina:&pag x:&x y:&y]) return nil;
    for (KVAdjunto *a in _datos[@(pag)].adjuntos.reverseObjectEnumerator)
        if (x >= a.caja.x0 && x <= a.caja.x1 && y >= a.caja.y0 && y <= a.caja.y1) return a;
    return nil;
}

- (void)guardarAdjunto:(KVAdjunto *)a {
    __weak KVLienzo *yo = self;
    [a guardarDe:_visor.fichero junto:self.window listo:^(NSString *s) { [yo.visor.delegado visor:yo.visor decir:s]; }];
}

- (void)mouseDown:(NSEvent *)e {
    [self.window makeFirstResponder:self];
    [self cerrarGlobo];
    if ([_notas raton:e]) return;
    _donde = e.locationInWindow;
    _pulsado = YES;
    _arrastrando = NO;
    NSPoint p = [self convertPoint:_donde fromView:nil];
    if (e.modifierFlags & NSEventModifierFlagShift && _hay) {
        _arrastrando = YES;
        [self seguir];
    } else if ((![self enlaceEn:p pagina:NULL] && ![self adjuntoEn:p]) || e.clickCount > 1) {
        [self empezar:p veces:(int)e.clickCount];
    } else {
        [self quitarSeleccion];
    }
}

- (void)mouseDragged:(NSEvent *)e {
    if ([_notas raton:e]) return;
    if (!_pulsado) return;
    NSPoint q = e.locationInWindow;
    if (!_arrastrando) {
        if (hypot(q.x - _donde.x, q.y - _donde.y) < 3.0) return;
        if (!_hay) [self empezar:[self convertPoint:_donde fromView:nil] veces:1]; /* se salió de un enlace arrastrando */
        _arrastrando = YES;
        _rodar = [NSTimer timerWithTimeInterval:1 / 60.0 target:self selector:@selector(rodar:) userInfo:nil repeats:YES];
        [NSRunLoop.mainRunLoop addTimer:_rodar forMode:NSRunLoopCommonModes];
    }
    _donde = q;
    [self seguir];
}

/* Arrastrar más allá del borde desplaza el documento, más deprisa cuanto más lejos. */
- (void)rodar:(NSTimer *)t {
    (void)t;
    NSRect r = [self convertRect:self.visibleRect toView:nil];
    r.size.height -= _visor.contentInsets.top;
    double dy = _donde.y > NSMaxY(r) ? _donde.y - NSMaxY(r) : _donde.y < NSMinY(r) ? _donde.y - NSMinY(r) : 0;
    double dx = _donde.x > NSMaxX(r) ? _donde.x - NSMaxX(r) : _donde.x < NSMinX(r) ? _donde.x - NSMinX(r) : 0;
    if (dx == 0 && dy == 0) return;
    NSClipView *c = _visor.contentView;
    NSRect b = c.bounds;
    b.origin.y -= fmin(fmax(dy, -80), 80) * 0.3;
    b.origin.x += fmin(fmax(dx, -80), 80) * 0.3;
    [c scrollToPoint:[c constrainBoundsRect:b].origin];
    [_visor reflectScrolledClipView:c];
    [self seguir];
}

- (void)mouseUp:(NSEvent *)e {
    if ([_notas raton:e]) return;
    BOOL clic = _pulsado && !_arrastrando;
    _pulsado = _arrastrando = NO;
    [_rodar invalidate];
    _rodar = nil;
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (!clic || e.clickCount != 1 || e.modifierFlags & NSEventModifierFlagShift) return;
    const kv_enlace *l = [self enlaceEn:p pagina:NULL];
    KVAdjunto *a = l ? nil : [self adjuntoEn:p];
    if (l) [self seguirEnlace:l];
    else if (a) [self guardarAdjunto:a];
    else [_notas pulsar:p];
}

- (void)seguirEnlace:(const kv_enlace *)l {
    if (!l->uri) {
        if (l->destino.pagina >= 0) [_visor irA:&l->destino];
        return;
    }
    NSURL *u = [NSURL URLWithString:@(l->uri) ?: @""];
    NSString *esq = u.scheme.lowercaseString;
    /* nada de file: ni de esquemas de otras aplicaciones: el PDF puede venir de cualquiera */
    if ([@[@"http", @"https", @"ftp", @"mailto", @"tel"] containsObject:esq ?: @""]) [self preguntar:u];
    else [_visor.delegado visor:_visor aviso:L(@"Este enlace no se puede abrir")];
}

/* La dirección entera: lo que dice el texto del enlace puede no ser verdad. */
- (void)preguntar:(NSURL *)u {
    NSAlert *a = [NSAlert new];
    a.messageText = L(@"¿Abrir el enlace?");
    a.informativeText = u.absoluteString;
    [a addButtonWithTitle:L(@"Abrir")];
    [a addButtonWithTitle:L(@"Cancelar")];
    [a addButtonWithTitle:L(@"Copiar el enlace")];
    [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r == NSAlertFirstButtonReturn) {
            if (![NSWorkspace.sharedWorkspace openURL:u]) [self.visor.delegado visor:self.visor aviso:L(@"Ninguna aplicación puede abrirlo")];
        } else if (r == NSAlertThirdButtonReturn) {
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard writeObjects:@[u.absoluteString]];
        }
    }];
}

- (void)mouseMoved:(NSEvent *)e { [self apuntar:e.locationInWindow]; }
- (void)mouseEntered:(NSEvent *)e { [self apuntar:e.locationInWindow]; }
- (void)mouseExited:(NSEvent *)e {
    (void)e;
    [self avisar:nil];
    [self cerrarGlobo];
    [NSCursor.arrowCursor set];
}
- (void)cursorUpdate:(NSEvent *)e { [self apuntar:e.locationInWindow]; }

- (void)avisar:(NSString *)s {
    if (s == _aviso || [s isEqualToString:_aviso]) return;
    _aviso = s;
    [_visor.delegado visor:_visor aviso:s];
}

- (void)apuntar:(NSPoint)enVentana {
    NSPoint p = [self convertPoint:enVentana fromView:nil];
    if (!_visor.vista || !NSPointInRect(p, self.visibleRect)) return;
    if ([_notas cursorEn:p]) return;
    BOOL escribir;
    NSString *para;
    if ([_formulario campoEn:p escribir:&escribir rotulo:&para]) { /* encima no hay enlaces ni notas que valgan */
        [escribir ? NSCursor.IBeamCursor : NSCursor.arrowCursor set];
        [self avisar:para];
        [self cerrarGlobo];
        return;
    }
    const kv_enlace *l = [self enlaceEn:p pagina:NULL];
    if (l) {
        [NSCursor.pointingHandCursor set];
        NSString *s = l->uri ? @(l->uri) : nil;
        if (!s && l->destino.pagina >= 0) {
            NSString *et = [_visor.fichero etiqueta:l->destino.pagina];
            s = [NSString stringWithFormat:L(@"Ir a la página %@"), et ?: @(l->destino.pagina + 1)];
        }
        [self avisar:s];
        [self cerrarGlobo];
        return;
    }
    KVAdjunto *a = [self adjuntoEn:p];
    if (a) {
        [NSCursor.pointingHandCursor set];
        [self avisar:[NSString stringWithFormat:L(@"Adjunto: %@"), a.nombre]];
        [self cerrarGlobo];
        return;
    }
    [self avisar:nil];
    int pag;
    float x, y;
    BOOL dentro = [_visor punto:p enPagina:&pag x:&x y:&y];
    KVDatos *d = dentro ? _datos[@(pag)] : nil;
    KVNota *nota = dentro && !_notas.abierta ? [_notas notaEn:p] : nil;
    if (nota) [self globo:nota pagina:pag];
    else [self cerrarGlobo];
    if (d.texto && kv_texto_en_punto(d.texto, x, y, 3.0f) >= 0) [NSCursor.IBeamCursor set];
    else [NSCursor.arrowCursor set];
}

- (void)globo:(KVNota *)n pagina:(int)pag {
    if (n == _notaGlobo) return;
    [self cerrarGlobo];
    const KVHoja *h = NULL;
    for (int i = 0; i < _visor.nHojas; i++) if (_visor.hojas[i].pagina == pag) h = &_visor.hojas[i];
    if (!h || (!n->texto.length && !n->autor.length)) return;
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    if (n->autor.length)
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:[n->autor stringByAppendingString:@"\n"]
            attributes:@{NSFontAttributeName: [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold], NSForegroundColorAttributeName: NSColor.secondaryLabelColor}]];
    [s appendAttributedString:[[NSAttributedString alloc] initWithString:n->texto ?: @""
        attributes:@{NSFontAttributeName: [NSFont systemFontOfSize:12.5], NSForegroundColorAttributeName: NSColor.labelColor}]];
    NSTextField *t = [NSTextField wrappingLabelWithString:@""];
    t.attributedStringValue = s;
    t.maximumNumberOfLines = 18;
    t.preferredMaxLayoutWidth = 280;
    NSSize m = [t sizeThatFits:NSMakeSize(280, 1e4)];
    NSViewController *c = [NSViewController new];
    c.view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, m.width + 28, m.height + 22)];
    t.frame = NSMakeRect(14, 11, m.width, m.height);
    [c.view addSubview:t];
    _globo = [NSPopover new];
    _globo.contentViewController = c;
    _globo.behavior = NSPopoverBehaviorApplicationDefined;
    _globo.animates = !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    CGPoint a = [_visor puntoX:n->caja.x0 y:n->caja.y0 enHoja:h], b = [_visor puntoX:n->caja.x1 y:n->caja.y1 enHoja:h];
    NSRect r = NSMakeRect(fmin(a.x, b.x), fmin(a.y, b.y), fmax(fabs(a.x - b.x), 1), fmax(fabs(a.y - b.y), 1));
    [_globo showRelativeToRect:r ofView:self preferredEdge:NSMaxYEdge];
    _notaGlobo = n;
}

- (void)cerrarGlobo {
    [_globo close];
    _globo = nil;
    _notaGlobo = nil;
}

- (void)magnifyWithEvent:(NSEvent *)e { [self cerrarGlobo]; [_visor gestoZoom:e]; }

/* Doble toque: encuadra el párrafo o la columna que hay debajo, o vuelve al ajuste de antes. */
- (void)smartMagnifyWithEvent:(NSEvent *)e { [self dobleToque:[self convertPoint:e.locationInWindow fromView:nil]]; }

- (void)dobleToque:(NSPoint)p {
    int pag;
    float x, y, w, h;
    if (!_visor.vista) return;
    if (kv_vista_ajuste_actual(_visor.vista) == KV_LIBRE) { [_visor ajustar:_ajusteAntes ?: KV_AJUSTE_AUTO]; return; }
    if (![_visor punto:p enPagina:&pag x:&x y:&y]) return;
    _ajusteAntes = kv_vista_ajuste_actual(_visor.vista);
    kv_doc_tam(_visor.fichero.doc, pag, &w, &h);
    kv_rect c = {x - w / 4, y, x + w / 4, y}; /* sin texto: al doble */
    kv_rect col;
    const kv_texto *t = _datos[@(pag)].texto;
    /* un bloque tan ancho como la página no acercaría nada */
    if (t && kv_texto_bloque(t, x, y, &col) && col.x1 - col.x0 > w * 0.12f && col.x1 - col.x0 < w * 0.9f) c = col;
    [_visor encuadrar:c pagina:pag desde:p];
}

/* ---------- menú contextual y servicios ---------- */

- (NSMenu *)menuForEvent:(NSEvent *)e {
    if (_notas.activo) return nil;
    NSMenu *m = [NSMenu new];
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const kv_enlace *l = [self enlaceEn:p pagina:NULL];
    if (l && l->uri) {
        NSMenuItem *i = [m addItemWithTitle:L(@"Copiar el enlace") action:@selector(copiarEnlace:) keyEquivalent:@""];
        i.representedObject = @(l->uri);
        [m addItem:NSMenuItem.separatorItem];
    }
    if (!self.haySeleccion && !l) [self empezar:p veces:2];
    if (self.haySeleccion) {
        NSString *s = [self.textoSeleccionadoYa stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (s.length && s.length <= 80 && [s rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location == NSNotFound) {
            NSString *corto = s.length > 30 ? [[s substringToIndex:30] stringByAppendingString:@"…"] : s;
            [m addItemWithTitle:[NSString stringWithFormat:L(@"Buscar «%@» en el documento"), corto] action:@selector(buscarEsto:) keyEquivalent:@""].representedObject = s;
            [m addItem:NSMenuItem.separatorItem];
        }
        [m addItemWithTitle:L(@"Copiar") action:@selector(copy:) keyEquivalent:@""];
        [m addItemWithTitle:L(@"Compartir…") action:@selector(compartirEsto:) keyEquivalent:@""].representedObject = @[@(p.x), @(p.y)];
        [_notas alMenu:m];
    }
    [m addItemWithTitle:L(@"Seleccionar todo") action:@selector(selectAll:) keyEquivalent:@""];
    [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:L(@"Atrás") action:@selector(irAtras:) keyEquivalent:@""];
    [m addItemWithTitle:L(@"Adelante") action:@selector(irAdelante:) keyEquivalent:@""];
    return m;
}

- (void)copiarEnlace:(NSMenuItem *)i {
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard writeObjects:@[i.representedObject]];
}
- (void)compartirEsto:(NSMenuItem *)i {
    NSArray<NSNumber *> *p = i.representedObject;
    [self textoSeleccionado:^(NSString *s) {
        if (s.length) [[[NSSharingServicePicker alloc] initWithItems:@[s]] showRelativeToRect:NSMakeRect(p[0].doubleValue, p[1].doubleValue, 1, 1) ofView:self preferredEdge:NSMaxYEdge];
    }];
}
- (void)buscarEsto:(NSMenuItem *)i { [_visor.delegado visor:_visor buscar:i.representedObject]; }

- (BOOL)validateMenuItem:(NSMenuItem *)i {
    NSUndoManager *u = self.undoManager;
    if (i.action == @selector(undo:)) { i.title = u.undoMenuItemTitle; return u.canUndo; }
    if (i.action == @selector(redo:)) { i.title = u.redoMenuItemTitle; return u.canRedo; }
    if (i.action == @selector(copy:)) return self.haySeleccion;
    if (i.action == @selector(selectAll:)) return _visor.fichero != nil;
    return YES;
}

- (id)validRequestorForSendType:(NSPasteboardType)env returnType:(NSPasteboardType)dev {
    if ([env isEqual:NSPasteboardTypeString] && !dev && self.haySeleccion) return self;
    return [super validRequestorForSendType:env returnType:dev];
}

- (BOOL)writeSelectionToPasteboard:(NSPasteboard *)pb types:(NSArray *)tipos {
    (void)tipos;
    NSString *s = self.textoSeleccionadoYa;
    if (!s) return NO;
    [pb clearContents];
    return [pb writeObjects:@[s]];
}

/* Toque con tres dedos o ⌃⌘D: definición de la palabra. */
- (void)quickLookWithEvent:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    int pag, a, b;
    float x, y;
    if (![_visor punto:p enPagina:&pag x:&x y:&y]) return;
    const kv_texto *t = _datos[@(pag)].texto;
    int i = t ? kv_texto_car_en_punto(t, x, y, 4.0f) : -1;
    if (i < 0) return;
    kv_texto_palabra(t, i, &a, &b);
    NSString *s = KVTexto(kv_texto_utf8(t, a, b));
    if (s.length) [self showDefinitionForAttributedString:[[NSAttributedString alloc] initWithString:s] atPoint:p];
}

/* ---------- teclado ---------- */

- (void)keyDown:(NSEvent *)e {
    if ([_notas tecla:e] || [_visor.delegado visor:_visor tecla:e]) return;
    NSEventModifierFlags m = e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption);
    NSString *s = e.charactersIgnoringModifiers;
    if (m != 0 || s.length != 1 || !_visor.vista) { [super keyDown:e]; return; }
    BOOL may = (e.modifierFlags & NSEventModifierFlagShift) != 0;
    double linea = 60.0;
    BOOL cabe = !_visor.hasHorizontalScroller;
    switch ([s characterAtIndex:0]) {
    case ' ': [_visor desplazarPantalla:may ? -1 : 1]; break;
    case NSPageDownFunctionKey: [_visor desplazarPantalla:1]; break;
    case NSPageUpFunctionKey: [_visor desplazarPantalla:-1]; break;
    case 'j': case NSDownArrowFunctionKey: [_visor desplazar:linea horizontal:0]; break;
    case 'k': case NSUpArrowFunctionKey: [_visor desplazar:-linea horizontal:0]; break;
    case NSRightArrowFunctionKey: if (cabe) [_visor pasarPagina:1]; else [_visor desplazar:0 horizontal:linea]; break;
    case NSLeftArrowFunctionKey: if (cabe) [_visor pasarPagina:-1]; else [_visor desplazar:0 horizontal:-linea]; break;
    case 'l': [_visor desplazar:0 horizontal:linea]; break;
    case 'h': [_visor desplazar:0 horizontal:-linea]; break;
    case 'n': [_visor pasarPagina:1]; break;
    case 'p': [_visor pasarPagina:-1]; break;
    case NSHomeFunctionKey: [_visor irAlPrincipio:YES]; break;
    case 'g': /* dos veces, como en vi */
        if (e.timestamp - _g < 0.6) [_visor irAlPrincipio:YES];
        _g = e.timestamp;
        break;
    case 'c': [self tryToPerform:_visor.modo == KV_CONTINUO ? @selector(modoPagina:) : @selector(modoContinuo:) with:self]; break;
    case 'd': [self tryToPerform:@selector(dosPaginas:) with:self]; break;
    case 'i': [self tryToPerform:@selector(otroTema:) with:self]; break;
    case NSF3FunctionKey: [self tryToPerform:may ? @selector(buscarAnterior:) : @selector(buscarSiguiente:) with:self]; break;
    case NSF4FunctionKey: [self tryToPerform:@selector(toggleSidebar:) with:nil]; break;
    case NSEndFunctionKey: case 'G': [_visor irAlPrincipio:NO]; break;
    case 'r': [_visor girar:90]; break;
    case 'R': [_visor girar:-90]; break;
    case '+': case '=': [_visor zoomPaso:1]; break;
    case '-': [_visor zoomPaso:-1]; break;
    case 'a': [_visor ajustar:KV_AJUSTE_PAGINA]; break; /* como en zathura */
    case 's': [_visor ajustar:KV_AJUSTE_ANCHO]; break;
    case NSTabCharacter: [_formulario tabular:1]; break;
    case NSBackTabCharacter: [_formulario tabular:-1]; break;
    case '/': [self tryToPerform:@selector(buscar:) with:self]; break;
    case 27: [self quitarSeleccion]; break;
    default: [super keyDown:e];
    }
}

@end
