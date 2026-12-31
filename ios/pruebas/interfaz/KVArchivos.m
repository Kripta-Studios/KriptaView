/* SPDX-License-Identifier: AGPL-3.0-only */
/* Abrir con el selector de Archivos, como lo haría alguien. Espera que mareas.pdf esté ya en la carpeta de la aplicación: lo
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
    XCUIElement *doc = [self una:_app.cells de:@[@"mareas"]];
    if (![doc waitForExistenceWithTimeout:12]) { /* no ha caído en la carpeta: hasta ella */
        [self foto:@"archivos-2-selector"];
        [self tocar:[self una:_app.buttons de:@[@"Browse", @"Explorar"]] espera:3];
        [self tocar:[self una:_app.cells de:@[@"On My i", @"En mi i", @"DOC.sidebar.item.On My"]] espera:4];
        [self tocar:[self una:_app.cells de:@[@"KriptaView"]] espera:6];
    }
    [self foto:@"archivos-3-carpeta"];
    if (!doc.exists) NSLog(@"%@", _app.debugDescription);
    XCTAssert([doc waitForExistenceWithTimeout:8], @"mareas.pdf no está en el selector");
    [doc tap];
    XCUIElement *atras = [self una:_app.buttons de:@[@"Volver", @"Atrás", @"Cerrar"]];
    XCTAssert([[self una:_app.staticTexts de:@[@"mareas.pdf"]] waitForExistenceWithTimeout:15], @"no se abre");
    [NSThread sleepForTimeInterval:1];
    [self foto:@"archivos-4-abierto"];
    [XCUIDevice.sharedDevice pressButton:XCUIDeviceButtonHome];
    [NSThread sleepForTimeInterval:2];
    [_app activate];
    XCTAssert([[self una:_app.staticTexts de:@[@"mareas.pdf"]] waitForExistenceWithTimeout:10], @"al volver de segundo plano no está");
    [self foto:@"archivos-5-vuelta"];
    XCTAssert([self tocar:atras espera:5], @"no hay cómo volver");
    XCTAssert([[self una:[_app descendantsMatchingType:XCUIElementTypeAny] de:@[@"mareas"]] waitForExistenceWithTimeout:10], @"no queda en recientes");
    [self foto:@"archivos-6-recientes"];
}
- (void)testArranque {
    [self measureWithMetrics:@[[XCTApplicationLaunchMetric new]] block:^{ [[XCUIApplication new] launch]; }];
}
@end
