/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVExtras.h"
#import "KVEstilo.h"

@implementation KVTabla
- (void)keyDown:(NSEvent *)e {
    unichar c = KVTecla(e);
    BOOL borrar = c == NSDeleteCharacter || c == NSDeleteFunctionKey || c == NSBackspaceCharacter;
    if (self.selectedRow >= 0 && _alPulsar && (borrar || c == '\r' || c == 3)) _alPulsar(self.selectedRow, borrar);
    else [super keyDown:e];
}
@end

NSScrollView *KVRollo(NSTableView *t) {
    NSScrollView *s = [[NSScrollView alloc] initWithFrame:t.frame];
    s.documentView = t;
    s.drawsBackground = NO;
    s.hasVerticalScroller = YES;
    s.autohidesScrollers = YES;
    s.translatesAutoresizingMaskIntoConstraints = NO;
    t.headerView = nil;
    t.backgroundColor = NSColor.clearColor;
    t.style = NSTableViewStyleSourceList;
    t.allowsEmptySelection = YES;
    NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:@"c"];
    c.resizingMask = NSTableColumnAutoresizingMask;
    c.width = t.bounds.size.width - 20;
    [t addTableColumn:c];
    t.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    return s;
}

/* `v` dentro de una fila, a lo ancho y en medio. */
static NSView *enFila(NSView *v, double izquierda) {
    NSView *f = [NSView new];
    v.translatesAutoresizingMaskIntoConstraints = NO;
    [f addSubview:v];
    [NSLayoutConstraint activateConstraints:@[
        [v.leadingAnchor constraintEqualToAnchor:f.leadingAnchor constant:izquierda], [v.trailingAnchor constraintLessThanOrEqualToAnchor:f.trailingAnchor constant:-4],
        [v.centerYAnchor constraintEqualToAnchor:f.centerYAnchor]]];
    return f;
}

/* ---------- capas ---------- */

int KVCuantasCapas(KVFichero *f) {
    kv_capa *v;
    int n = kv_doc_capas(f.doc, &v);
    kv_capas_liberar(v, n);
    return n;
}

void KVLlevarCapas(KVFichero *de, KVFichero *a) {
    kv_capa *v;
    int n = kv_doc_capas(de.doc, &v);
    if (n > 0) KVCuantasCapas(a);
    for (int si = 1; si >= 0; si--) /* encender una apaga las de su grupo: las apagadas, después */
        for (int i = 0; i < n; i++)
            if (v[i].id && v[i].encendida == (si == 1) && !v[i].bloqueada) kv_doc_capa_poner(a.doc, v[i].id, v[i].encendida);
    kv_capas_liberar(v, n);
}

@implementation KVCapas {
    KVFichero *_f;
    void (^_al)(void);
    KVTabla *_t;
    kv_capa *_v;
    int _n;
}

- (instancetype)initDe:(KVFichero *)f alCambiar:(void (^)(void))al {
    if (!(self = [super init])) return nil;
    _f = f;
    _al = [al copy];
    _n = kv_doc_capas(f.doc, &_v);
    _t = [[KVTabla alloc] initWithFrame:NSMakeRect(0, 0, 280, 400)];
    _t.accessibilityLabel = L(@"Capas");
    _t.rowHeight = 28;
    _vista = KVRollo(_t);
    _t.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    _t.dataSource = self;
    _t.delegate = self;
    [_t reloadData];
    return self;
}

- (void)dealloc { kv_capas_liberar(_v, _n); }

- (NSInteger)numberOfRowsInTableView:(NSTableView *)t { return _n + 1; }
- (BOOL)tableView:(NSTableView *)t shouldSelectRow:(NSInteger)i { return NO; }

- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)c row:(NSInteger)i {
    __weak KVCapas *yo = self;
    if (i == _n) return enFila([KVBoton titulo:L(@"Dejarlas como estaban") simbolo:nil al:^{ [yo reponer]; }], 0);
    const kv_capa *x = &_v[i];
    NSString *n = x->nombre[0] ? @(x->nombre) : nil;
    n = n ?: L(@"Sin nombre");
    double de = 14 * MIN(x->nivel, 6);
    if (!x->id) return enFila(KVRotulo(n, 11.5, TonoTextoSuave, YES), de);
    NSButton *b = [NSButton checkboxWithTitle:n target:self action:@selector(cambiar:)];
    b.state = x->encendida;
    b.enabled = !x->bloqueada;
    b.tag = x->id;
    b.toolTip = n;
    b.lineBreakMode = NSLineBreakByTruncatingTail;
    [b setContentCompressionResistancePriority:400 forOrientation:NSLayoutConstraintOrientationHorizontal];
    return enFila(b, de);
}

- (void)cambiar:(NSButton *)b { [self poner:(int)b.tag en:b.state == NSControlStateValueOn]; }
- (void)poner:(int)ident en:(BOOL)si {
    kv_doc_capa_poner(_f.doc, ident, si);
    [self cambio];
}
- (void)reponer {
    kv_doc_capas_reponer(_f.doc);
    [self cambio];
}
- (void)cambio {
    kv_capas_liberar(_v, _n);
    _n = kv_doc_capas(_f.doc, &_v); /* encender una puede apagar otras */
    dispatch_async(dispatch_get_main_queue(), ^{ [self->_t reloadData]; }); /* no debajo de la casilla que se está pulsando */
    _al();
}
@end

/* ---------- adjuntos ---------- */

@implementation KVAdjunto

static const int64_t TOPE = 1ll << 30; /* uno que dice ser pequeño puede descomprimirse en algo enorme */

+ (NSArray<KVAdjunto *> *)de:(KVFichero *)f pagina:(int)p {
    kv_adjunto *v;
    int n = kv_doc_adjuntos(f.doc, p, &v);
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < n; i++) {
        KVAdjunto *a = [KVAdjunto new];
        a->_ident = v[i].id;
        a->_nombre = @(v[i].nombre) ?: @"adjunto";
        a->_caja = v[i].caja;
        NSMutableArray *d = [NSMutableArray new];
        NSString *s = v[i].descripcion ? @(v[i].descripcion) : nil;
        if (s.length && ![s isEqual:a->_nombre]) [d addObject:s];
        if (v[i].tam >= 0) [d addObject:[NSByteCountFormatter stringFromByteCount:v[i].tam countStyle:NSByteCountFormatterCountStyleFile]];
        a->_detalle = [d componentsJoinedByString:@" · "];
        [r addObject:a];
    }
    kv_adjuntos_liberar(v, n);
    return r;
}

- (void)guardarDe:(KVFichero *)f junto:(NSWindow *)w listo:(void (^)(NSString *))listo {
    NSSavePanel *p = [NSSavePanel savePanel];
    p.nameFieldStringValue = _nombre;
    p.extensionHidden = NO;
    p.canSelectHiddenExtension = NO;
    [p beginSheetModalForWindow:w completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK && p.URL) [self escribirDe:f en:p.URL listo:listo];
    }];
}

/* Aparte, y a su sitio cuando está entero: si algo falla, lo que hubiera con ese nombre sigue como estaba. */
- (void)escribirDe:(KVFichero *)f en:(NSURL *)u listo:(void (^)(NSString *))listo {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSFileManager *m = NSFileManager.defaultManager;
        NSURL *sitio = [m URLForDirectory:NSItemReplacementDirectory inDomain:NSUserDomainMask appropriateForURL:u create:YES error:NULL];
        NSURL *t = [sitio URLByAppendingPathComponent:u.lastPathComponent isDirectory:NO];
        int fd = t ? open(t.fileSystemRepresentation, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644) : -1;
        int64_t n = 0;
        kv_err e = fd >= 0 ? kv_doc_adjunto_guardar(f.doc, self->_ident, fd, TOPE, &n) : KV_E_FICHERO;
        if (fd >= 0 && close(fd) != 0 && e == KV_OK) e = KV_E_FICHERO;
        if (e == KV_OK) {
            /* viene de un PDF cualquiera: que el sistema avise antes de ejecutarlo */
            [t setResourceValue:@{(__bridge NSString *)kLSQuarantineTypeKey: (__bridge NSString *)kLSQuarantineTypeOtherAttachment} forKey:NSURLQuarantinePropertiesKey error:NULL];
            if (![m replaceItemAtURL:u withItemAtURL:t backupItemName:nil options:NSFileManagerItemReplacementUsingNewMetadataOnly resultingItemURL:NULL error:NULL]) e = KV_E_FICHERO;
        }
        if (sitio) [m removeItemAtURL:sitio error:NULL];
        NSString *s = e == KV_OK ? L(@"Adjunto guardado") : n >= TOPE ? L(@"El adjunto ocupa más de 1 GB y no se ha guardado.")
                    : e == KV_E_CAMBIADO ? L(@"El fichero ha cambiado en el disco")
                    : e == KV_E_FORMATO ? L(@"El adjunto está dañado y no se puede leer.") : L(@"No se ha podido guardar el adjunto en ese sitio.");
        dispatch_async(dispatch_get_main_queue(), ^{ listo(s); });
    });
}
@end

@implementation KVAdjuntos {
    NSArray<KVAdjunto *> *_v;
    void (^_al)(KVAdjunto *);
}

- (instancetype)initCon:(NSArray<KVAdjunto *> *)v alPulsar:(void (^)(KVAdjunto *))al {
    if (!(self = [super init])) return nil;
    _v = v;
    _al = [al copy];
    KVTabla *t = [[KVTabla alloc] initWithFrame:NSMakeRect(0, 0, 280, 400)];
    t.accessibilityLabel = L(@"Adjuntos");
    t.rowHeight = 46;
    _vista = KVRollo(t);
    t.dataSource = self;
    t.delegate = self;
    t.target = self;
    t.action = @selector(pulsado:);
    __weak KVAdjuntos *yo = self;
    t.alPulsar = ^(NSInteger i, BOOL borrar) { if (!borrar) [yo pulsar:i]; };
    [t reloadData];
    return self;
}

- (void)pulsado:(NSTableView *)t { [self pulsar:t.clickedRow]; [t deselectAll:nil]; }
- (void)pulsar:(NSInteger)i { if (i > 0 && i <= (NSInteger)_v.count) _al(_v[(NSUInteger)i - 1]); }

/* La primera fila dice para qué es la lista. */
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t { return (NSInteger)_v.count + 1; }
- (BOOL)tableView:(NSTableView *)t shouldSelectRow:(NSInteger)i { return i > 0; }
- (CGFloat)tableView:(NSTableView *)t heightOfRow:(NSInteger)i { return i ? 46 : 26; }
- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)c row:(NSInteger)i {
    if (!i) return enFila(KVRotulo(L(@"Pulsa uno para guardarlo"), 11.5, TonoTextoSuave, YES), 0);
    KVAdjunto *a = _v[(NSUInteger)i - 1];
    NSTextField *n = KVRotulo(a.nombre, 13, TonoTexto, NO), *d = KVRotulo(a.detalle, 11.5, TonoTextoSuave, NO);
    n.lineBreakMode = NSLineBreakByTruncatingMiddle;
    d.lineBreakMode = NSLineBreakByTruncatingTail;
    for (NSView *x in @[n, d]) [x setContentCompressionResistancePriority:400 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *dos = [NSStackView stackViewWithViews:a.detalle.length ? @[n, d] : @[n]];
    dos.orientation = NSUserInterfaceLayoutOrientationVertical;
    dos.alignment = NSLayoutAttributeLeading;
    dos.spacing = 1;
    NSImageView *im = [NSImageView imageViewWithImage:KVSimbolo(@"paperclip", nil, 14)];
    im.contentTintColor = KVTono(TonoTextoSuave);
    NSStackView *f = [NSStackView stackViewWithViews:@[im, dos]];
    f.toolTip = a.nombre;
    return enFila(f, 0);
}
@end
