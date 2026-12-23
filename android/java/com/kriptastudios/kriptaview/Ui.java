// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Las cuatro piezas con las que está hecha la interfaz. Los colores salen de los del sistema (res/values-v31). */
final class Ui {
    private Ui() {}

    static int dp(Context c, float x) {
        return Math.round(x * c.getResources().getDisplayMetrics().density);
    }

    static GradientDrawable fondo(Context c, int color, float radio) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(c.getColor(color));
        d.setCornerRadius(dp(c, radio));
        return d;
    }

    /** Fondo que se puede pulsar; `color` 0 = transparente. */
    static Drawable pulsable(Context c, int color, float radio) {
        GradientDrawable mascara = new GradientDrawable();
        mascara.setColor(0xffffffff);
        mascara.setCornerRadius(dp(c, radio));
        int onda = (c.getColor(R.color.acento) & 0xffffff) | 0x29000000;
        return new RippleDrawable(ColorStateList.valueOf(onda), color == 0 ? null : fondo(c, color, radio), mascara);
    }

    static ImageButton icono(Context c, int icono, int texto, View.OnClickListener al) {
        ImageButton b = new ImageButton(c);
        if (icono != 0) b.setImageResource(icono);
        b.setImageTintList(ColorStateList.valueOf(c.getColor(R.color.texto)));
        b.setBackground(pulsable(c, 0, 24));
        b.setScaleType(ImageView.ScaleType.CENTER);
        b.setContentDescription(c.getString(texto));
        b.setTooltipText(c.getString(texto));
        b.setOnClickListener(al);
        b.setLayoutParams(new LinearLayout.LayoutParams(dp(c, 48), dp(c, 48)));
        return b;
    }

    static TextView texto(Context c, float sp, int color, boolean medio) {
        TextView t = new TextView(c);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(c.getColor(color));
        if (medio) t.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        return t;
    }

    static TextView unaLinea(TextView t, TextUtils.TruncateAt corte) {
        t.setSingleLine(true);
        t.setEllipsize(corte);
        return t;
    }

    static TextView boton(Context c, int texto, boolean lleno, View.OnClickListener al) {
        TextView b = texto(c, 15, lleno ? R.color.sobre_acento : R.color.acento, true);
        b.setText(texto);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(dp(c, 48));
        b.setPadding(dp(c, 24), dp(c, 8), dp(c, 24), dp(c, 8));
        b.setBackground(pulsable(c, lleno ? R.color.acento : 0, 24));
        b.setOnClickListener(al);
        comoBoton(b);
        return b;
    }

    /** Un texto que TalkBack anuncia como botón. */
    static void comoBoton(View v) {
        v.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public void onInitializeAccessibilityNodeInfo(View h, android.view.accessibility.AccessibilityNodeInfo n) {
                super.onInitializeAccessibilityNodeInfo(h, n);
                n.setClassName("android.widget.Button");
            }
        });
        v.setFocusable(true);
    }

    static LinearLayout caja(Context c, boolean vertical) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(vertical ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
        if (!vertical) l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }

    static LinearLayout.LayoutParams reparte() {
        return new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
    }

    static LinearLayout.LayoutParams ancho(Context c, float arriba) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        p.topMargin = dp(c, arriba);
        return p;
    }

    static FrameLayout.LayoutParams marco(int w, int h, int donde) {
        return new FrameLayout.LayoutParams(w, h, donde);
    }

    interface AlElegir {
        void elegir(int i);
    }

    /** Selector de una opción entre varias, en una fila. */
    static LinearLayout selector(Context c, int[] textos, int[] iconos, int elegido, AlElegir al) {
        LinearLayout l = caja(c, false);
        l.setBackground(fondo(c, R.color.superficie_mas_alta, 24));
        int n = textos.length;
        for (int i = 0; i < n; i++) {
            TextView t = texto(c, 13, R.color.texto, true);
            /* con la letra del sistema al doble, una palabra no cabría en su parte */
            t.setTextSize(TypedValue.COMPLEX_UNIT_PX, Math.min(t.getTextSize(), dp(c, 13) * 1.6f));
            t.setText(textos[i]);
            t.setGravity(Gravity.CENTER);
            t.setMaxLines(2);
            t.setMinHeight(dp(c, 48));
            t.setPadding(dp(c, 4), dp(c, 6), dp(c, 4), dp(c, 6));
            if (iconos != null) {
                t.setCompoundDrawablesRelativeWithIntrinsicBounds(0, iconos[i], 0, 0);
                t.setCompoundDrawablePadding(dp(c, 2));
            }
            final int k = i;
            t.setAccessibilityDelegate(new View.AccessibilityDelegate() {
                @Override public void onInitializeAccessibilityNodeInfo(View h, android.view.accessibility.AccessibilityNodeInfo m) {
                    super.onInitializeAccessibilityNodeInfo(h, m);
                    m.setClassName("android.widget.RadioButton");
                    m.setCheckable(true);
                    m.setChecked(h.isSelected());
                }
            });
            t.setFocusable(true);
            t.setOnClickListener(v -> {
                marcar(l, k);
                al.elegir(k);
            });
            l.addView(t, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1));
        }
        marcar(l, elegido);
        return l;
    }

    static void marcar(LinearLayout selector, int elegido) {
        Context c = selector.getContext();
        for (int i = 0; i < selector.getChildCount(); i++) {
            TextView t = (TextView) selector.getChildAt(i);
            boolean si = i == elegido;
            t.setSelected(si);
            int color = c.getColor(si ? R.color.sobre_acento_suave : R.color.texto_suave);
            t.setTextColor(color);
            t.setCompoundDrawableTintList(ColorStateList.valueOf(color));
            t.setBackground(pulsable(c, si ? R.color.acento_suave : 0, 24));
        }
    }

    static void aparecer(View v, boolean si, long dura) {
        v.animate().cancel();
        if (si) {
            if (v.getVisibility() != View.VISIBLE) {
                v.setAlpha(0);
                v.setVisibility(View.VISIBLE);
            }
            v.animate().alpha(1).setDuration(dura).withEndAction(null);
        } else if (v.getVisibility() == View.VISIBLE) {
            v.animate().alpha(0).setDuration(dura).withEndAction(() -> v.setVisibility(View.GONE));
        }
    }
}
