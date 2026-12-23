/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVLateral.h"

/* ---------- miniaturas ---------- */

@interface KVCelda : NSTableCellView { @public CALayer *imagen; NSTextField *numero; NSImageView *cinta; int pagina; CGSize puesto; int giro; } @end
@implementation KVCelda
- (instancetype)initWithFrame:(NSRect)r {
    if (!(self = [super initWithFrame:r])) return nil;
    self.wantsLayer = YES;
    imagen = [CALayer layer];
    imagen.shadowOpacity = .22f;
    imagen.shadowRadius = 2.5;
    imagen.shadowOffset = CGSizeMake(0, -1);
    [self.layer addSublayer:imagen];
    numero = [NSTextField labelWithString:@""];
    numero.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
    numero.alignment = NSTextAlignmentCenter;
    numero.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    numero.frame = NSMakeRect(0, 3, r.size.width, 15);
    self.textField = numero;
    [self addSubview:numero];
    cinta = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"bookmark.fill" accessibilityDescription:nil]];
    cinta.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightRegular];
    cinta.contentTintColor = NSColor.systemRedColor;
    cinta.hidden = YES;
    [self addSubview:cinta];
    return self;
}
- (void)layout {
    [super layout];
    [self encajar];
}
- (void)encajar {
    CGSize b = self.bounds.size;
    double w = b.width - 24, h = b.height - 30;
    if (puesto.width <= 0 || w <= 0 || h <= 0) return;
    double k = fmin(w / puesto.width, h / puesto.height);
    CGRect r = CGRectMake(0, 0, round(puesto.width * k), round(puesto.height * k));
    CGPoint o = CGPointMake(round((b.width - r.size.width) / 2) + r.size.width / 2, round(22 + (h - r.size.height) / 2) + r.size.height / 2);
    if (giro % 180) r.size = CGSizeMake(r.size.height, r.size.width); /* `puesto` ya va girado; la imagen, no */
    CGSize t = giro % 180 ? CGSizeMake(r.size.height, r.size.width) : r.size; /* asoma por arriba, junto a la esquina */
    cinta.frame = NSMakeRect(o.x + t.width / 2 - 24, o.y + t.height / 2 - 17, 18, 20);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    imagen.bounds = r;
    imagen.position = o;
    imagen.transform = CATransform3DMakeRotation(-giro * M_PI / 180, 0, 0, 1);
    CGPathRef s = CGPathCreateWithRect(CGRectMake(0, 0, r.size.width, r.size.height), NULL);
    imagen.shadowPath = s;
    CGPathRelease(s);
    [CATransaction commit];
}
@end

/* ---------- índice ---------- */

@interface KVNodo : NSObject { @public NSString *titulo; NSMutableArray<KVNodo *> *hijos; kv_destino destino; BOOL abierto; int orden; } @end
@implementation KVNodo @end

/* En la lista, la tecla de borrar quita el marcador. */
@interface KVTablaMarcas : NSTableView @end
@implementation KVTablaMarcas
- (void)keyDown:(NSEvent *)e {
    unichar c = e.charactersIgnoringModifiers.length == 1 ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if ((c == NSDeleteCharacter || c == NSDeleteFunctionKey || c == NSBackspaceCharacter) && self.selectedRow >= 0) [self tryToPerform:@selector(delete:) with:self];
    else [super keyDown:e];
}
@end

@implementation KVLateral {
    __weak KVVisor *_visor;
    BOOL _visible;
    KVFichero *_f;                /* para el que se ha rellenado */
    NSSegmentedControl *_elige;
    NSScrollView *_rolloMini, *_rolloIndice, *_rolloMarcas;
    KVTablaMarcas *_marcas;
    NSTableView *_mini;
    NSOutlineView *_indice;
    NSTextField *_vacio;
    NSArray<KVNodo *> *_raiz;
    NSArray<KVNodo *> *_nodos;    /* en orden de lectura, para señalar el capítulo en curso */
    BOOL _yo;                     /* la selección la cambia el programa */
    double _alto;
    int _giro;
}

- (instancetype)initConVisor:(KVVisor *)v {
    if ((self = [super initWithNibName:nil bundle:nil])) _visor = v;
    return self;
}

- (void)loadView { self.view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 190, 400)]; }

- (NSScrollView *)rollo:(NSTableView *)t {
    NSScrollView *s = [[NSScrollView alloc] initWithFrame:self.view.bounds];
    s.documentView = t;
    s.drawsBackground = NO;
    s.hasVerticalScroller = YES;
    s.autohidesScrollers = YES;
    s.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:s];
    [NSLayoutConstraint activateConstraints:@[
        [s.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor], [s.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor],
        [s.topAnchor constraintEqualToAnchor:_elige.bottomAnchor constant:8], [s.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor]]];
    t.headerView = nil;
    t.backgroundColor = NSColor.clearColor;
    t.style = NSTableViewStyleSourceList;
    t.delegate = self;
    t.dataSource = self;
    t.allowsEmptySelection = YES;
    NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:@"c"];
    c.resizingMask = NSTableColumnAutoresizingMask;
    c.width = self.view.bounds.size.width - 20;
    [t addTableColumn:c];
    t.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    return s;
}

- (void)crear {
    if (_elige) return;
    NSImage *a = [NSImage imageWithSystemSymbolName:@"square.grid.2x2" accessibilityDescription:L(@"Miniaturas")];
    NSImage *b = [NSImage imageWithSystemSymbolName:@"list.bullet.indent" accessibilityDescription:L(@"Índice")];
    NSImage *c = [NSImage imageWithSystemSymbolName:@"bookmark" accessibilityDescription:L(@"Marcadores")];
    _elige = [NSSegmentedControl segmentedControlWithImages:@[a, b, c] trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(elegir:)];
    [_elige setToolTip:L(@"Miniaturas") forSegment:0];
    [_elige setToolTip:L(@"Índice") forSegment:1];
    [_elige setToolTip:L(@"Marcadores") forSegment:2];
    _elige.segmentDistribution = NSSegmentDistributionFillEqually;
    _elige.accessibilityLabel = L(@"Panel lateral");
    _elige.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:_elige];
    [NSLayoutConstraint activateConstraints:@[
        [_elige.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor constant:6],
        [_elige.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor constant:14],
        [_elige.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:-14]]];
}

- (void)elegir:(NSSegmentedControl *)s { self.pestana = (KVPestana)s.selectedSegment; }

- (void)setPestana:(KVPestana)p {
    BOOL otra = p != _pestana;
    _pestana = p;
    if (otra && _alElegir) _alElegir();
    if (_visible) [self mostrar];
}

- (void)mostrar {
    _visible = YES;
    if (!_visor.fichero) return;
    [self crear];
    _elige.selectedSegment = _pestana;
    if (_f != _visor.fichero) [self vaciar];
    _f = _visor.fichero;
    if (_pestana == KVMiniaturas && !_rolloMini) [self crearMiniaturas];
    if (_pestana == KVIndice && !_rolloIndice) [self crearIndice];
    if (_pestana == KVMarcadores && !_marcas) [self crearMarcas];
    if (_pestana != KVMiniaturas && !_raiz) [self leerIndice]; /* los marcadores dicen en qué capítulo están */
    [self.view layoutSubtreeIfNeeded];
    [_mini sizeLastColumnToFit];
    [_indice sizeLastColumnToFit];
    [_marcas sizeLastColumnToFit];
    _rolloMarcas.hidden = _pestana != KVMarcadores;
    _rolloMini.hidden = _pestana != KVMiniaturas;
    _rolloIndice.hidden = _pestana != KVIndice;
    [self vacio];
    [self paginaCambiada];
    [self hayDibujo];
}

- (void)ocultar { _visible = NO; }

- (void)vaciar {
    _raiz = nil;
    _nodos = nil;
    [self altura];
    _yo = YES;
    [_mini reloadData];
    [_indice reloadData];
    [_marcas reloadData];
    _yo = NO;
}

/* Lo que se dice cuando no hay nada en la lista. */
- (void)vacio {
    BOOL indice = _pestana == KVIndice && _raiz && !_raiz.count, marcas = _pestana == KVMarcadores && !self.numeroMarcas;
    if ((indice || marcas) && !_vacio) {
        _vacio = [NSTextField wrappingLabelWithString:@""];
        _vacio.alignment = NSTextAlignmentCenter;
        _vacio.textColor = NSColor.secondaryLabelColor;
        _vacio.selectable = NO;
        _vacio.translatesAutoresizingMaskIntoConstraints = NO;
        [self.view addSubview:_vacio];
        [NSLayoutConstraint activateConstraints:@[
            [_vacio.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor],
            [_vacio.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor constant:18], [_vacio.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:-18]]];
    }
    if (indice) _vacio.stringValue = L(@"Este documento no tiene índice");
    if (marcas) _vacio.stringValue = L(@"Con ⌘D se marca la página en la que estás");
    _vacio.hidden = !indice && !marcas;
}

- (void)documentoCambiado { if (_visible) [self mostrar]; }

/* ---------- miniaturas ---------- */

- (void)altura { /* una sola altura: calcular la de cada página costaría en documentos enormes */
    float w = 1, h = 1.4f;
    KVFichero *f = _visor.fichero;
    if (f) kv_doc_tam(f.doc, 0, &w, &h);
    if (_visor.vista && kv_vista_giro_actual(_visor.vista) % 180) { float t = w; w = h; h = t; }
    double a = self.view.bounds.size.width - 64;
    _alto = round(fmin(fmax(a * h / w, a * 0.5), a * 1.6)) + 30;
    if (_mini && _mini.rowHeight != _alto) _mini.rowHeight = _alto;
}

- (void)crearMiniaturas {
    _mini = [[NSTableView alloc] initWithFrame:self.view.bounds];
    _mini.accessibilityLabel = L(@"Miniaturas");
    _mini.intercellSpacing = NSMakeSize(0, 4);
    _yo = YES;
    _rolloMini = [self rollo:_mini];
    [self altura];
    [_mini reloadData];
    _yo = NO;
    _rolloMini.contentView.postsBoundsChangedNotifications = YES;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(hayDibujo) name:NSViewBoundsDidChangeNotification object:_rolloMini.contentView];
}

- (void)viewDidLayout {
    [super viewDidLayout];
    if (!_visible) return;
    [_indice sizeLastColumnToFit];
    [_marcas sizeLastColumnToFit];
    if (!_mini) return;
    double a = _alto;
    [self altura];
    [_mini sizeLastColumnToFit];
    if (a != _alto) [self hayDibujo];
}

- (void)hayDibujo {
    if (!_visible || _pestana != KVMiniaturas || !_mini || !_visor.pintor.teselas) return;
    NSRange r = [_mini rowsInRect:_mini.visibleRect];
    for (NSUInteger i = r.location; i < NSMaxRange(r); i++) [self rellenar:[_mini viewAtColumn:0 row:(NSInteger)i makeIfNecessary:NO]];
}

- (void)rellenar:(KVCelda *)c {
    if (!c || !_visor.pintor.teselas) return;
    int w, h;
    if (c->imagen.contents) return;
    int ancho = (int)round((self.view.bounds.size.width - 60) * (self.view.window.backingScaleFactor ?: 1));
    if (ancho < 16) return;
    void *t = kv_teselas_miniatura(_visor.pintor.teselas, c->pagina, ancho, &w, &h);
    if (!t) return;
    IOSurfaceRef s = KVSuperficie(t);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    c->imagen.contents = (__bridge id)s;
    c->imagen.contentsRect = CGRectMake(0, 0, (double)w / IOSurfaceGetWidth(s), (double)h / IOSurfaceGetHeight(s));
    [CATransaction commit];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)t { return t == _mini ? _f.paginas : t == _marcas ? self.numeroMarcas : 0; }

- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)col row:(NSInteger)i {
    if (t == _marcas) {
        int m = [self marca:i];
        KVNodo *c = [self capitulo:m];
        return [self entradaEn:t titulo:c ? c->titulo : [NSString stringWithFormat:L(@"Página %@"), [_f etiqueta:m] ?: @(m + 1).stringValue] pagina:m];
    }
    KVCelda *c = [t makeViewWithIdentifier:@"mini" owner:nil];
    if (!c) {
        c = [[KVCelda alloc] initWithFrame:NSMakeRect(0, 0, col.width, _alto)];
        c.identifier = @"mini";
    }
    int p = (int)i;
    float w, h;
    kv_doc_tam(_f.doc, p, &w, &h);
    c->giro = kv_vista_giro_actual(_visor.vista);
    if (c->giro % 180) { float x = w; w = h; h = x; }
    c->pagina = p;
    c->puesto = CGSizeMake(w, h);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    c->imagen.contents = nil;
    c->imagen.backgroundColor = NSColor.whiteColor.CGColor;
    [CATransaction commit];
    c->numero.stringValue = [_f etiqueta:p] ?: @(p + 1).stringValue;
    c->cinta.hidden = ![_marcadores containsIndex:(NSUInteger)p];
    c.accessibilityLabel = [NSString stringWithFormat:c->cinta.hidden ? L(@"Página %@") : L(@"Página %@, con marcador"), c->numero.stringValue];
    [c encajar];
    [self rellenar:c];
    return c;
}

/* ---------- índice ---------- */

- (void)crearIndice {
    _indice = [[NSOutlineView alloc] initWithFrame:self.view.bounds];
    _indice.accessibilityLabel = L(@"Índice");
    _indice.rowHeight = 24;
    _indice.indentationPerLevel = 12;
    _yo = YES;
    _rolloIndice = [self rollo:_indice];
    _indice.outlineTableColumn = _indice.tableColumns.firstObject;
    _yo = NO;
}

- (void)leerIndice {
    KVFichero *f = _f;
    __weak KVLateral *yo = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        kv_entrada *e = NULL;
        int n = kv_doc_indice(f.doc, &e);
        NSMutableArray *raiz = [NSMutableArray new], *todos = [NSMutableArray new], *pila = [NSMutableArray new];
        for (int i = 0; i < n; i++) {
            KVNodo *x = [KVNodo new];
            x->titulo = [@(e[i].titulo ?: "") stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] ?: @"";
            x->destino = e[i].destino;
            x->abierto = e[i].abierta;
            x->orden = i;
            int nivel = MAX(0, MIN(e[i].nivel, (int)pila.count));
            [pila removeObjectsInRange:NSMakeRange((NSUInteger)nivel, pila.count - (NSUInteger)nivel)];
            KVNodo *padre = pila.lastObject;
            if (padre) [padre->hijos ?: (padre->hijos = [NSMutableArray new]) addObject:x];
            else [raiz addObject:x];
            [pila addObject:x];
            [todos addObject:x];
        }
        kv_indice_liberar(e, n);
        dispatch_async(dispatch_get_main_queue(), ^{ [yo indice:raiz todos:todos de:f]; });
    });
}

- (void)indice:(NSArray *)raiz todos:(NSArray<KVNodo *> *)todos de:(KVFichero *)f {
    if (_f != f) return;
    _raiz = raiz;
    _nodos = todos;
    _yo = YES;
    [_indice reloadData];
    for (KVNodo *x in todos) if (x->abierto && x->hijos) [_indice expandItem:x];
    if (raiz.count == 1) [_indice expandItem:raiz[0]];
    [_marcas reloadData];
    _yo = NO;
    [self vacio];
    [self paginaCambiada];
}

- (NSInteger)outlineView:(NSOutlineView *)o numberOfChildrenOfItem:(KVNodo *)x { (void)o; return (NSInteger)(x ? x->hijos : _raiz).count; }
- (id)outlineView:(NSOutlineView *)o child:(NSInteger)i ofItem:(KVNodo *)x { (void)o; return (x ? x->hijos : _raiz)[(NSUInteger)i]; }
- (BOOL)outlineView:(NSOutlineView *)o isItemExpandable:(KVNodo *)x { (void)o; return x->hijos.count > 0; }
- (NSView *)outlineView:(NSOutlineView *)o viewForTableColumn:(NSTableColumn *)col item:(KVNodo *)x {
    (void)col;
    return [self entradaEn:o titulo:x->titulo pagina:x->destino.pagina];
}

- (NSView *)entradaEn:(NSTableView *)o titulo:(NSString *)titulo pagina:(int)pagina {
    NSTableCellView *c = [o makeViewWithIdentifier:@"entrada" owner:nil];
    if (!c) {
        c = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0, 0, 100, 24)];
        c.identifier = @"entrada";
        NSTextField *t = [NSTextField labelWithString:@""], *p = [NSTextField labelWithString:@""];
        t.lineBreakMode = NSLineBreakByTruncatingTail;
        t.translatesAutoresizingMaskIntoConstraints = p.translatesAutoresizingMaskIntoConstraints = NO;
        [t setContentCompressionResistancePriority:100 forOrientation:NSLayoutConstraintOrientationHorizontal];
        [t setContentHuggingPriority:100 forOrientation:NSLayoutConstraintOrientationHorizontal];
        p.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
        p.textColor = NSColor.tertiaryLabelColor;
        p.identifier = @"numero";
        [c addSubview:t];
        [c addSubview:p];
        c.textField = t;
        [NSLayoutConstraint activateConstraints:@[
            [t.leadingAnchor constraintEqualToAnchor:c.leadingAnchor constant:2], [t.centerYAnchor constraintEqualToAnchor:c.centerYAnchor],
            [p.leadingAnchor constraintEqualToAnchor:t.trailingAnchor constant:6], [p.trailingAnchor constraintEqualToAnchor:c.trailingAnchor constant:-4],
            [p.firstBaselineAnchor constraintEqualToAnchor:t.firstBaselineAnchor]]];
    }
    c.textField.stringValue = titulo;
    c.toolTip = titulo;
    NSTextField *p = c.subviews.lastObject;
    p.stringValue = pagina >= 0 ? [_f etiqueta:pagina] ?: @(pagina + 1).stringValue : @"";
    return c;
}

/* El último apartado del índice que empieza en esa página o antes. */
- (KVNodo *)capitulo:(int)p {
    KVNodo *m = nil;
    for (KVNodo *x in _nodos)
        if (x->destino.pagina >= 0 && x->destino.pagina <= p && (!m || x->destino.pagina >= m->destino.pagina)) m = x;
    return m;
}

/* ---------- marcadores ---------- */

- (void)crearMarcas {
    _marcas = [[KVTablaMarcas alloc] initWithFrame:self.view.bounds];
    _marcas.accessibilityLabel = L(@"Marcadores");
    _marcas.rowHeight = 24;
    NSMenu *m = [NSMenu new];
    [m addItemWithTitle:L(@"Quitar marcador") action:@selector(delete:) keyEquivalent:@""].target = self;
    _marcas.menu = m;
    _yo = YES;
    _rolloMarcas = [self rollo:_marcas];
    [_marcas reloadData];
    _yo = NO;
}

/* Las de más allá del final se conservan: un documento que se está regenerando puede encoger un momento. */
- (NSInteger)numeroMarcas { return (NSInteger)[_marcadores countOfIndexesInRange:NSMakeRange(0, (NSUInteger)MAX(_f.paginas, 0))]; }

- (int)marca:(NSInteger)fila {
    NSUInteger p = _marcadores.firstIndex;
    while (fila-- > 0 && p != NSNotFound) p = [_marcadores indexGreaterThanIndex:p];
    return p == NSNotFound ? -1 : (int)p;
}

- (void)setMarcadores:(NSIndexSet *)m {
    NSMutableIndexSet *distintas = [_marcadores mutableCopy] ?: [NSMutableIndexSet new];
    for (NSUInteger p = m.firstIndex; p != NSNotFound; p = [m indexGreaterThanIndex:p]) {
        if ([distintas containsIndex:p]) [distintas removeIndex:p];
        else [distintas addIndex:p];
    }
    _marcadores = [m copy];
    [distintas removeIndexesInRange:NSMakeRange((NSUInteger)_mini.numberOfRows, NSNotFound - 1 - (NSUInteger)_mini.numberOfRows)];
    _yo = YES;
    [_marcas reloadData];
    if (distintas.count) [_mini reloadDataForRowIndexes:distintas columnIndexes:[NSIndexSet indexSetWithIndex:0]];
    _yo = NO;
    if (!_visible) return;
    [self vacio];
    [self paginaCambiada];
}

- (void)delete:(id)s {
    NSInteger i = [s isKindOfClass:NSMenuItem.class] ? _marcas.clickedRow : _marcas.selectedRow;
    if (i >= 0 && _alQuitar) _alQuitar([self marca:i]);
}

/* ---------- selección en los dos sentidos ---------- */

- (void)tableViewSelectionDidChange:(NSNotification *)n {
    BOOL marca = n.object == _marcas;
    NSInteger i = marca ? (_marcas.selectedRow >= 0 ? [self marca:_marcas.selectedRow] : -1) : _mini.selectedRow;
    if (!_yo && i >= 0 && i != _visor.pagina) [_visor irAPagina:(int)i];
}

- (void)outlineViewSelectionDidChange:(NSNotification *)n {
    (void)n;
    KVNodo *x = _indice.selectedRow >= 0 ? [_indice itemAtRow:_indice.selectedRow] : nil;
    if (_yo || !x || x->destino.pagina < 0) return;
    kv_destino d = x->destino;
    d.zoom = 0; /* el índice no cambia el zoom que se haya elegido */
    [_visor irA:&d];
}

- (void)paginaCambiada {
    if (!_visible || !_visor.vista) return;
    if (_mini && _giro != kv_vista_giro_actual(_visor.vista)) {
        _giro = kv_vista_giro_actual(_visor.vista);
        [self altura];
        _yo = YES;
        [_mini reloadData];
        _yo = NO;
    }
    int p = _visor.pagina;
    if (_pestana == KVMiniaturas && _mini && _mini.selectedRow != p && p < _mini.numberOfRows) {
        _yo = YES;
        [_mini selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)p] byExtendingSelection:NO];
        [_mini scrollRowToVisible:p];
        _yo = NO;
    } else if (_pestana == KVMarcadores && _marcas) {
        _yo = YES;
        if ([_marcadores containsIndex:(NSUInteger)p]) {
            NSUInteger f = [_marcadores countOfIndexesInRange:NSMakeRange(0, (NSUInteger)p)];
            [_marcas selectRowIndexes:[NSIndexSet indexSetWithIndex:f] byExtendingSelection:NO];
            [_marcas scrollRowToVisible:(NSInteger)f];
        } else {
            [_marcas deselectAll:nil];
        }
        _yo = NO;
    } else if (_pestana == KVIndice && _nodos.count) {
        KVNodo *sel = _indice.selectedRow >= 0 ? [_indice itemAtRow:_indice.selectedRow] : nil;
        if (sel && sel->destino.pagina == p) return; /* la que se acaba de pulsar */
        KVNodo *m = [self capitulo:p];
        NSInteger f = -1;
        while (m && (f = [_indice rowForItem:m]) < 0) { /* plegado: el padre, que va antes */
            KVNodo *padre = nil;
            for (KVNodo *x in _nodos) if (x->orden < m->orden && [x->hijos containsObject:m]) padre = x;
            m = padre;
        }
        _yo = YES;
        if (f >= 0) {
            [_indice selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)f] byExtendingSelection:NO];
            [_indice scrollRowToVisible:f];
        } else {
            [_indice deselectAll:nil];
        }
        _yo = NO;
    }
}

@end
