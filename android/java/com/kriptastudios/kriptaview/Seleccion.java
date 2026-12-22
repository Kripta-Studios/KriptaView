// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/** Texto seleccionado de una página: dos extremos que se mueven con los tiradores, por palabras o por caracteres. */
final class Seleccion {
    int pagina = -1;
    int desde, hasta;
    /** Lo que se seleccionó al empezar: arrastrando sin soltar, la selección siempre lo contiene. */
    private int ancla0, ancla1;
    /** Mientras se arrastra un tirador, el extremo que se queda quieto. */
    private int fijo;

    boolean hay() {
        return pagina >= 0 && hasta > desde;
    }

    void quitar() {
        pagina = -1;
        desde = hasta = 0;
    }

    void empezar(int pagina, int desde, int hasta) {
        this.pagina = pagina;
        this.desde = ancla0 = desde;
        this.hasta = ancla1 = hasta;
    }

    /** Sin levantar el dedo tras la pulsación larga: crece por palabras enteras. */
    boolean extender(int palabra0, int palabra1) {
        return poner(Math.min(ancla0, palabra0), Math.max(ancla1, palabra1));
    }

    void tomarTirador(boolean inicio) {
        fijo = inicio ? hasta : desde;
    }

    /** Lleva el tirador en curso a la posición i. Al cruzar el otro extremo se cambian los papeles. */
    boolean moverTirador(int i, int n) {
        i = Math.max(0, Math.min(i, n));
        if (i == fijo) return false; /* nunca vacía: con los dos tiradores juntos no se sabría cuál es cuál */
        return poner(Math.min(fijo, i), Math.max(fijo, i));
    }

    boolean arrastraInicio() {
        return fijo == hasta;
    }

    private boolean poner(int a, int b) {
        if (a == desde && b == hasta) return false;
        desde = a;
        hasta = b;
        return true;
    }
}
