// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/**
 * Documentos abiertos y por dónde iba cada uno, en un fichero propio. Los que llegan de otra aplicación sin permiso
 * duradero también se apuntan, para recordar la posición, pero no se enseñan: no se podrían volver a abrir.
 */
final class Recientes {
    private static final int MARCA = 0x4b565231; // KVR1
    static final int TOPE = 100;

    static final class Entrada {
        String uri = "", nombre = "";
        long tamano = -1, fecha;
        int paginas, pagina;
        /** Altura de la página (puntos) que quedaba arriba. */
        float y;
        /** 0: ajustado al ancho; si no, el zoom respecto a ese ajuste. */
        float zoom;
        int giro;
        boolean reabrible;

        /** Nombre de fichero para su miniatura. */
        String clave() {
            long h = 1125899906842597L;
            for (int i = 0; i < uri.length(); i++) h = 31 * h + uri.charAt(i);
            return Long.toHexString(h);
        }

        int porcentaje() {
            return paginas <= 1 ? 100 : Math.round(pagina * 100f / (paginas - 1));
        }
    }

    private final File fichero;
    private final List<Entrada> lista = new ArrayList<>();

    Recientes(File fichero) {
        this.fichero = fichero;
    }

    synchronized void leer() {
        lista.clear();
        try (DataInputStream e = new DataInputStream(new BufferedInputStream(new FileInputStream(fichero)))) {
            if (e.readInt() != MARCA) return;
            int n = Math.min(e.readInt(), TOPE);
            for (int i = 0; i < n; i++) {
                Entrada x = new Entrada();
                x.uri = e.readUTF();
                x.nombre = e.readUTF();
                x.tamano = e.readLong();
                x.fecha = e.readLong();
                x.paginas = e.readInt();
                x.pagina = e.readInt();
                x.y = e.readFloat();
                x.zoom = e.readFloat();
                x.giro = e.readInt();
                x.reabrible = e.readBoolean();
                lista.add(x);
            }
        } catch (IOException | RuntimeException e) {
            /* no hay fichero, o está a medias: se queda con lo leído */
        }
    }

    /** Escribe uno nuevo y lo cambia por el anterior: si se corta a medias, sigue valiendo el de antes. */
    synchronized void escribir() throws IOException {
        File nuevo = new File(fichero.getPath() + ".nuevo");
        try (DataOutputStream s = new DataOutputStream(new BufferedOutputStream(new FileOutputStream(nuevo)))) {
            s.writeInt(MARCA);
            s.writeInt(lista.size());
            for (Entrada x : lista) {
                s.writeUTF(x.uri);
                s.writeUTF(x.nombre);
                s.writeLong(x.tamano);
                s.writeLong(x.fecha);
                s.writeInt(x.paginas);
                s.writeInt(x.pagina);
                s.writeFloat(x.y);
                s.writeFloat(x.zoom);
                s.writeInt(x.giro);
                s.writeBoolean(x.reabrible);
            }
        }
        if (!nuevo.renameTo(fichero)) throw new IOException("no se puede reemplazar " + fichero);
    }

    /** El mismo URI o, si llega por otro camino, el mismo nombre y tamaño. */
    synchronized Entrada buscar(String uri, String nombre, long tamano) {
        for (Entrada x : lista) if (x.uri.equals(uri)) return x;
        if (tamano > 0) for (Entrada x : lista) if (x.tamano == tamano && x.nombre.equals(nombre)) return x;
        return null;
    }

    /** Pone la entrada la primera y quita las repetidas. Devuelve las que se caen: hay que soltar lo suyo. */
    synchronized List<Entrada> apuntar(Entrada x) {
        x.uri = recortar(x.uri, 20000);
        x.nombre = recortar(x.nombre, 1000);
        List<Entrada> fuera = new ArrayList<>();
        for (int i = lista.size() - 1; i >= 0; i--) {
            Entrada y = lista.get(i);
            if (y == x || y.uri.equals(x.uri)) {
                lista.remove(i);
            } else if (y.tamano > 0 && y.tamano == x.tamano && y.nombre.equals(x.nombre) && !(y.reabrible && !x.reabrible)) {
                fuera.add(lista.remove(i));
            }
        }
        lista.add(0, x);
        while (lista.size() > TOPE) fuera.add(lista.remove(lista.size() - 1));
        return fuera;
    }

    synchronized void quitar(String uri) {
        for (int i = lista.size() - 1; i >= 0; i--) if (lista.get(i).uri.equals(uri)) lista.remove(i);
    }

    synchronized List<Entrada> visibles() {
        List<Entrada> v = new ArrayList<>();
        for (Entrada x : lista) if (x.reabrible) v.add(x);
        return v;
    }

    /** writeUTF no admite más de 65535 bytes, y un carácter puede ocupar tres. */
    private static String recortar(String s, int n) {
        return s == null ? "" : s.length() <= n ? s : s.substring(0, n);
    }
}
