// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.annotation.SuppressLint;
import android.content.Context;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;

/** Las capas del documento, para encenderlas y apagarlas. */
@SuppressLint("ViewConstructor")
final class PanelCapas extends ListView {
    private final Documento doc;
    private Capa[] v;

    PanelCapas(Context c, Documento doc, Runnable alCambiar) {
        super(c);
        this.doc = doc;
        v = Capa.leer(doc.s);
        setDivider(null);
        setItemsCanFocus(true);
        LinearLayout pie = Ui.caja(c, false);
        pie.setGravity(Gravity.END);
        pie.setPadding(0, 0, Ui.dp(c, 12), Ui.dp(c, 8));
        Lista l = new Lista(alCambiar);
        pie.addView(Ui.boton(c, R.string.capas_reponer, false, x -> {
            if (doc.cerrado()) return;
            Nucleo.capasReponer(doc.s);
            l.cambio();
        }));
        addFooterView(pie, null, false);
        setAdapter(l);
    }

    private final class Lista extends BaseAdapter {
        private final Runnable alCambiar;

        Lista(Runnable alCambiar) { this.alCambiar = alCambiar; }

        void cambio() {
            v = Capa.leer(doc.s); /* encender una puede apagar otras */
            notifyDataSetChanged();
            alCambiar.run();
        }

        @Override public int getCount() { return v.length; }
        @Override public Object getItem(int i) { return v[i]; }
        @Override public long getItemId(int i) { return i; }
        @Override public int getViewTypeCount() { return 2; }
        @Override public int getItemViewType(int i) { return v[i].id == 0 ? 0 : 1; }
        @Override public boolean areAllItemsEnabled() { return false; }
        @Override public boolean isEnabled(int i) { return false; } /* se pulsa la casilla, que ocupa la fila */

        @Override public View getView(int i, View antes, ViewGroup g) {
            Context c = getContext();
            Capa x = v[i];
            int de = Ui.dp(c, 24 + 20 * Math.min(x.nivel, 6));
            String n = x.nombre == null || x.nombre.isEmpty() ? c.getString(R.string.capa_sin_nombre) : x.nombre;
            if (x.id == 0) {
                TextView t = antes instanceof TextView ? (TextView) antes : Ui.texto(c, 13, R.color.texto_suave, true);
                t.setText(n);
                t.setPaddingRelative(de, Ui.dp(c, 12), Ui.dp(c, 24), Ui.dp(c, 4));
                return t;
            }
            LinearLayout f = (LinearLayout) antes;
            if (f == null) {
                f = Ui.caja(c, false);
                CheckBox b = new CheckBox(c);
                b.setTextSize(15);
                b.setMinHeight(Ui.dp(c, 52));
                b.setMaxLines(3);
                b.setPaddingRelative(Ui.dp(c, 12), Ui.dp(c, 4), 0, Ui.dp(c, 4));
                f.addView(b, Ui.reparte());
            }
            f.setPaddingRelative(de - Ui.dp(c, 6), 0, Ui.dp(c, 24), 0);
            CheckBox b = (CheckBox) f.getChildAt(0);
            b.setOnCheckedChangeListener(null);
            b.setText(n);
            b.setChecked(x.encendida);
            b.setEnabled(!x.bloqueada);
            b.setOnCheckedChangeListener((w, si) -> {
                if (doc.cerrado()) return;
                Nucleo.capaPoner(doc.s, x.id, si);
                cambio();
            });
            return f;
        }
    }
}
