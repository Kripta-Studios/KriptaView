/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVImpresion.h"

#import <ApplicationServices/ApplicationServices.h>

#include <pthread.h>

/* La vista previa del panel se dibuja en el hilo principal, donde no se puede llamar al motor: se pinta lo que haya y,
 * cuando llega la página, `version` cambia y el panel la vuelve a pedir. */
@interface KVOpcionesImpresion : NSViewController <NSPrintPanelAccessorizing>
@property (nonatomic) NSInteger version;
@property (nonatomic) BOOL encajar;
@end

@implementation KVOpcionesImpresion
- (void)loadView {
    NSButton *b = [NSButton checkboxWithTitle:L(@"Encajar en el papel") target:nil action:nil];
    [b bind:NSValueBinding toObject:self withKeyPath:@"encajar" options:nil];
    b.frame = NSMakeRect(20, 10, 300, 20);
    self.view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 340, 40)];
    [self.view addSubview:b];
}
- (NSArray *)localizedSummaryItems {
    return @[@{NSPrintPanelAccessorySummaryItemNameKey: L(@"Encajar en el papel"),
               NSPrintPanelAccessorySummaryItemDescriptionKey: _encajar ? L(@"Sí") : L(@"No")}];
}
- (NSSet *)keyPathsForValuesAffectingPreview { return [NSSet setWithObjects:@"version", @"encajar", nil]; }
@end

@implementation KVImpresion {
    KVFichero *_f;
    KVOpcionesImpresion *_op;
    NSCache *_previas;
    NSMutableSet *_pedidas;
    void (^_alFallar)(int);
    BOOL _fallida;
}

/* El panel la enseña en pequeño: con dos millones de píxeles sobra, por grande que sea la página. */
static const double PREVIA_PIXELES = 2e6;
static const NSUInteger PREVIAS_BYTES = 64u << 20;

+ (NSPrintOperation *)operacionDe:(KVFichero *)f info:(NSPrintInfo *)i titulo:(NSString *)t pagina:(int)actual alFallar:(void (^)(int))mal {
    (void)actual;
    float w, h;
    kv_doc_tam(f.doc, 0, &w, &h);
    i.orientation = w > h ? NSPaperOrientationLandscape : NSPaperOrientationPortrait;
    i.topMargin = i.bottomMargin = i.leftMargin = i.rightMargin = 0;
    i.horizontalPagination = i.verticalPagination = NSPrintingPaginationModeClip;
    i.horizontallyCentered = i.verticallyCentered = NO;
    KVImpresion *v = [[self alloc] initWithFrame:(NSRect){NSZeroPoint, i.paperSize}];
    v->_f = f;
    v->_alFallar = [mal copy];
    v->_previas = [NSCache new];
    v->_previas.totalCostLimit = PREVIAS_BYTES;
    v->_pedidas = [NSMutableSet new];
    v->_op = [KVOpcionesImpresion new];
    v->_op.encajar = YES;
    v->_op.title = L(@"Página");
    NSPrintOperation *o = [NSPrintOperation printOperationWithView:v printInfo:i];
    o.jobTitle = t;
    o.canSpawnSeparateThread = YES;
    o.printPanel.options |= NSPrintPanelShowsPaperSize | NSPrintPanelShowsOrientation | NSPrintPanelShowsPreview;
    [o.printPanel addAccessoryController:v->_op];
    return o;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)knowsPageRange:(NSRangePointer)r { *r = NSMakeRange(1, (NSUInteger)_f.paginas); return YES; }
- (NSRect)rectForPage:(NSInteger)p {
    (void)p;
    NSRect r = {NSZeroPoint, NSPrintOperation.currentOperation.printInfo.paperSize};
    if (!NSEqualSizes(self.frame.size, r.size)) [self setFrameSize:r.size];
    return r;
}
- (NSPoint)locationOfPrintRect:(NSRect)r { (void)r; return NSZeroPoint; }

static double resolucion(NSPrintInfo *i) {
    PMPrinter pr = NULL;
    PMResolution r = {0, 0};
    if (![i.jobDisposition isEqual:NSPrintSpoolJob]) return 300; /* a PDF */
    if (PMSessionGetCurrentPrinter(i.PMPrintSession, &pr) != noErr || !pr ||
        PMPrinterGetOutputResolution(pr, i.PMPrintSettings, &r) != noErr || r.hRes < 72) return 300;
    return fmin(fmax(r.hRes, 150), 600);
}

/* kv_doc_pintar gasta pila con cada formulario dentro de otro, y los hilos de AppKit y de libdispatch solo tienen
 * 512 KiB: se pinta en uno propio. */
typedef struct encargo { kv_doc *d; const kv_pintar *p; uint8_t *px; size_t paso; int error; } encargo;

static void *pintarlo(void *x) {
    encargo *e = x;
    e->error = kv_doc_pintar(e->d, e->p, e->px, e->paso);
    return NULL;
}

static BOOL pintar(encargo e) {
    e.error = -1;
    pthread_attr_t a;
    pthread_t h;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 8u << 20);
    pthread_attr_set_qos_class_np(&a, qos_class_self(), 0);
    if (pthread_create(&h, &a, pintarlo, &e) == 0) pthread_join(h, NULL);
    pthread_attr_destroy(&a);
    return e.error == 0 || e.error == KV_SIMPLE;
}

/* NULL si no se ha podido dibujar: nunca una página en blanco que parezca buena. */
static CGImageRef imagen(KVFichero *f, const kv_pintar *p) CF_RETURNS_RETAINED {
    size_t paso = (size_t)p->w * 4, n = paso * (size_t)p->h;
    NSMutableData *d = [NSMutableData dataWithLength:n];
    if (!d) return NULL;
    memset(d.mutableBytes, 0xFF, n);
    if (!pintar((encargo){.d = f.doc, .p = p, .px = d.mutableBytes, .paso = paso})) return NULL;
    CGDataProviderRef pr = CGDataProviderCreateWithCFData((__bridge CFDataRef)d);
    CGColorSpaceRef e = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef im = CGImageCreate((size_t)p->w, (size_t)p->h, 8, 32, paso, e, kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaNoneSkipFirst, pr, NULL, true, kCGRenderingIntentDefault);
    CGColorSpaceRelease(e);
    CGDataProviderRelease(pr);
    return im;
}

/* Ninguna página, mejor que alguna en blanco: se anula el trabajo entero. */
- (void)anular:(NSPrintOperation *)o pagina:(int)p {
    if (_fallida) return;
    _fallida = YES;
    o.printInfo.jobDisposition = NSPrintCancelJob;
    PMSessionSetError(o.printInfo.PMPrintSession, kPMCancel);
    void (^mal)(int) = _alFallar;
    if (mal) dispatch_async(dispatch_get_main_queue(), ^{ mal(p); });
}

- (void)drawRect:(NSRect)sucio {
    (void)sucio;
    NSPrintOperation *o = NSPrintOperation.currentOperation;
    if (!o || _fallida) return;
    int p = (int)o.currentPage - 1;
    float pw, ph;
    kv_doc_tam(_f.doc, p, &pw, &ph);
    NSSize papel = o.printInfo.paperSize;
    int giro = (pw > ph) != (papel.width > papel.height) && pw != ph ? 90 : 0;
    double w = giro ? ph : pw, h = giro ? pw : ph;
    double e = 1.0;
    if (_op.encajar) {
        NSRect util = o.printInfo.imageablePageBounds;
        /* los PDF que ya miden lo que el papel no se tocan aunque la impresora no llegue al borde */
        if (w > papel.width + 2 || h > papel.height + 2) e = fmin(util.size.width / w, util.size.height / h);
    }
    w *= e;
    h *= e;
    NSRect sitio = NSMakeRect((papel.width - w) / 2, (papel.height - h) / 2, w, h);
    CGContextRef c = NSGraphicsContext.currentContext.CGContext;

    BOOL previa = NSThread.isMainThread && o.preferredRenderingQuality == NSPrintRenderingQualityResponsive;
    double ppp = previa ? fmin(110, 72 * sqrt(PREVIA_PIXELES / (w * h))) : resolucion(o.printInfo);
    int W = (int)lround(fmax(w * ppp / 72, 1)), H = (int)lround(fmax(h * ppp / 72, 1));
    if (previa) {
        NSString *k = [NSString stringWithFormat:@"%d %d %d %d", p, W, H, giro];
        id im = [_previas objectForKey:k];
        if (im == NSNull.null) return; /* no se pudo dibujar: pedirla otra vez no acabaría nunca */
        if (im) { [self poner:(__bridge CGImageRef)im en:sitio contexto:c]; return; }
        if ([_pedidas containsObject:k]) return;
        [_pedidas addObject:k];
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            kv_pintar q = {.pagina = p, .ancho = W, .alto = H, .w = W, .h = H, .giro = giro, .pixel = KV_BGRA, .tema = KV_CLARO};
            CGImageRef i2 = imagen(self->_f, &q);
            dispatch_async(dispatch_get_main_queue(), ^{
                [self->_pedidas removeObject:k];
                [self->_previas setObject:i2 ? (__bridge id)i2 : NSNull.null forKey:k cost:i2 ? (NSUInteger)W * (NSUInteger)H * 4 : 0];
                CGImageRelease(i2);
                self->_op.version++;
            });
        });
        return;
    }
    /* por franjas de unos 48 MB: una página a 600 ppp entera ocuparía 140 */
    int franja = MAX(256, (48 << 20) / (W * 4));
    for (int y = 0; y < H; y += franja) {
        @autoreleasepool {
            int a = MIN(franja, H - y);
            kv_pintar q = {.pagina = p, .ancho = W, .alto = H, .y = y, .w = W, .h = a, .giro = giro, .pixel = KV_BGRA, .tema = KV_CLARO};
            CGImageRef im = imagen(_f, &q);
            if (!im) { [self anular:o pagina:p]; return; }
            [self poner:im en:NSMakeRect(sitio.origin.x, sitio.origin.y + h * y / H, w, h * a / H) contexto:c];
            CGImageRelease(im);
        }
    }
}

- (void)poner:(CGImageRef)im en:(NSRect)r contexto:(CGContextRef)c {
    CGContextSaveGState(c); /* la vista va hacia abajo y las imágenes, hacia arriba */
    CGContextTranslateCTM(c, r.origin.x, NSMaxY(r));
    CGContextScaleCTM(c, 1, -1);
    CGContextSetShouldAntialias(c, false);
    CGContextDrawImage(c, CGRectMake(0, 0, r.size.width, r.size.height), im);
    CGContextRestoreGState(c);
}

@end
