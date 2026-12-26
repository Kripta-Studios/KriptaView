// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.app.ActivityManager;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;

/** Abre el documento de un URI. Todo bloquea. */
final class Apertura {
    Uri uri;
    String nombre = "";
    long tamano = -1;
    /** Se conserva para imprimir; se cierra con el documento. */
    ParcelFileDescriptor descriptor;
    Documento doc;
    Recientes.Entrada entrada;
    /** Se ha abierto con contraseña: de lo que contiene no se guarda nada, tampoco la miniatura. */
    boolean protegido;
    /** Se puede guardar en el mismo sitio. */
    boolean escribible;

    Apertura(Uri uri) {
        this.uri = uri;
    }

    /** Memoria para texturas: 1/32 de la del teléfono, entre 64 y 256 MB. */
    static long tope(Context c) {
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        c.getSystemService(ActivityManager.class).getMemoryInfo(m);
        return Math.max(64L << 20, Math.min(256L << 20, m.totalMem / 32));
    }

    /** Una vez y antes de usar el núcleo, que ahí aparta la copia de lo abierto si nadie le ha dicho dónde: Android no tiene /tmp. */
    private static synchronized void ponerTemporal(Context c) {
        if (Os.getenv("TMPDIR") != null) return;
        try {
            Os.setenv("TMPDIR", c.getCacheDir().getPath(), true);
        } catch (ErrnoException e) {
            /* sin ella, guarda desde el fichero */
        }
    }

    /** `clave`: UTF-8; se borra aquí. */
    void abrir(Context c, byte[] clave) throws Documento.NoSeAbre {
        ponerTemporal(c);
        try {
            if (nombre.isEmpty()) preguntar(c);
            if (descriptor == null) descriptor = descriptor(c);
            Letras.preparar(c);
            doc = Documento.abrir(descriptor.getFd(), clave, new Texturas(), tope(c));
            ParcelFileDescriptor d = descriptor;
            doc.alCerrar(() -> cerrar(d));
            protegido = clave != null;
            entrada = apunte(c);
            escribible = sePuedeEscribir(c);
        } catch (IOException | ErrnoException | RuntimeException e) {
            android.util.Log.w("KriptaView", "abrir", e);
            throw new Documento.NoSeAbre(Nucleo.E_FICHERO);
        } finally {
            if (clave != null) java.util.Arrays.fill(clave, (byte) 0);
        }
    }

    /** El documento recién guardado, aún en su temporal. */
    void abrirTemporal(Context c, File f) throws Documento.NoSeAbre, IOException {
        ParcelFileDescriptor d = descriptor = ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
        try {
            doc = Documento.abrir(d.getFd(), null, new Texturas(), tope(c));
        } catch (Documento.NoSeAbre e) {
            cerrar(d);
            throw e;
        }
        doc.alCerrar(() -> cerrar(d));
    }

    /** Lo que hay que saber del sitio en el que se acaba de guardar `d`. */
    void trasGuardar(Context c, Documento d, long largo) {
        doc = d;
        preguntar(c);
        tamano = largo;
        entrada = apunte(c);
        escribible = sePuedeEscribir(c);
    }

    private boolean sePuedeEscribir(Context c) {
        if (ContentResolver.SCHEME_FILE.equals(uri.getScheme())) return uri.getPath() != null && new File(uri.getPath()).canWrite();
        if (c.checkUriPermission(uri, android.os.Process.myPid(), android.os.Process.myUid(), Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
                != android.content.pm.PackageManager.PERMISSION_GRANTED) return false;
        if (!DocumentsContract.isDocumentUri(c, uri)) return true;
        try (Cursor r = c.getContentResolver().query(uri, new String[] {DocumentsContract.Document.COLUMN_FLAGS}, null, null, null)) {
            return r == null || !r.moveToFirst() || r.isNull(0) || (r.getInt(0) & DocumentsContract.Document.FLAG_SUPPORTS_WRITE) != 0;
        } catch (RuntimeException e) {
            return true; /* no lo dice: se intenta */
        }
    }

    /** Si no se ha llegado a abrir. */
    void abandonar() {
        if (doc != null) doc.cerrar();
        else cerrar(descriptor);
        descriptor = null;
    }

    private static void cerrar(ParcelFileDescriptor d) {
        try {
            if (d != null) d.close();
        } catch (IOException e) {
            /* no hay nada que hacer */
        }
    }

    void preguntar(Context c) {
        if (ContentResolver.SCHEME_CONTENT.equals(uri.getScheme())) {
            String[] q = {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
            try (Cursor r = c.getContentResolver().query(uri, q, null, null, null)) {
                if (r != null && r.moveToFirst()) {
                    int n = r.getColumnIndex(q[0]), t = r.getColumnIndex(q[1]);
                    if (n >= 0 && !r.isNull(n)) nombre = r.getString(n);
                    if (t >= 0 && !r.isNull(t)) tamano = r.getLong(t);
                }
            } catch (RuntimeException e) {
                /* hay proveedores que no responden: basta con el final del URI */
            }
        }
        if (nombre == null || nombre.isEmpty()) {
            String s = uri.getLastPathSegment();
            nombre = s == null ? "PDF" : s.substring(s.lastIndexOf('/') + 1);
        }
    }

    private ParcelFileDescriptor descriptor(Context c) throws IOException, ErrnoException {
        ParcelFileDescriptor d;
        if (ContentResolver.SCHEME_FILE.equals(uri.getScheme()) && uri.getPath() != null) {
            File f = new File(uri.getPath()).getCanonicalFile();
            /* otra aplicación no puede usarnos para leer nuestros propios ficheros */
            if (f.getPath().startsWith(c.getDataDir().getCanonicalPath())) throw new FileNotFoundException();
            d = ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
        } else {
            d = c.getContentResolver().openFileDescriptor(uri, "r");
        }
        if (d == null) throw new FileNotFoundException();
        if (OsConstants.S_ISREG(Os.fstat(d.getFileDescriptor()).st_mode)) {
            if (tamano < 0) tamano = d.getStatSize();
            return d;
        }
        /* una tubería: se copia, y se borra en cuanto está abierta */
        File f = File.createTempFile("entrada", ".pdf", c.getCacheDir());
        try (ParcelFileDescriptor origen = d;
             FileInputStream e = new FileInputStream(origen.getFileDescriptor());
             FileOutputStream s = new FileOutputStream(f)) {
            Guardado.volcar(e, s);
            tamano = f.length();
            return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
        } finally {
            //noinspection ResultOfMethodCallIgnored
            f.delete();
        }
    }

    /** La entrada de recientes: la que hubiera, con su posición, o una nueva. */
    private Recientes.Entrada apunte(Context c) {
        Recientes.Entrada x = Almacen.de(c).recientes().buscar(uri.toString(), nombre, tamano), y = new Recientes.Entrada();
        if (x != null) {
            y.pagina = Math.min(x.pagina, doc.paginas - 1);
            y.y = x.y;
            y.zoom = x.zoom;
            y.giro = x.giro;
            y.marcas = x.marcas;
        }
        y.uri = uri.toString();
        y.nombre = nombre;
        y.tamano = tamano;
        y.paginas = doc.paginas;
        y.fecha = System.currentTimeMillis();
        try {
            try {
                c.getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            } catch (SecurityException e) { /* sin permiso para escribir */
                c.getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            }
            y.reabrible = true;
        } catch (RuntimeException e) {
            /* vale para esta vez: se recuerda la posición, pero no se enseña en recientes */
        }
        return y;
    }
}
