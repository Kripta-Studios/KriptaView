// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.animation.PathInterpolator;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

/** Panel que sube desde abajo. Se cierra tocando fuera, arrastrándolo por la cabecera o con el gesto de volver. */
@SuppressLint("ViewConstructor")
final class Hoja extends FrameLayout {
    private final View velo;
    private final LinearLayout panel;
    private final Runnable alCerrar;
    private final int holgura;
    private VelocityTracker velocidad;
    private float y0;
    private boolean arrastra, cerrando;
    private int cabecera;

    /** `alto`: fracción de la ventana, o 0 para lo que ocupe el contenido. */
    Hoja(Context c, CharSequence titulo, View contenido, float alto, Runnable alCerrar) {
        super(c);
        this.alCerrar = alCerrar;
        holgura = ViewConfiguration.get(c).getScaledTouchSlop();
        velo = new View(c);
        velo.setBackgroundColor(0x66000000);
        velo.setContentDescription(c.getString(R.string.hoja_cerrar));
        velo.setOnClickListener(v -> cerrar());
        velo.setAlpha(0);
        addView(velo, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        panel = Ui.caja(c, true);
        GradientDrawable f = Ui.fondo(c, R.color.superficie, 0);
        float r = Ui.dp(c, 28);
        f.setCornerRadii(new float[] {r, r, r, r, 0, 0, 0, 0});
        panel.setBackground(f);
        panel.setClipToOutline(true);
        panel.setElevation(Ui.dp(c, 6));
        panel.setClickable(true); /* que los toques no lleguen al velo */
        panel.setAccessibilityPaneTitle(titulo);
        View asa = new View(c);
        asa.setBackground(Ui.fondo(c, R.color.contorno, 2));
        LinearLayout.LayoutParams pa = new LinearLayout.LayoutParams(Ui.dp(c, 32), Ui.dp(c, 4));
        pa.gravity = Gravity.CENTER_HORIZONTAL;
        pa.topMargin = Ui.dp(c, 12);
        pa.bottomMargin = Ui.dp(c, 12);
        panel.addView(asa, pa);
        cabecera = Ui.dp(c, 28);
        panel.addView(contenido, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                alto > 0 ? 0 : ViewGroup.LayoutParams.WRAP_CONTENT, alto > 0 ? 1 : 0));
        addView(panel, new Medida(alto));
        panel.setTranslationY(c.getResources().getDisplayMetrics().heightPixels);
    }

    /** La altura depende de la ventana, que cambia al girar. */
    private static final class Medida extends LayoutParams {
        final float alto;

        Medida(float alto) {
            super(MATCH_PARENT, WRAP_CONTENT, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
            this.alto = alto;
        }
    }

    @Override protected void onMeasure(int w, int h) {
        int ancho = MeasureSpec.getSize(w), alto = MeasureSpec.getSize(h);
        Medida m = (Medida) panel.getLayoutParams();
        m.width = Math.min(ancho, Ui.dp(getContext(), 640));
        m.height = m.alto > 0 ? Math.round((alto - getPaddingTop()) * m.alto) : LayoutParams.WRAP_CONTENT;
        super.onMeasure(w, h);
    }

    /** Cuánto de la parte de arriba sirve para arrastrar, además del asa. */
    void cabecera(int px) {
        cabecera = Ui.dp(getContext(), 28) + px;
    }

    void margenes(int arriba, int abajo) {
        setPadding(0, arriba, 0, 0);
        panel.setPadding(0, 0, 0, abajo);
    }

    void entrar() {
        post(() -> {
            panel.setTranslationY(panel.getHeight());
            panel.animate().translationY(0).setDuration(320).setInterpolator(new PathInterpolator(0.05f, 0.7f, 0.1f, 1));
            velo.animate().alpha(1).setDuration(200);
            panel.requestFocus();
        });
    }

    /** El gesto de volver, mientras dura: el panel se encoge y baja un poco. */
    void anunciarCierre(float progreso) {
        if (cerrando) return;
        panel.setPivotX(panel.getWidth() / 2f);
        panel.setPivotY(panel.getHeight());
        panel.setScaleX(1 - 0.06f * progreso);
        panel.setTranslationY(panel.getHeight() * 0.08f * progreso);
        velo.setAlpha(1 - 0.3f * progreso);
    }

    void cerrar() {
        if (cerrando) return;
        cerrando = true;
        velo.animate().alpha(0).setDuration(200);
        panel.animate().translationY(panel.getHeight()).setDuration(200)
                .setInterpolator(new PathInterpolator(0.3f, 0, 0.8f, 0.15f)).withEndAction(() -> {
                    ViewGroup p = (ViewGroup) getParent();
                    if (p != null) p.removeView(this);
                });
        alCerrar.run();
    }

    private boolean enCabecera(MotionEvent e) {
        float y = e.getY() - panel.getTop(), x = e.getX() - panel.getLeft();
        return y >= 0 && y < cabecera && x >= 0 && x < panel.getWidth();
    }

    @Override public boolean onInterceptTouchEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            y0 = enCabecera(e) ? e.getY() : Float.NaN;
            arrastra = false;
        } else if (e.getActionMasked() == MotionEvent.ACTION_MOVE && !Float.isNaN(y0) && e.getY() - y0 > holgura) {
            arrastra = true;
            y0 = e.getY();
        }
        return arrastra;
    }

    @SuppressLint("ClickableViewAccessibility")
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (cerrando) return true;
        if (velocidad == null) velocidad = VelocityTracker.obtain();
        velocidad.addMovement(e);
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                return !Float.isNaN(y0);
            case MotionEvent.ACTION_MOVE:
                if (!arrastra && !Float.isNaN(y0) && e.getY() - y0 > holgura) {
                    arrastra = true;
                    y0 = e.getY();
                }
                if (arrastra) {
                    float d = Math.max(0, e.getY() - y0);
                    panel.setTranslationY(d);
                    velo.setAlpha(1 - 0.8f * d / Math.max(1, panel.getHeight()));
                }
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL: {
                velocidad.computeCurrentVelocity(1000);
                float v = velocidad.getYVelocity();
                velocidad.recycle();
                velocidad = null;
                if (arrastra) {
                    boolean fuera = v > Ui.dp(getContext(), 500) || (v > -200 && panel.getTranslationY() > panel.getHeight() * 0.4f);
                    if (fuera && e.getActionMasked() == MotionEvent.ACTION_UP) {
                        cerrar();
                    } else {
                        panel.animate().translationY(0).setDuration(200);
                        velo.animate().alpha(1).setDuration(200);
                    }
                }
                arrastra = false;
                return true;
            }
            default:
                return true;
        }
    }
}
