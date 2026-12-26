// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/** Los cambios que se escriben de una vez en un documento nuevo: campos y anotaciones, tal como estaban al empezar. */
final class Edicion {
    private final List<Formulario.Cambio> campos;
    final List<Nota> nuevas = new ArrayList<>();
    /** De cada anotación que se cambia: página, id, si se borra y color. */
    private final List<int[]> cambios = new ArrayList<>();
    private final List<String> textos = new ArrayList<>();
    private int[] ids = {};

    Edicion(Formulario f, Anotaciones a) {
        campos = f.foto();
        a.apuntar(this);
    }

    /**
     * Si lo que hay en el sitio es el principio de lo que se va a poner. Al guardar solo se añade detrás del original, así
     * que si no lo es, lo ha cambiado otra aplicación. Bloquea.
     */
    static boolean encima(InputStream hay, InputStream nuevo) throws IOException {
        byte[] a = new byte[1 << 16], b = new byte[1 << 16];
        for (int n; (n = hay.read(a)) > 0; )
            for (int i = 0, k; i < n; i += k) {
                if ((k = nuevo.read(b, 0, n - i)) <= 0) return false;
                for (int j = 0; j < k; j++) if (a[i + j] != b[j]) return false;
            }
        return true;
    }

    void cambio(int pagina, int id, boolean borrar, int color, String texto) {
        cambios.add(new int[] {pagina, id, borrar ? 1 : 0, color});
        textos.add(texto);
    }

    boolean vacia() { return campos.isEmpty() && nuevas.isEmpty() && cambios.isEmpty(); }

    int[] ids() { return ids; }

    /** La única llamada con la que se escribe un documento cambiado. Bloquea. */
    int escribir(long s, String ruta) {
        int n = nuevas.size(), m = cambios.size();
        int[] que = new int[n * 3], cual = new int[m * 4];
        float[] medidas = new float[n * 6];
        byte[][] texto = new byte[n][], otro = new byte[m][];
        float[][] puntos = new float[n][];
        int[][] tramos = new int[n][];
        for (int i = 0; i < n; i++) {
            Nota q = nuevas.get(i);
            System.arraycopy(new int[] {q.pagina, q.clase, q.color}, 0, que, i * 3, 3);
            System.arraycopy(new float[] {q.x0, q.y0, q.x1, q.y1, q.opacidad, q.grosor}, 0, medidas, i * 6, 6);
            texto[i] = q.conTexto() ? Nucleo.utf8(q.texto) : null;
            puntos[i] = q.puntos;
            tramos[i] = q.tramos;
        }
        for (int i = 0; i < m; i++) {
            System.arraycopy(cambios.get(i), 0, cual, i * 4, 4);
            otro[i] = textos.get(i) == null ? null : Nucleo.utf8(textos.get(i));
        }
        ids = new int[n];
        return Nucleo.guardar(s, Formulario.ids(campos), Formulario.valores(campos), que, medidas, texto, puntos, tramos, cual, otro, ids, Nucleo.utf8(ruta));
    }
}
