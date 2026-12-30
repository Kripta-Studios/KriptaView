// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.Comparator;

/** Versión, licencia y avisos de lo que lleva dentro la aplicación; con AVISO, el texto de uno de ellos. */
public final class ActividadAcerca extends Actividad {
    private static final String AVISO = "aviso", CARPETA = "avisos", CODIGO = "https://github.com/Kripta-Studios/KriptaView";

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        String aviso = getIntent().getStringExtra(AVISO);
        LinearLayout raiz = Ui.caja(this, true), barra = Ui.caja(this, false), l = Ui.caja(this, true);
        raiz.setBackgroundColor(getColor(R.color.superficie));
        barra.addView(Ui.icono(this, R.drawable.ic_atras, R.string.atras, v -> finish()));
        TextView titulo = Ui.unaLinea(Ui.texto(this, 20, R.color.texto, false), TextUtils.TruncateAt.END);
        titulo.setText(aviso == null ? getString(R.string.acerca) : nombre(aviso));
        titulo.setPaddingRelative(Ui.dp(this, 8), 0, Ui.dp(this, 8), 0);
        if (Build.VERSION.SDK_INT >= 28) titulo.setAccessibilityHeading(true);
        barra.addView(titulo, Ui.reparte());
        raiz.addView(barra);
        ScrollView s = new ScrollView(this);
        s.setClipToPadding(false);
        s.addView(l);
        raiz.addView(s, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        try {
            if (aviso == null) resumen(l);
            else parrafo(l, 13, R.color.texto, Formato.reunir(leer(aviso))).setTextIsSelectable(true);
        } catch (IOException | PackageManager.NameNotFoundException e) {
            throw new IllegalStateException(e); /* son de este mismo APK */
        }
        raiz.setOnApplyWindowInsetsListener((v, w) -> {
            int a, z, i, d;
            if (Build.VERSION.SDK_INT >= 30) {
                Insets m = w.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                a = m.top; z = m.bottom; i = m.left; d = m.right;
            } else {
                a = w.getSystemWindowInsetTop(); z = w.getSystemWindowInsetBottom();
                i = w.getSystemWindowInsetLeft(); d = w.getSystemWindowInsetRight();
            }
            int p = Ui.dp(this, 4), m = Ui.dp(this, 20);
            barra.setPadding(i + p, a + p, d + p, p);
            s.setPadding(i + m, 0, d + m, z + m);
            return w;
        });
        setContentView(raiz);
    }

    private void resumen(LinearLayout l) throws IOException, PackageManager.NameNotFoundException {
        parrafo(l, 24, R.color.texto, getString(R.string.nombre));
        parrafo(l, 15, R.color.texto_suave, getString(R.string.version_n, getPackageManager().getPackageInfo(getPackageName(), 0).versionName));
        parrafo(l, 15, R.color.texto, getString(R.string.licencia_texto));
        parrafo(l, 13, R.color.texto_suave, getString(R.string.nombres_texto));
        TextView codigo = Ui.boton(this, R.string.codigo_fuente, false, v -> {
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(CODIGO)).addCategory(Intent.CATEGORY_BROWSABLE));
            } catch (ActivityNotFoundException e) {
                Toast.makeText(this, CODIGO, Toast.LENGTH_LONG).show();
            }
        });
        codigo.setPaddingRelative(Ui.dp(this, 4), 0, Ui.dp(this, 16), 0);
        l.addView(codigo, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        parrafo(l, 13, R.color.texto_suave, getString(R.string.avisos));
        String[] avisos = getAssets().list(CARPETA);
        Arrays.sort(avisos, Comparator.comparingInt(f -> Integer.parseInt(f.substring(0, f.indexOf('_')))));
        for (String f : avisos) {
            TextView t = Ui.texto(this, 16, R.color.texto, false);
            t.setText(nombre(f));
            t.setGravity(Gravity.CENTER_VERTICAL);
            t.setMinHeight(Ui.dp(this, 52));
            t.setPaddingRelative(Ui.dp(this, 4), Ui.dp(this, 8), Ui.dp(this, 4), Ui.dp(this, 8));
            t.setBackground(Ui.pulsable(this, 0, 16));
            t.setOnClickListener(v -> startActivity(new Intent(this, ActividadAcerca.class).putExtra(AVISO, f)));
            Ui.comoBoton(t);
            l.addView(t, Ui.ancho(this, 0));
        }
    }

    private static TextView parrafo(LinearLayout l, float sp, int color, String s) {
        Context c = l.getContext();
        TextView t = Ui.texto(c, sp, color, false);
        t.setText(s);
        t.setPaddingRelative(Ui.dp(c, 4), Ui.dp(c, 8), Ui.dp(c, 4), 0);
        l.addView(t);
        return t;
    }

    /** compilar.sh los numera para ordenarlos: «2_LICENSE.txt». */
    private static String nombre(String f) {
        return f.substring(f.indexOf('_') + 1, f.lastIndexOf('.')).replace('_', ' ');
    }

    private String leer(String f) throws IOException {
        try (InputStream e = getAssets().open(CARPETA + "/" + f)) {
            ByteArrayOutputStream s = new ByteArrayOutputStream();
            byte[] b = new byte[1 << 14];
            for (int n; (n = e.read(b)) > 0; ) s.write(b, 0, n);
            return s.toString("UTF-8");
        }
    }
}
