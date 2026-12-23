// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.os.Handler;
import android.os.Looper;
import android.util.SparseArray;

import java.util.function.IntConsumer;

/**
 * Texto, enlaces, notas y campos de las páginas que se están viendo. Se piden en segundo plano y se consultan solo desde el
 * hilo de interfaz, que nunca espera: si no están, no están.
 */
final class Textos {
    static final class Enlace {
        float x0, y0, x1, y1;
        int pagina = -1;
        float x, y, zoom;
        String uri;
    }

    static final class Nota {
        float x0, y0, x1, y1;
        String autor, texto;
    }

    static final class Pagina {
        final int n;
        long texto;
        Enlace[] enlaces = {};
        Nota[] notas = {};
        Formulario.Campo[] campos = {};
        boolean lista;
        volatile boolean descartada;
        long uso;

        Pagina(int n) {
            this.n = n;
        }
    }

    private static final int TOPE = 24;
    private final Documento doc;
    private final SparseArray<Pagina> paginas = new SparseArray<>();
    private final Handler interfaz = new Handler(Looper.getMainLooper());
    private IntConsumer aviso;
    private boolean cerrado;
    private long reloj;
    private int fijada = -1;

    Textos(Documento doc) {
        this.doc = doc;
    }

    /** A quién se avisa cuando llega una página. */
    void alLlegar(IntConsumer a) {
        aviso = a;
    }

    /** Pide una página si hace falta. Se puede llamar en cada fotograma. */
    void pedir(int n) {
        Pagina p = paginas.get(n);
        if (p != null) {
            p.uso = ++reloj;
            return;
        }
        if (cerrado || !doc.tomar()) return;
        Pagina q = new Pagina(n);
        q.uso = ++reloj;
        paginas.put(n, q);
        recortar(TOPE);
        Hilos.texto(() -> {
            if (!q.descartada && !doc.cerrado()) leer(q);
            /* el documento sigue tomado hasta que la interfaz lo guarde o lo suelte */
            interfaz.post(() -> {
                if (cerrado || q.descartada) {
                    soltar(q);
                } else {
                    q.lista = true;
                    if (aviso != null) aviso.accept(n);
                }
                doc.dejar();
            });
        });
    }

    private void leer(Pagina q) {
        q.texto = Nucleo.texto(doc.s, q.n);
        Object[] e = Nucleo.enlaces(doc.s, q.n);
        int[] destino = (int[]) e[0];
        float[] v = (float[]) e[1];
        Object[] uri = (Object[]) e[2];
        Enlace[] en = new Enlace[destino.length];
        for (int i = 0; i < en.length; i++) {
            Enlace x = en[i] = new Enlace();
            int o = i * 7;
            x.x0 = v[o];
            x.y0 = v[o + 1];
            x.x1 = v[o + 2];
            x.y1 = v[o + 3];
            x.x = v[o + 4];
            x.y = v[o + 5];
            x.zoom = v[o + 6];
            x.pagina = destino[i];
            x.uri = Nucleo.cadena((byte[]) uri[i]);
        }
        q.enlaces = en;
        Object[] m = Nucleo.notas(doc.s, q.n);
        float[] c = (float[]) m[0];
        Object[] autor = (Object[]) m[1], texto = (Object[]) m[2];
        java.util.ArrayList<Nota> no = new java.util.ArrayList<>();
        for (int i = 0; i < texto.length; i++) {
            if (texto[i] == null) continue; /* un resaltado sin comentario: no hay nada que leer */
            Nota x = new Nota();
            no.add(x);
            x.x0 = c[i * 4];
            x.y0 = c[i * 4 + 1];
            x.x1 = c[i * 4 + 2];
            x.y1 = c[i * 4 + 3];
            x.autor = Nucleo.cadena((byte[]) autor[i]);
            x.texto = Nucleo.cadena((byte[]) texto[i]);
        }
        q.notas = no.toArray(new Nota[0]);
        q.campos = doc.campos(q.n);
    }

    /** La página, si ya ha llegado. */
    Pagina pagina(int n) {
        Pagina p = paginas.get(n);
        return p != null && p.lista ? p : null;
    }

    /** El texto (kv_texto), válido hasta volver al bucle de mensajes; 0 si no está. */
    long texto(int n) {
        Pagina p = pagina(n);
        return p == null ? 0 : p.texto;
    }

    Enlace enlace(int n, float x, float y, float margen) {
        Pagina p = pagina(n);
        if (p == null) return null;
        Enlace mejor = null;
        float d = margen;
        for (Enlace e : p.enlaces) {
            float dx = Math.max(0, Math.max(e.x0 - x, x - e.x1)), dy = Math.max(0, Math.max(e.y0 - y, y - e.y1));
            float q = Math.max(dx, dy);
            if (q <= d && (mejor == null || q < d)) {
                mejor = e;
                d = q;
            }
        }
        return mejor;
    }

    /** El campo que se puede rellenar más cercano al punto. */
    Formulario.Campo campo(int n, float x, float y, float margen) {
        Pagina p = pagina(n);
        if (p == null) return null;
        Formulario.Campo mejor = null;
        float d = margen;
        for (Formulario.Campo c : p.campos) {
            if (!c.rellenable()) continue;
            float q = Math.max(Math.max(0, Math.max(c.x0 - x, x - c.x1)), Math.max(0, Math.max(c.y0 - y, y - c.y1)));
            if (q <= d && (mejor == null || q < d)) {
                mejor = c;
                d = q;
            }
        }
        return mejor;
    }

    /** La de la selección no se descarta; -1: ninguna. */
    void fijar(int n) {
        fijada = n;
    }

    void recortar(int tope) {
        while (paginas.size() > tope) {
            int k = -1;
            for (int i = 0; i < paginas.size(); i++) {
                Pagina p = paginas.valueAt(i);
                if (p.n != fijada && (k < 0 || p.uso < paginas.valueAt(k).uso)) k = i;
            }
            if (k < 0) return;
            Pagina p = paginas.valueAt(k);
            paginas.removeAt(k);
            quitar(p);
        }
    }

    private void quitar(Pagina p) {
        p.descartada = true;
        if (p.lista) soltar(p); /* si aún se está leyendo, la suelta su propio aviso */
    }

    private static void soltar(Pagina p) {
        if (p.texto != 0) Nucleo.textoSoltar(p.texto);
        p.texto = 0;
        p.lista = false;
    }

    /** Antes de cerrar el documento. */
    void cerrar() {
        cerrado = true;
        aviso = null;
        for (int i = 0; i < paginas.size(); i++) quitar(paginas.valueAt(i));
        paginas.clear();
    }
}
