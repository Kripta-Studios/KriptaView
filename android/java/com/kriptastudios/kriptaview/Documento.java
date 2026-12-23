// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/**
 * Un documento abierto. Vive mientras alguien lo tenga tomado: la interfaz desde que se abre, y cada trabajo en segundo
 * plano mientras dura. El último que lo deja lo cierra, y cerrar bloquea (espera al dibujo en curso), así que va
 * siempre al hilo de cierre.
 */
final class Documento {
    /** Sitio de sobra: a 4 MB por textura, el tope de memoria se alcanza mucho antes. */
    static final int RANURAS = 1024;

    static final class NoSeAbre extends Exception {
        final int error;

        NoSeAbre(int error) {
            super("error " + error);
            this.error = error;
        }
    }

    /** Recibe los avisos del núcleo, en sus hilos. */
    interface Receptor {
        void repintar();
        void busqueda(int generacion);
    }

    interface Texturas {
        Object crear(Object memoria, int ancho, int alto);
        void quitar(Object textura);
    }

    final long s;
    final int paginas;
    /** Texturas por ranura. La interfaz solo lee las que le acaba de dar un fotograma. */
    final Object[] tabla = new Object[RANURAS];
    private volatile Receptor receptor;
    /** Si admite que se rellenen sus campos; no se sabe hasta leer los de alguna página. */
    volatile boolean rellenable;
    private boolean mirado;
    private java.util.List<Runnable> alCerrar = new java.util.ArrayList<>(); /* null: ya está cerrado del todo */
    private int usos = 1;
    private boolean cerrado;

    private final Nucleo.Escucha escucha = new Nucleo.Escucha() {
        @Override Object crearTextura(Object memoria, int ancho, int alto) { return texturas.crear(memoria, ancho, alto); }
        @Override void quitarTextura(Object t) { texturas.quitar(t); }
        @Override void repintar() {
            Receptor r = receptor;
            if (r != null) r.repintar();
        }
        @Override void busqueda(int generacion) {
            Receptor r = receptor;
            if (r != null) r.busqueda(generacion);
        }
    };
    private final Texturas texturas;

    private Documento(long s, Texturas texturas) {
        this.s = s;
        this.texturas = texturas;
        paginas = Nucleo.paginas(s);
    }

    /** De `n` cosas seguidas, la primera de las `tope` que se atienden para que `actual` quede en medio. */
    static int primera(int n, int actual, int tope) {
        return Math.max(0, Math.min(actual - tope / 2, n - tope));
    }

    /** Bloquea. El descriptor sigue siendo de quien llama. */
    static Documento abrir(int descriptor, byte[] clave, Texturas texturas, long tope) throws NoSeAbre {
        int[] error = new int[1];
        long s = Nucleo.abrir(descriptor, clave, error);
        if (s == 0) throw new NoSeAbre(error[0]);
        Documento d = new Documento(s, texturas);
        if (!Nucleo.visor(s, d.escucha, d.tabla, tope)) {
            d.cerrar();
            throw new NoSeAbre(Nucleo.E_MEMORIA);
        }
        return d;
    }

    /** Quien recibe los avisos; al cambiar de actividad, la nueva. */
    void receptor(Receptor r) {
        receptor = r;
    }

    Nucleo.Escucha escucha() {
        return escucha;
    }

    /** Para un trabajo en segundo plano. false: ya se ha cerrado, no hay nada que hacer. */
    synchronized boolean tomar() {
        if (cerrado) return false;
        usos++;
        return true;
    }

    void dejar() {
        synchronized (this) {
            if (--usos > 0) return;
        }
        Hilos.cierre(() -> {
            Nucleo.cerrar(s);
            java.util.List<Runnable> v;
            synchronized (this) {
                v = alCerrar;
                alCerrar = null;
            }
            for (Runnable r : v) r.run();
        });
    }

    /** La interfaz ha terminado con él. No bloquea; a partir de aquí no puede volver a usarlo. */
    void cerrar() {
        synchronized (this) {
            if (cerrado) return;
            cerrado = true;
        }
        receptor = null;
        dejar();
    }

    /** Lo que haya que hacer cuando esté cerrado de verdad, en el orden en que se pide; si ya lo está, en el acto. */
    void alCerrar(Runnable r) {
        synchronized (this) {
            if (alCerrar != null) {
                alCerrar.add(r);
                return;
            }
        }
        r.run();
    }

    synchronized boolean cerrado() {
        return cerrado;
    }

    /** Los campos de formulario de una página. Bloquea. */
    Formulario.Campo[] campos(int pagina) {
        Formulario.Campo[] v = Formulario.leer(s, pagina);
        boolean alguno = false;
        for (Formulario.Campo c : v) alguno |= c.rellenable();
        synchronized (escucha) {
            if (alguno && !mirado) {
                rellenable = Nucleo.rellenable(s);
                mirado = true;
            }
        }
        return v;
    }

    String meta(String clave) {
        String v = Nucleo.cadena(Nucleo.meta(s, Nucleo.utf8(clave)));
        if (v == null) return null;
        v = v.trim();
        return v.isEmpty() ? null : v;
    }
}
