/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVImprimir.h"

void KVTirar(NSURL *u) {
    if (u) [NSFileManager.defaultManager removeItemAtURL:u.URLByDeletingLastPathComponent error:NULL];
}

void KVCopiaPara(KVDoc *d, NSString *nombre, void (^lista)(NSURL *)) {
    dispatch_async(KVFondo(), ^{
        NSURL *c = [[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:[@"copia-" stringByAppendingString:NSUUID.UUID.UUIDString]];
        NSURL *u = [c URLByAppendingPathComponent:KVNombreFichero(nombre)];
        [NSFileManager.defaultManager createDirectoryAtURL:c withIntermediateDirectories:YES attributes:nil error:NULL];
        BOOL si = kv_doc_copiar(d.d, u.fileSystemRepresentation, -1) == KV_OK;
        if (!si) KVTirar(u);
        dispatch_async(dispatch_get_main_queue(), ^{ lista(si ? u : nil); });
    });
}

/* Los protegidos con contraseña no los sabe abrir el sistema: se los dibuja el motor. */
@interface KVPaginas : UIPrintPageRenderer
@property (nonatomic, strong) KVDoc *doc;
@end
@implementation KVPaginas
- (NSInteger)numberOfPages { return _doc.paginas; }
- (void)drawPageAtIndex:(NSInteger)i inRect:(CGRect)r {
    (void)r;
    float w, h;
    kv_doc_tam(_doc.d, (int)i, &w, &h);
    CGRect p = self.paperRect;
    BOOL gira = (w > h) != (p.size.width > p.size.height);
    CGFloat a = gira ? h : w, b = gira ? w : h, k = MIN(p.size.width / a, p.size.height / b);
    k = MIN(k, 1); /* a su tamaño si cabe */
    CGFloat ppp = MIN(300, 300 * sqrt(24e6 / MAX(1, w * h * k * k * (300 / 72.0) * (300 / 72.0)))); /* no más de 24 millones de píxeles */
    int pw = MAX(1, (int)lround(w * k * ppp / 72)), ph = MAX(1, (int)lround(h * k * ppp / 72));
    CGImageRef im = KVImagenDePagina(_doc, (int)i, pw, ph);
    if (!im) return;
    CGContextRef g = UIGraphicsGetCurrentContext();
    CGContextSaveGState(g);
    CGContextTranslateCTM(g, CGRectGetMidX(p), CGRectGetMidY(p));
    if (gira) CGContextRotateCTM(g, M_PI_2);
    CGContextScaleCTM(g, 1, -1);
    CGContextDrawImage(g, CGRectMake(-w * k / 2, -h * k / 2, w * k, h * k), im);
    CGContextRestoreGState(g);
    CGImageRelease(im);
}
@end

void KVImprimir(KVDoc *d, NSString *nombre, UIView *desde, CGRect caja, void (^mal)(void)) {
    if (!UIPrintInteractionController.isPrintingAvailable) {
        mal();
        return;
    }
    KVCopiaPara(d, nombre, ^(NSURL *u) {
        UIPrintInteractionController *c = UIPrintInteractionController.sharedPrintController;
        UIPrintInfo *i = [UIPrintInfo printInfo];
        i.jobName = nombre;
        i.outputType = UIPrintInfoOutputGeneral;
        c.printInfo = i;
        c.printingItem = nil;
        c.printPageRenderer = nil;
        if (u && [UIPrintInteractionController canPrintURL:u]) {
            c.printingItem = u;
        } else {
            KVPaginas *p = [KVPaginas new];
            p.doc = d;
            c.printPageRenderer = p;
        }
        UIPrintInteractionCompletionHandler fin = ^(UIPrintInteractionController *x, BOOL hecho, NSError *e) {
            (void)hecho;
            KVTirar(u);
            x.printingItem = nil;
            x.printPageRenderer = nil;
            if (e) mal();
        };
        BOOL si = desde.traitCollection.userInterfaceIdiom == UIUserInterfaceIdiomPhone ? [c presentAnimated:YES completionHandler:fin]
            : [c presentFromRect:caja inView:desde animated:YES completionHandler:fin];
        if (!si) {
            KVTirar(u);
            mal();
        }
    });
}
