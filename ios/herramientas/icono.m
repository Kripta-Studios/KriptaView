/* SPDX-License-Identifier: AGPL-3.0-only */
/* El icono de iPhone y iPad, desde los mismos trazos que el de Android (icono_fondo y icono_delante): los 72 de 108 del
 * centro, sin esquinas redondas, que las pone el sistema, y sin transparencia.
 *   python3 ios/herramientas/generar_iconos.py android/res/drawable iconos.inc
 *   clang -I. ios/herramientas/icono.m -framework Foundation -framework CoreGraphics -framework ImageIO -o icono
 *   ./icono ios/recursos/Imagenes.xcassets/AppIcon.appiconset/icono.png */
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <stdbool.h>
typedef struct { float grosor; bool par; const float *datos; int n; } KVTrazoIcono;
typedef struct { const char *nombre; const KVTrazoIcono *trazos; int n; } KVIcono;
#include "iconos.inc"

static void ruta(CGContextRef g, const KVTrazoIcono *t) {
    CGContextBeginPath(g);
    for (int j = 0; j < t->n;) {
        const float *d = t->datos + j;
        switch ((int)d[0]) {
            case 'M': CGContextMoveToPoint(g, d[1], d[2]); j += 3; break;
            case 'L': CGContextAddLineToPoint(g, d[1], d[2]); j += 3; break;
            case 'C': CGContextAddCurveToPoint(g, d[1], d[2], d[3], d[4], d[5], d[6]); j += 7; break;
            default: CGContextClosePath(g); j++; break;
        }
    }
}
static CGColorSpaceRef espacio;
static void degradado(CGContextRef g, const CGFloat c[8], CGPoint a, CGPoint b) {
    CGGradientRef d = CGGradientCreateWithColorComponents(espacio, c, NULL, 2);
    CGContextDrawLinearGradient(g, d, a, b, kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
    CGGradientRelease(d);
}
#define RGB(x) ((x) >> 16 & 255) / 255.0, ((x) >> 8 & 255) / 255.0, ((x) & 255) / 255.0, 1
int main(int n, char **v) {
    if (n != 2) return 2;
    const int L = 1024;
    espacio = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef g = CGBitmapContextCreate(NULL, L, L, 8, 0, espacio, (CGBitmapInfo)kCGImageAlphaNoneSkipLast);
    CGContextSetFillColorSpace(g, espacio);
    CGContextTranslateCTM(g, 0, L);
    CGContextScaleCTM(g, L / 72.0, -L / 72.0);
    CGContextTranslateCTM(g, -18, -18);
    degradado(g, (CGFloat[]){RGB(0x3b3f8f), RGB(0x191a3f)}, CGPointMake(54, 18), CGPointMake(54, 90));
    const float E = 0.087379f, T = 9.2621f;
    ruta(g, &icono_delante[0]);
    CGContextSetFillColor(g, (CGFloat[]){RGB(0xf7f5ef)});
    CGContextFillPath(g);
    CGContextSaveGState(g);
    ruta(g, &icono_delante[1]);
    CGContextClip(g);
    degradado(g, (CGFloat[]){RGB(0xffb454), RGB(0xffd9a0)}, CGPointMake(580 * E + T, 364 * E + T), CGPointMake(708 * E + T, 236 * E + T));
    CGContextRestoreGState(g);
    ruta(g, &icono_delante[2]);
    CGContextSetFillColor(g, (CGFloat[]){RGB(0x23255a)});
    CGContextFillPath(g);
    CGImageRef im = CGBitmapContextCreateImage(g);
    CGImageDestinationRef d = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:@(v[1])], CFSTR("public.png"), 1, NULL);
    CGImageDestinationAddImage(d, im, NULL);
    return CGImageDestinationFinalize(d) ? 0 : 1;
}
