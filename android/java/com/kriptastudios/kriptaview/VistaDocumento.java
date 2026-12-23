// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.Build;
import android.os.Bundle;
import android.view.GestureDetector;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.animation.AnimationUtils;
import android.widget.EdgeEffect;
import android.widget.Magnifier;
import android.widget.OverScroller;

/**
 * La página a pantalla completa. Todo lo que hace en el hilo de interfaz es aritmética del encuadre, preguntar qué
 * texturas hay y apuntar unos cuantos drawBitmap: las texturas ya están en la memoria de la GPU (Texturas).
 *
 * Por qué Canvas y no SurfaceView con GLES o Vulkan: con mapas HARDWARE el fotograma son 10-30 rectángulos con textura,
 * que RenderThread compone igual que lo haría un bucle propio, y sin superficie aparte se conservan gratis el rebote
 * del sistema (estira el RenderNode de esta vista), la lupa, el gesto de volver, la rotación y la sincronía con las
 * barras y tiradores de encima. No se reserva memoria por fotograma: los datos cruzan en tablas fijas.
 */
final class VistaDocumento extends View {
    interface Oyente {
        /** Un toque que no ha dado en nada. */
        void alTocar();
        /** Se ha movido o ha cambiado lo que se ve. En la fase de animación, antes de dibujar. */
        void alMover();
        void alEmpezarArrastre();
        void alPulsarEnlace(Textos.Enlace e);
        void alPulsarCampo(Formulario.Campo c);
        void alPulsarNota(Anotaciones.Ficha f);
        /** Se ha dibujado o borrado algo a mano. */
        void alCambiarNotas();
        /** Se ha tocado dónde va una nota. */
        void alPonerNota(int pagina, float x, float y);
        void alSaltar(int desdePagina);
        void alSeleccionar(boolean hay);
        void alCambiarCajaSeleccion();
        /** Ya tiene el tamaño nuevo, aunque el resto de la ventana aún se está colocando. */
        void alCambiarTamano();
    }

    private static final int NADA = 0, INERCIA = 1, ZOOM = 2, LADO = 3, DESPLAZA = 4;
    private static final int M_NADA = 0, M_TIRADOR = 1, M_PALABRAS = 2, M_RATON = 3;

    private Documento doc;
    Textos textos;
    private Oyente oyente;
    private final float dp;

    /* fotograma: tablas fijas */
    static final int HOJAS = 128;
    private final int[] cuenta = new int[2], ids = new int[HOJAS], ranuras = new int[512];
    private final float[] hojas = new float[4 * HOJAS], piezas = new float[8 * 512], cuads = new float[8 * 256];
    private final Rect origen = new Rect();
    private final RectF destino = new RectF();
    private final Path trazo = new Path();
    private final double[] r2 = new double[2], r4 = new double[4];
    private final float[] p2 = new float[2], c4 = new float[4];
    private final Paint pintaJusta = new Paint(), pintaEstirada = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Paint papel = new Paint(), borde = new Paint(), marca = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint tirador = new Paint(Paint.ANTI_ALIAS_FLAG);

    private int tema = Nucleo.CLARO, modo = Nucleo.CONTINUO, rellenoSup, rellenoInf, bordeSup, giro;
    private boolean conVentana;
    private final int colorSeleccion, colorHallazgo, colorActual;

    /* movimiento */
    private int anima = NADA;
    private final OverScroller inercia;
    private int inerciaX, inerciaY;
    private final Movimiento mov = new Movimiento();
    private double lado, focoX, focoY, zoomFinal;
    private int ajusteFinal = Nucleo.LIBRE;
    private double hecho;
    private double velocidad;
    private long ultimoPaso;
    private double movidoDesdePaso;
    private boolean pasoPedido;
    private final EdgeEffect arriba, abajo, izquierda, derecha;
    private float frecuencia = Float.NaN;

    /* dedos */
    private final GestureDetector gestos;
    private final Pinza pinza;
    private boolean arrastrando, zoomRapido;
    private float rapidoY, rapidoX0, rapidoY0;
    private int eje; /* 0 sin decidir, 1 vertical, 2 horizontal, 3 libre */
    private int manejo = M_NADA;
    private float manejoX, manejoY, agarreX, agarreY;
    private final int holgura, velMinima, velMaxima;
    private Magnifier lupa;

    /* selección y búsqueda */
    final Seleccion seleccion = new Seleccion();
    Hallazgos hallazgos;
    private final Rect cajaSeleccion = new Rect();
    private final float[] tiradores = new float[4]; /* x, y de cada uno, en su punta */
    private boolean tiradoresALaVista;

    private final Accesibilidad accesibilidad;

    VistaDocumento(Context c) {
        super(c);
        dp = getResources().getDisplayMetrics().density;
        ViewConfiguration v = ViewConfiguration.get(c);
        holgura = v.getScaledTouchSlop();
        velMinima = v.getScaledMinimumFlingVelocity();
        velMaxima = v.getScaledMaximumFlingVelocity();
        pinza = new Pinza(holgura, 16 * dp);
        inercia = new OverScroller(c);
        inercia.setFriction(ViewConfiguration.getScrollFriction());
        arriba = new EdgeEffect(c);
        abajo = new EdgeEffect(c);
        izquierda = new EdgeEffect(c);
        derecha = new EdgeEffect(c);
        gestos = new GestureDetector(c, new Gestos());
        pintaJusta.setFilterBitmap(false);
        borde.setStyle(Paint.Style.STROKE);
        borde.setStrokeWidth(Math.max(1, dp / 3));
        int acento = c.getColor(R.color.acento);
        colorSeleccion = (acento & 0xffffff) | 0x4d000000;
        tirador.setColor(acento);
        colorHallazgo = c.getColor(R.color.hallazgo);
        colorActual = c.getColor(R.color.hallazgo_actual);
        accesibilidad = new Accesibilidad(this);
        setFocusable(true);
        setFocusableInTouchMode(true);
        setDefaultFocusHighlightEnabled(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        setHapticFeedbackEnabled(true);
        setTema(Nucleo.CLARO);
    }

    void setOyente(Oyente o) {
        oyente = o;
    }

    Documento documento() {
        return doc;
    }

    /** El documento que se enseña, o null para soltarlo. */
    void setDocumento(Documento d, Textos t) {
        parar();
        quitarSeleccion();
        doc = d;
        textos = t;
        conVentana = false;
        columnas = 0;
        hallazgos = null;
        ventana();
        accesibilidad.reiniciar();
        invalidate();
    }

    boolean listo() {
        return doc != null && conVentana;
    }

    void setTema(int t) {
        tema = t;
        Context c = getContext();
        setBackgroundColor(c.getColor(t == Nucleo.OSCURO ? R.color.mesa_oscuro : t == Nucleo.SEPIA ? R.color.mesa_sepia : R.color.mesa_claro));
        papel.setColor(c.getColor(t == Nucleo.OSCURO ? R.color.papel_oscuro : t == Nucleo.SEPIA ? R.color.papel_sepia : R.color.papel_claro));
        borde.setColor(t == Nucleo.OSCURO ? 0x28ffffff : 0x1c000000);
        invalidate();
    }

    /** `sup`, `inf`: cuánto se pueden apartar el principio y el final; `borde`: lo que el sistema tapa siempre arriba. */
    void setRellenos(int sup, int inf, int borde) {
        if (sup == rellenoSup && inf == rellenoInf && borde == bordeSup) return;
        bordeSup = borde;
        rellenoSup = sup;
        rellenoInf = inf;
        ventana();
    }

    private int columnas; /* 0: aún no se le ha dicho al documento */
    private boolean portada, haySitio;
    private final int[] sitio = new int[1]; /* por dónde se iba antes de cambiar de tamaño */
    private float sitioY;

    /** Cambia la disposición sin perder el renglón por el que se iba. */
    void setModo(int m, int n, boolean cubierta) {
        boolean antes = haySitio;
        haySitio = false;
        if (!listo() || (m == modo && n == columnas && cubierta == portada)) return;
        parar();
        if (!antes) sitioY = alturaActual(sitio);
        int[] p = sitio;
        float y = sitioY;
        boolean cambiaAjuste = m != modo;
        modo = m;
        columnas = n;
        portada = cubierta;
        Nucleo.modo(doc.s, m, n, cubierta);
        if (cambiaAjuste || Nucleo.ajusteActual(doc.s) != Nucleo.LIBRE) Nucleo.ajustar(doc.s, ajusteBase());
        if (m == Nucleo.PAGINA) Nucleo.irPagina(doc.s, p[0]);
        else Nucleo.restaurar(doc.s, p[0], y);
        movido();
    }

    int modo() { return modo; }

    void setGiro(int g) {
        giro = Math.floorMod(g, 360);
        if (!listo()) return;
        parar();
        Nucleo.giro(doc.s, giro);
        movido();
    }

    int giro() { return giro; }

    /** El documento ya venía girado de otra vista. */
    void recordarGiro(int g) {
        giro = Math.floorMod(g, 360);
    }

    private void ventana() {
        if (doc == null || getWidth() == 0 || getHeight() == 0) return;
        parar();
        Nucleo.ventana(doc.s, getWidth(), getHeight(), rellenoSup, rellenoInf, bordeSup);
        conVentana = true;
        movido();
    }

    @Override protected void onSizeChanged(int w, int h, int aw, int ah) {
        super.onSizeChanged(w, h, aw, ah);
        arriba.setSize(w, h);
        abajo.setSize(w, h);
        izquierda.setSize(h, w);
        derecha.setSize(h, w);
        /* se mide antes de cambiar: con la ventana nueva y la disposición vieja, el documento puede no llegar hasta aquí */
        haySitio = listo() && aw > 0;
        if (haySitio) {
            int p = Nucleo.aPagina(doc.s, aw / 2.0, bordeSup, p2);
            sitio[0] = p < 0 ? ~p : p;
            sitioY = Math.max(0, p2[1]);
        }
        ventana();
        if (oyente != null) oyente.alCambiarTamano();
    }

    /* ==================== Dibujo ==================== */

    /** Algo ha cambiado: avisa y pide un fotograma. */
    private void movido() {
        if (oyente != null) oyente.alMover();
        if (seleccion.hay() && oyente != null) oyente.alCambiarCajaSeleccion();
        accesibilidad.alMover();
        invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        if (!listo()) return;
        Documento d = doc;
        boolean gesto = pinza.ampliando() || zoomRapido || anima == ZOOM;
        Nucleo.fotograma(d.s, velocidad, gesto, tema, cuenta, ids, hojas, ranuras, piezas);
        int nh = cuenta[0], np = cuenta[1];
        for (int i = 0; i < nh; i++) {
            float x = hojas[i * 4], y = hojas[i * 4 + 1];
            c.drawRect(x, y, x + hojas[i * 4 + 2], y + hojas[i * 4 + 3], papel);
        }
        Object[] tabla = d.tabla;
        for (int i = 0; i < np; i++) {
            int r = ranuras[i];
            boolean nitida = r >= 0;
            Bitmap b = (Bitmap) tabla[nitida ? r : ~r];
            if (b == null || b.isRecycled()) continue;
            int o = i * 8, bw = b.getWidth(), bh = b.getHeight();
            origen.set(Math.round(piezas[o + 4] * bw), Math.round(piezas[o + 5] * bh),
                    Math.round(piezas[o + 6] * bw), Math.round(piezas[o + 7] * bh));
            destino.set(piezas[o], piezas[o + 1], piezas[o] + piezas[o + 2], piezas[o + 1] + piezas[o + 3]);
            c.drawBitmap(b, origen, destino, nitida ? pintaJusta : pintaEstirada);
        }
        for (int i = 0; i < nh; i++) {
            float x = hojas[i * 4], y = hojas[i * 4 + 1];
            c.drawRect(x, y, x + hojas[i * 4 + 2], y + hojas[i * 4 + 3], borde);
        }
        if (Math.abs(velocidad) < 6000) textos.pedir(ids, nh, Nucleo.pagina(d.s));
        for (int i = 0; i < nh; i++) dibujarCampos(c, ids[i]);
        for (int i = 0; i < nh; i++) pintor.dibujar(c, d.s, ids[i], notas, trazoEnCurso, colorLapiz, Nota.GROSOR, tema, papel.getColor());
        if (hallazgos != null) for (int i = 0; i < nh; i++) dibujarHallazgos(c, ids[i]);
        dibujarSeleccion(c);
        if (!pasoPedido) velocidad = 0;
        if (siguiente != null) {
            boolean ya = Nucleo.calentar(siguiente.s, d.s, tema);
            ya &= textosSiguiente.pedir(ids, nh, Nucleo.pagina(d.s));
            if (ya) post(relevo);
        }
    }

    /* ==================== Relevo ==================== */

    private Documento siguiente;
    private Textos textosSiguiente;
    private Runnable alRelevar;
    private final Runnable relevo = this::acabarRelevo;

    /** Cambia el documento por otra versión suya en cuanto esa tenga dibujado lo que se está viendo. */
    void relevar(Documento d, Textos t, Runnable hecho) {
        siguiente = d;
        textosSiguiente = t;
        alRelevar = hecho;
        t.alLlegar(p -> invalidate());
        postDelayed(relevo, 2500); /* con la pantalla apagada no se dibuja */
        invalidate();
    }

    /** Si hay un relevo a medias, lo hace ya. */
    void acabarRelevo() {
        removeCallbacks(relevo);
        if (siguiente == null) return;
        Documento d = siguiente;
        siguiente = null;
        quitarSeleccion();
        boolean sitio = listo() && Nucleo.relevar(d.s, doc.s);
        doc = d;
        textos = textosSiguiente;
        textosSiguiente = null;
        hallazgos = null;
        if (!sitio) { /* sin memoria para conservarlo: por el principio */
            conVentana = false;
            columnas = 0;
            ventana();
            if (oyente != null) oyente.alCambiarTamano();
        }
        accesibilidad.reiniciar();
        Runnable r = alRelevar;
        alRelevar = null;
        r.run();
        movido();
    }

    /* ==================== Formularios ==================== */

    /** Lo rellenado, que se enseña encima de la página hasta que se guarda. */
    Formulario formulario;
    private Formulario.Campo editado;
    private final RectF cajaCampo = new RectF();
    private final Paint pintaCampo = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final android.text.TextPaint letra = new android.text.TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG | Paint.LINEAR_TEXT_FLAG);
    /** Se compone a ocho unidades por punto: con cuerpos de diez, el redondeo de las letras se notaría. */
    private static final float FINURA = 8;

    /** El que se está escribiendo, o null. */
    void editar(Formulario.Campo c) {
        editado = c;
        invalidate();
    }

    void cajaDe(Formulario.Campo c, RectF r) { cajaDe(c, c.pagina, r); }

    private void cajaDe(Caja c, int pagina, RectF r) {
        Nucleo.aPantalla(doc.s, pagina, c.x0, c.y0, r2);
        float x = (float) r2[0], y = (float) r2[1];
        Nucleo.aPantalla(doc.s, pagina, c.x1, c.y1, r2);
        r.set(x, y, (float) r2[0], (float) r2[1]);
        r.sort();
    }

    private void dibujarCampos(Canvas c, int pagina) {
        Textos.Pagina p = textos.pagina(pagina);
        if (p == null) return;
        /* un adjunto puede no traer dibujo: se marca como un campo, que también se toca */
        for (Textos.Enlace e : p.enlaces) if (e.adjunto != null) {
            cajaDe(e, pagina, cajaCampo);
            tenue(c);
        }
        if (formulario == null || !doc.guardable) return;
        for (Formulario.Campo k : p.campos) {
            if (!k.rellenable()) continue;
            cajaDe(k, cajaCampo);
            if (!cajaCampo.intersects(0, 0, getWidth(), getHeight())) continue;
            if (formulario.distinto(k)) dibujarCambio(c, k);
            tenue(c);
            if (editado == null || editado.pagina != k.pagina || editado.id != k.id) continue;
            pintaCampo.setStyle(Paint.Style.STROKE);
            pintaCampo.setStrokeWidth(2 * dp);
            pintaCampo.setColor(tirador.getColor());
            c.drawRect(cajaCampo, pintaCampo);
        }
    }

    private void tenue(Canvas c) {
        pintaCampo.setStyle(Paint.Style.FILL);
        pintaCampo.setColor((tirador.getColor() & 0xffffff) | 0x18000000);
        c.drawRect(cajaCampo, pintaCampo);
    }

    private void dibujarCambio(Canvas c, Formulario.Campo k) {
        boolean texto = !k.marcable();
        float w = texto ? Letra.ancho(k) : k.x1 - k.x0, h = texto ? Letra.alto(k) : k.y1 - k.y0;
        c.save();
        c.translate(cajaCampo.centerX(), cajaCampo.centerY());
        float z = (float) Nucleo.zoomActual(doc.s);
        c.scale(z, z);
        c.rotate(giro + k.giro);
        c.translate(-w / 2, -h / 2);
        if (texto) {
            c.clipRect(k.borde, k.borde, w - k.borde, h - k.borde); /* el marco ya está en la página */
            c.drawColor(papel.getColor());
            dibujarTexto(c, k, w);
        } else {
            dibujarMarca(c, k, w, h);
        }
        c.restore();
    }

    private void dibujarTexto(Canvas c, Formulario.Campo k, float w) {
        Formulario.Cambio q = formulario.cambio(k);
        if (q.dibujo == null) q.dibujo = k.componer(q.valor);
        Letra l = q.dibujo;
        if (l.elegida >= 0) {
            pintaCampo.setStyle(Paint.Style.FILL);
            pintaCampo.setColor(Formato.enTema(0x99c1da, tema));
            c.drawRect(k.borde, l.elegida, w - k.borde, l.elegida + l.paso, pintaCampo);
        }
        letra.setColor(Formato.enTema(k.color, tema));
        letra.setTypeface(k.fija ? android.graphics.Typeface.MONOSPACE : android.graphics.Typeface.SANS_SERIF);
        letra.setTextSize(l.cuerpo * FINURA);
        for (Letra.Renglon r : l.renglones) {
            if (r.s.isEmpty()) continue;
            c.save();
            c.translate(r.x, r.base);
            c.scale(1 / FINURA, 1 / FINURA);
            letra.setTextScaleX(1);
            float a = letra.measureText(r.s);
            if (a > 0) letra.setTextScaleX(r.ancho * FINURA / a); /* con el ancho que tendrá al guardar */
            c.drawText(r.s, 0, 0, letra);
            c.restore();
        }
    }

    private void dibujarMarca(Canvas c, Formulario.Campo k, float w, float h) {
        float m = Math.min(w, h) * 0.16f, l = Math.min(w, h) - 2 * m, x = (w - l) / 2, y = (h - l) / 2;
        int tinta = Formato.enTema(0, tema);
        boolean si = formulario.marcado(k);
        pintaCampo.setStyle(Paint.Style.FILL);
        pintaCampo.setColor(papel.getColor());
        if (k.tipo == Formulario.RADIO) {
            c.drawCircle(w / 2, h / 2, l / 2, pintaCampo);
            pintaCampo.setColor(tinta);
            if (si) c.drawCircle(w / 2, h / 2, l * 0.32f, pintaCampo);
            return;
        }
        c.drawRect(x, y, x + l, y + l, pintaCampo);
        if (!si) return;
        pintaCampo.setColor(tinta);
        pintaCampo.setStyle(Paint.Style.STROKE);
        pintaCampo.setStrokeWidth(l * 0.14f);
        pintaCampo.setStrokeCap(Paint.Cap.ROUND);
        c.drawLine(x + l * 0.12f, y + l * 0.55f, x + l * 0.4f, y + l * 0.83f, pintaCampo);
        c.drawLine(x + l * 0.4f, y + l * 0.83f, x + l * 0.88f, y + l * 0.2f, pintaCampo);
    }

    private Formulario.Campo campoEn(float x, float y, float margen) {
        int p = formulario == null || !listo() ? -1 : Nucleo.aPagina(doc.s, x, y, p2);
        return p < 0 ? null : textos.campo(p, p2[0], p2[1], (float) (margen / Nucleo.zoomActual(doc.s)));
    }

    void pulsar(Formulario.Campo c) {
        playSoundEffect(android.view.SoundEffectConstants.CLICK);
        if (oyente != null) oyente.alPulsarCampo(c);
    }

    /** Mueve lo justo para que el campo quede entre esas dos alturas. */
    void asomar(Formulario.Campo c, int arriba, int abajo) {
        if (!listo()) return;
        cajaDe(c, cajaCampo);
        if (cajaCampo.right > getWidth() || cajaCampo.left < 0) {
            Nucleo.desplazar(doc.s, cajaCampo.left - 24 * dp, 0, r2);
            movido();
        }
        float aire = 16 * dp;
        if (cajaCampo.top >= arriba + aire && cajaCampo.bottom <= abajo - aire) return;
        desplazarSuave(cajaCampo.top - arriba - Math.max(aire, (abajo - arriba - cajaCampo.height()) / 2));
    }

    /* ==================== Anotaciones ==================== */

    static final int LEER = 0, LAPIZ = 1, NOTA = 2;
    /** Las que se han tocado y aún no están guardadas como se ven. */
    Anotaciones notas = new Anotaciones();
    private final DibujoNotas pintor = new DibujoNotas();
    private int mano = LEER, colorLapiz;
    private Trazo trazoEnCurso;
    private int dedo;
    private boolean borra, conLapiz;
    private final android.graphics.Matrix aLaPagina = new android.graphics.Matrix();

    /** Lo que hace el dedo sobre la página: leer, dibujar o elegir dónde va una nota. */
    void setMano(int m, int color) {
        if (m != LEER) {
            parar();
            quitarSeleccion();
        }
        mano = m;
        colorLapiz = color;
        trazoEnCurso = null;
        notas.acabarDibujo();
        invalidate();
    }

    private Anotaciones.Ficha notaEn(float x, float y, float margen) {
        int p = Nucleo.aPagina(doc.s, x, y, p2);
        Textos.Pagina t = p < 0 ? null : textos.pagina(p);
        return t == null ? null : notas.en(p, t.notas, doc.guardable, p2[0], p2[1], (float) (margen / Nucleo.zoomActual(doc.s)));
    }

    private boolean pulsarNota(float x, float y, float margen) {
        Anotaciones.Ficha f = notaEn(x, y, margen);
        if (f == null || oyente == null) return false;
        playSoundEffect(android.view.SoundEffectConstants.CLICK);
        oyente.alPulsarNota(f);
        return true;
    }

    void pulsar(Nota n) {
        if (oyente == null) return;
        for (Anotaciones.Ficha f : notas.fichas) {
            if (f.ahora == n) {
                oyente.alPulsarNota(f);
                return;
            }
        }
        oyente.alPulsarNota(notas.ficha(n));
    }

    private boolean ponerNota(float x, float y) {
        int p = Nucleo.aPagina(doc.s, x, y, p2);
        if (p >= 0 && oyente != null) oyente.alPonerNota(p, p2[0], p2[1]);
        return true;
    }

    /**
     * Con el modo de dibujar, un dedo dibuja y dos mueven la página; en cuanto se usa un lápiz, dibuja solo él, y con su
     * goma o su botón, borra. false: el gesto es de los de siempre.
     */
    private boolean aMano(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) {
            int t = e.getToolType(0);
            boolean lapiz = t == MotionEvent.TOOL_TYPE_STYLUS || t == MotionEvent.TOOL_TYPE_ERASER;
            conLapiz |= lapiz;
            trazoEnCurso = null;
            int p = Nucleo.aPagina(doc.s, e.getX(), e.getY(), p2);
            if (p < 0 || (conLapiz && t == MotionEvent.TOOL_TYPE_FINGER) || (e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0) return false;
            parar();
            requestFocus();
            requestUnbufferedDispatch(e);
            getParent().requestDisallowInterceptTouchEvent(true);
            borra = t == MotionEvent.TOOL_TYPE_ERASER || (lapiz && (e.getButtonState() & MotionEvent.BUTTON_STYLUS_PRIMARY) != 0);
            dedo = e.getPointerId(0);
            android.graphics.Matrix m = new android.graphics.Matrix();
            pintor.matriz(doc.s, p, m);
            m.invert(aLaPagina);
            Nucleo.tamano(doc.s, p, c4);
            trazoEnCurso = new Trazo(p, (float) (2.5 * dp / Nucleo.zoomActual(doc.s)), c4[0], c4[1]);
            punto(e.getX(), e.getY());
            return true;
        }
        if (trazoEnCurso == null) return false;
        int i = e.findPointerIndex(dedo);
        if (a == MotionEvent.ACTION_POINTER_DOWN && !conLapiz && trazoEnCurso.lejos() * Nucleo.zoomActual(doc.s) < 24 * dp) {
            trazoEnCurso = null; /* era el primer dedo de un pellizco */
            invalidate();
            return false;
        }
        if (a == MotionEvent.ACTION_CANCEL || i < 0) {
            trazoEnCurso = null;
        } else if (a == MotionEvent.ACTION_MOVE) {
            for (int h = 0; h < e.getHistorySize(); h++) punto(e.getHistoricalX(i, h), e.getHistoricalY(i, h));
            punto(e.getX(i), e.getY(i));
        } else if (a == MotionEvent.ACTION_UP || (a == MotionEvent.ACTION_POINTER_UP && e.getActionIndex() == i)) {
            punto(e.getX(i), e.getY(i));
            Trazo t = trazoEnCurso;
            trazoEnCurso = null;
            sobra = a != MotionEvent.ACTION_UP;
            if (!borra) {
                notas.trazar(t.pagina, colorLapiz, Nota.GROSOR, t.acabar());
                if (oyente != null) oyente.alCambiarNotas();
            }
        }
        invalidate();
        return true;
    }

    private boolean sobra; /* se levantó el que dibujaba y queda otro apoyado, que ya no hace nada */

    private void punto(float x, float y) {
        p2[0] = x;
        p2[1] = y;
        aLaPagina.mapPoints(p2);
        if (!borra) {
            trazoEnCurso.punto(p2[0], p2[1]);
            return;
        }
        Textos.Pagina t = textos.pagina(trazoEnCurso.pagina);
        Anotaciones.Ficha f = t == null ? null : notas.en(t.n, t.notas, true, p2[0], p2[1], (float) (6 * dp / Nucleo.zoomActual(doc.s)));
        if (f == null || f.ahora.clase != Nota.TRAZO || f.ahora.puntos == null) return;
        notas.borrar(f);
        if (oyente != null) oyente.alCambiarNotas();
    }

    /* ==================== Búsqueda y selección ==================== */

    private final int[] deLaPagina = new int[3 * 512];

    private void dibujarHallazgos(Canvas c, int pagina) {
        long t = textos.texto(pagina);
        int m = t == 0 ? 0 : hallazgos.dePagina(pagina, deLaPagina);
        for (int i = 0; i < m; i++) {
            int desde = deLaPagina[i * 3 + 1];
            marca.setColor(hallazgos.actual(pagina, desde) ? colorActual : colorHallazgo);
            int n = Nucleo.cajasPantalla(doc.s, t, pagina, desde, deLaPagina[i * 3 + 2], cuads);
            for (int k = 0; k < n; k++) cuadrilatero(c, k * 8, 1.5f * dp);
        }
    }

    private void cuadrilatero(Canvas c, int o, float margen) {
        float[] q = cuads;
        if (Math.abs(q[o + 1] - q[o + 3]) < 0.5f && Math.abs(q[o] - q[o + 6]) < 0.5f) {
            c.drawRoundRect(Math.min(q[o], q[o + 4]) - margen, Math.min(q[o + 1], q[o + 5]) - margen,
                    Math.max(q[o], q[o + 4]) + margen, Math.max(q[o + 1], q[o + 5]) + margen, 2 * dp, 2 * dp, marca);
            return;
        }
        trazo.rewind();
        trazo.moveTo(q[o], q[o + 1]);
        trazo.lineTo(q[o + 2], q[o + 3]);
        trazo.lineTo(q[o + 4], q[o + 5]);
        trazo.lineTo(q[o + 6], q[o + 7]);
        trazo.close();
        c.drawPath(trazo, marca);
    }

    private void dibujarSeleccion(Canvas c) {
        tiradoresALaVista = false;
        if (!seleccion.hay()) return;
        long t = textos.texto(seleccion.pagina);
        if (t == 0) return;
        int n = Nucleo.cajasPantalla(doc.s, t, seleccion.pagina, seleccion.desde, seleccion.hasta, cuads);
        if (n == 0) return;
        marca.setColor(colorSeleccion);
        for (int k = 0; k < n; k++) cuadrilatero(c, k * 8, 0);
        int u = (n - 1) * 8;
        tiradores[0] = cuads[6];
        tiradores[1] = cuads[7];
        tiradores[2] = cuads[u + 4];
        tiradores[3] = cuads[u + 5];
        tiradoresALaVista = true;
        if (manejo == M_RATON) return;
        float r = 10 * dp;
        for (int k = 0; k < 2; k++) {
            /* gota: un círculo con la esquina que toca el texto en ángulo recto */
            float x = tiradores[k * 2], y = tiradores[k * 2 + 1], cx = k == 0 ? x - r : x + r;
            c.drawCircle(cx, y + r, r, tirador);
            c.drawRect(k == 0 ? x - r : x, y, k == 0 ? x : x + r, y + r, tirador);
        }
    }

    @Override public void draw(Canvas c) {
        super.draw(c);
        boolean sigue = false;
        int w = getWidth(), h = getHeight();
        if (!arriba.isFinished()) sigue |= arriba.draw(c);
        if (!abajo.isFinished()) {
            int n = c.save();
            c.rotate(180, w / 2f, h / 2f);
            sigue |= abajo.draw(c);
            c.restoreToCount(n);
        }
        if (!izquierda.isFinished()) {
            int n = c.save();
            c.rotate(270);
            c.translate(-h, 0);
            sigue |= izquierda.draw(c);
            c.restoreToCount(n);
        }
        if (!derecha.isFinished()) {
            int n = c.save();
            c.rotate(90);
            c.translate(0, -w);
            sigue |= derecha.draw(c);
            c.restoreToCount(n);
        }
        if (sigue) postInvalidateOnAnimation();
    }

    /* ==================== Animación ==================== */

    private final Runnable paso = this::paso;

    /** En la fase de animación del fotograma siguiente, para que barras, tirador y página se muevan a la vez. */
    private void pedirPaso() {
        if (pasoPedido) return;
        pasoPedido = true;
        postOnAnimation(paso);
    }

    private void paso() {
        pasoPedido = false;
        if (!listo()) return;
        long ahora = AnimationUtils.currentAnimationTimeMillis();
        if (ultimoPaso != 0 && ahora > ultimoPaso) velocidad = movidoDesdePaso * 1000 / (ahora - ultimoPaso);
        movidoDesdePaso = 0;
        ultimoPaso = ahora;
        boolean sigue = false;
        if (anima == INERCIA) sigue = pasoInercia();
        else if (anima == ZOOM) sigue = pasoZoom(ahora);
        else if (anima == LADO) sigue = pasoLado(ahora);
        else if (anima == DESPLAZA) sigue = pasoDesplaza(ahora);
        if (manejo != M_NADA) sigue |= pasoBorde();
        if (sigue || arrastrando) {
            pedirPaso();
        } else {
            ultimoPaso = 0;
            velocidad = 0;
        }
        frecuencia(sigue ? velocidad : 0, sigue || arrastrando);
        movido();
    }

    /** Pide 120 Hz mientras hay movimiento y deja bajar la pantalla cuando no. */
    private void frecuencia(double v, boolean movimiento) {
        if (Build.VERSION.SDK_INT < 35) return;
        float f = movimiento ? REQUESTED_FRAME_RATE_CATEGORY_HIGH : REQUESTED_FRAME_RATE_CATEGORY_NO_PREFERENCE;
        if (f != frecuencia) {
            frecuencia = f;
            setRequestedFrameRate(f);
        }
        if (movimiento) setFrameContentVelocity((float) Math.abs(v));
    }

    void parar() {
        inercia.forceFinished(true);
        if (anima == ZOOM) acabarZoom();
        if (anima == LADO) {
            lado = 0;
            if (doc != null) Nucleo.lado(doc.s, 0);
        }
        mov.parar();
        anima = NADA;
    }

    private boolean pasoInercia() {
        if (!inercia.computeScrollOffset()) {
            anima = NADA;
            return false;
        }
        int x = inercia.getCurrX(), y = inercia.getCurrY();
        double dx = x - inerciaX, dy = y - inerciaY;
        inerciaX = x;
        inerciaY = y;
        Nucleo.desplazar(doc.s, dx, dy, r2);
        movidoDesdePaso += dy - r2[1];
        int v = (int) inercia.getCurrVelocity();
        boolean topeY = Math.abs(r2[1]) > 0.5, topeX = Math.abs(r2[0]) > 0.5;
        if (topeY && hayRecorridoY()) absorber(r2[1] < 0 ? arriba : abajo, v);
        if (topeX && hayRecorridoX()) absorber(r2[0] < 0 ? izquierda : derecha, v);
        if ((topeY || dy == 0) && (topeX || dx == 0) && (topeX || topeY)) {
            inercia.forceFinished(true);
            anima = NADA;
            return false;
        }
        return true;
    }

    private static void absorber(EdgeEffect e, int v) {
        if (e.isFinished()) e.onAbsorb(v);
    }

    private boolean hayRecorridoY() {
        Nucleo.recorrido(doc.s, r4);
        return modo == Nucleo.PAGINA || r4[1] > 0;
    }

    private boolean hayRecorridoX() {
        Nucleo.recorrido(doc.s, r4);
        return r4[3] > 0;
    }

    private void lanzar(float vx, float vy) {
        inercia.forceFinished(true);
        inerciaX = inerciaY = 0;
        final int m = 1 << 30;
        inercia.fling(0, 0, Math.round(vx), Math.round(vy), -m, m, -m, m);
        anima = INERCIA;
        pedirPaso();
    }

    /** Desplaza con suavidad (teclado, rueda, accesibilidad). */
    void desplazarSuave(double dy) {
        if (!listo()) return;
        double falta = 0;
        if (anima == DESPLAZA) falta = zoomFinal - hecho; /* se suma a lo que quedaba */
        else parar();
        hecho = 0;
        zoomFinal = falta + dy;
        mov.empezar(0, zoomFinal, AnimationUtils.currentAnimationTimeMillis(), 220);
        anima = DESPLAZA;
        pedirPaso();
    }

    private boolean pasoDesplaza(long ahora) {
        double v = mov.valor(ahora), d = v - hecho;
        hecho = v;
        Nucleo.desplazar(doc.s, 0, d, r2);
        movidoDesdePaso += d - r2[1];
        if (!mov.activo() || Math.abs(r2[1]) > 0.5) {
            anima = NADA;
            return false;
        }
        return true;
    }

    private void animarZoom(double z, double fx, double fy, int ajuste) {
        parar();
        zoomFinal = z;
        focoX = fx;
        focoY = fy;
        ajusteFinal = ajuste;
        double de = Nucleo.zoomActual(doc.s);
        mov.empezar(Math.log(de), Math.log(z), AnimationUtils.currentAnimationTimeMillis(), 280);
        anima = ZOOM;
        pedirPaso();
    }

    private boolean pasoZoom(long ahora) {
        double z = Math.exp(mov.valor(ahora));
        if (!mov.activo()) {
            acabarZoom();
            anima = NADA;
            return false;
        }
        Nucleo.zoom(doc.s, z, focoX, focoY);
        return true;
    }

    private void acabarZoom() {
        Nucleo.zoom(doc.s, zoomFinal, focoX, focoY);
        if (ajusteFinal != Nucleo.LIBRE) Nucleo.ajustar(doc.s, ajusteFinal);
        ajusteFinal = Nucleo.LIBRE;
    }

    private void animarLado(double a) {
        parar();
        mov.empezar(lado = a, 0, AnimationUtils.currentAnimationTimeMillis(), 260);
        Nucleo.lado(doc.s, lado);
        anima = LADO;
        pedirPaso();
    }

    private boolean pasoLado(long ahora) {
        lado = mov.valor(ahora);
        if (!mov.activo()) {
            lado = 0;
            anima = NADA;
        }
        Nucleo.lado(doc.s, lado);
        return anima == LADO;
    }

    /** Pasa de página en modo página, con la animación siguiendo desde donde estuviera el arrastre. */
    boolean pasarPagina(int pasos) {
        if (!listo()) return false;
        int p = Nucleo.vecina(doc.s, pasos);
        if (p < 0) return false;
        double l = lado;
        parar();
        quitarSeleccion();
        Nucleo.irPagina(doc.s, p);
        if (modo == Nucleo.PAGINA) animarLado(l + Integer.signum(pasos) * (double) getWidth());
        else movido();
        return true;
    }

    void irPagina(int p) {
        if (!listo()) return;
        parar();
        lado = 0;
        Nucleo.irPagina(doc.s, p);
        movido();
    }

    void ir(int pagina, float x, float y, float zoom) {
        if (!listo() || pagina < 0) return;
        parar();
        int de = Nucleo.pagina(doc.s);
        Nucleo.ir(doc.s, pagina, x, y, zoom);
        if (oyente != null) oyente.alSaltar(de);
        movido();
    }

    boolean volver() {
        if (!listo()) return false;
        parar();
        boolean r = Nucleo.atras(doc.s);
        movido();
        return r;
    }

    void ponerRecorrido(double pos) {
        if (!listo()) return;
        parar();
        Nucleo.recorrido(doc.s, r4);
        double antes = r4[0];
        Nucleo.ponerRecorrido(doc.s, pos);
        /* en un salto así no compensa adelantar páginas; la velocidad se lo dice al núcleo */
        movidoDesdePaso += pos - antes;
        pedirPaso();
        movido();
    }

    /* ==================== Zoom ==================== */

    void zoomPor(double k, float x, float y) {
        if (!listo()) return;
        double z = Nucleo.zoomActual(doc.s) * k, min = Nucleo.zoomAjuste(doc.s, Nucleo.AJUSTE_PAGINA) * 0.5;
        Nucleo.zoom(doc.s, Math.max(min, Math.min(z, 24 * dp)), x, y);
    }

    void zoomSuave(double k) {
        if (!listo()) return;
        double z = Nucleo.zoomActual(doc.s) * k, min = Nucleo.zoomAjuste(doc.s, Nucleo.AJUSTE_PAGINA) * 0.5;
        animarZoom(Math.max(min, Math.min(z, 24 * dp)), getWidth() / 2.0, getHeight() / 2.0, Nucleo.LIBRE);
    }

    private int ajusteBase() {
        return modo == Nucleo.PAGINA ? Nucleo.AJUSTE_PAGINA : Nucleo.AJUSTE_ANCHO;
    }

    void ajustarSuave() {
        if (!listo()) return;
        animarZoom(Nucleo.zoomAjuste(doc.s, ajusteBase()), getWidth() / 2.0, getHeight() / 3.0, ajusteBase());
    }

    /** Doble toque: la columna de texto que hay debajo, a lo ancho; si ya está ampliado, vuelve al ajuste. */
    private void dobleToque(float x, float y) {
        double z = Nucleo.zoomActual(doc.s), base = Nucleo.zoomAjuste(doc.s, ajusteBase());
        if (z > base * 1.05 || z < base * 0.95) {
            animarZoom(base, x, y, ajusteBase());
            return;
        }
        int p = Nucleo.aPagina(doc.s, x, y, p2);
        double meta = base * 2.5, fx = x;
        long t = p >= 0 ? textos.texto(p) : 0;
        if (t != 0 && Nucleo.columna(t, p2[0], p2[1], c4) && giro == 0) {
            double ancho = Math.max(1, c4[2] - c4[0]);
            double k = (getWidth() - 32 * dp) / ancho;
            /* si la columna ya casi ocupa el ancho, ampliarla no aportaría nada: se amplía al doble donde se toca */
            if (k > z * 1.25) {
                meta = Math.min(k, base * 4);
                Nucleo.aPantalla(doc.s, p, (c4[0] + c4[2]) / 2, p2[1], r2);
                fx = Movimiento.foco(r2[0], getWidth() / 2.0, meta / z);
            }
        }
        animarZoom(meta, fx, y, Nucleo.LIBRE);
    }

    /* ==================== Dedos ==================== */

    private final class Gestos extends GestureDetector.SimpleOnGestureListener {
        @Override public boolean onDown(MotionEvent e) { return true; }

        @Override public boolean onSingleTapUp(MotionEvent e) {
            if (e.isFromSource(InputDevice.SOURCE_MOUSE)) return false;
            if (seleccion.hay() || mano != LEER) return false;
            Formulario.Campo k = campoEn(e.getX(), e.getY(), 10 * dp);
            if (k != null) {
                pulsar(k);
                return enlacePulsado = true;
            }
            Textos.Enlace en = enlaceEn(e.getX(), e.getY(), 6 * dp);
            if (en == null) return false;
            playSoundEffect(android.view.SoundEffectConstants.CLICK);
            if (oyente != null) oyente.alPulsarEnlace(en);
            enlacePulsado = true;
            return true;
        }

        @Override public boolean onSingleTapConfirmed(MotionEvent e) {
            if (enlacePulsado) return enlacePulsado = false;
            if (mano != LEER) return mano != NOTA || ponerNota(e.getX(), e.getY());
            if (seleccion.hay()) {
                quitarSeleccion();
                return true;
            }
            if (pulsarNota(e.getX(), e.getY(), 6 * dp)) return true; /* aquí y no al levantar: así se puede ampliar sobre un resaltado */
            /* en modo página, los bordes pasan página */
            if (modo == Nucleo.PAGINA && !hayRecorridoX()) {
                float b = getWidth() * 0.18f;
                if (e.getX() < b && pasarPagina(-1)) return true;
                if (e.getX() > getWidth() - b && pasarPagina(1)) return true;
            }
            if (oyente != null) oyente.alTocar();
            return true;
        }

        @Override public boolean onDoubleTapEvent(MotionEvent e) {
            /* doble toque y arrastrar: zoom con un dedo */
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    enlacePulsado = false;
                    rapidoX0 = e.getX();
                    rapidoY0 = rapidoY = e.getY();
                    zoomRapido = false;
                    return true;
                case MotionEvent.ACTION_MOVE:
                    if (pinza.activa()) return false;
                    if (!zoomRapido && Math.abs(e.getY() - rapidoY0) > holgura) {
                        zoomRapido = true;
                        rapidoY = e.getY();
                        parar();
                    }
                    if (zoomRapido) {
                        zoomPor(Math.exp((e.getY() - rapidoY) / (130 * dp)), rapidoX0, rapidoY0);
                        rapidoY = e.getY();
                        pedirPaso();
                    }
                    return true;
                case MotionEvent.ACTION_UP:
                    if (zoomRapido) {
                        zoomRapido = false;
                        movido();
                    } else if (!pinza.activa()) {
                        dobleToque(e.getX(), e.getY());
                    }
                    return true;
                default:
                    return false;
            }
        }

        @Override public void onLongPress(MotionEvent e) {
            if (mano != LEER || pinza.activa() || zoomRapido || arrastrando || e.isFromSource(InputDevice.SOURCE_MOUSE)) return;
            seleccionarEn(e.getX(), e.getY());
        }

        @Override public boolean onScroll(MotionEvent a, MotionEvent b, float dx, float dy) {
            if (pinza.activa() || zoomRapido || manejo != M_NADA) return false;
            if (!arrastrando) {
                arrastrando = true;
                eje = Math.abs(dy) > 1.7f * Math.abs(dx) ? 1 : Math.abs(dx) > 1.7f * Math.abs(dy) ? 2 : 3;
                /* el primer movimiento trae la holgura entera: aplicarlo daría un salto */
                float largo = (float) Math.hypot(dx, dy), sobra = Math.max(0, largo - holgura) / Math.max(1, largo);
                dx *= sobra;
                dy *= sobra;
                getParent().requestDisallowInterceptTouchEvent(true);
                if (oyente != null) oyente.alEmpezarArrastre();
            }
            if (eje == 1) dx = 0;
            else if (eje == 2) dy = 0;
            arrastrar(dx, dy, b.getX(), b.getY());
            return true;
        }

        @Override public boolean onFling(MotionEvent a, MotionEvent b, float vx, float vy) {
            if (manejo != M_NADA || zoomRapido || lado != 0) {
                velocidadLado = vx;
                return false;
            }
            if (eje == 1) vx = 0;
            else if (eje == 2) vy = 0;
            if (modo == Nucleo.PAGINA && Math.abs(vx) > Math.abs(vy)) velocidadLado = vx;
            if (Math.abs(vx) < velMinima) vx = 0;
            if (Math.abs(vy) < velMinima) vy = 0;
            if (vx == 0 && vy == 0) return false;
            lanzar(-vx, -vy);
            return true;
        }
    }

    private boolean enlacePulsado;
    private long ultimoClic;
    private int clics;
    private float velocidadLado;

    /** El contenido sigue al dedo; lo que no se puede mover estira el borde o empieza a pasar página. */
    private void arrastrar(float dx, float dy, float x, float y) {
        if (anima != NADA) parar();
        if (modo == Nucleo.PAGINA && lado != 0) { /* lo primero, deshacer el paso de página empezado */
            double nuevo = lado - dx;
            if (nuevo * lado < 0) {
                dx = (float) -nuevo;
                nuevo = 0;
            } else {
                dx = 0;
            }
            Nucleo.lado(doc.s, lado = nuevo);
        }
        /* si el borde está estirado, lo primero es aflojarlo */
        float w = getWidth(), h = getHeight();
        dy += aflojar(arriba, dy > 0 ? -dy / h : 0, x / w) * h;
        dy -= aflojar(abajo, dy < 0 ? dy / h : 0, 1 - x / w) * h;
        Nucleo.desplazar(doc.s, dx, dy, r2);
        double ry = r2[1], rx = r2[0];
        movidoDesdePaso += dy - ry;
        if (Math.abs(ry) > 0.01 && eje != 2 && hayRecorridoY()) {
            if (ry < 0) tirar(arriba, (float) -ry / h, x / w);
            else tirar(abajo, (float) ry / h, 1 - x / w);
        }
        if (Math.abs(rx) > 0.01) {
            if (modo == Nucleo.PAGINA) {
                if (Nucleo.vecina(doc.s, rx > 0 ? 1 : -1) >= 0) {
                    Nucleo.lado(doc.s, lado -= rx);
                } else if (rx < 0) {
                    tirar(izquierda, (float) -rx / w, 1 - y / h);
                } else {
                    tirar(derecha, (float) rx / w, y / h);
                }
            } else if (hayRecorridoX()) {
                if (rx < 0) tirar(izquierda, (float) -rx / w, 1 - y / h);
                else tirar(derecha, (float) rx / w, y / h);
            }
        }
        pedirPaso();
    }

    private static void tirar(EdgeEffect e, float d, float donde) {
        if (Build.VERSION.SDK_INT >= 31) e.onPullDistance(d, donde);
        else e.onPull(d, donde);
    }

    /** Devuelve cuánto del movimiento (en fracción, negativo) se ha gastado en aflojar el borde. */
    private static float aflojar(EdgeEffect e, float d, float donde) {
        if (d == 0 || Build.VERSION.SDK_INT < 31 || e.getDistance() == 0) return 0;
        return e.onPullDistance(d, donde);
    }

    private void soltarBordes() {
        arriba.onRelease();
        abajo.onRelease();
        izquierda.onRelease();
        derecha.onRelease();
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (!listo()) return false;
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_DOWN) sobra = false;
        if (sobra || (mano == LAPIZ && aMano(e))) return true;
        if (mano == LEER && e.isFromSource(InputDevice.SOURCE_MOUSE) && raton(e)) return true;
        if (a == MotionEvent.ACTION_DOWN) {
            requestFocus();
            if (anima != NADA && anima != ZOOM) {
                parar();
                movido();
            }
            velocidadLado = 0;
            eje = 0;
            arrastrando = false;
            enlacePulsado = false;
            if (tocaTirador(e.getX(), e.getY())) return true;
        }
        if (manejo != M_NADA) {
            manejar(e, a);
            if (manejo == M_PALABRAS) gestos.onTouchEvent(e);
            if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) acabarManejo();
            return true;
        }
        if (e.getPointerCount() >= 2 || pinza.activa()) pellizco(e, a);
        gestos.onTouchEvent(e);
        if (a == MotionEvent.ACTION_UP || a == MotionEvent.ACTION_CANCEL) {
            arrastrando = false;
            zoomRapido = false;
            soltarBordes();
            if (lado != 0 && anima != LADO) {
                boolean cancelado = a == MotionEvent.ACTION_CANCEL;
                int s = lado > 0 ? -1 : 1; /* hacia dónde se iba */
                boolean pasa = !cancelado && (Math.abs(velocidadLado) > 3 * velMinima ? velocidadLado * lado > 0
                        : Math.abs(lado) > getWidth() * 0.4);
                if (!pasa || !pasarPagina(s)) animarLado(lado);
            }
            invalidate();
        }
        return true;
    }

    private void pellizco(MotionEvent e, int a) {
        if (a == MotionEvent.ACTION_CANCEL || a == MotionEvent.ACTION_UP) {
            pinza.acabar();
            return;
        }
        int n = e.getPointerCount(), i = 0, j = 1;
        if (a == MotionEvent.ACTION_POINTER_UP) {
            if (n <= 2) {
                boolean ampliaba = pinza.ampliando();
                pinza.acabar();
                if (ampliaba) asentarZoom();
                return;
            }
            int q = e.getActionIndex();
            i = q == 0 ? 1 : 0;
            j = q <= 1 ? 2 : 1;
        }
        if (n < 2) return;
        float x0 = e.getX(i), y0 = e.getY(i), x1 = e.getX(j), y1 = e.getY(j);
        if (a == MotionEvent.ACTION_MOVE && pinza.activa()) {
            pinza.mover(x0, y0, x1, y1);
            if (pinza.factor != 1) zoomPor(pinza.factor, pinza.focoX, pinza.focoY);
            Nucleo.desplazar(doc.s, -pinza.dx, -pinza.dy, r2);
            pedirPaso();
        } else {
            if (lado != 0) Nucleo.lado(doc.s, lado = 0);
            if (!pinza.activa()) parar();
            pinza.reanudar(x0, y0, x1, y1);
        }
    }

    /** Al soltar cerca del ajuste, o por debajo de él, se queda en el ajuste. */
    private void asentarZoom() {
        double z = Nucleo.zoomActual(doc.s), base = Nucleo.zoomAjuste(doc.s, ajusteBase());
        double pagina = Nucleo.zoomAjuste(doc.s, Nucleo.AJUSTE_PAGINA);
        if (Math.abs(z / base - 1) < 0.06 || (z < base && z < pagina)) {
            animarZoom(base, pinza.focoX, pinza.focoY, ajusteBase());
        } else {
            movido();
        }
    }

    /* ==================== Selección ==================== */

    private void seleccionarEn(float x, float y) {
        int p = Nucleo.aPagina(doc.s, x, y, p2);
        if (p < 0) return;
        long t = textos.texto(p);
        if (t == 0) { /* aún no está: se pide y se selecciona al llegar, si el dedo sigue ahí */
            textos.pedir(p);
            return;
        }
        int i = Nucleo.textoCar(t, p2[0], p2[1], 14);
        if (i < 0) return;
        long w = Nucleo.textoPalabra(t, i);
        int a = (int) (w >> 32), b = (int) w;
        if (b <= a) return;
        seleccion.empezar(p, a, b);
        textos.fijar(p);
        manejo = M_PALABRAS;
        manejoX = x;
        manejoY = y;
        agarreX = agarreY = 0;
        performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        if (oyente != null) oyente.alSeleccionar(true);
        movido();
    }

    void seleccionarPagina() {
        int p = seleccion.hay() ? seleccion.pagina : Nucleo.pagina(doc.s);
        long t = textos.texto(p);
        if (t == 0 || Nucleo.textoN(t) == 0) return;
        seleccion.empezar(p, 0, Nucleo.textoN(t));
        textos.fijar(p);
        if (oyente != null) oyente.alSeleccionar(true);
        movido();
    }

    void quitarSeleccion() {
        if (!seleccion.hay()) return;
        seleccion.quitar();
        if (textos != null) textos.fijar(-1);
        if (oyente != null) oyente.alSeleccionar(false);
        invalidate();
    }

    String textoSeleccionado() {
        if (!seleccion.hay()) return "";
        long t = textos.texto(seleccion.pagina);
        String s = t == 0 ? null : Nucleo.cadena(Nucleo.textoUtf8(t, seleccion.desde, seleccion.hasta));
        return s == null ? "" : Formato.copiar(s);
    }

    /** Los renglones de lo seleccionado, para una marca; null si no los hay. */
    float[] cuadrosSeleccion() {
        long t = seleccion.hay() ? textos.texto(seleccion.pagina) : 0;
        float[] q = t == 0 ? null : Nucleo.textoCuadros(t, seleccion.desde, seleccion.hasta);
        return q == null || q.length == 0 ? null : q;
    }

    /** Caja de lo seleccionado en la ventana, con sitio para los tiradores. */
    boolean cajaSeleccion(Rect r) {
        long t = seleccion.hay() ? textos.texto(seleccion.pagina) : 0;
        if (t == 0) return false;
        int n = Nucleo.cajasPantalla(doc.s, t, seleccion.pagina, seleccion.desde, seleccion.hasta, cuads);
        if (n == 0) return false;
        float x0 = Float.MAX_VALUE, y0 = x0, x1 = -x0, y1 = -x0;
        for (int i = 0; i < n * 8; i += 2) {
            x0 = Math.min(x0, cuads[i]);
            x1 = Math.max(x1, cuads[i]);
            y0 = Math.min(y0, cuads[i + 1]);
            y1 = Math.max(y1, cuads[i + 1]);
        }
        cajaSeleccion.set((int) x0, (int) y0, (int) x1, (int) (y1 + 22 * dp));
        if (!cajaSeleccion.intersect(0, 0, getWidth(), getHeight())) return false;
        r.set(cajaSeleccion);
        return true;
    }

    private boolean tocaTirador(float x, float y) {
        if (!seleccion.hay() || !tiradoresALaVista) return false;
        float r = 10 * dp, mejor = 28 * dp;
        int cual = -1;
        for (int k = 0; k < 2; k++) {
            float cx = tiradores[k * 2] + (k == 0 ? -r : r), cy = tiradores[k * 2 + 1] + r;
            float d = (float) Math.hypot(x - cx, y - cy);
            if (d < mejor) {
                mejor = d;
                cual = k;
            }
        }
        if (cual < 0) return false;
        seleccion.tomarTirador(cual == 0);
        manejo = M_TIRADOR;
        /* el punto que manda está en mitad de la línea, no bajo el dedo */
        agarreX = tiradores[cual * 2] - x;
        agarreY = tiradores[cual * 2 + 1] - 6 * dp - y;
        manejoX = x;
        manejoY = y;
        getParent().requestDisallowInterceptTouchEvent(true);
        return true;
    }

    private void manejar(MotionEvent e, int a) {
        if (a != MotionEvent.ACTION_MOVE) return;
        manejoX = e.getX();
        manejoY = e.getY();
        aplicarManejo();
        pedirPaso(); /* por si está junto a un borde */
    }

    private void aplicarManejo() {
        long t = textos.texto(seleccion.pagina);
        if (t == 0) return;
        float x = manejoX + agarreX, y = manejoY + agarreY;
        int p = Nucleo.aPagina(doc.s, x, y, p2);
        p = p < 0 ? ~p : p;
        int n = Nucleo.textoN(t), i;
        if (p != seleccion.pagina) i = p < seleccion.pagina ? 0 : n; /* la selección es de una página */
        else i = Nucleo.textoEnPunto(t, p2[0], p2[1], -1);
        if (i < 0) return;
        boolean cambia;
        if (manejo == M_PALABRAS) {
            long w = Nucleo.textoPalabra(t, Math.min(i, n - 1));
            cambia = seleccion.extender((int) (w >> 32), (int) w);
        } else {
            cambia = seleccion.moverTirador(i, n);
        }
        if (cambia) {
            if (manejo != M_RATON) performHapticFeedback(HapticFeedbackConstants.TEXT_HANDLE_MOVE);
            invalidate();
        }
        if (manejo == M_TIRADOR) {
            if (lupa == null) lupa = new Magnifier.Builder(this).build();
            lupa.show(x, y);
        }
    }

    /** Con el dedo junto al borde de arriba o de abajo, el documento se desplaza solo. */
    private boolean pasoBorde() {
        float zona = 56 * dp, d = 0;
        if (manejoY < zona + rellenoSup) d = manejoY - zona - rellenoSup;
        else if (manejoY > getHeight() - zona - rellenoInf) d = manejoY - getHeight() + zona + rellenoInf;
        if (d == 0) return false;
        Nucleo.desplazar(doc.s, 0, Math.max(-1, Math.min(1, d / zona)) * 14 * dp, r2);
        aplicarManejo();
        return Math.abs(r2[1]) < 0.5;
    }

    private void acabarManejo() {
        manejo = M_NADA;
        if (lupa != null) {
            lupa.dismiss();
            lupa = null;
        }
        if (oyente != null && seleccion.hay()) oyente.alSeleccionar(true);
        invalidate();
    }

    void pulsar(Textos.Enlace e) {
        if (oyente != null) oyente.alPulsarEnlace(e);
    }

    boolean manejando() {
        return manejo != M_NADA;
    }

    private Textos.Enlace enlaceEn(float x, float y, float margen) {
        int p = Nucleo.aPagina(doc.s, x, y, p2);
        if (p < 0) return null;
        return textos.enlace(p, p2[0], p2[1], (float) (margen / Nucleo.zoomActual(doc.s)));
    }

    /* ==================== Ratón y teclado ==================== */

    /** El botón principal selecciona si empieza en texto; si no, el ratón arrastra como un dedo. */
    private boolean raton(MotionEvent e) {
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                requestFocus();
                if ((e.getButtonState() & MotionEvent.BUTTON_SECONDARY) != 0) {
                    if (!seleccion.hay()) seleccionarEn(e.getX(), e.getY());
                    manejo = M_NADA;
                    if (seleccion.hay() && oyente != null) oyente.alSeleccionar(true);
                    return true;
                }
                parar();
                int p = Nucleo.aPagina(doc.s, e.getX(), e.getY(), p2);
                Formulario.Campo k = campoEn(e.getX(), e.getY(), 0);
                if (k != null) {
                    pulsar(k);
                    return true;
                }
                Textos.Enlace en = enlaceEn(e.getX(), e.getY(), 0);
                if (en != null) {
                    if (oyente != null) oyente.alPulsarEnlace(en);
                    return true;
                }
                long t = p >= 0 ? textos.texto(p) : 0;
                if (p >= 0) Nucleo.aPagina(doc.s, e.getX(), e.getY(), p2);
                int i = t == 0 ? -1 : Nucleo.textoEnPunto(t, p2[0], p2[1], 4);
                if (i < 0) return false;
                quitarSeleccion();
                /* doble clic, la palabra; triple, la línea */
                boolean seguido = e.getEventTime() - ultimoClic < ViewConfiguration.getDoubleTapTimeout()
                        && Math.hypot(e.getX() - manejoX, e.getY() - manejoY) < holgura;
                clics = seguido ? clics % 3 + 1 : 1;
                ultimoClic = e.getEventTime();
                manejoX = e.getX();
                manejoY = e.getY();
                int car = clics == 1 ? -1 : Nucleo.textoCar(t, p2[0], p2[1], 4);
                if (car >= 0) {
                    long w = clics == 2 ? Nucleo.textoPalabra(t, car) : Nucleo.textoLinea(t, car);
                    seleccion.empezar(p, (int) (w >> 32), (int) w);
                    manejo = M_PALABRAS;
                } else {
                    seleccion.empezar(p, i, i);
                    seleccion.tomarTirador(false);
                    manejo = M_RATON;
                }
                textos.fijar(p);
                agarreX = agarreY = 0;
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_MOVE:
                if (manejo == M_NADA) return false;
                manejar(e, MotionEvent.ACTION_MOVE);
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                if (manejo == M_NADA) return false;
                boolean vacia = !seleccion.hay();
                acabarManejo();
                if (vacia) {
                    seleccion.quitar();
                    textos.fijar(-1);
                    if (!pulsarNota(e.getX(), e.getY(), 0) && oyente != null) oyente.alTocar();
                }
                return true;
            default:
                return false;
        }
    }

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (listo() && e.getActionMasked() == MotionEvent.ACTION_SCROLL) {
            ViewConfiguration v = ViewConfiguration.get(getContext());
            float y = e.getAxisValue(MotionEvent.AXIS_VSCROLL), x = e.getAxisValue(MotionEvent.AXIS_HSCROLL);
            if ((e.getMetaState() & KeyEvent.META_CTRL_ON) != 0) {
                parar();
                zoomPor(Math.pow(1.15, y), e.getX(), e.getY());
                movido();
            } else {
                if (x != 0) Nucleo.desplazar(doc.s, x * v.getScaledHorizontalScrollFactor(), 0, null);
                if (y != 0) {
                    if (modo == Nucleo.PAGINA && !cabeMas(y < 0 ? 1 : -1)) pasarPagina(y < 0 ? 1 : -1);
                    else desplazarSuave(-y * v.getScaledVerticalScrollFactor());
                }
                movido();
            }
            return true;
        }
        return super.onGenericMotionEvent(e);
    }

    /** ¿Queda página por ver en ese sentido (modo página)? */
    private boolean cabeMas(int sentido) {
        Nucleo.desplazar(doc.s, 0, sentido * 2, r2);
        boolean si = Math.abs(r2[1]) < 1;
        Nucleo.desplazar(doc.s, 0, -(sentido * 2 - r2[1]), null);
        return si;
    }

    @Override public PointerIcon onResolvePointerIcon(MotionEvent e, int i) {
        if (listo()) {
            int tipo = PointerIcon.TYPE_ARROW;
            if (mano != LEER) {
                tipo = PointerIcon.TYPE_CROSSHAIR;
            } else if (enlaceEn(e.getX(i), e.getY(i), 0) != null || campoEn(e.getX(i), e.getY(i), 0) != null) {
                tipo = PointerIcon.TYPE_HAND;
            } else {
                int p = Nucleo.aPagina(doc.s, e.getX(i), e.getY(i), p2);
                long t = p >= 0 ? textos.texto(p) : 0;
                if (t != 0 && Nucleo.textoCar(t, p2[0], p2[1], 2) >= 0) tipo = PointerIcon.TYPE_TEXT;
            }
            return PointerIcon.getSystemIcon(getContext(), tipo);
        }
        return super.onResolvePointerIcon(e, i);
    }

    /** Una pantalla menos un poco, para no perder el hilo. */
    void avanzar(int sentido) {
        if (!listo()) return;
        if (modo == Nucleo.PAGINA && !cabeMas(sentido)) pasarPagina(sentido);
        else desplazarSuave(sentido * (getHeight() - bordeSup) * 0.88);
    }

    @Override public boolean onKeyDown(int k, KeyEvent e) {
        if (!listo() || e.isCtrlPressed() || e.isAltPressed() || e.isMetaPressed()) return super.onKeyDown(k, e);
        switch (k) {
            case KeyEvent.KEYCODE_PAGE_DOWN: avanzar(1); return true;
            case KeyEvent.KEYCODE_PAGE_UP: avanzar(-1); return true;
            case KeyEvent.KEYCODE_SPACE: avanzar(e.isShiftPressed() ? -1 : 1); return true;
            case KeyEvent.KEYCODE_DPAD_DOWN: desplazarSuave(72 * dp); return true;
            case KeyEvent.KEYCODE_DPAD_UP: desplazarSuave(-72 * dp); return true;
            case KeyEvent.KEYCODE_DPAD_RIGHT:
            case KeyEvent.KEYCODE_DPAD_LEFT: {
                int s = k == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : -1;
                if (hayRecorridoX()) {
                    Nucleo.desplazar(doc.s, s * 72 * dp, 0, null);
                    movido();
                } else {
                    pasarPagina(s);
                }
                return true;
            }
            case KeyEvent.KEYCODE_MOVE_HOME: irPagina(0); return true;
            case KeyEvent.KEYCODE_MOVE_END:
                parar();
                Nucleo.recorrido(doc.s, r4);
                ponerRecorrido(r4[1]);
                return true;
            default: return super.onKeyDown(k, e);
        }
    }

    /* ==================== Posición y accesibilidad ==================== */

    int pagina() {
        return listo() ? Nucleo.pagina(doc.s) : 0;
    }

    double[] recorrido() {
        Nucleo.recorrido(doc.s, r4);
        return r4;
    }

    /** La altura de la página (puntos) que hay en el borde de arriba útil; en `pagina[0]`, cuál es. */
    float alturaActual(int[] pagina) {
        int p = Nucleo.aPagina(doc.s, getWidth() / 2.0, bordeSup, p2);
        pagina[0] = p < 0 ? ~p : p;
        return Math.max(0, p2[1]);
    }

    /** El zoom respecto al ajuste; 0 si está ajustado. */
    float zoomRelativo() {
        if (Nucleo.ajusteActual(doc.s) != Nucleo.LIBRE) return 0;
        return (float) (Nucleo.zoomActual(doc.s) / Nucleo.zoomAjuste(doc.s, ajusteBase()));
    }

    void restaurar(int pagina, float y, float zoom) {
        if (!listo()) return;
        Nucleo.ajustar(doc.s, ajusteBase());
        if (zoom > 0 && Math.abs(zoom - 1) > 0.02) {
            Nucleo.zoom(doc.s, Nucleo.zoomAjuste(doc.s, ajusteBase()) * zoom, getWidth() / 2.0, 0);
        }
        Nucleo.restaurar(doc.s, Math.min(pagina, doc.paginas - 1), y);
        movido();
    }

    void mostrar(int pagina, float[] caja) {
        if (!listo()) return;
        parar();
        Nucleo.mostrar(doc.s, pagina, caja[0], caja[1], caja[2], caja[3]);
        movido();
    }

    /** Páginas que se han visto en el último fotograma. */
    int visibles(int[] destino) {
        int n = Math.min(cuenta[0], destino.length);
        System.arraycopy(ids, 0, destino, 0, n);
        return n;
    }

    boolean seVe(int pagina) {
        for (int i = 0; i < cuenta[0]; i++) if (ids[i] == pagina) return true;
        return false;
    }

    /** Han llegado el texto y los enlaces de una página. */
    void hayTexto(int pagina) {
        accesibilidad.hayTexto(pagina);
        invalidate();
    }

    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() {
        return accesibilidad;
    }

    @Override protected boolean dispatchHoverEvent(MotionEvent e) {
        return accesibilidad.alPasarDedo(e) || super.dispatchHoverEvent(e);
    }

    @Override public void onInitializeAccessibilityEvent(AccessibilityEvent e) {
        super.onInitializeAccessibilityEvent(e);
        if (listo() && e.getEventType() == AccessibilityEvent.TYPE_VIEW_SCROLLED) {
            e.setScrollable(true);
            e.setFromIndex(pagina());
            e.setItemCount(doc.paginas);
        }
    }

    @Override public boolean performAccessibilityAction(int accion, Bundle b) {
        if (listo()) {
            if (accion == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD) { avanzar(1); return true; }
            if (accion == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) { avanzar(-1); return true; }
        }
        return super.performAccessibilityAction(accion, b);
    }

    @Override protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        removeCallbacks(paso);
        pasoPedido = false;
        if (lupa != null) lupa.dismiss();
    }
}
