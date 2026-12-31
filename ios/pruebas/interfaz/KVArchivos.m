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
- (void)testAbrirDesdeArchivos {
    [_app launch];
    XCUIElement *abrir = [self una:_app.buttons de:@[@"Abrir PDF"]];
    XCTAssert([abrir waitForExistenceWithTimeout:20], @"no sale el inicio");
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
    XCUIElement *atras = [self una:_app.buttons de:@[@"Atrás"]], *titulo = [self una:_app.staticTexts de:@[@"archivos.pdf"]];
    BOOL abierto = [atras waitForExistenceWithTimeout:15];
    [NSThread sleepForTimeInterval:1];
    [self foto:@"archivos-4-abierto"];
    if (!abierto) NSLog(@"%@", _app.debugDescription);
    XCTAssert(abierto && titulo.exists, @"no se abre");
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:2];
    [_app activate];
    abierto = [atras waitForExistenceWithTimeout:10];
    [self foto:@"archivos-5-vuelta"];
    XCTAssert(abierto && titulo.exists, @"al volver de segundo plano no está");
    XCTAssert([self tocar:atras espera:5], @"no hay cómo volver");
    XCTAssert([[self una:_app.cells de:@[@"archivos.pdf"]] waitForExistenceWithTimeout:10], @"no queda en recientes");
    [self foto:@"archivos-6-recientes"];
}
/* Un menú no saca el teclado: pasaba desde iOS 26. */
- (void)testMenuSinTeclado {
    [_app launch];
    XCTAssert([self tocar:[self una:_app.buttons de:@[@"Aspecto"]] espera:20], @"no está Aspecto");
    [NSThread sleepForTimeInterval:1.5];
    [self foto:@"menu-sin-teclado"];
    XCTAssertFalse(_app.keyboards.firstMatch.exists, @"sale el teclado");
}
- (void)testArranque {
    [self measureWithMetrics:@[[XCTApplicationLaunchMetric new]] block:^{ [[XCUIApplication new] launch]; }];
}
@end
