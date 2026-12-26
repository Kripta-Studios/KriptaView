// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.Objects;

/** Una anotación, del documento o por guardar. No se modifica: cambiarla da otra. En puntos de la página como se ve. */
final class Nota extends Caja {
    /* como kv_nota_clase */
    static final int OTRA = 0, RESALTADO = 1, SUBRAYADO = 2, TACHADO = 3, ICONO = 4, TEXTO = 5, TRAZO = 6;
    /** Los de resaltar y los demás; el primero, el que se usa si no se elige. */
    static final int[] CLAROS = {0xffdc38, 0x7ed87e, 0x7cc0ff, 0xff8fbc}, VIVOS = {0x245fbb, 0xc43830, 0x2a8a4a, 0x202020};
    static final int SUBRAYAR = 0x2866cd, TACHAR = 0xc43830, AMARILLA = 0xffd85c;
    static final float LADO_ICONO = 24, GROSOR = 2;

    int pagina, clase;
    /** Para cambiarla cuando ya está en el documento; 0: no se puede o no está. */
    int id;
    /** 0xRRGGBB; -1: no lo dice. */
    int color = -1;
    float opacidad = 1, grosor;
    String tipo, autor, texto, fecha;
    /** Marcas: ocho números por renglón (x, y de cada esquina). Trazo: x, y de cada punto. Las leídas no lo traen. */
    float[] puntos;
    /** Trazo: cuántos puntos tiene cada tramo. */
    int[] tramos;
    /** Lo que quiera guardarse quien la dibuja. */
    Object dibujo;

    private static Nota nueva(int clase, int pagina, int color, String texto) {
        Nota n = new Nota();
        n.clase = clase;
        n.pagina = pagina;
        n.color = color;
        n.texto = texto;
        return n;
    }

    /** Resaltar, subrayar o tachar. `cuadros`: Nucleo.textoCuadros. */
    static Nota marca(int clase, int pagina, int color, float[] cuadros, String texto) {
        Nota n = nueva(clase, pagina, color, texto);
        if (clase == RESALTADO) n.opacidad = 0.45f;
        n.puntos = cuadros;
        n.medir(0);
        return n;
    }

    /** Un comentario suelto con la punta en ese sitio; entero dentro de la página. */
    static Nota icono(int pagina, float x, float y, float ancho, float alto, String texto) {
        Nota n = nueva(ICONO, pagina, AMARILLA, texto);
        x = Math.max(0, Math.min(x - LADO_ICONO / 4, ancho - LADO_ICONO));
        y = Math.max(0, Math.min(y - LADO_ICONO, alto - LADO_ICONO));
        n.poner(x, y, x + LADO_ICONO, y + LADO_ICONO);
        return n;
    }

    static Nota trazo(int pagina, int color, float grosor, float[] tramo) {
        Nota n = nueva(TRAZO, pagina, color, null);
        n.grosor = grosor;
        n.puntos = tramo;
        n.tramos = new int[] {tramo.length / 2};
        n.medir(grosor / 2);
        return n;
    }

    /** La misma con un tramo más. */
    Nota conTramo(float[] tramo) {
        Nota n = con(color, texto);
        n.puntos = Arrays.copyOf(puntos, puntos.length + tramo.length);
        System.arraycopy(tramo, 0, n.puntos, puntos.length, tramo.length);
        n.tramos = Arrays.copyOf(tramos, tramos.length + 1);
        n.tramos[tramos.length] = tramo.length / 2;
        n.medir(grosor / 2);
        return n;
    }

    Nota con(int color, String texto) {
        Nota n = nueva(clase, pagina, color, texto);
        n.id = id;
        n.opacidad = opacidad;
        n.grosor = grosor;
        n.tipo = tipo;
        n.autor = autor;
        n.fecha = fecha;
        n.puntos = puntos;
        n.tramos = tramos;
        n.poner(x0, y0, x1, y1);
        return n;
    }

    private void medir(float m) {
        poner(Float.MAX_VALUE, Float.MAX_VALUE, -Float.MAX_VALUE, -Float.MAX_VALUE);
        for (int i = 0; i < puntos.length; i += 2) {
            poner(Math.min(x0, puntos[i] - m), Math.min(y0, puntos[i + 1] - m), Math.max(x1, puntos[i] + m), Math.max(y1, puntos[i + 1] + m));
        }
    }

    boolean marca() { return clase >= RESALTADO && clase <= TACHADO; }

    /** Si se sabe todo lo que hace falta para volver a crearla. */
    boolean completa() { return clase == ICONO || puntos != null; }

    boolean conTexto() { return texto != null && !texto.isEmpty(); }

    /** Una nueva no tiene tipo todavía; las del documento sin `id` están bloqueadas. */
    boolean cambiable() { return id > 0 || (tipo == null && clase != OTRA && completa()); }

    /** Si hay algo que enseñar o que hacer al tocarla. */
    boolean tocable(boolean seGuarda) { return (conTexto() || (seGuarda && cambiable())) && x1 > x0 && y1 > y0; }

    /** Los colores entre los que se elige; el primero, el de su clase. */
    static int[] colores(int clase) {
        int[] v = (clase == RESALTADO || clase == ICONO ? CLAROS : VIVOS).clone();
        if (clase == ICONO) v[0] = AMARILLA;
        else if (clase == SUBRAYADO || clase == TACHADO) v[0] = SUBRAYAR;
        return v;
    }

    boolean mismoDibujo(Nota n) { return puntos == n.puntos || Arrays.equals(puntos, n.puntos); }

    static boolean igual(Nota a, Nota b) {
        return a == b || (a != null && b != null && a.color == b.color && a.mismoDibujo(b)
                && Objects.equals(a.conTexto() ? a.texto : null, b.conTexto() ? b.texto : null));
    }

    /** De una marca de varios renglones o de un trazo, lo dibujado y no la caja entera. */
    @Override float distancia(float x, float y) {
        float d = super.distancia(x, y);
        if (puntos == null) return d;
        float mejor = Float.MAX_VALUE;
        if (marca()) {
            Caja c = new Caja();
            for (int i = 0; i + 7 < puntos.length; i += 8) {
                c.poner(puntos[i], puntos[i + 1], puntos[i], puntos[i + 1]);
                for (int k = i + 2; k < i + 8; k += 2) {
                    c.poner(Math.min(c.x0, puntos[k]), Math.min(c.y0, puntos[k + 1]), Math.max(c.x1, puntos[k]), Math.max(c.y1, puntos[k + 1]));
                }
                mejor = Math.min(mejor, c.distancia(x, y));
            }
            return mejor;
        }
        for (int t = 0, p = 0; t < tramos.length; p += tramos[t++] * 2) {
            for (int i = p; i < p + tramos[t] * 2; i += 2) {
                int q = Math.min(i + 2, p + tramos[t] * 2 - 2);
                float vx = puntos[q] - puntos[i], vy = puntos[q + 1] - puntos[i + 1], l = vx * vx + vy * vy;
                float k = l == 0 ? 0 : Math.max(0, Math.min(1, ((x - puntos[i]) * vx + (y - puntos[i + 1]) * vy) / l));
                mejor = Math.min(mejor, (float) Math.hypot(puntos[i] + k * vx - x, puntos[i + 1] + k * vy - y));
            }
        }
        return Math.max(0, mejor - grosor / 2);
    }

    /** Las de una página, como las da el núcleo. Bloquea. */
    static Nota[] leer(long s, int pagina) {
        Object[] r = Nucleo.notas(s, pagina);
        int[] a = (int[]) r[0];
        float[] b = (float[]) r[1];
        Object[][] t = {(Object[]) r[2], (Object[]) r[3], (Object[]) r[4], (Object[]) r[5]};
        Nota[] v = new Nota[t[0].length];
        for (int i = 0; i < v.length; i++) {
            Nota n = v[i] = new Nota();
            n.pagina = pagina;
            n.clase = a[i * 3];
            n.id = a[i * 3 + 1];
            n.color = a[i * 3 + 2];
            n.poner(b[i * 5], b[i * 5 + 1], b[i * 5 + 2], b[i * 5 + 3]);
            n.opacidad = b[i * 5 + 4];
            n.tipo = Nucleo.cadena((byte[]) t[0][i]);
            n.autor = Nucleo.cadena((byte[]) t[1][i]);
            n.texto = Nucleo.cadena((byte[]) t[2][i]);
            n.fecha = Nucleo.cadena((byte[]) t[3][i]);
        }
        return v;
    }

    /* ---------- a un fichero, por si el sistema cierra la aplicación ---------- */

    /** Un texto de cualquier largo, o null: `writeUTF` no pasa de 64 KB. */
    static void escribir(DataOutputStream s, String x) throws IOException {
        byte[] b = x == null ? null : Nucleo.utf8(x);
        s.writeInt(b == null ? -1 : b.length);
        if (b != null) s.write(b);
    }

    static String leerTexto(DataInputStream e) throws IOException {
        int l = e.readInt();
        if (l < 0) return null;
        byte[] b = new byte[l];
        e.readFully(b);
        return Nucleo.cadena(b);
    }

    static void escribir(DataOutputStream s, Nota n) throws IOException {
        s.writeBoolean(n != null);
        if (n == null) return;
        for (int x : new int[] {n.pagina, n.clase, n.id, n.color}) s.writeInt(x);
        for (float x : new float[] {n.x0, n.y0, n.x1, n.y1, n.opacidad, n.grosor}) s.writeFloat(x);
        for (String x : new String[] {n.tipo, n.autor, n.texto, n.fecha}) escribir(s, x);
        s.writeInt(n.puntos == null ? -1 : n.puntos.length);
        if (n.puntos != null) for (float x : n.puntos) s.writeFloat(x);
        s.writeInt(n.tramos == null ? -1 : n.tramos.length);
        if (n.tramos != null) for (int x : n.tramos) s.writeInt(x);
    }

    static Nota leer(DataInputStream e) throws IOException {
        if (!e.readBoolean()) return null;
        Nota n = new Nota();
        n.pagina = e.readInt();
        n.clase = e.readInt();
        n.id = e.readInt();
        n.color = e.readInt();
        n.poner(e.readFloat(), e.readFloat(), e.readFloat(), e.readFloat());
        n.opacidad = e.readFloat();
        n.grosor = e.readFloat();
        n.tipo = leerTexto(e);
        n.autor = leerTexto(e);
        n.texto = leerTexto(e);
        n.fecha = leerTexto(e);
        int l = e.readInt();
        if (l >= 0) n.puntos = new float[l];
        for (int i = 0; i < l; i++) n.puntos[i] = e.readFloat();
        l = e.readInt();
        if (l >= 0) n.tramos = new int[l];
        for (int i = 0; i < l; i++) n.tramos[i] = e.readInt();
        return n;
    }
}
