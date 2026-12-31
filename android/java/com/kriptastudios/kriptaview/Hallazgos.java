// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/**
 * El resultado en el que se está de una búsqueda en marcha. Se guarda el sitio y no el número: mientras se busca aparecen
 * otros por delante. Solo del hilo de interfaz.
 */
final class Hallazgos {
    /** De Nucleo.buscar; 0: no se busca nada. */
    private long b;
    /** El actual; pagina -1: ninguno. */
    int pagina = -1, desde, hasta;
    /** Su número, desde 0, y cuántos hay. */
    int numero = -1, total;
    boolean fin;
    /** En alguna página no ha habido memoria para buscar. */
    boolean incompleta;
    /* lo que se ha pedido y aún no se sabe, porque falta por mirar alguna página de en medio */
    private boolean pendiente;
    private int desdePagina, desdeCar, sentido;
    private final int[] r = new int[5], estado = new int[4];

    /** Al empezar se busca el primero a partir de `pagina`. */
    void empezar(long busqueda, int pagina) {
        b = busqueda;
        this.pagina = numero = -1;
        total = 0;
        fin = false;
        pedir(pagina, 0, 1);
    }

    /** Deja de usarla. Devuelve la que hay que cerrar, o 0. */
    long acabar() {
        long x = b;
        b = 0;
        pagina = numero = -1;
        total = 0;
        pendiente = false;
        return x;
    }

    boolean buscando() { return b != 0; }

    private void pedir(int pagina, int car, int sentido) {
        desdePagina = pagina;
        desdeCar = car;
        this.sentido = sentido;
        pendiente = true;
    }

    /** Pasa al siguiente (+1) o al anterior (-1), dando la vuelta; si no se estaba en ninguno, desde `vista`. true: ya está. */
    boolean mover(int paso, int vista) {
        if (b == 0) return false;
        if (pagina < 0) pedir(vista, 0, paso);
        else pedir(pagina, paso > 0 ? desde + 1 : desde, paso);
        return poner();
    }

    /** Han llegado más. true: ya se sabe el que estaba pedido, y es el actual. */
    boolean leer() {
        if (b == 0) return false;
        Nucleo.buscarEstado(b, estado);
        fin = estado[2] != 0;
        incompleta = estado[3] != 0;
        return poner();
    }

    private boolean poner() {
        boolean hecho = pendiente && Nucleo.buscarCercano(b, desdePagina, desdeCar, sentido, r) == Nucleo.CERCA_SEGURO;
        if (hecho) {
            pagina = r[0];
            desde = r[1];
            hasta = r[2];
            pendiente = false;
        }
        if (pagina >= 0) Nucleo.buscarCercano(b, pagina, desde, 0, r); /* él mismo: qué número tiene ahora */
        else r[3] = -1;
        numero = r[3];
        total = pagina >= 0 ? r[4] : estado[0];
        return hecho;
    }

    /** Los de una página: página, desde y hasta de cada uno. Devuelve cuántos. */
    int dePagina(int p, int[] v) { return b == 0 ? 0 : Nucleo.buscarPagina(b, p, v); }

    boolean actual(int p, int d) { return p == pagina && d == desde; }

    @Override public String toString() { return pagina + ":" + desde + " " + numero + "/" + total; }
}
