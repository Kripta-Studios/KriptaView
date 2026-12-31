/* SPDX-License-Identifier: AGPL-3.0-only */
/* Los totales son una vista de los cambios. No forman parte del historial
 * ni se envían a guardar: el núcleo los vuelve a calcular al escribir. */
#include "lector.h"

typedef struct calculo {
    guint64 revision;
    GHashTable *campos, *totales;
} calculo;

void avisar_calculo(ventana *v, const capa *c) {
    documento *d = v->doc;
    if (d->aviso_calculo || !d->cambios || !g_hash_table_size(d->cambios) ||
        gtk_widget_get_mapped(v->abrir_copia)) return;
    for (int i = 0; i < c->n_campos; i++) {
        if (!(c->campos[i].marcas & KV_CAMPO_SIN_CALCULAR)) continue;
        d->aviso_calculo = true;
        aviso(v, T("Algunos campos de este formulario no se pueden calcular. Revisa los totales antes de guardar."));
        return;
    }
}

static void calcular(documento *d, gpointer datos) {
    calculo *p = datos;
    int n = 0;
    kv_cambio *valores = valores_campos(p->campos, &n);
    kv_calculado *lista = NULL;
    int k = kv_doc_calcular(d->pdf, valores, n, &lista);
    g_free(valores);
    if (k) {
        p->totales = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
        for (int i = 0; i < k; i++)
            g_hash_table_replace(p->totales, g_strdup(lista[i].nombre), g_strdup(lista[i].valor));
    }
    kv_calculados_liberar(lista, k);
}

static void liberar(gpointer datos) {
    calculo *p = datos;
    g_hash_table_unref(p->campos);
    if (p->totales) g_hash_table_unref(p->totales);
    g_free(p);
}

static void pedir_calculo(ventana *v);

static void mostrar(ventana *v, documento *d, gpointer datos) {
    calculo *p = datos;
    d->calculando = false;
    if (p->revision != d->revision_campos) {
        pedir_calculo(v);
        return;
    }
    d->calculados = g_steal_pointer(&p->totales);
    d->version_campos++;
    gtk_widget_queue_draw(v->hoja);
    refrescar_campos_lectura(v);
}

/* Como máximo un cálculo en curso por documento. Si se edita o deshace
 * mientras tanto, al terminar solo se pide el estado más reciente. */
static void pedir_calculo(ventana *v) {
    documento *d = v->doc;
    if (d->calculando || !d->cambios || !g_hash_table_size(d->cambios)) return;
    calculo *p = g_new0(calculo, 1);
    p->revision = d->revision_campos;
    p->campos = copiar_cambios(d);
    d->calculando = true;
    tarea(v, d, p, calcular, mostrar, liberar);
}

void recalcular(ventana *v) {
    documento *d = v->doc;
    g_clear_pointer(&d->calculados, g_hash_table_unref);
    d->version_campos++;
    pedir_calculo(v);
    refrescar_campos_lectura(v);
    for (guint i = 0; i < G_N_ELEMENTS(d->capas) && !d->aviso_calculo; i++)
        if (d->capas[i]) avisar_calculo(v, d->capas[i]);
}
