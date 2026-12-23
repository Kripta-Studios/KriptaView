/* SPDX-License-Identifier: AGPL-3.0-only */
/* Guardar, abrir la copia desde el aviso, recargarla y editar de nuevo.
 * La contraseña es la del documento sintético de las pruebas del núcleo. */
#include "lector.h"
#include "prueba.h"
#include <glib/gstdio.h>

GtkWidget *foco_dialogo(ventana *v);

static int buscar_nota(const kv_nota *notas, int n, const char *texto) {
    for (int i = 0; i < n; i++) if (!g_strcmp0(notas[i].texto, texto)) return notas[i].id;
    return 0;
}

static void necesita_clave(const char *ruta) {
    kv_err err;
    kv_doc *d = kv_doc_abrir(ruta, &err);
    COMPROBAR(!d && err == KV_E_CONTRASENA, "la copia conserva la protección del documento");
    if (d) kv_doc_cerrar(d);
}

static void verificar_nota(kv_doc *d) {
    kv_nota *notas = NULL;
    int n = d ? kv_doc_notas(d, 0, &notas) : 0;
    COMPROBAR(buscar_nota(notas, n, "Revisión final") > 0, "leer la segunda edición");
    kv_notas_liberar(notas, n);
}

/* La exportación puede tener el número de páginas correcto aunque se haya
 * impreso el PDF anterior. Buscar el trazo añadido en la segunda edición. */
static void verificar_impresion(kv_doc *pdf) {
    enum { lado = 192 };
    kv_pintar q = {.ancho=lado, .alto=lado, .w=lado, .h=lado, .hilos=2, .pixel=KV_RGBA};
    guint8 *px = g_malloc0_n(lado * lado, 4);
    COMPROBAR(!kv_doc_pintar(pdf, &q, px, 4u*lado), "dibujar la impresión de la segunda edición");
    int magentas = 0;
    for (int i = 0; i < lado*lado; i++)
        magentas += px[4*i] > 170 && px[4*i+1] < 90 && px[4*i+2] > 170;
    COMPROBAR(magentas > 4, "el trazo de la segunda edición debe aparecer impreso (%d píxeles)", magentas);
    g_free(px);
}

/* 0 mientras se espera, 1 si se completó el recorrido y -1 en caso de error. */
int prueba_guardado(ventana *principal, ventana **otra, const char *carpeta) {
    static char *copia, *final, *impresion;
    static documento *anterior;
    static int paso;
    if (!*otra) {
        copia = g_build_filename(carpeta, "primera copia.pdf", NULL);
        final = g_build_filename(carpeta, "segunda copia.pdf", NULL);
        impresion = g_build_filename(carpeta, "impresión.pdf", NULL);
        *otra = crear_ventana(gtk_window_get_application(GTK_WINDOW(principal->marco)), KV_PDF_PROTEGIDO);
        return 0;
    }
    ventana *v = *otra;
    documento *d = v->doc;
    if (gtk_widget_get_visible(v->espera)) return 0;
    GtkWidget *entrada = foco_dialogo(v);
    if (!paso) {
        COMPROBAR(GTK_IS_ENTRY(entrada) && !gtk_entry_get_visibility(GTK_ENTRY(entrada)),
                  "pedir la contraseña al abrir el original");
        if (fallos) goto fin;
        gtk_entry_set_text(GTK_ENTRY(entrada), "clavé");
        gtk_dialog_response(GTK_DIALOG(gtk_widget_get_toplevel(entrada)), GTK_RESPONSE_OK);
        paso++;
        return 0;
    }
    COMPROBAR(d && !entrada, "la sesión del mismo documento sigue abierta en el paso %d", paso);
    if (fallos) goto fin;
    capa *c = capa_de(d, 0);
    if (v->primera_pintura || !c || d->guardando || v->impresiones) return 0;
    switch (paso) {
    case 1: {
        COMPROBAR(d->guardable == KV_OK && gtk_widget_get_visible(v->notas.alternar),
                  "ofrecer anotaciones en un documento protegido editable");
        kv_vista_giro(d->vista, 90);
        d->tema = KV_SEPIA;
        actualizar(v);
        kv_nota_nueva nota = {.clase=KV_NOTA_ICONO, .caja={9, 12, 33, 36}, .color=0xffd85c, .texto="Borrador"};
        agregar_nota(v, &nota);
        COMPROBAR(hay_cambios(d), "primera edición con contraseña");
        guardar_en(v, copia, false);
        break;
    }
    case 2:
        necesita_clave(copia);
        COMPROBAR(!hay_cambios(d) && !g_strcmp0(d->ruta, KV_PDF_PROTEGIDO) &&
                  gtk_widget_get_mapped(v->abrir_copia), "guardar conserva el original abierto y ofrece la copia");
        gtk_widget_grab_focus(v->hoja);
        cambiar_foco(v, true);
        COMPROBAR(gtk_window_get_focus(GTK_WINDOW(v->marco)) == v->abrir_copia, "Mayús+F6 llega a la copia");
        if (fallos) goto fin;
        anterior = d;
        gtk_button_clicked(GTK_BUTTON(v->abrir_copia));
        break;
    case 3:
        COMPROBAR(d != anterior && !g_strcmp0(d->ruta, copia) && d->tema == KV_SEPIA &&
                  kv_vista_giro_actual(d->vista) == 90, "abrir la copia conservando giro y tema");
        COMPROBAR(buscar_nota(c->notas, c->n_notas, "Borrador") > 0, "encontrar la nota en la copia");
        anterior = d;
        activar(v, "recargar");
        break;
    case 4: {
        int id = buscar_nota(c->notas, c->n_notas, "Borrador");
        COMPROBAR(d != anterior && id > 0 && kv_vista_giro_actual(d->vista) == 90, "recargar la copia protegida");
        if (fallos) goto fin;
        modificar_nota(v, 0, id, "Revisión final", -1, false);
        float w, h;
        kv_doc_tam(d->pdf, 0, &w, &h);
        const kv_punto puntos[] = {{.25f*w, .45f*h}, {.60f*w, .55f*h}, {.75f*w, .45f*h}};
        kv_nota_nueva trazo = {.clase=KV_NOTA_TRAZO, .puntos=puntos, .n_puntos=3,
                               .color=0xec12ea, .grosor=.025f*MIN(w, h)};
        agregar_nota(v, &trazo);
        COMPROBAR(hay_cambios(d), "seguir editando tras recargar");
        guardar_en(v, final, false);
        imprimir(v, impresion);
        break;
    }
    default: {
        if (d->preparando_fondo || d->relevo) return 0;
        COMPROBAR(!hay_cambios(d) && d->fondo && d->aspecto_visible == d->aspecto,
                  "dibujar el fondo con la nota revisada");
        verificar_nota(d->fondo);
        necesita_clave(final);
        kv_err err;
        kv_doc *pdf = kv_doc_abrir_clave(final, -1, "clavé", &err);
        verificar_nota(pdf);
        if (pdf) kv_doc_cerrar(pdf);
        pdf = kv_doc_abrir(impresion, &err);
        COMPROBAR(pdf && kv_doc_paginas(pdf) == d->paginas, "exportar la edición a través de GTK");
        if (pdf) {
            verificar_impresion(pdf);
            kv_doc_cerrar(pdf);
        }
        goto fin;
    }
    }
    paso++;
    if (!fallos) return 0;
fin:
    gtk_widget_destroy(v->marco);
    *otra = NULL;
    g_remove(copia); g_remove(final); g_remove(impresion);
    g_free(copia); g_free(final); g_free(impresion);
    return fallos ? -1 : 1;
}
