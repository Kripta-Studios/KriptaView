// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.Arrays;

/** Un tramo a mano mientras se hace, en puntos de la página en la que empezó. Junta los que están demasiado cerca. */
final class Trazo {
    final int pagina;
    private final float paso, ancho, alto;
    float[] v = new float[128];
    int n;
    private float ux, uy;

    /** `paso`: distancia mínima entre dos puntos. Fuera de la página, que mide eso, no se dibuja. */
    Trazo(int pagina, float paso, float ancho, float alto) {
        this.pagina = pagina;
        this.paso = paso;
        this.ancho = ancho;
        this.alto = alto;
    }

    void punto(float x, float y) {
        ux = Math.max(0, Math.min(x, ancho));
        uy = Math.max(0, Math.min(y, alto));
        if (n == 0 || Math.hypot(ux - v[n * 2 - 2], uy - v[n * 2 - 1]) >= paso) poner();
    }

    private void poner() {
        if (n * 2 == v.length) v = Arrays.copyOf(v, n * 4);
        v[n * 2] = ux;
        v[n * 2 + 1] = uy;
        n++;
    }

    /** Todos, con el último donde se levantó el dedo. */
    float[] acabar() {
        if (n > 0 && (ux != v[n * 2 - 2] || uy != v[n * 2 - 1])) poner();
        return Arrays.copyOf(v, n * 2);
    }

    /** Cuánto se ha alejado del principio. */
    float lejos() {
        float d = 0;
        for (int i = 1; i < n; i++) d = Math.max(d, (float) Math.hypot(v[i * 2] - v[0], v[i * 2 + 1] - v[1]));
        return d;
    }
}
