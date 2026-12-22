// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/** Un valor que va de un sitio a otro en un tiempo, frenando al llegar. Se consulta en cada fotograma; no reserva nada. */
final class Movimiento {
    private double de, a;
    private long inicio, dura;
    private boolean activo;

    void empezar(double de, double a, long ahora, long dura) {
        this.de = de;
        this.a = a;
        this.inicio = ahora;
        this.dura = Math.max(1, dura);
        activo = true;
    }

    boolean activo() { return activo; }
    void parar() { activo = false; }

    /** De 0 a 1: rápido al principio y suave al final. */
    static double curva(double t) {
        if (t <= 0) return 0;
        if (t >= 1) return 1;
        double u = 1 - t;
        return 1 - u * u * u * u;
    }

    double valor(long ahora) {
        double t = (ahora - inicio) / (double) dura;
        if (t >= 1) {
            activo = false;
            return a;
        }
        return de + (a - de) * curva(t);
    }

    /**
     * Punto que hay que dejar quieto para que, al multiplicar el zoom por k, lo que está en x acabe en destino.
     * Con k casi 1 no hay ninguno: se devuelve x.
     */
    static double foco(double x, double destino, double k) {
        return Math.abs(k - 1) < 1e-3 ? x : (destino - k * x) / (1 - k);
    }
}
