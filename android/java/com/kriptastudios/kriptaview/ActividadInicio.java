// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.text.TextUtils;
import android.text.format.DateUtils;
import android.util.LruCache;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import java.util.ArrayList;
import java.util.List;

/** Pantalla de inicio: los documentos recientes, por donde iban, y el botón de abrir. */
public final class ActividadInicio extends Actividad {
    private static final int ABRIR = 1;
    /** El de escribir hace falta para guardar los formularios en su sitio. */
    static final int PERMISOS = Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION;

    private List<Recientes.Entrada> lista = new ArrayList<>();
    private final LruCache<String, Bitmap> miniaturas = new LruCache<>(40);
    private final Lista adaptador = new Lista();
    private GridView rejilla;
    private LinearLayout vacio;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        FrameLayout raiz = new FrameLayout(this);
        raiz.setBackgroundColor(getColor(R.color.superficie));

        rejilla = new GridView(this);
        rejilla.setNumColumns(GridView.AUTO_FIT);
        rejilla.setColumnWidth(Ui.dp(this, 320));
        rejilla.setStretchMode(GridView.STRETCH_COLUMN_WIDTH);
        rejilla.setClipToPadding(false);
        /* al tocar ya hay onda en la fila; esto es para saber dónde se está con el teclado */
        android.graphics.drawable.StateListDrawable foco = new android.graphics.drawable.StateListDrawable();
        foco.addState(new int[] {android.R.attr.state_focused, -android.R.attr.state_pressed}, Ui.fondo(this, R.color.superficie_mas_alta, 20));
        rejilla.setSelector(foco);
        rejilla.setAdapter(adaptador);
        rejilla.setVerticalSpacing(Ui.dp(this, 4));
        rejilla.setOnItemClickListener((a, v, i, id) -> abrir(Uri.parse(lista.get(i).uri), 0));

        TextView titulo = Ui.texto(this, 32, R.color.texto, false);
        titulo.setText(R.string.nombre);
        titulo.setPadding(Ui.dp(this, 24), Ui.dp(this, 28), Ui.dp(this, 24), Ui.dp(this, 16));
        if (Build.VERSION.SDK_INT >= 28) titulo.setAccessibilityHeading(true);

        LinearLayout columna = Ui.caja(this, true);
        LinearLayout arriba = Ui.caja(this, false);
        arriba.addView(titulo, Ui.reparte());
        arriba.addView(Ui.icono(this, R.drawable.ic_ajustes, R.string.aspecto, this::elegirAspecto));
        arriba.addView(Ui.icono(this, R.drawable.ic_info, R.string.acerca, v -> startActivity(new Intent(this, ActividadAcerca.class))));
        arriba.setPaddingRelative(0, 0, Ui.dp(this, 12), 0);
        columna.addView(arriba);
        columna.addView(rejilla, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        raiz.addView(columna);

        vacio = Ui.caja(this, true);
        vacio.setGravity(Gravity.CENTER);
        ImageView dibujo = new ImageView(this);
        dibujo.setImageResource(R.drawable.icono_mono);
        dibujo.setImageTintList(android.content.res.ColorStateList.valueOf(getColor(R.color.contorno)));
        dibujo.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        vacio.addView(dibujo, new LinearLayout.LayoutParams(Ui.dp(this, 160), Ui.dp(this, 160)));
        TextView t = Ui.texto(this, 20, R.color.texto, false);
        t.setText(R.string.vacio_titulo);
        t.setGravity(Gravity.CENTER);
        vacio.addView(t);
        TextView s = Ui.texto(this, 15, R.color.texto_suave, false);
        s.setText(R.string.vacio_texto);
        s.setGravity(Gravity.CENTER);
        s.setMaxWidth(Ui.dp(this, 300));
        s.setPadding(0, Ui.dp(this, 8), 0, Ui.dp(this, 64));
        /* con el ancho por omisión, el de la columna, sería el del dibujo y se cortaría */
        vacio.addView(s, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        vacio.setVisibility(View.GONE);
        raiz.addView(vacio, Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER));

        TextView abrir = Ui.texto(this, 16, R.color.sobre_acento_suave, true);
        abrir.setText(R.string.abrir);
        abrir.setGravity(Gravity.CENTER);
        abrir.setMinHeight(Ui.dp(this, 56));
        abrir.setCompoundDrawablesRelativeWithIntrinsicBounds(R.drawable.ic_abrir, 0, 0, 0);
        abrir.setCompoundDrawableTintList(android.content.res.ColorStateList.valueOf(getColor(R.color.sobre_acento_suave)));
        abrir.setCompoundDrawablePadding(Ui.dp(this, 12));
        abrir.setPaddingRelative(Ui.dp(this, 18), 0, Ui.dp(this, 22), 0);
        abrir.setBackground(Ui.pulsable(this, R.color.acento_suave, 16));
        abrir.setElevation(Ui.dp(this, 3));
        abrir.setOnClickListener(v -> elegir(this, ABRIR));
        Ui.comoBoton(abrir);
        FrameLayout.LayoutParams pa = Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.END);
        raiz.addView(abrir, pa);

        raiz.setOnApplyWindowInsetsListener((v, w) -> {
            int a, z, l, r;
            if (Build.VERSION.SDK_INT >= 30) {
                Insets i = w.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                a = i.top; z = i.bottom; l = i.left; r = i.right;
            } else {
                a = w.getSystemWindowInsetTop(); z = w.getSystemWindowInsetBottom();
                l = w.getSystemWindowInsetLeft(); r = w.getSystemWindowInsetRight();
            }
            columna.setPadding(l, a, r, 0);
            rejilla.setPadding(Ui.dp(this, 8), 0, Ui.dp(this, 8), z + Ui.dp(this, 96));
            pa.setMargins(0, 0, r + Ui.dp(this, 20), z + Ui.dp(this, 20));
            abrir.setLayoutParams(pa);
            return w;
        });
        setContentView(raiz);
    }

    @Override protected void onStart() {
        super.onStart();
        leer();
    }

    private void leer() {
        Hilos.ficheros(() -> {
            List<Recientes.Entrada> v = Almacen.de(this).recientes().visibles();
            runOnUiThread(() -> {
                lista = v;
                adaptador.notifyDataSetChanged();
                vacio.setVisibility(v.isEmpty() ? View.VISIBLE : View.GONE);
                rejilla.setVisibility(v.isEmpty() ? View.GONE : View.VISIBLE);
            });
        });
    }

    /** El documento elegido llega a onActivityResult de `a`. */
    static void elegir(Activity a, int peticion) {
        try {
            a.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("application/pdf").addFlags(PERMISOS), peticion);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(a, R.string.sin_aplicacion, Toast.LENGTH_LONG).show();
        }
    }

    @Override protected void onActivityResult(int que, int r, Intent i) {
        if (que == ABRIR && r == RESULT_OK && i != null && i.getData() != null) abrir(i.getData(), i.getFlags());
    }

    private void abrir(Uri u, int permisos) {
        startActivity(new Intent(this, ActividadLector.class).setAction(Intent.ACTION_VIEW).setDataAndType(u, "application/pdf")
                .addFlags(permisos & PERMISOS));
    }

    @Override public boolean onKeyShortcut(int k, KeyEvent e) {
        if (k == KeyEvent.KEYCODE_O) {
            elegir(this, ABRIR);
            return true;
        }
        return super.onKeyShortcut(k, e);
    }

    @Override public void onTrimMemory(int nivel) {
        super.onTrimMemory(nivel);
        if (nivel >= TRIM_MEMORY_UI_HIDDEN) miniaturas.evictAll();
    }

    private void menu(View v, Recientes.Entrada x) {
        PopupMenu m = new PopupMenu(this, v, Gravity.END);
        m.getMenu().add(0, 1, 0, R.string.compartir);
        m.getMenu().add(0, 2, 1, R.string.quitar_recientes);
        m.setOnMenuItemClickListener(i -> {
            if (i.getItemId() == 1) {
                ActividadLector.compartir(this, Uri.parse(x.uri), x.nombre);
            } else {
                Almacen.de(this).quitar(x, () -> runOnUiThread(this::leer));
                rejilla.announceForAccessibility(getString(R.string.quitado));
            }
            return true;
        });
        m.show();
    }

    private void elegirAspecto(View v) {
        PopupMenu m = new PopupMenu(this, v, Gravity.END);
        for (int i = 0; i < ASPECTOS.length; i++) m.getMenu().add(1, i, i, ASPECTOS[i]).setChecked(i == Almacen.de(this).aspecto());
        m.getMenu().setGroupCheckable(1, true, true);
        m.setOnMenuItemClickListener(i -> {
            aspecto(i.getItemId());
            return true;
        });
        m.show();
    }

    private final class Lista extends BaseAdapter {
        @Override public int getCount() { return lista.size(); }
        @Override public Object getItem(int i) { return lista.get(i); }
        @Override public long getItemId(int i) { return i; }

        @Override public View getView(int i, View v, ViewGroup g) {
            Fila f = v instanceof Fila ? (Fila) v : new Fila(ActividadInicio.this);
            f.poner(lista.get(i));
            return f;
        }
    }

    private final class Fila extends LinearLayout {
        private final ImageView imagen;
        private final TextView nombre, detalle;
        private final ProgressBar avance;
        private Recientes.Entrada x;

        Fila(Context c) {
            super(c);
            setGravity(Gravity.CENTER_VERTICAL);
            setPaddingRelative(Ui.dp(c, 16), Ui.dp(c, 10), Ui.dp(c, 4), Ui.dp(c, 10));
            setBackground(Ui.pulsable(c, 0, 20));
            setDescendantFocusability(FOCUS_BLOCK_DESCENDANTS);
            imagen = new ImageView(c);
            imagen.setScaleType(ImageView.ScaleType.CENTER_CROP);
            imagen.setBackground(Ui.fondo(c, R.color.superficie_mas_alta, 8));
            imagen.setClipToOutline(true);
            imagen.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
            addView(imagen, new LayoutParams(Ui.dp(c, 56), Ui.dp(c, 74)));
            LinearLayout t = Ui.caja(c, true);
            nombre = Ui.texto(c, 16, R.color.texto, false);
            nombre.setMaxLines(2);
            nombre.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            detalle = Ui.texto(c, 13, R.color.texto_suave, false);
            detalle.setPadding(0, Ui.dp(c, 2), 0, Ui.dp(c, 8));
            avance = new ProgressBar(c, null, android.R.attr.progressBarStyleHorizontal);
            avance.setProgressTintList(android.content.res.ColorStateList.valueOf(getColor(R.color.acento)));
            avance.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
            avance.setMinHeight(0);
            t.addView(nombre);
            t.addView(detalle);
            t.addView(avance, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Ui.dp(c, 3)));
            LayoutParams p = Ui.reparte();
            p.setMarginStart(Ui.dp(c, 16));
            addView(t, p);
            ImageButton m = Ui.icono(c, R.drawable.ic_mas, R.string.mas, b -> menu(b, x));
            addView(m);
        }

        void poner(Recientes.Entrada e) {
            x = e;
            nombre.setText(e.nombre);
            long ya = System.currentTimeMillis();
            detalle.setText(getString(R.string.pagina_de, e.pagina + 1, e.paginas) + " · " + (Math.abs(ya - e.fecha) < DateUtils.MINUTE_IN_MILLIS
                    ? getString(R.string.ahora) : DateUtils.getRelativeTimeSpanString(e.fecha, ya, DateUtils.MINUTE_IN_MILLIS)));
            avance.setProgress(e.porcentaje());
            Bitmap b = miniaturas.get(e.uri);
            imagen.setImageBitmap(b);
            if (b != null) return;
            Hilos.fondo(() -> {
                Bitmap m = Almacen.de(ActividadInicio.this).leerMiniatura(e);
                if (m == null) return;
                runOnUiThread(() -> {
                    miniaturas.put(e.uri, m);
                    if (x == e) imagen.setImageBitmap(m);
                });
            });
        }
    }
}
