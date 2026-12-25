/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVAcerca.h"
#import "KVEstilo.h"

NSString *const KVCodigo = @"https://github.com/Kripta-Studios/KriptaView";

@interface KVPapelLiso : NSView @end
@implementation KVPapelLiso
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)r { [KVTono(TonoSuperficie) setFill]; NSRectFill(r); }
@end

static NSWindow *nueva(NSString *titulo, NSString *ident, double w, double h) {
    NSWindow *v = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, w, h)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:YES];
    v.releasedWhenClosed = NO;
    v.title = titulo;
    v.identifier = ident;
    v.restorable = NO;
    v.tabbingMode = NSWindowTabbingModeDisallowed;
    v.titlebarAppearsTransparent = YES;
    v.backgroundColor = KVTono(TonoSuperficie);
    v.minSize = NSMakeSize(360, 300);
    [v center];
    return v;
}

static void sacar(NSWindow *v) {
    if (KVEnPrueba()) [v orderBack:nil];
    else [v makeKeyAndOrderFront:nil];
}

static NSScrollView *rollo(NSView *dentro) {
    NSScrollView *s = [NSScrollView new];
    s.hasVerticalScroller = YES;
    s.drawsBackground = NO;
    s.documentView = dentro;
    return s;
}

/* Una columna que se desplaza, tan ancha como la ventana. */
static NSScrollView *columna(NSStackView *p) {
    KVPapelLiso *f = [KVPapelLiso new];
    f.translatesAutoresizingMaskIntoConstraints = p.translatesAutoresizingMaskIntoConstraints = NO;
    p.orientation = NSUserInterfaceLayoutOrientationVertical;
    p.alignment = NSLayoutAttributeLeading;
    p.edgeInsets = NSEdgeInsetsMake(12, 28, 28, 28);
    [f addSubview:p];
    NSScrollView *s = rollo(f);
    [NSLayoutConstraint activateConstraints:@[
        [p.leadingAnchor constraintEqualToAnchor:f.leadingAnchor], [p.trailingAnchor constraintEqualToAnchor:f.trailingAnchor],
        [p.topAnchor constraintEqualToAnchor:f.topAnchor], [p.bottomAnchor constraintEqualToAnchor:f.bottomAnchor],
        [f.widthAnchor constraintEqualToAnchor:s.contentView.widthAnchor], [f.topAnchor constraintEqualToAnchor:s.contentView.topAnchor], [f.leadingAnchor constraintEqualToAnchor:s.contentView.leadingAnchor]]];
    return s;
}

/* ---------- acerca de ---------- */

@interface KVAcerca : NSViewController @end
@implementation KVAcerca {
    NSView *_resumen;
}

- (void)loadView { self.view = [[KVPapelLiso alloc] initWithFrame:NSMakeRect(0, 0, 600, 620)]; }

- (void)viewDidLoad {
    [super viewDidLoad];
    __weak KVAcerca *yo = self;
    NSImageView *ico = [NSImageView imageViewWithImage:[NSImage imageNamed:NSImageNameApplicationIcon]];
    [ico.widthAnchor constraintEqualToConstant:72].active = [ico.heightAnchor constraintEqualToConstant:72].active = YES;
    NSTextField *n = KVRotulo(@"KriptaView", 24, TonoTexto, NO);
    NSTextField *v = KVRotulo([NSString stringWithFormat:L(@"Versión %@"), NSBundle.mainBundle.infoDictionary[@"CFBundleShortVersionString"]], 14, TonoTextoSuave, NO);
    v.selectable = YES;
    NSTextField *l = [NSTextField wrappingLabelWithString:L(@"© 2026 Kripta Studios. Software libre con la licencia GNU Affero General Public License, versión 3 (AGPL-3.0-only): se puede usar, estudiar, compartir y cambiar. Se ofrece sin garantía.")];
    l.font = [NSFont systemFontOfSize:13];
    l.textColor = KVTono(TonoTexto);
    NSTextField *g = [NSTextField wrappingLabelWithString:L(@"Nombres y logotipos. El código es libre bajo la AGPL-3.0: se puede usar, modificar y redistribuir según esa licencia. La licencia no concede derechos sobre los nombres «Kripta Studios», «KriptaPDF» y «KriptaView» ni sobre sus logotipos e iconos (AGPL-3.0, sección 7, apartado e). Las versiones modificadas deben usar otro nombre y no presentarse como oficiales. Sí se puede, y se agradece, decir que un proyecto deriva de KriptaPDF o es compatible con él, y hay que conservar los avisos de autoría. Los nombres y el código de terceros son de sus autores.")];
    g.font = [NSFont systemFontOfSize:12];
    g.textColor = KVTono(TonoTextoSuave);
    KVBoton *c = [KVBoton titulo:L(@"Código fuente") simbolo:nil al:^{ [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:KVCodigo]]; }];
    c.toolTip = KVCodigo;
    NSStackView *p = [NSStackView stackViewWithViews:@[ico, n, v, l, g, c, KVRotulo(L(@"Licencia y avisos de terceros"), 12, TonoTextoSuave, YES)]];
    p.spacing = 8;
    [p setCustomSpacing:2 afterView:n];
    for (NSView *x in @[l, g]) [x.trailingAnchor constraintLessThanOrEqualToAnchor:p.trailingAnchor constant:-28].active = YES;
    NSURL *carpeta = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"licencias"];
    NSArray *f = [NSFileManager.defaultManager contentsOfDirectoryAtURL:carpeta includingPropertiesForKeys:nil options:NSDirectoryEnumerationSkipsHiddenFiles error:NULL];
    f = [f sortedArrayUsingComparator:^NSComparisonResult(NSURL *a, NSURL *b) { return [a.lastPathComponent localizedStandardCompare:b.lastPathComponent]; }];
    for (NSURL *u in f) {
        NSString *s = u.lastPathComponent.stringByDeletingPathExtension; /* «2_LICENSE» */
        s = [[s substringFromIndex:[s rangeOfString:@"_"].location + 1] stringByReplacingOccurrencesOfString:@"_" withString:@" "];
        KVBoton *b = [KVBoton titulo:s simbolo:nil al:^{ [yo leer:u titulo:s]; }];
        b.tinta = TonoTexto;
        [p addArrangedSubview:b];
        [p setCustomSpacing:0 afterView:b];
    }
    [self poner:_resumen = columna(p)];
}

- (void)poner:(NSView *)v {
    for (NSView *x in self.view.subviews.copy) [x removeFromSuperview];
    v.frame = self.view.bounds;
    v.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [self.view addSubview:v];
}

- (void)leer:(NSURL *)u titulo:(NSString *)s {
    NSData *d = [NSData dataWithContentsOfURL:u];
    NSString *t = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] ?: [[NSString alloc] initWithData:d encoding:NSISOLatin1StringEncoding];
    NSScrollView *r = [NSTextView scrollableTextView];
    NSTextView *x = r.documentView;
    x.editable = NO;
    x.string = t ?: @"";
    x.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    x.textColor = KVTono(TonoTexto);
    x.drawsBackground = r.drawsBackground = NO;
    x.textContainerInset = NSMakeSize(20, 8);
    x.accessibilityLabel = s;
    __weak KVAcerca *yo = self;
    KVBoton *a = [KVBoton icono:@"chevron.left" texto:L(@"Atrás") al:^{ [yo volver]; }];
    a.keyEquivalent = @"\e";
    NSTextField *n = KVRotulo(s, 16, TonoTexto, NO);
    NSView *todo = [NSView new];
    r.translatesAutoresizingMaskIntoConstraints = n.translatesAutoresizingMaskIntoConstraints = NO;
    for (NSView *z in @[a, n, r]) [todo addSubview:z];
    [NSLayoutConstraint activateConstraints:@[
        [a.leadingAnchor constraintEqualToAnchor:todo.leadingAnchor constant:14], [a.topAnchor constraintEqualToAnchor:todo.topAnchor constant:4],
        [n.leadingAnchor constraintEqualToAnchor:a.trailingAnchor constant:6], [n.centerYAnchor constraintEqualToAnchor:a.centerYAnchor],
        [r.topAnchor constraintEqualToAnchor:a.bottomAnchor constant:6], [r.bottomAnchor constraintEqualToAnchor:todo.bottomAnchor],
        [r.leadingAnchor constraintEqualToAnchor:todo.leadingAnchor], [r.trailingAnchor constraintEqualToAnchor:todo.trailingAnchor]]];
    [self poner:todo];
    [self.view.window makeFirstResponder:x];
}

- (void)volver { [self poner:_resumen]; }
@end

void KVEnsenarAcerca(void) {
    static NSWindow *v;
    if (!v) {
        v = nueva(L(@"Acerca de"), @"acerca", 600, 620);
        v.contentViewController = [KVAcerca new];
    }
    sacar(v);
}

/* ---------- atajos ---------- */

void KVEnsenarAtajos(void) {
    static NSWindow *v;
    if (!v) {
        NSArray *grupos = @[
            @[L(@"Moverse"),
              @"↑ ↓  j k", L(@"Desplazar un poco"),
              L(@"Espacio, ⇧Espacio"), L(@"Una pantalla abajo o arriba"),
              @"← →  p n", L(@"Página anterior o siguiente"),
              @"⌘↑  g g", L(@"Principio del documento"),
              @"⌘↓  G", L(@"Final del documento"),
              @"⌥⌘G", L(@"Ir a la página"),
              @"⌘[  ⌘]", L(@"Atrás y adelante entre saltos")],
            @[L(@"Ver"),
              @"⌘+  ⌘−", L(@"Acercar y alejar"),
              @"⌘0", L(@"Tamaño real"),
              @"⌘9", L(@"Ajustar al ancho"),
              @"⌘8", L(@"Ajustar a la página"),
              @"⌘1  ⌘2  ⌘3", L(@"Continua, por páginas, doble"),
              @"⌘L  ⌘R", L(@"Girar las páginas"),
              @"i", L(@"Cambiar los colores de la página"),
              @"⌥⌘S", L(@"Panel lateral"),
              @"⌃⌘F", L(@"Pantalla completa"),
              @"⇧⌘P", L(@"Presentación")],
            @[L(@"Documento"),
              @"⌘O", L(@"Abrir otro documento"),
              @"⌥⌘0", L(@"Inicio"),
              @"⌘S  ⇧⌘S", L(@"Guardar, guardar una copia"),
              @"⌘F  /", L(@"Buscar"),
              @"⌘G  ⇧⌘G", L(@"Resultado siguiente y anterior"),
              @"⌘D", L(@"Añadir o quitar marcador"),
              @"⌘I", L(@"Propiedades"),
              @"⌘P", L(@"Imprimir")],
            @[L(@"Anotar"),
              @"⇧⌘H", L(@"Resaltar"),
              @"⌘U", L(@"Subrayar"),
              @"⇧⌘X", L(@"Tachar"),
              @"⇧⌘M", L(@"Comentar o poner una nota"),
              @"⌥⌘P", L(@"Dibujar"),
              @"⌘Z  ⇧⌘Z", L(@"Deshacer y rehacer")]];
        NSStackView *p = [NSStackView new];
        p.spacing = 7;
        for (NSArray<NSString *> *g in grupos) {
            NSView *antes = p.arrangedSubviews.lastObject;
            if (antes) [p setCustomSpacing:20 afterView:antes];
            NSTextField *t = KVRotulo(g[0], 13, TonoAcento, YES);
            [p addArrangedSubview:t];
            for (NSUInteger i = 1; i + 1 < g.count; i += 2) {
                NSTextField *k = KVRotulo(g[i], 13, TonoTexto, YES), *q = KVRotulo(g[i + 1], 13, TonoTextoSuave, NO);
                [k.widthAnchor constraintEqualToConstant:150].active = YES;
                [p addArrangedSubview:[NSStackView stackViewWithViews:@[k, q]]];
            }
        }
        v = nueva(L(@"Atajos de teclado"), @"atajos", 460, 620);
        v.contentView = columna(p);
    }
    sacar(v);
}
