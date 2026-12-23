// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.ContentResolver;
import android.content.Context;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.util.Log;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.List;

/**
 * Los cambios pendientes de un documento y cómo se guardan. Pasa de una actividad a la que la sustituye.
 *
 * El documento abierto puede estar leyendo su fichero mientras se ve, así que nunca se escribe en él: se escribe entero
 * en un temporal, se abre ese, releva al viejo en la pantalla y, con el viejo ya cerrado, se copia a su sitio y se
 * comprueba. Si la copia falla no se pierde nada: el temporal lo tiene todo y se puede llevar a otra parte.
 */
final class Guardado {
    interface Pantalla {
        /** Cambia el documento que se ve por este y, hecho el cambio, llama a `hecho`. */
        void relevar(Documento nuevo, Runnable hecho);
        /** `sitio`: dónde ha quedado, o null si no se ha podido. */
        void alGuardar(int error, Apertura sitio);
    }

    final Formulario formulario = new Formulario();
    Pantalla pantalla;
    boolean enMarcha;
    /** Ha fallado al escribir encima del original: puede haber quedado cortado. */
    boolean cortado;
    /** El documento que se ve, con todo aplicado, que no se ha podido llevar a su sitio. */
    private File temporal;
    private final Handler interfaz = new Handler(Looper.getMainLooper());

    boolean hay() { return temporal != null || formulario.hay(); }

    /** La única llamada con la que se escribe un documento cambiado. Bloquea. */
    static int escribir(Documento d, List<Formulario.Cambio> v, File f) {
        return Nucleo.guardar(d.s, Formulario.ids(v), Formulario.valores(v), Nucleo.utf8(f.getPath()));
    }

    /** `recien`: el destino lo acaba de crear el selector y, si no se llega a escribir, se quita. */
    void guardar(Context c, Apertura ap, Uri destino, boolean recien) {
        if (enMarcha) return;
        enMarcha = true;
        Context app = c.getApplicationContext();
        List<Formulario.Cambio> v = formulario.foto();
        Documento viejo = ap.doc;
        if (v.isEmpty() || !viejo.tomar()) {
            Hilos.fondo(() -> llevar(app, viejo, destino, recien));
            return;
        }
        Hilos.fondo(() -> {
            File f = null;
            Apertura a = new Apertura(destino);
            int error;
            try {
                f = File.createTempFile("guardado", ".pdf", app.getCacheDir());
                error = escribir(viejo, v, f);
                if (error == Nucleo.OK) a.abrirTemporal(app, f);
            } catch (Documento.NoSeAbre e) {
                error = e.error;
            } catch (IOException | RuntimeException e) {
                Log.w("KriptaView", "guardar", e);
                error = Nucleo.E_FICHERO;
            } finally {
                viejo.dejar();
            }
            File hecho = f;
            int r = error;
            interfaz.post(() -> {
                if (r != Nucleo.OK) {
                    formulario.noGuardados();
                    borrar(hecho);
                    if (recien) Hilos.fondo(() -> quitar(app, destino));
                    acabar(r, null);
                    return;
                }
                borrar(temporal);
                temporal = hecho;
                Runnable sigue = () -> viejo.alCerrar(() -> Hilos.fondo(() -> llevar(app, a.doc, destino, recien)));
                if (pantalla == null || viejo.cerrado()) { /* se ha ido mientras tanto: se acaba de guardar igual */
                    a.doc.cerrar();
                    sigue.run();
                    return;
                }
                pantalla.relevar(a.doc, () -> {
                    formulario.guardados();
                    ap.doc = a.doc;
                    ap.descriptor = a.descriptor;
                    sigue.run();
                    viejo.cerrar();
                });
            });
        });
    }

    /** Copia el temporal al destino. Bloquea. */
    private void llevar(Context app, Documento d, Uri destino, boolean recien) {
        int error = Nucleo.OK;
        Apertura a = new Apertura(destino);
        try {
            copiar(app.getContentResolver(), temporal, destino);
            a.trasGuardar(app, d, temporal.length());
        } catch (IOException | RuntimeException e) {
            Log.w("KriptaView", "llevar a su sitio", e);
            error = Nucleo.E_FICHERO;
            if (recien) quitar(app, destino);
        }
        int r = error;
        interfaz.post(() -> {
            if (r == Nucleo.OK) cortado = false;
            else if (!recien) cortado = true;
            if (r == Nucleo.OK || pantalla == null) {
                borrar(temporal);
                temporal = null;
            }
            acabar(r, r == Nucleo.OK ? a : null);
        });
    }

    private void acabar(int error, Apertura sitio) {
        enMarcha = false;
        if (pantalla != null) pantalla.alGuardar(error, sitio);
    }

    /** La interfaz ha terminado. Si se está guardando, se acaba. */
    void soltar() {
        pantalla = null;
        if (enMarcha) return;
        borrar(temporal);
        temporal = null;
    }

    private static void borrar(File f) {
        //noinspection ResultOfMethodCallIgnored
        if (f != null) f.delete();
    }

    private static void quitar(Context c, Uri u) {
        try {
            DocumentsContract.deleteDocument(c.getContentResolver(), u);
        } catch (FileNotFoundException | RuntimeException e) {
            /* queda un fichero vacío: lo ha creado el usuario y lo ve */
        }
    }

    /** Escribe y vuelve a leer: hay proveedores que no avisan de que se han quedado a medias. */
    static void copiar(ContentResolver r, File de, Uri a) throws IOException {
        try (ParcelFileDescriptor d = r.openFileDescriptor(a, "wt")) {
            if (d == null) throw new FileNotFoundException();
            try (FileInputStream e = new FileInputStream(de); FileOutputStream s = new FileOutputStream(d.getFileDescriptor())) {
                byte[] b = new byte[1 << 16];
                for (int n; (n = e.read(b)) > 0; ) s.write(b, 0, n);
                try {
                    s.getFD().sync();
                } catch (IOException x) {
                    /* una tubería no se puede sincronizar */
                }
            }
        }
        for (int i = 0; ; i++) { /* y los hay que acaban de escribir un poco después de que se les cierre */
            try (InputStream x = r.openInputStream(a); InputStream y = new FileInputStream(de)) {
                if (x != null && iguales(x, y)) return;
            }
            if (i == 4) throw new IOException("la copia no coincide");
            android.os.SystemClock.sleep(200L << i);
        }
    }

    private static boolean iguales(InputStream a, InputStream b) throws IOException {
        BufferedInputStream x = new BufferedInputStream(a, 1 << 16), y = new BufferedInputStream(b, 1 << 16);
        for (int c; (c = x.read()) == y.read(); ) if (c < 0) return true;
        return false;
    }
}
