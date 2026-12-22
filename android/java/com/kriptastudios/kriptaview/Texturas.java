// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.graphics.Bitmap;
import android.graphics.ColorSpace;
import android.hardware.HardwareBuffer;

/** Envuelve la memoria en la que ha pintado el motor en un Bitmap HARDWARE: la GPU la lee sin copiarla. */
final class Texturas implements Documento.Texturas {
    private static final ColorSpace SRGB = ColorSpace.get(ColorSpace.Named.SRGB);

    @Override public Object crear(Object memoria, int ancho, int alto) {
        try (HardwareBuffer b = (HardwareBuffer) memoria) {
            Bitmap m = Bitmap.wrapHardwareBuffer(b, SRGB);
            if (m != null) m.setHasAlpha(false); /* opaca: se dibuja sin mezclar */
            return m;
        }
    }

    /** Lo ya apuntado en un fotograma conserva su propia referencia, así que se puede soltar en cualquier momento. */
    @Override public void quitar(Object textura) {
        ((Bitmap) textura).recycle();
    }
}
