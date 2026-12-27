// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.util.Log;
import android.widget.Toast;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.HashSet;
import java.util.Set;

/**
 * Los cambios pendientes de un documento y cómo se guardan. Pasa de una actividad a la que la sustituye.
 *
 * El documento abierto puede estar leyendo su fichero mientras se ve, así que nunca se escribe en él: se escribe entero
 * en un temporal, se abre ese, releva al viejo en la pantalla y, con el viejo ya cerrado, se copia a su sitio y se
 * comprueba. Si al viejo solo le queda un dibujo que no acaba, se copia igual: ya no lo va a ver nadie. Si la copia falla no se pierde nada: el temporal lo tiene todo y se puede llevar a otra parte.
 */
final class Guardado {
    interface Pantalla {
        /** Cambia el documento que se ve por este y, hecho el cambio, llama a `hecho`. */
        void relevar(Documento nuevo, Runnable hecho);
        /** `sitio`: dónde ha quedado, o null si no se ha podido. */
        void alGuardar(int error, Apertura sitio);
    }

    final Formulario formulario = new Formulario();
    final Anotaciones notas = new Anotaciones();
    Pantalla pantalla;
    boolean enMarcha;
    /** Ha fallado al escribir encima del original: puede haber quedado cortado. */
    boolean cortado;
    /** Otra aplicación lo ha cambiado desde que se abrió: no se ha tocado. */
    boolean cambiado;
    /** Lo que se espera a los dibujos del viejo, en ms. */
    private static final int ESPERA = 5000;
    /** De `alGuardar`, además de los de Nucleo. */
    static final int CAMBIADO = 100;
    /** Se puede escribir en él sin preguntar: no está firmado, se ha aceptado, o ya lleva cambios. */
    boolean firmaVista;
    /** El documento que se ve, con todo aplicado, que no se ha podido llevar a su sitio. */
    private File temporal;
    /** Los que se están llevando a su sitio sin interfaz: de esos ya se ocupa quien empezó. En el hilo principal. */
    private static final Set<String> ACABANDO = new HashSet<>();
    private final Handler interfaz = new Handler(Looper.getMainLooper());

    boolean hay() { return temporal != null || sinEscribir(); }

    /** En su sitio ya no se puede guardar sin perder algo. */
    boolean soloCopia() { return cortado || cambiado; }

    /** Si lo que se ve no está entero en el documento abierto. */
    boolean sinEscribir() { return formulario.hay() || notas.hay(); }

    /** `recien`: el destino lo acaba de crear el selector y, si no se llega a escribir, se quita. */
    void guardar(Context c, Apertura ap, Uri destino, boolean recien) {
        if (enMarcha) return;
        enMarcha = true;
        Context app = c.getApplicationContext();
        Edicion e = new Edicion(formulario, notas);
        Documento viejo = ap.doc;
        if (e.vacia() || !viejo.tomar()) {
            Hilos.fondo(() -> llevar(app, viejo, destino, recien));
            return;
        }
        Hilos.fondo(() -> {
            File f = null;
            Apertura a = new Apertura(destino);
            int error;
            try {
                f = File.createTempFile("guardado", ".pdf", app.getCacheDir());
                error = e.escribir(viejo.s, f.getPath());
                if (error == Nucleo.OK) {
                    a.abrirTemporal(app, f);
                    Capa.llevar(viejo.s, a.doc.s); /* lo encendido y lo apagado no va en el fichero */
                }
            } catch (Documento.NoSeAbre x) {
                error = x.error;
            } catch (IOException | RuntimeException x) {
                Log.w("KriptaView", "guardar", x);
                error = Nucleo.E_FICHERO;
            } finally {
                viejo.dejar();
            }
            File hecho = f;
            int r = error;
            interfaz.post(() -> {
                if (r != Nucleo.OK) {
                    formulario.noGuardados();
                    notas.noGuardadas();
                    borrar(hecho);
                    if (recien) Hilos.fondo(() -> quitar(app, destino));
                    if (pantalla == null) decir(app, app.getString(R.string.no_guardado));
                    acabar(r, null);
                    return;
                }
                borrar(temporal);
                temporal = hecho;
                Runnable sigue = () -> viejo.alCerrar(() -> Hilos.fondo(() -> llevar(app, a.doc, destino, recien)), ESPERA);
                if (pantalla == null || viejo.cerrado()) { /* se ha ido mientras tanto: se acaba de guardar igual */
                    a.doc.cerrar();
                    sigue.run();
                    return;
                }
                pantalla.relevar(a.doc, () -> {
                    formulario.guardados();
                    notas.guardadas(e.ids());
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
        boolean tocado = false;
        Apertura a = new Apertura(destino);
        try {
            if (!recien && !encima(app.getContentResolver(), temporal, destino)) {
                error = CAMBIADO;
            } else {
                tocado = true;
                copiar(app.getContentResolver(), temporal, destino);
                a.trasGuardar(app, d, temporal.length());
            }
        } catch (IOException | RuntimeException e) {
            Log.w("KriptaView", "llevar a su sitio", e);
            error = Nucleo.E_FICHERO;
            if (recien) quitar(app, destino);
        }
        int r = error;
        boolean aMedias = tocado;
        interfaz.post(() -> {
            if (r == Nucleo.OK) {
                cortado = cambiado = false;
                firmaVista = true;
            }
            else if (r == CAMBIADO) cambiado = true;
            else if (!recien && aMedias) cortado = true;
            if (r != Nucleo.OK && pantalla == null) rescatar(app, temporal, destino);
            else if (r == Nucleo.OK) borrar(temporal);
            if (r == Nucleo.OK || pantalla == null) temporal = null;
            acabar(r, r == Nucleo.OK ? a : null);
        });
    }

    /** No se ha podido guardar y ya no hay ventana donde decirlo: a Descargas, que ahí se encuentra. */
    private static void rescatar(Context app, File f, Uri destino) {
        if (f == null) return;
        Hilos.fondo(() -> {
            Uri u = null;
            String nombre = null;
            try {
                Apertura a = new Apertura(destino);
                a.preguntar(app);
                nombre = app.getString(R.string.rescatado, a.nombre.replaceFirst("(?i)\\.pdf$", ""));
                ContentValues v = new ContentValues();
                v.put(MediaStore.MediaColumns.DISPLAY_NAME, nombre);
                v.put(MediaStore.MediaColumns.MIME_TYPE, "application/pdf");
                v.put(MediaStore.MediaColumns.IS_PENDING, 1); /* hasta que esté entero no lo ve nadie más */
                u = app.getContentResolver().insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
                if (u == null) throw new FileNotFoundException();
                copiar(app.getContentResolver(), f, u);
                v.clear();
                v.put(MediaStore.MediaColumns.IS_PENDING, 0);
                if (app.getContentResolver().update(u, v, null, null) != 1) throw new IOException("sin publicar");
                borrar(f);
            } catch (IOException | RuntimeException e) {
                Log.w("KriptaView", "rescatar", e); /* se queda en la caché */
                if (u != null) descartar(app, u);
                nombre = null;
            }
            String s = nombre == null ? app.getString(R.string.no_guardado) : app.getString(R.string.rescatado_en, nombre);
            new Handler(Looper.getMainLooper()).post(() -> decir(app, s));
        });
    }

    /** Lo que se ha quedado a medias en Descargas. */
    private static void descartar(Context app, Uri u) {
        try {
            app.getContentResolver().delete(u, null, null);
        } catch (RuntimeException e) {
            Log.w("KriptaView", "descartar", e); /* sigue pendiente: el sistema lo borra a los días */
        }
    }

    private static void decir(Context app, String s) { Toast.makeText(app, s, Toast.LENGTH_LONG).show(); }

    private void acabar(int error, Apertura sitio) {
        enMarcha = false;
        if (pantalla != null) pantalla.alGuardar(error, sitio);
    }

    /** La interfaz ha terminado. Si se está guardando, se acaba. `volvera`: la ha cerrado el sistema, y lo apuntado se rescata. */
    void soltar(boolean volvera) {
        pantalla = null;
        if (enMarcha) {
            if (temporal != null) ACABANDO.add(temporal.getName());
            return;
        }
        if (!volvera) borrar(temporal);
        temporal = null;
    }

    /** Para apuntarlo por si el sistema cierra la aplicación: dónde están los cambios que no se han podido llevar a su sitio. */
    String apuntado() { return temporal != null ? temporal.getName() : null; }

    /** Al volver: lo `apuntado` del documento `original`, a Descargas. */
    static void rescatarApuntado(Context c, String apuntado, Uri original) {
        File f = new File(c.getCacheDir(), new File(apuntado).getName());
        if (!ACABANDO.contains(apuntado) && f.length() > 0) rescatar(c.getApplicationContext(), f, original);
    }

    private static void borrar(File f) {
        //noinspection ResultOfMethodCallIgnored
        if (f != null) f.delete();
    }

    /** Lo que ha creado el selector y no se ha llegado a escribir entero. */
    static void quitar(Context c, Uri u) {
        try {
            DocumentsContract.deleteDocument(c.getContentResolver(), u);
        } catch (FileNotFoundException | RuntimeException e) {
            /* queda un fichero vacío: lo ha creado el usuario y lo ve */
        }
    }

    static void volcar(InputStream de, OutputStream a) throws IOException {
        byte[] b = new byte[1 << 16];
        for (int n; (n = de.read(b)) > 0; ) a.write(b, 0, n);
    }

    private static boolean encima(ContentResolver r, File nuevo, Uri a) throws IOException {
        try (InputStream x = r.openInputStream(a); InputStream y = new FileInputStream(nuevo)) {
            if (x == null) throw new FileNotFoundException();
            return Edicion.encima(x, y);
        }
    }

    /** Escribe y vuelve a leer: hay proveedores que no avisan de que se han quedado a medias. */
    static void copiar(ContentResolver r, File de, Uri a) throws IOException {
        try (ParcelFileDescriptor d = r.openFileDescriptor(a, "wt")) {
            if (d == null) throw new FileNotFoundException();
            try (FileInputStream e = new FileInputStream(de); FileOutputStream s = new FileOutputStream(d.getFileDescriptor())) {
                volcar(e, s);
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
