// SPDX-License-Identifier: AGPL-3.0-only
package com.kriptastudios.kriptaview;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.lang.reflect.Field;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Calendar;
import java.util.List;
import java.util.Random;
import java.util.TimeZone;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/** Pruebas en la JVM: la lógica sin Android y el puente JNI entero, con memoria normal en vez de texturas de la GPU. */
final class Pruebas {
    private static int hechas, fallos;

    private static void comprobar(boolean bien, String que, Object... datos) {
        hechas++;
        if (bien) return;
        fallos++;
        StackTraceElement donde = new Throwable().getStackTrace()[1];
        System.out.println("FALLO " + donde.getFileName() + ":" + donde.getLineNumber() + " " + String.format(que, datos));
    }

    private interface Condicion { boolean vale() throws Exception; }

    /** La única espera: a que pase algo que hace otro hilo. false si en un minuto no ha pasado. */
    private static boolean esperar(Condicion c) throws Exception {
        long fin = System.nanoTime() + TimeUnit.SECONDS.toNanos(60);
        while (!c.vale()) {
            if (System.nanoTime() - fin > 0) return false;
            Thread.sleep(1);
        }
        return true;
    }

    private static void cerca(double a, double b, double e, String que) {
        hechas++;
        if (Math.abs(a - b) <= e) return;
        fallos++;
        StackTraceElement donde = new Throwable().getStackTrace()[1];
        System.out.println("FALLO " + donde.getFileName() + ":" + donde.getLineNumber() + " " + que + ": " + a + " en vez de " + b);
    }

    public static void main(String[] a) throws Exception {
        File raiz = new File(a[0]);
        File tmp = Files.createTempDirectory("kv-pruebas").toFile();
        try {
            formato();
            reunir();
            pinza();
            seleccion();
            movimiento();
            recientes(tmp);
            marcas(tmp);
            mientrasSeGuarda();
            formularioApuntado();
            anotaciones();
            cajas();
            System.loadLibrary("kriptaview_jni");
            Nucleo.fuentes(Nucleo.utf8(raiz + "/nucleo/fuentes"));
            colores();
            letra();
            File pdf = new File(tmp, "prueba.pdf");
            escribir(pdf, pdf(12, 612, 792));
            encuadre(pdf);
            modoPagina(pdf);
            dibujo(pdf);
            texto(pdf);
            busqueda(pdf);
            errores(raiz, tmp);
            carreras(pdf);
            sinCerrar(pdf);
            formulario(raiz, tmp);
            anotar(pdf, tmp);
            piezas(tmp);
        } finally {
            File[] f = tmp.listFiles();
            if (f != null) for (File x : f) x.delete();
            tmp.delete();
        }
        System.out.println(hechas + " comprobaciones, " + fallos + " fallos");
        System.exit(fallos == 0 ? 0 : 1);
    }

    /* ---------- lógica ---------- */

    private static void formato() {
        Calendar c = Formato.fecha("D:20231105143000+02'00'");
        c.setTimeZone(TimeZone.getTimeZone("GMT"));
        comprobar(c.get(Calendar.HOUR_OF_DAY) == 12 && c.get(Calendar.DAY_OF_MONTH) == 5, "fecha con zona: %s", c.getTime());
        comprobar(Formato.fecha("D:2023") != null && Formato.fecha("2023") != null, "solo el año");
        comprobar(Formato.fecha("D:20231399") == null && Formato.fecha("ayer") == null && Formato.fecha("") == null, "fechas malas");
        comprobar(Formato.fecha("D:20231105143000+") != null, "zona cortada");
        c = Formato.fecha("2024-01-31T12:34:56+01:00");
        comprobar(c.getTimeInMillis() == 1706700896000L, "ISO: %d", c.getTimeInMillis());
        comprobar(Formato.fecha("2024-01-31T12:34:56Z").getTimeInMillis() == 1706704496000L, "ISO en GMT");
        comprobar(Formato.fecha("2024-02").get(Calendar.MONTH) == 1 && Formato.fecha("2024-02-09").get(Calendar.DAY_OF_MONTH) == 9, "ISO corta");
        comprobar(Formato.milimetros(595.276f) == 210 && Formato.milimetros(841.89f) == 297, "A4");
        String[] et = {"i", "ii", "1", "2"};
        comprobar(Formato.pagina("ii", 4, et) == 1 && Formato.pagina("1", 4, et) == 2, "por etiqueta");
        comprobar(Formato.pagina("4", 4, null) == 3 && Formato.pagina("5", 4, null) == -1 && Formato.pagina("0", 4, null) == -1
                && Formato.pagina("x", 4, null) == -1, "por número");
        comprobar(Formato.enlaceSeguro(" HTTPS://a.b") && !Formato.enlaceSeguro("javascript:x") && !Formato.enlaceSeguro("file:///a")
                && !Formato.enlaceSeguro("intent://x"), "enlaces");
    }

    private static void reunir() {
        String largo = "Una línea bastante larga, cortada a mano al llegar al margen del";
        comprobar(Formato.reunir(largo + "\n   fichero\n\nOtro").equals(largo + " fichero\n\nOtro"), "une el párrafo");
        comprobar(Formato.reunir(largo + "\n  - punto\ncorta\nsuelta").equals(largo + "\n  - punto\ncorta\nsuelta"), "listas y títulos, como están");
    }

    private static void pinza() {
        Pinza p = new Pinza(10, 20);
        p.empezar(0, 0, 100, 0);
        p.mover(5, 0, 105, 0);
        comprobar(p.dx == 5 && p.factor == 1 && !p.ampliando(), "arrastre con dos dedos: %s %s", p.dx, p.factor);
        p.mover(0, 0, 115, 0);
        comprobar(p.ampliando() && p.factor == 1, "al pasar la holgura no hay tirón: %s", p.factor);
        p.mover(0, 0, 230, 0);
        cerca(p.factor, 2, 1e-6, "factor");
        cerca(p.focoX, 115, 1e-6, "foco");
        p.reanudar(0, 0, 50, 0);
        p.mover(0, 0, 50, 0);
        comprobar(p.factor == 1 && p.dx == 0, "cambiar de dedo no mueve nada");
        p.acabar();
        p.empezar(0, 0, 100, 0);
        p.reanudar(0, 0, 200, 0);
        p.mover(0, 0, 201, 0);
        comprobar(!p.ampliando() && p.factor == 1, "otra pareja de dedos sin haber empezado: la distancia cuenta desde ella");
        p.mover(0, 0, 0, 0);
        comprobar(p.factor > 0 && !Float.isInfinite(p.factor), "dedos juntos: %s", p.factor);
    }

    private static void seleccion() {
        Seleccion s = new Seleccion();
        comprobar(!s.hay(), "vacía");
        s.empezar(3, 10, 15);
        comprobar(s.extender(20, 25) && s.desde == 10 && s.hasta == 25, "hacia delante");
        comprobar(s.extender(2, 6) && s.desde == 2 && s.hasta == 15, "hacia atrás conserva la primera palabra");
        s.tomarTirador(true);
        s.moverTirador(12, 100);
        comprobar(s.desde == 12 && s.hasta == 15 && s.arrastraInicio(), "tirador de inicio");
        s.moverTirador(30, 100);
        comprobar(s.desde == 15 && s.hasta == 30 && !s.arrastraInicio(), "se cruzan");
        comprobar(!s.moverTirador(15, 100) && s.hay(), "nunca vacía");
        s.moverTirador(1000, 100);
        comprobar(s.hasta == 100, "tope");
    }

    private static void movimiento() {
        Movimiento m = new Movimiento();
        m.empezar(10, 20, 100, 200);
        cerca(m.valor(100), 10, 1e-9, "principio");
        double antes = 10;
        for (long t = 100; t < 300; t += 8) {
            double v = m.valor(t);
            comprobar(v >= antes, "no retrocede");
            antes = v;
        }
        cerca(m.valor(300), 20, 0, "final");
        comprobar(!m.activo(), "acaba");
        double f = Movimiento.foco(100, 540, 2); /* x' = f + (x - f) k */
        cerca(f + (100 - f) * 2, 540, 1e-9, "foco");
    }

    private static void recientes(File tmp) throws IOException {
        File f = new File(tmp, "recientes");
        Recientes r = new Recientes(f);
        r.leer();
        comprobar(r.visibles().isEmpty(), "sin fichero");
        for (int i = 0; i < Recientes.TOPE + 5; i++) {
            Recientes.Entrada x = new Recientes.Entrada();
            x.uri = "content://a/" + i;
            x.nombre = "Señal " + i + ".pdf";
            x.tamano = 1000 + i;
            x.reabrible = i % 2 == 0;
            x.pagina = i;
            r.apuntar(x);
        }
        comprobar(r.buscar("content://a/2", "", 0) == null, "caen los más viejos");
        r.escribir();
        Recientes q = new Recientes(f);
        q.leer();
        comprobar(q.visibles().size() == r.visibles().size() && q.visibles().get(0).nombre.equals("Señal 104.pdf"), "ida y vuelta");
        comprobar(q.buscar("content://otro", "Señal 50.pdf", 1050).pagina == 50, "por nombre y tamaño");
        Recientes.Entrada x = new Recientes.Entrada();
        x.uri = "content://otro";
        x.nombre = "Señal 50.pdf";
        x.tamano = 1050;
        q.apuntar(x);
        comprobar(q.buscar("content://a/50", "", 0) != null, "uno sin permiso no echa al que sí se puede reabrir");
        x.reabrible = true;
        List<Recientes.Entrada> fuera = q.apuntar(x);
        comprobar(fuera.size() == 1 && fuera.get(0).uri.equals("content://a/50"), "el mismo fichero por otro camino");
        byte[] b = Files.readAllBytes(f.toPath());
        try (FileOutputStream s = new FileOutputStream(f)) { s.write(b, 0, b.length / 2); }
        q.leer();
        comprobar(!q.visibles().isEmpty() && q.visibles().size() < 60, "fichero cortado: lo que haya");
    }

    private static void marcas(File tmp) throws IOException {
        int[] v = {};
        for (int p : new int[] {7, 3, 12, 0}) v = Marcas.alternar(v, p, p + 1);
        comprobar(Arrays.equals(v, new int[] {0, 3, 7, 12}), "en orden: %s", Arrays.toString(v));
        comprobar(Marcas.hay(v, 3, 4) && !Marcas.hay(v, 4, 7) && Marcas.hay(v, 6, 8), "en doble página, cualquiera de las dos");
        comprobar(Arrays.equals(Marcas.alternar(v, 6, 8), new int[] {0, 3, 12}), "quita la que haya en la fila");
        comprobar(Arrays.equals(Marcas.alternar(v, 5, 7), new int[] {0, 3, 5, 7, 12}), "si no hay, la primera de la fila");
        comprobar(v.length == 4, "la lista de antes no cambia");
        comprobar(Arrays.equals(Marcas.unir(v, new int[] {3, 4}), new int[] {0, 3, 4, 7, 12}), "unir");
        Random azar = new Random(5);
        java.util.TreeSet<Integer> bien = new java.util.TreeSet<>();
        int[] w = {};
        for (int i = 0; i < 2000; i++) {
            int a = azar.nextInt(60), b = a + 1 + azar.nextInt(2);
            w = Marcas.alternar(w, a, b);
            java.util.Set<Integer> s = bien.subSet(a, b);
            if (s.isEmpty()) bien.add(a);
            else s.clear();
        }
        comprobar(Arrays.equals(w, bien.stream().mapToInt(i -> i).toArray()), "al azar: %s y %s", Arrays.toString(w), bien);

        File f = new File(tmp, "marcados");
        Recientes r = new Recientes(f);
        Recientes.Entrada x = new Recientes.Entrada();
        x.uri = "content://a/marcado";
        x.nombre = "Tesis.pdf";
        x.tamano = 900;
        x.pagina = 40;
        x.reabrible = true;
        x.marcas = new Marcas(v);
        r.apuntar(x);
        r.escribir();
        Recientes q = new Recientes(f);
        q.leer();
        comprobar(Arrays.equals(q.buscar("content://a/marcado", "", 0).marcas.paginas, v), "ida y vuelta");
        q.quitar("content://a/marcado");
        q.escribir();
        q.leer();
        Recientes.Entrada y = q.buscar("content://otro/camino", "Tesis.pdf", 900);
        comprobar(q.visibles().isEmpty(), "quitado de recientes no se enseña");
        comprobar(y != null && Arrays.equals(y.marcas.paginas, v) && y.pagina == 0, "pero conserva los marcadores, y solo eso");
        for (int i = 0; i < Recientes.TOPE + 20; i++) {
            Recientes.Entrada z = new Recientes.Entrada();
            z.uri = "content://b/" + i;
            z.nombre = i + ".pdf";
            z.reabrible = true;
            if (i < 5) z.marcas = new Marcas(i);
            for (Recientes.Entrada fuera : q.apuntar(z)) comprobar(fuera.reabrible, "lo que cae suelta su permiso una vez: %s", fuera.uri);
        }
        comprobar(q.visibles().size() == Recientes.TOPE, "se enseñan %d", q.visibles().size());
        comprobar(q.buscar("content://b/3", "", 0).marcas.paginas[0] == 3 && q.buscar("content://b/7", "", 0) == null, "del que cae quedan los marcadores");
        comprobar(q.buscar("content://a/marcado", "", 0) != null, "y los de los que ya estaban quitados");
        /* el mismo fichero por otro camino se queda con todos */
        Recientes.Entrada o = new Recientes.Entrada();
        o.uri = "content://otro/camino";
        o.nombre = "Tesis.pdf";
        o.tamano = 900;
        o.reabrible = true;
        o.marcas = new Marcas(5);
        q.apuntar(o);
        comprobar(Arrays.equals(o.marcas.paginas, new int[] {0, 3, 5, 7, 12}), "se juntan: %s", Arrays.toString(o.marcas.paginas));
        /* llega por un camino que no se podrá reabrir: la que sí se puede se queda, con lo marcado ahora */
        Recientes.Entrada t = new Recientes.Entrada();
        t.uri = "content://correo/adjunto";
        t.nombre = "Tesis.pdf";
        t.tamano = 900;
        t.marcas = new Marcas(5);
        q.apuntar(t);
        comprobar(Arrays.equals(q.buscar("content://otro/camino", "", 0).marcas.paginas, new int[] {5}), "la reabrible sigue los marcadores");
        t.marcas.paginas = new int[] {5, 6};
        comprobar(q.buscar("content://otro/camino", "", 0).marcas.paginas.length == 2, "abierto en dos ventanas, los marcadores son los mismos");
        /* el formato de antes, sin marcadores */
        try (java.io.DataOutputStream s = new java.io.DataOutputStream(new FileOutputStream(f))) {
            s.writeInt(0x4b565231);
            s.writeInt(1);
            s.writeUTF("content://viejo");
            s.writeUTF("Viejo.pdf");
            s.writeLong(5);
            s.writeLong(6);
            s.writeInt(9);
            s.writeInt(4);
            s.writeFloat(1);
            s.writeFloat(0);
            s.writeInt(90);
            s.writeBoolean(true);
        }
        q.leer();
        comprobar(q.visibles().size() == 1 && q.visibles().get(0).pagina == 4 && q.visibles().get(0).marcas.paginas.length == 0, "lee el formato anterior");
    }

    private static Formulario.Campo campo(int id, int tipo, String nombre, String valor, boolean marcado) {
        Formulario.Campo c = new Formulario.Campo();
        c.id = id;
        c.tipo = tipo;
        c.nombre = nombre;
        c.valor = valor;
        c.marcado = marcado;
        return c;
    }

    /** Lo que se cambia con un guardado en marcha, aunque sea para dejarlo como estaba. */
    private static void mientrasSeGuarda() {
        for (int bien = 0; bien < 2; bien++) {
            Formulario f = new Formulario();
            Formulario.Campo ciudad = campo(1, Formulario.TEXTO, "ciudad", "Oviedo", false), si = campo(2, Formulario.CASILLA, "si", "Si", false),
                    a = campo(3, Formulario.RADIO, "g", "a", true), b = campo(4, Formulario.RADIO, "g", "b", false),
                    pie = campo(5, Formulario.TEXTO, "pie", "", false);
            Formulario.Campo[] p = {ciudad, si, a, b, pie};
            f.escribir(ciudad, "Madrid");
            f.pulsar(si, p);
            f.pulsar(b, p);
            comprobar(f.foto().size() == 3, "tres cambios");
            f.escribir(ciudad, "Oviedo");
            f.pulsar(si, p);
            f.pulsar(a, p);
            f.escribir(pie, "x");
            f.escribir(pie, "");
            comprobar(f.valor(ciudad).equals("Oviedo") && !f.marcado(si) && f.marcado(a) && !f.marcado(b), "se ve lo último");
            if (bien == 0) { /* el documento no ha cambiado: no queda nada por guardar */
                f.noGuardados();
                comprobar(!f.hay(), "si falla, vuelve a estar como el documento");
                continue;
            }
            f.guardados();
            ciudad.valor = "Madrid";
            si.marcado = b.marcado = true;
            a.marcado = false;
            comprobar(f.hay() && f.valor(ciudad).equals("Oviedo") && !f.marcado(si) && f.marcado(a) && !f.marcado(b), "lo corregido sigue pendiente");
            List<Formulario.Cambio> v = f.foto();
            comprobar(v.size() == 3 && Arrays.equals(Formulario.ids(v), new int[] {1, 2, 3}), "y se guarda después: %d", v.size());
            f.escribir(ciudad, "Gijón");
            f.escribir(ciudad, "Oviedo");
            f.guardados();
            comprobar(!f.hay(), "si acaba igual que lo guardado, nada pendiente");
        }
    }

    private static Formulario idaYVuelta(Formulario f) throws java.io.IOException {
        ByteArrayOutputStream s = new ByteArrayOutputStream();
        f.escribir(new java.io.DataOutputStream(s));
        Formulario g = new Formulario();
        g.leer(new java.io.DataInputStream(new java.io.ByteArrayInputStream(s.toByteArray())));
        return g;
    }

    /** Lo rellenado va y vuelve de un fichero cuando el sistema cierra la aplicación, sin límite de largo. */
    private static void formularioApuntado() throws Exception {
        char[] c = new char[300000];
        Arrays.fill(c, 'ñ');
        String largo = new String(c);
        Formulario f = new Formulario();
        Formulario.Campo texto = campo(1, Formulario.TEXTO, "texto", "", false), si = campo(2, Formulario.CASILLA, "si", "Si", false),
                a = campo(3, Formulario.RADIO, "g", "a", true), b = campo(4, Formulario.RADIO, "g", "b", false),
                vacio = campo(5, Formulario.TEXTO, "", "algo", false);
        Formulario.Campo[] p = {texto, si, a, b, vacio};
        f.escribir(texto, largo);
        f.pulsar(si, p);
        f.pulsar(b, p);
        f.escribir(vacio, "");
        Formulario g = idaYVuelta(f);
        comprobar(g.valor(texto).equals(largo) && g.marcado(si) && !g.marcado(a) && g.marcado(b) && g.valor(vacio).isEmpty(), "lo rellenado vuelve");
        List<Formulario.Cambio> v = f.foto(), w = g.foto();
        comprobar(Arrays.equals(Formulario.ids(v), Formulario.ids(w)) && Arrays.deepEquals(Formulario.valores(v), Formulario.valores(w)), "y se guarda igual");
    }

    /** Guarda sin documento: los identificadores, seguidos desde `id`. */
    private static Edicion guardar(Anotaciones a, int id) {
        Edicion e = new Edicion(new Formulario(), a);
        int[] ids = new int[e.nuevas.size()];
        for (int i = 0; i < ids.length; i++) ids[i] = id + i;
        a.guardadas(ids);
        return e;
    }

    private static void anotaciones() throws IOException {
        float[] dos = {10, 10, 90, 10, 90, 20, 10, 20, 10, 22, 40, 22, 40, 32, 10, 32};
        Nota m = Nota.marca(Nota.RESALTADO, 3, Nota.CLAROS[0], dos, null);
        comprobar(m.x0 == 10 && m.y1 == 32 && m.opacidad == 0.45f && m.distancia(80, 30) > 5 && m.distancia(80, 15) == 0, "se toca el renglón, no la caja entera");
        Nota t = Nota.trazo(3, Nota.VIVOS[0], 2, new float[] {0, 0, 100, 0, 100, 100});
        cerca(t.distancia(50, 5), 4, 1e-4, "distancia al trazo");
        comprobar(t.distancia(20, 80) > 50, "por dentro no es trazo");
        Nota i = Nota.icono(0, 611, 3, 612, 792, "hola");
        comprobar(i.x1 == 612 && i.y0 == 0 && i.x1 - i.x0 == 24, "la nota, dentro de la página");

        Anotaciones a = new Anotaciones();
        Anotaciones.Ficha f = a.anadir(m);
        comprobar(a.hay() && a.en(3, new Nota[0], true, 50, 15, 1) == f && a.en(2, new Nota[0], true, 50, 15, 1) == null, "recién puesta");
        a.cambiar(f, Nota.CLAROS[1], "mira");
        a.borrar(f);
        comprobar(!a.hay() && a.deshacer() == 3 && a.hay() && f.ahora.conTexto() && a.deshacer() == 3 && f.ahora == m && a.rehacer() == 3
                && f.ahora.color == Nota.CLAROS[1], "deshacer y rehacer");
        a.deshacer();
        a.deshacer();
        comprobar(!a.hay() && a.deshacer() == -1 && a.puedeRehacer(), "hasta el principio");
        a.rehacer();

        /* con un guardado en marcha */
        Edicion e = new Edicion(new Formulario(), a);
        comprobar(e.nuevas.size() == 1, "una nueva");
        a.cambiar(f, Nota.CLAROS[2], null);
        Anotaciones.Ficha g = a.anadir(i);
        a.guardadas(new int[] {71});
        comprobar(a.hay() && f.id == 71 && f.antes == m && g.antes == null, "lo cambiado mientras tanto sigue pendiente");
        e = guardar(a, 80);
        comprobar(e.nuevas.size() == 1 && !a.hay() && g.id == 80 && f.id == 71, "la primera se cambia, no se crea otra vez");
        new Edicion(new Formulario(), a);
        a.borrar(f);
        a.noGuardadas();
        comprobar(a.hay(), "borrada mientras se guardaba");
        guardar(a, 90);
        comprobar(!a.hay() && a.deshacer() == 3 && a.hay() && guardar(a, 95).nuevas.size() == 1 && f.id == 95, "deshacer lo ya guardado la vuelve a crear");

        /* una del documento, sin su dibujo */
        Nota d = new Nota();
        d.id = 5;
        d.clase = Nota.SUBRAYADO;
        d.poner(0, 0, 50, 10);
        d.color = 7;
        a = new Anotaciones();
        f = a.en(0, new Nota[] {d}, true, 5, 5, 1);
        comprobar(f != null && !a.hay() && a.ficha(d) == f, "tocarla no cambia nada");
        comprobar(new Anotaciones().en(0, new Nota[] {d}, false, 5, 5, 1) == null, "si no se puede cambiar ni leer, no se toca");
        a.cambiar(f, 8, null);
        comprobar(a.hay() && a.ahora(d).color == 8, "otro color");
        a.cambiar(f, 7, null);
        comprobar(!a.hay(), "como estaba: nada que guardar");
        a.borrar(f);
        comprobar(a.ahora(d) == null && a.en(0, new Nota[] {d}, true, 5, 5, 1) == null, "borrada no se toca");
        guardar(a, 0);
        a.deshacer();
        comprobar(!a.hay(), "ya no está en el fichero y no se puede rehacer su dibujo");

        Nota fija = new Nota();
        fija.clase = Nota.ICONO;
        fija.tipo = "Text";
        fija.poner(0, 0, 20, 20);
        comprobar(!fija.cambiable() && !fija.tocable(true), "una bloqueada no se cambia");
        fija.id = 6;
        comprobar(fija.cambiable(), "con id, sí");

        /* a mano */
        Trazo z = new Trazo(1, 3, 100, 100);
        z.punto(10, 10);
        z.punto(11, 10);
        z.punto(14, 10);
        z.punto(15, 10);
        comprobar(z.n == 2 && z.lejos() == 4, "los puntos juntos sobran");
        comprobar(Arrays.equals(z.acabar(), new float[] {10, 10, 14, 10, 15, 10}), "acaba donde se levanta");
        z.punto(-50, 300);
        comprobar(Arrays.equals(Arrays.copyOfRange(z.acabar(), 6, 8), new float[] {0, 100}), "no sale de la página");
        for (int k = 0; k < 500; k++) z.punto(k % 2 * 50, 10);
        comprobar(z.acabar().length == 1008, "crece");
        a = new Anotaciones();
        a.trazar(1, 5, 2, new float[] {0, 0, 5, 5});
        a.trazar(1, 5, 2, new float[] {9, 9});
        a.trazar(2, 5, 2, new float[] {9, 9});
        a.trazar(2, 6, 2, new float[] {9, 9});
        comprobar(a.fichas.size() == 3 && Arrays.equals(a.fichas.get(0).ahora.tramos, new int[] {2, 1}), "seguidos, una sola");
        new Edicion(new Formulario(), a);
        a.trazar(2, 6, 2, new float[] {1, 1});
        a.guardadas(new int[] {1, 2, 3});
        comprobar(a.fichas.size() == 4 && a.hay(), "lo que ya se está guardando no crece");
        a.acabarDibujo();
        a.trazar(2, 6, 2, new float[] {1, 1});
        comprobar(a.fichas.size() == 5, "al volver a empezar, otra");

        /* por el fichero */
        a.cambiar(a.fichas.get(0), 9, "ñ");
        a.borrar(a.fichas.get(1));
        ByteArrayOutputStream s = new ByteArrayOutputStream();
        a.escribir(new java.io.DataOutputStream(s));
        Anotaciones b = new Anotaciones();
        b.leer(new java.io.DataInputStream(new java.io.ByteArrayInputStream(s.toByteArray())));
        comprobar(b.fichas.size() == 4 && b.hay(), "vuelven las pendientes: %d", b.fichas.size());
        Edicion x = new Edicion(new Formulario(), a), y = new Edicion(new Formulario(), b);
        comprobar(x.nuevas.size() == 2 && y.nuevas.size() == 2 && b.fichas.get(0).id == 1 && b.fichas.get(0).ahora.texto.equals("ñ") && b.fichas.get(1).ahora == null, "iguales");
    }

    /** De verdad: crear, leer, cambiar y borrar en el fichero. */
    private static void anotar(File pdf, File tmp) throws Exception {
        Memoria m = new Memoria();
        File g = new File(tmp, "anotado.pdf"), h = new File(tmp, "anotado2.pdf");
        Documento d = abrir(pdf, null, m);
        long t = Nucleo.texto(d.s, 1);
        String s = Nucleo.cadena(Nucleo.textoUtf8(t, 0, Nucleo.textoN(t)));
        int de = s.indexOf("Texto");
        float[] q = Nucleo.textoCuadros(t, de, de + 80);
        comprobar(q.length >= 16 && q.length % 8 == 0 && q[2] > q[0] && q[5] > q[3], "cuadros: %d", q.length);
        Nucleo.textoSoltar(t);
        Anotaciones a = new Anotaciones();
        a.anadir(Nota.marca(Nota.RESALTADO, 1, Nota.CLAROS[0], q, "con comentario"));
        a.anadir(Nota.marca(Nota.SUBRAYADO, 1, Nota.SUBRAYAR, q, null));
        a.anadir(Nota.icono(1, 300, 300, 612, 792, "suelta ñ 日本"));
        a.trazar(1, Nota.VIVOS[0], 2, new float[] {100, 500, 150, 520, 200, 500});
        a.trazar(1, Nota.VIVOS[0], 2, new float[] {100, 600, 150, 620});
        Edicion e = new Edicion(new Formulario(), a);
        comprobar(e.escribir(d.s, g.getPath()) == Nucleo.OK, "guardar anotaciones");
        a.guardadas(e.ids());
        Documento n = abrir(g, null, m);
        Nota[] v = Nota.leer(n.s, 1);
        comprobar(v.length == 4 && v[0].clase == Nota.RESALTADO && v[0].color == Nota.CLAROS[0] && "con comentario".equals(v[0].texto)
                && Math.abs(v[0].opacidad - 0.45f) < 0.01f && "suelta ñ 日本".equals(v[2].texto) && v[3].clase == Nota.TRAZO, "se leen: %d", v.length);
        for (int i = 0; i < v.length; i++) comprobar(v[i].id == a.fichas.get(i).id && v[i].id > 0 && a.ficha(v[i]) == a.fichas.get(i), "el identificador es el suyo");
        cerca(v[0].x0, a.fichas.get(0).ahora.x0, 1, "en su sitio");
        a.cambiar(a.ficha(v[0]), Nota.CLAROS[3], null);
        a.borrar(a.ficha(v[1]));
        a.cambiar(a.ficha(v[2]), v[2].color, "otra cosa");
        e = new Edicion(new Formulario(), a);
        comprobar(e.nuevas.isEmpty() && e.escribir(n.s, h.getPath()) == Nucleo.OK, "cambiar y borrar");
        a.guardadas(e.ids());
        cerrar(n, m);
        n = abrir(h, null, m);
        v = Nota.leer(n.s, 1);
        comprobar(v.length == 3 && v[0].color == Nota.CLAROS[3] && !v[0].conTexto() && v[1].texto.equals("otra cosa") && !a.hay(), "cambiadas: %d", v.length);
        cerrar(n, m);
        cerrar(d, m);
    }

    private static String texto(Documento d, int pagina) {
        long t = Nucleo.texto(d.s, pagina);
        String s = Nucleo.cadena(Nucleo.textoUtf8(t, 0, Nucleo.textoN(t)));
        Nucleo.textoSoltar(t);
        return s;
    }

    private static void piezas(File tmp) throws Exception {
        Memoria m = new Memoria();
        File f = new File(tmp, "piezas.pdf"), g = new File(tmp, "piezas2.pdf"), h = new File(tmp, "datos.txt");
        escribir(f, conPiezas());
        Documento d = abrir(f, null, m);
        Capa[] v = Capa.leer(d.s);
        comprobar(v.length == 4 && v[0].id == 0 && v[0].nombre.equals("Plano") && v[1].nivel == 1 && v[1].encendida && !v[2].encendida
                && v[1].grupo != 0 && v[1].grupo == v[2].grupo && v[3].bloqueada, "capas: %d", v.length);
        comprobar(texto(d, 0).contains("Primera") && !texto(d, 0).contains("Segunda"), "solo la encendida");
        comprobar(Nucleo.capaPoner(d.s, v[2].id, true) == Nucleo.OK && Nucleo.capaPoner(d.s, v[3].id, false) == Nucleo.E_ARGUMENTO, "encender");
        v = Capa.leer(d.s);
        comprobar(!v[1].encendida && v[2].encendida && texto(d, 0).contains("Segunda") && !texto(d, 0).contains("Primera"), "una apaga a la otra");

        /* al guardar, la versión nueva se ve igual */
        Anotaciones a = new Anotaciones();
        a.anadir(Nota.icono(0, 100, 100, 612, 792, "x"));
        comprobar(new Edicion(new Formulario(), a).escribir(d.s, g.getPath()) == Nucleo.OK, "guardar con capas");
        Documento n = abrir(g, null, m);
        comprobar(texto(n, 0).contains("Primera"), "el fichero no las cambia");
        Capa.llevar(d.s, n.s);
        comprobar(texto(n, 0).contains("Segunda") && !texto(n, 0).contains("Primera"), "pero se llevan");
        Nucleo.capaPoner(d.s, v[2].id, false);
        Capa.llevar(d.s, n.s);
        comprobar(!texto(n, 0).contains("Segunda") && !texto(n, 0).contains("Primera"), "también todas apagadas");
        Nucleo.capasReponer(n.s);
        comprobar(texto(n, 0).contains("Primera"), "como estaban");

        Adjunto[] w = Adjunto.leer(n.s, -1), p = Adjunto.leer(n.s, 0);
        comprobar(w.length == 1 && w[0].nombre.equals("datos.txt") && "Unos datos".equals(w[0].descripcion) && w[0].largo == 11, "adjuntos: %d", w.length);
        comprobar(p.length == 1 && p[0].x0 == 300 && p[0].x1 == 320, "el de la página, con su sitio");
        long[] e = new long[1];
        try (java.io.RandomAccessFile x = new java.io.RandomAccessFile(h, "rw")) {
            comprobar(Nucleo.adjuntoGuardar(n.s, w[0].id, descriptor(x.getFD()), 5, e) == Nucleo.E_ARGUMENTO && e[0] == 5, "no pasa del tope: %d", e[0]);
            x.setLength(0);
            x.seek(0);
            comprobar(Nucleo.adjuntoGuardar(n.s, p[0].id, descriptor(x.getFD()), Adjunto.TOPE, e) == Nucleo.OK && e[0] == 11, "se guarda");
        }
        comprobar(new String(java.nio.file.Files.readAllBytes(h.toPath()), StandardCharsets.UTF_8).equals("hola, mundo"), "entero");
        cerrar(n, m);
        cerrar(d, m);
    }

    private static void cajas() {
        Caja a = new Caja(), b = new Caja(), c = new Caja();
        a.poner(0, 0, 100, 100);
        b.poner(50, 50, 80, 80);
        c.poner(104, 0, 200, 100);
        Caja[] v = {a, b, c};
        comprobar(Caja.en(v, 60, 60, 5, x -> true) == b && Caja.en(new Caja[] {b, a}, 60, 60, 5, x -> true) == a, "de los que se tapan, el último");
        comprobar(Caja.en(v, 60, 60, 5, x -> x != b) == a, "solo los que valen");
        comprobar(Caja.en(v, 101, 10, 5, x -> true) == a && Caja.en(v, 103, 10, 5, x -> true) == c, "el más cercano");
        comprobar(Caja.en(v, 60, 120, 5, x -> true) == null, "ninguno a mano");
        for (int n = 1; n < 40; n++) {
            for (int i = 0; i < n; i++) {
                int p = Documento.primera(n, i, 16), u = Math.min(n, p + 16);
                if (p < 0 || p > i || u <= i || u - p != Math.min(n, 16)) comprobar(false, "de %d, alrededor de %d: %d", n, i, p);
            }
        }
        comprobar(Documento.primera(30, 15, 16) == 7, "centrada");
    }

    private static void colores() {
        comprobar(Nucleo.color(Nucleo.CLARO, 0x123456) == 0xff123456, "claro: como es");
        comprobar(Nucleo.color(Nucleo.OSCURO, 0xffffff) == 0xff181818 && Nucleo.color(Nucleo.OSCURO, 0) == 0xffe8e8e8, "oscuro: papel y tinta");
        comprobar(Nucleo.color(Nucleo.SEPIA, 0xffffff) == 0xfff4ecd8 && Nucleo.color(Nucleo.SEPIA, 0) == 0xff30261a, "sepia: papel y tinta");
        int a = Nucleo.color(Nucleo.OSCURO, 0x0000ff);
        comprobar((a & 255) > (a >> 16 & 255), "en oscuro, un azul sigue siendo azul: %x", a);
        comprobar(Nucleo.color(Nucleo.INVERTIDO, 0xffffff) == 0xff000000 && Nucleo.color(Nucleo.INVERTIDO, 0) == 0xffffffff, "invertido: papel y tinta");
        int verde = Nucleo.temaPropio(0xffc7edcc), azul = Nucleo.temaPropio(0x101840);
        comprobar(Nucleo.color(verde, 0xffffff) == 0xffc7edcc && Nucleo.color(verde, 0) == 0xff000000, "fondo claro propio: tinta negra");
        comprobar(Nucleo.color(azul, 0xffffff) == 0xff101840 && Nucleo.color(azul, 0) == 0xffffffff, "fondo oscuro propio: tinta blanca");
        comprobar(!Nucleo.temaOscuro(Nucleo.CLARO) && !Nucleo.temaOscuro(verde) && Nucleo.temaOscuro(azul) && Nucleo.temaOscuro(Nucleo.INVERTIDO), "cuáles son oscuros");
    }

    /** Lo que se ve al escribir en un campo, contra lo que calcula el núcleo. */
    private static void letra() {
        Formulario.Campo c = campo(1, Formulario.TEXTO, "x", "", false);
        c.poner(0, 0, 100, 20);
        c.marcas = 128; /* tamaño automático */
        float corto = c.componer("a").cuerpo;
        cerca(corto, 18 / 1.35, 1e-3, "si cabe, según el alto");
        for (boolean fija : new boolean[] {false, true}) {
            c.fija = fija;
            for (String s : new String[] {"The quick brown fox jumps over the lazy dog", "ÑANDÚ ¿Qué? «así» ¡ÁÉÍÓÚ! ©®ßþÿ×÷ 0123456789",
                    "€‚ƒ„…†‡ˆ‰Š‹ŒŽ‘’“”•–—˜™š›œžŸ€€€€", "{|}~!\"#$%&'()*+,-./:;<=>?@[]^_`WMil日本"}) {
                Letra l = c.componer(s);
                if (l.cuerpo > 4) cerca(l.renglones.get(0).ancho, 96, 0.02, "el ancho es el del núcleo: " + s);
                else cerca(Letra.ancho(s, fija) * 4 > 96 ? 1 : 0, 1, 0, "no cabe ni a cuatro");
            }
        }
        c.fija = false;
        c.marcas = 0;
        c.cuerpo = 10;
        for (int q = 0; q < 3; q++) {
            c.alineacion = q;
            Letra.Renglon r = c.componer("Hola").renglones.get(0);
            cerca(r.x, q == 0 ? 2 : q == 1 ? 50 - r.ancho / 2 : 98 - r.ancho, 1e-3, "alineación");
            cerca(r.base, 13.5, 1e-3, "renglón centrado");
        }
        c.alineacion = 0;
        c.marcas = Formulario.CASILLAS;
        c.largo = 5;
        Letra l = c.componer("A1😀");
        comprobar(l.renglones.size() == 3 && l.renglones.get(2).s.equals("😀"), "uno por casilla");
        cerca(l.renglones.get(1).x + l.renglones.get(1).ancho / 2, 30, 1e-3, "en medio de la suya");
        c.marcas = Formulario.VARIAS_LINEAS;
        c.largo = 0;
        c.y1 = 60;
        l = c.componer("Una frase que no cabe en un renglón\n\nfin\n");
        comprobar(l.renglones.size() >= 5 && l.renglones.get(0).s.equals("Una frase que no") && l.renglones.get(0).ancho <= 96, "renglones: %s", l.renglones.get(0).s);
        cerca(l.renglones.get(1).base - l.renglones.get(0).base, 11.5, 1e-3, "interlineado");
        c.giro = 90;
        comprobar(Letra.ancho(c) == 60 && Letra.alto(c) == 100, "tumbado");
        c.giro = 0;
        c.tipo = Formulario.LISTA;
        c.marcas = 0;
        c.opciones = new String[20];
        for (int i = 0; i < 20; i++) c.opciones[i] = "Opción " + i;
        l = c.componer("Opción 9");
        cerca(l.elegida, 1 + 4 * 11.5, 1e-3, "lista: la elegida, la última que cabe");
        comprobar(l.renglones.get(4).s.equals("Opción 9"), "y en su renglón");
    }

    /* ---------- puente ---------- */

    private static final class Memoria implements Documento.Texturas {
        final AtomicInteger vivas = new AtomicInteger(), hechas = new AtomicInteger();

        @Override public Object crear(Object memoria, int w, int h) {
            vivas.incrementAndGet();
            hechas.incrementAndGet();
            return memoria;
        }
        @Override public void quitar(Object t) { vivas.decrementAndGet(); }
    }

    private static int descriptor(FileDescriptor f) throws Exception {
        Field c = FileDescriptor.class.getDeclaredField("fd");
        c.setAccessible(true);
        return c.getInt(f);
    }

    private static Documento abrir(File f, String clave, Memoria m) throws Exception {
        try (FileInputStream e = new FileInputStream(f)) {
            return Documento.abrir(descriptor(e.getFD()), clave == null ? null : Nucleo.utf8(clave), m, 64 << 20);
        }
    }

    private static void cerrar(Documento d, Memoria m) throws Exception {
        CountDownLatch fin = new CountDownLatch(1);
        d.alCerrar(fin::countDown);
        d.cerrar();
        comprobar(fin.await(20, TimeUnit.SECONDS), "se cierra");
        comprobar(m.vivas.get() == 0, "texturas sin soltar: %d de %d", m.vivas.get(), m.hechas.get());
        comprobar(!d.tomar(), "cerrado no se puede tomar");
    }

    /** Un dibujo que no acaba tiene tomado el documento: quien espera al cierre sigue, una sola vez. A lo demás sí lo espera. */
    private static void sinCerrar(File pdf) throws Exception {
        Memoria m = new Memoria();
        Documento d = abrir(pdf, null, m);
        comprobar(d.tomar() && d.tomarDibujo(), "tomado");
        AtomicInteger veces = new AtomicInteger();
        CountDownLatch sigue = new CountDownLatch(1), fin = new CountDownLatch(1);
        d.alCerrar(() -> {
            veces.incrementAndGet();
            sigue.countDown();
        }, 50);
        d.alCerrar(fin::countDown);
        d.cerrar();
        comprobar(!d.tomarDibujo(), "cerrado no se puede tomar para dibujar");
        comprobar(!sigue.await(400, TimeUnit.MILLISECONDS), "espera a quien no dibuja");
        d.dejar();
        comprobar(sigue.await(20, TimeUnit.SECONDS) && fin.getCount() == 1, "no espera al dibujo");
        d.dejarDibujo();
        comprobar(fin.await(20, TimeUnit.SECONDS) && veces.get() == 1, "se cierra, y sigue solo una vez: %d", veces.get());
        CountDownLatch ya = new CountDownLatch(1);
        d.alCerrar(ya::countDown, 1000000);
        comprobar(ya.await(20, TimeUnit.SECONDS), "cerrado, no espera nada");
    }

    private static final class Cuadro {
        final int[] cuenta = new int[2], ids = new int[64], ranuras = new int[512];
        final float[] hojas = new float[256], piezas = new float[4096];

        void pedir(Documento d, int tema) {
            Nucleo.fotograma(d.s, 0, false, tema, cuenta, ids, hojas, ranuras, piezas);
        }

        /** Hasta que todo lo que se ve esté nítido. */
        boolean esperar(Documento d, int tema) throws Exception {
            return Pruebas.esperar(() -> {
                pedir(d, tema);
                return nitido();
            });
        }

        /** Hay hojas a la vista y las piezas nítidas, que no se pisan, suman todo su papel. */
        boolean nitido() {
            double papel = 0, listo = 0;
            for (int i = 0; i < cuenta[0]; i++) papel += visible(hojas, i * 4);
            for (int i = 0; i < cuenta[1]; i++) if (ranuras[i] >= 0) listo += visible(piezas, i * 8);
            return papel > 0 && Math.abs(listo - papel) < papel * 1e-3;
        }

        private static double visible(float[] v, int i) {
            return Math.max(Math.min(v[i] + v[i + 2], W) - Math.max(v[i], 0), 0) * Math.max(Math.min(v[i + 1] + v[i + 3], H) - Math.max(v[i + 1], 0), 0);
        }
    }

    private static final int W = 1080, H = 2424, RS = 265, RI = 241, RV = 118;

    private static void encuadre(File pdf) throws Exception {
        Memoria m = new Memoria();
        Documento d = abrir(pdf, null, m);
        comprobar(d.paginas == 12, "páginas: %d", d.paginas);
        long s = d.s;
        Cuadro c = new Cuadro();
        Nucleo.ventana(s, W, H, RS, RI, RV);
        double[] r = new double[4], q = new double[2];
        c.pedir(d, 0);
        comprobar(c.ids[0] == 0 && c.hojas[1] == 12 + RS, "la primera hoja empieza bajo la cámara: %s", c.hojas[1]);
        comprobar(c.hojas[2] == W - 24, "ajustada al ancho: %s", c.hojas[2]);
        Nucleo.recorrido(s, r);
        cerca(r[0], 0, 1e-6, "principio del recorrido");
        double total = r[1];
        Nucleo.desplazar(s, 0, -50, q);
        cerca(q[1], -50, 1e-6, "arriba no hay más");
        Nucleo.desplazar(s, 0, 40, q);
        cerca(q[1], 0, 1e-6, "se mueve entero");
        c.pedir(d, 0);
        cerca(c.hojas[1], 12 + RS - 40, 0.5, "primero se gasta el relleno");
        Nucleo.desplazar(s, 0, 400, null);
        c.pedir(d, 0);
        cerca(c.hojas[1], 12 + RS - 440, 0.5, "y luego el documento, sin salto");
        Nucleo.recorrido(s, r);
        cerca(r[0], 440, 1e-6, "recorrido");
        Nucleo.ponerRecorrido(s, total);
        Nucleo.recorrido(s, r);
        cerca(r[0], total, 1e-6, "final del recorrido");
        c.pedir(d, 0);
        int u = c.cuenta[0] - 1;
        cerca(c.hojas[u * 4 + 1] + c.hojas[u * 4 + 3], H - RI - 12, 1.01, "la última acaba sobre la barra de gestos");
        comprobar(c.ids[u] == 11 && Nucleo.pagina(s) == 11, "última página");
        Nucleo.desplazar(s, 0, 1000, q);
        cerca(q[1], 1000, 1e-6, "abajo no hay más");

        /* al hacer zoom, lo que hay bajo los dedos no se mueve, también con el relleno a la vista */
        float[] p = new float[2];
        double[] z = new double[2];
        Random azar = new Random(7);
        for (double pos : new double[] {0, 30, 3000, total}) {
            Nucleo.ajustar(s, Nucleo.AJUSTE_ANCHO);
            Nucleo.ponerRecorrido(s, pos);
            for (int i = 0; i < 20; i++) {
                double x = 200 + azar.nextInt(600), y = 700 + azar.nextInt(900);
                int g = Nucleo.aPagina(s, x, y, p);
                if (g < 0) continue;
                Nucleo.zoom(s, Nucleo.zoomActual(s) * (1 + azar.nextDouble() * 0.3), x, y);
                Nucleo.aPantalla(s, g, p[0], p[1], z);
                cerca(z[0], x, 1.5, "zoom anclado en x");
                cerca(z[1], y, 1.5, "zoom anclado en y");
            }
        }
        double ancho = Nucleo.zoomAjuste(s, Nucleo.AJUSTE_ANCHO), antes = Nucleo.zoomActual(s);
        cerca(ancho, (W - 24) / 612.0, 1e-4, "zoom del ajuste");
        comprobar(antes == Nucleo.zoomActual(s) && Nucleo.ajusteActual(s) == Nucleo.LIBRE, "preguntar no cambia nada");

        /* ir a un sitio, volver, y guardar y restaurar la posición */
        Nucleo.ajustar(s, Nucleo.AJUSTE_ANCHO);
        Nucleo.irPagina(s, 4);
        c.pedir(d, 0);
        int k = c.ids[0] == 4 ? 0 : 1;
        comprobar(c.ids[k] == 4 && c.hojas[k * 4 + 1] == 12 + RV, "la página 5, bajo la cámara: %s", c.hojas[k * 4 + 1]);
        Nucleo.desplazar(s, 0, 321, null);
        Nucleo.recorrido(s, r);
        double donde = r[0];
        Nucleo.ir(s, 9, Float.NaN, 100, 3);
        comprobar(Nucleo.pagina(s) == 9, "enlace");
        cerca(Nucleo.zoomActual(s), ancho, 1e-4, "el zoom del enlace no se aplica");
        comprobar(Nucleo.atras(s), "vuelve");
        Nucleo.recorrido(s, r);
        cerca(r[0], donde, 1.5, "al sitio de antes");
        comprobar(!Nucleo.atras(s), "y no hay más");
        int g = Nucleo.aPagina(s, W / 2.0, RV, p);
        g = g < 0 ? ~g : g;
        Nucleo.irPagina(s, 0);
        Nucleo.restaurar(s, g, p[1]);
        Nucleo.recorrido(s, r);
        cerca(r[0], donde, 1.5, "restaurar");
        Nucleo.irPagina(s, 0);
        comprobar(Nucleo.pagina(s) == 0, "principio");
        Nucleo.recorrido(s, r);
        cerca(r[0], 0, 1e-6, "con la cabecera a la vista");

        /* girar el teléfono conserva la página */
        Nucleo.irPagina(s, 6);
        Nucleo.ventana(s, H, W, 210, 200, 63);
        comprobar(Nucleo.pagina(s) == 6 || Nucleo.pagina(s) == 5, "tras girar: %d", Nucleo.pagina(s));
        Nucleo.modo(s, Nucleo.CONTINUO, 2, true);
        c.pedir(d, 0);
        comprobar(c.cuenta[0] >= 2, "dos columnas");
        Nucleo.giro(s, 90);
        c.pedir(d, 0);
        comprobar(c.hojas[2] > c.hojas[3], "hojas giradas");
        cerrar(d, m);
    }

    private static void modoPagina(File pdf) throws Exception {
        Memoria m = new Memoria();
        Documento d = abrir(pdf, null, m);
        long s = d.s;
        Cuadro c = new Cuadro();
        double[] q = new double[2], r = new double[4];
        Nucleo.ventana(s, W, H, RS, RI, RV);
        Nucleo.modo(s, Nucleo.PAGINA, 1, false);
        Nucleo.ajustar(s, Nucleo.AJUSTE_PAGINA);
        Nucleo.irPagina(s, 3);
        c.pedir(d, 0);
        comprobar(c.cuenta[0] == 1 && c.ids[0] == 3, "una sola: %d", c.cuenta[0]);
        cerca(c.hojas[1] + c.hojas[3] / 2, H / 2.0, 1, "centrada");
        Nucleo.desplazar(s, -30, 25, q);
        comprobar(q[0] == -30 && q[1] == 25, "cabe entera: todo sobra (%s, %s)", q[0], q[1]);
        Nucleo.lado(s, -200);
        c.pedir(d, 0);
        comprobar(c.cuenta[0] == 2 && c.ids[0] == 3 && c.ids[1] == 4, "asoma la siguiente");
        cerca(c.hojas[4] - c.hojas[0], W, 1, "a una ventana de distancia");
        float x4 = c.hojas[4], y4 = c.hojas[5];
        Nucleo.irPagina(s, Nucleo.vecina(s, 1));
        Nucleo.lado(s, W - 200);
        c.pedir(d, 0);
        int k = c.ids[0] == 4 ? 0 : 1;
        cerca(c.hojas[k * 4], x4, 1, "al pasar de página nada salta en x");
        cerca(c.hojas[k * 4 + 1], y4, 1, "ni en y");
        Nucleo.lado(s, 0);
        Nucleo.recorrido(s, r);
        comprobar(r[0] == 4 && r[1] == 11, "recorrido por páginas");
        Nucleo.ponerRecorrido(s, 7.4);
        comprobar(Nucleo.pagina(s) == 7, "tirador");
        comprobar(Nucleo.vecina(s, 5) == -1, "no hay más allá del final");
        /* ampliada, se puede bajar por ella y el relleno se respeta */
        Nucleo.zoom(s, Nucleo.zoomActual(s) * 3, W / 2.0, H / 2.0);
        Nucleo.desplazar(s, 0, -1e6, q);
        c.pedir(d, 0);
        cerca(c.hojas[1], 12 + RS, 1, "cabecera ampliada, bajo la cámara");
        comprobar(Nucleo.pagina(s) == 7, "sin cambiar de página");
        cerrar(d, m);
    }

    private static void dibujo(File pdf) throws Exception {
        Memoria m = new Memoria();
        Documento d = abrir(pdf, null, m);
        AtomicInteger avisos = new AtomicInteger();
        d.receptor(new Documento.Receptor() {
            @Override public void repintar() { avisos.incrementAndGet(); }
            @Override public void busqueda(int g) {}
        });
        Nucleo.ventana(d.s, W, H, 0, 0, 0);
        Cuadro c = new Cuadro();
        comprobar(c.esperar(d, Nucleo.CLARO), "llega lo nítido");
        comprobar(avisos.get() > 0, "avisa de que hay que repintar");
        ByteBuffer b = (ByteBuffer) d.tabla[c.ranuras[0]];
        comprobar(b != null && (b.get(0) & 255) == 255 && (b.get(3) & 255) == 255, "blanco opaco");
        for (int i = 0; i < 40; i++) { /* recorre el documento soltando y pidiendo */
            Nucleo.ponerRecorrido(d.s, i * 400);
            c.pedir(d, i % 3);
        }
        comprobar(esperar(() -> {
            c.pedir(d, 0);
            int r = Nucleo.miniatura(d.s, 8, 160);
            return r >= 0 && d.tabla[r] != null;
        }), "miniatura");
        Nucleo.tope(d.s, 0);
        c.pedir(d, 0);
        Nucleo.soltarMemoria(d.s);
        Nucleo.tope(d.s, 64 << 20);
        comprobar(c.esperar(d, Nucleo.OSCURO), "tras soltar memoria, vuelve");
        ByteBuffer p = ByteBuffer.allocateDirect(200 * 260 * 4);
        comprobar(Nucleo.pintar(d.s, 0, 200, 260, 0, Nucleo.SEPIA, p) == 0 && (p.get(0) & 255) == 244, "pintar a un búfer: %d", p.get(0) & 255);
        comprobar(Nucleo.pintar(d.s, 0, 400, 260, 0, 0, p) != 0, "búfer corto");
        cerrar(d, m);
    }

    private static void texto(File pdf) throws Exception {
        Memoria m = new Memoria();
        Documento d = abrir(pdf, null, m);
        long t = Nucleo.texto(d.s, 2);
        int n = Nucleo.textoN(t);
        {
            String s = Nucleo.cadena(Nucleo.textoUtf8(t, 0, n));
            comprobar(s.contains("columna izquierda") && s.contains("PAGINA 3"), "texto: %s", s);
            float[] c = new float[4];
            comprobar(Nucleo.columna(t, 100, 200, c), "hay columna");
            comprobar(c[0] > 60 && c[0] < 80 && c[2] < 300 && c[3] - c[1] > 60, "columna izquierda: %s %s %s %s", c[0], c[1], c[2], c[3]);
            comprobar(Nucleo.columna(t, 400, 200, c) && c[0] > 310, "columna derecha: %s", c[0]);
            comprobar(!Nucleo.columna(t, 300, 700, c), "en blanco no hay columna");
            int i = Nucleo.textoCar(t, 80, 200, 10);
            long w = Nucleo.textoPalabra(t, i);
            int a = (int) (w >> 32), b = (int) w;
            comprobar(a <= i && b > a && !Nucleo.cadena(Nucleo.textoUtf8(t, a, b)).contains(" "), "palabra");
            int[] fin = new int[256];
            int k = Nucleo.textoParrafos(t, 400, fin);
            comprobar(k > 0 && fin[k - 1] == n, "los párrafos cubren todo: %d", k);
            for (int q = 1; q < k; q++) comprobar(fin[q] > fin[q - 1], "crecen");
            float[] cajas = new float[8 * 64];
            Nucleo.ventana(d.s, W, H, RS, RI, RV);
            Nucleo.irPagina(d.s, 2);
            comprobar(Nucleo.cajasPantalla(d.s, t, 2, a, b, cajas) >= 1, "cajas");
            comprobar(cajas[1] > RV && cajas[1] < H, "en pantalla: %s", cajas[1]);
        }
        Object[] u = (Object[]) Nucleo.enlaces(d.s, 2, t)[2];
        comprobar(u.length == 1 && "mailto:kripta@ejemplo.org".equals(Nucleo.cadena((byte[]) u[0])), "el correo del texto, como enlace");
        Nucleo.textoSoltar(t);
        Object[] e = Nucleo.enlaces(d.s, 0, 0), i = Nucleo.indice(d.s), q = Nucleo.notas(d.s, 0);
        comprobar(e.length == 3 && i.length == 4 && q.length == 6, "formas de las listas");
        cerrar(d, m);
    }

    private static void busqueda(File pdf) throws Exception {
        Memoria m = new Memoria();
        Documento d = abrir(pdf, null, m);
        CountDownLatch aviso = new CountDownLatch(1);
        d.receptor(new Documento.Receptor() {
            @Override public void repintar() {}
            @Override public void busqueda(int g) { if (g == 42) aviso.countDown(); }
        });
        long b = Nucleo.buscar(d.s, d.escucha(), Nucleo.utf8("izquierda"), 0, 6, 42);
        comprobar(b != 0, "empieza a buscar");
        if (b != 0) {
            comprobar(aviso.await(20, TimeUnit.SECONDS), "avisa");
            int[] e = new int[4];
            comprobar(esperar(() -> { Nucleo.buscarEstado(b, e); return e[2] == 1; }) && e[1] == 12 && e[0] >= 12 && e[3] == 0, "estado: %d hallazgos en %d páginas", e[0], e[1]);
            Hallazgos h = new Hallazgos();
            h.empezar(b, 6);
            comprobar(h.leer() && h.pagina == 6 && h.total == e[0] && h.fin, "el primero desde la página actual: %s", h);
            int por = e[0] / 12, primero = h.numero;
            comprobar(primero == 6 * por, "con su número: %s", h);
            comprobar(h.mover(-1, 0) && h.pagina == 5 && h.numero == primero - 1, "el anterior: %s", h);
            for (int i = 0; i < 6 * por; i++) h.mover(-1, 0);
            comprobar(h.pagina == 11 && h.numero == e[0] - 1, "da la vuelta hacia atrás: %s", h);
            comprobar(h.mover(1, 0) && h.pagina == 0 && h.numero == 0, "y hacia delante: %s", h);
            int[] v = new int[3 * 100];
            comprobar(h.dePagina(3, v) == por && v[0] == 3 && !h.actual(3, v[1]) && h.actual(0, h.desde), "los de una página: %d", h.dePagina(3, v));
            comprobar(h.acabar() == b && !h.buscando() && !h.mover(1, 0) && !h.leer() && h.dePagina(3, v) == 0, "acabada");
            Nucleo.buscarCerrar(b);
        }
        cerrar(d, m);
    }

    private static void errores(File raiz, File tmp) throws Exception {
        File basura = new File(tmp, "basura.pdf"), vacio = new File(tmp, "vacio.pdf");
        escribir(basura, "esto no es un PDF, ni de lejos".getBytes(StandardCharsets.UTF_8));
        escribir(vacio, new byte[0]);
        comprobar(error(basura, null) != 0, "basura");
        comprobar(error(vacio, null) != 0, "vacío");
        File c = new File(raiz, "nucleo/tests/datos/aes_256.pdf");
        comprobar(error(c, null) == Nucleo.E_CONTRASENA, "pide contraseña: %d", error(c, null));
        comprobar(error(c, "no es esta, señor") == Nucleo.E_CONTRASENA, "contraseña mala");
        comprobar(error(c, "clavé") == 0, "contraseña buena: %d", error(c, "clavé"));
    }

    private static int error(File f, String clave) throws Exception {
        Memoria m = new Memoria();
        try {
            cerrar(abrir(f, clave, m), m);
            return 0;
        } catch (Documento.NoSeAbre e) {
            return e.error;
        }
    }

    /** Abrir, usar desde varios hilos y cerrar a medias: ni se cae, ni se queda colgado, ni pierde texturas. */
    private static void carreras(File pdf) throws Exception {
        for (int v = 0; v < 40; v++) {
            Memoria m = new Memoria();
            Documento d = abrir(pdf, null, m);
            Nucleo.ventana(d.s, W / 2, H / 2, 0, 0, 0);
            AtomicInteger dentro = new AtomicInteger();
            for (int i = 0; i < 12; i++) {
                int p = i;
                Runnable r = () -> {
                    if (!d.tomar()) return;
                    try {
                        dentro.incrementAndGet();
                        long t = Nucleo.texto(d.s, p);
                        Nucleo.enlaces(d.s, p, 0);
                        Nucleo.textoSoltar(t);
                    } finally {
                        d.dejar();
                    }
                };
                if (i % 2 == 0) Hilos.texto(r); else Hilos.fondo(r);
            }
            long b = Nucleo.buscar(d.s, d.escucha(), Nucleo.utf8("a"), 0, 0, 1);
            Cuadro c = new Cuadro();
            int hasta = v % 7; /* cada vuelta se cierra en un punto distinto */
            comprobar(esperar(() -> { c.pedir(d, 0); return dentro.get() >= hasta; }), "los hilos avanzan");
            if (b != 0) {
                comprobar(d.tomar(), "abierto");
                Hilos.cierre(() -> { Nucleo.buscarCerrar(b); d.dejar(); });
            }
            cerrar(d, m);
        }
    }

    /* ---------- PDF de prueba ---------- */

    private static Formulario.Campo campo(Formulario.Campo[] v, String nombre, int cual) {
        for (Formulario.Campo c : v) if (c.nombre.equals(nombre) && cual-- == 0) return c;
        comprobar(false, "falta %s", nombre);
        return new Formulario.Campo();
    }

    private static void formulario(File raiz, File tmp) throws Exception {
        String on = "/AP << /N << /%s 7 0 R /Off 7 0 R >> >>";
        String[] w = {
            "/FT /Tx /T (nombre) /TU (Tu nombre) /V (Ana) /MaxLen 20 /Rect [72 400 272 420]",
            "/FT /Tx /T (notas) /Ff 4096 /Rect [72 300 272 380]",
            "/FT /Btn /T (acepto) /Rect [72 270 90 288] /AS /Off " + String.format(on, "Si"),
            "/FT /Btn /Ff 32768 /T (color) /Rect [100 270 118 288] /AS /rojo /V /rojo " + String.format(on, "rojo"),
            "/FT /Ch /Ff 131072 /T (pais) /Opt [(Portugal) (Francia)] /V (Portugal) /Rect [72 240 172 260]",
            "/FT /Tx /Ff 1 /T (fijo) /V (no) /Rect [72 210 172 230]"};
        File f = new File(tmp, "formulario.pdf"), g = new File(tmp, "relleno.pdf");
        escribir(f, pdf(3, 612, 792, w));
        Memoria m = new Memoria(), m2 = new Memoria();
        Documento d = abrir(f, null, m);
        Formulario.Campo[] v = Formulario.leer(d.s, 0);
        comprobar(v.length == 6 && Formulario.leer(d.s, 1).length == 0, "campos: %d", v.length);
        comprobar(d.guardable, "se puede rellenar");
        comprobar(!Nucleo.firmado(d.s), "sin firmar");
        Memoria mf = new Memoria();
        Documento firmado = abrir(new File(raiz, "nucleo/tests/datos/firmas/dos.pdf"), null, mf);
        comprobar(Nucleo.firmado(firmado.s), "firmado: se pregunta antes de guardar encima");
        firmado.cerrar();
        Formulario.Campo nombre = campo(v, "nombre", 0), acepto = campo(v, "acepto", 0), color = campo(v, "color", 0),
                pais = campo(v, "pais", 0), notas = campo(v, "notas", 0), fijo = campo(v, "fijo", 0);
        comprobar(nombre.etiqueta().equals("Tu nombre") && nombre.largo == 20 && "Ana".equals(nombre.valor), "texto");
        comprobar(pais.opciones.length == 2 && pais.elegida == 0 && notas.variasLineas(), "opciones y líneas");
        cerca(nombre.y0, 792 - 420, 0.01, "caja desde arriba");
        Formulario q = new Formulario();
        comprobar(!q.pulsar(fijo, v) && !fijo.rellenable(), "solo lectura");
        comprobar(q.pulsar(acepto, v) && q.marcado(acepto) && q.distinto(acepto) && q.hay(), "se marca");
        comprobar(q.pulsar(acepto, v) && !q.marcado(acepto) && !q.hay(), "y se vuelve atrás sin dejar cambio");
        comprobar(color.marcado && !q.pulsar(color, v), "un radio puesto no se quita");
        q.escribir(nombre, "Álvaro");
        q.escribir(nombre, "Ana");
        comprobar(!q.hay(), "lo mismo que había no es un cambio");
        q.escribir(nombre, "Begoña");
        q.escribir(notas, "uno\ndos");
        q.escribir(pais, "Francia");
        q.pulsar(acepto, v);
        Formulario z = idaYVuelta(q);
        comprobar(z.foto().size() == 4 && z.valor(nombre).equals("Begoña") && z.marcado(acepto) && z.marcado(color), "ida y vuelta por el estado");

        /* guardar, volver a abrir y relevar sin perder el sitio */
        Nucleo.ventana(d.s, W, H, RS, RI, RV);
        Nucleo.desplazar(d.s, 0, 700, new double[2]);
        Cuadro c = new Cuadro();
        comprobar(c.esperar(d, 0), "dibujado");
        float y = c.hojas[1];
        comprobar(new Edicion(q, new Anotaciones()).escribir(d.s, g.getPath()) == Nucleo.OK, "guardar");
        q.escribir(nombre, "Berta");
        q.guardados();
        comprobar(q.foto().size() == 1 && q.valor(nombre).equals("Berta"), "lo cambiado mientras tanto sigue pendiente");
        byte[] antes = Files.readAllBytes(f.toPath()), despues = Files.readAllBytes(g.toPath());
        comprobar(despues.length > antes.length && java.util.Arrays.equals(antes, java.util.Arrays.copyOf(despues, antes.length)), "el original va delante, intacto");
        comprobar(encima(antes, despues) && encima(despues, despues) && encima(new byte[0], despues), "nadie lo ha tocado: se puede guardar encima");
        byte[] otro = antes.clone(), largo = Arrays.copyOf(antes, antes.length + 200000);
        otro[otro.length - 7] ^= 1;
        comprobar(!encima(otro, despues) && !encima(largo, despues) && !encima(pdf(4, 612, 792, w), despues), "otra aplicación lo ha cambiado: guardar perdería lo suyo");
        /* sin su primera línea: el núcleo se la pone al guardar */
        byte[] sin = Arrays.copyOfRange(antes, 9, antes.length);
        File s0 = new File(tmp, "sin cabecera.pdf"), s1 = new File(tmp, "con cabecera.pdf");
        escribir(s0, sin);
        Memoria ms = new Memoria();
        Documento ds = abrir(s0, null, ms);
        Formulario qs = new Formulario();
        qs.escribir(campo(Formulario.leer(ds.s, 0), "nombre", 0), "Eva");
        comprobar(new Edicion(qs, new Anotaciones()).escribir(ds.s, s1.getPath()) == Nucleo.OK, "guardar uno sin cabecera");
        cerrar(ds, ms);
        byte[] puesta = Files.readAllBytes(s1.toPath());
        comprobar(puesta.length > sin.length && !Arrays.equals(sin, Arrays.copyOf(puesta, sin.length)), "no empieza igual");
        comprobar(encima(sin, puesta) && encima(puesta, puesta), "pero nadie lo ha tocado");
        sin[sin.length / 2] ^= 1;
        comprobar(!encima(sin, puesta), "y si lo han tocado, se nota");
        Documento n = abrir(g, null, m2);
        comprobar(esperar(() -> Nucleo.calentar(n.s, d.s, 0)), "preparado antes de cambiar");
        comprobar(Nucleo.relevar(n.s, d.s), "relevo");
        cerrar(d, m);
        c.pedir(n, 0);
        comprobar(c.nitido(), "el primer fotograma ya sale nítido");
        cerca(c.hojas[1], y, 0.51, "en el mismo sitio");
        v = Formulario.leer(n.s, 0);
        comprobar("Begoña".equals(campo(v, "nombre", 0).valor) && campo(v, "acepto", 0).marcado && campo(v, "pais", 0).elegida == 1
                && "uno\ndos".equals(campo(v, "notas", 0).valor), "lo guardado se lee");
        q = new Formulario();
        q.escribir(campo(v, "nombre", 0), "un nombre que no cabe en veinte");
        comprobar(new Edicion(q, new Anotaciones()).escribir(n.s, f.getPath()) == Nucleo.E_ARGUMENTO && java.util.Arrays.equals(antes, Files.readAllBytes(f.toPath())), "si algo no vale, no se escribe nada");
        cerrar(n, m2);
        Documento k = abrir(new File(raiz, "nucleo/tests/datos/aes_256.pdf"), "clavé", m);
        comprobar(!k.guardable, "abierto con contraseña: no se puede");
        cerrar(k, m);
        k = abrir(new File(raiz, "nucleo/tests/datos/vacia_rc4_128.pdf"), null, m);
        comprobar(k.guardable, "cifrado que se abre sin contraseña: sí");
        cerrar(k, m);
    }

    /** Con lecturas a trozos, como las de una tubería. */
    private static boolean encima(byte[] hay, byte[] nuevo) throws IOException {
        return Edicion.encima(new java.io.ByteArrayInputStream(hay), new java.io.ByteArrayInputStream(nuevo) {
            @Override public synchronized int read(byte[] b, int i, int n) { return super.read(b, i, Math.min(n, 777)); }
        });
    }

    private static void escribir(File f, byte[] b) throws IOException {
        try (FileOutputStream s = new FileOutputStream(f)) { s.write(b); }
    }

    /** `campos`: anotaciones de la primera página. */
    private static byte[] pdf(int paginas, int w, int h, String... campos) throws IOException {
        List<String> obj = new ArrayList<>();
        StringBuilder hijos = new StringBuilder(), anots = new StringBuilder(), todos = new StringBuilder();
        int primero = 4 + 2 * paginas;
        for (int i = 0; i < campos.length; i++) todos.append(primero + 1 + i).append(" 0 R ");
        if (campos.length > 0) anots.append(" /Annots [").append(todos).append("]");
        obj.add("<< /Type /Catalog /Pages 2 0 R" + (campos.length == 0 ? "" : " /AcroForm << /Fields [" + todos + "] /DA (/Helv 0 Tf 0 g) >>") + " >>");
        obj.add("");
        obj.add("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
        for (int i = 0; i < paginas; i++) {
            StringBuilder t = new StringBuilder("BT /F1 24 Tf 72 720 Td (PAGINA " + (i + 1) + ") Tj ET\n");
            for (int l = 0; l < 12; l++) {
                t.append("BT /F1 11 Tf 72 ").append(620 - l * 14).append(" Td (Texto de la columna izquierda, ").append(l).append(") Tj ET\n");
                t.append("BT /F1 11 Tf 330 ").append(620 - l * 14).append(" Td (Texto de la columna derecha, ").append(l).append(") Tj ET\n");
            }
            t.append("BT /F1 11 Tf 72 60 Td (Escribe a kripta@ejemplo.org) Tj ET\n");
            hijos.append(obj.size() + 1).append(" 0 R ");
            obj.add("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + w + " " + h + "] /Contents " + (obj.size() + 2)
                    + " 0 R /Resources << /Font << /F1 3 0 R >> >>" + (i == 0 ? anots : "") + " >>");
            obj.add("<< /Length " + t.length() + " >>\nstream\n" + t + "\nendstream");
        }
        obj.add("<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Length 0 >>\nstream\n\nendstream");
        for (String c : campos) obj.add("<< /Subtype /Widget " + c.replace(" 7 0 R", " " + primero + " 0 R") + " >>");
        obj.set(1, "<< /Type /Pages /Kids [" + hijos + "] /Count " + paginas + " >>");
        return montar(obj);
    }

    /** Una página con dos capas de las que solo se ve una, otra bloqueada, y el mismo adjunto en el documento y en la página. */
    static byte[] conPiezas() throws IOException {
        String t = "BT /F1 18 Tf 72 700 Td (Siempre) Tj ET /OC /A BDC BT /F1 18 Tf 72 600 Td (Primera) Tj ET EMC /OC /B BDC BT /F1 18 Tf 72 500 Td (Segunda) Tj ET EMC";
        return montar(Arrays.asList(
                "<< /Type /Catalog /Pages 2 0 R /OCProperties << /OCGs [6 0 R 7 0 R 8 0 R] /D << /Order [[(Plano) 6 0 R 7 0 R] 8 0 R] /OFF [7 0 R]"
                        + " /Locked [8 0 R] /RBGroups [[6 0 R 7 0 R]] >> >> /Names << /EmbeddedFiles << /Names [(datos) 9 0 R] >> >> >>",
                "<< /Type /Pages /Kids [4 0 R] /Count 1 >>",
                "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
                "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 5 0 R /Annots [11 0 R] /Resources << /Font << /F1 3 0 R >>"
                        + " /Properties << /A 6 0 R /B 7 0 R >> >> >>",
                "<< /Length " + t.length() + " >>\nstream\n" + t + "\nendstream",
                "<< /Type /OCG /Name (Agua) >>", "<< /Type /OCG /Name (Luz) >>", "<< /Type /OCG /Name (Marco) >>",
                "<< /Type /Filespec /F (datos.txt) /UF (datos.txt) /Desc (Unos datos) /EF << /F 10 0 R >> >>",
                "<< /Type /EmbeddedFile /Length 11 /Params << /Size 11 >> >>\nstream\nhola, mundo\nendstream",
                "<< /Type /Annot /Subtype /FileAttachment /Rect [300 300 320 320] /FS 9 0 R /Contents (Unos datos) >>"));
    }

    private static byte[] montar(List<String> obj) throws IOException {
        ByteArrayOutputStream s = new ByteArrayOutputStream();
        s.write("%PDF-1.4\n".getBytes(StandardCharsets.ISO_8859_1));
        int[] pos = new int[obj.size()];
        for (int i = 0; i < obj.size(); i++) {
            pos[i] = s.size();
            s.write(((i + 1) + " 0 obj\n" + obj.get(i) + "\nendobj\n").getBytes(StandardCharsets.ISO_8859_1));
        }
        int x = s.size();
        StringBuilder t = new StringBuilder("xref\n0 " + (obj.size() + 1) + "\n0000000000 65535 f \n");
        for (int p : pos) t.append(String.format("%010d 00000 n \n", p));
        t.append("trailer\n<< /Size ").append(obj.size() + 1).append(" /Root 1 0 R >>\nstartxref\n").append(x).append("\n%%EOF\n");
        s.write(t.toString().getBytes(StandardCharsets.ISO_8859_1));
        return s.toByteArray();
    }
}
