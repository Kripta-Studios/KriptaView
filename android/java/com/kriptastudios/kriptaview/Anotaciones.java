// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/**
 * Las anotaciones que se han tocado en un documento: cómo están en él y cómo tienen que quedar. Lo pendiente de guardar es
 * la diferencia, así que da igual en qué orden se cambie, se deshaga o se guarde. Solo del hilo de interfaz.
 */
final class Anotaciones {
    /** Una anotación de principio a fin, aunque al guardarla cambie de sitio en el fichero. */
    static final class Ficha {
        /** En el documento abierto; null si no está. */
        Nota antes;
        /** Como se quiere; null si se ha borrado. */
        Nota ahora;
        int id;
        /** Lo que se está escribiendo, si se está guardando. */
        private Nota guardandose;
        private boolean enMarcha;

        boolean pendiente() { return !Nota.igual(antes, ahora); }

        int pagina() { return (ahora != null ? ahora : antes).pagina; }

        /** ¿Puede quedar así? Una que solo estaba en el fichero no se puede volver a crear una vez borrada. */
        private boolean posible(Nota n) { return n == null || antes != null || n.completa(); }
    }

    private static final class Paso {
        final Ficha f;
        final Nota de, a;

        Paso(Ficha f, Nota de, Nota a) {
            this.f = f;
            this.de = de;
            this.a = a;
        }
    }

    private static final int TOPE_PASOS = 200;
    final List<Ficha> fichas = new ArrayList<>();
    private final List<Paso> pasos = new ArrayList<>();
    private int hechos;
    /** La del último trazo, mientras se sigue dibujando. */
    private Ficha dibujo;

    boolean hay() {
        for (Ficha f : fichas) if (f.pendiente()) return true;
        return false;
    }

    /** La de una anotación leída del documento. */
    Ficha ficha(Nota n) {
        Ficha f = conocida(n);
        if (f != null) return f;
        f = new Ficha();
        f.antes = f.ahora = n;
        f.id = n.id;
        fichas.add(f);
        return f;
    }

    private Ficha conocida(Nota n) {
        for (Ficha f : fichas) if (f.antes != null && (f.antes == n || (n.id > 0 && f.id == n.id && f.antes.pagina == n.pagina))) return f;
        return null;
    }

    /** Una leída del documento, como tiene que quedar; null si se ha borrado. */
    Nota ahora(Nota n) {
        Ficha f = conocida(n);
        return f == null ? n : f.ahora;
    }

    /** La que hay bajo el punto, la de encima si son varias; null si no hay ninguna. `delDocumento`: las de esa página. */
    Ficha en(int pagina, Nota[] delDocumento, boolean seGuarda, float x, float y, float margen) {
        List<Nota> v = new ArrayList<>();
        for (Nota n : delDocumento) {
            Nota q = ahora(n);
            if (q != null && q.tocable(seGuarda)) v.add(n);
        }
        List<Ficha> nuevas = nuevas(pagina);
        for (Ficha f : nuevas) v.add(f.ahora);
        Nota n = Caja.en(v.toArray(new Nota[0]), x, y, margen, q -> true);
        if (n == null) return null;
        for (Ficha f : nuevas) if (f.ahora == n) return f;
        return ficha(n);
    }

    /** Las de esa página que aún no están en el documento. */
    List<Ficha> nuevas(int pagina) {
        List<Ficha> v = new ArrayList<>();
        for (Ficha f : fichas) if (f.antes == null && f.ahora != null && f.ahora.pagina == pagina) v.add(f);
        return v;
    }

    /* ---------- cambiar ---------- */

    private void poner(Ficha f, Nota n) {
        while (pasos.size() > hechos) pasos.remove(pasos.size() - 1);
        pasos.add(new Paso(f, f.ahora, n));
        if (pasos.size() > TOPE_PASOS) pasos.remove(0);
        hechos = pasos.size();
        f.ahora = n;
    }

    Ficha anadir(Nota n) {
        dibujo = null;
        Ficha f = new Ficha();
        fichas.add(f);
        poner(f, n);
        return f;
    }

    void cambiar(Ficha f, int color, String texto) {
        dibujo = null;
        if (f.ahora != null && (color != f.ahora.color || !(texto == null ? "" : texto).equals(f.ahora.texto == null ? "" : f.ahora.texto))) {
            poner(f, f.ahora.con(color, texto));
        }
    }

    void borrar(Ficha f) {
        dibujo = null;
        if (f.ahora != null) poner(f, null);
    }

    /** Un tramo a mano. Los que se hacen seguidos, con el mismo color y en la misma página, son una sola anotación. */
    void trazar(int pagina, int color, float grosor, float[] tramo) {
        Ficha f = dibujo;
        Nota n = f == null || f.antes != null || f.enMarcha ? null : f.ahora;
        if (n != null && n.pagina == pagina && n.color == color && n.grosor == grosor) {
            poner(f, n.conTramo(tramo));
            return;
        }
        f = anadir(Nota.trazo(pagina, color, grosor, tramo));
        dibujo = f;
    }

    /** Se ha dejado de dibujar: lo siguiente será otra. */
    void acabarDibujo() { dibujo = null; }

    boolean puedeDeshacer() { return hechos > 0; }
    boolean puedeRehacer() { return hechos < pasos.size(); }

    /** Devuelve la página en la que ha cambiado algo, o -1. */
    int deshacer() {
        while (hechos > 0) {
            Paso p = pasos.get(--hechos);
            if (!p.f.posible(p.de)) continue;
            p.f.ahora = p.de;
            return (p.de != null ? p.de : p.a).pagina;
        }
        return -1;
    }

    int rehacer() {
        while (hechos < pasos.size()) {
            Paso p = pasos.get(hechos++);
            if (!p.f.posible(p.a)) continue;
            p.f.ahora = p.a;
            return (p.a != null ? p.a : p.de).pagina;
        }
        return -1;
    }

    /* ---------- para guardar ---------- */

    /** Lo que hay que escribir. Después, `guardadas` o `noGuardadas`. */
    void apuntar(Edicion e) {
        for (Ficha f : fichas) {
            f.enMarcha = f.pendiente();
            f.guardandose = f.ahora;
            if (!f.enMarcha) continue;
            Nota a = f.antes, n = f.ahora;
            if (a == null || (n != null && !a.mismoDibujo(n))) e.nuevas.add(n);
            if (a == null) continue;
            if (n == null || !a.mismoDibujo(n)) e.cambio(a.pagina, f.id, true, -1, null);
            else e.cambio(a.pagina, f.id, false, n.color == a.color ? -1 : n.color, n.conTexto() ? n.texto.equals(a.texto) ? null : n.texto : a.conTexto() ? "" : null);
        }
    }

    /** El documento abierto ya es el nuevo. `ids`: los de las nuevas, en el orden de `apuntar`. */
    void guardadas(int[] ids) {
        int k = 0;
        for (Ficha f : fichas) {
            if (!f.enMarcha) continue;
            Nota n = f.guardandose;
            if (n == null) f.id = 0;
            else if (f.antes == null || !f.antes.mismoDibujo(n)) f.id = ids[k++];
            f.antes = n;
        }
        noGuardadas();
    }

    /** El documento sigue como estaba. */
    void noGuardadas() {
        for (Ficha f : fichas) {
            f.enMarcha = false;
            f.guardandose = null;
        }
    }

    /* ---------- por si el sistema cierra la aplicación en segundo plano ---------- */

    void escribir(DataOutputStream s) throws IOException {
        for (Ficha f : fichas) {
            if (!f.pendiente()) continue;
            s.writeInt(f.id);
            Nota.escribir(s, f.antes);
            Nota.escribir(s, f.ahora);
        }
        s.writeInt(-1);
    }

    void leer(DataInputStream e) throws IOException {
        for (int id; (id = e.readInt()) >= 0; ) {
            Ficha f = new Ficha();
            f.id = id;
            f.antes = Nota.leer(e);
            f.ahora = Nota.leer(e);
            fichas.add(f);
        }
    }
}
