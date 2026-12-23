/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVVentana.h"
#import "KVBienvenida.h"
#import "KVBuscador.h"
#import "KVDocumento.h"
#import "KVIndicador.h"
#import "KVLateral.h"
#import "KVMenus.h"
#import "KVLienzo.h"
#import "KVPropiedades.h"

NSView *KVCristal(NSView *dentro, CGFloat radio) {
    dentro.translatesAutoresizingMaskIntoConstraints = NO;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSGlassEffectView *g = [NSGlassEffectView new];
        g.cornerRadius = radio;
        g.contentView = dentro;
        g.translatesAutoresizingMaskIntoConstraints = NO;
        return g;
    }
#endif
    NSVisualEffectView *v = [NSVisualEffectView new];
    v.material = NSVisualEffectMaterialPopover;
    v.blendingMode = NSVisualEffectBlendingModeWithinWindow;
    v.state = NSVisualEffectStateActive;
    v.wantsLayer = YES;
    v.layer.cornerRadius = radio;
    v.layer.borderWidth = 0.5;
    v.layer.borderColor = [NSColor.labelColor colorWithAlphaComponent:.14].CGColor;
    v.layer.masksToBounds = YES;
    v.translatesAutoresizingMaskIntoConstraints = NO;
    [v addSubview:dentro];
    [NSLayoutConstraint activateConstraints:@[
        [dentro.leadingAnchor constraintEqualToAnchor:v.leadingAnchor], [dentro.trailingAnchor constraintEqualToAnchor:v.trailingAnchor],
        [dentro.topAnchor constraintEqualToAnchor:v.topAnchor], [dentro.bottomAnchor constraintEqualToAnchor:v.bottomAnchor]]];
    return v;
}

static const double MIN_LATERAL = 170, MAX_LATERAL = 460;
static KVVentana *adelantada;
static NSToolbarItemIdentifier const BarraZoom = @"zoom", BarraAspecto = @"aspecto", BarraBuscar = @"buscar", BarraCompartir = @"compartir";

static kv_tema temaElegido(void) {
    NSInteger t = [NSUserDefaults.standardUserDefaults integerForKey:@"tema"];
    return t > KV_INVERTIR ? kv_tema_fondo_propio((uint32_t)t) : (kv_tema)MAX(t, KV_CLARO);
}

@interface KVVentana () <NSSharingServicePickerToolbarItemDelegate, NSMenuDelegate>
@end

@implementation KVVentana {
    __weak KVDocumento *_doc;
    NSSplitViewController *_partes;
    NSSplitViewItem *_parteLateral;
    NSView *_contenido;
    KVIndicador *_indicador;
    NSView *_aviso;
    NSTextField *_avisoTexto;
    NSUInteger _turnoAviso, _turnoTapada, _turnoSubtitulo, _turnoAncho;
    NSUndoManager *_otros;
    BOOL _numerosPedidos;
    int _dichaPagina;            /* lo último que enseñó el indicador: al recargar no hay nada nuevo que decir */
    float _dichoZoom;
    BOOL _listo;                 /* el indicador no sale al abrir, solo al moverse */
    id _vigilaTeclas;
    BOOL _vestida, _porEnsenar;

    BOOL _presentando, _entrePantallas;
    NSDictionary *_antes;        /* estado del visor antes de presentar */
    BOOL _antesLateral;
    NSTimer *_escondeCursor;
    id<NSObject> _despierta;     /* en la presentación no se apaga la pantalla */
}

+ (void)adelantar { if (!adelantada) adelantada = [self new]; }
+ (instancetype)nueva {
    KVVentana *v = adelantada ?: [self new];
    adelantada = nil;
    return v;
}

/* Solo lo que hace falta para ver la página: lo demás, en `vestir`. */
- (instancetype)init {
    NSScreen *s = NSScreen.mainScreen;
    NSRect v = s ? s.visibleFrame : NSMakeRect(0, 0, 1200, 800);
    double alto = fmin(v.size.height - 20, 1100), ancho = fmin(fmax(alto * 0.86, 640), v.size.width - 40);
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(NSMidX(v) - ancho / 2, NSMaxY(v) - alto - 6, ancho, alto - 28)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView
        backing:NSBackingStoreBuffered defer:YES];
    if (!(self = [super initWithWindow:w])) return nil;
    KVMarca("NSWindow");
    w.delegate = self;
    w.minSize = NSMakeSize(420, 320);
    w.toolbarStyle = NSWindowToolbarStyleUnified;
    w.tabbingMode = NSWindowTabbingModePreferred;
    w.tabbingIdentifier = @"documento";
    w.animationBehavior = NSWindowAnimationBehaviorNone;
    w.titleVisibility = NSWindowTitleHidden; /* sin los botones estaría en otro sitio */
    NSToolbar *vacia = [[NSToolbar alloc] initWithIdentifier:@"vacia"]; /* deja la barra ya con su altura… */
    vacia.displayMode = NSToolbarDisplayModeIconOnly; /* …que con texto bajo los iconos sería otra */
    w.toolbar = vacia;
    w.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
    self.shouldCascadeWindows = YES;

    _visor = [[KVVisor alloc] initWithFrame:NSMakeRect(0, 0, ancho, alto - 28)];
    _visor.delegado = self;
    _visor.tema = temaElegido();
    _visor.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _contenido = [[NSView alloc] initWithFrame:_visor.frame];
    [_contenido addSubview:_visor];
    w.contentView = _contenido;
    if (!KVEnPrueba()) {
        [w setFrameUsingName:@"documento"];
        w.frameAutosaveName = @"documento";
    }
    w.initialFirstResponder = _visor.lienzo;
    KVMarca("ventana hecha");
    return self;
}

- (void)vestir {
    if (_vestida) return;
    _vestida = YES;
    NSWindow *w = self.window;
    NSResponder *foco = w.firstResponder;
    NSViewController *centro = [NSViewController new];
    centro.view = _contenido;

    _lateral = [[KVLateral alloc] initConVisor:_visor];
    _partes = [NSSplitViewController new];
    _parteLateral = [NSSplitViewItem sidebarWithViewController:_lateral];
    _parteLateral.maximumThickness = MAX_LATERAL;
    _parteLateral.canCollapse = YES;
    _parteLateral.collapsed = YES;
    NSSplitViewItem *p = [NSSplitViewItem splitViewItemWithViewController:centro];
    p.minimumThickness = 320;
    [_partes addSplitViewItem:_parteLateral];
    [_partes addSplitViewItem:p];
    NSRect marco = w.frame;
    w.contentViewController = _partes;
    [w setFrame:marco display:NO];
    if (foco == _visor.lienzo) [w makeFirstResponder:foco];

    KVMarca("lateral y partes");
    NSToolbar *b = [[NSToolbar alloc] initWithIdentifier:@"documento"];
    b.delegate = self;
    b.displayMode = NSToolbarDisplayModeIconOnly;
    b.allowsUserCustomization = YES;
    b.autosavesConfiguration = !KVEnPrueba();
    w.toolbar = b;
    w.titleVisibility = NSWindowTitleVisible;
    w.initialFirstResponder = _visor.lienzo;
    [_parteLateral addObserver:self forKeyPath:@"collapsed" options:0 context:NULL];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(divisorMovido:) name:NSSplitViewDidResizeSubviewsNotification object:_partes.splitView];
    __weak KVVentana *yo = self;
    _lateral.alElegir = ^{ [yo anchoLateral]; };
    _lateral.alQuitar = ^(int pagina) { [yo marcador:pagina]; };
    _lateral.marcadores = _doc.marcadores;
    [self anchoLateral];
    if (!KVSinGuardar() && [NSUserDefaults.standardUserDefaults boolForKey:@"lateral"]) _parteLateral.collapsed = NO;
    KVMarca("vestida");
}

/* La página ya se está dibujando en otros hilos: la ventana sale con ella nítida, sin pasar por una hoja en blanco. */
- (void)ensenar {
    BOOL otras = NO;
    for (NSWindow *x in NSApp.windows) otras |= x != self.window && x.visible && [x.windowController isKindOfClass:KVVentana.class];
    /* en una pestaña junto a otras, o con el panel abierto, completarla después se notaría */
    if (otras || !_doc.fichero || (!KVSinGuardar() && [NSUserDefaults.standardUserDefaults boolForKey:@"lateral"])) [self vestir];
    [self.window layoutIfNeeded];
    KVMarca("maquetada");
    _porEnsenar = YES;
    if (!_doc.fichero || _visor.completo) { [self sacar]; return; }
    __weak KVVentana *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo sacar]; });
}

- (void)sacar {
    if (!_porEnsenar || !_doc) return;
    _porEnsenar = NO;
    KVQuitarBienvenida();
    if (KVEnPrueba()) [self.window orderBack:nil];
    else [self showWindow:nil];
    KVMarca("ventana en pantalla");
    [CATransaction flush];
    KVMarca("primer fotograma");
    dispatch_async(dispatch_get_main_queue(), ^{
        [self despuesDelPrimero];
        KVPrimerFotogramaListo();
    });
}

/* Los títulos del índice piden más sitio que las miniaturas: cada uno recuerda su ancho. */
static NSString *claveAncho(KVPestana p) { return p == KVIndice ? @"anchoIndice" : p == KVMarcadores ? @"anchoMarcadores" : @"anchoMiniaturas"; }

- (void)anchoLateral {
    KVPestana p = _lateral.pestana;
    double w = KVSinGuardar() ? 0 : [NSUserDefaults.standardUserDefaults doubleForKey:claveAncho(p)];
    w = w > 0 ? fmin(fmax(w, MIN_LATERAL), MAX_LATERAL) : p == KVMiniaturas ? 190 : 280;
    /* desplegado, el divisor; plegado, se abre con el ancho que tenga la vista */
    _parteLateral.minimumThickness = _parteLateral.maximumThickness = w;
    if (!_parteLateral.collapsed) [_partes.splitView setPosition:w ofDividerAtIndex:0];
    else for (NSView *x = _lateral.view; x && x != _partes.splitView; x = x.superview) [x setFrameSize:NSMakeSize(w, x.frame.size.height)];
    NSUInteger t = ++_turnoAncho;
    __weak KVVentana *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [yo soltarAncho:t]; });
}

- (void)soltarAncho:(NSUInteger)t {
    if (t != _turnoAncho || _parteLateral.collapsed) return; /* plegado, se queda preparado para cuando se abra */
    _parteLateral.minimumThickness = MIN_LATERAL;
    _parteLateral.maximumThickness = MAX_LATERAL;
}

- (void)divisorMovido:(NSNotification *)n {
    double w = _lateral.view.frame.size.width;
    if (!n.userInfo[@"NSSplitViewDividerIndex"] || _parteLateral.collapsed || w < MIN_LATERAL || KVSinGuardar()) return;
    if (_parteLateral.minimumThickness < _parteLateral.maximumThickness) [NSUserDefaults.standardUserDefaults setDouble:w forKey:claveAncho(_lateral.pestana)];
}

- (void)dealloc { if (_vestida) [_parteLateral removeObserver:self forKeyPath:@"collapsed"]; }

- (BOOL)lateralAbierto { return _vestida && !_parteLateral.collapsed; }

- (void)prepararPara:(KVDocumento *)d {
    _doc = d;
    d.undoManager.groupsByEvent = NO; /* cada cambio cuenta en el acto: cerrar justo después también pregunta */
    [self.window makeFirstResponder:_visor.lienzo];
    if (!d.fichero) {
        dispatch_async(dispatch_get_main_queue(), ^{ [self pedirClave]; });
        return;
    }
    /* al restaurar, el sistema saca la ventana por su cuenta, sin `ensenar` */
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 300 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ if (!self->_vestida) [self despuesDelPrimero]; });
}

/* Lo que no hace falta para el primer fotograma. */
- (void)despuesDelPrimero {
    [self vestir];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        self->_listo = YES;
        [self numeros:NO]; /* deja hecho el indicador: su cristal cuesta unos milisegundos la primera vez */
    });
}

- (void)documentoListo:(BOOL)recarga {
    [_lateral documentoCambiado];
    if (recarga) [_buscador repetir];
    else [self despuesDelPrimero];
}

- (NSDictionary *)estado { return _presentando ? _antes : _visor.estado; }

/* ---------- contraseña ---------- */

- (void)pedirClave { [self pedirClaveOtraVez:NO]; }

- (void)pedirClaveOtraVez:(BOOL)mal {
    if (self.window.attachedSheet) return;
    NSAlert *a = [NSAlert new];
    a.icon = [NSImage imageWithSystemSymbolName:@"lock.doc" accessibilityDescription:nil];
    a.messageText = [NSString stringWithFormat:L(@"«%@» está protegido con contraseña"), _doc.displayName];
    a.informativeText = mal ? L(@"No se ha podido abrir con esa contraseña. Prueba otra vez.") : L(@"Escribe la contraseña para abrirlo. No se guardará.");
    NSSecureTextField *t = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(0, 0, 230, 24)];
    t.placeholderString = L(@"Contraseña");
    t.accessibilityLabel = L(@"Contraseña");
    t.contentType = nil; /* que no se ofrezca a guardarla */
    a.accessoryView = t;
    [a addButtonWithTitle:L(@"Abrir")];
    [a addButtonWithTitle:L(@"Cancelar")];
    a.window.initialFirstResponder = t;
    __weak KVVentana *yo = self;
    [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        KVVentana *v = yo;
        KVDocumento *d = v ? v->_doc : nil;
        if (r != NSAlertFirstButtonReturn) {
            t.stringValue = @"";
            if (!d.fichero) [d close]; /* al recargar se sigue viendo lo que había */
            return;
        }
        NSString *clave = t.stringValue;
        t.stringValue = @"";
        [d desbloquear:clave listo:^(BOOL si) { if (!si) [yo pedirClaveOtraVez:YES]; }];
    }];
}

/* ---------- lo que flota ---------- */

- (KVBuscador *)buscadorNuevo {
    if (_buscador) return _buscador;
    _buscador = [[KVBuscador alloc] initConVisor:_visor];
    NSView *b = _buscador.vista;
    [_contenido addSubview:b];
    NSLayoutConstraint *ancho = [b.leadingAnchor constraintGreaterThanOrEqualToAnchor:_contenido.leadingAnchor constant:12];
    [NSLayoutConstraint activateConstraints:@[
        _buscador.arriba = [b.topAnchor constraintEqualToAnchor:_contenido.safeAreaLayoutGuide.topAnchor constant:10],
        [b.trailingAnchor constraintEqualToAnchor:_contenido.trailingAnchor constant:-16], ancho]];
    return _buscador;
}

- (KVIndicador *)indicador {
    if (_indicador) return _indicador;
    _indicador = [KVIndicador new];
    [_contenido addSubview:_indicador];
    [NSLayoutConstraint activateConstraints:@[
        [_indicador.centerXAnchor constraintEqualToAnchor:_contenido.centerXAnchor],
        [_indicador.bottomAnchor constraintEqualToAnchor:_contenido.bottomAnchor constant:-18]]];
    __weak KVVentana *yo = self;
    _indicador.alElegir = ^(NSString *s) { [yo elegida:s]; };
    return _indicador;
}

- (void)elegida:(NSString *)s {
    [self.window makeFirstResponder:_visor.lienzo];
    s = [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    if (!s.length || !_visor.fichero) return;
    /* primero, como etiqueta («iv», «A-3»); si no hay ninguna igual, como número */
    KVFichero *f = _visor.fichero;
    __weak KVVentana *yo = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        int p = -1;
        for (int i = 0; i < f.paginas && p < 0; i++) {
            NSString *e = KVTexto(kv_doc_etiqueta(f.doc, i));
            if (!e && i == 0) break; /* sin etiquetas */
            if (e && [e caseInsensitiveCompare:s] == NSOrderedSame) p = i;
        }
        if (p < 0 && s.intValue >= 1 && s.intValue <= f.paginas) p = s.intValue - 1;
        dispatch_async(dispatch_get_main_queue(), ^{
            KVVentana *v = yo;
            if (!v || v.visor.fichero != f) return;
            if (p < 0) { NSBeep(); [v visor:v.visor aviso:[NSString stringWithFormat:L(@"No hay página «%@»"), s]]; }
            else [v.visor irAPagina:p];
        });
    });
}

- (void)visor:(KVVisor *)v aviso:(NSString *)s {
    (void)v;
    NSUInteger t = ++_turnoAviso;
    if (!s) {
        if (_aviso && _aviso.alphaValue > 0)
            [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = 0.15; self->_aviso.animator.alphaValue = 0; }];
        return;
    }
    if (!_aviso) {
        _avisoTexto = [NSTextField labelWithString:@""];
        _avisoTexto.font = [NSFont systemFontOfSize:11.5];
        _avisoTexto.lineBreakMode = NSLineBreakByTruncatingMiddle;
        _avisoTexto.translatesAutoresizingMaskIntoConstraints = NO;
        [_avisoTexto setContentCompressionResistancePriority:490 forOrientation:NSLayoutConstraintOrientationHorizontal];
        NSView *c = [NSView new];
        [c addSubview:_avisoTexto];
        _aviso = KVCristal(c, 11);
        _aviso.alphaValue = 0;
        [_contenido addSubview:_aviso];
        [NSLayoutConstraint activateConstraints:@[
            [_avisoTexto.leadingAnchor constraintEqualToAnchor:c.leadingAnchor constant:10], [_avisoTexto.trailingAnchor constraintEqualToAnchor:c.trailingAnchor constant:-10],
            [_avisoTexto.topAnchor constraintEqualToAnchor:c.topAnchor constant:4], [_avisoTexto.bottomAnchor constraintEqualToAnchor:c.bottomAnchor constant:-4],
            [_aviso.leadingAnchor constraintEqualToAnchor:_contenido.leadingAnchor constant:14],
            [_aviso.trailingAnchor constraintLessThanOrEqualToAnchor:_contenido.trailingAnchor constant:-14],
            [_aviso.bottomAnchor constraintEqualToAnchor:_contenido.bottomAnchor constant:-18]]];
    }
    _avisoTexto.stringValue = s;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = 0.12; self->_aviso.animator.alphaValue = 1; }];
    __weak KVVentana *yo = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        KVVentana *y = yo;
        if (y && y->_turnoAviso == t) [y visor:y.visor aviso:nil];
    });
}

/* ---------- del visor ---------- */

/* Cambiar un texto obliga a AppKit a recolocar media ventana (de 2 a 8 ms): nunca dentro de un fotograma del
 * desplazamiento, ni más de unas pocas veces por segundo. El subtítulo, en el acto si es un salto (ir a una página,
 * buscar, volver, cambiar de modo, recargar); desplazándose, cuando ya se ha parado. */
- (void)visorCambio:(KVVisor *)v {
    if (!self.window.subtitle.length) { [self subtitulo]; [self numeros:NO]; return; }
    __weak KVVentana *yo = self;
    NSUInteger t = ++_turnoSubtitulo;
    if (!v.enMovimiento) [self subtitulo];
    else dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        KVVentana *y = yo;
        if (y && y->_turnoSubtitulo == t) [y subtitulo];
    });
    if (_numerosPedidos) return;
    _numerosPedidos = YES;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 70 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        KVVentana *y = yo;
        if (!y) return;
        y->_numerosPedidos = NO;
        [y numeros:YES];
    });
}

- (void)subtitulo {
    int n = _visor.fichero.paginas;
    if (n <= 0) return;
    NSString *s = [NSString stringWithFormat:L(@"Página %d de %d"), _visor.pagina + 1, n];
    if (![self.window.subtitle isEqualToString:s]) self.window.subtitle = s;
}

- (void)numeros:(BOOL)si {
    KVVisor *v = _visor;
    int n = v.fichero.paginas, p = v.pagina;
    if (_listo && v.vista) {
        NSString *et = [v.fichero etiqueta:p], *num = @(p + 1).stringValue;
        if (et && ![et isEqualToString:num]) num = [NSString stringWithFormat:@"%@ (%@)", et, num];
        float z = kv_vista_zoom_actual(v.vista);
        [self.indicador pagina:num de:n zoom:z enseñar:si && (p != _dichaPagina || z != _dichoZoom)];
        /* sin ver la página, pasar a otra no se nota */
        if (p != _dichaPagina && si && NSWorkspace.sharedWorkspace.voiceOverEnabled)
            NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification,
                @{NSAccessibilityAnnouncementKey: [NSString stringWithFormat:L(@"Página %d de %d"), p + 1, n], NSAccessibilityPriorityKey: @(NSAccessibilityPriorityMedium)});
        _dichaPagina = p;
        _dichoZoom = z;
    }
    [_lateral paginaCambiada];
}

- (void)visorHayDibujo:(KVVisor *)v {
    [_lateral hayDibujo];
    if (_porEnsenar && v.completo) [self sacar];
}
- (void)visor:(KVVisor *)v buscar:(NSString *)s { (void)v; [[self buscadorNuevo] abrir:s]; }

- (BOOL)visor:(KVVisor *)v tecla:(NSEvent *)e {
    unichar c = KVTecla(e);
    if (_presentando) {
        if (c == 27) { [self alternarPresentacion]; return YES; }
        if (c == ' ' || c == NSDownArrowFunctionKey || c == NSPageDownFunctionKey || c == 13) { [v pasarPagina:e.modifierFlags & NSEventModifierFlagShift ? -1 : 1]; return YES; }
        if (c == NSUpArrowFunctionKey || c == NSPageUpFunctionKey) { [v pasarPagina:-1]; return YES; }
    } else if (c == 27 && _buscador.abierto) {
        [_buscador cerrar];
        return YES;
    } else if (c == NSF5FunctionKey) {
        [self alternarPresentacion];
        return YES;
    }
    return NO;
}

/* ---------- ventana ---------- */

- (void)observeValueForKeyPath:(NSString *)k ofObject:(id)o change:(NSDictionary *)c context:(void *)x {
    (void)k; (void)o; (void)c; (void)x;
    BOOL plegado = _parteLateral.collapsed;
    if (plegado) {
        [_lateral ocultar];
    } else {
        [_lateral mostrar];
        [self anchoLateral];
    }
    if (!KVSinGuardar() && !_presentando) [NSUserDefaults.standardUserDefaults setBool:!plegado forKey:@"lateral"];
}

/* Una pestaña tapada no necesita su caché de dibujo. */
- (void)windowDidChangeOcclusionState:(NSNotification *)n {
    (void)n;
    BOOL seVe = (self.window.occlusionState & NSWindowOcclusionStateVisible) != 0;
    if (!seVe) [_doc guardarPosicion];
    if (KVEnPrueba()) return;
    /* con un respiro: al cambiar de escritorio se tapa y se destapa */
    NSUInteger t = ++_turnoTapada;
    __weak KVVentana *yo = self;
    if (seVe) _visor.dormido = NO;
    else dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        KVVentana *v = yo;
        if (v && v->_turnoTapada == t) v.visor.dormido = YES;
    });
}

- (void)windowWillClose:(NSNotification *)n {
    (void)n;
    [_buscador cerrar];
    [_doc guardarPosicion];
    [_escondeCursor invalidate];
    [self dormir];
    [_visor cerrar];
}

/* El del documento es solo para lo que lo cambia (KVLienzo): escribir en la barra de búsqueda no es editar el PDF. */
- (NSUndoManager *)windowWillReturnUndoManager:(NSWindow *)w { (void)w; return _otros ?: (_otros = [NSUndoManager new]); }

- (IBAction)newWindowForTab:(id)s { [NSDocumentController.sharedDocumentController openDocument:s]; }

/* ---------- barra ---------- */

- (NSArray *)toolbarDefaultItemIdentifiers:(NSToolbar *)t {
    (void)t;
    return @[NSToolbarToggleSidebarItemIdentifier, NSToolbarSidebarTrackingSeparatorItemIdentifier, NSToolbarFlexibleSpaceItemIdentifier,
             BarraZoom, BarraAspecto, BarraCompartir, BarraBuscar];
}
- (NSArray *)toolbarAllowedItemIdentifiers:(NSToolbar *)t {
    return [[self toolbarDefaultItemIdentifiers:t] arrayByAddingObjectsFromArray:@[NSToolbarSpaceItemIdentifier, NSToolbarPrintItemIdentifier]];
}

static NSImage *simbolo(NSString *n, NSString *d) { return [NSImage imageWithSystemSymbolName:n accessibilityDescription:d]; }

- (NSToolbarItem *)toolbar:(NSToolbar *)t itemForItemIdentifier:(NSToolbarItemIdentifier)k willBeInsertedIntoToolbar:(BOOL)si {
    (void)t; (void)si;
    if ([k isEqual:BarraZoom]) {
        NSToolbarItemGroup *g = [NSToolbarItemGroup groupWithItemIdentifier:k
            images:@[simbolo(@"minus.magnifyingglass", L(@"Reducir")), simbolo(@"plus.magnifyingglass", L(@"Ampliar"))]
            selectionMode:NSToolbarItemGroupSelectionModeMomentary labels:@[L(@"Reducir"), L(@"Ampliar")] target:self action:@selector(zoomBarra:)];
        g.label = L(@"Zoom");
        return g;
    }
    if ([k isEqual:BarraAspecto]) {
        NSMenuToolbarItem *i = [[NSMenuToolbarItem alloc] initWithItemIdentifier:k];
        i.image = simbolo(@"textformat.size", L(@"Aspecto"));
        i.label = i.toolTip = L(@"Aspecto");
        i.showsIndicator = NO;
        NSMenu *m = [NSMenu new];
        m.delegate = self;
        i.menu = m;
        return i;
    }
    if ([k isEqual:BarraCompartir]) {
        NSSharingServicePickerToolbarItem *i = [[NSSharingServicePickerToolbarItem alloc] initWithItemIdentifier:k];
        i.delegate = self;
        i.label = i.toolTip = L(@"Compartir");
        return i;
    }
    if ([k isEqual:BarraBuscar]) {
        NSToolbarItem *i = [[NSToolbarItem alloc] initWithItemIdentifier:k];
        i.image = simbolo(@"magnifyingglass", L(@"Buscar"));
        i.label = i.toolTip = L(@"Buscar");
        i.target = self;
        i.action = @selector(alternarBusqueda:);
        i.bordered = YES;
        return i;
    }
    return nil;
}

- (NSArray *)itemsForSharingServicePickerToolbarItem:(NSSharingServicePickerToolbarItem *)i { (void)i; return _doc.fileURL ? @[_doc.fileURL] : @[]; }

/* El menú de aspecto se monta al abrirlo. */
- (void)menuNeedsUpdate:(NSMenu *)m {
    [m removeAllItems];
    [m addItemWithTitle:L(@"Continuo") action:@selector(modoContinuo:) keyEquivalent:@""].image = simbolo(@"scroll", nil);
    [m addItemWithTitle:L(@"Página a página") action:@selector(modoPagina:) keyEquivalent:@""].image = simbolo(@"doc", nil);
    [m addItemWithTitle:L(@"Dos páginas") action:@selector(dosPaginas:) keyEquivalent:@""].image = simbolo(@"book", nil);
    [m addItemWithTitle:L(@"Portada aparte") action:@selector(portada:) keyEquivalent:@""];
    [m addItem:NSMenuItem.separatorItem];
    KVMenusDeColor(m);
    [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:L(@"Ajustar al ancho") action:@selector(ajustarAncho:) keyEquivalent:@""].image = simbolo(@"arrow.left.and.right", nil);
    [m addItemWithTitle:L(@"Ajustar a la página") action:@selector(ajustarPagina:) keyEquivalent:@""].image = simbolo(@"arrow.up.left.and.arrow.down.right", nil);
    [m addItemWithTitle:L(@"Girar a la derecha") action:@selector(girarDerecha:) keyEquivalent:@""].image = simbolo(@"rotate.right", nil);
}

/* ---------- órdenes ---------- */

- (void)zoomBarra:(NSToolbarItemGroup *)g { [_visor zoomPaso:g.selectedIndex == 0 ? -1 : 1]; }
- (void)alternarBusqueda:(id)s { if (_buscador.abierto) [_buscador cerrar]; else [self buscar:s]; }
- (void)buscar:(id)s { (void)s; [[self buscadorNuevo] abrir:nil]; }
- (void)buscarSiguiente:(id)s { (void)s; [[self buscadorNuevo] saltar:1]; }
- (void)buscarAnterior:(id)s { (void)s; [[self buscadorNuevo] saltar:-1]; }
- (void)usarSeleccion:(id)s {
    (void)s;
    NSString *t = [[_visor.lienzo.textoSeleccionadoYa componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
    if (!t.length) { NSBeep(); return; }
    [[self buscadorNuevo] abrir:t];
}

- (void)zoomMas:(id)s { (void)s; [_visor zoomPaso:1]; }
- (void)zoomMenos:(id)s { (void)s; [_visor zoomPaso:-1]; }
- (void)zoomReal:(id)s { (void)s; [_visor zoomA:1.0]; }
- (void)ajustarAncho:(id)s { (void)s; [_visor ajustar:KV_AJUSTE_ANCHO]; }
- (void)ajustarPagina:(id)s { (void)s; [_visor ajustar:KV_AJUSTE_PAGINA]; }
- (void)girarDerecha:(id)s { (void)s; [_visor girar:90]; }
- (void)girarIzquierda:(id)s { (void)s; [_visor girar:-90]; }
- (void)modoContinuo:(id)s { (void)s; [_visor modo:KV_CONTINUO columnas:_visor.columnas portada:_visor.portada]; }
- (void)modoPagina:(id)s { (void)s; [_visor modo:KV_PAGINA columnas:_visor.columnas portada:_visor.portada]; }
- (void)dosPaginas:(id)s { (void)s; [_visor modo:_visor.modo columnas:3 - _visor.columnas portada:_visor.portada]; }
- (void)portada:(id)s { (void)s; [_visor modo:_visor.modo columnas:2 portada:!_visor.portada]; }

- (void)ponerTema:(NSMenuItem *)i { [self tema:(kv_tema)i.tag]; }
- (void)otroTema:(id)s { (void)s; [self tema:_visor.tema < KV_INVERTIR ? _visor.tema + 1 : KV_CLARO]; }
- (void)tema:(kv_tema)t {
    if (!KVEnPrueba()) [NSUserDefaults.standardUserDefaults setInteger:t forKey:@"tema"];
    for (NSDocument *d in NSDocumentController.sharedDocumentController.documents)
        for (KVVentana *v in d.windowControllers) v.visor.tema = t;
}
- (void)otroFondo:(id)s {
    (void)s;
    if (_visor.tema < KV_FONDO_PROPIO) {
        NSNumber *n = [NSUserDefaults.standardUserDefaults objectForKey:@"fondo"];
        [self tema:kv_tema_fondo_propio(n ? n.unsignedIntValue : 0xC7EDCC)];
    }
    NSColorPanel *p = NSColorPanel.sharedColorPanel;
    p.color = KVColor(kv_tema_color(_visor.tema, 0xFFFFFF));
    [p orderFront:nil];
}
- (void)changeColor:(NSColorPanel *)p { /* la envía el panel a la ventana principal */
    NSColor *c = [p.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!c || _visor.tema < KV_FONDO_PROPIO) return;
    uint32_t rgb = (uint32_t)lround(c.redComponent * 255) << 16 | (uint32_t)lround(c.greenComponent * 255) << 8 | (uint32_t)lround(c.blueComponent * 255);
    if (!KVEnPrueba()) [NSUserDefaults.standardUserDefaults setInteger:rgb forKey:@"fondo"];
    [self tema:kv_tema_fondo_propio(rgb)];
}

- (void)paginaSiguiente:(id)s { (void)s; [_visor pasarPagina:1]; }
- (void)paginaAnterior:(id)s { (void)s; [_visor pasarPagina:-1]; }
- (void)primeraPagina:(id)s { (void)s; [_visor irAlPrincipio:YES]; }
- (void)ultimaPagina:(id)s { (void)s; [_visor irAlPrincipio:NO]; }
- (void)irAtras:(id)s { (void)s; [_visor atras]; }
- (void)irAdelante:(id)s { (void)s; [_visor adelante]; }
- (void)pedirPagina:(id)s {
    (void)s;
    if (!_visor.fichero) return;
    [self.indicador pagina:@(_visor.pagina + 1).stringValue de:_visor.fichero.paginas zoom:kv_vista_zoom_actual(_visor.vista) enseñar:NO];
    [self.indicador escribir];
}

- (void)verMiniaturas:(id)s { [self ver:KVMiniaturas]; (void)s; }
- (void)verIndice:(id)s { [self ver:KVIndice]; (void)s; }
- (void)ver:(KVPestana)p {
    [self vestir];
    _lateral.pestana = p;
    if (_parteLateral.collapsed) [_partes toggleSidebar:nil];
}
- (void)verMarcadores:(id)s { [self ver:KVMarcadores]; (void)s; }
- (void)marcar:(id)s { (void)s; [self marcador:_visor.pagina]; }
- (void)marcador:(int)p {
    if (!_visor.fichero) return;
    [_doc alternarMarcador:p];
    _lateral.marcadores = _doc.marcadores;
    BOOL si = [_doc.marcadores containsIndex:(NSUInteger)p];
    NSString *s = [NSString stringWithFormat:si ? L(@"Marcador en la página %d") : L(@"Página %d sin marcador"), p + 1];
    if (!self.lateralAbierto) {
        [self visor:_visor aviso:s];
        NSUInteger t = _turnoAviso;
        __weak KVVentana *yo = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            KVVentana *y = yo;
            if (y && y->_turnoAviso == t) [y visor:y.visor aviso:nil];
        });
    }
    if (NSWorkspace.sharedWorkspace.voiceOverEnabled)
        NSAccessibilityPostNotificationWithUserInfo(NSApp, NSAccessibilityAnnouncementRequestedNotification,
            @{NSAccessibilityAnnouncementKey: s, NSAccessibilityPriorityKey: @(NSAccessibilityPriorityHigh)});
}
- (void)ocultarLateral:(id)s { (void)s; if (!_parteLateral.collapsed) [_partes toggleSidebar:nil]; }

- (void)propiedades:(id)s { (void)s; if (_visor.fichero) KVEnsenarPropiedades(_visor.fichero, _doc.fileURL, self.window); }
- (void)enFinder:(id)s { (void)s; if (_doc.fileURL) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[_doc.fileURL]]; }
- (void)compartir:(id)s {
    if (!_doc.fileURL) return;
    NSRect r = _contenido.bounds;
    NSSharingServicePicker *p = [[NSSharingServicePicker alloc] initWithItems:@[_doc.fileURL]];
    [p showRelativeToRect:NSMakeRect(NSMaxX(r) - 60, NSMaxY(r) - self.window.contentView.safeAreaInsets.top, 1, 1) ofView:_contenido preferredEdge:NSMinYEdge];
}
- (void)presentar:(id)s { (void)s; [self alternarPresentacion]; }

- (BOOL)validateMenuItem:(NSMenuItem *)i {
    SEL a = i.action;
    if (!_visor.fichero) return a == @selector(enFinder:);
    if (a == @selector(modoContinuo:)) i.state = _visor.modo == KV_CONTINUO;
    else if (a == @selector(modoPagina:)) i.state = _visor.modo == KV_PAGINA;
    else if (a == @selector(dosPaginas:)) i.state = _visor.columnas == 2;
    else if (a == @selector(portada:)) { i.state = _visor.portada; return _visor.columnas == 2; }
    else if (a == @selector(ponerTema:)) i.state = i.tag == (NSInteger)_visor.tema;
    else if (a == @selector(otroFondo:)) i.state = _visor.tema >= KV_FONDO_PROPIO;
    else if (a == @selector(ajustarAncho:)) i.state = kv_vista_ajuste_actual(_visor.vista) == KV_AJUSTE_ANCHO;
    else if (a == @selector(ajustarPagina:)) i.state = kv_vista_ajuste_actual(_visor.vista) == KV_AJUSTE_PAGINA;
    else if (a == @selector(verMiniaturas:)) i.state = !_parteLateral.collapsed && _lateral.pestana == KVMiniaturas;
    else if (a == @selector(verIndice:)) i.state = !_parteLateral.collapsed && _lateral.pestana == KVIndice;
    else if (a == @selector(verMarcadores:)) i.state = !_parteLateral.collapsed && _lateral.pestana == KVMarcadores;
    else if (a == @selector(marcar:)) i.title = [_doc.marcadores containsIndex:(NSUInteger)_visor.pagina] ? L(@"Quitar marcador") : L(@"Añadir marcador");
    else if (a == @selector(ocultarLateral:)) return !_parteLateral.collapsed;
    else if (a == @selector(usarSeleccion:)) return _visor.lienzo.haySeleccion;
    else if (a == @selector(presentar:)) i.title = _presentando ? L(@"Salir de la presentación") : L(@"Presentación");
    return YES;
}

/* ---------- presentación ---------- */

- (void)alternarPresentacion {
    if (!_visor.fichero || _entrePantallas) return;
    [self vestir];
    BOOL completa = (self.window.styleMask & NSWindowStyleMaskFullScreen) != 0;
    if (!_presentando) {
        _antes = _visor.estado;
        _antesLateral = self.lateralAbierto;
        _presentando = YES;
        [_buscador cerrar];
        if (completa || KVEnPrueba()) [self vestirPresentacion];
        else [self.window toggleFullScreen:nil];
    } else {
        if (completa) [self.window toggleFullScreen:nil];
        [self desvestirPresentacion];
    }
}

- (void)dormir {
    if (_despierta) [NSProcessInfo.processInfo endActivity:_despierta];
    _despierta = nil;
}

- (void)vestirPresentacion {
    if (!_despierta) _despierta = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityIdleDisplaySleepDisabled | NSActivityUserInitiated reason:L(@"Presentación")];
    _parteLateral.collapsed = YES;
    self.window.toolbar.visible = NO;
    _visor.presentacion = YES;
    _visor.hasVerticalScroller = _visor.hasHorizontalScroller = NO;
    [_visor modo:KV_PAGINA columnas:1 portada:NO];
    [_visor ajustar:KV_AJUSTE_PAGINA];
    _escondeCursor = [NSTimer scheduledTimerWithTimeInterval:2 repeats:YES block:^(NSTimer *t) { (void)t; if (!KVEnPrueba()) [NSCursor setHiddenUntilMouseMoves:YES]; }];
}

- (void)desvestirPresentacion {
    int p = _visor.pagina;
    _presentando = NO;
    [self dormir];
    [_escondeCursor invalidate];
    _escondeCursor = nil;
    self.window.toolbar.visible = YES;
    _visor.presentacion = NO;
    _visor.hasVerticalScroller = _visor.hasHorizontalScroller = YES;
    [_visor modo:(kv_modo)[_antes[@"modo"] intValue] columnas:[_antes[@"columnas"] intValue] portada:[_antes[@"portada"] boolValue]];
    kv_ajuste a = (kv_ajuste)[_antes[@"ajuste"] intValue];
    if (a == KV_LIBRE) [_visor zoomA:[_antes[@"zoom"] doubleValue]];
    else [_visor ajustar:a];
    if ([_antes[@"pagina"] intValue] != p) [_visor pasarPagina:0];
    if (_antesLateral) _parteLateral.collapsed = NO;
    _antes = nil;
}

- (void)windowWillEnterFullScreen:(NSNotification *)n { (void)n; _entrePantallas = YES; if (_presentando) [self vestirPresentacion]; }
- (void)windowDidEnterFullScreen:(NSNotification *)n { (void)n; _entrePantallas = NO; if (_presentando) [_visor ajustar:KV_AJUSTE_PAGINA]; }
- (void)windowDidFailToEnterFullScreen:(NSWindow *)w { (void)w; _entrePantallas = NO; if (_presentando) [self desvestirPresentacion]; }
- (void)windowWillExitFullScreen:(NSNotification *)n { (void)n; _entrePantallas = YES; }
- (void)windowDidExitFullScreen:(NSNotification *)n { (void)n; _entrePantallas = NO; if (_presentando) [self desvestirPresentacion]; }

@end
