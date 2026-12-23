// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.app.Activity;
import android.app.UiModeManager;
import android.content.Context;
import android.content.res.Configuration;
import android.os.Build;

/** Lo común de las pantallas: el aspecto elegido, claro u oscuro. Desde Android 12 lo recuerda el sistema para cada aplicación. */
abstract class Actividad extends Activity {
    static final int DEL_SISTEMA = 0, CLARO = 1, OSCURO = 2;
    private static final int[] MODO = {UiModeManager.MODE_NIGHT_AUTO, UiModeManager.MODE_NIGHT_NO, UiModeManager.MODE_NIGHT_YES},
            NOCHE = {Configuration.UI_MODE_NIGHT_UNDEFINED, Configuration.UI_MODE_NIGHT_NO, Configuration.UI_MODE_NIGHT_YES};

    static final int[] ASPECTOS = {R.string.aspecto_sistema, R.string.aspecto_claro, R.string.aspecto_oscuro};

    private int puesto;

    @Override protected void attachBaseContext(Context c) {
        super.attachBaseContext(c);
        if (Build.VERSION.SDK_INT >= 31) return;
        puesto = Almacen.de(c).aspecto();
        Configuration f = new Configuration();
        f.uiMode = NOCHE[puesto];
        applyOverrideConfiguration(f);
    }

    @Override protected void onStart() {
        super.onStart();
        ponerse();
    }

    final void aspecto(int cual) {
        Almacen.de(this).ajustes.edit().putInt("aspecto", cual).apply();
        if (Build.VERSION.SDK_INT >= 31) getSystemService(UiModeManager.class).setApplicationNightMode(MODO[cual]);
        else ponerse();
    }

    private void ponerse() {
        if (Build.VERSION.SDK_INT < 31 && puesto != Almacen.de(this).aspecto()) recreate();
    }
}
