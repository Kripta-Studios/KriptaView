// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/**
 * Pinza de dos dedos: de cada movimiento saca cuánto se ha movido el punto medio y por cuánto se multiplica el zoom.
 * El zoom no empieza hasta que la separación cambia más que la holgura, para que arrastrar con dos dedos no tiemble.
 */
final class Pinza {
    private final float holgura, minima;
    private boolean activa, ampliando;
    private float cx, cy, separacion, inicial;
    /** Resultado del último {@link #mover}. */
    float dx, dy, factor, focoX, focoY;

    Pinza(float holgura, float minima) {
        this.holgura = holgura;
        this.minima = minima;
    }

    boolean activa() { return activa; }
    boolean ampliando() { return ampliando; }

    void empezar(float x0, float y0, float x1, float y1) {
        activa = true;
        ampliando = false;
        anotar(x0, y0, x1, y1);
        inicial = separacion;
    }

    /** Ha cambiado algún dedo: se sigue desde donde están, sin salto. */
    void reanudar(float x0, float y0, float x1, float y1) {
        if (!activa) empezar(x0, y0, x1, y1);
        else anotar(x0, y0, x1, y1);
        if (!ampliando) inicial = separacion; /* si son otros dedos, la distancia de antes no dice nada */
    }

    private void anotar(float x0, float y0, float x1, float y1) {
        cx = (x0 + x1) / 2;
        cy = (y0 + y1) / 2;
        separacion = (float) Math.max(minima, Math.hypot(x1 - x0, y1 - y0));
    }

    void mover(float x0, float y0, float x1, float y1) {
        float ax = cx, ay = cy, antes = separacion;
        anotar(x0, y0, x1, y1);
        dx = cx - ax;
        dy = cy - ay;
        focoX = cx;
        focoY = cy;
        factor = 1;
        if (!ampliando && Math.abs(separacion - inicial) > holgura) {
            ampliando = true;
            antes = separacion; /* la holgura ya gastada no cuenta: si no, daría un tirón */
        }
        if (ampliando) factor = separacion / antes;
    }

    void acabar() {
        activa = ampliando = false;
    }
}
