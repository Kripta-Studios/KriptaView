/* SPDX-License-Identifier: AGPL-3.0-only */
#include "orden.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* El mismo máximo que kv_doc_copiar_paginas. Se comprueba antes de
 * desplegar los intervalos repetidos. Un estado ocupa hasta 9 MiB. */
enum { MAX_HOJAS = 1 << 20 };

static orden *fallo(const char **error, const char *motivo) {
    *error = motivo;
    return NULL;
}

size_t orden_bytes(int n) {
    return sizeof(orden) + (size_t)n * (sizeof(kv_copiada) + 1);
}

static orden *crear(int originales, int n, const char **error) {
    *error = NULL;
    if (originales <= 0 || n <= 0)
        return fallo(error, "La copia tiene que incluir al menos una página.");
    if (originales > MAX_HOJAS || n > MAX_HOJAS)
        return fallo(error, "El organizador admite hasta 1.048.576 páginas.");
    orden *o = calloc(1, orden_bytes(n));
    if (!o) return fallo(error, "Falta memoria para organizar las páginas.");
    o->originales = originales;
    o->n = n;
    o->sel = (unsigned char *)(o->hojas + n);
    return o;
}

orden *orden_inicial(int originales, int actual, const char **error) {
    orden *o = crear(originales, originales, error);
    if (!o) return NULL;
    for (int i = 0; i < originales; i++) o->hojas[i].pagina = i;
    o->sel[actual >= 0 && actual < originales ? actual : 0] = 1;
    return o;
}

static orden *contar(orden *o, const char **error) {
    unsigned char *vistas = calloc((size_t)o->originales, 1);
    if (!vistas) {
        free(o);
        return fallo(error, "Falta memoria para contar las páginas.");
    }
    o->omitidas = o->originales;
    for (int i = 0; i < o->n; i++) {
        int p = o->hojas[i].pagina;
        if (vistas[p]) o->repetidas++;
        else { vistas[p] = 1; o->omitidas--; }
    }
    free(vistas);
    return o;
}

static const char *espacios(const char *s) {
    return s + strspn(s, " \t\r\n");
}

static int numero(const char **p) {
    const char *s = espacios(*p);
    int n = 0;
    while (*s >= '0' && *s <= '9') {
        n = n * 10 + *s++ - '0';
        if (n > MAX_HOJAS) return 0;
    }
    *p = espacios(s);
    return n;
}

/* Dos pasadas. Se comprueba la longitud antes de reservar y desplegar
 * los intervalos. También se aceptan la raya y el guion medio al pegar. */
static int leer(int originales, const char *s, kv_copiada *hojas, int base, const char **error) {
    int n = 0;
    for (;;) {
        int a = numero(&s), b = a;
        if (*s == '-') { s++; b = numero(&s); }
        else if (!strncmp(s, "–", 3) || !strncmp(s, "—", 3)) {
            s += 3;
            b = numero(&s);
        }
        if (!a || !b || a > originales || b > originales) {
            *error = "Usa números de página del PDF original, empezando por 1.";
            return 0;
        }
        int largo = abs(a - b) + 1;
        if (largo > MAX_HOJAS - n) {
            *error = "La copia supera las 1.048.576 páginas.";
            return 0;
        }
        if (hojas) for (int i = 0; i < largo; i++)
            hojas[n + i].pagina = base + a - 1 + (a <= b ? i : -i);
        n += largo;
        if (!*s) return n;
        if (*s++ != ',') {
            *error = "Separa las páginas con comas. Para un intervalo usa un guion.";
            return 0;
        }
    }
}

orden *orden_desde_pdf(const orden *o, int base, int paginas, const char *texto, bool agregar, const char **error) {
    if (base < 0 || paginas < 1 || paginas > o->originales || base > o->originales - paginas)
        return fallo(error, "Elige un PDF de la lista.");
    int n = leer(paginas, texto, NULL, 0, error);
    if (!n) return NULL;
    int pos = agregar ? o->n : 0;
    orden *r = crear(o->originales, pos+n, error);
    if (!r) return NULL;
    if (pos) memcpy(r->hojas, o->hojas, (size_t)pos * sizeof(kv_copiada));
    leer(paginas, texto, r->hojas + pos, base, error);
    memset(r->sel + pos, 1, agregar ? (size_t)n : 1);
    return contar(r, error);
}

orden *orden_intervalos(int originales, const char *texto, const char **error) {
    orden inicio = {.originales=originales};
    return orden_desde_pdf(&inicio, 0, originales, texto, false, error);
}

orden *orden_agregar_pdf(const orden *o, int paginas, const char **error) {
    if (paginas < 1) return fallo(error, "El PDF que quieres añadir no contiene páginas.");
    if (paginas > MAX_HOJAS - o->originales)
        return fallo(error, "Los PDF de origen suman más de 1.048.576 páginas.");
    orden *r = crear(o->originales + paginas, o->n + paginas, error);
    if (!r) return NULL;
    memcpy(r->hojas, o->hojas, (size_t)o->n * sizeof(kv_copiada));
    for (int i = 0; i < paginas; i++) r->hojas[o->n+i].pagina = o->originales + i;
    memset(r->sel + o->n, 1, (size_t)paginas);
    r->omitidas = o->omitidas;
    r->repetidas = o->repetidas;
    return r;
}

static void intercambiar(orden *o, int i, int j) {
    kv_copiada t = o->hojas[j];
    o->hojas[j] = o->hojas[i];
    o->hojas[i] = t;
    o->sel[i] = 0;
    o->sel[j] = 1;
}

orden *orden_cambiar(const orden *o, paso_orden paso, int destino, const char **error) {
    int k = 0, primera = -1;
    for (int i = 0; i < o->n; i++) if (o->sel[i]) {
        if (!k) primera = i;
        k++;
    }
    if (!k) return fallo(error, "Selecciona las páginas que quieres cambiar.");
    if (paso == OR_MOVER && (destino < 0 || destino > o->n - k))
        return fallo(error, "Elige una posición en la que quepa toda la selección.");
    int n = o->n;
    if (paso == OR_QUITAR) n -= k;
    if (paso == OR_EXTRAER) n = k;
    if (paso == OR_DUPLICAR) n += k;
    orden *r = crear(o->originales, n, error);
    if (!r) return NULL;
    if (paso == OR_EXTRAER || paso == OR_QUITAR) {
        for (int i = 0, j = 0; i < o->n; i++)
            if (!!o->sel[i] == (paso == OR_EXTRAER)) r->hojas[j++] = o->hojas[i];
        r->sel[paso == OR_EXTRAER ? 0 : primera < n ? primera : n - 1] = 1;
        return contar(r, error);
    }
    if (paso == OR_DUPLICAR) {
        /* Repite cada tramo en el sitio y selecciona sus copias. */
        for (int i = 0, j = 0; i < o->n;) {
            if (!o->sel[i]) { r->hojas[j++] = o->hojas[i++]; continue; }
            int a = i;
            while (i < o->n && o->sel[i]) i++;
            int m = i - a;
            for (int t = 0; t < 2; t++, j += m)
                memcpy(r->hojas + j, o->hojas + a, (size_t)m * sizeof(kv_copiada));
            memset(r->sel + j - m, 1, (size_t)m);
        }
        r->omitidas = o->omitidas;
        r->repetidas = o->repetidas + k;
        return r;
    }
    r->omitidas = o->omitidas;
    r->repetidas = o->repetidas;
    if (paso == OR_MOVER) {
        int a = destino, b = 0;
        for (int i = 0; i < n; i++) {
            if (b == destino) b += k;
            r->hojas[o->sel[i] ? a++ : b++] = o->hojas[i];
        }
        memset(r->sel + destino, 1, (size_t)k);
        return r;
    }
    memcpy(r->hojas, o->hojas, (size_t)n * sizeof(kv_copiada));
    memcpy(r->sel, o->sel, (size_t)n);
    if (paso == OR_SUBIR) {
        for (int i = 1; i < n; i++)
            if (r->sel[i] && !r->sel[i-1]) intercambiar(r, i, i-1);
    } else if (paso == OR_BAJAR) {
        for (int i = n - 2; i >= 0; i--)
            if (r->sel[i] && !r->sel[i+1]) intercambiar(r, i, i+1);
    } else {
        for (int i = 0; i < n; i++) if (r->sel[i])
            r->hojas[i].giro = (r->hojas[i].giro + (paso == OR_HORARIO ? 90 : 270)) % 360;
    }
    return r;
}

static void retirar(orden_historia *h, int i) {
    h->bytes -= orden_bytes(h->estados[i]->n);
    free(h->estados[i]);
}

void orden_olvidar(orden_historia *h) {
    for (int i = 0; i < h->n; i++) retirar(h, i);
    *h = (orden_historia){0};
}

int orden_recordar(orden_historia *h, orden *o) {
    if (h->n) {
        const orden *antes = h->estados[h->actual];
        if (antes->originales == o->originales && antes->n == o->n &&
            !memcmp(antes->hojas, o->hojas, (size_t)o->n * sizeof(kv_copiada))) {
            free(o);
            return 0;
        }
        while (h->n > h->actual + 1) retirar(h, --h->n);
    }
    size_t suma = orden_bytes(o->n);
    while (h->n && (h->n == OR_ESTADOS || h->bytes + suma > 32u * 1024u * 1024u)) {
        retirar(h, 0);
        h->n--;
        memmove(h->estados, h->estados + 1, (size_t)h->n * sizeof *h->estados);
    }
    h->actual = h->n++;
    h->estados[h->actual] = o;
    h->bytes += suma;
    return 1;
}

orden *orden_recuperar(orden_historia *h, int paso) {
    if (paso < -h->actual || paso >= h->n - h->actual) return NULL;
    h->actual += paso;
    return h->estados[h->actual];
}
