// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.graphics.Rect;
import android.os.Bundle;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;

import java.util.ArrayList;
import java.util.List;

/**
 * Lo que lee TalkBack: un nodo por párrafo, enlace, nota y campo de las páginas a la vista. Cada nodo se identifica por su
 * página y su número en ella, así que el foco sobrevive al desplazamiento.
 */
final class Accesibilidad extends AccessibilityNodeProvider {
    private static final int POR_PAGINA = 4096, PAGINAS = 500000, PARRAFO = 1000;
    private static final int NADIE = Integer.MIN_VALUE;

    private final VistaDocumento v;
    private final AccessibilityManager servicio;
    private final int[] visibles = new int[VistaDocumento.HOJAS], donde = new int[2];
    private final float[] caja = new float[4];
    private final double[] punto = new double[2];
    /* párrafos de las últimas páginas consultadas */
    private final int[] cualP = new int[4], cuantosP = new int[4];
    private final int[][] finP = new int[4][];
    private int turno;
    private int foco = NADIE, encima = NADIE;
    private boolean avisado;

    Accesibilidad(VistaDocumento v) {
        this.v = v;
        servicio = v.getContext().getSystemService(AccessibilityManager.class);
        reiniciar();
    }

    void reiniciar() {
        for (int i = 0; i < 4; i++) cualP[i] = -1;
        foco = encima = NADIE;
    }

    private static int id(int pagina, int k) {
        return pagina % PAGINAS * POR_PAGINA + k;
    }

    /** Página de un nodo: la visible que coincide (solo se repite el número cada medio millón). */
    private int paginaDe(int id) {
        int p = id / POR_PAGINA, n = v.documento().paginas;
        for (int c = p; c < n; c += PAGINAS) if (n <= PAGINAS || Math.abs(c - v.pagina()) < 1000) return c;
        return Math.min(p, n - 1);
    }

    private int parrafos(int pagina) {
        for (int i = 0; i < 4; i++) if (cualP[i] == pagina) return i;
        long t = v.textos.texto(pagina);
        int i = turno = (turno + 1) % 4;
        if (finP[i] == null) finP[i] = new int[1000];
        cualP[i] = t == 0 ? -1 : pagina;
        cuantosP[i] = t == 0 ? 0 : Nucleo.textoParrafos(t, PARRAFO, finP[i]);
        return i;
    }

    void hayTexto(int pagina) {
        for (int i = 0; i < 4; i++) if (cualP[i] == pagina) cualP[i] = -1;
        if (servicio.isEnabled()) avisar();
    }

    void alMover() {
        if (servicio.isEnabled()) avisar();
    }

    private final Runnable aviso = new Runnable() {
        @Override public void run() {
            avisado = false;
            if (!v.listo() || !servicio.isEnabled()) return;
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                v.setStateDescription(v.getContext().getString(R.string.pagina_de, v.pagina() + 1, v.documento().paginas));
            }
            v.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_SCROLLED);
            AccessibilityEvent e = AccessibilityEvent.obtain(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
            e.setContentChangeTypes(AccessibilityEvent.CONTENT_CHANGE_TYPE_SUBTREE);
            enviar(e, View.NO_ID);
        }
    };

    private void avisar() {
        if (avisado) return;
        avisado = true;
        v.postDelayed(aviso, 120);
    }

    private void enviar(AccessibilityEvent e, int id) {
        if (!servicio.isEnabled() || v.getParent() == null) return;
        e.setPackageName(v.getContext().getPackageName());
        e.setSource(v, id);
        v.getParent().requestSendAccessibilityEvent(v, e);
    }

    /** Caja en la ventana de la vista. */
    private void aPantalla(int pagina, float x0, float y0, float x1, float y1, Rect r) {
        long s = v.documento().s;
        Nucleo.aPantalla(s, pagina, x0, y0, punto);
        double a = punto[0], b = punto[1];
        Nucleo.aPantalla(s, pagina, x1, y1, punto);
        r.set((int) Math.min(a, punto[0]), (int) Math.min(b, punto[1]), (int) Math.ceil(Math.max(a, punto[0])), (int) Math.ceil(Math.max(b, punto[1])));
    }

    /** 0: la página (sin texto); 1..n: párrafos; luego enlaces, notas y campos. Deja su caja en r; false si no existe. */
    private boolean caja(int pagina, int k, Rect r) {
        Textos.Pagina p = v.textos.pagina(pagina);
        if (k == 0) {
            float[] t = caja;
            Nucleo.tamano(v.documento().s, pagina, t);
            aPantalla(pagina, 0, 0, t[0], t[1], r);
            return true;
        }
        if (p == null) return false;
        int i = parrafos(pagina), n = cuantosP[i];
        k--;
        if (k < n) {
            if (!Nucleo.textoCaja(p.texto, k == 0 ? 0 : finP[i][k - 1], finP[i][k], caja)) return false;
            aPantalla(pagina, caja[0], caja[1], caja[2], caja[3], r);
            return true;
        }
        k -= n;
        if (k < p.enlaces.length) {
            Textos.Enlace e = p.enlaces[k];
            aPantalla(pagina, e.x0, e.y0, e.x1, e.y1, r);
            return true;
        }
        k -= p.enlaces.length;
        k -= p.notas.length;
        Caja c = k < 0 ? nota(pagina, p, k + p.notas.length) : k < p.campos.length ? p.campos[k] : nota(pagina, p, k - p.campos.length + p.notas.length);
        if (c == null) return false;
        aPantalla(pagina, c.x0, c.y0, c.x1, c.y1, r);
        return true;
    }

    private int cuantos(int pagina) {
        Textos.Pagina p = v.textos.pagina(pagina);
        if (p == null) return 0;
        return Math.min(POR_PAGINA - 2, cuantosP[parrafos(pagina)] + p.enlaces.length + p.notas.length + p.campos.length + v.notas.nuevas(pagina).size());
    }

    /** Primero las del documento y luego las que aún no están en él; null si se ha borrado. */
    private Nota nota(int pagina, Textos.Pagina p, int k) {
        if (k < p.notas.length) return v.notas.ahora(p.notas[k]);
        List<Anotaciones.Ficha> n = v.notas.nuevas(pagina);
        k -= p.notas.length;
        return k < n.size() ? n.get(k).ahora : null;
    }

    /** La de un nodo, si es de una anotación. */
    private Nota nota(int pagina, int k) {
        Textos.Pagina p = k == 0 ? null : v.textos.pagina(pagina);
        if (p == null) return null;
        k -= 1 + cuantosP[parrafos(pagina)] + p.enlaces.length;
        if (k < 0 || (k >= p.notas.length && k < p.notas.length + p.campos.length)) return null;
        return nota(pagina, p, k < p.notas.length ? k : k - p.campos.length);
    }

    private Textos.Enlace enlace(int pagina, int k) {
        Textos.Pagina p = v.textos.pagina(pagina);
        if (p == null) return null;
        k -= 1 + cuantosP[parrafos(pagina)];
        return k >= 0 && k < p.enlaces.length ? p.enlaces[k] : null;
    }

    private Formulario.Campo campo(int pagina, int k) {
        Textos.Pagina p = k == 0 ? null : v.textos.pagina(pagina);
        if (p == null) return null;
        k -= 1 + cuantosP[parrafos(pagina)] + p.enlaces.length + p.notas.length;
        return k >= 0 && k < p.campos.length ? p.campos[k] : null;
    }

    private static final String[] CLASES = {"EditText", "CheckBox", "RadioButton", "Spinner", "Spinner"};

    @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
        if (id == View.NO_ID) return anfitrion();
        if (!v.listo()) return null;
        int pagina = paginaDe(id), k = id % POR_PAGINA;
        Rect r = new Rect();
        AccessibilityNodeInfo n = AccessibilityNodeInfo.obtain(v, id);
        n.setPackageName(v.getContext().getPackageName());
        n.setParent(v);
        n.setClassName("android.widget.TextView");
        if (!caja(pagina, k, r)) return null;
        n.setText(texto(pagina, k));
        Textos.Enlace e = k == 0 ? null : enlace(pagina, k);
        if (e != null || nota(pagina, k) != null) {
            n.setClassName("android.widget.Button");
            n.setClickable(true);
            n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
        }
        Formulario.Campo f = campo(pagina, k);
        if (f != null && f.tipo < CLASES.length) {
            n.setClassName("android.widget." + CLASES[f.tipo]);
            n.setCheckable(f.marcable());
            n.setChecked(f.marcable() && v.formulario != null && v.formulario.marcado(f));
            if (f.rellenable()) {
                n.setClickable(true);
                n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK);
            }
        }
        n.setEnabled(f == null || f.rellenable());
        n.setFocusable(true);
        boolean seVe = r.intersect(0, 0, v.getWidth(), v.getHeight()) && r.height() > 1;
        n.setVisibleToUser(seVe);
        n.setBoundsInParent(r);
        v.getLocationOnScreen(donde);
        r.offset(donde[0], donde[1]);
        n.setBoundsInScreen(r);
        n.setAccessibilityFocused(foco == id);
        n.addAction(foco == id ? AccessibilityNodeInfo.AccessibilityAction.ACTION_CLEAR_ACCESSIBILITY_FOCUS
                : AccessibilityNodeInfo.AccessibilityAction.ACTION_ACCESSIBILITY_FOCUS);
        n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SHOW_ON_SCREEN);
        return n;
    }

    private String texto(int pagina, int k) {
        String numero = String.valueOf(pagina + 1);
        Textos.Pagina p = v.textos.pagina(pagina);
        if (k == 0) return v.getContext().getString(p == null ? R.string.pagina_leyendo : R.string.pagina_sin_texto, numero);
        int i = parrafos(pagina), n = cuantosP[i], q = k - 1;
        if (q < n) {
            String s = Nucleo.cadena(Nucleo.textoUtf8(p.texto, q == 0 ? 0 : finP[i][q - 1], finP[i][q]));
            return s == null ? "" : Formato.copiar(s).replace('\n', ' ');
        }
        Textos.Enlace e = enlace(pagina, k);
        if (e != null) {
            if (e.adjunto != null) return v.getContext().getString(R.string.adjunto_n, e.adjunto.nombre);
            return e.uri != null ? v.getContext().getString(R.string.enlace_a, e.uri)
                    : v.getContext().getString(R.string.enlace_pagina, e.pagina + 1);
        }
        Formulario.Campo c = campo(pagina, k);
        if (c != null) {
            String valor = c.marcable() || c.tipo > Formulario.LISTA || v.formulario == null ? "" : v.formulario.valor(c);
            return valor.isEmpty() ? c.etiqueta() : c.etiqueta() + ": " + valor;
        }
        Nota m = nota(pagina, k);
        return m == null ? "" : Anotador.nombre(v.getContext(), m) + (m.conTexto() ? ": " + m.texto : "");
    }

    private AccessibilityNodeInfo anfitrion() {
        AccessibilityNodeInfo n = AccessibilityNodeInfo.obtain(v);
        v.onInitializeAccessibilityNodeInfo(n);
        n.setClassName("android.widget.ScrollView");
        n.setContentDescription(v.getContext().getString(R.string.documento));
        if (!v.listo()) return n;
        n.setScrollable(true);
        n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
        n.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
        Rect r = new Rect();
        int c = v.visibles(visibles);
        for (int i = 0; i < c; i++) {
            int pagina = visibles[i], m = cuantos(pagina);
            if (m == 0) n.addChild(v, id(pagina, 0));
            for (int k = 1; k <= m; k++) {
                if (caja(pagina, k, r) && r.intersect(0, 0, v.getWidth(), v.getHeight()) && r.height() > 1) n.addChild(v, id(pagina, k));
            }
        }
        return n;
    }

    @Override public boolean performAction(int id, int accion, Bundle b) {
        if (id == View.NO_ID) return v.performAccessibilityAction(accion, b);
        if (!v.listo()) return false;
        switch (accion) {
            case AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS:
                if (foco == id) return false;
                if (foco != NADIE) enviar(evento(foco, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED), foco);
                foco = id;
                if (id % POR_PAGINA == 0) v.textos.pedir(paginaDe(id)); /* con muchas a la vista no se piden todas */
                enviar(evento(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED), id);
                return true;
            case AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS:
                if (foco != id) return false;
                foco = NADIE;
                enviar(evento(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED), id);
                return true;
            case AccessibilityNodeInfo.ACTION_CLICK: {
                Formulario.Campo c = campo(paginaDe(id), id % POR_PAGINA);
                if (c != null && c.rellenable()) {
                    v.pulsar(c);
                    return true;
                }
                Nota m = nota(paginaDe(id), id % POR_PAGINA);
                if (m != null) {
                    v.pulsar(m);
                    return true;
                }
                Textos.Enlace e = enlace(paginaDe(id), id % POR_PAGINA);
                if (e == null) return false;
                v.pulsar(e);
                return true;
            }
            default:
                if (accion == AccessibilityNodeInfo.AccessibilityAction.ACTION_SHOW_ON_SCREEN.getId()) {
                    Rect r = new Rect();
                    if (!caja(paginaDe(id), id % POR_PAGINA, r)) return false;
                    if (r.top < 0 || r.bottom > v.getHeight()) v.desplazarSuave(r.top - v.getHeight() / 3.0);
                    return true;
                }
                return false;
        }
    }

    private AccessibilityEvent evento(int id, int tipo) {
        AccessibilityEvent e = AccessibilityEvent.obtain(tipo);
        e.setClassName("android.widget.TextView");
        e.setEnabled(true);
        Rect r = new Rect();
        int pagina = paginaDe(id), k = id % POR_PAGINA;
        if (caja(pagina, k, r)) e.getText().add(texto(pagina, k));
        return e;
    }

    /** Explorar con el dedo: avisa del nodo que hay debajo. */
    boolean alPasarDedo(MotionEvent e) {
        if (!servicio.isTouchExplorationEnabled() || !v.listo()) return false;
        int id = NADIE;
        if (e.getActionMasked() != MotionEvent.ACTION_HOVER_EXIT) {
            Rect r = new Rect();
            int c = v.visibles(visibles), x = (int) e.getX(), y = (int) e.getY();
            for (int i = 0; i < c && id == NADIE; i++) {
                int pagina = visibles[i], m = cuantos(pagina);
                /* de atrás adelante: los enlaces van encima del párrafo que los contiene */
                for (int k = m; k >= (m == 0 ? 0 : 1); k--) {
                    if (caja(pagina, k, r) && r.contains(x, y)) {
                        id = id(pagina, k);
                        break;
                    }
                }
            }
        }
        if (id == encima) return id != NADIE;
        if (encima != NADIE) enviar(evento(encima, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT), encima);
        encima = id;
        if (id != NADIE) enviar(evento(id, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER), id);
        return id != NADIE;
    }

    @Override public AccessibilityNodeInfo findFocus(int tipo) {
        return tipo == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY && foco != NADIE ? createAccessibilityNodeInfo(foco) : null;
    }

    @Override public List<AccessibilityNodeInfo> findAccessibilityNodeInfosByText(String s, int id) {
        List<AccessibilityNodeInfo> l = new ArrayList<>();
        if (!v.listo() || s == null || s.isEmpty()) return l;
        String b = s.toLowerCase();
        int c = v.visibles(visibles);
        for (int i = 0; i < c; i++) {
            int m = cuantos(visibles[i]);
            for (int k = 1; k <= m; k++) {
                if (!texto(visibles[i], k).toLowerCase().contains(b)) continue;
                AccessibilityNodeInfo n = createAccessibilityNodeInfo(id(visibles[i], k));
                if (n != null) l.add(n);
            }
        }
        return l;
    }
}
