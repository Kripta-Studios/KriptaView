// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.text.InputType;
import android.text.TextUtils;
import android.text.format.DateFormat;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.util.Calendar;
import java.util.function.Consumer;

/** Poner, cambiar y quitar anotaciones: la barra de dibujar, la hoja de cada una y el cuadro donde se escriben. */
final class Anotador {
    interface Sitio {
        void abrirHoja(int nombre, View contenido);
        void cerrarHoja();
        void alCambiarNotas();
        /** Ha empezado o acabado el modo de dibujar o el de poner una nota. */
        void alCambiarModo();
    }

    private final Activity a;
    private final VistaDocumento vista;
    private final Sitio sitio;
    /** Sustituye a la de abajo mientras se dibuja o se busca dónde poner una nota. */
    final LinearLayout barra;
    private int modo = VistaDocumento.LEER, color = Nota.VIVOS[0];
    private ImageButton des, re;
    private AlertDialog dialogo;
    private Runnable asentar;

    Anotador(Activity a, VistaDocumento vista, Sitio sitio) {
        this.a = a;
        this.vista = vista;
        this.sitio = sitio;
        barra = Ui.caja(a, false);
        barra.setBackground(Ui.fondo(a, R.color.superficie_alta, 28));
        barra.setElevation(Ui.dp(a, 3));
        barra.setClickable(true);
        barra.setPadding(Ui.dp(a, 4), Ui.dp(a, 4), Ui.dp(a, 4), Ui.dp(a, 4));
        barra.setVisibility(View.GONE);
    }

    private boolean sePuede() {
        if (!vista.listo()) return false;
        if (!vista.documento().guardable) Toast.makeText(a, R.string.no_rellenable, Toast.LENGTH_LONG).show();
        return vista.documento().guardable;
    }

    /* ---------- el texto seleccionado ---------- */

    void marcar(int clase, int color) {
        float[] q = vista.cuadrosSeleccion();
        if (q == null || !sePuede()) return;
        vista.notas.anadir(Nota.marca(clase, vista.seleccion.pagina, color, q, null));
        vista.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
        vista.quitarSeleccion();
        sitio.alCambiarNotas();
    }

    /** Un comentario para lo seleccionado o, si no hay nada, suelto donde se toque. */
    void comentar() {
        if (!sePuede()) return;
        float[] q = vista.cuadrosSeleccion();
        if (q == null) {
            poner(VistaDocumento.NOTA);
            return;
        }
        int p = vista.seleccion.pagina;
        vista.quitarSeleccion();
        escribir(R.string.comentario, null, s -> {
            if (!s.isEmpty()) vista.notas.anadir(Nota.marca(Nota.RESALTADO, p, Nota.CLAROS[0], q, s));
        });
    }

    void ponerNota(int pagina, float x, float y) {
        acabar();
        float[] t = new float[2];
        Nucleo.tamano(vista.documento().s, pagina, t);
        escribir(R.string.n_icono, null, s -> {
            if (!s.isEmpty()) vista.notas.anadir(Nota.icono(pagina, x, y, t[0], t[1], s));
        });
    }

    /** Lo escrito se recorta por los lados; vacío: nada. */
    private void escribir(int titulo, String texto, Consumer<String> al) {
        EditText e = new EditText(a);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        e.setMinLines(2);
        e.setMaxLines(8);
        e.setGravity(Gravity.TOP | Gravity.START);
        e.setHint(R.string.escribe_aqui);
        e.setText(texto);
        e.setSelection(e.length());
        FrameLayout f = new FrameLayout(a);
        f.setPadding(Ui.dp(a, 20), Ui.dp(a, 8), Ui.dp(a, 20), 0);
        f.addView(e);
        Runnable r = () -> {
            al.accept(e.getText().toString().trim());
            sitio.alCambiarNotas();
        };
        AlertDialog d = new AlertDialog.Builder(a).setTitle(titulo).setView(f).setPositiveButton(R.string.hecho, (x, k) -> r.run())
                .setNegativeButton(R.string.cancelar, null).create();
        d.setCanceledOnTouchOutside(false); /* un toque de más no tira lo escrito */
        d.setOnDismissListener(x -> {
            if (dialogo != d) return;
            dialogo = null;
            asentar = null;
        });
        d.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        d.show();
        e.requestFocus();
        dialogo = d;
        asentar = r;
    }

    /** La actividad se va. `sigue`: la sustituye otra, y lo que se estuviera escribiendo no se pierde. */
    void cerrar(boolean sigue) {
        if (dialogo == null) return;
        Runnable r = asentar;
        AlertDialog d = dialogo;
        dialogo = null;
        asentar = null;
        if (sigue) r.run();
        d.dismiss();
    }

    /* ---------- una que ya está ---------- */

    static String nombre(Context c, Nota n) {
        int[] t = {R.string.anotacion, R.string.n_resaltado, R.string.n_subrayado, R.string.n_tachado, R.string.n_icono, R.string.n_texto, R.string.n_trazo};
        String s = c.getString(t[n.clase >= 0 && n.clase < t.length ? n.clase : 0]);
        return n.autor == null || n.autor.isEmpty() ? s : c.getString(R.string.nota_de, s, n.autor);
    }

    void ver(Anotaciones.Ficha f) {
        Nota n = f.ahora;
        if (n == null) return;
        LinearLayout l = Ui.caja(a, true);
        int m = Ui.dp(a, 24);
        l.setPadding(m, Ui.dp(a, 4), m, Ui.dp(a, 12));
        TextView t = Ui.texto(a, 18, R.color.texto, true);
        t.setText(nombre(a, n));
        if (Build.VERSION.SDK_INT >= 28) t.setAccessibilityHeading(true);
        l.addView(t);
        Calendar c = Formato.fecha(n.fecha);
        if (c != null && n.fecha.length() >= 10) {
            TextView q = Ui.texto(a, 13, R.color.texto_suave, false);
            q.setText(DateFormat.getMediumDateFormat(a).format(c.getTime()));
            l.addView(q);
        }
        if (n.conTexto()) {
            TextView q = Ui.texto(a, 16, R.color.texto, false);
            q.setText(n.texto);
            q.setTextIsSelectable(true);
            q.setPadding(0, Ui.dp(a, 12), 0, 0);
            l.addView(q);
        }
        if (vista.documento().guardable && n.cambiable()) {
            LinearLayout fila = Ui.caja(a, false);
            colores(fila, Nota.colores(n.clase), n.color, 48, k -> cambiar(() -> vista.notas.cambiar(f, k, f.ahora.texto)));
            l.addView(fila, Ui.ancho(a, 8));
            LinearLayout b = Ui.caja(a, false);
            b.setGravity(Gravity.END);
            b.addView(Ui.boton(a, R.string.borrar, false, v -> cambiar(() -> vista.notas.borrar(f))));
            b.addView(Ui.boton(a, n.conTexto() ? R.string.editar : R.string.comentar, false, v -> {
                sitio.cerrarHoja();
                escribir(n.clase == Nota.TEXTO ? R.string.n_texto : R.string.comentario, f.ahora == null ? null : f.ahora.texto, s -> {
                    if (f.ahora == null) return;
                    if (s.isEmpty() && n.clase == Nota.TEXTO) vista.notas.borrar(f); /* no queda nada que ver */
                    else vista.notas.cambiar(f, f.ahora.color, s.isEmpty() ? null : s);
                });
            }));
            l.addView(b, Ui.ancho(a, 4));
        }
        ScrollView s = new ScrollView(a);
        s.addView(l);
        sitio.abrirHoja(R.string.anotacion, s);
    }

    private void cambiar(Runnable r) {
        sitio.cerrarHoja();
        r.run();
        sitio.alCambiarNotas();
    }

    /* ---------- colores ---------- */

    static GradientDrawable circulo(Context c, int color, int lado, boolean puesto) {
        GradientDrawable d = new GradientDrawable();
        d.setShape(GradientDrawable.OVAL);
        d.setColor(0xff000000 | color);
        d.setSize(Ui.dp(c, lado), Ui.dp(c, lado));
        d.setStroke(Ui.dp(c, puesto ? 3 : 1), c.getColor(puesto ? R.color.texto : R.color.contorno));
        return d;
    }

    static int nombreColor(int color) {
        if (color == Nota.CLAROS[0] || color == Nota.AMARILLA) return R.string.amarillo;
        if (color == Nota.CLAROS[1] || color == Nota.VIVOS[2]) return R.string.verde;
        if (color == Nota.CLAROS[3]) return R.string.rosa;
        if (color == Nota.VIVOS[1]) return R.string.rojo;
        return color == Nota.VIVOS[3] ? R.string.negro : R.string.azul;
    }

    private void colores(LinearLayout fila, int[] v, int puesto, int ancho, Ui.AlElegir al) {
        int n = fila.getChildCount();
        for (int k : v) {
            ImageButton b = Ui.icono(a, 0, nombreColor(k), null);
            b.setImageTintList(null);
            b.setLayoutParams(new LinearLayout.LayoutParams(Ui.dp(a, ancho), Ui.dp(a, 48)));
            b.setScaleType(ImageView.ScaleType.CENTER);
            b.setOnClickListener(x -> {
                for (int i = 0; i < v.length; i++) pintar((ImageButton) fila.getChildAt(n + i), v[i], v[i] == k);
                al.elegir(k);
            });
            pintar(b, k, k == puesto);
            fila.addView(b);
        }
    }

    private void pintar(ImageButton b, int color, boolean puesto) {
        b.setImageDrawable(circulo(a, color, 26, puesto));
        b.setSelected(puesto);
    }

    /* ---------- modos ---------- */

    boolean activo() { return modo != VistaDocumento.LEER; }

    void dibujar() {
        if (modo == VistaDocumento.LAPIZ) acabar();
        else if (sePuede()) poner(VistaDocumento.LAPIZ);
    }

    void acabar() {
        if (activo()) poner(VistaDocumento.LEER);
    }

    private void poner(int m) {
        modo = m;
        vista.setMano(m, color);
        if (m != VistaDocumento.LEER) barra.removeAllViews();
        des = re = null;
        if (m == VistaDocumento.LAPIZ) {
            colores(barra, Nota.VIVOS, color, 40, k -> vista.setMano(modo, color = k));
            barra.addView(des = Ui.icono(a, R.drawable.ic_deshacer, R.string.deshacer, v -> deshacer(false)));
            barra.addView(re = Ui.icono(a, R.drawable.ic_rehacer, R.string.rehacer, v -> deshacer(true)));
            barra.addView(Ui.icono(a, R.drawable.ic_hecho, R.string.hecho, v -> acabar()));
        } else if (m == VistaDocumento.NOTA) {
            TextView t = Ui.unaLinea(Ui.texto(a, 15, R.color.texto, true), TextUtils.TruncateAt.END);
            t.setText(R.string.toca_nota);
            t.setPaddingRelative(Ui.dp(a, 16), 0, Ui.dp(a, 8), 0);
            t.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
            barra.addView(t);
            barra.addView(Ui.icono(a, R.drawable.ic_cerrar, R.string.cancelar, v -> acabar()));
        }
        refrescar();
        sitio.alCambiarModo();
    }

    /** Si hay algo que deshacer o rehacer. */
    void refrescar() {
        if (des == null) return;
        activar(des, vista.notas.puedeDeshacer());
        activar(re, vista.notas.puedeRehacer());
    }

    private static void activar(View v, boolean si) {
        v.setEnabled(si);
        v.setAlpha(si ? 1 : 0.35f);
    }

    void deshacer(boolean alReves) {
        if (!vista.listo()) return;
        int p = alReves ? vista.notas.rehacer() : vista.notas.deshacer();
        if (p >= 0 && !vista.seVe(p)) vista.irPagina(p); /* que se vea qué ha cambiado */
        sitio.alCambiarNotas();
    }
}
