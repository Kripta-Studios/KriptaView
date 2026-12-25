/* SPDX-License-Identifier: AGPL-3.0-only */
#include "KVFisica.h"

#include <math.h>

static const double CEDE = 0.55;            /* lo mismo que en UIScrollView */
static const double FRENO = -2.0020026706730793; /* ln(0,998) por milisegundo: UIScrollViewDecelerationRateNormal, por segundo */
static const double MUELLE = 10.9;          /* amortiguado sin oscilar: vuelve en medio segundo */

double kvf_goma(double b, double lado) {
    if (lado <= 0.0 || b == 0.0) return 0.0;
    return copysign((1.0 - 1.0 / (fabs(b) * CEDE / lado + 1.0)) * lado, b);
}

static double goma_al_reves(double t, double lado) {
    double x = fmin(fabs(t) / lado, 0.99);
    return copysign((1.0 / (1.0 - x) - 1.0) * lado / CEDE, t);
}

void kvf_parar(kvf_eje *e) { *e = (kvf_eje){0}; }

void kvf_tomar(kvf_eje *e, double lado) {
    double t = e->tira;
    kvf_parar(e);
    if (lado <= 0.0 || fabs(t) < 0.5) return;
    e->tira = t;
    e->bruto = goma_al_reves(t, lado);
}

double kvf_arrastrar(kvf_eje *e, double d, double lado) {
    if (e->bruto == 0.0 || d * e->bruto >= 0.0) return d;
    double b = e->bruto + d;
    if (b * e->bruto <= 0.0) {
        e->bruto = e->tira = 0.0;
        return b;
    }
    e->bruto = b;
    e->tira = kvf_goma(b, lado);
    return 0.0;
}

void kvf_sobra(kvf_eje *e, double resto, double lado) {
    e->bruto += resto;
    e->tira = kvf_goma(e->bruto, lado);
}

static void muelle(kvf_eje *e, double v) {
    e->fase = KVF_MUELLE;
    e->x0 = e->tira;
    e->v0 = v;
    e->t = 0.0;
    e->bruto = 0.0;
}

bool kvf_soltar(kvf_eje *e, double v, double minima) {
    if (e->tira != 0.0) {
        muelle(e, v * e->tira > 0.0 ? 0.0 : v); /* tirando hacia fuera, el dedo ya iba frenado por la goma */
    } else if (fabs(v) >= minima) {
        e->fase = KVF_INERCIA;
        e->v = v;
    } else {
        kvf_parar(e);
    }
    return e->fase != KVF_QUIETO;
}

double kvf_paso(kvf_eje *e, double dt) {
    if (dt <= 0.0) return 0.0;
    if (e->fase == KVF_INERCIA) {
        double k = exp(FRENO * dt), d = e->v * (k - 1.0) / FRENO;
        e->v *= k;
        if (fabs(e->v) < 24.0) kvf_parar(e);
        return d;
    }
    if (e->fase == KVF_MUELLE) {
        e->t += dt;
        double c = e->v0 + MUELLE * e->x0, x = exp(-MUELLE * e->t);
        double antes = e->x0;
        e->tira = (e->x0 + c * e->t) * x;
        e->v = (c - MUELLE * (e->x0 + c * e->t)) * x;
        /* con prisa hacia dentro cruzaría el borde: ahí se queda */
        if ((antes != 0.0 && e->tira * antes <= 0.0) || (fabs(e->tira) < 0.5 && fabs(e->v) < 24.0)) kvf_parar(e);
    }
    return 0.0;
}

void kvf_choque(kvf_eje *e) { muelle(e, e->v); }

double kvf_curva(double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    double u = 1.0 - t;
    return 1.0 - u * u * u * u;
}

double kvf_foco(double x, double destino, double k) { return fabs(k - 1.0) < 1e-3 ? x : (destino - k * x) / (1.0 - k); }
