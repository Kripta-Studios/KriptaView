/* SPDX-License-Identifier: AGPL-3.0-only */
#include "lector.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void cancelar_toque(ventana *v) {
    if (v->dedo.alternar) g_source_remove(v->dedo.alternar);
    v->dedo.alternar = 0;
}

static void completa(ventana *v, bool si) {
    cancelar_toque(v);
    v->completa = si;
    if (si) gtk_window_fullscreen(GTK_WINDOW(v->marco));
    else gtk_window_unfullscreen(GTK_WINDOW(v->marco));
    gtk_widget_set_visible(v->barra, !si && !v->barra_oculta);
    if (!si) parar_vigilia(v);
    else if (!v->presentacion) renovar_vigilia(v);
}

/* Leyendo a pantalla completa la pantalla no se apaga hasta que pasan diez minutos sin tocar nada. */
static gboolean vigilar(gpointer datos) {
    ventana *v = datos;
    if (g_get_monotonic_time()-v->t_entrada < 600*G_TIME_SPAN_SECOND) return G_SOURCE_CONTINUE;
    v->vigilia = 0;
    if (!v->presentacion) permitir_reposo(v);
    return G_SOURCE_REMOVE;
}

void renovar_vigilia(ventana *v) {
    v->t_entrada = g_get_monotonic_time();
    if (!v->completa || v->presentacion || v->vigilia) return;
    if (!v->inhibicion)
        v->inhibicion = gtk_application_inhibit(GTK_APPLICATION(g_application_get_default()), GTK_WINDOW(v->marco),
                                                GTK_APPLICATION_INHIBIT_IDLE, T("Lectura a pantalla completa"));
    v->vigilia = g_timeout_add_seconds(30, vigilar, v);
}

void parar_vigilia(ventana *v) {
    if (v->vigilia) g_source_remove(v->vigilia);
    v->vigilia = 0;
    if (!v->presentacion) permitir_reposo(v);
}

void permitir_reposo(ventana *v) {
    if (!v->inhibicion) return;
    gtk_application_uninhibit(GTK_APPLICATION(g_application_get_default()), v->inhibicion);
    v->inhibicion = 0;
}

void presentar(ventana *v, bool si) {
    documento *d = v->doc;
    if (!d || v->presentacion == si || (si && preparando_anotacion(v))) return;
    if (si) {
        cerrar_hoja(v);
        parar_vigilia(v);
    }
    v->presentacion = si;
    int p = kv_vista_pagina(d->vista);
    if (si) {
        cerrar_anotador(v);
        v->inhibicion = gtk_application_inhibit(GTK_APPLICATION(g_application_get_default()),
            GTK_WINDOW(v->marco), GTK_APPLICATION_INHIBIT_IDLE, T("Presentación de un documento"));
        cerrar_busqueda(v);
        quitar_seleccion(v);
        v->modo_antes = d->modo;
        v->columnas_antes = d->columnas;
        v->ajuste_antes = kv_vista_ajuste_actual(d->vista);
        v->zoom_antes = kv_vista_zoom_actual(d->vista);
        v->completa_antes = v->completa;
        v->panel_antes = gtk_widget_get_visible(v->lateral);
        d->modo = KV_PAGINA;
        d->columnas = 1;
    } else {
        permitir_reposo(v);
        d->modo = v->modo_antes;
        d->columnas = v->columnas_antes;
    }
    completa(v, si || v->completa_antes);
    gtk_widget_set_visible(v->lateral, !si && v->panel_antes);
    if (!si && v->panel_antes) cargar_adjuntos(v);
    kv_vista_modo(d->vista, d->modo, d->columnas, d->portada);
    if (si || v->ajuste_antes != KV_LIBRE) kv_vista_ajustar(d->vista, si ? KV_AJUSTE_PAGINA : v->ajuste_antes);
    else kv_vista_zoom(d->vista, v->zoom_antes, v->ancho/2.f, v->alto/2.f);
    kv_vista_ir_pagina(d->vista, p);
    gtk_widget_grab_focus(v->hoja);
    if (si) quitar_volver(v);
    estado_flotante(v);
    actualizar(v);
}

static void soltar_memoria(documento *d, gpointer nada) {
    (void)nada;
    kv_doc_soltar_memoria(d->pdf);
}

/* Minimizada no se ve nada: se queda con lo justo, y al volver se dibuja otra vez. Wayland no avisa de que lo está. */
static void dormir(ventana *v, bool si) {
    if (si == v->dormida) return;
    v->dormida = si;
    documento *d = v->doc;
    if (!d) return;
    kv_teselas_tope(d->teselas, si ? 8 * MIB : TOPE_TESELAS);
    if (si) tarea(v, d, NULL, soltar_memoria, NULL, NULL);
    else gtk_widget_queue_draw(v->hoja);
}

static gboolean estado_ventana(GtkWidget *w, GdkEventWindowState *e, ventana *v) {
    (void)w;
    if (e->changed_mask & GDK_WINDOW_STATE_ICONIFIED) dormir(v, !!(e->new_window_state & GDK_WINDOW_STATE_ICONIFIED));
    if (!(e->changed_mask & GDK_WINDOW_STATE_FULLSCREEN)) return FALSE;
    bool si = !!(e->new_window_state & GDK_WINDOW_STATE_FULLSCREEN);
    if (si == v->completa) return FALSE;
    /* El gestor de ventanas también puede sacar al lector de una
     * presentación, sin pasar por F11 o Esc. */
    if (!si && v->presentacion) {
        v->completa_antes = false;
        presentar(v, false);
    }
    v->completa = si;
    gtk_widget_set_visible(v->barra, !si && !v->barra_oculta);
    if (si) renovar_vigilia(v);
    else parar_vigilia(v);
    return FALSE;
}

static void abrir_capas(ventana *v) {
    if (!gtk_widget_get_visible(v->opcionales.panel)) return;
    if (!gtk_widget_get_visible(v->lateral)) alternar_panel(v);
    gtk_stack_set_visible_child(GTK_STACK(v->paneles), v->opcionales.panel);
    gtk_widget_grab_focus(v->opcionales.arbol);
}

void activar(ventana *v, const char *accion) {
    if (!strcmp(accion, "abrir")) { elegir(v); return; }
    if (!strcmp(accion, "atajos")) { atajos(v); return; }
    if (!strcmp(accion, "acerca")) { acerca_de(v); return; }
    if (!strcmp(accion, "inicio")) { con_cambios(v, IR_AL_INICIO); return; }
    if (!strcmp(accion, "completa") && !v->doc) { completa(v, !v->completa); return; }
    if (!g_strcmp0(accion, "cerrar")) { gtk_window_close(GTK_WINDOW(v->marco)); return; }
    documento *d = v->doc;
    if (!d) return;
    /* Lo que lleva el foco a otra parte no puede dejarlo detrás de un panel abierto. */
    static const char *const fuera[] = {"buscar", "panel", "leer", "elementos", "adjuntos", "capas", "dibujar", "nota", NULL};
    if (g_strv_contains(fuera, accion)) cerrar_hoja(v);
    kv_vista *a = d->vista;
    float x = v->ancho/2.f, y = v->alto/2.f;
    if (!strcmp(accion, "anterior")) paso(v, -1);
    else if (!strcmp(accion, "leer")) abrir_lectura(v, false);
    else if (!strcmp(accion, "elementos")) abrir_lectura(v, true);
    else if (!strcmp(accion, "adjuntos")) abrir_adjuntos(v);
    else if (!strcmp(accion, "buscar")) iniciar_busqueda(v);
    else if (!strcmp(accion, "imprimir")) imprimir(v, NULL);
    else if (!strcmp(accion, "guardar")) guardar_cambios(v, SEGUIR);
    else if (!strcmp(accion, "guardar-copia")) guardar_copia(v, SEGUIR);
    else if (!strcmp(accion, "carpeta")) con_cambios(v, ENSENAR_CARPETA);
    else if (!strcmp(accion, "dibujar")) elegir_util(v, KV_NOTA_TRAZO);
    else if (!strcmp(accion, "nota")) elegir_util(v, KV_NOTA_ICONO);
    else if (!strcmp(accion, "ajustes")) { ajustes_lectura(v); return; }
    else if (!strcmp(accion, "capas")) abrir_capas(v);
    else if (!strcmp(accion, "organizar")) organizar_paginas(v);
    else if (!strcmp(accion, "deshacer")) deshacer_edicion(v, false);
    else if (!strcmp(accion, "rehacer")) deshacer_edicion(v, true);
    else if (!strcmp(accion, "propiedades")) propiedades(v);
    else if (!strcmp(accion, "firmas")) ver_firmas(v, 0, -1);
    else if (!strcmp(accion, "cerrar-busqueda")) cerrar_busqueda(v);
    else if (!strcmp(accion, "anterior-resultado")) recorrer_busqueda(v, -1);
    else if (!strcmp(accion, "siguiente-resultado")) recorrer_busqueda(v, 1);
    else if (!strcmp(accion, "siguiente")) paso(v, 1);
    else if (!strcmp(accion, "mas")) kv_vista_zoom_paso(a, 1, x, y);
    else if (!strcmp(accion, "menos")) kv_vista_zoom_paso(a, -1, x, y);
    else if (!strcmp(accion, "ancho")) ajustar(v, KV_AJUSTE_ANCHO);
    else if (!strcmp(accion, "pagina")) ajustar(v, KV_AJUSTE_PAGINA);
    else if (!strcmp(accion, "auto")) ajustar(v, KV_AJUSTE_AUTO);
    else if (!strcmp(accion, "panel")) alternar_panel(v);
    else if (!strcmp(accion, "marcar")) marcar_pagina(v);
    else if (*accion == 'z') kv_vista_zoom(a, atoi(accion+1)/100.f, x, y);
    else if (!strcmp(accion, "girar") || !strcmp(accion, "antigiro")) {
        int giro = !strcmp(accion, "girar") ? 90 : 270;
        kv_vista_giro(a, (kv_vista_giro_actual(a)+giro)%360);
        gtk_widget_queue_draw(v->miniaturas);
    } else if (!strcmp(accion, "modo") || !strcmp(accion, "doble") || !strcmp(accion, "portada")) {
        if (v->presentacion) presentar(v, false);
        preferencias *p = ajustes_de(v);
        if (!strcmp(accion, "modo")) p->modo = d->modo = d->modo == KV_PAGINA ? KV_CONTINUO : KV_PAGINA;
        else if (!strcmp(accion, "portada")) {
            p->portada = d->portada = !d->portada;
            p->doble = d->doble = true;
        } else p->doble = d->doble = !d->doble;
        p->modificado = true;
        aplicar_disposicion(v, true);
    } else if (!strcmp(accion, "tema")) {
        cambiar_papel(v, d->tema < KV_INVERTIR ? (kv_tema)(d->tema+1) : KV_CLARO);
    } else if (!strcmp(accion, "completa")) {
        if (v->presentacion) presentar(v, false);
        else completa(v, !v->completa);
    } else if (!strcmp(accion, "presentar")) presentar(v, !v->presentacion);
    else if (!strcmp(accion, "recargar")) {
        if (d->version_firmada)
            aviso(v, T("La versión firmada es una copia fija. Para ver el archivo actual, ábrelo con Ctrl+O."));
        else abrir(v, d->ruta, NULL);
    }
    actualizar(v);
}

kv_nota_clase tecla_anotar(guint k, bool may) {
    if (may && k == GDK_KEY_h) return KV_NOTA_RESALTADO;
    if (!may && k == GDK_KEY_u) return KV_NOTA_SUBRAYADO;
    if (may && k == GDK_KEY_x) return KV_NOTA_TACHADO;
    if (may && k == GDK_KEY_m) return KV_NOTA_ICONO;
    if (may && k == GDK_KEY_p) return KV_NOTA_TRAZO;
    return KV_NOTA_OTRA;
}

static gboolean tecla(GtkWidget *w, GdkEventKey *ev, ventana *v) {
    (void)w;
    cancelar_toque(v);
    renovar_vigilia(v);
    guint k = gdk_keyval_to_lower(ev->keyval);
    bool ctrl = ev->state & GDK_CONTROL_MASK, alt = ev->state & GDK_MOD1_MASK, may = ev->state & GDK_SHIFT_MASK;
    GtkWidget *foco = gtk_window_get_focus(GTK_WINDOW(v->marco));
    if (tecla_hoja(v, k, may)) return TRUE;
    if (gtk_widget_get_visible(v->velo)) return FALSE;
    if (k == GDK_KEY_F1 || (ctrl && k == GDK_KEY_question)) { atajos(v); return TRUE; }
    if (k == GDK_KEY_F11) { activar(v, "completa"); return TRUE; }
    if (alt && !ctrl && k == GDK_KEY_Home) { activar(v, "inicio"); return TRUE; }
    if (ctrl && may && !alt && k == GDK_KEY_o && v->doc) { organizar_paginas(v); return TRUE; }
    if (ctrl && k == GDK_KEY_o) { elegir(v); return TRUE; }
    if (ctrl && k == GDK_KEY_w) { activar(v, "cerrar"); return TRUE; }
    if (!v->doc) return FALSE;
    documento *d = v->doc;
    if (k == GDK_KEY_F6) { cambiar_foco(v, may); return TRUE; }
    if (k == GDK_KEY_F7 || k == GDK_KEY_F8) { abrir_lectura(v, k == GDK_KEY_F8); return TRUE; }
    if (k == GDK_KEY_F12 && !v->presentacion) { ver_firmas(v, 0, -1); return TRUE; }
    if (k == GDK_KEY_Escape) {
        if (cancelar_copia(v)) return TRUE;
        if (salir_anotador(v)) return TRUE;
        if (gtk_widget_get_visible(v->buscar)) cerrar_busqueda(v);
        else if (GTK_IS_EDITABLE(foco)) gtk_widget_grab_focus(v->hoja);
        else if (quitar_seleccion(v)) return TRUE;
        else if (v->presentacion) presentar(v, false);
        else if (v->completa) completa(v, false);
        else if (v->barra_oculta) { v->barra_oculta = false; gtk_widget_show(v->barra); }
        else return FALSE;
        return TRUE;
    }
    if (ctrl && alt && k == GDK_KEY_g) {
        if (v->presentacion) presentar(v, false);
        v->flotante_oculta = false;
        estado_flotante(v);
        gtk_widget_show(v->flotante);
        gtk_revealer_set_reveal_child(GTK_REVEALER(v->flotante), TRUE);
        if (!gtk_widget_get_visible(v->pagina)) alternar_panel(v); /* no cabía */
        gtk_widget_show(v->pagina);
        gtk_widget_grab_focus(v->pagina);
        gtk_editable_select_region(GTK_EDITABLE(v->pagina), 0, -1);
        return TRUE;
    }
    if (ctrl && !alt && k == GDK_KEY_f) { iniciar_busqueda(v); return TRUE; }
    bool intro = k == GDK_KEY_Return || k == GDK_KEY_KP_Enter;
    if (ctrl && may && !alt && k == GDK_KEY_i) { elegir_imagen(v); return TRUE; }
    if (ctrl && may && !alt && k == GDK_KEY_d) { dibujar_firma(v, -1, (kv_rect){0}); return TRUE; }
    if ((ctrl && k == GDK_KEY_i) || (alt && intro)) { propiedades(v); return TRUE; }
    if (ctrl && !may && k == GDK_KEY_p) { imprimir(v, NULL); return TRUE; }
    if (ctrl && k == GDK_KEY_s) { activar(v, may ? "guardar-copia" : "guardar"); return TRUE; }
    if (foco == v->hoja && !ctrl && !alt && tecla_posicion(v, k, may)) return TRUE;
    if (foco == v->hoja && intro && colocar_nota(v, -1, -1)) return TRUE;
    if (k == GDK_KEY_F3 || (ctrl && !alt && k == GDK_KEY_g) ||
        (intro && gtk_widget_get_visible(v->buscar) && (foco == v->consulta || foco == v->hoja))) {
        recorrer_busqueda(v, may ? -1 : 1);
        return TRUE;
    }
    if (GTK_IS_EDITABLE(foco) || GTK_IS_TEXT_VIEW(foco) ||
        (GTK_IS_LABEL(foco) && gtk_label_get_selectable(GTK_LABEL(foco)))) return FALSE;
    if (alt) {
        if (k == GDK_KEY_Left) kv_vista_atras(d->vista);
        else if (k == GDK_KEY_Right) kv_vista_adelante(d->vista);
        else return FALSE;
        v->mostrar_resultado = false;
        actualizar(v);
        return TRUE;
    }
    const char *accion = NULL;
    if (foco == v->hoja && (k == GDK_KEY_Menu || (may && k == GDK_KEY_F10))) {
        menu_seleccion(v, NULL);
        return TRUE;
    }
    if (ctrl) {
        kv_nota_clase clase = tecla_anotar(k, may);
        if (clase) { elegir_util(v, clase); return TRUE; }
        switch (k) {
        case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: accion = "mas"; break;
        case GDK_KEY_minus: case GDK_KEY_KP_Subtract: accion = "menos"; break;
        case GDK_KEY_0: case GDK_KEY_KP_0: accion = "z100"; break;
        case GDK_KEY_9: accion = "ancho"; break;
        case GDK_KEY_8: accion = "pagina"; break;
        case GDK_KEY_r: accion = "recargar"; break;
        case GDK_KEY_d: accion = "marcar"; break;
        case GDK_KEY_z: accion = may ? "rehacer" : "deshacer"; break;
        case GDK_KEY_y: accion = "rehacer"; break;
        case GDK_KEY_a: if (may) seleccionar_pagina(v); else seleccionar_documento(v); break;
        case GDK_KEY_c: copiar_seleccion(v); break;
        case GDK_KEY_Page_Down: accion = "siguiente"; break;
        case GDK_KEY_Page_Up: accion = "anterior"; break;
        case GDK_KEY_Home: ir_a(v, 0); break;
        case GDK_KEY_End: ir_a(v, d->paginas-1); break;
        default: return FALSE;
        }
    } else if (k == GDK_KEY_F4 || k == GDK_KEY_F9) accion = "panel";
    else if (k == GDK_KEY_F5) accion = "presentar";
    else if (foco != v->hoja) return FALSE;
    else {
        bool gg = v->dos_g && k == GDK_KEY_g && g_get_monotonic_time() - v->t_pulsado < 1000000;
        v->dos_g = false;
        int linea = 48 * v->escala;
        switch (k) {
        case GDK_KEY_g:
            if (may || gg) ir_a(v, may ? d->paginas-1 : 0);
            else { v->dos_g = true; v->t_pulsado = g_get_monotonic_time(); }
            break;
        case GDK_KEY_slash: accion = "buscar"; break;
        case GDK_KEY_Home: ir_a(v, 0); break;
        case GDK_KEY_End: ir_a(v, d->paginas-1); break;
        case GDK_KEY_r: accion = may ? "antigiro" : "girar"; break;
        case GDK_KEY_i: accion = "tema"; break;
        case GDK_KEY_c: accion = "modo"; break;
        case GDK_KEY_d: accion = may ? "portada" : "doble"; break;
        case GDK_KEY_s: if (v->notas.activo) salir_anotador(v); v->mano = false; break;
        case GDK_KEY_h: if (v->notas.activo) salir_anotador(v); v->mano = true; break;
        case GDK_KEY_n: accion = "siguiente"; break;
        case GDK_KEY_p: accion = "anterior"; break;
        case GDK_KEY_w: accion = "ancho"; break;
        case GDK_KEY_Left: case GDK_KEY_Right: {
            double ancho;
            kv_vista_posicion(d->vista, NULL, NULL, &ancho, NULL);
            int signo = k == GDK_KEY_Left ? -1 : 1;
            if (ancho <= v->ancho || v->presentacion) paso(v, signo);
            else desplazar(v, signo * linea, 0, false);
            break;
        }
        case GDK_KEY_Up: case GDK_KEY_Down: case GDK_KEY_k: case GDK_KEY_j: {
            int signo = k == GDK_KEY_Up || k == GDK_KEY_k ? -1 : 1;
            if (v->presentacion) paso(v, signo);
            else desplazar(v, 0, signo * linea, true);
            break;
        }
        case GDK_KEY_Page_Down: case GDK_KEY_Page_Up: case GDK_KEY_space: {
            int signo = k == GDK_KEY_Page_Up || (k == GDK_KEY_space && may) ? -1 : 1;
            if (v->presentacion) paso(v, signo);
            else desplazar(v, 0, signo * v->alto * .9, true);
            break;
        }
        default: return FALSE;
        }
    }
    if (accion) activar(v, accion);
    return TRUE;
}

static gboolean avanzar(GtkWidget *w, GdkFrameClock *reloj, ventana *v) {
    (void)w;
    gint64 ahora = gdk_frame_clock_get_frame_time(reloj);
    double dt = CLAMP((ahora-v->ultimo)/1e6, 0., .05);
    v->ultimo = ahora;
    if (!v->doc || hypot(v->vx, v->vy) < 12.) {
        v->inercia = 0;
        v->vx = v->vy = 0;
        return G_SOURCE_REMOVE;
    }
    double dx = v->vx * dt, dy = v->vy * dt, rx, ry;
    kv_vista_desplazar(v->doc->vista, dx, dy, &rx, &ry);
    double freno = exp(-6.5*dt);
    v->vx = fabs(rx) > .01 ? 0 : v->vx * freno;
    v->vy = fabs(ry) > .01 ? 0 : v->vy * freno;
    actualizar(v);
    return G_SOURCE_CONTINUE;
}

static void frenar(ventana *v) {
    if (v->inercia) gtk_widget_remove_tick_callback(v->hoja, v->inercia);
    v->inercia = 0;
    v->vx = v->vy = 0;
}

void detener_gestos(ventana *v) {
    cancelar_toque(v);
    interrumpir_posicion(v);
    if (v->dedo.moviendo) parar_seleccion(v);
    ocultar_acciones(v);
    frenar(v);
    v->t_rueda = 0;
    if (v->fin_gesto) g_source_remove(v->fin_gesto);
    v->fin_gesto = 0;
    v->en_gesto = v->arrastre = v->toque_breve = false;
}

static void iniciar_arrastre(ventana *v, double x, double y) {
    frenar(v);
    v->px = x;
    v->py = y;
    v->arrastre = true;
    v->ultimo = g_get_monotonic_time();
}

static void arrastrar(ventana *v, double x, double y) {
    if (!v->arrastre || !v->doc || v->en_gesto) return;
    double dx = (v->px-x)*v->escala, dy = (v->py-y)*v->escala;
    gint64 ahora = g_get_monotonic_time();
    double dt = MAX(0.004, (ahora-v->ultimo) / 1e6);
    v->vx = .4*v->vx + .6*dx/dt;
    v->vy = .4*v->vy + .6*dy/dt;
    v->px = x;
    v->py = y;
    v->ultimo = ahora;
    desplazar(v, dx, dy, false);
}

static void iniciar_tacto(GtkGestureDrag *g, double x, double y, ventana *v) {
    (void)g;
    if (!v->doc || v->en_gesto) return;
    cancelar_toque(v);
    ocultar_acciones(v);
    if (colocando(v)) {
        frenar(v);
        v->arrastre = false;
        v->toque_x = x;
        v->toque_y = y;
        pulsar_posicion(v, x, y);
        return;
    }
    if (tocar_tirador(v, x, y)) {
        frenar(v);
        v->arrastre = false;
        return;
    }
    if (v->notas.activo) {
        frenar(v);
        v->toque_x = x;
        v->toque_y = y;
        if (iniciar_trazo(v, x, y)) return;
        if (v->notas.activo <= KV_NOTA_TACHADO) {
            GdkEventButton e = {.type=GDK_BUTTON_PRESS, .button=1, .x=x, .y=y};
            v->notas.seleccion_tactil = clic_texto(v, &e);
            return;
        }
    }
    iniciar_arrastre(v, x, y);
}

static void tacto(GtkGestureDrag *g, double dx, double dy, ventana *v) {
    if (arrastrar_nota(v, v->toque_x+dx, v->toque_y+dy, false)) return;
    if (v->notas.trazo) {
        mover_trazo(v, v->toque_x+dx, v->toque_y+dy, false);
        return;
    }
    if (v->dedo.moviendo || v->notas.seleccion_tactil) {
        GdkEventMotion e = {.type=GDK_MOTION_NOTIFY, .x=v->toque_x+dx, .y=v->toque_y+dy};
        mover_texto(v, &e);
        return;
    }
    if (v->toque_breve) {
        if (!gtk_drag_check_threshold(v->hoja, 0, 0, (int)dx, (int)dy)) return;
        v->toque_breve = false;
    }
    double x, y;
    if (fabs(dy) > 12) ver_flotante(v, false);
    if (gtk_gesture_drag_get_start_point(g, &x, &y)) arrastrar(v, x+dx, y+dy);
}

/* Al cancelar una secuencia GTK también emite drag-end. Descartar antes
 * el trazo o el arrastre para que ese final no confirme una edición. */
static void interrumpir_tacto(GtkGesture *g, GdkEventSequence *secuencia, ventana *v) {
    (void)g; (void)secuencia;
    v->arrastre = v->toque_breve = false;
    frenar(v);
    cancelar_toque(v);
    cancelar_trazo(v);
    interrumpir_posicion(v);
    if (v->notas.seleccion_tactil || v->dedo.palabra) quitar_seleccion(v);
    else if (v->dedo.moviendo) {
        v->ancla = v->dedo.inicio;
        v->extremo = v->dedo.fin;
        parar_seleccion(v);
        if (v->marco) gtk_widget_queue_draw(v->hoja);
    }
    v->notas.seleccion_tactil = false;
}

static void soltar_tacto(GtkGestureDrag *g, double dx, double dy, ventana *v) {
    (void)g;
    if (arrastrar_nota(v, v->toque_x+dx, v->toque_y+dy, true)) return;
    if (v->notas.trazo) {
        mover_trazo(v, v->toque_x+dx, v->toque_y+dy, true);
        return;
    }
    if (v->dedo.moviendo || v->notas.seleccion_tactil) {
        bool tirador = v->dedo.moviendo;
        v->notas.seleccion_tactil = false;
        GdkEventButton e = {.type=GDK_BUTTON_RELEASE, .button=1, .x=v->toque_x+dx, .y=v->toque_y+dy};
        soltar_texto(v, &e);
        if (tirador) mostrar_acciones(v);
        return;
    }
    if (!v->arrastre) return;
    v->arrastre = false;
    gint64 ahora = g_get_monotonic_time();
    gboolean animaciones = TRUE;
    g_object_get(gtk_widget_get_settings(v->hoja), "gtk-enable-animations", &animaciones, NULL);
    if (animaciones && !v->en_gesto && ahora-v->ultimo < 85000 && hypot(v->vx, v->vy) > 90) {
        v->ultimo = ahora;
        v->inercia = gtk_widget_add_tick_callback(v->hoja, (GtkTickCallback)avanzar, v, NULL);
    } else frenar(v);
}

void velocidad_rueda(ventana *v, double dy) {
    gint64 ahora = g_get_monotonic_time();
    double dt = CLAMP((ahora-v->t_rueda)/1e6, .008, .067);
    v->t_rueda = ahora;
    frenar(v);
    v->vy = dy / dt;
}

static gboolean rueda(GtkWidget *w, GdkEventScroll *e, ventana *v) {
    (void)w;
    if (!v->doc) return FALSE;
    cancelar_toque(v);
    renovar_vigilia(v);
    v->raton_x = e->x;
    v->raton_y = e->y;
    double dx = 0, dy = 0;
    bool suave = gdk_event_get_scroll_deltas((GdkEvent *)e, &dx, &dy);
    if (suave && gdk_event_is_scroll_stop_event((GdkEvent *)e)) {
        v->rueda_acumulada = 0;
        v->t_cambio = 0;
        return TRUE;
    }
    if (!suave) {
        dx = (e->direction == GDK_SCROLL_RIGHT) - (e->direction == GDK_SCROLL_LEFT);
        dy = (e->direction == GDK_SCROLL_DOWN) - (e->direction == GDK_SCROLL_UP);
    }
    frenar(v);
    if ((e->state & GDK_CONTROL_MASK) && dy) {
        double x = e->x*v->escala, y = e->y*v->escala;
        if (suave) {
            double z = kv_vista_zoom_actual(v->doc->vista) * exp(-.16*dy);
            kv_vista_zoom(v->doc->vista, z, x, y);
        } else kv_vista_zoom_paso(v->doc->vista, dy < 0 ? 1 : -1, x, y);
        actualizar(v);
    } else if (v->presentacion) {
        gint64 ahora = g_get_monotonic_time();
        if (dy && ahora-v->t_pulsado > 250000) { paso(v, dy < 0 ? -1 : 1); v->t_pulsado = ahora; }
    } else {
        if (e->state & GDK_SHIFT_MASK) { dx += dy; dy = 0; }
        double unidad = v->escala * (suave ? 44. : 68.);
        GdkDevice *origen = gdk_event_get_source_device((GdkEvent *)e);
        bool panel = suave && origen && gdk_device_get_source(origen) == GDK_SOURCE_TOUCHPAD;
        bool umbral = panel && v->doc->modo == KV_PAGINA && dy;
        double antes = 0;
        gint64 ahora = g_get_monotonic_time();
        if (umbral) {
            kv_vista_posicion(v->doc->vista, NULL, &antes, NULL, NULL);
            if (ahora-v->t_rueda > 180000 || v->rueda_acumulada*dy < 0) v->rueda_acumulada = 0;
        }
        if (dy) ver_flotante(v, false);
        velocidad_rueda(v, dy * unidad);
        /* GDK puede entregar cada muesca de una rueda como desplazamiento
         * suave. En el panel táctil, en cambio, un gesto genera muchos. */
        desplazar(v, dx*unidad, dy*unidad, !panel);
        if (umbral) {
            double luego;
            kv_vista_posicion(v->doc->vista, NULL, &luego, NULL, NULL);
            if (fabs(luego-antes) > .5) v->rueda_acumulada = 0;
            else v->rueda_acumulada += dy;
            if (fabs(v->rueda_acumulada) >= 1.4 && ahora-v->t_cambio > 280000) {
                v->t_cambio = ahora;
                v->rueda_acumulada = 0;
                desplazar(v, 0, dy*unidad, true);
            }
        }
    }
    return TRUE;
}

static void pinza_iniciar(GtkGesture *g, GdkEventSequence *seq, ventana *v) {
    (void)seq;
    if (!v->doc) return;
    detener_gestos(v);
    cancelar_trazo(v);
    if (v->notas.seleccion_tactil) {
        quitar_seleccion(v);
        v->notas.seleccion_tactil = false;
    }
    v->en_gesto = true;
    v->inicio_zoom = kv_vista_zoom_actual(v->doc->vista);
    kv_vista_posicion(v->doc->vista, &v->x_gesto, &v->y_gesto, NULL, NULL);
    gtk_gesture_get_bounding_box_center(g, &v->px, &v->py);
}

static void pinza_cambiar(GtkGestureZoom *g, double escala, ventana *v) {
    if (!v->doc || !v->en_gesto || !isfinite(escala) || escala <= 0.) return;
    double x = v->px, y = v->py;
    gtk_gesture_get_bounding_box_center(GTK_GESTURE(g), &x, &y);
    kv_vista_zoom(v->doc->vista, v->inicio_zoom * escala, v->px*v->escala, v->py*v->escala);
    desplazar(v, (v->px-x)*v->escala, (v->py-y)*v->escala, false);
    v->px = x;
    v->py = y;
}

static void pinza_fin(GtkGesture *g, GdkEventSequence *seq, ventana *v) {
    (void)g; (void)seq;
    v->en_gesto = false;
    actualizar(v);
}

static void pinza_cancelar(GtkGesture *g, GdkEventSequence *seq, ventana *v) {
    if (v->doc && v->en_gesto) {
        kv_vista_zoom(v->doc->vista, v->inicio_zoom, 0, 0);
        kv_vista_poner(v->doc->vista, v->x_gesto, v->y_gesto);
    }
    pinza_fin(g, seq, v);
}

static void pulsacion_larga(GtkGestureLongPress *g, double x, double y, ventana *v) {
    (void)g;
    if (!v->doc || v->en_gesto || v->dedo.moviendo || v->notas.activo || !v->toque_breve) return;
    cancelar_toque(v);
    frenar(v);
    v->arrastre = v->toque_breve = false;
    gtk_widget_grab_focus(v->hoja);
    if (v->presentacion) presentar(v, false);
    else mantener_pulsado(v, x, y);
}

static void tocar(GtkGestureMultiPress *g, int veces, double x, double y, ventana *v) {
    (void)g;
    cancelar_toque(v);
    v->toque_breve = false;
    if (!v->doc || v->en_gesto || v->dedo.moviendo || colocando(v)) return;
    if (v->notas.activo == KV_NOTA_TRAZO || (v->notas.activo && v->notas.activo <= KV_NOTA_TACHADO)) return;
    if (veces == 1 || v->presentacion) {
        v->toque_x = x;
        v->toque_y = y;
        v->toque_breve = true;
        return;
    }
    if (veces != 2) return;
    quitar_seleccion(v);
    kv_vista *a = v->doc->vista;
    float z = kv_vista_zoom_actual(a);
    if (v->zoom_doble > 0) {
        kv_vista_zoom(a, v->zoom_doble, x*v->escala, y*v->escala);
        v->zoom_doble = 0;
    } else {
        v->zoom_doble = z;
        if (!encuadrar_bloque(v, x, y)) kv_vista_zoom(a, z*2, x*v->escala, y*v->escala);
    }
    actualizar(v);
}

static gboolean alternar_cabecera(gpointer datos) {
    ventana *v = datos;
    v->dedo.alternar = 0;
    if (!v->marco || !v->doc || v->presentacion ||
        gtk_window_get_focus(GTK_WINDOW(v->marco)) != v->hoja) return G_SOURCE_REMOVE;
    if (v->completa) {
        v->barra_oculta = false;
        completa(v, false);
    } else {
        v->barra_oculta = !v->barra_oculta;
        gtk_widget_set_visible(v->barra, !v->barra_oculta);
    }
    v->flotante_oculta = v->barra_oculta;
    estado_flotante(v);
    return G_SOURCE_REMOVE;
}

static void fin_toque(GtkGestureMultiPress *g, int veces, double x, double y, ventana *v) {
    (void)g; (void)veces;
    bool breve = v->toque_breve;
    v->toque_breve = false;
    if (!breve || !v->doc || v->en_gesto ||
        gtk_drag_check_threshold(v->hoja, v->toque_x, v->toque_y, x, y)) return;
    frenar(v);
    gtk_widget_grab_focus(v->hoja);
    if (v->presentacion) paso(v, x*v->escala < v->ancho/3. ? -1 : 1);
    else if (!colocar_nota(v, x, y) && !tocar_seleccion(v, x, y) &&
             !quitar_seleccion(v) && !abrir_elemento(v, x, y)) {
        /* No mover la hoja bajo la segunda pulsación de un doble toque. */
        gint ms = 250;
        g_object_get(gtk_widget_get_settings(v->hoja), "gtk-double-click-time", &ms, NULL);
        v->dedo.alternar = g_timeout_add(MAX(ms, 1), alternar_cabecera, v);
    }
}

/* La goma del lápiz, o la punta con su botón apretado. */
static bool es_goma(GdkEventButton *e) {
    GdkDevice *origen = gdk_event_get_source_device((GdkEvent *)e);
    GdkInputSource s = origen ? gdk_device_get_source(origen) : GDK_SOURCE_MOUSE;
    /* El botón se puede apretar antes de apoyar la punta. */
    return s == GDK_SOURCE_ERASER || (s == GDK_SOURCE_PEN && (e->button != 1 || (e->state & (GDK_BUTTON2_MASK | GDK_BUTTON3_MASK))));
}

static gboolean presionar(GtkWidget *w, GdkEventButton *e, ventana *v) {
    if (!v->doc || gdk_event_get_pointer_emulated((GdkEvent *)e)) return FALSE;
    renovar_vigilia(v);
    cancelar_toque(v);
    gtk_widget_grab_focus(w);
    frenar(v);
    if (v->presentacion && (e->button == 1 || e->button == 3)) {
        /* GTK añade 2BUTTON_PRESS y 3BUTTON_PRESS después del clic real. */
        if (e->type == GDK_BUTTON_PRESS) paso(v, e->button == 1 ? 1 : -1);
        return TRUE;
    }
    if (e->button == 1 && colocando(v)) {
        if (e->type == GDK_BUTTON_PRESS) pulsar_posicion(v, e->x, e->y);
        return TRUE;
    }
    if (e->type == GDK_BUTTON_PRESS && es_goma(e) && iniciar_goma(v, e->x, e->y)) return TRUE;
    if (e->button == 1 && e->type == GDK_BUTTON_PRESS &&
        (iniciar_trazo(v, e->x, e->y) || colocar_nota(v, e->x, e->y))) return TRUE;
    if (e->button == 1 && v->notas.activo == KV_NOTA_TRAZO) return TRUE;
    if (e->button == 2 || (e->button == 1 && v->mano)) {
        iniciar_arrastre(v, e->x, e->y);
        return TRUE;
    }
    return clic_texto(v, e);
}

static gboolean movimiento(GtkWidget *w, GdkEventMotion *e, ventana *v) {
    (void)w;
    if (!v->doc || gdk_event_get_pointer_emulated((GdkEvent *)e)) return FALSE;
    renovar_vigilia(v);
    raton_en_hoja(v, e->x, e->y);
    if (v->notas.goma) { mover_goma(v, e->x, e->y, false); return TRUE; }
    if (v->notas.trazo) { mover_trazo(v, e->x, e->y, false); return TRUE; }
    if (!v->arrastre) return mover_texto(v, e);
    arrastrar(v, e->x, e->y);
    return TRUE;
}

static gboolean soltar(GtkWidget *w, GdkEventButton *e, ventana *v) {
    (void)w;
    if (!v->doc || gdk_event_get_pointer_emulated((GdkEvent *)e)) return FALSE;
    if (v->notas.goma) { mover_goma(v, e->x, e->y, true); return TRUE; }
    if (e->button == 1 && v->notas.trazo) { mover_trazo(v, e->x, e->y, true); return TRUE; }
    if (!v->arrastre) return soltar_texto(v, e);
    v->arrastre = false;
    frenar(v);
    actualizar(v);
    return TRUE;
}

/* Los cuatro reconocedores reciben los contactos en la fase de captura.
 * Impedir que después GTK convierta el primer dedo en un clic de ratón
 * y empiece otra selección o active un enlace durante el arrastre. */
static gboolean contacto(GtkWidget *w, GdkEventTouch *e, ventana *v) {
    (void)w; (void)e;
    if (v->doc) renovar_vigilia(v);
    return TRUE;
}

void configurar_entrada(ventana *v) {
    gtk_widget_add_events(v->hoja, GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_BUTTON_PRESS_MASK |
        GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_TOUCH_MASK | GDK_TOUCHPAD_GESTURE_MASK);
    g_signal_connect(v->marco, "key-press-event", G_CALLBACK(tecla), v);
    g_signal_connect(v->marco, "window-state-event", G_CALLBACK(estado_ventana), v);
    g_signal_connect(v->hoja, "scroll-event", G_CALLBACK(rueda), v);
    g_signal_connect(v->hoja, "button-press-event", G_CALLBACK(presionar), v);
    g_signal_connect(v->hoja, "button-release-event", G_CALLBACK(soltar), v);
    g_signal_connect(v->hoja, "motion-notify-event", G_CALLBACK(movimiento), v);
    v->pinza = gtk_gesture_zoom_new(v->hoja);
    g_signal_connect(v->pinza, "begin", G_CALLBACK(pinza_iniciar), v);
    g_signal_connect(v->pinza, "scale-changed", G_CALLBACK(pinza_cambiar), v);
    g_signal_connect(v->pinza, "end", G_CALLBACK(pinza_fin), v);
    g_signal_connect(v->pinza, "cancel", G_CALLBACK(pinza_cancelar), v);
    v->toque = gtk_gesture_multi_press_new(v->hoja);
    gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(v->toque), TRUE);
    g_signal_connect(v->toque, "pressed", G_CALLBACK(tocar), v);
    g_signal_connect(v->toque, "released", G_CALLBACK(fin_toque), v);
    v->deslizar = gtk_gesture_drag_new(v->hoja);
    gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(v->deslizar), TRUE);
    g_signal_connect(v->deslizar, "drag-begin", G_CALLBACK(iniciar_tacto), v);
    g_signal_connect(v->deslizar, "drag-update", G_CALLBACK(tacto), v);
    g_signal_connect(v->deslizar, "cancel", G_CALLBACK(interrumpir_tacto), v);
    g_signal_connect(v->deslizar, "drag-end", G_CALLBACK(soltar_tacto), v);
    v->dedo.larga = gtk_gesture_long_press_new(v->hoja);
    gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(v->dedo.larga), TRUE);
    g_signal_connect(v->dedo.larga, "pressed", G_CALLBACK(pulsacion_larga), v);
    GtkGesture *gestos[] = {v->pinza, v->toque, v->deslizar, v->dedo.larga};
    for (guint i = 0; i < G_N_ELEMENTS(gestos); i++)
        gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(gestos[i]), GTK_PHASE_CAPTURE);
    g_signal_connect(v->hoja, "touch-event", G_CALLBACK(contacto), v);
}
