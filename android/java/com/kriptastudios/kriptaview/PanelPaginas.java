// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/** Contenido del panel de navegación: miniaturas de las páginas, índice del documento y marcadores. */
@SuppressLint("ViewConstructor")
final class PanelPaginas extends LinearLayout {
    interface AlIr {
        void pagina(int p);
        void entrada(Entrada e);
        int[] marcas();
        void quitarMarca(int p);
    }

    static final class Entrada {
        int nivel, pagina;
        float x, y, zoom;
        String titulo, uri;
        boolean abierta, tieneHijos;
    }

    private final Documento doc;
    private final AlIr al;
    private final int actual, papel;
    private final String[] etiquetas;
    private final GridView rejilla;
    private final FrameLayout indice, marcas;
    private int pestana;
    private Entrada[] entradas;
    private int ancho;

    /** `indiceHecho`: el que ya se leyó otra vez, o null. */
    PanelPaginas(Context c, Documento doc, int actual, String[] etiquetas, Entrada[] indiceHecho, int pestana, AlIr al,
                 java.util.function.Consumer<Entrada[]> alLeer) {
        super(c);
        this.doc = doc;
        this.al = al;
        this.actual = actual;
        this.etiquetas = etiquetas;
        papel = c.getColor(R.color.papel_claro);
        setOrientation(VERTICAL);
        LinearLayout pestanas = Ui.selector(c, new int[] {R.string.paginas, R.string.indice, R.string.marcadores}, null, pestana, this::pestana);
        LayoutParams p = Ui.ancho(c, 0);
        p.setMargins(Ui.dp(c, 24), 0, Ui.dp(c, 24), Ui.dp(c, 12));
        addView(pestanas, p);
        FrameLayout f = new FrameLayout(c);
        addView(f, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        rejilla = new GridView(c);
        int m = Ui.dp(c, 16);
        rejilla.setPadding(m, 0, m, m);
        rejilla.setClipToPadding(false);
        rejilla.setNumColumns(GridView.AUTO_FIT);
        rejilla.setColumnWidth(ancho = Ui.dp(c, 100));
        rejilla.setHorizontalSpacing(Ui.dp(c, 8));
        rejilla.setVerticalSpacing(Ui.dp(c, 8));
        rejilla.setStretchMode(GridView.STRETCH_COLUMN_WIDTH);
        rejilla.setSelector(android.R.color.transparent);
        rejilla.setAdapter(new Miniaturas());
        rejilla.setSelection(actual);
        rejilla.setOnItemClickListener((a, v, i, id) -> al.pagina(i));
        f.addView(rejilla);

        indice = new FrameLayout(c);
        f.addView(indice);
        marcas = new FrameLayout(c);
        f.addView(marcas);
        ponerMarcas();
        pestana(pestana);
        if (indiceHecho != null) {
            ponerIndice(indiceHecho);
        } else {
            indice.addView(new ProgressBar(c), Ui.marco(Ui.dp(c, 48), Ui.dp(c, 48), Gravity.CENTER));
            if (doc.tomar()) {
                Handler h = new Handler(Looper.getMainLooper());
                Hilos.fondo(() -> {
                    Entrada[] e;
                    try {
                        e = leer(doc);
                    } finally {
                        doc.dejar();
                    }
                    Entrada[] r = e;
                    h.post(() -> {
                        alLeer.accept(r);
                        ponerIndice(r);
                    });
                });
            }
        }
    }

    int pestana() {
        return pestana;
    }

    private void pestana(int i) {
        pestana = i;
        rejilla.setVisibility(i == 0 ? VISIBLE : GONE);
        indice.setVisibility(i == 1 ? VISIBLE : GONE);
        marcas.setVisibility(i == 2 ? VISIBLE : GONE);
    }

    /** Han llegado miniaturas: se redibujan las celdas a la vista. */
    void repintar() {
        if (rejilla.getVisibility() != VISIBLE) return;
        for (int i = 0; i < rejilla.getChildCount(); i++) {
            Celda c = (Celda) rejilla.getChildAt(i);
            if (!c.pintada) c.invalidate();
        }
    }

    private static Entrada[] leer(Documento d) {
        Object[] r = Nucleo.indice(d.s);
        int[] a = (int[]) r[0];
        float[] b = (float[]) r[1];
        Object[] t = (Object[]) r[2], u = (Object[]) r[3];
        Entrada[] v = new Entrada[t.length];
        for (int i = 0; i < v.length; i++) {
            Entrada e = v[i] = new Entrada();
            e.nivel = a[i * 3];
            e.abierta = a[i * 3 + 1] != 0;
            e.pagina = a[i * 3 + 2];
            e.x = b[i * 3];
            e.y = b[i * 3 + 1];
            e.zoom = b[i * 3 + 2];
            e.titulo = Nucleo.cadena((byte[]) t[i]);
            e.uri = Nucleo.cadena((byte[]) u[i]);
            if (i > 0 && v[i - 1].nivel < e.nivel) v[i - 1].tieneHijos = true;
        }
        return v;
    }

    private void ponerIndice(Entrada[] e) {
        Context c = getContext();
        entradas = e;
        indice.removeAllViews();
        ponerMarcas(); /* ya se puede decir en qué apartado está cada uno */
        if (e.length == 0) {
            nada(indice, R.string.sin_indice);
            return;
        }
        ListView l = lista();
        Indice a = new Indice();
        l.setAdapter(a);
        l.setOnItemClickListener((x, v, i, id) -> al.entrada(entradas[a.visibles.get(i)]));
        int cual = 0;
        for (int i = 0; i < a.visibles.size(); i++) {
            int p = e[a.visibles.get(i)].pagina;
            if (p >= 0 && p <= actual) cual = i;
        }
        l.setSelection(Math.max(0, cual - 3));
        a.actual = cual;
        indice.addView(l);
    }

    private void nada(FrameLayout f, int texto) {
        Context c = getContext();
        TextView t = Ui.texto(c, 15, R.color.texto_suave, false);
        t.setText(texto);
        t.setGravity(Gravity.CENTER);
        t.setPadding(Ui.dp(c, 32), 0, Ui.dp(c, 32), 0);
        f.addView(t);
    }

    private ListView lista() {
        ListView l = new ListView(getContext());
        l.setDivider(null);
        l.setClipToPadding(false);
        l.setPadding(0, 0, 0, Ui.dp(getContext(), 16));
        return l;
    }

    private void ponerMarcas() {
        View antes = marcas.getChildAt(0);
        int y = antes instanceof ListView ? ((ListView) antes).getFirstVisiblePosition() : 0;
        marcas.removeAllViews();
        List<Integer> v = new ArrayList<>();
        for (int p : al.marcas()) if (p >= 0 && p < doc.paginas) v.add(p);
        if (v.isEmpty()) {
            nada(marcas, R.string.sin_marcadores);
            return;
        }
        ListView l = lista();
        l.setAdapter(new Marcadas(v));
        l.setOnItemClickListener((a, f, i, id) -> al.pagina(v.get(i)));
        l.setSelection(y);
        marcas.addView(l);
    }

    /** El último título del índice que no pasa de la página; "" si no hay. */
    private String apartado(int p) {
        String s = "";
        int de = -1;
        if (entradas != null) for (Entrada e : entradas) {
            if (e.pagina > p || e.pagina < de || e.titulo == null) continue;
            s = e.titulo;
            de = e.pagina;
        }
        return s;
    }

    private String etiqueta(int p) {
        return etiquetas != null && etiquetas[p] != null ? etiquetas[p] : String.valueOf(p + 1);
    }

    private final class Miniaturas extends BaseAdapter {
        @Override public int getCount() { return doc.paginas; }
        @Override public Object getItem(int i) { return i; }
        @Override public long getItemId(int i) { return i; }
        @Override public View getView(int i, View v, ViewGroup g) {
            Celda c = v instanceof Celda ? (Celda) v : new Celda(getContext());
            c.poner(i);
            return c;
        }
    }

    /** Una página en pequeño, con su número debajo. */
    private final class Celda extends View {
        private int pagina;
        boolean pintada;
        private final Paint p = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG), texto = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF r = new RectF();
        private final Rect o = new Rect();
        private final float[] t = new float[2];
        private String numero = "";
        private final int hueco = Ui.dp(getContext(), 8), alto = Ui.dp(getContext(), 128);

        Celda(Context c) {
            super(c);
            texto.setTextSize(android.util.TypedValue.applyDimension(android.util.TypedValue.COMPLEX_UNIT_SP, 12, getResources().getDisplayMetrics()));
            texto.setTextAlign(Paint.Align.CENTER);
            setBackground(Ui.pulsable(c, 0, 12));
        }

        void poner(int i) {
            pagina = i;
            pintada = false;
            numero = etiqueta(i);
            setContentDescription(getContext().getString(R.string.pagina_n, numero));
            setSelected(i == actual);
            if (!doc.cerrado()) Nucleo.tamano(doc.s, i, t);
            invalidate();
        }

        @Override protected void onMeasure(int w, int h) {
            setMeasuredDimension(MeasureSpec.getSize(w), alto + hueco * 2 + (int) (texto.getTextSize() * 1.6f));
        }

        @Override protected void onDraw(Canvas c) {
            if (doc.cerrado()) return;
            float w = getWidth() - 2 * hueco, k = Math.min(w / t[0], alto / t[1]);
            float pw = Math.max(4, t[0] * k), ph = Math.max(4, t[1] * k), x = (getWidth() - pw) / 2, y = hueco + (alto - ph) / 2;
            boolean si = pagina == actual;
            r.set(x, y, x + pw, y + ph);
            p.setStyle(Paint.Style.FILL);
            p.setColor(papel);
            c.drawRect(r, p);
            int ranura = Nucleo.miniatura(doc.s, pagina, ancho);
            Bitmap b = ranura < 0 ? null : (Bitmap) doc.tabla[ranura];
            pintada = b != null && !b.isRecycled();
            if (pintada) {
                o.set(0, 0, b.getWidth(), b.getHeight());
                c.drawBitmap(b, o, r, p);
            }
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(Ui.dp(getContext(), si ? 3 : 1));
            p.setColor(getContext().getColor(si ? R.color.acento : R.color.contorno));
            c.drawRoundRect(r, 3, 3, p);
            texto.setColor(getContext().getColor(si ? R.color.acento : R.color.texto_suave));
            c.drawText(numero, getWidth() / 2f, alto + 2 * hueco + texto.getTextSize(), texto);
        }
    }

    private final class Indice extends BaseAdapter {
        final List<Integer> visibles = new ArrayList<>();
        int actual = -1;

        Indice() { rehacer(); }

        private void rehacer() {
            visibles.clear();
            int cerrado = Integer.MAX_VALUE;
            for (int i = 0; i < entradas.length; i++) {
                Entrada e = entradas[i];
                if (e.nivel > cerrado) continue;
                visibles.add(i);
                cerrado = e.tieneHijos && !e.abierta ? e.nivel : Integer.MAX_VALUE;
            }
        }

        @Override public int getCount() { return visibles.size(); }
        @Override public Object getItem(int i) { return entradas[visibles.get(i)]; }
        @Override public long getItemId(int i) { return visibles.get(i); }
        @Override public boolean hasStableIds() { return true; }

        @Override public View getView(int i, View v, ViewGroup g) {
            Context c = getContext();
            LinearLayout f = (LinearLayout) v;
            if (f == null) {
                f = Ui.caja(c, false);
                f.setMinimumHeight(Ui.dp(c, 48));
                ImageButton b = Ui.icono(c, R.drawable.ic_expandir, R.string.indice, null);
                b.setFocusable(false); /* si no, la fila no se podría pulsar */
                f.addView(b);
                TextView t = Ui.texto(c, 15, R.color.texto, false);
                t.setMaxLines(3);
                t.setEllipsize(TextUtils.TruncateAt.END);
                t.setPadding(0, Ui.dp(c, 8), Ui.dp(c, 12), Ui.dp(c, 8));
                f.addView(t, Ui.reparte());
                f.addView(Ui.texto(c, 13, R.color.texto_suave, false));
            }
            Entrada e = entradas[visibles.get(i)];
            f.setPaddingRelative(Ui.dp(c, 8 + 16 * Math.min(e.nivel, 6)), 0, Ui.dp(c, 24), 0);
            ImageButton b = (ImageButton) f.getChildAt(0);
            b.setVisibility(e.tieneHijos ? VISIBLE : INVISIBLE);
            b.setContentDescription(e.titulo);
            b.setRotation(e.abierta ? 90 : 0);
            b.setOnClickListener(x -> {
                e.abierta = !e.abierta;
                rehacer();
                notifyDataSetChanged();
            });
            TextView t = (TextView) f.getChildAt(1);
            t.setText(e.titulo == null || e.titulo.isEmpty() ? "—" : e.titulo);
            t.setTextColor(c.getColor(i == actual ? R.color.acento : R.color.texto));
            ((TextView) f.getChildAt(2)).setText(e.pagina >= 0 && e.pagina < doc.paginas ? etiqueta(e.pagina) : "");
            return f;
        }
    }

    private final class Marcadas extends BaseAdapter {
        private final List<Integer> v;

        Marcadas(List<Integer> v) { this.v = v; }

        @Override public int getCount() { return v.size(); }
        @Override public Object getItem(int i) { return v.get(i); }
        @Override public long getItemId(int i) { return v.get(i); }

        @Override public View getView(int i, View x, ViewGroup g) {
            Context c = getContext();
            LinearLayout f = (LinearLayout) x;
            if (f == null) {
                f = Ui.caja(c, false);
                f.setMinimumHeight(Ui.dp(c, 56));
                f.setPaddingRelative(Ui.dp(c, 24), 0, Ui.dp(c, 12), 0);
                LinearLayout t = Ui.caja(c, true);
                t.addView(Ui.texto(c, 15, R.color.texto, false));
                t.addView(Ui.unaLinea(Ui.texto(c, 13, R.color.texto_suave, false), TextUtils.TruncateAt.END));
                f.addView(t, Ui.reparte());
                ImageButton b = Ui.icono(c, R.drawable.ic_quitar, R.string.desmarcar, null);
                b.setFocusable(false); /* si no, la fila no se podría pulsar */
                f.addView(b);
            }
            int p = v.get(i);
            LinearLayout t = (LinearLayout) f.getChildAt(0);
            String n = c.getString(R.string.pagina_n, etiqueta(p)), a = apartado(p);
            ((TextView) t.getChildAt(0)).setText(n);
            ((TextView) t.getChildAt(0)).setTextColor(c.getColor(p == actual ? R.color.acento : R.color.texto));
            ((TextView) t.getChildAt(1)).setText(a);
            t.getChildAt(1).setVisibility(a.isEmpty() ? GONE : VISIBLE);
            f.getChildAt(1).setContentDescription(c.getString(R.string.desmarcar) + ": " + n);
            f.getChildAt(1).setOnClickListener(q -> {
                al.quitarMarca(p);
                ponerMarcas();
            });
            return f;
        }
    }
}
