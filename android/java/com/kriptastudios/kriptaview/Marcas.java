// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.Arrays;

/** Marcadores de un documento, compartidos por todas las ventanas que lo tengan abierto: páginas en orden y sin repetir.
 *  Cada cambio da una lista nueva, y así se puede escribir en otro hilo la de antes. Las páginas que el fichero ya no tenga se conservan: puede estar a medio escribir. */
final class Marcas {
    volatile int[] paginas;

    Marcas(int... paginas) { this.paginas = paginas; }

    private static int donde(int[] v, int p) {
        int i = Arrays.binarySearch(v, p);
        return i < 0 ? ~i : i;
    }

    /** Si hay alguno en [desde, hasta): en doble página, las dos que se ven. */
    static boolean hay(int[] v, int desde, int hasta) {
        return donde(v, desde) < donde(v, hasta);
    }

    /** Quita los que haya en [desde, hasta) o, si no hay ninguno, marca la primera. */
    static int[] alternar(int[] v, int desde, int hasta) {
        int a = donde(v, desde), b = donde(v, hasta), pon = a == b ? 1 : 0;
        int[] r = new int[v.length - (b - a) + pon];
        System.arraycopy(v, 0, r, 0, a);
        if (pon == 1) r[a] = desde;
        System.arraycopy(v, b, r, a + pon, v.length - b);
        return r;
    }

    static int[] unir(int[] a, int[] b) {
        int[] r = a;
        for (int p : b) if (!hay(r, p, p + 1)) r = alternar(r, p, p + 1);
        return r;
    }
}
