/* SPDX-License-Identifier: AGPL-3.0-only */
#import "KVComun.h"

NS_ASSUME_NONNULL_BEGIN
/* Una copia de lo que hay abierto, con su nombre, para darla a otros; `lista` la recibe en el hilo principal (nil: no se ha
 * podido). Quien la pide la borra con KVTirar. */
void KVCopiaPara(KVDoc *d, NSString *nombre, void (^lista)(NSURL *_Nullable u));
void KVTirar(NSURL *_Nullable u);
void KVImprimir(KVDoc *d, NSString *nombre, UIView *desde, CGRect caja, void (^mal)(void));
NS_ASSUME_NONNULL_END
