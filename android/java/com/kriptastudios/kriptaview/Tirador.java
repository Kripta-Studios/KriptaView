// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.view.MotionEvent;
import android.view.View;

import java.util.Collections;

/** Tirador del borde derecho para recorrer el documento deprisa. Se mueve por traslación: no se redibuja. */
@SuppressLint("ViewConstructor")
final class Tirador extends View {
    interface AlArrastrar {
        /** `fraccion` del recorrido; `fin`: se ha soltado. */
        void arrastrar(float fraccion, boolean fin);
    }

    static final int ANCHO = 48, ALTO = 64;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final AlArrastrar al;
    private final int fondo, activo, trazo;
    private int pista0, pista1;
    private float agarre;
    boolean arrastrando;

    Tirador(Context c, AlArrastrar al) {
        super(c);
        this.al = al;
        fondo = c.getColor(R.color.superficie_mas_alta);
        activo = c.getColor(R.color.acento);
        trazo = c.getColor(R.color.texto_suave);
        setContentDescription(c.getString(R.string.desplazar));
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO); /* TalkBack tiene el desplazamiento y «ir a página» */
        setVisibility(GONE);
    }

    void pista(int arriba, int abajo) {
        pista0 = arriba;
        pista1 = Math.max(arriba + 1, abajo - Ui.dp(getContext(), ALTO));
    }

    void poner(double fraccion) {
        setTranslationY((float) (pista0 + (pista1 - pista0) * Math.max(0, Math.min(1, fraccion))));
    }

    @Override protected void onLayout(boolean c, int l, int t, int r, int b) {
        /* el gesto de volver nace en este mismo borde */
        setSystemGestureExclusionRects(Collections.singletonList(new Rect(0, 0, r - l, b - t)));
    }

    @Override protected void onDraw(Canvas c) {
        float d = getResources().getDisplayMetrics().density, w = getWidth(), h = getHeight(), x = w - 26 * d, m = h / 2;
        p.setStyle(Paint.Style.FILL);
        p.setColor(arrastrando ? activo : fondo);
        c.drawRoundRect(x, 8 * d, w + 20 * d, h - 8 * d, 20 * d, 20 * d, p);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(2 * d);
        p.setStrokeCap(Paint.Cap.ROUND);
        p.setColor(arrastrando ? fondo : trazo);
        float cx = w - 12 * d, k = 4 * d;
        c.drawLine(cx - k, m - 5 * d, cx, m - 9 * d, p);
        c.drawLine(cx, m - 9 * d, cx + k, m - 5 * d, p);
        c.drawLine(cx - k, m + 5 * d, cx, m + 9 * d, p);
        c.drawLine(cx, m + 9 * d, cx + k, m + 5 * d, p);
    }

    @SuppressLint("ClickableViewAccessibility")
    @Override public boolean onTouchEvent(MotionEvent e) {
        float y = e.getRawY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                arrastrando = true;
                agarre = y - getTranslationY();
                getParent().requestDisallowInterceptTouchEvent(true);
                invalidate();
                return true;
            case MotionEvent.ACTION_MOVE:
                al.arrastrar(Math.max(0, Math.min(1, (y - agarre - pista0) / (pista1 - pista0))), false);
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                arrastrando = false;
                invalidate();
                al.arrastrar(-1, true);
                return true;
            default:
                return true;
        }
    }
}
