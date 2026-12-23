// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.Context;
import android.content.res.AssetManager;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

/** Las letras para los PDF que no traen las suyas (nucleo/fuentes). El motor solo las lee de ficheros. */
final class Letras {
    private static final String CARPETA = "fuentes";

    private Letras() {}

    /** Antes de abrir un documento. Bloquea la primera vez; al actualizar la aplicación, el sistema vacía esta carpeta. */
    static synchronized void preparar(Context c) {
        File a = new File(c.getCodeCacheDir(), CARPETA);
        AssetManager m = c.getAssets();
        try {
            if (!a.isDirectory() && !a.mkdirs()) throw new IOException(a.getPath());
            for (String n : m.list(CARPETA)) {
                File f = new File(a, n), nuevo = new File(a, n + ".nuevo");
                if (f.exists()) continue;
                try (InputStream e = m.open(CARPETA + "/" + n); FileOutputStream s = new FileOutputStream(nuevo)) {
                    Guardado.volcar(e, s);
                }
                if (!nuevo.renameTo(f)) throw new IOException(n);
            }
        } catch (IOException e) {
            Log.w("KriptaView", "letras", e); /* sin sitio en el teléfono: el documento se abre igual */
        }
        Nucleo.fuentes(Nucleo.utf8(a.getPath()));
    }
}
