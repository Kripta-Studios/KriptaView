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
    static final class Enlace extends Caja {
        int pagina = -1;
        float x, y, zoom;
        String uri;
        /** Si es un fichero que va dentro del documento, y no un enlace. */
        Adjunto adjunto;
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

    /** Cuántas se guardan y cuántas de las que se ven se piden: con las páginas muy pequeñas caben más de las que se
     *  guardan, y pedirlas todas sería leerlas sin fin. Sobra sitio para la de la selección y la de la búsqueda. */
    private static final int TOPE = 24, A_LA_VEZ = 16;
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

    /** Pide, de las que se están viendo, las más cercanas a la actual. true: ya han llegado todas esas. */
    boolean pedir(int[] vistas, int n, int actual) {
        int i = 0;
        while (i < n && vistas[i] < actual) i++;
        boolean todas = true;
        for (int k = i = Documento.primera(n, i, A_LA_VEZ); k < n && k < i + A_LA_VEZ; k++) {
            pedir(vistas[k]);
            todas &= pagina(vistas[k]) != null;
        }
        return todas;
    }

    private void leer(Pagina q) {
        q.texto = Nucleo.texto(doc.s, q.n);
        Object[] e = Nucleo.enlaces(doc.s, q.n, q.texto);
        int[] destino = (int[]) e[0];
        float[] v = (float[]) e[1];
        Object[] uri = (Object[]) e[2];
        Adjunto[] ad = Adjunto.leer(doc.s, q.n);
        Enlace[] en = new Enlace[destino.length + ad.length];
        for (int i = 0; i < ad.length; i++) {
            Enlace x = en[destino.length + i] = new Enlace();
            x.adjunto = ad[i];
            x.poner(ad[i].x0, ad[i].y0, ad[i].x1, ad[i].y1);
        }
        for (int i = 0; i < destino.length; i++) {
            Enlace x = en[i] = new Enlace();
            int o = i * 7;
            x.poner(v[o], v[o + 1], v[o + 2], v[o + 3]);
            x.x = v[o + 4];
            x.y = v[o + 5];
            x.zoom = v[o + 6];
            x.pagina = destino[i];
            x.uri = Nucleo.cadena((byte[]) uri[i]);
        }
        q.enlaces = en;
        q.notas = Nota.leer(doc.s, q.n);
        q.campos = Formulario.leer(doc.s, q.n);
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
        return Caja.en(p.enlaces, x, y, margen, e -> true);
    }

    /** El campo que se puede rellenar más cercano al punto. */
    Formulario.Campo campo(int n, float x, float y, float margen) {
        Pagina p = pagina(n);
        if (p == null) return null;
        return Caja.en(p.campos, x, y, margen, Formulario.Campo::rellenable);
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

    /** Ha cambiado lo que dicen las páginas: se vuelven a pedir. */
    void vaciar() {
        for (int i = 0; i < paginas.size(); i++) quitar(paginas.valueAt(i));
        paginas.clear();
    }

    /** Antes de cerrar el documento. */
    void cerrar() {
        cerrado = true;
        aviso = null;
        vaciar();
    }
}
