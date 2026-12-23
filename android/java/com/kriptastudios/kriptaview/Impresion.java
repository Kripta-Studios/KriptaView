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
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.channels.FileChannel;

/** Imprime el PDF tal cual: el sistema se encarga de escoger páginas y ajustarlas al papel. */
final class Impresion extends PrintDocumentAdapter {
    private final Documento doc;
    private final ParcelFileDescriptor origen;
    private final String nombre;

    /** El documento ya viene tomado; se deja al acabar. */
    Impresion(Documento doc, ParcelFileDescriptor origen, String nombre) {
        this.doc = doc;
        this.origen = origen;
        this.nombre = nombre;
    }

    @Override public void onLayout(PrintAttributes antes, PrintAttributes ahora, CancellationSignal c, LayoutResultCallback r, Bundle b) {
        if (c.isCanceled()) {
            r.onLayoutCancelled();
            return;
        }
        r.onLayoutFinished(new PrintDocumentInfo.Builder(nombre).setContentType(PrintDocumentInfo.CONTENT_TYPE_DOCUMENT)
                .setPageCount(doc.paginas).build(), false);
    }

    @Override public void onWrite(PageRange[] paginas, ParcelFileDescriptor destino, CancellationSignal c, WriteResultCallback r) {
        if (!doc.tomar()) { /* que no se cierre a medio copiar */
            r.onWriteFailed(null);
            return;
        }
        Hilos.fondo(() -> {
            /* con posición explícita: el descriptor se comparte con el motor y no se debe mover */
            try (FileOutputStream s = new FileOutputStream(destino.getFileDescriptor())) {
                FileChannel e = new FileInputStream(origen.getFileDescriptor()).getChannel();
                FileChannel f = s.getChannel();
                long n = e.size(), p = 0;
                while (p < n) {
                    if (c.isCanceled()) {
                        r.onWriteCancelled();
                        return;
                    }
                    long k = e.transferTo(p, Math.min(n - p, 4 << 20), f);
                    if (k <= 0) throw new IOException("fichero cortado");
                    p += k;
                }
                r.onWriteFinished(new PageRange[] {PageRange.ALL_PAGES});
            } catch (IOException e) {
                r.onWriteFailed(null);
            } finally {
                doc.dejar();
            }
        });
    }

    @Override public void onFinish() {
        Hilos.fondo(doc::dejar);
    }
}
