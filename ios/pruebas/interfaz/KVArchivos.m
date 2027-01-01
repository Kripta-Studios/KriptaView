/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir con el selector de Archivos, como lo haría alguien. Espera que archivos.pdf esté ya en la carpeta de la aplicación: lo
 * deja ahí simulador.sh. El selector es de otro proceso y va en el idioma del sistema, no en el de la aplicación. */
#import <XCTest/XCTest.h>

@interface KVArchivos : XCTestCase
@end
@implementation KVArchivos {
    XCUIApplication *_app;
}
- (void)setUp {
    self.continueAfterFailure = NO;
    _app = [XCUIApplication new];
    _app.launchArguments = @[@"-AppleLanguages", @"(es)", @"-AppleLocale", @"es_ES"];
}
- (void)foto:(NSString *)n {
    XCTAttachment *a = [XCTAttachment attachmentWithScreenshot:XCUIScreen.mainScreen.screenshot];
    a.name = n;
    a.lifetime = XCTAttachmentLifetimeKeepAlways;
    [self addAttachment:a];
}
- (XCUIElement *)una:(XCUIElementQuery *)q de:(NSArray<NSString *> *)nombres {
    NSMutableArray *v = [NSMutableArray new];
    for (NSString *n in nombres) [v addObject:[NSPredicate predicateWithFormat:@"label BEGINSWITH[c] %@ OR identifier BEGINSWITH[c] %@", n, n]];
    return [q matchingPredicate:[NSCompoundPredicate orPredicateWithSubpredicates:v]].firstMatch;
}
- (BOOL)tocar:(XCUIElement *)e espera:(double)s {
    if (![e waitForExistenceWithTimeout:s] || !e.hittable) return NO;
    [e tap];
    return YES;
}
- (BOOL)dedo:(XCUIElement *)e espera:(double)s {
    if (![e waitForExistenceWithTimeout:s]) return NO;
    [[e coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.5)] tap];
    return YES;
}
- (XCUIElement *)atras { return [self una:_app.buttons de:@[@"Atrás"]]; }
/* Al inicio: si quedó un documento abierto, la aplicación vuelve a él. */
- (void)arrancar {
    [_app launch];
    XCUIElement *inicio = [self una:_app.buttons de:@[@"Abrir PDF"]];
    for (int i = 0; i < 80 && !inicio.exists && !self.atras.exists; i++) [NSThread sleepForTimeInterval:0.25];
    if (!inicio.exists) [self tocar:self.atras espera:5];
    XCTAssert([inicio waitForExistenceWithTimeout:10], @"no sale el inicio");
}
/* Del inicio al documento, por el selector. */
- (void)abrirArchivos {
    [self arrancar];
    XCUIElement *abrir = [self una:_app.buttons de:@[@"Abrir PDF"]];
    [self foto:@"archivos-1-inicio"];
    [abrir tap];
    /* dentro del selector, y no en los recientes de la aplicación, que quedan detrás */
    XCUIElement *doc = [self una:_app.collectionViews[@"File View"].cells de:@[@"archivos"]];
    XCUIElement *cancelar = [self una:_app.buttons de:@[@"Cancelar", @"Cancel"]];
    XCTAssert([cancelar waitForExistenceWithTimeout:20], @"no sale el selector");
    [NSThread sleepForTimeInterval:1];
    [self foto:@"archivos-2-selector"];
    if (!doc.exists) { /* no ha caído en la carpeta: hasta ella */
        [self tocar:[self una:_app.buttons de:@[@"Explorar", @"Browse"]] espera:3];
        if (![doc waitForExistenceWithTimeout:3]) {
            [self tocar:[self una:_app.cells de:@[@"En mi i", @"On My i", @"DOC.sidebar.item.On My", @"DOC.sidebar.item.En mi"]] espera:5];
            [self tocar:[self una:_app.collectionViews[@"File View"].cells de:@[@"KriptaView"]] espera:6];
        }
    }
    BOOL esta = [doc waitForExistenceWithTimeout:8];
    [self foto:@"archivos-3-carpeta"];
    if (!esta) NSLog(@"%@", _app.debugDescription);
    XCTAssert(esta, @"archivos.pdf no está en el selector");
    [doc tap];
    XCUIElement *titulo = [self una:_app.staticTexts de:@[@"archivos.pdf"]];
    BOOL abierto = [self.atras waitForExistenceWithTimeout:15];
    [NSThread sleepForTimeInterval:1];
    [self foto:@"archivos-4-abierto"];
    if (!abierto) NSLog(@"%@", _app.debugDescription);
    XCTAssert(abierto && titulo.exists, @"no se abre");
}
- (void)testAbrirDesdeArchivos {
    [self abrirArchivos];
    XCUIElement *atras = self.atras, *titulo = [self una:_app.staticTexts de:@[@"archivos.pdf"]];
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:2];
    [_app activate];
    BOOL abierto = [atras waitForExistenceWithTimeout:10];
    [self foto:@"archivos-5-vuelta"];
    XCTAssert(abierto && titulo.exists, @"al volver de segundo plano no está");
    XCTAssert([self tocar:atras espera:5], @"no hay cómo volver");
    XCTAssert([[self una:_app.cells de:@[@"archivos.pdf"]] waitForExistenceWithTimeout:10], @"no queda en recientes");
    [self foto:@"archivos-6-recientes"];
}
/* «Guardar una copia» lleva lo escrito al sitio que se elige, y se sigue en la copia sin nada por guardar. */
- (void)testGuardarCopia {
    [self abrirArchivos];
    [self tocar:[self una:_app.buttons de:@[@"Más opciones"]] espera:5];
    XCTAssert([self tocar:[self una:_app.buttons de:@[@"Añadir una nota"]] espera:5], @"no está «Añadir una nota»");
    [NSThread sleepForTimeInterval:1];
    [[_app coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.3)] tap];
    XCUIElement *t = _app.textViews.firstMatch;
    XCTAssert([t waitForExistenceWithTimeout:5], @"no sale la nota");
    [t typeText:@"Para la copia"];
    [self tocar:[self una:_app.buttons de:@[@"Hecho"]] espera:5];
    XCUIElement *guardar = [_app.buttons matchingPredicate:[NSPredicate predicateWithFormat:@"label == 'Guardar'"]].firstMatch;
    XCTAssert([guardar waitForExistenceWithTimeout:5], @"no hay nada por guardar");
    [NSThread sleepForTimeInterval:0.5];
    [self tocar:[self una:_app.buttons de:@[@"Más opciones"]] espera:5];
    XCTAssert([self tocar:[self una:_app.buttons de:@[@"Guardar una copia"]] espera:5], @"no está «Guardar una copia»");
    XCUIElement *selector = _app.collectionViews[@"File View"];
    BOOL sale = [selector waitForExistenceWithTimeout:20];
    [NSThread sleepForTimeInterval:1.5];
    [self foto:@"copia-1-selector"];
    if (!sale) NSLog(@"%@", _app.debugDescription);
    /* el botón del selector: el del lector, debajo, se llama igual. Es de otro proceso, y XCTest no siempre sabe si se puede tocar */
    XCUIElement *si = [self una:_app.navigationBars.buttons de:@[@"Guardar", @"Save", @"Mover", @"Move"]];
    BOOL deja = [self dedo:si espera:5];
    XCTAssert(deja, @"el selector no deja guardar");
    /* en esa carpeta ya hay uno con ese nombre */
    [NSThread sleepForTimeInterval:1.5];
    [self foto:@"copia-1b-repetido"];
    if (![self dedo:[self una:_app.buttons de:@[@"Conservar ambos", @"Mantener ambos", @"Keep Both"]] espera:3]) NSLog(@"%@", _app.debugDescription);
    for (int i = 0; i < 40 && (selector.exists || guardar.exists); i++) [NSThread sleepForTimeInterval:0.25];
    [self foto:@"copia-2-guardada"];
    BOOL bien = !selector.exists && !guardar.exists && self.atras.exists;
    if (!bien) NSLog(@"%@", _app.debugDescription);
    XCTAssert(bien, @"no se guarda la copia");
    [self tocar:self.atras espera:5];
    XCUIElementQuery *v = [_app.cells matchingPredicate:[NSPredicate predicateWithFormat:@"label BEGINSWITH 'archivos'"]];
    BOOL esta = [[v elementBoundByIndex:1] waitForExistenceWithTimeout:10]; /* el de antes y la copia */
    [self foto:@"copia-3-recientes"];
    XCTAssert(esta, @"la copia no queda en recientes");
}
/* Un menú no saca el teclado: pasaba desde iOS 26. */
- (void)testMenuSinTeclado {
    [self arrancar];
    XCTAssert([self tocar:[self una:_app.buttons de:@[@"Aspecto"]] espera:20], @"no está Aspecto");
    [NSThread sleepForTimeInterval:1.5];
    [self foto:@"menu-sin-teclado"];
    XCTAssertFalse(_app.keyboards.firstMatch.exists, @"sale el teclado");
}
- (void)testArranque {
    [self measureWithMetrics:@[[XCTApplicationLaunchMetric new]] block:^{ [[XCUIApplication new] launch]; }];
}
@end
