/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVMenus.h"
#import "KVAcerca.h"
#import "KVNotas.h"
#import "KVRecientes.h"

/* Los recientes se ponen al abrir el submenú. */
@interface KVMenuRecientes : NSObject <NSMenuDelegate>
- (void)ayuda:(id)s;
@end
enum { EN_MENU = 15 };
@implementation KVMenuRecientes
- (void)menuNeedsUpdate:(NSMenu *)m {
    [m removeAllItems];
    for (NSURL *u in [KVRecientes ultimos:EN_MENU]) {
        NSMenuItem *i = [m addItemWithTitle:u.lastPathComponent action:@selector(abrir:) keyEquivalent:@""];
        i.target = self;
        i.representedObject = u;
        i.toolTip = u.path.stringByAbbreviatingWithTildeInPath;
        NSImage *im = [NSWorkspace.sharedWorkspace iconForFile:u.path];
        im.size = NSMakeSize(16, 16);
        i.image = im;
    }
    if (m.numberOfItems) [m addItem:NSMenuItem.separatorItem];
    [m addItemWithTitle:L(@"Vaciar recientes") action:@selector(vaciar:) keyEquivalent:@""].target = self;
}
- (void)vaciar:(id)s { [KVRecientes vaciar]; }
- (void)abrir:(NSMenuItem *)i { KVAbrir(i.representedObject); }
- (void)ayuda:(id)s { [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:KVCodigo]]; }
@end

static NSMenu *menu(NSMenu *barra, NSString *t) {
    NSMenu *m = [[NSMenu alloc] initWithTitle:t];
    [barra addItemWithTitle:t action:NULL keyEquivalent:@""].submenu = m;
    return m;
}

static NSMenuItem *cosa(NSMenu *m, NSString *t, SEL a, NSString *k, NSEventModifierFlags f) {
    NSMenuItem *i = [m addItemWithTitle:t action:a keyEquivalent:k];
    if (k.length) i.keyEquivalentModifierMask = f;
    return i;
}

static void raya(NSMenu *m) { [m addItem:NSMenuItem.separatorItem]; }

enum : NSUInteger {
    CMD = NSEventModifierFlagCommand, MAY = NSEventModifierFlagShift | CMD, OPC = NSEventModifierFlagOption | CMD, CTL = NSEventModifierFlagControl | CMD
};

static void opciones(NSMenu *m, NSArray<NSString *> *t, SEL a) {
    for (NSUInteger k = 0; k < t.count; k++) cosa(m, t[k], a, @"", 0).tag = (NSInteger)k;
}

void KVMenusDeColor(NSMenu *m) {
    NSMenu *p = menu(m, L(@"Colores de la página"));
    opciones(p, @[L(@"Original"), L(@"Sepia"), L(@"Gris"), L(@"Invertir")], @selector(ponerTema:));
    cosa(p, L(@"Otro…"), @selector(otroFondo:), @"", 0);
    opciones(menu(m, L(@"Aspecto")), @[L(@"Sistema"), L(@"Claro"), L(@"Oscuro")], @selector(ponerAspecto:));
}

static void menuAnotar(NSMenu *barra) {
    NSMenu *m = menu(barra, L(@"Anotar"));
    KVNotasColores(m, @"h");
    raya(m);
    cosa(m, L(@"Subrayar"), @selector(subrayar:), @"u", CMD);
    cosa(m, L(@"Tachar"), @selector(tachar:), @"x", MAY);
    cosa(m, L(@"Comentar"), @selector(comentar:), @"m", MAY);
    raya(m);
    cosa(m, L(@"Dibujar"), @selector(dibujar:), @"p", OPC);
}

void KVPonerMenus(void) {
    static KVMenuRecientes *recientes;
    recientes = [KVMenuRecientes new];
    NSString *nombre = @"KriptaView";
    NSMenu *b = [NSMenu new], *m = menu(b, nombre);
    cosa(m, [NSString stringWithFormat:L(@"Acerca de %@"), nombre], @selector(acercaDe:), @"", 0);
    raya(m);
    NSApp.servicesMenu = [NSMenu new];
    [m addItemWithTitle:L(@"Servicios") action:NULL keyEquivalent:@""].submenu = NSApp.servicesMenu;
    raya(m);
    cosa(m, [NSString stringWithFormat:L(@"Ocultar %@"), nombre], @selector(hide:), @"h", CMD);
    cosa(m, L(@"Ocultar otros"), @selector(hideOtherApplications:), @"h", OPC);
    cosa(m, L(@"Mostrar todo"), @selector(unhideAllApplications:), @"", 0);
    raya(m);
    cosa(m, [NSString stringWithFormat:L(@"Salir de %@"), nombre], @selector(terminate:), @"q", CMD);

    m = menu(b, L(@"Archivo"));
    cosa(m, L(@"Inicio"), @selector(inicio:), @"0", OPC);
    cosa(m, L(@"Abrir…"), @selector(openDocument:), @"o", CMD);
    NSMenu *r = [[NSMenu alloc] initWithTitle:L(@"Abrir recientes")];
    r.delegate = recientes;
    [m addItemWithTitle:r.title action:NULL keyEquivalent:@""].submenu = r;
    raya(m);
    cosa(m, L(@"Cerrar"), @selector(performClose:), @"w", CMD);
    cosa(m, L(@"Guardar"), @selector(saveDocument:), @"s", CMD);
    cosa(m, L(@"Guardar una copia…"), @selector(saveDocumentAs:), @"s", MAY);
    cosa(m, L(@"Volver a lo guardado"), @selector(revertDocumentToSaved:), @"", 0);
    raya(m);
    cosa(m, L(@"Compartir…"), @selector(compartir:), @"", 0);
    cosa(m, L(@"Mostrar en el Finder"), @selector(enFinder:), @"", 0);
    cosa(m, L(@"Propiedades"), @selector(propiedades:), @"i", CMD);
    raya(m);
    cosa(m, L(@"Ajustar página…"), @selector(runPageLayout:), @"p", CMD | NSEventModifierFlagShift | NSEventModifierFlagOption);
    cosa(m, L(@"Imprimir…"), @selector(printDocument:), @"p", CMD);

    m = menu(b, L(@"Edición"));
    cosa(m, L(@"Deshacer"), @selector(undo:), @"z", CMD);
    cosa(m, L(@"Rehacer"), @selector(redo:), @"z", MAY);
    raya(m);
    cosa(m, L(@"Cortar"), @selector(cut:), @"x", CMD);
    cosa(m, L(@"Copiar"), @selector(copy:), @"c", CMD);
    cosa(m, L(@"Pegar"), @selector(paste:), @"v", CMD);
    cosa(m, L(@"Seleccionar todo"), @selector(selectAll:), @"a", CMD);
    raya(m);
    cosa(m, L(@"Buscar…"), @selector(buscar:), @"f", CMD);
    cosa(m, L(@"Buscar siguiente"), @selector(buscarSiguiente:), @"g", CMD);
    cosa(m, L(@"Buscar anterior"), @selector(buscarAnterior:), @"g", MAY);
    cosa(m, L(@"Usar selección para buscar"), @selector(usarSeleccion:), @"e", CMD);

    m = menu(b, L(@"Visualización"));
    cosa(m, L(@"Ampliar"), @selector(zoomMas:), @"+", CMD);
    NSMenuItem *i = cosa(m, L(@"Ampliar"), @selector(zoomMas:), @"=", CMD); /* sin ⇧ en los teclados que lo piden */
    i.hidden = YES;
    i.allowsKeyEquivalentWhenHidden = YES;
    cosa(m, L(@"Reducir"), @selector(zoomMenos:), @"-", CMD);
    cosa(m, L(@"Tamaño real"), @selector(zoomReal:), @"0", CMD);
    cosa(m, L(@"Ajustar al ancho"), @selector(ajustarAncho:), @"9", CMD);
    cosa(m, L(@"Ajustar a la página"), @selector(ajustarPagina:), @"8", CMD);
    raya(m);
    cosa(m, L(@"Continua"), @selector(modoContinuo:), @"1", CMD);
    cosa(m, L(@"Por páginas"), @selector(modoPagina:), @"2", CMD);
    cosa(m, L(@"Doble"), @selector(dosPaginas:), @"3", CMD);
    cosa(m, L(@"Primera página sola"), @selector(portada:), @"", 0);
    cosa(m, L(@"Ajustes de lectura…"), @selector(ajustes:), @"", 0);
    raya(m);
    KVMenusDeColor(m);
    raya(m);
    cosa(m, L(@"Girar a la izquierda"), @selector(girarIzquierda:), @"l", CMD);
    cosa(m, L(@"Girar a la derecha"), @selector(girarDerecha:), @"r", CMD);
    raya(m);
    cosa(m, L(@"Mostrar u ocultar la barra lateral"), @selector(toggleSidebar:), @"s", OPC);
    cosa(m, L(@"Páginas"), @selector(verMiniaturas:), @"2", OPC);
    cosa(m, L(@"Índice"), @selector(verIndice:), @"3", OPC);
    cosa(m, L(@"Marcadores"), @selector(verMarcadores:), @"4", OPC);
    cosa(m, L(@"Capas"), @selector(verCapas:), @"5", OPC);
    cosa(m, L(@"Adjuntos"), @selector(verAdjuntos:), @"6", OPC);
    raya(m);
    cosa(m, L(@"Presentación"), @selector(presentar:), @"p", MAY);
    cosa(m, L(@"Pantalla completa"), @selector(toggleFullScreen:), @"f", CTL);

    m = menu(b, L(@"Ir"));
    unichar arr = NSUpArrowFunctionKey, aba = NSDownArrowFunctionKey;
    cosa(m, L(@"Página anterior"), @selector(paginaAnterior:), [NSString stringWithCharacters:&arr length:1], OPC);
    cosa(m, L(@"Página siguiente"), @selector(paginaSiguiente:), [NSString stringWithCharacters:&aba length:1], OPC);
    cosa(m, L(@"Primera página"), @selector(primeraPagina:), [NSString stringWithCharacters:&arr length:1], CMD);
    cosa(m, L(@"Última página"), @selector(ultimaPagina:), [NSString stringWithCharacters:&aba length:1], CMD);
    cosa(m, L(@"Ir a la página…"), @selector(pedirPagina:), @"g", OPC);
    raya(m);
    cosa(m, L(@"Atrás"), @selector(irAtras:), @"[", CMD);
    cosa(m, L(@"Adelante"), @selector(irAdelante:), @"]", CMD);
    raya(m);
    cosa(m, L(@"Añadir marcador"), @selector(marcar:), @"d", CMD);

    menuAnotar(b);

    m = menu(b, L(@"Ventana"));
    cosa(m, L(@"Minimizar"), @selector(performMiniaturize:), @"m", CMD);
    cosa(m, L(@"Zoom"), @selector(performZoom:), @"", 0);
    raya(m);
    cosa(m, L(@"Traer todo al frente"), @selector(arrangeInFront:), @"", 0);
    NSApp.windowsMenu = m;

    m = menu(b, L(@"Ayuda"));
    cosa(m, L(@"Atajos de teclado"), @selector(atajos:), @"/", CMD);
    cosa(m, [NSString stringWithFormat:L(@"Ayuda de %@"), nombre], @selector(ayuda:), @"?", CMD).target = recientes;
    NSApp.helpMenu = m;
    NSApp.mainMenu = b;
}
