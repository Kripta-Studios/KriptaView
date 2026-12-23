// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.function.Predicate;

/** Algo que se puede tocar en una página, en puntos. */
class Caja {
    float x0, y0, x1, y1;

    void poner(float a, float b, float c, float d) {
        x0 = a;
        y0 = b;
        x1 = c;
        y1 = d;
    }

    float distancia(float x, float y) {
        return Math.max(0, Math.max(Math.max(x0 - x, x - x1), Math.max(y0 - y, y - y1)));
    }

    /** La más cercana al punto de las que valen; si varias se tapan, la última, que es la de encima. */
    static <T extends Caja> T en(T[] v, float x, float y, float margen, Predicate<T> vale) {
        T mejor = null;
        float d = margen;
        for (T c : v) {
            float q = c.distancia(x, y);
            if (q > d || !vale.test(c)) continue;
            mejor = c;
            d = q;
        }
        return mejor;
    }
}
