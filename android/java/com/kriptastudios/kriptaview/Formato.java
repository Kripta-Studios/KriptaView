// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.Calendar;
import java.util.GregorianCalendar;
import java.util.Locale;
import java.util.TimeZone;

/** Lo que hay que interpretar o escribir para la interfaz. */
final class Formato {
    private Formato() {}

    /**
     * Fecha de los metadatos: ISO 8601, entera o hasta donde llegue (2024, 2024-01...), o la de los PDF,
     * D:AAAAMMDDhhmmss+hh'mm'. null si no lo es.
     */
    static Calendar fecha(String s) {
        if (s == null) return null;
        s = s.trim();
        if (s.startsWith("D:")) s = s.substring(2);
        int hora = s.indexOf('T'), z = s.length();
        boolean iso = hora >= 0 || s.indexOf('-') == 4;
        for (int i = iso ? (hora < 0 ? z : hora) : 0; i < z; i++) {
            char c = s.charAt(i);
            if (c == 'Z' || c == '+' || c == '-') z = i;
        }
        String zona = s.substring(z).replaceAll("[:']", "");
        s = s.substring(0, z);
        if (iso) s = s.replaceAll("[-:T]", "");
        int[] v = {0, 1, 1, 0, 0, 0}, largo = {4, 2, 2, 2, 2, 2};
        int p = 0;
        for (int i = 0; i < 6; i++) {
            int x = numero(s, p, largo[i]);
            if (x < 0) {
                if (i == 0) return null;
                break;
            }
            v[i] = x;
            p += largo[i];
        }
        if (v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > 31 || v[3] > 23 || v[4] > 59 || v[5] > 60) return null;
        TimeZone t = TimeZone.getDefault();
        if (zona.startsWith("Z")) {
            t = TimeZone.getTimeZone("GMT");
        } else if (!zona.isEmpty()) {
            int h = numero(zona, 1, 2), m = numero(zona, 3, 2);
            if (h >= 0 && h < 24) t = TimeZone.getTimeZone(String.format(Locale.ROOT, "GMT%c%02d:%02d", zona.charAt(0), h, m >= 0 && m < 60 ? m : 0));
        }
        Calendar c = new GregorianCalendar(t);
        c.clear();
        c.set(v[0], v[1] - 1, v[2], v[3], v[4], v[5]);
        c.getTimeInMillis(); /* fija el instante: si no, cambiar luego la zona cambiaría la fecha */
        return c;
    }

    private static int numero(String s, int p, int n) {
        if (p + n > s.length()) return -1;
        int x = 0;
        for (int i = p; i < p + n; i++) {
            char c = s.charAt(i);
            if (c < '0' || c > '9') return -1;
            x = x * 10 + c - '0';
        }
        return x;
    }

    /** Un color de la página (0xRRGGBB) como se ve en el tema: lo mismo que hace kv_doc.c con cada píxel. Opaco. */
    static int enTema(int rgb, int tema) {
        int r = rgb >> 16 & 255, g = rgb >> 8 & 255, b = rgb & 255;
        if (tema == Nucleo.OSCURO) {
            int s = 255 - Math.max(r, Math.max(g, b)) - Math.min(r, Math.min(g, b));
            r = 24 + ((r + s) * 208 + 127) / 255;
            g = 24 + ((g + s) * 208 + 127) / 255;
            b = 24 + ((b + s) * 208 + 127) / 255;
        } else if (tema == Nucleo.SEPIA) {
            r = 48 + (r * 196 + 127) / 255;
            g = 38 + (g * 198 + 127) / 255;
            b = 26 + (b * 190 + 127) / 255;
        }
        return 0xff000000 | r << 16 | g << 8 | b;
    }

    static int milimetros(float puntos) {
        return Math.round(puntos * 25.4f / 72);
    }

    /** Página (desde 0) que pide el usuario: un número o la etiqueta de la página. -1 si no hay. */
    static int pagina(String s, int paginas, String[] etiquetas) {
        s = s.trim();
        if (etiquetas != null) for (int i = 0; i < etiquetas.length; i++) if (s.equalsIgnoreCase(etiquetas[i])) return i;
        try {
            int p = Integer.parseInt(s);
            return p >= 1 && p <= paginas ? p - 1 : -1;
        } catch (NumberFormatException e) {
            return -1;
        }
    }

    /** Solo se abren fuera direcciones que un PDF puede llevar sin peligro. */
    static boolean enlaceSeguro(String uri) {
        String u = uri.trim().toLowerCase(Locale.ROOT);
        return u.startsWith("https://") || u.startsWith("http://") || u.startsWith("ftp://") || u.startsWith("mailto:") || u.startsWith("tel:");
    }

    /** Texto cortado a mano a un ancho fijo: une las líneas de cada párrafo, que en el teléfono se volverían a partir. */
    static String reunir(String s) {
        StringBuilder r = new StringBuilder();
        String antes = "";
        for (String l : s.replace("\r", "").split("\n", -1)) {
            String t = l.trim();
            boolean sigue = antes.length() >= 55 && !t.isEmpty() && !t.matches("(-|\\*|\\d+\\.|[a-z]\\)|\\(c\\)) .*");
            r.append(sigue ? " " : r.length() == 0 ? "" : "\n").append(sigue ? t : l);
            antes = t;
        }
        return r.toString();
    }

    /** Texto copiado: los finales de línea de la maquetación no son del texto, los de párrafo sí. */
    static String copiar(String s) {
        return s.replace('\u0000', ' ').replace("\u00ad\n", "").trim();
    }
}
