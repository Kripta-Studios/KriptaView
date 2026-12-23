// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

/** Un fichero que va dentro del documento. Solo se guarda donde diga el usuario: nunca se abre desde aquí. */
final class Adjunto extends Caja {
    /** Lo más que se escribe: uno que dice ser pequeño puede descomprimirse en algo enorme. */
    static final long TOPE = 1L << 30;

    int id;
    String nombre, descripcion, fecha;
    /** En bytes, según el documento; -1 si no lo dice. */
    long largo;

    /** Los de una página o, con -1, los del documento. Bloquea. */
    static Adjunto[] leer(long s, int pagina) {
        Object[] r = Nucleo.adjuntos(s, pagina);
        int[] a = (int[]) r[0];
        long[] l = (long[]) r[1];
        float[] b = (float[]) r[2];
        Object[] n = (Object[]) r[3], d = (Object[]) r[4], f = (Object[]) r[5];
        Adjunto[] v = new Adjunto[a.length];
        for (int i = 0; i < v.length; i++) {
            Adjunto x = v[i] = new Adjunto();
            x.id = a[i];
            x.largo = l[i];
            x.poner(b[i * 4], b[i * 4 + 1], b[i * 4 + 2], b[i * 4 + 3]);
            x.nombre = Nucleo.cadena((byte[]) n[i]);
            x.descripcion = Nucleo.cadena((byte[]) d[i]);
            x.fecha = Nucleo.cadena((byte[]) f[i]);
        }
        return v;
    }
}
