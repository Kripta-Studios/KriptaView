// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/** Una fila de la lista de capas de un documento: una capa que se enciende y se apaga, o un rótulo. */
final class Capa {
    /** 0: es un rótulo. */
    int id;
    int nivel, grupo;
    boolean encendida, bloqueada;
    /** El documento no la pone en su lista: van al final. */
    boolean aparte;
    String nombre;

    /** Bloquea la primera vez; después, no. */
    static Capa[] leer(long s) {
        Object[] r = Nucleo.capas(s);
        int[] a = (int[]) r[0];
        Object[] t = (Object[]) r[1];
        Capa[] v = new Capa[t.length];
        for (int i = 0; i < v.length; i++) {
            Capa c = v[i] = new Capa();
            c.id = a[i * 4];
            c.nivel = a[i * 4 + 1];
            c.grupo = a[i * 4 + 2];
            c.encendida = (a[i * 4 + 3] & 1) != 0;
            c.bloqueada = (a[i * 4 + 3] & 2) != 0;
            c.aparte = (a[i * 4 + 3] & 4) != 0;
            c.nombre = Nucleo.cadena((byte[]) t[i]);
        }
        return v;
    }

    /** Deja las de otra versión del mismo documento como están en esta. */
    static void llevar(long de, long a) {
        Capa[] v = leer(de);
        /* encender una apaga las de su grupo: las apagadas, después */
        for (Capa c : v) if (c.id != 0 && c.encendida && !c.bloqueada) Nucleo.capaPoner(a, c.id, true);
        for (Capa c : v) if (c.id != 0 && !c.encendida && !c.bloqueada) Nucleo.capaPoner(a, c.id, false);
    }
}
