// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.print.PrintManager;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.text.format.DateFormat;
import android.text.format.Formatter;
import android.view.ActionMode;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.KeyboardShortcutGroup;
import android.view.KeyboardShortcutInfo;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;
import android.window.BackEvent;
import android.window.OnBackAnimationCallback;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.CharBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.Calendar;
import java.util.List;

/** El lector: la página a pantalla completa y, al tocarla, dos barras ligeras. */
public final class ActividadLector extends Actividad implements VistaDocumento.Oyente, Documento.Receptor, Guardado.Pantalla,
        EditorCampo.Oyente, Anotador.Sitio {
    private static final int ABRIR = 1, GUARDAR = 2, SACAR = 3;

    /** Lo que pasa de una actividad a la que la sustituye (cambio de tema, de idioma, de tamaño de letra). */
    private static final class Sesion {
        Apertura ap;
        Textos textos;
        final Guardado guardado = new Guardado();
        String[] etiquetas;
        PanelPaginas.Entrada[] indice;
        boolean conCapas;
        Adjunto[] adjuntos = {};
        int saltos;
        boolean conBarras;
        boolean enAjustes;
        boolean cambioDicho;
    }

    private final Handler interfaz = new Handler(Looper.getMainLooper());
    private Almacen almacen;
    private Sesion ses;
    private Uri uri;
    private boolean acabada, abriendo;
    /** Se va a crear otra vez para volver a abrir el fichero: el documento de ahora no se le pasa. */
    private boolean reabriendo;
    /** Lo rellenado y anotado sin guardar, por si el sistema cierra la aplicación en segundo plano: en un fichero, que no cabe en
     * el estado de la actividad. */
    private File cambiosDeAntes;
    private long tamanoDeAntes;
    private Uri destinoPendiente;
    /** El adjunto para el que se está eligiendo sitio, y el sitio si ha llegado antes de tener el documento. */
    private int adjunto;
    private Uri sitioAdjunto;
    /** Lo que se iba a hacer cuando se preguntó por los cambios. */
    private Runnable trasGuardar;

    private FrameLayout raiz;
    private VistaDocumento vista;
    private Tirador tirador;
    private TextView burbuja, pildora, numero, titulo, volverA;
    private LinearLayout barraSup, barraInf, barraBuscar;
    private TextView botonGuardar;
    private ImageButton botonMarca;
    private EditorCampo editor;
    private Anotador anotador;
    private int teclado;
    private View mensaje;
    private static final long DESPIERTA = 10 * 60_000;
    private boolean conBarras = true, reanudada, despierta;
    private int margenSup, margenInf, margenIzq, margenDer;
    private int paginaMostrada = -1;

    private Hoja hoja;
    private boolean enAjustes;
    private PanelPaginas panel;
    private ActionMode menuTexto;

    /* búsqueda */
    private EditText campo;
    private TextView cuenta;
    private final Hallazgos hallazgos = new Hallazgos();
    private Documento docBusqueda;
    private int generacion, opciones;
    private boolean leerPedido, mostrarPendiente;

    /* ==================== Ciclo de vida ==================== */

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        else getWindow().getDecorView().setSystemUiVisibility(BASE_29);
        almacen = Almacen.de(this);
        montar();
        uri = deIntencion(getIntent());
        if (b != null) { /* también si llega el documento abierto: el fichero de los cambios es ya de esta, que lo borra al acabar */
            tamanoDeAntes = b.getLong("tamano");
            adjunto = b.getInt("adjunto");
            String n = b.getString("cambios");
            if (n != null) cambiosDeAntes = new File(getCacheDir(), new File(n).getName());
        }
        Sesion s = (Sesion) getLastNonConfigurationInstance();
        if (s != null) {
            ses = s;
            enlazar(false);
            barras(s.conBarras, false);
            if (s.enAjustes) raiz.post(this::abrirAjustes); /* al elegir el aspecto, el panel sigue ahí */
        } else if (uri == null) {
            finish();
        } else {
            if (b != null) {
                String t = b.getString("temporal");
                if (t != null) Guardado.rescatarApuntado(this, t, uri);
            }
            abrir(new Apertura(uri), null);
        }
    }

    private static Uri deIntencion(Intent i) {
        if (i == null) return null;
        if (!Intent.ACTION_SEND.equals(i.getAction())) return i.getData();
        try {
            return Build.VERSION.SDK_INT >= 33 ? i.getParcelableExtra(Intent.EXTRA_STREAM, Uri.class) : (Uri) i.getParcelableExtra(Intent.EXTRA_STREAM);
        } catch (RuntimeException e) {
            return null; /* lo que manda otra aplicación puede venir mal hecho */
        }
    }

    /** La sustituta recibe el documento abierto: esta ya no lo cierra. */
    @Override public Object onRetainNonConfigurationInstance() {
        if (ses == null || reabriendo) return null;
        anotador.cerrar(true);
        vista.acabarRelevo();
        ses.guardado.pantalla = null;
        guardarPosicion(false);
        cerrarBusqueda();
        Sesion s = ses;
        s.conBarras = conBarras;
        s.enAjustes = hoja != null && enAjustes;
        s.ap.doc.receptor(null);
        s.textos.alLlegar(null);
        ses = null;
        return s;
    }

    @Override protected void onStart() {
        super.onStart();
        if (ses != null) {
            Nucleo.tope(ses.ap.doc.s, Apertura.tope(this));
            vista.invalidate();
            pintarMarca(); /* puede haber cambiado en otra ventana */
        }
    }

    @Override protected void onResume() {
        super.onResume();
        reanudada = true;
        despertar();
    }

    @Override protected void onPause() {
        reanudada = false;
        despertar();
        super.onPause();
    }

    @Override public void onUserInteraction() {
        super.onUserInteraction();
        despertar();
    }

    /** Leyendo a pantalla completa, la pantalla aguanta encendida hasta DESPIERTA ms después del último toque. */
    private void despertar() {
        interfaz.removeCallbacks(dormir);
        if (!reanudada || conBarras || ses == null) {
            dormir.run();
            return;
        }
        interfaz.postDelayed(dormir, DESPIERTA);
        if (despierta) return; /* repetirlo obligaría a recolocar la ventana en cada toque */
        despierta = true;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    private final Runnable dormir = () -> {
        if (despierta) getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        despierta = false;
    };

    @Override protected void onStop() {
        super.onStop();
        guardarPosicion(true);
    }

    @Override protected void onDestroy() {
        acabada = true;
        if (dialogoClave != null) dialogoClave.dismiss();
        anotador.cerrar(false);
        if (isFinishing()) olvidarCambios();
        interfaz.removeCallbacksAndMessages(null);
        if (menuTexto != null) menuTexto.finish();
        cerrarBusqueda();
        soltarDocumento();
        super.onDestroy();
    }

    private void soltarDocumento() {
        if (ses != null) vista.acabarRelevo();
        vista.setDocumento(null, null);
        if (ses == null) return;
        ses.guardado.soltar(!isFinishing() && !reabriendo);
        ses.textos.cerrar();
        ses.ap.doc.cerrar();
        ses = null;
    }

    @Override public void onTrimMemory(int nivel) {
        super.onTrimMemory(nivel);
        if (ses == null || nivel < TRIM_MEMORY_RUNNING_LOW) return;
        Documento d = ses.ap.doc;
        /* con la pantalla oculta basta con lo justo para volver sin parpadeo; en segundo plano y con prisas, nada */
        if (nivel >= TRIM_MEMORY_BACKGROUND) Nucleo.tope(d.s, 0);
        else if (nivel >= TRIM_MEMORY_UI_HIDDEN) Nucleo.tope(d.s, 32L << 20);
        ses.textos.recortar(4);
        if (d.tomar()) {
            Hilos.fondo(() -> {
                Nucleo.soltarMemoria(d.s);
                d.dejar();
            });
        }
    }

    private void guardarPosicion(boolean escribir) {
        if (ses == null || !vista.listo()) return;
        Recientes.Entrada x = ses.ap.entrada;
        int[] p = new int[1];
        x.y = vista.alturaActual(p);
        x.pagina = p[0];
        x.zoom = vista.zoomRelativo();
        x.giro = vista.giro();
        x.fecha = System.currentTimeMillis();
        if (escribir) almacen.apuntar(x);
    }

    /* ==================== Abrir ==================== */

    private void abrir(Apertura ap, byte[] clave) {
        abriendo = true;
        interfaz.postDelayed(() -> {
            if (abriendo) aviso(null);
        }, 250);
        Context app = getApplicationContext();
        Hilos.fondo(() -> {
            int error = 0;
            try {
                ap.abrir(app, clave);
            } catch (Documento.NoSeAbre e) {
                error = e.error;
            } catch (LinkageError e) {
                error = -1;
            }
            int r = error;
            new Handler(Looper.getMainLooper()).post(() -> {
                abriendo = false;
                if (acabada) {
                    ap.abandonar();
                } else if (r == 0) {
                    ses = new Sesion();
                    ses.ap = ap;
                    ses.textos = new Textos(ap.doc);
                    ses.conBarras = true;
                    enlazar(true);
                } else if (r == Nucleo.E_CONTRASENA) {
                    pedirClave(ap, clave != null);
                } else {
                    ap.abandonar();
                    aviso(getString(r == Nucleo.E_FORMATO ? R.string.err_formato : r == Nucleo.E_MEMORIA ? R.string.err_memoria
                            : r == Nucleo.E_PROTECCION ? R.string.err_proteccion : r == -1 ? R.string.err_nativo : R.string.err_fichero));
                }
            });
        });
    }

    /** Conecta el documento a esta actividad; `nuevo`: recién abierto, hay que llevarlo a donde estaba. */
    private void enlazar(boolean nuevo) {
        if (mensaje != null) raiz.removeView(mensaje);
        mensaje = null;
        Documento d = ses.ap.doc;
        titulo.setText(ses.ap.nombre);
        setTitle(ses.ap.nombre);
        vista.setDocumento(d, ses.textos);
        vista.formulario = ses.guardado.formulario;
        vista.notas = ses.guardado.notas;
        ses.guardado.pantalla = this;
        if (nuevo && cambiosDeAntes != null) {
            /* en otro fichero irían a donde no son */
            if (tamanoDeAntes != ses.ap.tamano) Toast.makeText(this, R.string.no_recuperado, Toast.LENGTH_LONG).show();
            else recuperarCambios();
        }
        alCambiarFormulario();
        if (destinoPendiente != null) {
            Uri u = destinoPendiente;
            destinoPendiente = null;
            guardarEn(u, true);
        }
        if (sitioAdjunto != null) sacar(sitioAdjunto);
        vista.setTema(almacen.colorPagina());
        d.receptor(this);
        ses.textos.alLlegar(this::llegaTexto);
        Recientes.Entrada x = ses.ap.entrada;
        /* si aún no tiene tamaño, lo hará al tenerlo */
        alTenerTamano(() -> {
            if (ses == null || ses.ap.doc != d) return;
            if (nuevo) vista.setGiro(x.giro);
            else vista.recordarGiro(x.giro);
            aplicarModo();
            vista.restaurar(x.pagina, x.y, x.zoom);
            paginaMostrada = -1;
            alMover();
        });
        actualizarVolver();
        if (!nuevo) return;
        barras(true, false);
        if (!ses.ap.protegido) interfaz.postDelayed(() -> Hilos.portadas(() -> almacen.hacerMiniatura(d, x, false)), 1200);
        almacen.apuntar(x);
        leerEtiquetas(d);
        leerPiezas(d);
    }

    /** Si tiene capas y adjuntos, para ofrecerlos en el menú. */
    private void leerPiezas(Documento d) {
        if (!d.tomar()) return;
        Hilos.fondo(() -> {
            boolean capas = Capa.leer(d.s).length > 0;
            Adjunto[] v = Adjunto.leer(d.s, -1);
            d.dejar();
            interfaz.post(() -> {
                if (ses == null || ses.ap.doc != d) return;
                ses.conCapas = capas;
                ses.adjuntos = v;
            });
        });
    }

    private void alTenerTamano(Runnable r) {
        if (vista.getWidth() > 0) r.run();
        else vista.post(() -> alTenerTamano(r));
    }

    private void leerEtiquetas(Documento d) {
        if (d.paginas > 5000 || !d.tomar()) return;
        Hilos.fondo(() -> {
            String[] v = new String[d.paginas];
            boolean hay = false;
            for (int i = 0; i < v.length && !d.cerrado(); i++) {
                v[i] = Nucleo.cadena(Nucleo.etiqueta(d.s, i));
                if (v[i] != null && v[i].isEmpty()) v[i] = null;
                hay |= v[i] != null && !v[i].equals(String.valueOf(i + 1));
                if (i == 0 && v[0] == null) break; /* sin etiquetas, no las tiene ninguna */
            }
            d.dejar();
            if (!hay) return;
            interfaz.post(() -> {
                if (ses == null || ses.ap.doc != d) return;
                ses.etiquetas = v;
                paginaMostrada = -1;
                alMover();
            });
        });
    }

    /** Lo que ocupa el sitio del documento: texto de error o, con null, una rueda de espera. */
    private void aviso(String error) {
        if (mensaje != null) raiz.removeView(mensaje);
        LinearLayout l = Ui.caja(this, true);
        l.setGravity(Gravity.CENTER);
        l.setPadding(Ui.dp(this, 32), 0, Ui.dp(this, 32), 0);
        if (error == null) {
            ProgressBar p = new ProgressBar(this);
            p.setContentDescription(getString(R.string.cargando));
            l.addView(p, new LinearLayout.LayoutParams(Ui.dp(this, 48), Ui.dp(this, 48)));
        } else {
            TextView t = Ui.texto(this, 22, R.color.texto, false), s = Ui.texto(this, 15, R.color.texto_suave, false);
            t.setText(R.string.err_titulo);
            t.setGravity(Gravity.CENTER);
            s.setText(error);
            s.setGravity(Gravity.CENTER);
            s.setPadding(0, Ui.dp(this, 12), 0, Ui.dp(this, 24));
            s.setMaxWidth(Ui.dp(this, 360));
            l.addView(t);
            l.addView(s);
            l.addView(Ui.boton(this, R.string.abrir_otro, true, v -> elegir()));
            l.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
            vista.setBackgroundColor(getColor(R.color.superficie));
            barraInf.setVisibility(View.GONE);
        }
        mensaje = l;
        raiz.addView(l, 1, Ui.marco(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.CENTER));
    }

    /** La contraseña solo pasa por el campo y un búfer que se borra: ni se guarda ni entra en el estado de la actividad. */
    private void pedirClave(Apertura ap, boolean mala) {
        EditText e = new EditText(this);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        e.setHint(R.string.contrasena);
        e.setSaveEnabled(false);
        e.setImeOptions(EditorInfo.IME_ACTION_GO | EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        if (mala) e.setError(getString(R.string.contrasena_mal));
        LinearLayout l = Ui.caja(this, true);
        int m = Ui.dp(this, 24);
        l.setPadding(m, Ui.dp(this, 8), m, 0);
        TextView t = Ui.texto(this, 14, R.color.texto_suave, false);
        t.setText(getString(R.string.contrasena_texto, ap.nombre));
        l.addView(t);
        l.addView(e, Ui.ancho(this, 12));
        boolean[] seguir = {false};
        AlertDialog d = new AlertDialog.Builder(this).setTitle(R.string.contrasena_titulo).setView(l)
                .setPositiveButton(R.string.abrir_corto, (x, y) -> seguir[0] = true)
                .setNegativeButton(R.string.cancelar, null).create();
        d.setOnDismissListener(x -> {
            byte[] clave = seguir[0] && !acabada ? utf8(e.getText()) : null;
            e.getText().clear();
            if (clave != null) {
                abrir(ap, clave);
            } else {
                ap.abandonar();
                if (!acabada && !isChangingConfigurations()) finish();
            }
        });
        e.setOnEditorActionListener((v, a, k) -> {
            seguir[0] = true;
            d.dismiss();
            return true;
        });
        d.getWindow().setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
        d.show();
        e.requestFocus();
        dialogoClave = d;
    }

    private AlertDialog dialogoClave;

    @Override protected void onSaveInstanceState(Bundle b) {
        super.onSaveInstanceState(b);
        if (isChangingConfigurations() && dialogoClave != null) dialogoClave.dismiss();
        b.putInt("adjunto", adjunto);
        if (ses != null) apuntarCambios();
        if (ses != null) b.putString("temporal", ses.guardado.apuntado());
        if (cambiosDeAntes == null) return;
        b.putString("cambios", cambiosDeAntes.getName());
        b.putLong("tamano", ses != null ? ses.ap.tamano : tamanoDeAntes);
    }

    private void apuntarCambios() {
        if (!ses.guardado.notas.hay() && !ses.guardado.formulario.hay()) {
            olvidarCambios();
            return;
        }
        try {
            if (cambiosDeAntes == null) cambiosDeAntes = File.createTempFile("cambios", null, getCacheDir());
            try (DataOutputStream s = new DataOutputStream(new java.io.BufferedOutputStream(Files.newOutputStream(cambiosDeAntes.toPath())))) {
                ses.guardado.formulario.escribir(s);
                ses.guardado.notas.escribir(s);
            }
        } catch (IOException e) {
            olvidarCambios(); /* sin sitio no hay copia, pero lo que se ve sigue aquí */
        }
    }

    private void recuperarCambios() {
        try (DataInputStream e = new DataInputStream(new java.io.BufferedInputStream(Files.newInputStream(cambiosDeAntes.toPath())))) {
            ses.guardado.formulario.leer(e);
            ses.guardado.notas.leer(e);
        } catch (IOException e) {
            /* el sistema puede haber vaciado la caché */
        }
    }

    private void olvidarCambios() {
        //noinspection ResultOfMethodCallIgnored
        if (cambiosDeAntes != null) cambiosDeAntes.delete();
        cambiosDeAntes = null;
    }

    private static byte[] utf8(Editable e) {
        char[] c = new char[e.length()];
        e.getChars(0, c.length, c, 0);
        ByteBuffer b = StandardCharsets.UTF_8.encode(CharBuffer.wrap(c));
        byte[] r = new byte[b.remaining()];
        b.get(r);
        Arrays.fill(b.array(), (byte) 0);
        Arrays.fill(c, '\0');
        return r;
    }

    private void elegir() {
        conCambios(R.string.descartar, () -> ActividadInicio.elegir(this, ABRIR));
    }

    @Override protected void onActivityResult(int que, int r, Intent i) {
        if (que == GUARDAR) {
            if (r != RESULT_OK || i == null || i.getData() == null) trasGuardar = null;
            else if (ses == null) destinoPendiente = i.getData(); /* aún se está abriendo */
            else guardarEn(i.getData(), true);
            return;
        }
        if (que == SACAR) {
            if (r != RESULT_OK || i == null || i.getData() == null) return;
            if (ses == null) sitioAdjunto = i.getData();
            else sacar(i.getData());
            return;
        }
        if (que != ABRIR || r != RESULT_OK || i == null || i.getData() == null) return;
        startActivity(new Intent(this, ActividadLector.class).setAction(Intent.ACTION_VIEW).setDataAndType(i.getData(), "application/pdf")
                .addFlags(i.getFlags() & ActividadInicio.PERMISOS));
        finish();
    }

    /* ==================== Montaje ==================== */

    @SuppressWarnings("deprecation")
    private static final int BASE_29 = View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION;

    @SuppressLint("ClickableViewAccessibility")
    private void montar() {
        raiz = new FrameLayout(this);
        vista = new VistaDocumento(this);
        vista.setOyente(this);
        raiz.addView(vista, Ui.marco(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.NO_GRAVITY));

        tirador = new Tirador(this, this::alArrastrarTirador);
        raiz.addView(tirador, Ui.marco(Ui.dp(this, Tirador.ANCHO), Ui.dp(this, Tirador.ALTO), Gravity.TOP | Gravity.RIGHT));

        burbuja = etiqueta(18, R.color.acento, R.color.sobre_acento, 24);
        burbuja.setPadding(Ui.dp(this, 20), Ui.dp(this, 10), Ui.dp(this, 20), Ui.dp(this, 10));
        raiz.addView(burbuja, Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.RIGHT));

        pildora = etiqueta(13, R.color.superficie_alta, R.color.texto, 16);
        pildora.setPadding(Ui.dp(this, 14), Ui.dp(this, 6), Ui.dp(this, 14), Ui.dp(this, 6));
        raiz.addView(pildora, Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));

        volverA = etiqueta(14, R.color.acento_suave, R.color.sobre_acento_suave, 24);
        volverA.setBackground(Ui.pulsable(this, R.color.acento_suave, 24));
        volverA.setMinHeight(Ui.dp(this, 48));
        volverA.setPaddingRelative(Ui.dp(this, 16), 0, Ui.dp(this, 20), 0);
        volverA.setCompoundDrawablesRelativeWithIntrinsicBounds(R.drawable.ic_volver, 0, 0, 0);
        volverA.setCompoundDrawableTintList(android.content.res.ColorStateList.valueOf(getColor(R.color.sobre_acento_suave)));
        volverA.setCompoundDrawablePadding(Ui.dp(this, 8));
        volverA.setOnClickListener(v -> volverSalto());
        Ui.comoBoton(volverA);
        raiz.addView(volverA, Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));

        barraSup = Ui.caja(this, false);
        barraSup.setBackgroundColor(getColor(R.color.superficie_alta));
        barraSup.setClickable(true);
        barraSup.addView(Ui.icono(this, R.drawable.ic_atras, R.string.atras, v -> salir()));
        titulo = Ui.unaLinea(Ui.texto(this, 17, R.color.texto, true), TextUtils.TruncateAt.MIDDLE);
        titulo.setPaddingRelative(Ui.dp(this, 8), 0, Ui.dp(this, 8), 0);
        barraSup.addView(titulo, Ui.reparte());
        botonGuardar = Ui.boton(this, R.string.guardar, false, v -> pedirGuardar());
        botonGuardar.setPadding(Ui.dp(this, 12), 0, Ui.dp(this, 12), 0);
        botonGuardar.setVisibility(View.GONE);
        barraSup.addView(botonGuardar);
        botonMarca = Ui.icono(this, R.drawable.ic_marcador, R.string.marcar, v -> alternarMarca());
        barraSup.addView(botonMarca);
        barraSup.addView(Ui.icono(this, R.drawable.ic_buscar, R.string.buscar, v -> abrirBusqueda(null)));
        barraSup.addView(Ui.icono(this, R.drawable.ic_mas, R.string.mas, this::menu));
        raiz.addView(barraSup, Ui.marco(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP));

        montarBusqueda();

        barraInf = Ui.caja(this, false);
        barraInf.setBackground(Ui.fondo(this, R.color.superficie_alta, 28));
        barraInf.setElevation(Ui.dp(this, 3));
        barraInf.setClickable(true);
        barraInf.setPadding(Ui.dp(this, 4), Ui.dp(this, 4), Ui.dp(this, 4), Ui.dp(this, 4));
        barraInf.addView(Ui.icono(this, R.drawable.ic_paginas, R.string.paginas_indice, v -> abrirPanel()));
        numero = Ui.unaLinea(Ui.texto(this, 15, R.color.texto, true), TextUtils.TruncateAt.END);
        numero.setGravity(Gravity.CENTER);
        numero.setMinHeight(Ui.dp(this, 48));
        numero.setMinWidth(Ui.dp(this, 112));
        numero.setPadding(Ui.dp(this, 12), 0, Ui.dp(this, 12), 0);
        numero.setFontFeatureSettings("tnum");
        numero.setBackground(Ui.pulsable(this, 0, 24));
        numero.setOnClickListener(v -> pedirPagina());
        Ui.comoBoton(numero);
        barraInf.addView(numero);
        barraInf.addView(Ui.icono(this, R.drawable.ic_ajustes, R.string.vista, v -> abrirAjustes()));
        raiz.addView(barraInf, Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));

        editor = new EditorCampo(this, this);
        editor.setVisibility(View.GONE);
        editor.addOnLayoutChangeListener((v, a, b, c, d, e, f, g, h) -> {
            if (d - b != h - f || b != f) v.post(this::asomarCampo);
        });
        raiz.addView(editor, Ui.marco(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM));

        anotador = new Anotador(this, vista, this);
        raiz.addView(anotador.barra, Ui.marco(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));

        burbuja.setVisibility(View.GONE);
        pildora.setVisibility(View.GONE);
        volverA.setVisibility(View.GONE);
        raiz.setOnApplyWindowInsetsListener((v, w) -> {
            margenes(w);
            return w;
        });
        setContentView(raiz);
        vista.requestFocus();
    }

    private TextView etiqueta(float sp, int fondo, int color, float radio) {
        TextView t = Ui.texto(this, sp, color, true);
        t.setGravity(Gravity.CENTER);
        t.setBackground(Ui.fondo(this, fondo, radio));
        t.setElevation(Ui.dp(this, 2));
        t.setFontFeatureSettings("tnum");
        return t;
    }

    /** El documento va de borde a borde; las barras, por dentro de los márgenes del sistema. Se usan los que habría con
     *  las barras del sistema puestas, para que nada se mueva al esconderlas. */
    @SuppressWarnings("deprecation")
    private void margenes(WindowInsets w) {
        teclado = 0;
        if (Build.VERSION.SDK_INT >= 30) {
            Insets b = w.getInsetsIgnoringVisibility(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            margenSup = b.top;
            margenInf = b.bottom;
            margenIzq = b.left;
            margenDer = b.right;
            teclado = w.getInsets(WindowInsets.Type.ime()).bottom;
        } else {
            margenSup = w.getStableInsetTop();
            margenInf = w.getStableInsetBottom();
            margenIzq = w.getStableInsetLeft();
            margenDer = w.getStableInsetRight();
            teclado = w.getSystemWindowInsetBottom(); /* lo incluye */
        }
        FrameLayout.LayoutParams p = (FrameLayout.LayoutParams) vista.getLayoutParams();
        if (p.leftMargin != margenIzq || p.rightMargin != margenDer) {
            p.setMargins(margenIzq, 0, margenDer, 0);
            vista.setLayoutParams(p);
        }
        rellenos();
        int d4 = Ui.dp(this, 4), d8 = Ui.dp(this, 8);
        barraSup.setPadding(margenIzq + d4, margenSup + d4, margenDer + d4, d4);
        barraBuscar.setPadding(margenIzq + d4, margenSup + d4, margenDer + d4, d4);
        int abajo = Math.max(margenInf, teclado) + Ui.dp(this, 12);
        poner(barraInf, 0, 0, 0, abajo);
        poner(anotador.barra, 0, 0, 0, abajo);
        poner(pildora, 0, 0, 0, abajo + d8);
        poner(volverA, 0, 0, 0, abajo + Ui.dp(this, 68));
        poner(editor, 0, 0, 0, teclado > margenInf ? teclado : 0);
        editor.setPadding(margenIzq, 0, margenDer, teclado > margenInf ? 0 : margenInf);
        poner(burbuja, 0, 0, margenDer + Ui.dp(this, 72), 0);
        poner(tirador, 0, 0, margenDer, 0);
        if (hoja != null) hoja.margenes(margenSup, margenInf);
        raiz.post(this::pista);
    }

    /** Al principio y al final, el documento puede apartarse también de las barras de la aplicación y del teclado. */
    private void rellenos() {
        int abajo = editor.campo() == null ? margenInf + Ui.dp(this, 68) : Math.max(margenInf, teclado) + editor.getHeight() + Ui.dp(this, 16);
        vista.setRellenos(margenSup + Ui.dp(this, 56), abajo, margenSup);
    }

    private static void poner(View v, int l, int t, int r, int b) {
        FrameLayout.LayoutParams p = (FrameLayout.LayoutParams) v.getLayoutParams();
        if (p.leftMargin == l && p.topMargin == t && p.rightMargin == r && p.bottomMargin == b) return;
        p.setMargins(l, t, r, b);
        v.setLayoutParams(p);
    }

    private void pista() {
        tirador.pista(margenSup + Ui.dp(this, 64), raiz.getHeight() - margenInf - Ui.dp(this, 80));
        if (vista.listo()) colocarTirador();
    }

    /* ==================== Barras ==================== */

    private void barras(boolean si, boolean animar) {
        conBarras = si;
        boolean busca = barraBuscar.getVisibility() == View.VISIBLE;
        long t = animar ? 160 : 0;
        Ui.aparecer(barraSup, si && !busca, t);
        if (!si && busca) cerrarBarraBusqueda();
        Ui.aparecer(barraInf, si && ses != null && editor.campo() == null && !anotador.activo(), t);
        Ui.aparecer(anotador.barra, anotador.activo(), t);
        if (si) Ui.aparecer(pildora, false, t);
        sistema(si);
        despertar();
    }

    @SuppressWarnings("deprecation")
    private void sistema(boolean si) {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = raiz.getWindowInsetsController();
            if (c == null) { /* aún sin ventana */
                raiz.post(() -> { if (raiz.getWindowInsetsController() != null && !acabada) sistema(conBarras); });
                return;
            }
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            if (si) c.show(WindowInsets.Type.systemBars());
            else c.hide(WindowInsets.Type.systemBars());
        } else {
            getWindow().getDecorView().setSystemUiVisibility(si ? BASE_29 : BASE_29 | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    private String nombrePagina(int p) {
        String[] e = ses == null ? null : ses.etiquetas;
        return e != null && e[p] != null ? e[p] : String.valueOf(p + 1);
    }

    private final Runnable esconder = () -> {
        if (tirador.arrastrando) return;
        Ui.aparecer(tirador, false, 200);
        Ui.aparecer(pildora, false, 200);
    };

    private void colocarTirador() {
        double[] r = vista.recorrido();
        tirador.poner(r[1] > 0 ? r[0] / r[1] : 0);
    }

    private void alArrastrarTirador(float f, boolean fin) {
        if (!vista.listo()) return;
        if (fin) {
            Ui.aparecer(burbuja, false, 150);
            interfaz.postDelayed(esconder, 1500);
            return;
        }
        double[] r = vista.recorrido();
        vista.ponerRecorrido(f * r[1]);
        burbuja.setText(getString(R.string.pagina_n, nombrePagina(vista.pagina())));
        Ui.aparecer(burbuja, true, 100);
        burbuja.setTranslationY(tirador.getTranslationY() + (tirador.getHeight() - burbuja.getHeight()) / 2f);
    }

    /* ==================== Avisos de la vista ==================== */

    /** Los giros y la pantalla partida llegan por aquí: con el aviso de configuración, la vista aún mediría lo de antes. */
    @Override public void alCambiarTamano() {
        interfaz.post(this::aplicarModo);
    }

    @Override public void alTocar() {
        if (editor.campo() != null) acabarCampo();
        else if (hoja == null) barras(!conBarras, true);
    }

    @Override public void alMover() {
        if (ses == null || !vista.listo()) return;
        colocarTirador();
        int p = vista.pagina();
        if (p == paginaMostrada) return;
        if (tirador.arrastrando) tirador.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
        paginaMostrada = p;
        pintarMarca();
        String n = nombrePagina(p), t = getString(R.string.pagina_corta, n, ses.ap.doc.paginas);
        if (ses.etiquetas != null && !n.equals(String.valueOf(p + 1))) t = n + " · " + getString(R.string.pagina_corta, String.valueOf(p + 1), ses.ap.doc.paginas);
        numero.setText(t);
        numero.setContentDescription(getString(R.string.pagina_de, p + 1, ses.ap.doc.paginas) + ". " + getString(R.string.ir_a_pagina));
        pildora.setText(t);
    }

    @Override public void alEmpezarArrastre() {
        if (ses == null) return;
        if (ses.ap.doc.paginas > 1) {
            if (vista.recorrido()[1] > 3.0 * (vista.modo() == Nucleo.PAGINA ? 1 : raiz.getHeight())) Ui.aparecer(tirador, true, 120);
            if (!conBarras && !anotador.activo()) Ui.aparecer(pildora, true, 120);
        }
        interfaz.removeCallbacks(esconder);
        interfaz.postDelayed(esconder, 1800);
        if (conBarras && barraBuscar.getVisibility() != View.VISIBLE && editor.campo() == null) barras(false, true);
    }

    @Override public void alPulsarEnlace(Textos.Enlace e) {
        if (e.adjunto != null) pedirSitio(e.adjunto);
        else if (e.uri == null || e.uri.isEmpty()) vista.ir(e.pagina, e.x, e.y, e.zoom);
        else enlaceFuera(e.uri);
    }

    private void enlaceFuera(String u) {
        AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle(R.string.abrir_enlace).setMessage(u)
                .setNegativeButton(R.string.cancelar, null).setNeutralButton(R.string.copiar_enlace, (d, k) -> copiar(u));
        if (Formato.enlaceSeguro(u)) {
            b.setPositiveButton(R.string.abrir_corto, (d, k) -> {
                try {
                    startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(u.trim())).addCategory(Intent.CATEGORY_BROWSABLE));
                } catch (ActivityNotFoundException | SecurityException e) {
                    Toast.makeText(this, R.string.sin_aplicacion, Toast.LENGTH_LONG).show();
                }
            });
        }
        b.show();
    }

    @Override public void alSaltar(int desde) {
        ses.saltos++;
        volverA.setText(getString(R.string.volver_a, nombrePagina(desde)));
        Ui.aparecer(volverA, true, 160);
        interfaz.removeCallbacks(quitarVolverA);
        interfaz.postDelayed(quitarVolverA, 6000);
        actualizarVolver();
    }

    private final Runnable quitarVolverA = () -> Ui.aparecer(volverA, false, 200);

    private void volverSalto() {
        if (ses == null) return;
        if (!vista.volver()) ses.saltos = 0;
        else ses.saltos = Math.max(0, ses.saltos - 1);
        interfaz.removeCallbacks(quitarVolverA);
        quitarVolverA.run();
        actualizarVolver();
    }

    /* Avisos del núcleo, desde sus hilos. */

    private final Runnable repinta = () -> {
        vista.invalidate();
        if (panel != null) panel.repintar();
        if (ses != null && !ses.cambioDicho && Nucleo.cambiado(ses.ap.doc.s)) avisarCambio();
    };

    @Override public void alFaltar() {
        Toast.makeText(this, R.string.falta_contenido, Toast.LENGTH_LONG).show();
    }

    /** Otra aplicación ha cambiado el fichero: lo que falte sale en blanco hasta volver a abrirlo. */
    private void avisarCambio() {
        ses.cambioDicho = true;
        AlertDialog.Builder b = new AlertDialog.Builder(this).setTitle(R.string.cambiado_titulo);
        if (ses.guardado.hay() || ses.guardado.enMarcha) { /* al volver a abrirlo se perderían */
            b.setMessage(R.string.cambiado_con_cambios).setPositiveButton(R.string.cerrar, null).show();
            return;
        }
        b.setMessage(R.string.cambiado_texto).setNegativeButton(R.string.cancelar, null).setPositiveButton(R.string.reabrir, (d, k) -> {
            if (ses == null) return;
            guardarPosicion(true);
            reabriendo = true;
            recreate();
        }).show();
    }

    @Override public void repintar() {
        interfaz.post(repinta);
    }

    @Override public void busqueda(int g) {
        interfaz.post(() -> {
            if (g != generacion || leerPedido) return;
            leerPedido = true;
            interfaz.postDelayed(leer, hallazgos.total == 0 ? 0 : 80);
        });
    }

    private void llegaTexto(int p) {
        vista.hayTexto(p);
        if (mostrarPendiente && hallazgos.pagina == p) mostrarActual();
    }

    /* ==================== Volver ==================== */

    private Object alVolver;

    private boolean hayQueVolver() {
        return hoja != null || editor.campo() != null || anotador.activo() || (ses != null && (ses.guardado.hay() || ses.guardado.enMarcha)) || barraBuscar.getVisibility() == View.VISIBLE || vista.seleccion.hay() || (ses != null && ses.saltos > 0);
    }

    /** Solo se intercepta el gesto cuando hay algo que cerrar: si no, el sistema enseña lo que hay detrás. */
    private void actualizarVolver() {
        if (Build.VERSION.SDK_INT < 33) return;
        OnBackInvokedDispatcher d = getOnBackInvokedDispatcher();
        boolean hace = hayQueVolver();
        if (hace && alVolver == null) {
            OnBackInvokedCallback c = Build.VERSION.SDK_INT >= 34 ? new OnBackAnimationCallback() {
                @Override public void onBackProgressed(BackEvent e) { if (hoja != null) hoja.anunciarCierre(e.getProgress()); }
                @Override public void onBackCancelled() { if (hoja != null) hoja.anunciarCierre(0); }
                @Override public void onBackInvoked() { volver(); }
            } : this::volver;
            d.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, c);
            alVolver = c;
        } else if (!hace && alVolver != null) {
            d.unregisterOnBackInvokedCallback((OnBackInvokedCallback) alVolver);
            alVolver = null;
        }
    }

    private void volver() {
        if (hoja != null) hoja.cerrar();
        else if (editor.campo() != null) acabarCampo();
        else if (anotador.activo()) anotador.acabar();
        else if (vista.seleccion.hay()) vista.quitarSeleccion();
        else if (barraBuscar.getVisibility() == View.VISIBLE) cerrarBarraBusqueda();
        else if (ses != null && ses.saltos > 0) volverSalto();
        else salir();
    }

    @SuppressWarnings("deprecation")
    @SuppressLint("GestureBackNavigation")
    @Override public void onBackPressed() {
        volver();
    }

    /* ==================== Selección ==================== */

    @Override public void alSeleccionar(boolean hay) {
        actualizarVolver();
        if (!hay) {
            if (menuTexto != null) menuTexto.finish();
            return;
        }
        if (vista.manejando()) {
            if (menuTexto != null) menuTexto.hide(3000);
        } else if (menuTexto == null) {
            menuTexto = vista.startActionMode(new MenuTexto(), ActionMode.TYPE_FLOATING);
        } else {
            menuTexto.hide(0);
            menuTexto.invalidateContentRect();
        }
    }

    @Override public void alCambiarCajaSeleccion() {
        if (menuTexto == null) return;
        if (vista.manejando()) menuTexto.hide(3000);
        else menuTexto.invalidateContentRect();
    }

    private final class MenuTexto extends ActionMode.Callback2 {
        @Override public boolean onCreateActionMode(ActionMode m, Menu n) {
            n.add(0, 1, 0, R.string.copiar).setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
            if (ses != null && ses.ap.doc.guardable) {
                for (int k = 0; k < Nota.CLAROS.length; k++) {
                    String que = getString(R.string.resaltar_en, getString(Anotador.nombreColor(Nota.CLAROS[k])));
                    n.add(0, COLOR + k, 0, punto(Nota.CLAROS[k])).setContentDescription(que).setTooltipText(que).setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS);
                }
                n.add(0, 5, 1, R.string.subrayar).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
                n.add(0, 6, 1, R.string.tachar).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
                n.add(0, 7, 1, R.string.comentar).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
            }
            n.add(0, 2, 2, R.string.buscar_seleccion).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
            n.add(0, 3, 2, R.string.compartir).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
            n.add(0, 4, 3, R.string.seleccionar_todo).setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
            /* traducir, definir y lo que ofrezcan las demás aplicaciones */
            int i = COLOR + 10;
            PackageManager pm = getPackageManager();
            for (ResolveInfo r : pm.queryIntentActivities(procesar(), 0)) {
                if (!r.activityInfo.exported || (r.activityInfo.permission != null
                        && checkSelfPermission(r.activityInfo.permission) != PackageManager.PERMISSION_GRANTED)) continue;
                n.add(0, i, i, r.loadLabel(pm)).setIntent(procesar().setClassName(r.activityInfo.packageName, r.activityInfo.name))
                        .setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM);
                i++;
            }
            return true;
        }

        private static final int COLOR = 10;

        /** La barra flotante solo enseña texto: el color va dentro de él. */
        private CharSequence punto(int color) {
            android.graphics.drawable.Drawable d = Anotador.circulo(ActividadLector.this, color, 22, false);
            d.setBounds(0, 0, d.getIntrinsicWidth(), d.getIntrinsicHeight());
            android.text.SpannableString s = new android.text.SpannableString("●");
            s.setSpan(new android.text.style.ImageSpan(d, android.text.style.DynamicDrawableSpan.ALIGN_CENTER), 0, 1, 0);
            return s;
        }

        private Intent procesar() {
            return new Intent(Intent.ACTION_PROCESS_TEXT).setType("text/plain").putExtra(Intent.EXTRA_PROCESS_TEXT_READONLY, true);
        }

        @Override public boolean onPrepareActionMode(ActionMode m, Menu n) { return false; }

        @Override public boolean onActionItemClicked(ActionMode m, MenuItem i) {
            int k = i.getItemId();
            if (k >= COLOR && k < COLOR + Nota.CLAROS.length) anotador.marcar(Nota.RESALTADO, Nota.CLAROS[k - COLOR]);
            else if (k == 5) anotador.marcar(Nota.SUBRAYADO, Nota.SUBRAYAR);
            else if (k == 6) anotador.marcar(Nota.TACHADO, Nota.TACHAR);
            else if (k == 7) anotador.comentar();
            if (k >= 5 && k < COLOR + 10) return true;
            String s = vista.textoSeleccionado();
            if (i.getItemId() == 4) {
                vista.seleccionarPagina();
                m.invalidateContentRect();
                return true;
            }
            /* más texto del que cabe en un aviso entre procesos haría caer la aplicación */
            String corto = s.length() > 100000 ? s.substring(0, 100000) : s;
            if (i.getItemId() == 1) copiar(s);
            else if (i.getItemId() == 2) abrirBusqueda(s.replace('\n', ' '));
            else if (i.getItemId() == 3) startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, corto), null));
            else if (i.getIntent() != null) {
                try {
                    startActivity(i.getIntent().putExtra(Intent.EXTRA_PROCESS_TEXT, corto));
                } catch (ActivityNotFoundException | SecurityException e) {
                    Toast.makeText(ActividadLector.this, R.string.sin_aplicacion, Toast.LENGTH_LONG).show();
                }
            }
            vista.quitarSeleccion();
            return true;
        }

        @Override public void onDestroyActionMode(ActionMode m) {
            menuTexto = null;
            vista.quitarSeleccion();
        }

        @Override public void onGetContentRect(ActionMode m, View v, Rect r) {
            if (!vista.cajaSeleccion(r)) r.set(0, v.getHeight() / 2, v.getWidth(), v.getHeight() / 2 + 1);
        }
    }

    private void copiar(String s) {
        if (s.isEmpty()) return;
        /* el portapapeles también tiene el límite de un aviso entre procesos */
        getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText(getString(R.string.nombre), s.length() > 250000 ? s.substring(0, 250000) : s));
        if (Build.VERSION.SDK_INT < 33) Toast.makeText(this, R.string.copiado, Toast.LENGTH_SHORT).show(); /* después lo enseña el sistema */
    }

    /* ==================== Búsqueda ==================== */

    private void montarBusqueda() {
        barraBuscar = Ui.caja(this, false);
        barraBuscar.setBackgroundColor(getColor(R.color.superficie_alta));
        barraBuscar.setClickable(true);
        barraBuscar.setVisibility(View.GONE);
        barraBuscar.addView(Ui.icono(this, R.drawable.ic_atras, R.string.cerrar, v -> cerrarBarraBusqueda()));
        campo = new EditText(this);
        campo.setHint(R.string.buscar_en);
        campo.setBackground(null);
        campo.setSingleLine(true);
        campo.setTextSize(17);
        campo.setMinHeight(Ui.dp(this, 48));
        campo.setImeOptions(EditorInfo.IME_ACTION_SEARCH | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN);
        campo.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) {
                interfaz.removeCallbacks(buscar);
                if (barraBuscar.getVisibility() == View.VISIBLE) interfaz.postDelayed(buscar, 200);
            }
        });
        campo.setOnEditorActionListener((v, a, e) -> {
            if (e != null && e.getAction() != KeyEvent.ACTION_DOWN) return true;
            irHallazgo(e != null && e.isShiftPressed() ? -1 : 1);
            getSystemService(InputMethodManager.class).hideSoftInputFromWindow(campo.getWindowToken(), 0);
            return true;
        });
        barraBuscar.addView(campo, Ui.reparte());
        cuenta = Ui.texto(this, 13, R.color.texto_suave, false);
        cuenta.setPadding(Ui.dp(this, 4), 0, Ui.dp(this, 4), 0);
        cuenta.setFontFeatureSettings("tnum");
        cuenta.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        barraBuscar.addView(cuenta);
        barraBuscar.addView(Ui.icono(this, R.drawable.ic_subir, R.string.anterior, v -> irHallazgo(-1)));
        barraBuscar.addView(Ui.icono(this, R.drawable.ic_bajar, R.string.siguiente, v -> irHallazgo(1)));
        barraBuscar.addView(Ui.icono(this, R.drawable.ic_mas, R.string.mas, this::menuBusqueda));
        raiz.addView(barraBuscar, Ui.marco(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP));
    }

    private void menuBusqueda(View v) {
        PopupMenu m = new PopupMenu(this, v, Gravity.END);
        int[] t = {R.string.mayusculas, R.string.acentos, R.string.palabra}, o = {Nucleo.BUSCAR_MAYUSCULAS, Nucleo.BUSCAR_ACENTOS, Nucleo.BUSCAR_PALABRA};
        for (int i = 0; i < 3; i++) m.getMenu().add(0, o[i], i, t[i]).setCheckable(true).setChecked((opciones & o[i]) != 0);
        m.setOnMenuItemClickListener(i -> {
            opciones ^= i.getItemId();
            buscar.run();
            return true;
        });
        m.show();
    }

    private void abrirBusqueda(String s) {
        if (ses == null) return;
        barraBuscar.animate().cancel();
        barraBuscar.setAlpha(1);
        barraBuscar.setVisibility(View.VISIBLE);
        barras(true, true);
        if (s != null) {
            campo.setText(s);
            buscar.run();
        } else {
            campo.selectAll();
            if (campo.length() > 0) buscar.run();
        }
        campo.requestFocus();
        if (s == null) campo.post(() -> getSystemService(InputMethodManager.class).showSoftInput(campo, 0));
        actualizarVolver();
    }

    private void cerrarBarraBusqueda() {
        getSystemService(InputMethodManager.class).hideSoftInputFromWindow(campo.getWindowToken(), 0);
        interfaz.removeCallbacks(buscar);
        cerrarBusqueda();
        barraBuscar.setVisibility(View.GONE);
        if (conBarras) Ui.aparecer(barraSup, true, 120);
        vista.requestFocus();
        actualizarVolver();
    }

    private final Runnable buscar = this::empezarBusqueda;
    private final Runnable leer = this::leerHallazgos;

    private void empezarBusqueda() {
        interfaz.removeCallbacks(buscar);
        cerrarBusqueda();
        String q = campo.getText().toString();
        if (ses == null || q.trim().isEmpty()) return;
        Documento d = ses.ap.doc;
        if (!d.tomar()) return;
        int desde = vista.pagina();
        long b = Nucleo.buscar(d.s, d.escucha(), Nucleo.utf8(q), opciones, desde, ++generacion);
        if (b == 0) {
            d.dejar();
            return;
        }
        docBusqueda = d;
        hallazgos.empezar(b, desde);
        vista.hallazgos = hallazgos;
        leerHallazgos(); /* si no ha podido empezar, ya ha acabado y no avisa */
    }

    /** Cerrarla espera a su hilo, así que se hace fuera; mientras tanto el documento sigue tomado. */
    private void cerrarBusqueda() {
        generacion++;
        interfaz.removeCallbacks(leer);
        leerPedido = mostrarPendiente = false;
        long b = hallazgos.acabar();
        if (vista != null) {
            vista.hallazgos = null;
            vista.invalidate();
        }
        if (cuenta != null) cuenta.setText("");
        if (b == 0) return;
        Documento d = docBusqueda;
        docBusqueda = null;
        Hilos.cierre(() -> {
            Nucleo.buscarCerrar(b);
            d.dejar();
        });
    }

    private void leerHallazgos() {
        leerPedido = false;
        if (!hallazgos.buscando()) return;
        if (hallazgos.leer()) mostrarActual();
        escribirCuenta();
        vista.invalidate();
    }

    private void escribirCuenta() {
        Hallazgos h = hallazgos;
        if (h.total == 0) cuenta.setText(h.fin ? getString(h.incompleta ? R.string.busqueda_incompleta : R.string.sin_resultados) : getString(R.string.cuenta_buscando, 0));
        else if (h.numero >= 0) cuenta.setText(getString(R.string.cuenta, h.numero + 1, h.total) + (!h.fin ? "…" : h.incompleta ? "+" : ""));
        else cuenta.setText(getResources().getQuantityString(R.plurals.n_resultados, h.total, h.total));
        cuenta.setContentDescription(h.fin && h.incompleta ? cuenta.getText() + ". " + getString(R.string.busqueda_incompleta) : null);
    }

    private void irHallazgo(int paso) {
        if (ses == null) return;
        if (!hallazgos.buscando()) {
            empezarBusqueda();
            return;
        }
        if (hallazgos.fin && hallazgos.total == 0 && hallazgos.incompleta) { /* puede que ahora sí haya memoria */
            empezarBusqueda();
            return;
        }
        /* si aún falta por mirar alguna página de en medio, se irá al saberlo (leerHallazgos) */
        if (hallazgos.mover(paso, vista.pagina())) mostrarActual();
        escribirCuenta();
        vista.invalidate();
    }

    /** Lleva a la vista el resultado actual; si su página aún no tiene el texto, va a ella y acaba al llegar. */
    private void mostrarActual() {
        int p = hallazgos.pagina;
        long t = ses.textos.texto(p);
        float[] c = new float[4];
        if (t == 0) {
            mostrarPendiente = true;
            ses.textos.pedir(p);
            if (vista.pagina() != p) vista.irPagina(p);
        } else {
            mostrarPendiente = false;
            if (Nucleo.textoCaja(t, hallazgos.desde, hallazgos.hasta, c)) vista.mostrar(p, c);
        }
    }

    /* ==================== Paneles y diálogos ==================== */

    private Hoja abrirHoja(int nombre, View contenido, float alto) {
        if (hoja != null) hoja.cerrar();
        vista.quitarSeleccion();
        Hoja[] h = new Hoja[1];
        h[0] = new Hoja(this, getString(nombre), contenido, alto, () -> {
            if (hoja != h[0]) return;
            hoja = null;
            enAjustes = false;
            if (panel != null) almacen.ajustes.edit().putInt("panel", panel.pestana()).apply();
            panel = null;
            tapado(false);
            vista.requestFocus();
            actualizarVolver();
        });
        hoja = h[0];
        hoja.margenes(margenSup, margenInf);
        raiz.addView(hoja, Ui.marco(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.NO_GRAVITY));
        hoja.setElevation(Ui.dp(this, 8));
        hoja.entrar();
        tapado(true);
        actualizarVolver();
        return hoja;
    }

    /** Con un panel abierto, TalkBack no debe leer lo que queda detrás. */
    private void tapado(boolean si) {
        for (View v : new View[] {vista, barraSup, barraInf, barraBuscar, volverA}) {
            v.setImportantForAccessibility(si ? View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
                    : v == vista ? View.IMPORTANT_FOR_ACCESSIBILITY_YES : View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
        }
    }

    private void abrirPanel() {
        if (ses == null || ses.guardado.enMarcha) return;
        Sesion s = ses;
        panel = null;
        PanelPaginas p = new PanelPaginas(this, s.ap.doc, vista.pagina(), s.etiquetas, s.indice, almacen.ajustes.getInt("panel", 0), new PanelPaginas.AlIr() {
            @Override public void pagina(int p) { saltarA(p); }
            @Override public void entrada(PanelPaginas.Entrada e) {
                if (hoja != null) hoja.cerrar();
                if (e.uri != null && !e.uri.isEmpty()) enlaceFuera(e.uri);
                else if (e.pagina >= 0) vista.ir(e.pagina, e.x, e.y, e.zoom);
            }
            @Override public int[] marcas() { return s.ap.entrada.marcas.paginas; }
            @Override public void quitarMarca(int p) { marcar(p, p + 1); }
        }, i -> s.indice = i);
        abrirHoja(R.string.paginas_indice, p, 0.86f);
        panel = p;
    }

    /* ---------- marcadores ---------- */

    /** La primera página que ya no es de la fila a la vista. */
    private int finDeFila() {
        int p = Nucleo.vecina(ses.ap.doc.s, 1);
        return p < 0 ? ses.ap.doc.paginas : p;
    }

    private void alternarMarca() {
        if (ses == null || !vista.listo()) return;
        int p = vista.pagina();
        marcar(p, finDeFila());
        if (!conBarras) Toast.makeText(this, getString(Marcas.hay(ses.ap.entrada.marcas.paginas, p, finDeFila()) ? R.string.marcada : R.string.desmarcada,
                nombrePagina(p)), Toast.LENGTH_SHORT).show();
    }

    /** Se guarda en el momento: el sistema puede cerrar la aplicación sin avisar. */
    private void marcar(int desde, int hasta) {
        Marcas m = ses.ap.entrada.marcas;
        m.paginas = Marcas.alternar(m.paginas, desde, hasta);
        guardarPosicion(true);
        pintarMarca();
    }

    private void pintarMarca() {
        if (ses == null || !vista.listo()) return;
        boolean si = Marcas.hay(ses.ap.entrada.marcas.paginas, vista.pagina(), finDeFila());
        String t = getString(si ? R.string.desmarcar : R.string.marcar);
        if (t.contentEquals(botonMarca.getContentDescription())) return;
        botonMarca.setImageResource(si ? R.drawable.ic_marcado : R.drawable.ic_marcador);
        botonMarca.setImageTintList(android.content.res.ColorStateList.valueOf(getColor(si ? R.color.acento : R.color.texto)));
        botonMarca.setContentDescription(t);
        botonMarca.setTooltipText(t);
    }

    private void saltarA(int p) {
        if (hoja != null) hoja.cerrar();
        if (p == vista.pagina()) return;
        vista.ir(p, Float.NaN, Float.NaN, 0);
    }

    private void abrirAjustes() {
        if (ses == null) return;
        LinearLayout l = Ui.caja(this, true);
        int m = Ui.dp(this, 24);
        l.setPadding(m, 0, m, Ui.dp(this, 16));
        apartado(l, R.string.color_pagina);
        l.addView(new PanelColor(this, almacen.colorPagina(), almacen.colorPropio(), t -> {
            almacen.colorPagina(t);
            vista.setTema(t);
        }));
        apartado(l, R.string.aspecto);
        l.addView(Ui.selector(this, Actividad.ASPECTOS, null, almacen.aspecto(), this::aspecto), Ui.ancho(this, 0));
        apartado(l, R.string.modo);
        int modo = almacen.ajustes.getInt("modo", 0);
        l.addView(Ui.selector(this, new int[] {R.string.continua, R.string.una_pagina, R.string.doble},
                new int[] {R.drawable.ic_continua, R.drawable.ic_pagina, R.drawable.ic_doble}, modo, i -> {
                    almacen.ajustes.edit().putInt("modo", i).apply();
                    aplicarModo();
                }), Ui.ancho(this, 0));
        interruptor(l, R.string.doble_girar, "doble_girar", true);
        interruptor(l, R.string.portada, "portada", true);
        TextView g = Ui.texto(this, 15, R.color.texto, false);
        g.setText(R.string.girar);
        g.setGravity(Gravity.CENTER_VERTICAL);
        g.setMinHeight(Ui.dp(this, 56));
        g.setCompoundDrawablesRelativeWithIntrinsicBounds(0, 0, R.drawable.ic_girar, 0);
        g.setPaddingRelative(Ui.dp(this, 4), 0, Ui.dp(this, 12), 0);
        g.setBackground(Ui.pulsable(this, 0, 16));
        g.setOnClickListener(v -> vista.setGiro(vista.giro() + 90));
        Ui.comoBoton(g);
        l.addView(g, Ui.ancho(this, 0));
        ScrollView s = new ScrollView(this);
        s.addView(l);
        abrirHoja(R.string.vista, s, 0);
        enAjustes = true;
    }

    private void apartado(LinearLayout l, int texto) {
        TextView t = Ui.texto(this, 13, R.color.texto_suave, true);
        t.setText(texto);
        t.setPadding(Ui.dp(this, 4), Ui.dp(this, 12), 0, Ui.dp(this, 8));
        if (Build.VERSION.SDK_INT >= 28) t.setAccessibilityHeading(true);
        l.addView(t);
    }

    @SuppressLint("UseSwitchCompatOrMaterialCode")
    private void interruptor(LinearLayout l, int texto, String clave, boolean omision) {
        Switch s = new Switch(this);
        s.setText(texto);
        s.setTextSize(15);
        s.setMinHeight(Ui.dp(this, 56));
        s.setPadding(Ui.dp(this, 4), 0, Ui.dp(this, 4), 0);
        s.setChecked(almacen.ajustes.getBoolean(clave, omision));
        s.setOnCheckedChangeListener((v, si) -> {
            almacen.ajustes.edit().putBoolean(clave, si).apply();
            aplicarModo();
        });
        l.addView(s, Ui.ancho(this, clave.equals("doble_girar") ? 12 : 0));
    }

    /** Disposición elegida, con la doble página si el teléfono está apaisado y así se ha pedido. Media pantalla también
     *  puede ser más ancha que alta, pero ahí dos páginas no se leerían. */
    private void aplicarModo() {
        if (ses == null || !vista.listo()) return;
        int m = almacen.ajustes.getInt("modo", 0);
        boolean apaisado = vista.getWidth() > vista.getHeight() * 1.2f && vista.getWidth() >= Ui.dp(this, 560);
        boolean doble = m == 2 || (apaisado && almacen.ajustes.getBoolean("doble_girar", true) && ses.ap.doc.paginas > 1);
        vista.setModo(m == 1 ? Nucleo.PAGINA : Nucleo.CONTINUO, doble ? 2 : 1, almacen.ajustes.getBoolean("portada", true));
        pintarMarca();
    }

    private void menu(View v) {
        PopupMenu m = new PopupMenu(this, v, Gravity.END);
        Menu n = m.getMenu();
        if (ses != null) {
            if (ses.ap.doc.guardable) {
                n.add(0, 6, 0, R.string.dibujar);
                n.add(0, 7, 0, R.string.anadir_nota);
            }
            n.add(0, 1, 0, R.string.compartir);
            n.add(0, 2, 1, R.string.imprimir);
            if (ses.conCapas) n.add(0, 8, 2, R.string.capas);
            if (ses.adjuntos.length > 0) n.add(0, 9, 2, R.string.adjuntos);
            n.add(0, 3, 2, R.string.propiedades);
            n.add(0, 4, 3, R.string.pantalla_completa);
        }
        n.add(0, 5, 4, R.string.abrir_otro);
        m.setOnMenuItemClickListener(i -> {
            switch (i.getItemId()) {
                case 1: conCambios(R.string.sin_cambios, () -> compartir(this, ses.ap.uri, ses.ap.nombre)); break;
                case 2: imprimir(); break;
                case 3: propiedades(); break;
                case 4: barras(false, true); break;
                case 6: anotador.dibujar(); break;
                case 8: abrirCapas(); break;
                case 9: abrirAdjuntos(); break;
                case 7:
                    vista.quitarSeleccion();
                    anotador.comentar();
                    break;
                default: elegir();
            }
            return true;
        });
        m.show();
    }

    static void compartir(Activity a, Uri u, String nombre) {
        try {
            if (!"content".equals(u.getScheme())) throw new SecurityException();
            Intent i = new Intent(Intent.ACTION_SEND).setType("application/pdf").putExtra(Intent.EXTRA_STREAM, u)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            i.setClipData(ClipData.newUri(a.getContentResolver(), nombre, u));
            a.startActivity(Intent.createChooser(i, null));
        } catch (ActivityNotFoundException | SecurityException e) {
            Toast.makeText(a, R.string.no_compartir, Toast.LENGTH_LONG).show();
        }
    }

    private void imprimir() {
        if (ses.guardado.sinEscribir() || ses.guardado.enMarcha) { /* se imprime el fichero: sin guardar, saldría sin los cambios */
            conCambios(R.string.sin_cambios, this::imprimirYa);
            return;
        }
        imprimirYa();
    }

    private void imprimirYa() {
        Impresion i = null;
        try {
            i = new Impresion(ses.ap.descriptor, ses.ap.nombre, ses.ap.doc.paginas);
            getSystemService(PrintManager.class).print(ses.ap.nombre, i, null);
        } catch (IOException | RuntimeException e) {
            if (i != null) i.cerrar();
            Toast.makeText(this, R.string.no_imprimir, Toast.LENGTH_LONG).show();
        }
    }

    private void propiedades() {
        Apertura ap = ses.ap;
        Documento d = ap.doc;
        int pagina = vista.pagina();
        if (!d.tomar()) return;
        Hilos.fondo(() -> {
            String[] claves = {"Title", "Author", "Subject", "Keywords", "Creator", "Producer", "CreationDate", "ModDate", "Version"};
            String[] v = new String[claves.length];
            for (int i = 0; i < v.length; i++) v[i] = d.meta(claves[i]);
            float[] t = new float[2];
            Nucleo.tamano(d.s, pagina, t);
            d.dejar();
            runOnUiThread(() -> { if (!acabada) ensenarPropiedades(ap, v, t); });
        });
    }

    private void ensenarPropiedades(Apertura ap, String[] v, float[] t) {
        LinearLayout l = Ui.caja(this, true);
        int m = Ui.dp(this, 24);
        l.setPadding(m, Ui.dp(this, 8), m, Ui.dp(this, 16));
        dato(l, R.string.p_fichero, ap.nombre);
        if (ap.tamano > 0) dato(l, R.string.p_tamano, Formatter.formatFileSize(this, ap.tamano));
        dato(l, R.string.p_paginas, String.valueOf(ap.doc.paginas));
        dato(l, R.string.p_medidas, getString(R.string.medidas, String.valueOf(Formato.milimetros(t[0])), String.valueOf(Formato.milimetros(t[1]))));
        int[] n = {R.string.p_titulo, R.string.p_autor, R.string.p_asunto, R.string.p_claves, R.string.p_creador, R.string.p_productor,
                R.string.p_creado, R.string.p_modificado, R.string.p_version};
        for (int i = 0; i < n.length; i++) {
            String s = v[i];
            if (i == 6 || i == 7) {
                Calendar c = s == null || s.length() < 10 ? null : Formato.fecha(s); /* «2024» se deja como está */
                if (c != null) s = DateFormat.getMediumDateFormat(this).format(c.getTime()) + ", " + DateFormat.getTimeFormat(this).format(c.getTime());
            }
            if (s != null) dato(l, n[i], s);
        }
        ScrollView s = new ScrollView(this);
        s.addView(l);
        abrirHoja(R.string.propiedades, s, 0);
    }

    private void dato(LinearLayout l, int nombre, String valor) {
        TextView a = Ui.texto(this, 12, R.color.texto_suave, true), b = Ui.texto(this, 15, R.color.texto, false);
        a.setText(nombre);
        a.setPadding(0, Ui.dp(this, 12), 0, Ui.dp(this, 2));
        b.setText(valor);
        b.setTextIsSelectable(true);
        l.addView(a);
        l.addView(b);
    }

    private void pedirPagina() {
        if (ses == null) return;
        EditText e = new EditText(this);
        /* con etiquetas (iv, A-3) hacen falta letras */
        e.setInputType(ses.etiquetas == null ? InputType.TYPE_CLASS_NUMBER : InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        e.setHint(getResources().getQuantityString(R.plurals.n_paginas, ses.ap.doc.paginas, ses.ap.doc.paginas));
        e.setText(nombrePagina(vista.pagina()));
        e.selectAll();
        e.setImeOptions(EditorInfo.IME_ACTION_GO);
        FrameLayout f = new FrameLayout(this);
        f.setPadding(Ui.dp(this, 24), Ui.dp(this, 8), Ui.dp(this, 24), 0);
        f.addView(e);
        AlertDialog d = new AlertDialog.Builder(this).setTitle(R.string.ir_a_pagina).setView(f)
                .setPositiveButton(R.string.ir, null).setNegativeButton(R.string.cancelar, null).create();
        Runnable ir = () -> {
            if (ses == null) return;
            int p = Formato.pagina(e.getText().toString(), ses.ap.doc.paginas, ses.etiquetas);
            if (p < 0) {
                e.setError(getString(R.string.pagina_no_vale));
                return;
            }
            d.dismiss();
            saltarA(p);
        };
        d.setOnShowListener(x -> d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> ir.run()));
        e.setOnEditorActionListener((v, a, k) -> {
            ir.run();
            return true;
        });
        d.getWindow().setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
        d.show();
        e.requestFocus();
    }

    /* ==================== Capas y adjuntos ==================== */

    private void abrirCapas() {
        if (ses == null || ses.guardado.enMarcha) return; /* las del documento que releva a este ya están puestas */
        acabarCampo();
        abrirHoja(R.string.capas, new PanelCapas(this, ses.ap.doc, this::alCambiarCapas), 0);
    }

    /** Con otras capas cambian también el texto, los enlaces y los campos: se vuelve a pedir todo. */
    private void alCambiarCapas() {
        if (ses == null) return;
        vista.quitarSeleccion();
        ses.textos.vaciar();
        if (hallazgos.buscando()) empezarBusqueda();
        vista.invalidate();
    }

    private void abrirAdjuntos() {
        if (ses == null) return;
        acabarCampo();
        LinearLayout l = Ui.caja(this, true);
        l.setPadding(Ui.dp(this, 8), 0, Ui.dp(this, 8), Ui.dp(this, 16));
        apartado(l, R.string.adjuntos_guardar);
        l.getChildAt(0).setPaddingRelative(Ui.dp(this, 16), 0, Ui.dp(this, 16), Ui.dp(this, 8));
        for (Adjunto x : ses.adjuntos) {
            LinearLayout f = Ui.caja(this, true);
            f.setPaddingRelative(Ui.dp(this, 16), Ui.dp(this, 8), Ui.dp(this, 16), Ui.dp(this, 8));
            f.setMinimumHeight(Ui.dp(this, 56));
            f.setGravity(Gravity.CENTER_VERTICAL);
            f.setBackground(Ui.pulsable(this, 0, 16));
            TextView n = Ui.texto(this, 16, R.color.texto, false);
            n.setText(x.nombre);
            f.addView(n);
            String t = x.descripcion == null ? "" : x.descripcion;
            if (x.largo >= 0) t += (t.isEmpty() ? "" : " · ") + Formatter.formatFileSize(this, x.largo);
            if (!t.isEmpty()) {
                TextView d = Ui.texto(this, 13, R.color.texto_suave, false);
                d.setText(t);
                f.addView(d);
            }
            f.setOnClickListener(v -> {
                if (hoja != null) hoja.cerrar();
                pedirSitio(x);
            });
            Ui.comoBoton(f);
            l.addView(f, Ui.ancho(this, 0));
        }
        ScrollView s = new ScrollView(this);
        s.addView(l);
        abrirHoja(R.string.adjuntos, s, 0);
    }

    /** Un adjunto solo se guarda, y donde diga el usuario. */
    private void pedirSitio(Adjunto x) {
        adjunto = x.id;
        /* el tipo, por el nombre: lo que diga el documento puede ser mentira y cambiaría la extensión */
        String t = android.webkit.MimeTypeMap.getSingleton().getMimeTypeFromExtension(x.nombre.substring(x.nombre.lastIndexOf('.') + 1).toLowerCase(java.util.Locale.ROOT));
        try {
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                    .setType(t == null ? "application/octet-stream" : t).putExtra(Intent.EXTRA_TITLE, x.nombre), SACAR);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, R.string.sin_aplicacion, Toast.LENGTH_LONG).show();
        }
    }

    private void sacar(Uri a) {
        sitioAdjunto = null;
        Documento d = ses.ap.doc;
        Context app = getApplicationContext();
        int id = adjunto;
        if (id == 0 || !d.tomar()) return;
        Hilos.fondo(() -> {
            int error = Nucleo.E_FICHERO;
            long[] n = new long[1];
            try (ParcelFileDescriptor f = app.getContentResolver().openFileDescriptor(a, "wt")) {
                if (f != null) error = Nucleo.adjuntoGuardar(d.s, id, f.getFd(), Adjunto.TOPE, n);
            } catch (IOException | RuntimeException e) {
                android.util.Log.w("KriptaView", "adjunto", e);
                error = Nucleo.E_FICHERO;
            } finally {
                d.dejar();
            }
            if (error != Nucleo.OK) Guardado.quitar(app, a);
            int t = error == Nucleo.OK ? R.string.adjunto_guardado : n[0] >= Adjunto.TOPE ? R.string.adjunto_enorme
                    : error == Nucleo.E_CAMBIADO ? R.string.cambiado_texto : error == Nucleo.E_FORMATO ? R.string.adjunto_mal : R.string.adjunto_no;
            new Handler(Looper.getMainLooper()).post(() -> Toast.makeText(app, t, Toast.LENGTH_LONG).show());
        });
    }

    /* ==================== Anotaciones ==================== */

    @Override public void alPulsarNota(Anotaciones.Ficha f) {
        if (ses == null || hoja != null) return;
        acabarCampo();
        anotador.ver(f);
    }

    @Override public void alPonerNota(int pagina, float x, float y) {
        anotador.ponerNota(pagina, x, y);
    }

    @Override public void alCambiarNotas() {
        anotador.refrescar();
        if (ses != null) alCambiarFormulario();
    }

    @Override public void alCambiarModo() {
        if (anotador.activo()) {
            acabarCampo();
            if (hoja != null) hoja.cerrar();
            if (barraBuscar.getVisibility() == View.VISIBLE) cerrarBarraBusqueda();
        }
        barras(!anotador.activo(), true);
        actualizarVolver();
    }

    @Override public void abrirHoja(int nombre, View contenido) {
        abrirHoja(nombre, contenido, 0);
    }

    @Override public void cerrarHoja() {
        if (hoja != null) hoja.cerrar();
    }

    /* ==================== Formularios ==================== */

    @Override public void alPulsarCampo(Formulario.Campo c) {
        if (ses == null || hoja != null) return;
        if (!ses.ap.doc.guardable) {
            Toast.makeText(this, R.string.no_rellenable, Toast.LENGTH_LONG).show();
            return;
        }
        if (c.marcable()) {
            acabarCampo();
            Textos.Pagina p = ses.textos.pagina(c.pagina);
            if (p == null || !ses.guardado.formulario.pulsar(c, p.campos)) return;
            vista.performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
            alCambiarFormulario();
        } else if (c.tipo == Formulario.TEXTO) {
            escribirEn(c);
        } else {
            acabarCampo();
            elegirOpcion(c);
        }
    }

    private void alCambiarFormulario() {
        boolean hay = ses.guardado.hay(), estaba = botonGuardar.getVisibility() == View.VISIBLE;
        botonGuardar.setText(ses.ap.escribible && !ses.guardado.soloCopia() ? R.string.guardar : R.string.guardar_copia);
        botonGuardar.setVisibility(hay ? View.VISIBLE : View.GONE);
        botonGuardar.setEnabled(!ses.guardado.enMarcha);
        botonGuardar.setAlpha(ses.guardado.enMarcha ? 0.5f : 1);
        if (hay) Nucleo.asegurar(ses.ap.doc.s, Nucleo.utf8(getCacheDir().getPath()));
        if (hay && !estaba && !conBarras && !anotador.activo()) barras(true, true);
        actualizarVolver();
        vista.invalidate();
    }

    private void escribirEn(Formulario.Campo c) {
        if (barraBuscar.getVisibility() == View.VISIBLE) cerrarBarraBusqueda();
        vista.quitarSeleccion();
        editor.abrir(c, ses.guardado.formulario.valor(c), siguienteCampo(c, 1) != null);
        vista.editar(c);
        Ui.aparecer(barraInf, false, 100);
        rellenos();
        editor.post(this::asomarCampo);
        actualizarVolver();
    }

    private void acabarCampo() {
        if (editor.campo() == null) return;
        editor.cerrar();
        vista.editar(null);
        vista.requestFocus();
        rellenos();
        if (conBarras) Ui.aparecer(barraInf, true, 160);
        actualizarVolver();
    }

    /** El campo que se escribe, entre la barra de arriba y el editor. */
    private void asomarCampo() {
        if (editor.campo() == null || ses == null) return;
        rellenos();
        vista.asomar(editor.campo(), margenSup + (conBarras ? Ui.dp(this, 56) : 0), editor.getTop());
    }

    /** El campo de texto anterior o siguiente, en su página o en las de al lado que ya estén leídas. */
    private Formulario.Campo siguienteCampo(Formulario.Campo c, int paso) {
        for (int p = c.pagina; Math.abs(p - c.pagina) < 4; p += paso) {
            Textos.Pagina t = ses.textos.pagina(p);
            if (t == null) return null;
            int n = t.campos.length, i = paso > 0 ? 0 : n - 1;
            if (p == c.pagina) {
                for (i = 0; i < n && t.campos[i].id != c.id; i++) { /* se busca a sí mismo */ }
                i += paso;
            }
            for (; i >= 0 && i < n; i += paso) if (t.campos[i].rellenable() && t.campos[i].tipo == Formulario.TEXTO) return t.campos[i];
        }
        return null;
    }

    @Override public void alEscribir(Formulario.Campo c, String s) {
        if (ses == null) return;
        ses.guardado.formulario.escribir(c, s);
        alCambiarFormulario();
    }

    @Override public void alSeguir(int paso) {
        Formulario.Campo c = editor.campo(), s = paso == 0 || c == null || ses == null ? null : siguienteCampo(c, paso);
        if (s != null) escribirEn(s);
        else if (paso >= 0) acabarCampo();
    }

    private void elegirOpcion(Formulario.Campo c) {
        LinearLayout l = Ui.caja(this, true);
        l.setPadding(Ui.dp(this, 8), 0, Ui.dp(this, 8), Ui.dp(this, 16));
        if (!c.etiqueta().isEmpty()) {
            apartado(l, R.string.nombre);
            TextView t = (TextView) l.getChildAt(0);
            t.setText(c.etiqueta());
            t.setPaddingRelative(Ui.dp(this, 16), 0, Ui.dp(this, 16), Ui.dp(this, 8));
        }
        String ahora = ses.guardado.formulario.valor(c);
        if (c.escribible()) {
            l.addView(opcion(getString(R.string.escribir_otro), false, () -> escribirEn(c)));
        }
        for (String o : c.opciones) {
            l.addView(opcion(o, o.equals(ahora), () -> {
                ses.guardado.formulario.escribir(c, o);
                alCambiarFormulario();
            }));
        }
        ScrollView s = new ScrollView(this);
        s.addView(l);
        abrirHoja(R.string.elegir_opcion, s, 0);
    }

    private View opcion(String texto, boolean puesta, Runnable al) {
        TextView t = Ui.texto(this, 16, puesta ? R.color.sobre_acento_suave : R.color.texto, puesta);
        t.setText(texto);
        t.setGravity(Gravity.CENTER_VERTICAL);
        t.setMinHeight(Ui.dp(this, 52));
        t.setPaddingRelative(Ui.dp(this, 16), Ui.dp(this, 8), Ui.dp(this, 16), Ui.dp(this, 8));
        t.setBackground(Ui.pulsable(this, puesta ? R.color.acento_suave : 0, 16));
        t.setSelected(puesta);
        t.setOnClickListener(v -> {
            if (hoja != null) hoja.cerrar();
            if (ses != null) al.run();
        });
        Ui.comoBoton(t);
        return t;
    }

    /* ==================== Guardar ==================== */

    private void salir() {
        conCambios(R.string.descartar, this::finish);
    }

    /** Hace algo que perdería los cambios, o para lo que harían falta: antes pregunta. */
    private void conCambios(int sinGuardar, Runnable seguir) {
        acabarCampo();
        if (ses != null && ses.guardado.enMarcha) {
            trasGuardar = () -> conCambios(sinGuardar, seguir); /* puede haber más desde que empezó */
        } else if (ses == null || !ses.guardado.hay()) {
            seguir.run();
        } else {
            new AlertDialog.Builder(this).setTitle(R.string.guardar_titulo).setMessage(getString(ses.guardado.cortado ? R.string.guardar_cortado : R.string.guardar_texto, ses.ap.nombre))
                    .setPositiveButton(ses.ap.escribible && !ses.guardado.soloCopia() ? R.string.guardar : R.string.guardar_copia, (d, k) -> {
                        trasGuardar = seguir;
                        pedirGuardar();
                    }).setNegativeButton(sinGuardar, (d, k) -> seguir.run()).setNeutralButton(R.string.cancelar, null).show();
        }
    }

    private void pedirGuardar() {
        if (ses == null) return;
        acabarCampo();
        if (!ses.ap.escribible || ses.guardado.soloCopia()) guardarCopia();
        else if (ses.guardado.firmaVista || !ses.ap.doc.tomar()) guardarEn(ses.ap.uri, false);
        else mirarFirma(ses, ses.ap.doc);
    }

    /** Guardar encima de lo firmado, solo si se acepta. Una vez por documento. */
    private void mirarFirma(Sesion s, Documento d) {
        Hilos.fondo(() -> {
            boolean firmado = Nucleo.firmado(d.s);
            d.dejar();
            runOnUiThread(() -> {
                if (acabada || ses != s) return;
                Runnable encima = () -> {
                    s.guardado.firmaVista = true;
                    guardarEn(s.ap.uri, false);
                };
                if (!firmado) {
                    encima.run();
                    return;
                }
                new AlertDialog.Builder(this).setTitle(R.string.firmado_titulo).setMessage(R.string.firmado_texto)
                        .setPositiveButton(R.string.guardar_copia, (q, k) -> guardarCopia())
                        .setNegativeButton(R.string.guardar_igual, (q, k) -> encima.run())
                        .setNeutralButton(R.string.cancelar, (q, k) -> trasGuardar = null)
                        .setOnCancelListener(q -> trasGuardar = null).show();
            });
        });
    }

    private void guardarCopia() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/pdf")
                    .putExtra(Intent.EXTRA_TITLE, ses.ap.nombre), GUARDAR);
        } catch (ActivityNotFoundException e) {
            trasGuardar = null;
            Toast.makeText(this, R.string.sin_aplicacion, Toast.LENGTH_LONG).show();
        }
    }

    private void guardarEn(Uri destino, boolean recien) {
        if (hoja != null) hoja.cerrar();
        ses.guardado.guardar(this, ses.ap, destino, recien);
        alCambiarFormulario();
    }

    @Override public void relevar(Documento nuevo, Runnable hecho) {
        Textos viejos = ses.textos, t = new Textos(nuevo);
        nuevo.receptor(this);
        vista.relevar(nuevo, t, () -> {
            boolean buscaba = barraBuscar.getVisibility() == View.VISIBLE;
            acabarCampo(); /* sus campos son de la versión de antes */
            if (hoja != null) hoja.cerrar();
            cerrarBusqueda();
            hecho.run();
            ses.textos = t;
            t.alLlegar(this::llegaTexto);
            viejos.cerrar();
            if (buscaba) empezarBusqueda();
            leerPiezas(nuevo);
            alCambiarFormulario();
        });
    }

    @Override public void alGuardar(int error, Apertura sitio) {
        Runnable seguir = trasGuardar;
        trasGuardar = null;
        if (error != Nucleo.OK) {
            alCambiarFormulario();
            new AlertDialog.Builder(this).setTitle(R.string.no_guardado).setMessage(error == Nucleo.E_CONTRASENA ? R.string.no_rellenable
                    : error == Nucleo.E_FICHERO ? R.string.no_guardado_sitio
                    : error == Guardado.CAMBIADO ? R.string.no_guardado_cambiado
                    : error == Nucleo.E_CAMBIADO ? R.string.no_guardado_perdido
                    : error == Nucleo.E_MEMORIA ? R.string.no_guardado_memoria
                    : error == Nucleo.E_LETRA ? R.string.no_guardado_letra : R.string.no_guardado_campos)
                    .setPositiveButton(R.string.guardar_copia, (d, k) -> {
                        trasGuardar = seguir;
                        guardarCopia();
                    }).setNegativeButton(R.string.cancelar, null).show();
            return;
        }
        Apertura ap = ses.ap;
        ap.uri = uri = sitio.uri;
        ap.nombre = sitio.nombre;
        ap.tamano = sitio.tamano;
        ap.escribible = sitio.escribible;
        sitio.entrada.marcas = new Marcas(ap.entrada.marcas.paginas); /* la copia empieza con los mismos y va aparte */
        ap.entrada = sitio.entrada;
        titulo.setText(ap.nombre);
        setTitle(ap.nombre);
        /* si el sistema cierra la aplicación, que vuelva a este y no al original */
        setIntent(new Intent(getIntent()).setAction(Intent.ACTION_VIEW).setDataAndType(ap.uri, "application/pdf"));
        guardarPosicion(true);
        Documento d = ap.doc;
        Recientes.Entrada x = ap.entrada;
        if (!ap.protegido) Hilos.portadas(() -> almacen.hacerMiniatura(d, x, true));
        alCambiarFormulario();
        Toast.makeText(this, R.string.guardado, Toast.LENGTH_SHORT).show();
        if (seguir != null) seguir.run();
    }

    /* ==================== Teclado ==================== */

    @Override public boolean onKeyShortcut(int k, KeyEvent e) {
        if (ses != null && e.isCtrlPressed()) {
            switch (k) {
                case KeyEvent.KEYCODE_F: abrirBusqueda(null); return true;
                case KeyEvent.KEYCODE_G: pedirPagina(); return true;
                case KeyEvent.KEYCODE_D: alternarMarca(); return true;
                case KeyEvent.KEYCODE_P:
                    if (e.isShiftPressed()) anotador.dibujar();
                    else imprimir();
                    return true;
                case KeyEvent.KEYCODE_U: anotador.marcar(Nota.SUBRAYADO, Nota.SUBRAYAR); return true;
                case KeyEvent.KEYCODE_Z: anotador.deshacer(e.isShiftPressed()); return true;
                case KeyEvent.KEYCODE_H:
                    if (!e.isShiftPressed()) break;
                    anotador.marcar(Nota.RESALTADO, Nota.CLAROS[0]);
                    return true;
                case KeyEvent.KEYCODE_X:
                    if (!e.isShiftPressed()) break;
                    anotador.marcar(Nota.TACHADO, Nota.TACHAR);
                    return true;
                case KeyEvent.KEYCODE_M:
                    if (!e.isShiftPressed()) break;
                    anotador.comentar();
                    return true;
                case KeyEvent.KEYCODE_O: elegir(); return true;
                case KeyEvent.KEYCODE_W: salir(); return true;
                case KeyEvent.KEYCODE_S: if (ses.guardado.hay()) pedirGuardar(); return true;
                case KeyEvent.KEYCODE_PLUS:
                case KeyEvent.KEYCODE_EQUALS:
                case KeyEvent.KEYCODE_NUMPAD_ADD: vista.zoomSuave(1.25); return true;
                case KeyEvent.KEYCODE_MINUS:
                case KeyEvent.KEYCODE_NUMPAD_SUBTRACT: vista.zoomSuave(0.8); return true;
                case KeyEvent.KEYCODE_0: vista.ajustarSuave(); return true;
                case KeyEvent.KEYCODE_A: vista.seleccionarPagina(); return true;
                case KeyEvent.KEYCODE_C:
                    if (vista.seleccion.hay()) copiar(vista.textoSeleccionado());
                    return true;
                default: break;
            }
        }
        return super.onKeyShortcut(k, e);
    }

    @Override public boolean onKeyDown(int k, KeyEvent e) {
        if (ses != null && k == KeyEvent.KEYCODE_F3) {
            irHallazgo(e.isShiftPressed() ? -1 : 1);
            return true;
        }
        if (k == KeyEvent.KEYCODE_F11) {
            barras(!conBarras, true);
            return true;
        }
        if (k == KeyEvent.KEYCODE_ESCAPE && hayQueVolver()) {
            volver();
            return true;
        }
        return super.onKeyDown(k, e);
    }

    @Override public void onProvideKeyboardShortcuts(List<KeyboardShortcutGroup> v, Menu m, int id) {
        super.onProvideKeyboardShortcuts(v, m, id);
        KeyboardShortcutGroup a = new KeyboardShortcutGroup(getString(R.string.grupo_mover));
        atajo(a, R.string.t_pagina_sig, KeyEvent.KEYCODE_PAGE_DOWN, 0);
        atajo(a, R.string.t_pagina_ant, KeyEvent.KEYCODE_PAGE_UP, 0);
        atajo(a, R.string.t_inicio, KeyEvent.KEYCODE_MOVE_HOME, 0);
        atajo(a, R.string.t_fin, KeyEvent.KEYCODE_MOVE_END, 0);
        atajo(a, R.string.ir_a_pagina, KeyEvent.KEYCODE_G, KeyEvent.META_CTRL_ON);
        v.add(a);
        KeyboardShortcutGroup b = new KeyboardShortcutGroup(getString(R.string.grupo_ver));
        atajo(b, R.string.t_acercar, KeyEvent.KEYCODE_PLUS, KeyEvent.META_CTRL_ON);
        atajo(b, R.string.t_alejar, KeyEvent.KEYCODE_MINUS, KeyEvent.META_CTRL_ON);
        atajo(b, R.string.t_ajustar, KeyEvent.KEYCODE_0, KeyEvent.META_CTRL_ON);
        atajo(b, R.string.pantalla_completa, KeyEvent.KEYCODE_F11, 0);
        v.add(b);
        KeyboardShortcutGroup c = new KeyboardShortcutGroup(getString(R.string.grupo_documento));
        atajo(c, R.string.buscar, KeyEvent.KEYCODE_F, KeyEvent.META_CTRL_ON);
        atajo(c, R.string.copiar, KeyEvent.KEYCODE_C, KeyEvent.META_CTRL_ON);
        atajo(c, R.string.seleccionar_todo, KeyEvent.KEYCODE_A, KeyEvent.META_CTRL_ON);
        atajo(c, R.string.t_marcador, KeyEvent.KEYCODE_D, KeyEvent.META_CTRL_ON);
        atajo(c, R.string.guardar, KeyEvent.KEYCODE_S, KeyEvent.META_CTRL_ON);
        atajo(c, R.string.imprimir, KeyEvent.KEYCODE_P, KeyEvent.META_CTRL_ON);
        atajo(c, R.string.abrir_otro, KeyEvent.KEYCODE_O, KeyEvent.META_CTRL_ON);
        v.add(c);
        KeyboardShortcutGroup d = new KeyboardShortcutGroup(getString(R.string.grupo_anotar));
        int mayus = KeyEvent.META_CTRL_ON | KeyEvent.META_SHIFT_ON;
        atajo(d, R.string.resaltar, KeyEvent.KEYCODE_H, mayus);
        atajo(d, R.string.subrayar, KeyEvent.KEYCODE_U, KeyEvent.META_CTRL_ON);
        atajo(d, R.string.tachar, KeyEvent.KEYCODE_X, mayus);
        atajo(d, R.string.t_comentar, KeyEvent.KEYCODE_M, mayus);
        atajo(d, R.string.dibujar, KeyEvent.KEYCODE_P, mayus);
        atajo(d, R.string.deshacer, KeyEvent.KEYCODE_Z, KeyEvent.META_CTRL_ON);
        atajo(d, R.string.rehacer, KeyEvent.KEYCODE_Z, mayus);
        v.add(d);
    }

    private void atajo(KeyboardShortcutGroup g, int texto, int tecla, int con) {
        g.addItem(new KeyboardShortcutInfo(getString(texto), tecla, con));
    }
}
