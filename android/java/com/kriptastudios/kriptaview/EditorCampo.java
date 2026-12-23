// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.annotation.SuppressLint;
import android.content.Context;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.KeyEvent;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Barra pegada al teclado para escribir en un campo de texto; lo escrito se va viendo en la página. Escribir encima de
 * la página obligaría a ampliar hasta poder leer: aquí la letra tiene siempre el tamaño del sistema.
 */
@SuppressLint("ViewConstructor")
final class EditorCampo extends LinearLayout {
    interface Oyente {
        void alEscribir(Formulario.Campo c, String s);
        /** -1: el campo anterior; 1: el siguiente; 0: se acabó. */
        void alSeguir(int paso);
    }

    private final Oyente oyente;
    private final TextView rotulo;
    private final EditText texto;
    private Formulario.Campo campo;
    private boolean poniendo;

    EditorCampo(Context c, Oyente o) {
        super(c);
        oyente = o;
        setOrientation(VERTICAL);
        setBackgroundColor(c.getColor(R.color.superficie_alta));
        setElevation(Ui.dp(c, 6));
        setClickable(true);
        rotulo = Ui.unaLinea(Ui.texto(c, 12, R.color.texto_suave, true), TextUtils.TruncateAt.END);
        rotulo.setPadding(Ui.dp(c, 20), Ui.dp(c, 8), Ui.dp(c, 20), 0);
        addView(rotulo);
        LinearLayout f = Ui.caja(c, false);
        texto = new EditText(c);
        texto.setBackground(null);
        texto.setTextSize(17);
        texto.setMinHeight(Ui.dp(c, 48));
        texto.setPaddingRelative(Ui.dp(c, 20), 0, Ui.dp(c, 8), 0);
        texto.setSaveEnabled(false);
        texto.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int n) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int n) {}
            @Override public void afterTextChanged(Editable s) {
                if (!poniendo && campo != null) oyente.alEscribir(campo, s.toString());
            }
        });
        texto.setOnEditorActionListener((v, a, e) -> {
            if (campo == null || campo.variasLineas()) return false;
            if (e == null || e.getAction() == KeyEvent.ACTION_DOWN) oyente.alSeguir(a == EditorInfo.IME_ACTION_DONE ? 0 : 1);
            return true;
        });
        f.addView(texto, Ui.reparte());
        f.addView(Ui.icono(c, R.drawable.ic_subir, R.string.campo_anterior, v -> oyente.alSeguir(-1)));
        f.addView(Ui.icono(c, R.drawable.ic_bajar, R.string.campo_siguiente, v -> oyente.alSeguir(1)));
        f.addView(Ui.icono(c, R.drawable.ic_hecho, R.string.hecho, v -> oyente.alSeguir(0)));
        f.setPaddingRelative(0, 0, Ui.dp(c, 4), 0);
        addView(f, new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
    }

    Formulario.Campo campo() { return campo; }

    void abrir(Formulario.Campo c, String valor, boolean haySiguiente) {
        campo = c;
        poniendo = true;
        String r = c.etiqueta();
        if ((c.marcas & Formulario.OBLIGATORIO) != 0) r = getContext().getString(R.string.obligatorio, r);
        rotulo.setText(r);
        rotulo.setVisibility(r.isEmpty() ? GONE : VISIBLE);
        texto.setHint(r);
        texto.setInputType(InputType.TYPE_CLASS_TEXT | (c.variasLineas() ? InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES : 0));
        texto.setMaxLines(c.variasLineas() ? 4 : 1);
        texto.setImeOptions(EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN
                | (haySiguiente ? EditorInfo.IME_ACTION_NEXT : EditorInfo.IME_ACTION_DONE));
        /* el tope del campo cuenta caracteres; uno de fuera del plano básico son dos de los de aquí */
        texto.setFilters(c.largo <= 0 ? new InputFilter[0] : new InputFilter[] {(s, a, b, d, x, y) -> {
            int sobra = Character.codePointCount(d, 0, x) + Character.codePointCount(d, y, d.length())
                    + Character.codePointCount(s, a, b) - campo.largo, n = Character.codePointCount(s, a, b) - sobra;
            return sobra <= 0 ? null : n <= 0 ? "" : s.subSequence(a, Character.offsetByCodePoints(s, a, n));
        }});
        texto.setText(valor);
        texto.setSelection(texto.length());
        poniendo = false;
        setVisibility(VISIBLE);
        texto.requestFocus();
        texto.post(() -> getContext().getSystemService(InputMethodManager.class).showSoftInput(texto, 0));
    }

    void cerrar() {
        if (campo == null) return;
        campo = null;
        getContext().getSystemService(InputMethodManager.class).hideSoftInputFromWindow(getWindowToken(), 0);
        setVisibility(GONE);
    }
}
