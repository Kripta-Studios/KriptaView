// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Build;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.List;

/** Lo que la aplicación guarda: recientes, sus miniaturas y los ajustes de lectura. */
final class Almacen {
    private static Almacen uno;
    private final Context c;
    private final File miniaturas;
    private final Recientes recientes;
    private boolean leidos;
    final SharedPreferences ajustes;

    static synchronized Almacen de(Context c) {
        if (uno == null) uno = new Almacen(c.getApplicationContext());
        return uno;
    }

    private Almacen(Context c) {
        this.c = c;
        miniaturas = new File(c.getFilesDir(), "miniaturas");
        recientes = new Recientes(new File(c.getFilesDir(), "recientes"));
        ajustes = c.getSharedPreferences("ajustes", Context.MODE_PRIVATE);
    }

    /** Lee el fichero la primera vez: fuera del hilo de interfaz. */
    synchronized Recientes recientes() {
        if (!leidos) {
            recientes.leer();
            leidos = true;
        }
        return recientes;
    }

    void apuntar(Recientes.Entrada x) {
        Hilos.ficheros(() -> {
            List<Recientes.Entrada> fuera = recientes().apuntar(x);
            for (Recientes.Entrada y : fuera) soltar(y);
            escribir();
        });
    }

    void quitar(Recientes.Entrada x, Runnable alAcabar) {
        Hilos.ficheros(() -> {
            recientes().quitar(x.uri);
            soltar(x);
            escribir();
            if (alAcabar != null) alAcabar.run();
        });
    }

    private void escribir() {
        try {
            recientes.escribir();
        } catch (IOException e) {
            Log.w("KriptaView", "no se han podido guardar los recientes", e);
        }
    }

    private void soltar(Recientes.Entrada x) {
        try {
            if (x.reabrible) c.getContentResolver().releasePersistableUriPermission(Uri.parse(x.uri),
                    Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        } catch (SecurityException e) {
            /* el permiso ya no existía */
        }
        //noinspection ResultOfMethodCallIgnored
        miniatura(x).delete();
    }

    private File miniatura(Recientes.Entrada x) {
        return new File(miniaturas, x.clave() + ".webp");
    }

    /** Bloquea. */
    Bitmap leerMiniatura(Recientes.Entrada x) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inPreferredConfig = Bitmap.Config.HARDWARE;
        return BitmapFactory.decodeFile(miniatura(x).getPath(), o);
    }

    /** Dibuja y guarda la de la primera página, si no estaba o si el documento ha cambiado. Bloquea. */
    void hacerMiniatura(Documento d, Recientes.Entrada x, boolean otra) {
        File f = miniatura(x);
        if ((f.exists() && !otra) || !d.tomarDibujo()) return;
        Bitmap m = null;
        try {
            float[] t = new float[2];
            Nucleo.tamano(d.s, 0, t);
            int w = 240, h = Math.max(80, Math.min(480, Math.round(w * t[1] / t[0])));
            ByteBuffer b = ByteBuffer.allocateDirect(w * h * 4);
            if (Nucleo.pintar(d.s, 0, w, h, 0, Nucleo.CLARO, b) != 0) return;
            m = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            m.copyPixelsFromBuffer(b);
            //noinspection ResultOfMethodCallIgnored
            miniaturas.mkdirs();
            File nuevo = new File(f.getPath() + ".nuevo");
            try (FileOutputStream s = new FileOutputStream(nuevo)) {
                m.compress(Build.VERSION.SDK_INT >= 30 ? Bitmap.CompressFormat.WEBP_LOSSY : Bitmap.CompressFormat.WEBP, 82, s);
            }
            //noinspection ResultOfMethodCallIgnored
            nuevo.renameTo(f);
        } catch (IOException | OutOfMemoryError e) {
            Log.w("KriptaView", "miniatura", e);
        } finally {
            if (m != null) m.recycle();
            d.dejarDibujo();
        }
    }

    /* ---------- ajustes ---------- */

    /** El de la aplicación (Actividad), que no tiene que ver con el de la página. */
    int aspecto() { return ajustes.getInt("aspecto", Actividad.DEL_SISTEMA); }

    /** Los colores con que se ve la página: un tema de Nucleo. */
    int colorPagina() { return ajustes.getInt("color_pagina", Nucleo.CLARO); }

    void colorPagina(int tema) {
        SharedPreferences.Editor e = ajustes.edit().putInt("color_pagina", tema);
        if (tema > Nucleo.INVERTIDO) e.putInt("color_propio", tema & 0xffffff);
        e.apply();
    }

    int colorPropio() { return ajustes.getInt("color_propio", 0xc7edcc); }
}
