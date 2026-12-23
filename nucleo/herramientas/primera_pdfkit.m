/* SPDX-License-Identifier: AGPL-3.0-only */
/* Lo mismo que primera.c, con PDFKit: clang -O2 -fobjc-arc nucleo/herramientas/primera_pdfkit.m -framework PDFKit -framework AppKit */
#import <PDFKit/PDFKit.h>
#include <sys/resource.h>
#include <time.h>

static double ahora(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}

int main(int c, char **v) {
    double t0 = ahora(), primera = 0.0;
    int ancho = 1600, n = 1, i = 1;
    for (; i + 1 < c && v[i][0] == '-'; i += 2) *(v[i][1] == 'w' ? &ancho : &n) = atoi(v[i + 1]);
    @autoreleasepool {
        PDFDocument *d = i < c ? [[PDFDocument alloc] initWithURL:[NSURL fileURLWithPath:@(v[i])]] : nil;
        if (!d || d.isLocked) return 1;
        if (n > (int)d.pageCount) n = (int)d.pageCount;
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        for (int p = 0; p < n; p++) @autoreleasepool {
            PDFPage *hoja = [d pageAtIndex:(NSUInteger)p];
            NSRect b = [hoja boundsForBox:kPDFDisplayBoxCropBox];
            if (hoja.rotation % 180) b.size = NSMakeSize(b.size.height, b.size.width);
            size_t alto = (size_t)(ancho * b.size.height / b.size.width + 0.5);
            CGContextRef g = CGBitmapContextCreate(NULL, (size_t)ancho, alto, 8, (size_t)ancho * 4, rgb, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
            CGContextSetRGBFillColor(g, 1, 1, 1, 1);
            CGContextFillRect(g, CGRectMake(0, 0, ancho, alto));
            CGContextScaleCTM(g, ancho / b.size.width, ancho / b.size.width);
            [hoja drawWithBox:kPDFDisplayBoxCropBox toContext:g];
            CGContextFlush(g);
            CGContextRelease(g);
            if (p == 0) primera = ahora() - t0;
        }
        CGColorSpaceRelease(rgb);
    }
    double fin = ahora() - t0;
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    printf("%.2f %.2f %ld\n", primera, fin, (long)r.ru_maxrss / 1024);
    return 0;
}
