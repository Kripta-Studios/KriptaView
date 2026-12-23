/* SPDX-License-Identifier: AGPL-3.0-only */
/* Las órdenes de los menús y las teclas. Declararlas aquí hace que el compilador compruebe que alguien las atiende. */
#import <AppKit/AppKit.h>

@protocol KVOrdenesVentana
- (void)compartir:(id)s;
- (void)enFinder:(id)s;
- (void)propiedades:(id)s;
- (void)buscar:(id)s;
- (void)buscarSiguiente:(id)s;
- (void)buscarAnterior:(id)s;
- (void)usarSeleccion:(id)s;
- (void)zoomMas:(id)s;
- (void)zoomMenos:(id)s;
- (void)zoomReal:(id)s;
- (void)ajustarAncho:(id)s;
- (void)ajustarPagina:(id)s;
- (void)modoContinuo:(id)s;
- (void)modoPagina:(id)s;
- (void)dosPaginas:(id)s;
- (void)portada:(id)s;
- (void)ponerTema:(id)s;
- (void)otroTema:(id)s;
- (void)otroFondo:(id)s;
- (void)girarIzquierda:(id)s;
- (void)girarDerecha:(id)s;
- (void)verMiniaturas:(id)s;
- (void)verIndice:(id)s;
- (void)verMarcadores:(id)s;
- (void)presentar:(id)s;
- (void)paginaAnterior:(id)s;
- (void)paginaSiguiente:(id)s;
- (void)primeraPagina:(id)s;
- (void)ultimaPagina:(id)s;
- (void)pedirPagina:(id)s;
- (void)irAtras:(id)s;
- (void)irAdelante:(id)s;
- (void)marcar:(id)s;
@end

@protocol KVOrdenesAplicacion
- (void)ponerAspecto:(id)s;
@end

@protocol KVOrdenesLienzo
- (void)undo:(id)s;
- (void)redo:(id)s;
@end
