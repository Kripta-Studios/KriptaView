// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Lo que se ha rellenado y aún no se ha guardado. Los campos con el mismo nombre son uno solo repetido por el documento,
 * o un grupo del que se marca una opción, así que hay como mucho un cambio por nombre. Solo del hilo de interfaz.
 */
final class Formulario {
    static final int TEXTO = 0, CASILLA = 1, RADIO = 2, DESPLEGABLE = 3, LISTA = 4;
    static final int SOLO_LECTURA = 1, OBLIGATORIO = 2, VARIAS_LINEAS = 4, CONTRASENA = 8, EDITABLE = 16, CASILLAS = 64;

    static final class Campo extends Caja {
        int pagina, tipo, marcas, id, elegida = -1, largo;
        /** Cómo se escribe: tamaño de la letra con su valor de ahora, marco y puntos por unidad. */
        float cuerpo = 12, borde = 1, unidad = 1;
        int color, alineacion, giro;
        boolean fija;
        String nombre = "", rotulo, valor;
        boolean marcado;
        String[] opciones = {};

        boolean rellenable() {
            return id > 0 && tipo <= LISTA && (marcas & (SOLO_LECTURA | CONTRASENA)) == 0;
        }

        boolean marcable() { return tipo == CASILLA || tipo == RADIO; }

        /** Se escribe en él; un desplegable, solo si lo admite. */
        boolean escribible() { return tipo == TEXTO || (tipo == DESPLEGABLE && (marcas & EDITABLE) != 0); }

        boolean variasLineas() { return tipo == TEXTO && (marcas & VARIAS_LINEAS) != 0; }

        Letra componer(String s) {
            float[] m = {x0, y0, x1, y1, cuerpo, borde, unidad};
            return Letra.componer(this, s, Nucleo.cuerpo(tipo, marcas, giro, fija, m, Nucleo.utf8(s)));
        }

        String clave() { return nombre.isEmpty() ? "#" + id : nombre; }

        /** Cómo llamarlo ante quien lo rellena. */
        String etiqueta() {
            if (rotulo != null && !rotulo.trim().isEmpty()) return rotulo.trim();
            return nombre.substring(nombre.lastIndexOf('.') + 1);
        }
    }

    static final class Cambio {
        final int id;
        /** Texto u opción; en casillas y radios, lo que representa la marcada. */
        final String valor;
        final boolean marcable, marca;
        /** Deja el campo como está en el documento abierto. Solo hace falta apuntarlo mientras se guarda otra cosa. */
        boolean original;
        /** Lo ya compuesto para enseñarlo en la página: es de quien dibuja. */
        Letra dibujo;

        Cambio(int id, String valor, boolean marcable, boolean marca) {
            this.id = id;
            this.valor = valor == null ? "" : valor;
            this.marcable = marcable;
            this.marca = marca;
        }

        boolean igual(Cambio c) { return id == c.id && marcable == c.marcable && marca == c.marca && valor.equals(c.valor); }
    }

    private final Map<String, Cambio> cambios = new LinkedHashMap<>();
    /** Lo que se está escribiendo ahora en el documento nuevo; vacío si no se está guardando. */
    private Map<String, Cambio> guardandose = new LinkedHashMap<>();

    boolean hay() { return !cambios.isEmpty(); }

    Cambio cambio(Campo c) { return cambios.get(c.clave()); }

    boolean marcado(Campo c) {
        Cambio x = cambio(c);
        if (x == null) return c.marcado;
        return x.marca && (x.id == c.id || (c.tipo == CASILLA && !x.valor.isEmpty() && x.valor.equals(c.valor)));
    }

    String valor(Campo c) {
        Cambio x = cambio(c);
        return x != null ? x.valor : c.valor == null ? "" : c.valor;
    }

    /** Si en la página se ve otra cosa que lo que hay en el documento. */
    boolean distinto(Campo c) {
        if (cambios.isEmpty() || !c.rellenable()) return false;
        return c.marcable() ? marcado(c) != c.marcado : cambio(c) != null;
    }

    /** Un toque en una casilla o un radio. `pagina`: los campos de la suya. false: no cambia nada. */
    boolean pulsar(Campo c, Campo[] pagina) {
        if (!c.rellenable() || !c.marcable()) return false;
        boolean si = !marcado(c);
        if (!si && c.tipo == RADIO) return false; /* de un grupo de radios siempre queda uno */
        boolean habia = false;
        for (Campo o : pagina) habia |= o.marcado && o.clave().equals(c.clave());
        poner(c, new Cambio(c.id, c.valor, true, si), si ? c.marcado : !habia && !c.marcado);
        return true;
    }

    void escribir(Campo c, String s) {
        if (!c.rellenable() || c.marcable()) return;
        if (!s.equals(valor(c))) poner(c, new Cambio(c.id, s, false, false), s.equals(c.valor == null ? "" : c.valor));
    }

    /** `original`: vuelve a estar como en el documento, y no hay nada que guardar... salvo que se esté guardando otra cosa. */
    private void poner(Campo c, Cambio x, boolean original) {
        x.original = original;
        if (original && !guardandose.containsKey(c.clave())) cambios.remove(c.clave());
        else cambios.put(c.clave(), x);
    }

    /* ---------- para guardar (Edicion) ---------- */

    /** Lo que hay que guardar. Se empieza: después, `guardados` o `noGuardados`. */
    List<Cambio> foto() {
        guardandose = new LinkedHashMap<>(cambios);
        return new ArrayList<>(cambios.values());
    }

    /** Lo de la última foto ya está en el documento; lo que se haya cambiado mientras se guardaba sigue pendiente. */
    void guardados() {
        for (Map.Entry<String, Cambio> e : guardandose.entrySet()) {
            Cambio c = cambios.get(e.getKey());
            if (c != null && c.igual(e.getValue())) cambios.remove(e.getKey());
        }
        for (Cambio c : cambios.values()) c.original = false;
        guardandose = new LinkedHashMap<>();
    }

    /** El documento sigue como estaba. */
    void noGuardados() {
        cambios.values().removeIf(c -> c.original);
        guardandose = new LinkedHashMap<>();
    }

    static int[] ids(List<Cambio> v) {
        int[] r = new int[v.size()];
        for (int i = 0; i < r.length; i++) r[i] = v.get(i).id;
        return r;
    }

    static byte[][] valores(List<Cambio> v) {
        byte[][] r = new byte[v.size()][];
        for (int i = 0; i < r.length; i++) {
            Cambio c = v.get(i);
            r[i] = Nucleo.utf8(!c.marcable ? c.valor : c.marca ? "1" : "");
        }
        return r;
    }

    /* ---------- por si el sistema cierra la aplicación en segundo plano ---------- */

    /** Cuatro textos por cambio; null si no hay o si es demasiado para el estado de una actividad. */
    String[] aTextos() {
        if (cambios.isEmpty()) return null;
        List<String> v = new ArrayList<>();
        int largo = 0;
        for (Map.Entry<String, Cambio> e : cambios.entrySet()) {
            Cambio c = e.getValue();
            v.add(e.getKey());
            v.add(String.valueOf(c.id));
            v.add(!c.marcable ? "t" : c.marca ? "s" : "n");
            v.add(c.valor);
            largo += e.getKey().length() + c.valor.length() + 16;
        }
        return largo > 100000 ? null : v.toArray(new String[0]);
    }

    void deTextos(String[] v) {
        for (int i = 0; v != null && i + 3 < v.length; i += 4) {
            cambios.put(v[i], new Cambio(Integer.parseInt(v[i + 1]), v[i + 3], !v[i + 2].equals("t"), v[i + 2].equals("s")));
        }
    }

    /** Los campos de una página, como los da el núcleo. Bloquea. */
    static Campo[] leer(long s, int pagina) {
        Object[] r = Nucleo.campos(s, pagina);
        int[] a = (int[]) r[0];
        float[] b = (float[]) r[1];
        Object[] nombre = (Object[]) r[2], rotulo = (Object[]) r[3], valor = (Object[]) r[4], opciones = (Object[]) r[5];
        Campo[] v = new Campo[nombre.length];
        for (int i = 0; i < v.length; i++) {
            Campo c = v[i] = new Campo();
            c.pagina = pagina;
            int p = i * 10, q = i * 7;
            c.tipo = a[p];
            c.marcas = a[p + 1];
            c.id = a[p + 2];
            c.marcado = a[p + 3] != 0;
            c.elegida = a[p + 4];
            c.largo = a[p + 5];
            c.color = a[p + 6];
            c.alineacion = a[p + 7];
            c.giro = a[p + 8];
            c.fija = a[p + 9] != 0;
            c.poner(b[q], b[q + 1], b[q + 2], b[q + 3]);
            c.cuerpo = b[q + 4];
            c.borde = b[q + 5];
            c.unidad = b[q + 6];
            String t = Nucleo.cadena((byte[]) nombre[i]);
            if (t != null) c.nombre = t;
            c.rotulo = Nucleo.cadena((byte[]) rotulo[i]);
            c.valor = Nucleo.cadena((byte[]) valor[i]);
            Object[] o = (Object[]) opciones[i];
            if (o == null) continue;
            c.opciones = new String[o.length];
            for (int k = 0; k < o.length; k++) {
                t = Nucleo.cadena((byte[]) o[k]);
                c.opciones[k] = t == null ? "" : t;
            }
        }
        return v;
    }
}
