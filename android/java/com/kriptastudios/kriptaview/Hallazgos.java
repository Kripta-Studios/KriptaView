// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.Arrays;

/** Resultados de una búsqueda, por orden de página, y cuál es el actual. Llegan por tandas y en cualquier orden. */
final class Hallazgos {
    static final int TOPE = 50000;
    /** pagina, desde, hasta de cada uno. */
    int[] v = new int[3 * 256];
    int n;
    int actual = -1;

    int pagina(int i) { return v[i * 3]; }
    int desde(int i) { return v[i * 3 + 1]; }
    int hasta(int i) { return v[i * 3 + 2]; }

    void vaciar() {
        n = 0;
        actual = -1;
    }

    /** Hueco para releer `total` resultados. */
    int[] hueco(int total) {
        int falta = Math.min(total, TOPE) * 3;
        return v.length >= falta ? new int[v.length] : new int[Math.max(falta, v.length * 2)];
    }

    /** Lista nueva. El actual sigue siendo el mismo aunque hayan aparecido otros delante. */
    void poner(int[] nuevos, int cuantos) {
        int p = -1, d = 0;
        if (actual >= 0 && actual < n) {
            p = pagina(actual);
            d = desde(actual);
        }
        v = nuevos;
        n = cuantos;
        actual = p < 0 ? -1 : primeroDesde(p, d);
        if (actual >= n) actual = n - 1;
    }

    /** El primero que está en (pagina, desde) o después; n si no hay. */
    int primeroDesde(int pagina, int desde) {
        int a = 0, b = n;
        while (a < b) {
            int m = (a + b) >>> 1;
            if (pagina(m) < pagina || (pagina(m) == pagina && desde(m) < desde)) a = m + 1;
            else b = m;
        }
        return a;
    }

    /** Pasa al siguiente (+1) o al anterior (-1), dando la vuelta. Si no había actual, al primero desde `pagina`. */
    boolean mover(int paso, int pagina) {
        if (n == 0) return false;
        if (actual < 0) {
            int i = primeroDesde(pagina, 0);
            actual = paso > 0 ? (i < n ? i : 0) : (i > 0 ? i - 1 : n - 1);
        } else {
            actual = Math.floorMod(actual + paso, n);
        }
        return true;
    }

    @Override public String toString() {
        return actual + "/" + n + " " + Arrays.toString(Arrays.copyOf(v, Math.min(n * 3, 30)));
    }
}
