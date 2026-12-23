// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.graphics.BlendMode;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;

import java.util.List;

/**
 * Las anotaciones sin guardar, encima de la página y como quedarán (los mismos trazos que kv_anotaciones.c). Las que ya están
 * en el documento forman parte del dibujo de la página: quitarlas o cambiarlas es taparlas hasta que se guarde.
 */
final class DibujoNotas {
    private static final Path ICONO = new Path(), LINEAS = new Path();
    static {
        ICONO.moveTo(4, 1);
        ICONO.lineTo(16, 1);
        ICONO.cubicTo(17.7f, 1, 19, 2.3f, 19, 4);
        ICONO.lineTo(19, 11);
        ICONO.cubicTo(19, 12.7f, 17.7f, 14, 16, 14);
        ICONO.lineTo(10, 14);
        ICONO.lineTo(5, 19);
        ICONO.lineTo(5, 14);
        ICONO.lineTo(4, 14);
        ICONO.cubicTo(2.3f, 14, 1, 12.7f, 1, 11);
        ICONO.lineTo(1, 4);
        ICONO.cubicTo(1, 2.3f, 2.3f, 1, 4, 1);
        ICONO.close();
        for (int i = 0; i < 3; i++) {
            LINEAS.moveTo(5, 4.7f + 2.8f * i);
            LINEAS.lineTo(i < 2 ? 15 : 11, 4.7f + 2.8f * i);
        }
    }

    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path suelto = new Path();
    private final Matrix m = new Matrix();
    private final float[] v = new float[9];
    private final double[] r = new double[2];
    private int tema, papel;
    private boolean oscuro;
    private float zoom;

    /** De puntos de la página a la vista. */
    void matriz(long s, int pagina, Matrix m) {
        Nucleo.aPantalla(s, pagina, 0, 0, r);
        double x = r[0], y = r[1];
        Nucleo.aPantalla(s, pagina, 100, 0, r);
        v[0] = (float) ((r[0] - x) / 100);
        v[3] = (float) ((r[1] - y) / 100);
        Nucleo.aPantalla(s, pagina, 0, 100, r);
        v[1] = (float) ((r[0] - x) / 100);
        v[4] = (float) ((r[1] - y) / 100);
        v[2] = (float) x;
        v[5] = (float) y;
        v[6] = v[7] = 0;
        v[8] = 1;
        m.setValues(v);
    }

    /** `trazo`: el que se está haciendo, o null. */
    void dibujar(Canvas c, long s, int pagina, Anotaciones a, Trazo trazo, int color, float grosor, int tema, int papel) {
        boolean puesta = false;
        List<Anotaciones.Ficha> v = a.fichas;
        this.tema = tema;
        oscuro = Nucleo.temaOscuro(tema);
        this.papel = papel;
        for (int i = 0; i < v.size(); i++) {
            Anotaciones.Ficha f = v.get(i);
            if (!f.pendiente() || f.pagina() != pagina) continue;
            if (!puesta) poner(c, s, pagina);
            puesta = true;
            if (f.antes != null) cambiada(c, f.antes, f.ahora);
            else nota(c, f.ahora, f.ahora.color, false);
        }
        if (trazo != null && trazo.pagina == pagina) {
            if (!puesta) poner(c, s, pagina);
            puesta = true;
            suelto.rewind();
            curva(suelto, trazo.v, 0, trazo.n);
            linea(Nucleo.color(tema, color), grosor);
            c.drawPath(suelto, p);
        }
        if (puesta) c.restore();
    }

    private void poner(Canvas c, long s, int pagina) {
        matriz(s, pagina, m);
        zoom = (float) Nucleo.zoomActual(s);
        c.save();
        c.concat(m);
    }

    private void linea(int color, float grosor) {
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeCap(Paint.Cap.ROUND);
        p.setStrokeJoin(Paint.Join.ROUND);
        p.setStrokeWidth(grosor);
        p.setColor(color);
    }

    private void relleno(int color) {
        p.setStyle(Paint.Style.FILL);
        p.setColor(color);
    }

    /** Una del documento que se ha borrado o ha cambiado de color. */
    private void cambiada(Canvas c, Nota n, Nota ahora) {
        if (ahora != null && ahora.color == n.color) return;
        boolean resalta = n.clase == Nota.RESALTADO;
        if (!resalta && n.completa() && (ahora != null || n.puntos != null)) {
            nota(c, n, ahora == null ? -1 : ahora.color, true); /* la nueva, o el papel, tapa la de antes */
            return;
        }
        /* de las que traía el documento solo se sabe la caja: si es de varios renglones, no se puede rellenar */
        boolean cabe = n.puntos != null || n.y1 - n.y0 < 30;
        if (resalta && (ahora == null || cabe) && deshacer(c, n)) {
            if (ahora != null) nota(c, ahora, ahora.color, true);
            return;
        }
        if (ahora == null) {
            relleno((papel & 0xffffff) | 0xc0000000);
            c.drawRect(n.x0, n.y0, n.x1, n.y1, p);
        }
        linea(Nucleo.color(tema, ahora == null ? 0x808080 : ahora.color), (ahora == null ? 1.5f : 6) / zoom);
        if (ahora == null) p.setPathEffect(new DashPathEffect(new float[] {6 / zoom, 5 / zoom}, 0));
        c.drawRect(n.x0, n.y0, n.x1, n.y1, p);
        p.setPathEffect(null);
    }

    /** Quita un resaltado de lo ya dibujado dividiendo por lo que se multiplicó. false: no queda color que recuperar. */
    private boolean deshacer(Canvas c, Nota n) {
        if (n.color < 0 || oscuro) return false;
        int k = multiplica(n);
        if (Math.min(k >> 16 & 255, Math.min(k >> 8 & 255, k & 255)) < 90) return false;
        relleno(k ^ 0xffffff);
        p.setBlendMode(BlendMode.COLOR_DODGE);
        c.drawPath(marcas(n), p);
        p.setBlendMode(null);
        return true;
    }

    /** `rgb` -1: del color del papel, para taparla. `encima`: hay otra igual debajo. */
    private void nota(Canvas c, Nota n, int rgb, boolean encima) {
        int color = rgb < 0 ? papel : Nucleo.color(tema, rgb);
        float mas = encima ? 1 / zoom : 0; /* que no asome el borde de la de debajo */
        if (n.clase == Nota.RESALTADO || (n.puntos == null && n.clase != Nota.ICONO)) {
            relleno(oscuro ? Nucleo.color(tema, mezcla(n)) : multiplica(n));
            p.setBlendMode(oscuro ? BlendMode.LIGHTEN : BlendMode.MULTIPLY);
            c.drawPath(marcas(n), p);
            p.setBlendMode(null);
        } else if (n.clase == Nota.ICONO) {
            c.save();
            c.translate(n.x0, n.y0);
            c.scale((n.x1 - n.x0) / 20, (n.y1 - n.y0) / 20);
            relleno(color);
            c.drawPath(ICONO, p);
            int b = Nucleo.color(tema, (int) ((rgb >> 16 & 255) * 0.45f) << 16 | (int) ((rgb >> 8 & 255) * 0.45f) << 8 | (int) ((rgb & 255) * 0.45f));
            linea(b, 1);
            c.drawPath(ICONO, p);
            c.drawPath(LINEAS, p);
            c.restore();
        } else if (n.clase == Nota.TRAZO) {
            linea(color, n.grosor + mas);
            if (!(n.dibujo instanceof Path)) {
                Path q = new Path();
                for (int t = 0, i = 0; t < n.tramos.length; i += n.tramos[t++]) curva(q, n.puntos, i, n.tramos[t]);
                n.dibujo = q;
            }
            c.drawPath((Path) n.dibujo, p);
        } else {
            float t = n.clase == Nota.SUBRAYADO ? 0.08f : 0.42f;
            float[] q = n.puntos;
            for (int i = 0; i + 7 < q.length; i += 8) {
                float alto = (float) Math.hypot(q[i] - q[i + 6], q[i + 1] - q[i + 7]);
                linea(color, Math.max(alto * 0.06f, 0.5f) + mas);
                p.setStrokeCap(Paint.Cap.BUTT);
                c.drawLine(q[i + 6] + t * (q[i] - q[i + 6]), q[i + 7] + t * (q[i + 1] - q[i + 7]),
                        q[i + 4] + t * (q[i + 2] - q[i + 4]), q[i + 5] + t * (q[i + 3] - q[i + 5]), p);
            }
        }
    }

    private static int mezcla(Nota n) {
        int r = 0;
        for (int i = 16; i >= 0; i -= 8) r |= Math.round(255 * (1 - n.opacidad) + (n.color >> i & 255) * n.opacidad) << i;
        return r;
    }

    /** Por lo que multiplica al papel un resaltado. */
    private int multiplica(Nota n) {
        int k = Nucleo.color(tema, mezcla(n)), r = 0xff000000;
        for (int i = 16; i >= 0; i -= 8) r |= Math.min(255, (k >> i & 255) * 255 / Math.max(1, papel >> i & 255)) << i;
        return r;
    }

    /** Todos los renglones de una vez: donde se tocan no se oscurece dos veces. */
    private Path marcas(Nota n) {
        suelto.rewind();
        float[] q = n.puntos;
        if (q == null) suelto.addRect(n.x0, n.y0, n.x1, n.y1, Path.Direction.CW);
        for (int i = 0; q != null && i + 7 < q.length; i += 8) {
            suelto.moveTo(q[i], q[i + 1]);
            for (int k = 2; k < 8; k += 2) suelto.lineTo(q[i + k], q[i + k + 1]);
            suelto.close();
        }
        return suelto;
    }

    /** Suave y pasando por todos los puntos (Catmull-Rom). */
    private static void curva(Path s, float[] v, int de, int n) {
        if (n == 0) return;
        int a = de, z = de + n - 1;
        s.moveTo(v[a * 2], v[a * 2 + 1]);
        if (n == 1) s.lineTo(v[a * 2] + 0.01f, v[a * 2 + 1]);
        for (int i = a; i < z; i++) {
            int o = Math.max(a, i - 1) * 2, p = i * 2, q = p + 2, u = Math.min(z, i + 2) * 2;
            s.cubicTo(v[p] + (v[q] - v[o]) / 6, v[p + 1] + (v[q + 1] - v[o + 1]) / 6,
                    v[q] - (v[u] - v[p]) / 6, v[q + 1] - (v[u + 1] - v[p + 1]) / 6, v[q], v[q + 1]);
        }
    }
}
