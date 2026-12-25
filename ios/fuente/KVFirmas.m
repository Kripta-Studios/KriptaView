/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVFirmas.h"
#import "KVDatos.h"
#import <Security/Security.h>

static NSString *T(NSString *k) { return [NSBundle.mainBundle localizedStringForKey:k value:nil table:nil]; }
static NSString *cadena(const char *s) { return s ? KVCadena(strdup(s)) : nil; }

/* Solo con lo que hay en el teléfono: ni se piden certificados que falten ni se pregunta si se han revocado. */
static KVConfianza confianza(const kv_certificado *v, int n, NSDate *cuando, BOOL deSello) {
    NSMutableArray *c = [NSMutableArray new];
    for (int i = 0; i < n; i++) {
        id x = CFBridgingRelease(SecCertificateCreateWithData(NULL, (__bridge CFDataRef)[NSData dataWithBytes:v[i].der length:v[i].n]));
        if (x) [c addObject:x];
        else if (i == 0) return KVDesconocida;
    }
    if (!c.count) return KVSinComprobar;
    /* un sello de tiempo solo lo puede poner un certificado hecho para eso */
    id regla = CFBridgingRelease(deSello ? SecPolicyCreateWithProperties(kSecPolicyAppleTimeStamping, NULL) : SecPolicyCreateBasicX509());
    SecTrustRef t = NULL;
    if (!regla || SecTrustCreateWithCertificates((__bridge CFArrayRef)c, (__bridge CFTypeRef)regla, &t) != errSecSuccess || !t) return KVSinComprobar;
    KVConfianza r = KVSinComprobar;
    if (SecTrustSetNetworkFetchAllowed(t, false) == errSecSuccess && (!cuando || SecTrustSetVerifyDate(t, (__bridge CFDateRef)cuando) == errSecSuccess)) {
        CFErrorRef e = NULL;
        if (SecTrustEvaluateWithError(t, &e)) r = KVConocida;
        else r = e && (CFErrorGetCode(e) == errSecCertificateExpired || CFErrorGetCode(e) == errSecCertificateNotValidYet) ? KVFueraDeFecha : KVDesconocida;
        if (e) CFRelease(e);
    }
    CFRelease(t);
    return r;
}

@implementation KVFirma

+ (NSArray<KVFirma *> *)leer:(kv_doc *)d {
    kv_firma *v = NULL;
    int n = kv_doc_firmas(d, &v);
    if (n < 0) return nil;
    NSMutableArray *r = [NSMutableArray new];
    for (int i = 0; i < n; i++) [r addObject:[[self alloc] initCon:&v[i]]];
    if (v) kv_firmas_liberar(v, n);
    return r;
}
- (instancetype)initCon:(const kv_firma *)f {
    if (!(self = [super init])) return nil;
    _estado = f->estado;
    _marcas = f->marcas;
    _pagina = f->pagina;
    BOOL solo = (_marcas & KV_FIRMA_SOLO_FECHA) != 0, sellada = (_marcas & KV_FIRMA_SELLO_TIEMPO) != 0, entero = (_marcas & KV_FIRMA_ENTERO) != 0;
    BOOL fechado = NO;  /* el sello se ha mirado en su fecha */
    BOOL entonces = NO; /* la fecha de la firma está acreditada, y se mira si el certificado valía ese día */
    if (_estado == KV_FIRMA_CUADRA) {
        NSDate *cuando = sellada ? KVFecha(cadena(f->fecha)) : nil;
        fechado = cuando != nil;
        if (solo) {
            _sello = confianza(f->certificados, f->n_certificados, cuando, YES);
        } else {
            /* La hora que dice quien firma no acredita nada: solo vale la de un sello de alguien conocido. */
            if (cuando) _sello = confianza(f->certificados_sello, f->n_certificados_sello, cuando, YES);
            entonces = cuando && _sello == KVConocida;
            _titular = confianza(f->certificados, f->n_certificados, entonces ? cuando : nil, NO);
        }
    }
    _clase = T(solo ? @"f_sello" : _marcas & KV_FIRMA_CERTIFICA ? @"f_certificacion" : @"f_firma");
    NSString *s = solo ? @"f_sello_" : @"f_firma_";
    NSString *e = _estado == KV_FIRMA_NO_CUADRA ? @"mal" : _estado != KV_FIRMA_CUADRA ? @"no" : entero ? @"bien" : @"antes";
    _titulo = T([s stringByAppendingString:e]);
    _texto = T([_estado == KV_FIRMA_CUADRA ? s : @"f_" stringByAppendingFormat:@"%@_texto", e]);
    [self contar:f solo:solo sellada:sellada fechado:fechado entonces:entonces];
    return self;
}
static NSString *segun(KVConfianza c, BOOL entonces) {
    switch (c) {
    case KVConocida: return T(entonces ? @"f_conocida_entonces" : @"f_conocida");
    case KVDesconocida: return T(@"f_desconocida");
    case KVFueraDeFecha: return T(entonces ? @"f_fuera_entonces" : @"f_fuera");
    default: return T(@"f_sin_comprobar");
    }
}
- (void)contar:(const kv_firma *)f solo:(BOOL)solo sellada:(BOOL)sellada fechado:(BOOL)fechado entonces:(BOOL)entonces {
    NSMutableArray<NSArray<NSString *> *> *v = [NSMutableArray new];
    void (^dato)(NSString *, NSString *) = ^(NSString *k, NSString *s) {
        s = [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (s.length > 1024) s = [[s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, 1023)]] stringByAppendingString:@"…"];
        if (s.length) [v addObject:@[T(k), s]];
    };
    void (^fecha)(NSString *, const char *) = ^(NSString *k, const char *iso) {
        NSString *s = cadena(iso);
        NSDate *t = KVFecha(s);
        dato(k, t ? [NSDateFormatter localizedStringFromDate:t dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterMediumStyle] : s);
    };
    /* De una que no cuadra no se dice de quién parece: sería darle crédito. */
    if (_estado == KV_FIRMA_CUADRA) {
        if (f->n_certificados > 0) {
            dato(solo ? @"f_sellador" : @"f_titular", cadena(f->firmante));
            dato(@"f_organizacion", cadena(f->organizacion));
            dato(@"f_emisor", cadena(f->emisor));
        }
        if (!solo) dato(@"f_autoridad", segun(_titular, entonces));
        if (_marcas & KV_FIRMA_AUTOFIRMADA) dato(@"f_certificado", T(@"f_autofirmado"));
        if (_marcas & KV_FIRMA_FUERA_DE_FECHA) dato(@"f_vigencia", T(@"f_no_vigente"));
        if (_marcas & KV_FIRMA_DEBIL) dato(@"f_metodo", T(@"f_debil"));
        fecha(solo || sellada ? @"f_fecha_sello" : @"f_fecha_dicha", f->fecha);
        if (!solo && sellada) dato(@"f_sellador", cadena(f->sellador));
        if (solo || sellada) dato(@"f_autoridad_sello", segun(_sello, fechado));
        if (_marcas & KV_FIRMA_CERTIFICA) dato(@"f_permite", T(f->permite == 1 ? @"f_permite_1" : f->permite == 2 ? @"f_permite_2" : f->permite == 3 ? @"f_permite_3" : @"f_permite_no"));
        dato(@"f_motivo", cadena(f->motivo));
        dato(@"f_lugar", cadena(f->lugar));
        dato(@"f_contacto", cadena(f->contacto));
        fecha(@"f_desde", f->desde);
        fecha(@"f_hasta", f->hasta);
        dato(@"f_alcance", T(@"f_sin_red"));
    }
    dato(@"f_campo", cadena(f->nombre));
    _datos = v;
}
@end
