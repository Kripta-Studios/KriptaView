/* SPDX-License-Identifier: AGPL-3.0-only */
#include "orden.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXIGIR(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static const char *error;

static int igual(kv_copiada a, kv_copiada b) {
    return a.pagina == b.pagina && a.giro == b.giro;
}

static void comprobar(const orden *o) {
    int diferentes = 0, seleccionadas = 0;
    EXIGIR(o && !error && o->n > 0);
    for (int i = 0; i < o->n; i++) {
        kv_copiada a = o->hojas[i];
        EXIGIR(a.pagina >= 0 && a.pagina < o->originales);
        EXIGIR(a.giro >= 0 && a.giro % 90 == 0 && a.giro < 360);
        int j = 0;
        while (j < i && o->hojas[j].pagina != a.pagina) j++;
        diferentes += j == i;
        seleccionadas += !!o->sel[i];
    }
    EXIGIR(seleccionadas > 0);
    EXIGIR(o->omitidas == o->originales - diferentes);
    EXIGIR(o->repetidas == o->n - diferentes);
}

static orden *cambiar(const orden *o, paso_orden paso, int destino) {
    orden *r = orden_cambiar(o, paso, destino, &error);
    comprobar(r);
    return r;
}

static void intervalos(void) {
    const char *mal[] = {"", " ", "0", "7", "1,", ",1", "3 4", "1 2-3", "-1", "1-",
        "2-4-1", "2--4", "2,7", "2–0", "4-8", "3;4", "3.2", "999999999999999999999"};
    for (size_t i = 0; i < sizeof mal / sizeof *mal; i++)
        EXIGIR(!orden_intervalos(6, mal[i], &error) && error);
    EXIGIR(!orden_intervalos(1048576, "1-1048576, 1", &error) && error);
    orden *tope = orden_intervalos(1048576, "1048576-1", &error);
    EXIGIR(tope && !error && tope->n == 1048576 && !tope->omitidas && !tope->repetidas);
    EXIGIR(tope->hojas[0].pagina == 1048575 && !tope->hojas[1048575].pagina);
    EXIGIR(!orden_cambiar(tope, OR_DUPLICAR, 0, &error) && error);
    free(tope);
    EXIGIR(!orden_inicial(0, 0, &error) && error);
    orden *o = orden_intervalos(6, " \t3 - 1 ,\n5, 2–3,  06—6 ", &error);
    comprobar(o);
    int paginas[] = {2, 1, 0, 4, 1, 2, 5};
    EXIGIR(o->n == 7 && o->omitidas == 1 && o->repetidas == 2);
    for (int i = 0; i < o->n; i++) EXIGIR(o->hojas[i].pagina == paginas[i]);
    o->sel[1] = o->sel[4] = 1;
    orden *r = cambiar(o, OR_ANTIHORARIO, 0);
    orden *d = cambiar(r, OR_DUPLICAR, 0);
    int duplicadas[] = {2, 1, 2, 1, 0, 4, 1, 1, 2, 5};
    EXIGIR(d->n == 10 && d->repetidas == 5 && d->omitidas == 1);
    for (int i = 0; i < d->n; i++) {
        EXIGIR(d->hojas[i].pagina == duplicadas[i]);
        EXIGIR(d->hojas[i].giro == (i < 4 || i == 6 || i == 7 ? 270 : 0));
        EXIGIR(!!d->sel[i] == (i == 2 || i == 3 || i == 7));
    }
    orden *q = cambiar(d, OR_QUITAR, 0);
    EXIGIR(q->n == r->n);
    for (int i = 0; i < r->n; i++) EXIGIR(igual(q->hojas[i], r->hojas[i]));
    free(q);
    free(d);
    free(r);
    free(o);
}

static void todas(int n) {
    orden *o = orden_inicial(n, n - 1, &error);
    comprobar(o);
    EXIGIR(o->sel[n-1]);
    for (int i = 0; i < n; i++) {
        o->sel[i] = 0;
        o->hojas[i].giro = (i % 4) * 90;
    }
    EXIGIR(!orden_cambiar(o, OR_SUBIR, 0, &error) && error);
    for (int m = 1; m < 1 << n; m++) {
        int si[10], no[10], k = 0, t = 0;
        for (int i = 0; i < n; i++) {
            o->sel[i] = (m >> i) & 1;
            if (o->sel[i]) si[k++] = i;
            else no[t++] = i;
        }
        orden *a = cambiar(o, OR_EXTRAER, 0);
        EXIGIR(a->n == k);
        for (int j = 0; j < k; j++) EXIGIR(igual(a->hojas[j], o->hojas[si[j]]));
        free(a);
        if (t) {
            a = cambiar(o, OR_QUITAR, 0);
            EXIGIR(a->n == t);
            for (int j = 0; j < t; j++) EXIGIR(igual(a->hojas[j], o->hojas[no[j]]));
            free(a);
        } else EXIGIR(!orden_cambiar(o, OR_QUITAR, 0, &error) && error);
        a = cambiar(o, OR_DUPLICAR, 0);
        EXIGIR(a->n == n + k);
        orden *b = cambiar(a, OR_QUITAR, 0);
        EXIGIR(b->n == n);
        for (int j = 0; j < n; j++) EXIGIR(igual(b->hojas[j], o->hojas[j]));
        free(b);
        free(a);
        EXIGIR(!orden_cambiar(o, OR_MOVER, -1, &error) && error);
        EXIGIR(!orden_cambiar(o, OR_MOVER, t + 1, &error) && error);
        for (int pos = 0; pos <= t; pos++) {
            a = cambiar(o, OR_MOVER, pos);
            EXIGIR(a->n == n);
            for (int i = 0; i < n; i++) {
                int dentro = i >= pos && i < pos + k;
                int j = dentro ? si[i - pos] : no[i < pos ? i : i - k];
                EXIGIR(!!a->sel[i] == dentro && igual(a->hojas[i], o->hojas[j]));
            }
            free(a);
        }
        for (int paso = -1; paso <= 1; paso += 2) {
            a = cambiar(o, paso == -1 ? OR_SUBIR : OR_BAJAR, 0);
            for (int j = 0; j < k; j++) {
                int libre = paso == -1 ? si[j] > j : si[j] < t + j;
                int p = si[j] + libre * paso;
                EXIGIR(a->sel[p] && igual(a->hojas[p], o->hojas[si[j]]));
            }
            for (int i = 0, j = 0; i < n; i++) if (!a->sel[i]) {
                EXIGIR(j < t && igual(a->hojas[i], o->hojas[no[j]]));
                j++;
            }
            free(a);
        }
        a = cambiar(o, OR_HORARIO, 0);
        b = cambiar(a, OR_ANTIHORARIO, 0);
        for (int i = 0; i < n; i++) {
            EXIGIR(o->hojas[i].pagina == i && o->hojas[i].giro == (i % 4) * 90);
            EXIGIR(o->sel[i] == ((m >> i) & 1));
            EXIGIR(a->hojas[i].giro == ((i + o->sel[i]) % 4) * 90);
            EXIGIR(igual(b->hojas[i], o->hojas[i]));
        }
        free(b);
        free(a);
    }
    free(o);
}

static void historial(void) {
    orden_historia h = {0};
    EXIGIR(!orden_recuperar(&h, 0));
    orden *a = orden_inicial(3, 0, &error);
    EXIGIR(a && orden_recordar(&h, a));
    for (int i = 0; i < 145; i++) {
        orden *b = orden_cambiar(a, OR_HORARIO, 0, &error);
        EXIGIR(b && orden_recordar(&h, b));
        a = b;
    }
    EXIGIR(h.n == OR_ESTADOS && h.actual == 100 && h.bytes == 101 * orden_bytes(3));
    EXIGIR(!orden_recuperar(&h, 1));
    for (int i = 0; i < 100; i++) {
        a = orden_recuperar(&h, -1);
        EXIGIR(a && a->hojas[0].giro == (144 - i) % 4 * 90);
    }
    EXIGIR(!orden_recuperar(&h, -1));
    EXIGIR(!orden_recordar(&h, cambiar(a, OR_SUBIR, 0)) && h.n == OR_ESTADOS);
    a = orden_recuperar(&h, 1);
    EXIGIR(a && a->hojas[0].giro == 180);
    EXIGIR(orden_recordar(&h, cambiar(a, OR_BAJAR, 0)));
    EXIGIR(h.n == 3 && !orden_recuperar(&h, 1));
    orden_olvidar(&h);
    EXIGIR(h.n == 0 && !h.bytes);
    a = orden_inicial(100000, 905, &error);
    EXIGIR(a && orden_recordar(&h, a));
    for (int i = 0; i < 48; i++) {
        a = orden_cambiar(a, OR_BAJAR, 0, &error);
        EXIGIR(a && orden_recordar(&h, a));
    }
    EXIGIR(h.n < 49 && h.n > 10 && h.bytes <= 32u * 1024u * 1024u);
    EXIGIR(h.bytes == (size_t)h.n * orden_bytes(100000));
    orden_olvidar(&h);
}

static void varios_pdf(void) {
    orden_historia h = {0};
    orden *a = orden_intervalos(4, "3,2,2", &error);
    comprobar(a);
    EXIGIR(orden_recordar(&h, a));
    EXIGIR(!orden_agregar_pdf(a, 0, &error) && error);
    EXIGIR(!orden_agregar_pdf(a, 1048573, &error) && error);
    orden *b = orden_agregar_pdf(a, 3, &error);
    comprobar(b);
    EXIGIR(orden_recordar(&h, b) && b->originales == 7 && b->n == 6);
    EXIGIR(b->omitidas == 2 && b->repetidas == 1);
    for (int i = 0; i < 6; i++) {
        EXIGIR(b->hojas[i].pagina == (i < 3 ? a->hojas[i].pagina : i+1));
        EXIGIR(!!b->sel[i] == (i >= 3));
    }
    orden *r = cambiar(b, OR_HORARIO, 0);
    EXIGIR(orden_recordar(&h, r));
    orden *m = cambiar(r, OR_MOVER, 1);
    EXIGIR(orden_recordar(&h, m));
    int posiciones[] = {2,4,5,6,1,1};
    for (int i = 0; i < m->n; i++) {
        EXIGIR(m->hojas[i].pagina == posiciones[i]);
        EXIGIR(m->hojas[i].giro == (i >= 1 && i <= 3 ? 90 : 0));
    }
    /* Misma página local en dos archivos. */
    orden *x = orden_desde_pdf(m, 4, 3, "3-1, 2", false, &error);
    comprobar(x);
    EXIGIR(x->n == 4 && x->hojas[0].pagina == 6 && x->hojas[3].pagina == 5 && x->repetidas == 1);
    orden *y = orden_desde_pdf(x, 0, 4, "3-1", true, &error);
    comprobar(y);
    EXIGIR(y->n == 7 && y->hojas[4].pagina == 2 && y->hojas[6].pagina == 0 && y->repetidas == 1);
    for (int i = 0; i < y->n; ++i) EXIGIR(y->sel[i] == (i >= 4));
    EXIGIR(!orden_desde_pdf(y, 4, 3, "4", true, &error) && error);
    EXIGIR(!orden_desde_pdf(y, 5, 3, "1", false, &error) && error);
    EXIGIR(!orden_desde_pdf(y, -1, 2, "2", false, &error) && error);
    EXIGIR(!orden_desde_pdf(y, 1, 0, "1", false, &error) && error);
    free(x);
    free(y);
    EXIGIR(orden_recuperar(&h, -3) == a && orden_recuperar(&h, 1) == b);
    EXIGIR(orden_recuperar(&h, -1) == a);
    orden *c = orden_agregar_pdf(a, 1, &error);
    comprobar(c);
    EXIGIR(orden_recordar(&h, c) && !orden_recuperar(&h, 1) && c->originales == 5);
    orden *d = orden_agregar_pdf(c, 2, &error);
    comprobar(d);
    EXIGIR(orden_recordar(&h, d) && d->hojas[5].pagina == 6 && h.n == 3);
    orden_olvidar(&h);
}

int main(void) {
    varios_pdf();
    historial();
    intervalos();
    for (int n = 1; n <= 10; n++) todas(n);
    return 0;
}
