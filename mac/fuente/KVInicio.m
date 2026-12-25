/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVInicio.h"
#import "KVEstilo.h"
#import "KVOrdenes.h"
#import "KVRecientes.h"
#import "KVVentana.h"

enum { FILA = 98, COLUMNA = 320 };

/* ---------- una fila ---------- */

@interface KVFila : NSView <NSMenuDelegate>
@property (nonatomic) KVReciente *cosa;
@property (nonatomic) NSImage *portada;
@property (nonatomic) BOOL elegida;
@property (nonatomic, copy) void (^alQuitar)(KVReciente *);
@end

@implementation KVFila {
    NSTextField *_nombre, *_detalle;
    KVBoton *_mas;
    BOOL _encima, _pulsada;
}

- (instancetype)initWithFrame:(NSRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    _nombre = KVRotulo(@"", 14, TonoTexto, YES);
    _nombre.maximumNumberOfLines = 2;
    _nombre.lineBreakMode = NSLineBreakByWordWrapping;
    _nombre.cell.truncatesLastVisibleLine = YES;
    _detalle = KVRotulo(@"", 12, TonoTextoSuave, NO);
    _detalle.lineBreakMode = NSLineBreakByTruncatingTail;
    __weak KVFila *yo = self;
    _mas = [KVBoton icono:@"ellipsis" texto:L(@"Más opciones") al:^{ [yo masOpciones]; }];
    _mas.translatesAutoresizingMaskIntoConstraints = YES;
    _mas.tinta = TonoTextoSuave;
    for (NSView *v in @[_nombre, _detalle, _mas]) [self addSubview:v];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInActiveApp | NSTrackingInVisibleRect owner:self userInfo:nil]];
    return self;
}

- (BOOL)isFlipped { return YES; }
- (NSRect)hoja { return NSMakeRect(12, 12, 56, 74); }

- (void)setCosa:(KVReciente *)c {
    _cosa = c;
    _portada = nil;
    _detalle.stringValue = c.detalle ?: @"";
    self.toolTip = c.url.path.stringByAbbreviatingWithTildeInPath;
    _encima = _pulsada = NO;
    self.needsLayout = self.needsDisplay = YES;
}
- (void)setPortada:(NSImage *)i { _portada = i; self.needsDisplay = YES; }
- (void)setElegida:(BOOL)si { _elegida = si; self.needsDisplay = YES; }

- (void)layout {
    [super layout];
    double x = NSMaxX(self.hoja) + 14, w = self.bounds.size.width - x - 44;
    if (w < 40) return;
    _nombre.stringValue = KVEncoger(_cosa.nombre ?: @"", _nombre.font, w - 4, 2);
    double h = ceil([_nombre.cell cellSizeForBounds:NSMakeRect(0, 0, w, 1e3)].height), d = _detalle.intrinsicContentSize.height;
    double y = floor((self.bounds.size.height - (h + 3 + d + (_cosa.avance >= 0 ? 10 : 0))) / 2);
    _nombre.frame = NSMakeRect(x, y, w, h);
    _detalle.frame = NSMakeRect(x, y + h + 3, w, d);
    _mas.frame = NSMakeRect(self.bounds.size.width - 40, floor((self.bounds.size.height - 32) / 2), 32, 32);
}

- (void)drawRect:(NSRect)r {
    if (_elegida || _encima) {
        [(_elegida ? KVTono(TonoSuperficieMasAlta) : [KVTono(TonoAcento) colorWithAlphaComponent:_pulsada ? .14 : .07]) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1) xRadius:20 yRadius:20] fill];
    }
    NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:self.hoja xRadius:8 yRadius:8];
    [KVTono(TonoSuperficieMasAlta) setFill];
    [p fill];
    if (_portada) { /* llena el hueco: lo que sobra se recorta por igual a los dos lados */
        NSSize t = _portada.size, m = self.hoja.size;
        double k = fmax(m.width / t.width, m.height / t.height);
        NSRect de = NSMakeRect((t.width - m.width / k) / 2, (t.height - m.height / k) / 2, m.width / k, m.height / k);
        [NSGraphicsContext saveGraphicsState];
        [p addClip];
        [_portada drawInRect:self.hoja fromRect:de operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES
            hints:@{NSImageHintInterpolation: @(NSImageInterpolationHigh)}];
        [NSGraphicsContext restoreGraphicsState];
    }
    [KVTono(TonoContorno) setStroke];
    p.lineWidth = 1;
    [p stroke];
    if (_cosa.avance < 0) return;
    NSRect b = NSMakeRect(_detalle.frame.origin.x + 2, NSMaxY(_detalle.frame) + 7, _detalle.frame.size.width - 4, 3);
    [KVTono(TonoSuperficieMasAlta) setFill];
    if (_elegida) [KVTono(TonoContorno) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:b xRadius:1.5 yRadius:1.5] fill];
    if (_cosa.avance <= 0) return;
    b.size.width = fmax(b.size.width * _cosa.avance, 3);
    [KVTono(TonoAcento) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:b xRadius:1.5 yRadius:1.5] fill];
}

- (void)mouseEntered:(NSEvent *)e { _encima = YES; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)e { _encima = NO; self.needsDisplay = YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (void)mouseDown:(NSEvent *)e { _pulsada = YES; self.needsDisplay = YES; }
- (void)mouseUp:(NSEvent *)e {
    BOOL si = _pulsada && NSPointInRect([self convertPoint:e.locationInWindow fromView:nil], self.bounds);
    _pulsada = NO;
    self.needsDisplay = YES;
    if (si) KVAbrir(_cosa.url);
}

- (NSMenu *)menuForEvent:(NSEvent *)e { return [self menuDeFila]; }
- (NSMenu *)menuDeFila {
    NSMenu *m = [NSMenu new];
    [m addItemWithTitle:L(@"Compartir…") action:@selector(compartirFila:) keyEquivalent:@""].target = self;
    [m addItemWithTitle:L(@"Mostrar en el Finder") action:@selector(filaEnFinder:) keyEquivalent:@""].target = self;
    [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:L(@"Quitar de recientes") action:@selector(quitarFila:) keyEquivalent:@""].target = self;
    return m;
}
- (void)masOpciones { [[self menuDeFila] popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, _mas.bounds.size.height + 4) inView:_mas]; }
- (void)compartirFila:(id)s {
    if (_cosa) [[[NSSharingServicePicker alloc] initWithItems:@[_cosa.url]] showRelativeToRect:_mas.bounds ofView:_mas preferredEdge:NSMinYEdge];
}
- (void)filaEnFinder:(id)s { if (_cosa) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[_cosa.url]]; }
- (void)quitarFila:(id)s { if (_cosa && _alQuitar) _alQuitar(_cosa); }

- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityButtonRole; }
- (NSString *)accessibilityLabel { return [NSString stringWithFormat:@"%@, %@", _cosa.nombre, _cosa.detalle]; }
- (BOOL)accessibilityPerformPress { KVAbrir(_cosa.url); return YES; }
- (BOOL)accessibilityPerformShowMenu { [self masOpciones]; return YES; }
- (NSArray *)accessibilityCustomActions {
    __weak KVFila *yo = self;
    return @[[[NSAccessibilityCustomAction alloc] initWithName:L(@"Compartir…") handler:^BOOL { [yo compartirFila:nil]; return YES; }],
             [[NSAccessibilityCustomAction alloc] initWithName:L(@"Quitar de recientes") handler:^BOOL { [yo quitarFila:nil]; return YES; }]];
}
@end

@interface KVFilaItem : NSCollectionViewItem @end
@implementation KVFilaItem
- (void)loadView { self.view = [[KVFila alloc] initWithFrame:NSMakeRect(0, 0, COLUMNA, FILA)]; }
- (void)setSelected:(BOOL)si { super.selected = si; ((KVFila *)self.view).elegida = si; }
@end

/* Tantas columnas como quepan, y las filas a lo ancho. */
@interface KVRejilla : NSCollectionViewFlowLayout @end
@implementation KVRejilla
- (void)prepareLayout {
    double w = self.collectionView.bounds.size.width - self.sectionInset.left - self.sectionInset.right;
    int n = (int)fmax(floor(w / COLUMNA), 1);
    self.itemSize = NSMakeSize(fmax(floor(w / n), 100), FILA);
    [super prepareLayout];
}
- (BOOL)shouldInvalidateLayoutForBoundsChange:(NSRect)r { return r.size.width != self.collectionView.bounds.size.width; }
@end

/* ---------- la lista ---------- */

@interface KVLista : NSCollectionView
@property (nonatomic, copy) void (^alPulsar)(NSInteger, BOOL borrar);
@end
@implementation KVLista
- (void)keyDown:(NSEvent *)e {
    unichar c = KVTecla(e);
    NSIndexPath *p = self.selectionIndexPaths.anyObject;
    if (p && (c == '\r' || c == 3 || c == ' ')) { _alPulsar(p.item, NO); return; }
    if (p && (c == NSDeleteCharacter || c == NSDeleteFunctionKey)) { _alPulsar(p.item, YES); return; }
    if (!p && c >= NSUpArrowFunctionKey && c <= NSRightArrowFunctionKey && [self numberOfItemsInSection:0]) { [self elegir:0]; return; }
    [super keyDown:e];
}
- (void)elegir:(NSInteger)i {
    NSSet *s = [NSSet setWithObject:[NSIndexPath indexPathForItem:i inSection:0]];
    self.selectionIndexPaths = s;
    [self scrollToItemsAtIndexPaths:s scrollPosition:NSCollectionViewScrollPositionNearestHorizontalEdge];
}
- (BOOL)resignFirstResponder { [self deselectAll:nil]; return [super resignFirstResponder]; }
@end

/* ---------- la ventana ---------- */

@interface KVInicio : NSView <NSCollectionViewDataSource, NSCollectionViewDelegate, NSWindowDelegate>
@end

@implementation KVInicio {
    @package KVLista *_lista;
    @private
    NSScrollView *_marco;
    NSView *_vacio;
    KVBoton *_abrir, *_aspecto;
    NSProgressIndicator *_rueda;
    NSArray<KVReciente *> *_v;
    NSCache<NSURL *, NSImage *> *_portadas;
    BOOL _encima;
}

- (instancetype)initWithFrame:(NSRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    _portadas = [NSCache new];
    __weak KVInicio *yo = self;

    NSTextField *t = KVRotulo(@"KriptaView", 32, TonoTexto, NO);
    _aspecto = [KVBoton icono:@"slider.horizontal.3" texto:L(@"Aspecto") al:^{ [yo menuAspecto]; }];
    KVBoton *info = [KVBoton icono:@"info.circle" texto:L(@"Acerca de") al:^{ [NSApp sendAction:@selector(acercaDe:) to:nil from:nil]; }];

    _lista = [[KVLista alloc] initWithFrame:self.bounds];
    KVRejilla *g = [KVRejilla new];
    g.sectionInset = NSEdgeInsetsMake(4, 16, 96, 16); /* abajo, para que el botón no tape la última */
    g.minimumLineSpacing = g.minimumInteritemSpacing = 0;
    _lista.collectionViewLayout = g;
    _lista.dataSource = self;
    _lista.delegate = self;
    _lista.selectable = YES;
    _lista.backgroundColors = @[NSColor.clearColor];
    _lista.accessibilityLabel = L(@"Recientes");
    [_lista registerClass:KVFilaItem.class forItemWithIdentifier:@"fila"];
    _lista.alPulsar = ^(NSInteger i, BOOL borrar) { [yo pulsada:i borrar:borrar]; };
    _marco = [NSScrollView new];
    _marco.documentView = _lista;
    _marco.drawsBackground = NO;
    _marco.hasVerticalScroller = YES;
    _marco.automaticallyAdjustsContentInsets = NO;

    KVDibujo *d = [KVDibujo new];
    NSTextField *a = KVRotulo(L(@"Aún no hay nada"), 20, TonoTexto, NO);
    NSTextField *b = [NSTextField wrappingLabelWithString:L(@"Aquí aparecerán los documentos que abras, por la página en la que los dejaste.")];
    b.font = [NSFont systemFontOfSize:14];
    b.textColor = KVTono(TonoTextoSuave);
    b.alignment = NSTextAlignmentCenter;
    b.selectable = NO;
    NSStackView *p = [NSStackView stackViewWithViews:@[d, a, b]];
    p.orientation = NSUserInterfaceLayoutOrientationVertical;
    p.spacing = 8;
    _vacio = p;
    _vacio.hidden = YES;

    _abrir = [KVBoton titulo:L(@"Abrir PDF") simbolo:@"folder.badge.plus" al:^{ [NSApp sendAction:@selector(openDocument:) to:nil from:nil]; }];
    _abrir.fondo = TonoAcentoSuave;
    _abrir.tinta = TonoSobreAcentoSuave;
    _abrir.font = [NSFont systemFontOfSize:14 weight:NSFontWeightMedium];
    _abrir.alto = 48;
    _abrir.lados = 18;
    _abrir.radio = 16;
    _abrir.wantsLayer = YES;
    NSShadow *s = [NSShadow new];
    s.shadowBlurRadius = 8;
    s.shadowOffset = NSMakeSize(0, -2);
    s.shadowColor = [NSColor.blackColor colorWithAlphaComponent:.22];
    _abrir.shadow = s;

    _rueda = [NSProgressIndicator new];
    _rueda.style = NSProgressIndicatorStyleSpinning;
    _rueda.displayedWhenStopped = NO;
    _rueda.accessibilityLabel = L(@"Abriendo…");

    for (NSView *v in @[t, _aspecto, info, _marco, _vacio, _abrir, _rueda]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:v];
    }
    [NSLayoutConstraint activateConstraints:@[
        [t.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:28], [t.topAnchor constraintEqualToAnchor:self.topAnchor constant:44],
        [info.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-24], [info.centerYAnchor constraintEqualToAnchor:t.centerYAnchor],
        [_aspecto.trailingAnchor constraintEqualToAnchor:info.leadingAnchor constant:-6], [_aspecto.centerYAnchor constraintEqualToAnchor:t.centerYAnchor],
        [_marco.topAnchor constraintEqualToAnchor:t.bottomAnchor constant:14], [_marco.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
        [_marco.leadingAnchor constraintEqualToAnchor:self.leadingAnchor], [_marco.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
        [d.widthAnchor constraintEqualToConstant:160], [d.heightAnchor constraintEqualToConstant:160], [b.widthAnchor constraintLessThanOrEqualToConstant:340],
        [_vacio.centerXAnchor constraintEqualToAnchor:self.centerXAnchor], [_vacio.centerYAnchor constraintEqualToAnchor:self.centerYAnchor constant:10],
        [_vacio.leadingAnchor constraintGreaterThanOrEqualToAnchor:self.leadingAnchor constant:24],
        [_abrir.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-24], [_abrir.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-24],
        [_rueda.centerXAnchor constraintEqualToAnchor:self.centerXAnchor], [_rueda.centerYAnchor constraintEqualToAnchor:self.centerYAnchor]]];
    [self leer];
    return self;
}

- (void)leer {
    __weak KVInicio *yo = self;
    [KVRecientes leer:^(NSArray<KVReciente *> *v) { [yo poner:v]; }];
}

- (void)poner:(NSArray<KVReciente *> *)v {
    BOOL igual = _v && v.count == _v.count;
    for (NSUInteger i = 0; igual && i < v.count; i++) igual = [v[i].url isEqual:_v[i].url] && [v[i].detalle isEqual:_v[i].detalle];
    _vacio.hidden = v.count > 0;
    if (igual) return;
    NSURL *era = nil;
    NSIndexPath *p = _lista.selectionIndexPaths.anyObject;
    if (p && p.item < (NSInteger)_v.count) era = _v[(NSUInteger)p.item].url;
    _v = v;
    [_lista reloadData];
    for (NSUInteger i = 0; era && i < v.count; i++) if ([v[i].url isEqual:era]) { [_lista elegir:(NSInteger)i]; break; }
}

- (void)pulsada:(NSInteger)i borrar:(BOOL)si {
    if (i >= (NSInteger)_v.count) return;
    KVReciente *r = _v[(NSUInteger)i];
    if (!si) { KVAbrir(r.url); return; }
    [self quitar:r];
    if (_v.count) [_lista elegir:MIN(i, (NSInteger)_v.count - 1)];
}

- (void)quitar:(KVReciente *)r {
    [KVRecientes quitar:r.url];
    [_portadas removeObjectForKey:r.url];
    NSMutableArray *v = [_v mutableCopy];
    [v removeObject:r];
    [self poner:v];
    KVAnunciar(L(@"Quitado de recientes"));
}

- (void)menuAspecto {
    NSMenu *m = [NSMenu new];
    NSArray *t = @[L(@"Sistema"), L(@"Claro"), L(@"Oscuro")];
    for (NSUInteger k = 0; k < t.count; k++) [m addItemWithTitle:t[k] action:@selector(ponerAspecto:) keyEquivalent:@""].tag = (NSInteger)k;
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, _aspecto.bounds.size.height + 4) inView:_aspecto];
}

- (void)espera:(BOOL)si {
    if (si) [_rueda startAnimation:nil];
    else [_rueda stopAnimation:nil];
    _marco.alphaValue = _vacio.alphaValue = si ? .4 : 1;
}

- (NSInteger)collectionView:(NSCollectionView *)c numberOfItemsInSection:(NSInteger)s { return (NSInteger)_v.count; }
- (NSCollectionViewItem *)collectionView:(NSCollectionView *)c itemForRepresentedObjectAtIndexPath:(NSIndexPath *)p {
    NSCollectionViewItem *i = [c makeItemWithIdentifier:@"fila" forIndexPath:p];
    KVFila *f = (KVFila *)i.view;
    KVReciente *r = _v[(NSUInteger)p.item];
    __weak KVInicio *yo = self;
    f.cosa = r;
    f.alQuitar = ^(KVReciente *x) { [yo quitar:x]; };
    NSImage *im = [_portadas objectForKey:r.url];
    f.portada = im;
    if (im) return i;
    NSCache *portadas = _portadas;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSImage *x = [KVRecientes portadaDe:r.url];
        if (!x) return;
        [portadas setObject:x forKey:r.url];
        dispatch_async(dispatch_get_main_queue(), ^{ if (f.cosa == r) f.portada = x; });
    });
    return i;
}

/* Al volver a ella, por si algo ha cambiado en el disco o se ha abierto en otra ventana. */
- (void)windowDidBecomeKey:(NSNotification *)n { [self leer]; }
- (void)cancelOperation:(id)s { [_lista deselectAll:nil]; }

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)d { _encima = YES; self.needsDisplay = YES; return NSDragOperationCopy; }
- (void)draggingExited:(id<NSDraggingInfo>)d { _encima = NO; self.needsDisplay = YES; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)d {
    [self draggingExited:nil];
    NSArray *v = [d.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    for (NSURL *u in v) KVAbrir(u);
    return v.count > 0;
}
- (void)drawRect:(NSRect)r {
    [KVTono(TonoSuperficie) setFill];
    NSRectFill(r);
    if (!_encima) return;
    NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 8, 8) xRadius:16 yRadius:16];
    p.lineWidth = 3;
    [[KVTono(TonoAcento) colorWithAlphaComponent:.1] setFill];
    [KVTono(TonoAcento) setStroke];
    [p fill];
    [p stroke];
}

@end

static NSWindow *ventana;
static int esperando;

void KVEnsenarInicio(void) {
    if (!ventana) {
        NSRect r = NSMakeRect(0, 0, 760, 620);
        ventana = [[NSWindow alloc] initWithContentRect:r
            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView
            backing:NSBackingStoreBuffered defer:YES];
        ventana.releasedWhenClosed = NO;
        ventana.titlebarAppearsTransparent = YES;
        ventana.titleVisibility = NSWindowTitleHidden;
        ventana.title = @"KriptaView";
        ventana.identifier = @"inicio";
        ventana.movableByWindowBackground = YES;
        ventana.restorable = NO;
        ventana.tabbingMode = NSWindowTabbingModeDisallowed;
        ventana.minSize = NSMakeSize(380, 420);
        KVInicio *v = [[KVInicio alloc] initWithFrame:r];
        ventana.contentView = v;
        ventana.delegate = v;
        ventana.initialFirstResponder = v->_lista;
        [ventana center];
        if (!KVEnPrueba()) {
            [ventana setFrameUsingName:@"inicio"];
            ventana.frameAutosaveName = @"inicio";
        }
        [ventana makeFirstResponder:v->_lista];
    }
    if (KVEnPrueba()) [ventana orderBack:nil];
    else [ventana makeKeyAndOrderFront:nil];
}

void KVQuitarInicio(void) {
    [ventana close];
    ventana = nil;
}

void KVInicioSiNoQuedaNada(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!KVSaliendo() && !NSDocumentController.sharedDocumentController.documents.count) KVEnsenarInicio();
    });
}

void KVInicioEspera(BOOL si) {
    esperando += si ? 1 : -1;
    if (!si) {
        if (!esperando) [(KVInicio *)ventana.contentView espera:NO];
        return;
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (esperando) [(KVInicio *)ventana.contentView espera:YES];
    });
}
