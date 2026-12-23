// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

/** Los colores con que se ve la página: los suyos, tres ya hechos o el fondo que se quiera. */
final class PanelColor extends LinearLayout {
    private static final int OTRO = 4;

    private final Ui.AlElegir al;
    private final LinearLayout propio;
    private final TextView muestra;
    private final float[] tono = new float[3];

    /** `rgb`: el último fondo elegido a mano. */
    PanelColor(Context c, int tema, int rgb, Ui.AlElegir al) {
        super(c);
        this.al = al;
        setOrientation(VERTICAL);
        Color.colorToHSV(0xff000000 | rgb, tono);
        boolean suyo = tema > Nucleo.INVERTIDO;
        addView(Ui.selector(c, new int[] {R.string.color_original, R.string.color_sepia, R.string.color_gris, R.string.color_invertido, R.string.color_otro},
                null, suyo ? OTRO : tema, this::elegir), Ui.ancho(c, 0));

        propio = Ui.caja(c, true);
        muestra = Ui.texto(c, 15, R.color.texto, false);
        muestra.setText(R.string.color_muestra);
        muestra.setGravity(Gravity.CENTER);
        muestra.setMinHeight(Ui.dp(c, 56));
        propio.addView(muestra, Ui.ancho(c, 12));
        barra(R.string.color_tono, 0, 360);
        barra(R.string.color_saturacion, 1, 100);
        barra(R.string.color_brillo, 2, 100);
        propio.setVisibility(suyo ? VISIBLE : GONE);
        addView(propio);
        probar();
    }

    private void elegir(int i) {
        propio.setVisibility(i == OTRO ? VISIBLE : GONE);
        al.elegir(i == OTRO ? probar() : i);
    }

    /** Enseña el fondo elegido en la muestra. Devuelve el tema. */
    private int probar() {
        int t = Nucleo.temaPropio(Color.HSVToColor(tono));
        GradientDrawable d = Ui.fondo(getContext(), R.color.superficie, 12);
        d.setColor(Nucleo.color(t, 0xffffff));
        d.setStroke(Ui.dp(getContext(), 1), getContext().getColor(R.color.contorno));
        muestra.setBackground(d);
        muestra.setTextColor(Nucleo.color(t, 0));
        return t;
    }

    private void barra(int nombre, int cual, int tope) {
        Context c = getContext();
        LinearLayout fila = Ui.caja(c, false);
        TextView t = Ui.texto(c, 15, R.color.texto, false);
        t.setText(nombre);
        t.setPadding(Ui.dp(c, 4), 0, 0, 0);
        SeekBar b = new SeekBar(c);
        b.setMax(tope);
        b.setProgress(Math.round(cual == 0 ? tono[0] : tono[cual] * 100));
        b.setContentDescription(c.getString(nombre));
        t.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        b.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            private boolean arrastrando;

            @Override public void onProgressChanged(SeekBar s, int v, boolean suyo) {
                tono[cual] = cual == 0 ? v % 360 : v / 100f;
                int tema = probar();
                if (!arrastrando) al.elegir(tema);
            }

            @Override public void onStartTrackingTouch(SeekBar s) { arrastrando = true; }

            @Override public void onStopTrackingTouch(SeekBar s) {
                arrastrando = false;
                al.elegir(probar());
            }
        });
        fila.addView(t, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));
        fila.addView(b, new LayoutParams(0, Ui.dp(c, 48), 2));
        propio.addView(fila);
    }
}
