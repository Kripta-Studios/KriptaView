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
    /** Si se le pueden guardar cambios: los cifrados no. */
    final boolean guardable;
    private java.util.List<Runnable> alCerrar = new java.util.ArrayList<>(); /* null: ya está cerrado del todo */
    private int usos = 1;
    private int dibujos; /* de los usos, los que solo dibujan */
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

    private Documento(long s, boolean conClave, Texturas texturas) {
        this.s = s;
        this.texturas = texturas;
        paginas = Nucleo.paginas(s);
        guardable = !conClave && Nucleo.guardable(s) == Nucleo.OK; // lo guardado se vuelve a abrir sin preguntar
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
        Documento d = new Documento(s, clave != null, texturas);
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

    void dejar() { dejar(false); }

    /** Lo mismo que `tomar`, para un dibujo: puede durar minutos y no se puede interrumpir, así que no se le espera siempre. */
    synchronized boolean tomarDibujo() {
        if (!tomar()) return false;
        dibujos++;
        return true;
    }

    void dejarDibujo() { dejar(true); }

    private void dejar(boolean dibujo) {
        synchronized (this) {
            if (dibujo) dibujos--;
            usos--;
            notifyAll();
            if (usos > 0) return;
        }
        Hilos.cierre(() -> {
            Nucleo.cerrar(s);
            java.util.List<Runnable> v;
            synchronized (this) {
                v = alCerrar;
                alCerrar = null;
                notifyAll();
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

    /**
     * Lo mismo, pero sin esperar a los dibujos más de `tope` ms. Hasta que no quede nada más con el documento (quien saca un
     * adjunto o busca necesita su fichero como está) no empieza a contar. `r` se llama una vez, quizá con el documento abierto.
     */
    void alCerrar(Runnable r, int tope) {
        Hilos.cierre(() -> {
            try {
                synchronized (this) {
                    while (usos > dibujos) wait();
                    final long hasta = System.nanoTime() + tope * 1000000L;
                    for (long n; alCerrar != null && (n = hasta - System.nanoTime()) > 0;) wait(n / 1000000L + 1);
                }
            } catch (InterruptedException e) {
                /* nadie interrumpe estos hilos */
            }
            r.run();
        });
    }

    synchronized boolean cerrado() {
        return cerrado;
    }

    String meta(String clave) {
        String v = Nucleo.cadena(Nucleo.meta(s, Nucleo.utf8(clave)));
        if (v == null) return null;
        v = v.trim();
        return v.isEmpty() ? null : v;
    }
}
