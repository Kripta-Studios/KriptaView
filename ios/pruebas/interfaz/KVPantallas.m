/* SPDX-License-Identifier: AGPL-3.0-only */
/* Un paseo por todas las pantallas, en iPhone y en iPad, con una captura de cada una. Sin Archivos (eso es KVArchivos.m): cada
 * prueba arranca la aplicación con un guion de una línea que abre su propia copia del documento (documento.py). Hace falta, por
 * tanto, la aplicación compilada con KV_GUION. Si falta algo se apunta el fallo con una captura y se sigue. */
#import <UIKit/UIKit.h>
#import <XCTest/XCTest.h>

typedef NSString *T;

@interface KVPantallas : XCTestCase
@end
@implementation KVPantallas {
    XCUIApplication *_app;
    T _carpeta, _doc;
    BOOL _iPad;
}

/* ==================== Ayudas ==================== */

- (void)setUp {
    self.continueAfterFailure = YES;
    _iPad = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad;
    _carpeta = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    [NSFileManager.defaultManager createDirectoryAtPath:_carpeta withIntermediateDirectories:YES attributes:nil error:NULL];
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationPortrait;
}
- (void)tearDown {
    [_app terminate];
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationPortrait;
    [NSFileManager.defaultManager removeItemAtPath:_carpeta error:NULL];
}
/* Una copia de un PDF del repositorio, que desde el simulador se puede leer. */
- (T)copia:(T)ruta como:(T)nombre {
    T de = [[@(__FILE__) stringByDeletingLastPathComponent] stringByAppendingPathComponent:ruta], a = [_carpeta stringByAppendingPathComponent:nombre];
    NSError *e = nil;
    XCTAssert([NSFileManager.defaultManager copyItemAtPath:de toPath:a error:&e], @"%@", e);
    return a;
}
- (void)arrancar:(T)ordenes con:(NSArray<T> *)mas {
    T g = [_carpeta stringByAppendingPathComponent:@"guion.txt"];
    /* lo que se guarda entre pruebas, como al principio: que ninguna dependa de la anterior */
    T s = [@"olvida\najuste modo 0\najuste tema 0\najuste aspecto 1\najuste pestana 0\najuste pestanaLateral 0\najuste lateral 0\n" stringByAppendingString:ordenes ?: @""];
    [s writeToFile:g atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    _app = [XCUIApplication new];
    NSArray *v = [mas containsObject:@"-AppleLanguages"] ? @[] : @[@"-AppleLanguages", @"(es)", @"-AppleLocale", @"es_ES"];
    _app.launchArguments = [v arrayByAddingObjectsFromArray:mas ?: @[]];
    _app.launchEnvironment = @{@"KV_GUION_FICHERO": g};
    [_app launch];
}
- (void)abrirCon:(NSArray<T> *)mas {
    _doc = [self copia:@"documento.pdf" como:@"Mareas.pdf"];
    [self arrancar:[NSString stringWithFormat:@"primero %@\n", _doc] con:mas];
    XCTAssert([[self una:@"Mareas.pdf"] waitForExistenceWithTimeout:20], @"no se abre el documento");
    [self pausa:0.6];
}
- (void)abrir { [self abrirCon:nil]; }
- (void)pausa:(double)s { [NSThread sleepForTimeInterval:s]; }
- (void)foto:(T)n {
    [self pausa:0.4];
    XCTAttachment *a = [XCTAttachment attachmentWithScreenshot:XCUIScreen.mainScreen.screenshot];
    a.name = n;
    a.lifetime = XCTAttachmentLifetimeKeepAlways;
    [self addAttachment:a];
}
- (XCUIElement *)una:(T)s { return [[_app descendantsMatchingType:XCUIElementTypeAny] matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", s]].firstMatch; }
- (XCUIElement *)boton:(T)s { return [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@", s]].firstMatch; }
/* Un campo del formulario; con el mismo nombre está también su rótulo, que es texto de la página. */
- (XCUIElement *)campo:(T)s {
    return [[_app descendantsMatchingType:XCUIElementTypeAny] matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH %@ AND elementType != %d", s, (int)XCUIElementTypeStaticText]].firstMatch;
}
/* Lo que se ve y lo que hay, para saber por qué. */
- (void)falta:(T)s {
    [self foto:[@"FALTA " stringByAppendingString:s]];
    XCTAttachment *a = [XCTAttachment attachmentWithString:_app.debugDescription];
    a.name = [@"HAY sin " stringByAppendingString:s];
    a.lifetime = XCTAttachmentLifetimeKeepAlways;
    [self addAttachment:a];
}
- (BOOL)esta:(T)s {
    XCUIElement *e = [self una:s];
    BOOL si = [e waitForExistenceWithTimeout:5];
    if (!si) {
        [self falta:s];
        XCTFail(@"no está «%@»", s);
    }
    return si;
}
- (void)noEsta:(T)s {
    for (int i = 0; i < 20 && [self una:s].exists; i++) [self pausa:0.2];
    XCTAssertFalse([self una:s].exists, @"sigue «%@»", s);
}
- (BOOL)tocar:(XCUIElement *)e nombre:(T)s {
    if ([e waitForExistenceWithTimeout:5]) {
        if (e.hittable) [e tap];
        else [[e coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.5)] tap];
        return YES;
    }
    [self falta:s];
    XCTFail(@"no hay «%@»", s);
    return NO;
}
- (BOOL)pulsa:(T)s { return [self tocar:[self boton:s] nombre:s]; }     /* un botón */
- (BOOL)elige:(T)s { return [self tocar:[self una:s] nombre:s]; }       /* lo que sea que se llame así */
- (void)mas:(T)s {
    [self pulsa:@"Más opciones"];
    [self pausa:0.4];
    if (s) [self pulsa:s];
}
- (XCUICoordinate *)punto:(double)x y:(double)y { return [_app coordinateWithNormalizedOffset:CGVectorMake(x, y)]; }
- (void)arrastra:(double)x y:(double)y a:(double)x2 y:(double)y2 { [[self punto:x y:y] pressForDuration:0.05 thenDragToCoordinate:[self punto:x2 y:y2]]; }
/* Una hoja, arrastrándola hacia abajo desde algo suyo; un globo del iPad, tocando fuera. */
- (void)cierra:(T)suyo {
    XCUIElement *fuera = _app.otherElements[@"PopoverDismissRegion"], *e = [self una:suyo];
    if (_iPad && fuera.exists) [[self punto:0.04 y:0.55] tap];
    else if (e.exists) {
        [[e coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.5)] pressForDuration:0.05 thenDragToCoordinate:[self punto:0.5 y:0.97] withVelocity:XCUIGestureVelocityFast thenHoldForDuration:0];
    }
    [self noEsta:suyo];
}
static void enFila(id<XCUIElementSnapshot> e, CGRect con, CGRect *ultimo) {
    CGRect r = e.frame;
    if (fabs(CGRectGetMidY(r) - CGRectGetMidY(con)) < 8 && r.size.width > 0 && r.size.width < 160 && r.size.height < 80 && CGRectGetMaxX(r) > CGRectGetMaxX(*ultimo)) *ultimo = r;
    for (id<XCUIElementSnapshot> h in e.children) enFila(h, con, ultimo);
}
/* Del menú que sale al seleccionar: lo que no cabe se pide con el último botón, que lleva el nombre que quiera el sistema. */
- (void)delMenu:(T)s {
    if (!([self una:s].exists && [self una:s].hittable) && [self una:@"Copiar"].exists) {
        CGRect con = [self una:@"Copiar"].frame, u = con;
        enFila([_app snapshotWithError:NULL], con, &u);
        [[[self punto:0 y:0] coordinateWithOffset:CGVectorMake(CGRectGetMidX(u) - _app.frame.origin.x, CGRectGetMidY(u) - _app.frame.origin.y)] tap];
        [self pausa:0.7];
        [self foto:@"41 selección, más"];
    }
    [self elige:s];
}
- (void)irA:(T)n {
    XCUIElement *e = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'Página ' AND label CONTAINS ' de 24'"]].firstMatch;
    if (![self tocar:e nombre:@"número de página"]) return;
    XCUIElement *t = _app.alerts.textFields.firstMatch;
    if (![t waitForExistenceWithTimeout:5]) return XCTFail(@"no pregunta la página");
    [self pausa:0.4]; /* selecciona lo que había */
    [t typeText:n];
    [_app.alerts.buttons[@"Ir"] tap];
    [self pausa:0.8];
}
- (void)enPagina:(int)n {
    XCUIElement *e = [self boton:[NSString stringWithFormat:@"Página %d de 24", n]];
    if (![e waitForExistenceWithTimeout:5]) XCTFail(@"no se ha ido a la página %d: %@", n, [self boton:@"Página "].label);
}

/* ==================== Pantallas ==================== */

- (void)testInicio {
    [self abrir];
    [self pausa:1.8]; /* la miniatura se hace al rato de abrir */
    [self pulsa:@"Atrás"];
    [self esta:@"Mareas.pdf"];
    [self esta:@"Abrir PDF"];
    [self foto:@"01 inicio con recientes"];
    [self pulsa:@"Aspecto"];
    [self esta:@"Oscuro"];
    [self foto:@"02 inicio aspecto"];
    [self pulsa:@"Oscuro"];
    [self foto:@"03 inicio oscuro"];
    [self pulsa:@"Aspecto"];
    [self pulsa:@"Claro"];
    [self pulsa:@"Acerca de"];
    [self esta:@"Versión"];
    [self foto:@"04 acerca de"];
    [self pulsa:@"KriptaPDF"]; /* de la lista de avisos */
    [self foto:@"05 avisos"];
    [self pulsa:@"Atrás"];
    [self pulsa:@"Atrás"];
    [[[self una:@"Mareas.pdf"] coordinateWithNormalizedOffset:CGVectorMake(0.94, 0.5)] tap]; /* sus tres puntos: para VoiceOver, la fila es una sola cosa */
    [self esta:@"Quitar de recientes"];
    [self foto:@"06 menú de un reciente"];
    [self pulsa:@"Quitar de recientes"];
    [self foto:@"07 quitado"];
}

- (void)testLectura {
    [self abrir];
    [self foto:@"10 lector"];
    [self mas:nil];
    [self esta:@"Dibujar"];
    for (T s in @[@"Dibujar", @"Añadir una nota", @"Compartir", @"Imprimir", @"Capas", @"Adjuntos", @"Propiedades", @"Pantalla completa", @"Abrir otro documento"]) XCTAssert([self una:s].exists, @"en «Más» falta «%@»", s);
    [self foto:@"11 menú más"];
    [self pulsa:@"Propiedades"];
    [self esta:@"Tamaño de página"];
    [self foto:@"12 propiedades"];
    [self cierra:@"Título"];
    [self pulsa:@"Ajustes de lectura"];
    [self esta:@"Colores de la página"];
    [self foto:@"13 ajustes de lectura"];
    [self pulsa:@"Sepia"];
    [self pulsa:@"Doble"];
    [self foto:@"14 sepia y doble"];
    [self pulsa:@"Otro"];
    [self foto:@"15 color propio"];
    [self pulsa:@"Original"];
    [self pulsa:@"Continua"];
    [self cierra:@"Colores de la página"];
    [self pulsa:@"Añadir marcador"];
    [self esta:@"Quitar marcador"];
    [self irA:@"8"]; /* la etiqueta 8 es la página 10 */
    [self enPagina:10];
    [self esta:@"Volver a la página"];
    [self foto:@"16 ir y volver"];
    [self pulsa:@"Volver a la página"];
    [self enPagina:1];
    [self mas:@"Pantalla completa"];
    [self foto:@"17 pantalla completa"];
    [[self punto:0.5 y:0.6] tap];
    [self esta:@"Ajustes de lectura"];
    [self arrastra:0.5 y:0.75 a:0.5 y:0.25];
    [self foto:@"18 desplazando"];
}

- (void)testPaneles {
    [self abrir];
    [self pulsa:@"Añadir marcador"];
    [self pulsa:@"Páginas, índice y marcadores"];
    [self pausa:1];
    [self foto:@"20 miniaturas"];
    [self pulsa:@"Índice"];
    [self esta:@"Capítulo 2"];
    [self foto:@"21 índice"];
    [self elige:@"Capítulo 2"];
    [self enPagina:5];
    if (!_iPad) [self pulsa:@"Páginas, índice y marcadores"];
    [self pulsa:@"Marcadores"];
    [self foto:@"22 marcadores"];
    if (_iPad) {
        [self pulsa:@"Capas"];
        [self foto:@"23 capas"];
        [self pulsa:@"Adjuntos"];
        [self esta:@"mareas.csv"];
        [self foto:@"24 adjuntos"];
        [self pulsa:@"Páginas, índice y marcadores"];
        return;
    }
    [self cierra:@"Marcadores"];
    [self irA:@"2"];
    [self mas:@"Capas"];
    [self esta:@"Cotas"];
    [self foto:@"23 capas"];
    [self elige:@"Cotas"];
    [self cierra:@"Cotas"];
    [self foto:@"23b sin cotas"];
    [self mas:@"Adjuntos"];
    [self esta:@"mareas.csv"];
    [self foto:@"24 adjuntos"];
    [self cierra:@"mareas.csv"];
}

- (void)testBuscar {
    [self abrir];
    [self pulsa:@"Buscar"];
    XCUIElement *t = _app.textFields.firstMatch;
    XCTAssert([t waitForExistenceWithTimeout:5]);
    [t typeText:@"puerto"];
    [self pausa:1.5];
    [self foto:@"30 buscar"];
    [self pulsa:@"Resultado siguiente"];
    [self pulsa:@"Resultado siguiente"];
    XCTAssert([[self una:@"3 de "] waitForExistenceWithTimeout:5], @"no cuenta los resultados");
    [self foto:@"31 tercer resultado"];
    [self pulsa:@"Más opciones"];
    [self esta:@"Palabras enteras"];
    [self foto:@"32 opciones de búsqueda"];
    [self pulsa:@"Palabras enteras"];
    [t tap];
    [t typeText:@"xyz"];
    [self esta:@"Sin resultados"];
    [self foto:@"33 sin resultados"];
    [self pulsa:@"Cerrar"];
    [self esta:@"Ajustes de lectura"];
}

- (void)testSeleccionYNotas {
    [self abrir];
    [self irA:@"3"];
    XCUIElement *p = [_app.staticTexts matchingPredicate:[NSPredicate predicateWithFormat:@"label CONTAINS 'atracción'"]].firstMatch;
    XCTAssert([p waitForExistenceWithTimeout:6], @"el texto de la página no se lee");
    [[p coordinateWithNormalizedOffset:CGVectorMake(0.2, 0.5)] pressForDuration:0.8];
    [self esta:@"Copiar"];
    [self foto:@"40 selección"];
    [self delMenu:@"Subrayar"];
    [self esta:@"Guardar"];
    [self foto:@"42 subrayado"];
    [self elige:@"Subrayado"];
    [self esta:@"Borrar"];
    [self foto:@"43 ficha de una nota"];
    [self pulsa:@"Comentar"];
    XCUIElement *t = _app.textViews.firstMatch;
    if ([t waitForExistenceWithTimeout:5]) [t typeText:@"Con la Luna y el Sol"];
    [self foto:@"44 comentario"];
    XCTAssertGreaterThan(t.frame.size.height, 100, @"apenas cabe una línea");
    [self pulsa:@"Hecho"];
    [self mas:@"Añadir una nota"];
    [self esta:@"Toca donde quieras la nota"];
    [self foto:@"45 poner una nota"];
    [[self punto:0.75 y:0.4] tap];
    if ([t waitForExistenceWithTimeout:5]) [t typeText:@"Nota de prueba"];
    [self foto:@"46 nota nueva"];
    [self pulsa:@"Hecho"];
    [self foto:@"47 nota puesta"];
    [self pulsa:@"Atrás"];
    [self esta:@"¿Guardar los cambios?"];
    [self foto:@"48 ¿guardar?"];
    [_app.alerts.buttons[@"Guardar"] tap];
    [self esta:@"Abrir PDF"];
    unsigned long long n = [NSFileManager.defaultManager attributesOfItemAtPath:_doc error:NULL].fileSize, antes = [NSFileManager.defaultManager attributesOfItemAtPath:[[@(__FILE__) stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"documento.pdf"] error:NULL].fileSize;
    XCTAssert(n > antes, @"no se ha guardado: %llu y %llu", antes, n);
}

- (void)testDibujar {
    [self abrir];
    [self mas:@"Dibujar"];
    [self esta:@"Hecho"];
    [self arrastra:0.3 y:0.35 a:0.7 y:0.5];
    [self pulsa:@"rojo"];
    [self arrastra:0.3 y:0.5 a:0.7 y:0.35];
    [self foto:@"50 dibujar"];
    [self pulsa:@"Deshacer"];
    [self foto:@"51 deshecho"];
    [self pulsa:@"Rehacer"];
    [self pulsa:@"Hecho"];
    [self esta:@"Guardar"];
    [self foto:@"52 dibujo hecho"];
    [self pulsa:@"Guardar"];
    [self noEsta:@"Guardar"];
}

- (void)testFormulario {
    [self abrir];
    [self irA:@"1"];
    [self enPagina:3];
    [self tocar:[self campo:@"Nombre"] nombre:@"Nombre"];
    XCUIElement *t = _app.textViews.firstMatch.exists ? _app.textViews.firstMatch : _app.textFields.firstMatch;
    if ([t waitForExistenceWithTimeout:5]) [t typeText:@"Marina Costa"];
    [self foto:@"60 campo de texto"];
    [self pulsa:@"Campo siguiente"];
    [self foto:@"61 campo siguiente"];
    [self pulsa:@"Hecho"];
    [self tocar:[self campo:@"País"] nombre:@"País"];
    [self esta:@"Portugal"];
    [self foto:@"62 lista"];
    [self elige:@"Portugal"];
    [self tocar:[self campo:@"Acepto"] nombre:@"Acepto"];
    [self pausa:0.5];
    XCTAssertEqualObjects([self campo:@"Nombre"].value, @"Marina Costa");
    XCTAssertEqualObjects([self campo:@"País"].value, @"Portugal");
    [self foto:@"63 formulario relleno"];
}

- (void)testEnlacesYCompartir {
    [self abrir];
    [self elige:@"Enlace: https"];
    [self esta:@"¿Abrir el enlace?"];
    [self foto:@"70 enlace"];
    [_app.alerts.buttons[@"Cancelar"] tap];
    [self elige:@"Enlace a la página 10"];
    [self enPagina:10];
    [self mas:@"Compartir"];
    [self pausa:3];
    [self foto:@"71 compartir"];
    XCUIElement *x = _app.buttons[@"Close"].exists ? _app.buttons[@"Close"] : _app.buttons[@"Cerrar"];
    if (x.exists) [x tap];
    else [[self punto:0.5 y:0.09] tap];
    [self pausa:0.6];
    [self mas:@"Imprimir"];
    [self pausa:4];
    [self foto:@"72 imprimir"];
}

- (void)testOtrosDocumentos {
    T clave = [self copia:@"../../../nucleo/tests/datos/aes_128.pdf" como:@"Con contraseña.pdf"], firmado = [self copia:@"../../../nucleo/tests/datos/firmas/dos.pdf" como:@"Firmado.pdf"];
    T roto = [_carpeta stringByAppendingPathComponent:@"Roto.pdf"];
    [@"esto no es un PDF" writeToFile:roto atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    [self arrancar:[NSString stringWithFormat:@"abrir %@\n", clave] con:nil];
    [self esta:@"Hace falta la contraseña"];
    [self foto:@"80 contraseña"];
    [_app terminate];
    [self arrancar:[NSString stringWithFormat:@"abrir %@\n", roto] con:nil];
    [self esta:@"Abrir otro documento"];
    [self foto:@"81 no se puede abrir"];
    [_app terminate];
    [self arrancar:[NSString stringWithFormat:@"primero %@\n", firmado] con:nil];
    [self pausa:1];
    [self mas:@"Firmas digitales"];
    [self pausa:1.5];
    [self foto:@"82 firmas digitales"];
}

/* ==================== Aspecto, letra, giro e idioma ==================== */

- (void)testGiro {
    [self abrir];
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationLandscapeLeft;
    [self pausa:1.5];
    [self foto:@"90 apaisado"];
    [self pulsa:@"Ajustes de lectura"];
    [self foto:@"91 apaisado, ajustes"];
    [self cierra:@"Colores de la página"];
    [self pulsa:@"Atrás"];
    [self foto:@"92 apaisado, inicio"];
}

- (void)testLetraGrande {
    [self abrirCon:@[@"-UIPreferredContentSizeCategoryName", @"UICTContentSizeCategoryAccessibilityXL"]];
    [self foto:@"93 letra grande, lector"];
    [self pulsa:@"Ajustes de lectura"];
    [self foto:@"94 letra grande, ajustes"];
    [self cierra:@"Colores de la página"];
    [self mas:nil];
    [self foto:@"95 letra grande, menú"];
    if (![self una:@"Propiedades"].hittable) [self arrastra:0.7 y:0.6 a:0.7 y:0.2]; /* no cabe entero: se desplaza */
    [self pulsa:@"Propiedades"];
    [self esta:@"Título"];
    [self foto:@"95b letra grande, propiedades"];
    [self cierra:@"Título"];
    [self pulsa:@"Atrás"];
    [self foto:@"96 letra grande, inicio"];
}

- (void)testInglesYOscuro {
    [self abrirCon:@[@"-AppleLanguages", @"(en)", @"-aspecto", @"2"]];
    [self foto:@"97 oscuro, lector"];
    [self pulsa:@"More options"];
    [self esta:@"Print"];
    [self foto:@"98 oscuro, menú en inglés"];
    [self pulsa:@"Properties"];
    [self foto:@"99 oscuro, propiedades en inglés"];
}

/* Lo que Apple mira de accesibilidad: nombres, contraste, tamaño de lo que se toca y letra. Se apunta, no hace fallar. */
- (void)testAccesibilidad {
    SEL s = NSSelectorFromString(@"performAccessibilityAuditWithAuditTypes:issueHandler:error:");
    [self abrir];
    if (![_app respondsToSelector:s]) return;
    NSMutableArray<T> *v = [NSMutableArray new];
    __block T donde = nil;
    BOOL (^apunta)(id) = ^BOOL(id x) {
        XCUIElement *e = [x valueForKey:@"element"];
        [v addObject:[NSString stringWithFormat:@"%@ | %@ | %@ | %@", donde, [x valueForKey:@"compactDescription"], e.exists ? e.label : @"-", e.exists ? NSStringFromCGRect(e.frame) : @""]];
        return YES;
    };
    void (^mira)(T) = ^(T d) {
        donde = d;
        NSError *__autoreleasing er = nil;
        NSUInteger todo = NSUIntegerMax;
        NSError *__autoreleasing *per = &er;
        id b = apunta;
        NSInvocation *i = [NSInvocation invocationWithMethodSignature:[self->_app methodSignatureForSelector:s]];
        i.selector = s;
        [i setArgument:&todo atIndex:2];
        [i setArgument:&b atIndex:3];
        [i setArgument:&per atIndex:4];
        [i invokeWithTarget:self->_app];
    };
    mira(@"lector");
    [self pulsa:@"Ajustes de lectura"];
    [self pausa:0.8];
    mira(@"ajustes");
    [self cierra:@"Colores de la página"];
    [self pulsa:@"Atrás"];
    [self pausa:0.8];
    mira(@"inicio");
    XCTAttachment *a = [XCTAttachment attachmentWithString:[v componentsJoinedByString:@"\n"]];
    a.name = @"accesibilidad";
    a.lifetime = XCTAttachmentLifetimeKeepAlways;
    [self addAttachment:a];
    NSLog(@"ACCESIBILIDAD %lu\n%@", (unsigned long)v.count, [v componentsJoinedByString:@"\n"]);
}

/* ==================== Solo en el iPad ==================== */

- (void)testIPad {
    if (!_iPad) return;
    [self abrir];
    XCUIDevice.sharedDevice.orientation = UIDeviceOrientationLandscapeLeft;
    [self pausa:1.5];
    [_app typeKey:@"s" modifierFlags:XCUIKeyModifierCommand | XCUIKeyModifierOption]; /* el panel */
    [self pausa:1];
    [self esta:@"Marcadores"];
    [self foto:@"A1 panel lateral"];
    [self pulsa:@"Zoom, "];
    [self esta:@"Ajustar a la página"];
    [self foto:@"A2 menú del zoom"];
    [self pulsa:@"Ajustar a la página"];
    [_app typeKey:XCUIKeyboardKeyRightArrow modifierFlags:0];
    [self pausa:0.5];
    [self enPagina:2];
    [_app typeKey:@"0" modifierFlags:XCUIKeyModifierCommand];
    [self esta:@"Zoom, 100"];
    [self foto:@"A3 tamaño real"];
    [_app typeKey:@"d" modifierFlags:XCUIKeyModifierCommand];
    [self esta:@"Quitar marcador"];
    [_app typeKey:@"f" modifierFlags:XCUIKeyModifierCommand];
    [_app typeText:@"bahía"];
    [self pausa:1.2];
    [self foto:@"A4 buscar con teclado"];
    [_app typeKey:@"." modifierFlags:XCUIKeyModifierCommand]; /* como Esc, que XCTest no entrega a ninguna aplicación en el simulador */
    [self esta:@"Atrás"]; /* la barra de siempre */
    [_app typeKey:@"p" modifierFlags:XCUIKeyModifierCommand | XCUIKeyModifierShift];
    [self pausa:1];
    [self foto:@"A5 presentación"];
    [_app typeKey:@"." modifierFlags:XCUIKeyModifierCommand];
    [self esta:@"Ajustes de lectura"];
    [[self punto:0.62 y:0.93] rightClick];
    [self pausa:0.8];
    [self foto:@"A6 botón secundario"];
}
@end
