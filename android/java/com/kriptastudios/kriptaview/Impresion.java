// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.print.PageRange;
import android.print.PrintAttributes;
import android.print.PrintDocumentAdapter;
import android.print.PrintDocumentInfo;

import java.io.FileInputStream;
import java.io.IOException;
import java.nio.channels.FileChannel;

/**
 * Imprime el PDF tal cual: el sistema se encarga de escoger páginas y ajustarlas al papel. No necesita el documento
 * abierto, solo su fichero: el sistema puede pedirlo cuando la vista ya se ha cerrado.
 */
final class Impresion extends PrintDocumentAdapter {
    private final ParcelFileDescriptor origen;
    private final String nombre;
    private final int paginas;

    /** Se queda con un duplicado de `origen`, que cierra al acabar. */
    Impresion(ParcelFileDescriptor origen, String nombre, int paginas) throws IOException {
        this.origen = origen.dup();
        this.nombre = nombre;
        this.paginas = paginas;
    }

    @Override public void onLayout(PrintAttributes antes, PrintAttributes ahora, CancellationSignal c, LayoutResultCallback r, Bundle b) {
        if (c.isCanceled()) {
            r.onLayoutCancelled();
            return;
        }
        r.onLayoutFinished(new PrintDocumentInfo.Builder(nombre).setContentType(PrintDocumentInfo.CONTENT_TYPE_DOCUMENT)
                .setPageCount(paginas).build(), false);
    }

    @Override public void onWrite(PageRange[] paginas, ParcelFileDescriptor destino, CancellationSignal c, WriteResultCallback r) {
        ParcelFileDescriptor mio;
        try {
            mio = origen.dup(); /* onFinish puede llegar con la copia en marcha */
        } catch (IOException e) {
            r.onWriteFailed(null);
            return;
        }
        Hilos.fondo(() -> {
            boolean entero = false;
            try {
                entero = copiar(mio, destino, c);
            } catch (IOException e) {
                /* queda a medias */
            }
            /* un solo aviso, y con la salida ya cerrada */
            if (entero) r.onWriteFinished(new PageRange[] {PageRange.ALL_PAGES});
            else if (c.isCanceled()) r.onWriteCancelled();
            else r.onWriteFailed(null);
        });
    }

    /** Cierra los dos. false: cancelado. */
    private static boolean copiar(ParcelFileDescriptor origen, ParcelFileDescriptor destino, CancellationSignal c) throws IOException {
        try (ParcelFileDescriptor.AutoCloseOutputStream s = new ParcelFileDescriptor.AutoCloseOutputStream(destino);
             FileInputStream i = new ParcelFileDescriptor.AutoCloseInputStream(origen)) {
            FileChannel e = i.getChannel(), f = s.getChannel();
            /* con posición explícita: un duplicado la comparte con el descriptor del motor y no se debe mover */
            long n = e.size(), p = 0;
            while (p < n) {
                if (c.isCanceled()) return false;
                long k = e.transferTo(p, Math.min(n - p, 4 << 20), f);
                if (k <= 0) throw new IOException("fichero cortado");
                p += k;
            }
        }
        return true;
    }

    @Override public void onFinish() {
        cerrar();
    }

    void cerrar() {
        try {
            origen.close();
        } catch (IOException e) {
            /* solo se leía */
        }
    }
}
