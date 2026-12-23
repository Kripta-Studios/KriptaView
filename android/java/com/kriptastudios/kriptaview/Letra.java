// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.ArrayList;
import java.util.List;

/**
 * El texto de un campo, colocado como lo dejará el núcleo al guardar (kv_formularios.c): los mismos renglones en el mismo
 * sitio y con los anchos de Helvetica o de Courier, aunque en pantalla se dibuje con la letra del sistema. En puntos y
 * desde la esquina de arriba a la izquierda del campo, con el texto derecho.
 */
final class Letra {
    static final class Renglon {
        final String s;
        final float x, base, ancho;

        Renglon(String s, float x, float base, float ancho) {
            this.s = s;
            this.x = x;
            this.base = base;
            this.ancho = ancho;
        }
    }

    final float cuerpo;
    final List<Renglon> renglones = new ArrayList<>();
    /** En una lista, dónde empieza la elegida; -1: no hay. Mide `paso`. */
    float elegida = -1;
    final float paso;

    private Letra(float cuerpo, float paso) {
        this.cuerpo = cuerpo;
        this.paso = paso;
    }

    /** A cuerpo 1. */
    static float ancho(String s, boolean fija) {
        int w = 0;
        for (int i = 0; i < s.length(); i++) w += milesimas(s.charAt(i), fija);
        return w / 1000f;
    }

    /** Una pareja suplente es un solo carácter: cuenta la primera. */
    private static int milesimas(char c, boolean fija) { return Character.isLowSurrogate(c) ? 0 : Nucleo.anchoLetra(c, fija); }

    static List<String> partir(String s, float tope, boolean fija) {
        List<String> v = new ArrayList<>();
        int n = s.length(), i = 0;
        do {
            int j = i, corte = 0;
            float w = 0;
            while (j < n && s.charAt(j) != '\n') {
                w += milesimas(s.charAt(j), fija) / 1000f;
                if (w > tope && j > i) break;
                if (s.charAt(j) == ' ') corte = j + 1;
                j++;
            }
            int fin = j;
            if (j < n && s.charAt(j) != '\n' && corte > i) fin = j = corte;
            while (fin > i && s.charAt(fin - 1) == ' ') fin--;
            v.add(s.substring(i, fin));
            boolean salto = j < n && s.charAt(j) == '\n';
            i = salto ? j + 1 : j;
            if (salto && i == n) v.add("");
        } while (i < n);
        return v;
    }

    static float ancho(Formulario.Campo c) { return c.giro % 180 != 0 ? c.y1 - c.y0 : c.x1 - c.x0; }
    static float alto(Formulario.Campo c) { return c.giro % 180 != 0 ? c.x1 - c.x0 : c.y1 - c.y0; }

    /** `z`: el tamaño de la letra con ese valor (kv_campo_cuerpo). */
    static Letra componer(Formulario.Campo c, String valor, float z) {
        Letra l = new Letra(z, z * 1.15f);
        float w = ancho(c), h = alto(c), margen = Math.max(2 * c.unidad, 2 * c.borde);
        if (c.tipo == Formulario.LISTA) {
            int e = -1, caben = (int) Math.max((h - 2 * c.borde) / l.paso, 1);
            for (int i = 0; i < c.opciones.length && e < 0; i++) if (c.opciones[i].equals(valor)) e = i;
            int de = e >= caben ? e - caben + 1 : 0;
            if (e >= 0) l.elegida = c.borde + l.paso * (e - de);
            for (int i = de; i < c.opciones.length && i <= de + caben; i++) l.renglon(c, c.opciones[i], w, margen, c.borde + l.paso * (i - de) + z * 0.9f);
        } else if (c.variasLineas()) {
            float y = margen + z * 0.8f;
            for (String s : partir(valor, Math.max(w - 2 * margen, c.unidad) / z, c.fija)) {
                if (y >= h + z) break;
                l.renglon(c, s, w, margen, y);
                y += l.paso;
            }
        } else {
            float y = (h + z * 0.7f) / 2;
            if ((c.marcas & Formulario.CASILLAS) == 0 || c.largo <= 0) {
                l.renglon(c, valor, w, margen, y);
                return l;
            }
            float celda = w / c.largo;
            for (int i = 0, k = 0; i < valor.length() && k < c.largo; k++) {
                String s = new String(Character.toChars(valor.codePointAt(i)));
                float a = ancho(s, c.fija) * z;
                l.renglones.add(new Renglon(s, (k + 0.5f) * celda - a / 2, y, a));
                i += s.length();
            }
        }
        return l;
    }

    private void renglon(Formulario.Campo c, String s, float w, float margen, float y) {
        float a = ancho(s, c.fija) * cuerpo, sobra = w - 2 * margen - a;
        renglones.add(new Renglon(s, margen + (c.alineacion == 0 || sobra < 0 ? 0 : c.alineacion == 1 ? sobra / 2 : sobra), y, a));
    }
}
