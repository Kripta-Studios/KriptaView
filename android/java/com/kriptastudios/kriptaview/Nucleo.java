// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/**
 * Funciones nativas (jni/puente.c). Los long son punteros: nadie los usa fuera de {@link Documento} y de quien tenga
 * uno tomado. Los apartados dicen desde qué hilo se puede llamar a cada una.
 */
final class Nucleo {
    static {
        System.loadLibrary("kriptaview_jni");
    }

    private Nucleo() {}

    /** Lo que el núcleo pide a la interfaz, siempre desde sus hilos. */
    abstract static class Escucha {
        /** Envuelve la memoria de una textura (HardwareBuffer en Android) en lo que se vaya a dibujar. */
        abstract Object crearTextura(Object memoria, int ancho, int alto);
        abstract void quitarTextura(Object textura);
        abstract void repintar();
        abstract void busqueda(int generacion);
    }

    static final int OK = 0, E_FICHERO = 1, E_FORMATO = 2, E_CONTRASENA = 3, E_MEMORIA = 4, E_ARGUMENTO = 5, E_LETRA = 6,
            E_PROTECCION = 7, E_CAMBIADO = 8;
    static final int CERCA_NO_HAY = 0, CERCA_SEGURO = 1, CERCA_SIN_SABER = 2;
    static final int CONTINUO = 0, PAGINA = 1;
    static final int LIBRE = 0, AJUSTE_ANCHO = 1, AJUSTE_PAGINA = 2;
    static final int CLARO = 0, SEPIA = 1, OSCURO = 2, INVERTIDO = 3; /* y los de temaPropio */
    static final int BUSCAR_MAYUSCULAS = 1, BUSCAR_ACENTOS = 2, BUSCAR_PALABRA = 4;

    /* ---- Bloquean: nunca en el hilo de interfaz ---- */
    /** La carpeta con las letras de nucleo/fuentes: antes de abrir nada. */
    static native void fuentes(byte[] carpeta);
    static native long abrir(int descriptor, byte[] clave, int[] error);
    static native void cerrar(long s);
    static native int pintar(long s, int pagina, int ancho, int alto, int giro, int tema, ByteBuffer destino);
    static native byte[] meta(long s, byte[] clave);
    static native byte[] etiqueta(long s, int pagina);
    static native Object[] indice(long s);
    /** Los del documento y los que se deducen de su texto (0: sin ellos). */
    static native Object[] enlaces(long s, int pagina, long texto);
    static native Object[] notas(long s, int pagina);
    static native Object[] campos(long s, int pagina);
    /** Si se le pueden guardar cambios: OK, o por qué no. */
    static native int guardable(long s);
    /** Si lleva alguna firma digital puesta. */
    static native boolean firmado(long s);
    /** Escribe en `ruta` el documento con los cambios. Solo la llama Edicion. */
    static native int guardar(long s, int[] campos, byte[][] valores, int[] que, float[] medidas, byte[][] texto, float[][] puntos,
            int[][] tramos, int[] cual, byte[][] otro, int[] ids, byte[] ruta);
    /** Las siguientes veces no bloquea; tampoco capaPoner ni capasReponer después de esto. */
    static native Object[] capas(long s);
    static native Object[] adjuntos(long s, int pagina);
    /** Escribe en el descriptor, sin cerrarlo, `tope` bytes como mucho. */
    static native int adjuntoGuardar(long s, int id, int descriptor, long tope, long[] escritos);
    static native long texto(long s, int pagina);
    static native void soltarMemoria(long s);
    static native void buscarCerrar(long b);

    /* ---- De cualquier hilo ---- */
    /** Otro programa ha cambiado el fichero mientras se leía de él. */
    static native boolean cambiado(long s);
    /** Al haber algo sin guardar: aparta en `carpeta` lo que haga falta por si otro programa cambia el fichero. */
    static native void asegurar(long s, byte[] carpeta);
    /** Lo que ya se hubiera pedido de las páginas (texto, enlaces, campos, búsqueda) sigue siendo de antes. */
    static native int capaPoner(long s, int id, boolean encendida);
    static native void capasReponer(long s);
    static native int paginas(long s);
    static native void tamano(long s, int pagina, float[] anchoAlto);
    static native void textoSoltar(long t);
    static native int textoN(long t);
    /** Carácter bajo el punto, o -1. */
    static native int textoCar(long t, float x, float y, float margen);
    /** Posición de cursor más cercana; margen < 0, sin límite. */
    static native int textoEnPunto(long t, float x, float y, float margen);
    static native long textoPalabra(long t, int i);
    static native long textoLinea(long t, int i);
    static native byte[] textoUtf8(long t, int desde, int hasta);
    static native int textoParrafos(long t, int largo, int[] finales);
    static native int anchoLetra(int unicode, boolean fija);
    static native float cuerpo(int tipo, int marcas, int giro, boolean fija, float[] medidas, byte[] valor);
    static native boolean textoCaja(long t, int desde, int hasta, float[] caja);
    static native float[] textoCuadros(long t, int desde, int hasta);
    static native boolean columna(long t, float x, float y, float[] caja);
    static native long buscar(long s, Escucha e, byte[] consulta, int opciones, int pagina, int generacion);
    /** El hallazgo más cercano a un sitio: página, desde, hasta, número y total. */
    static native int buscarCercano(long b, int pagina, int car, int sentido, int[] r);
    static native int buscarPagina(long b, int pagina, int[] hallazgos);
    static native void buscarEstado(long b, int[] hallazgosPaginasFinSinLeer);

    /* ---- Solo del hilo de interfaz ---- */
    /** Prepara en `nuevo` lo que enseña `viejo`; true cuando lo tiene todo. */
    static native boolean calentar(long nuevo, long viejo, int tema);
    /** `nuevo` pasa a estar donde estaba `viejo`, que ya solo se puede cerrar. */
    static native boolean relevar(long nuevo, long viejo);
    static native boolean visor(long s, Escucha e, Object[] tabla, long tope);
    static native void ventana(long s, int ancho, int alto, int rellenoSup, int rellenoInf, int borde);
    static native void modo(long s, int modo, int columnas, boolean portada);
    static native void giro(long s, int grados);
    static native void ajustar(long s, int ajuste);
    static native double zoomAjuste(long s, int ajuste);
    static native void zoom(long s, double zoom, double cx, double cy);
    static native double zoomActual(long s);
    static native int ajusteActual(long s);
    static native void desplazar(long s, double dx, double dy, double[] resto);
    /** Vertical: posición y recorrido; horizontal: posición y recorrido. */
    static native void recorrido(long s, double[] r);
    static native void ponerRecorrido(long s, double posicion);
    static native void lado(long s, double x);
    static native int pagina(long s);
    static native int vecina(long s, int pasos);
    static native void irPagina(long s, int pagina);
    static native void restaurar(long s, int pagina, float y);
    static native void ir(long s, int pagina, float x, float y, float zoom);
    static native boolean atras(long s);
    static native boolean adelante(long s);
    static native void mostrar(long s, int pagina, float x0, float y0, float x1, float y1);
    /** La página, o su complemento (~) si el punto cae fuera de toda hoja. */
    static native int aPagina(long s, double x, double y, float[] punto);
    static native void aPantalla(long s, int pagina, float x, float y, double[] punto);
    static native int cajasPantalla(long s, long texto, int pagina, int desde, int hasta, float[] cuadrilateros);
    static native void fotograma(long s, double velocidad, boolean gesto, int tema, int[] cuenta, int[] ids,
            float[] hojas, int[] ranuras, float[] piezas);
    /** Tras el fotograma: a una página que se ve le falta contenido por falta de memoria. Una vez por visita. */
    static native boolean falta(long s);
    static native int miniatura(long s, int pagina, int ancho);
    static native void tope(long s, long bytes);
    static native int temaPropio(int papel);
    static native boolean temaOscuro(int tema);
    private static native int temaColor(int tema, int rgb);

    /** Un color de la página (0xRRGGBB) como se ve en el tema. Opaco. */
    static int color(int tema, int rgb) {
        return 0xff000000 | temaColor(tema, rgb & 0xffffff);
    }

    static byte[] utf8(String s) {
        return s.getBytes(StandardCharsets.UTF_8);
    }

    static String cadena(byte[] b) {
        return b == null ? null : new String(b, StandardCharsets.UTF_8);
    }
}
