// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.concurrent.LinkedBlockingDeque;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.SynchronousQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;

/** Hilos de trabajo. Todos acaban solos si no hay nada que hacer. */
final class Hilos {
    private Hilos() {}

    private static ThreadPoolExecutor uno(String nombre, java.util.concurrent.BlockingQueue<Runnable> cola, int n) {
        ThreadPoolExecutor e = new ThreadPoolExecutor(n, n, 10, TimeUnit.SECONDS, cola, r -> new Thread(r, nombre));
        e.allowCoreThreadTimeOut(true);
        return e;
    }

    /** Primero lo último que se pide: al desplazarse, las páginas que se ven ahora van antes que las que ya pasaron. */
    private static final class Pila extends LinkedBlockingDeque<Runnable> {
        @Override public boolean offer(Runnable r) { return offerFirst(r); }
    }

    private static final ThreadPoolExecutor TEXTO = uno("kv-texto", new Pila(), 1);
    private static final ThreadPoolExecutor FONDO = uno("kv-fondo", new LinkedBlockingQueue<>(), 2);
    private static final ThreadPoolExecutor FICHEROS = uno("kv-ficheros", new LinkedBlockingQueue<>(), 1);
    private static final ThreadPoolExecutor PORTADAS = uno("kv-portadas", new LinkedBlockingQueue<>(), 1);
    /** Uno por cierre: solo esperan, y uno que no acabe no puede retener a los demás. */
    private static final ThreadPoolExecutor CIERRE = new ThreadPoolExecutor(0, Integer.MAX_VALUE, 10, TimeUnit.SECONDS,
            new SynchronousQueue<>(), r -> new Thread(r, "kv-cierre"));

    /** Texto, enlaces y notas de una página. */
    static void texto(Runnable r) { TEXTO.execute(r); }
    /** Abrir, índice, propiedades, imprimir. */
    static void fondo(Runnable r) { FONDO.execute(r); }
    /** La primera página de cada documento, para el inicio: puede tardar mucho y nadie la está esperando. */
    static void portadas(Runnable r) { PORTADAS.execute(r); }
    /** Leer y escribir recientes, en orden. */
    static void ficheros(Runnable r) { FICHEROS.execute(r); }
    /** Lo que espera a otros hilos; aparte, para que un cierre lento no retrase la apertura siguiente. */
    static void cierre(Runnable r) { CIERRE.execute(r); }
}
