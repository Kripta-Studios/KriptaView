/* SPDX-License-Identifier: AGPL-3.0-only */
/* Formatos y cálculos de formularios sin intérprete de JavaScript.
 *
 * Acrobat escribe en cada campo una llamada a sus funciones AF*, y con eso basta para casi todos los totales, importes y
 * fechas. Se reconoce el guion entero o nada: si hay algo más, no se toca el campo. */
#include "kv_calculo.h"
#include "kv_escribir.h"

/* ==================== Piezas del guion ==================== */

enum { TOPE_CADENA = 128, HONDO = 32 };

typedef enum pieza { P_FIN, P_NOMBRE, P_NUMERO, P_CADENA, P_SIGNO, P_MAL } pieza;

typedef struct lector {
    const char *s;
    pieza p;
    char t[TOPE_CADENA]; /* nombre o cadena */
    double x;
    char c;              /* signo */
} lector;

static bool letra(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$'; }
static bool cifra(char c) { return c >= '0' && c <= '9'; }
static bool blanco(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static double leer_double(const char **s) {
    double x = 0.0;
    *s = (const char *)bp_leer_numero((const uint8_t *)*s, (const uint8_t *)*s + strlen(*s), &x, NULL);
    return x;
}

static bool leer_cadena(lector *l) {
    char fin = *l->s++;
    kv_buf b = {.s = l->t, .cap = sizeof(l->t)}; /* se corta antes de que tenga que crecer */
    while (*l->s && *l->s != fin) {
        const uint8_t *p = (const uint8_t *)l->s;
        if (b.n + 8 >= b.cap) return false;
        if (*p == '\\') {
            uint32_t u = p[1];
            int n = u == 'u' ? 4 : u == 'x' ? 2 : 0;
            if (!u) return false;
            p += 2;
            if (u == 'n' || u == 'r' || u == 't') u = ' ';
            if (n) u = 0;
            for (; n > 0; n--, p++) {
                int h = cifra((char)*p) ? *p - '0' : (*p | 32) >= 'a' && (*p | 32) <= 'f' ? (*p | 32) - 'a' + 10 : -1;
                if (h < 0) return false;
                u = u << 4 | (uint32_t)h;
            }
            kv_buf_car(&b, u);
        } else {
            kv_buf_car(&b, kv_utf8_leer(&p, p + strlen((const char *)p)));
        }
        l->s = (const char *)p;
    }
    l->t[b.n] = 0;
    return *l->s++ == fin;
}

static void seguir(lector *l) {
    for (;;) {
        while (blanco(*l->s)) l->s++;
        if (l->s[0] != '/' || (l->s[1] != '/' && l->s[1] != '*')) break;
        const char *f = l->s[1] == '/' ? strpbrk(l->s, "\r\n") : strstr(l->s + 2, "*/");
        l->s = !f ? l->s + strlen(l->s) : l->s[1] == '/' ? f : f + 2;
    }
    char c = *l->s;
    l->c = 0;
    if (!c) {
        l->p = P_FIN;
    } else if (letra(c)) {
        size_t n = 0;
        while (letra(*l->s) || cifra(*l->s)) {
            if (n + 1 < sizeof(l->t)) l->t[n++] = *l->s;
            l->s++;
        }
        l->t[n] = 0;
        l->p = P_NOMBRE;
    } else if (cifra(c) || (c == '.' && cifra(l->s[1]))) {
        l->x = leer_double(&l->s);
        l->p = P_NUMERO;
    } else if (c == '"' || c == '\'') {
        l->p = leer_cadena(l) ? P_CADENA : P_MAL;
    } else {
        l->c = c;
        l->s++;
        l->p = P_SIGNO;
    }
}

static bool signo(lector *l, char c) {
    if (l->p != P_SIGNO || l->c != c) return false;
    seguir(l);
    return true;
}

static bool nombre(lector *l, const char *t) {
    if (l->p != P_NOMBRE || strcmp(l->t, t) != 0) return false;
    seguir(l);
    return true;
}

static bool acaba(lector *l) {
    while (signo(l, ';')) {}
    return l->p == P_FIN;
}

/* ==================== Números ==================== */

/* Lo guardado: el punto y la coma valen para los decimales; si están los dos, el último. false si no es un número. */
static bool numero(const char *s, double *x) {
    char t[64];
    size_t n = 0;
    const char *punto = strrchr(s, '.'), *coma = strrchr(s, ','), *dec = !punto || (coma && coma > punto) ? coma : punto;
    bool hay = false, negativo = false;
    if (dec && strchr(s, *dec) != dec) dec = NULL; /* repetido: separa miles */
    for (; *s; s++) {
        if (cifra(*s)) {
            if (n + 1 >= sizeof(t)) return false;
            t[n++] = *s;
            hay = true;
        } else if (s == dec) {
            t[n++] = '.';
        } else if (*s == '-' || *s == '(') {
            if (hay) return false;
            negativo = true;
        } else if (hay && letra(*s)) {
            return false;
        }
        /* lo demás: miles, espacios, moneda y paréntesis */
    }
    t[n] = 0;
    const char *p = t;
    *x = hay ? leer_double(&p) : 0.0;
    if (negativo) *x = -*x;
    return hay && isfinite(*x);
}

/* Con separador de miles: ¿lo son todos los `c` de `s`? */
static bool son_miles(const char *s, char c) {
    const char *p = strchr(s, c);
    size_t antes = 0;
    for (const char *q = p; q && q > s && cifra(q[-1]); q--) antes++;
    if (!p || antes == 0 || antes > 3) return false;
    for (; p; p = *p == c ? p : NULL)
        for (int i = 0; i < 4; i++, p++)
            if (i && !cifra(*p)) return false;
    return true;
}

static char *numero_a_texto(double x) {
    kv_buf b = {0};
    if (fabs(x) < 1e6) x = round(x * 1e9) / 1e9; /* sin el error de haber sumado */
    kv_esc_num(&b, x);
    return kv_buf_fin(&b);
}

/* 1.234,50 con `dec` decimales; estilos: 0 «1,234.5», 1 «1234.5», 2 «1.234,5», 3 «1234,5», 4 «1'234.5». */
static void cifras(kv_buf *b, double x, int dec, int estilo) {
    char t[40];
    double e = pow(10.0, dec), v = floor(fabs(x) * e * (1.0 + 1e-14) + 0.5); /* 1,005 son 1,01 aunque en binario falte un poco */
    int n = snprintf(t, sizeof(t), "%0*.0f", dec + 1, v), ent = n - dec;
    for (int i = 0; i < ent; i++) {
        if (i && (ent - i) % 3 == 0 && estilo % 2 == 0) kv_buf_car(b, estilo == 0 ? ',' : estilo == 2 ? '.' : '\'');
        kv_buf_car(b, (uint8_t)t[i]);
    }
    if (dec > 0) kv_buf_car(b, estilo == 2 || estilo == 3 ? ',' : '.');
    kv_buf_mas(b, t + ent, (size_t)dec);
}

/* ==================== Fechas ==================== */

typedef struct fecha { int a, m, d, h, min, s; } fecha;

static const char *const MESES[12] = {"January", "February", "March", "April", "May", "June",
                                      "July", "August", "September", "October", "November", "December"};

/* El mes que se llame así, en inglés o en español; 0 si ninguno. */
static int mes(const char *s) {
    static const char en[] = "janfebmaraprmayjunjulaugsepoctnovdec", es[] = "enefebmarabrmayjunjulagosepoctnovdic";
    char t[4] = {0};
    for (int i = 0; i < 3; i++) t[i] = letra(s[i]) ? (char)(s[i] | 32) : 0;
    for (int i = 0; t[2] && i < 12; i++)
        if (memcmp(en + 3 * i, t, 3) == 0 || memcmp(es + 3 * i, t, 3) == 0) return i + 1;
    return 0;
}

/* Los números de `s`, en el orden en que los pide el patrón. */
static bool leer_fecha(const char *patron, const char *s, fecha *f) {
    int v[7], cuantas[7], n = 0;
    bool tarde = false, doce = false;
    memset(f, 0, sizeof(*f));
    while (*s) {
        if (cifra(*s)) {
            if (n == 7) return false;
            v[n] = cuantas[n] = 0;
            for (; cifra(*s); s++) {
                if (++cuantas[n] > 4) return false;
                v[n] = v[n] * 10 + (*s - '0');
            }
            n++;
        } else if (letra(*s)) {
            int m = mes(s);
            if (m) f->m = m;
            else if ((*s | 32) == 'a' || (*s | 32) == 'p') doce = true, tarde = (*s | 32) == 'p';
            while (letra(*s)) s++;
        } else {
            s++;
        }
    }
    bool mes_dicho = f->m != 0, iso = n >= 3 && cuantas[0] == 4 && strncmp(patron, "yy", 2) != 0;
    int k = 0;
    if (iso) f->a = v[k++], f->m = v[k++], f->d = v[k++];
    for (const char *p = patron; *p;) {
        char c = *p;
        int l = 1, *a = NULL;
        while (p[l] == c) l++;
        p += l;
        if (c == '\\' && *p) { p++; continue; }
        if (c == 'd') a = l <= 2 && !iso ? &f->d : NULL;
        else if (c == 'm') a = !mes_dicho && !iso ? &f->m : NULL;
        else if (c == 'y') a = !iso ? &f->a : NULL;
        else if (c == 'h' || c == 'H') a = &f->h;
        else if (c == 'M') a = &f->min;
        else if (c == 's') a = k < n ? &f->s : NULL; /* los segundos pueden faltar */
        if (!a) continue;
        if (k == n) return false;
        *a = v[k++];
        if (a == &f->a && cuantas[k - 1] <= 2) *a += *a < 50 ? 2000 : 1900;
    }
    if (doce && (f->h < 1 || f->h > 12)) return false;
    if (doce) f->h = f->h % 12 + (tarde ? 12 : 0);
    static const int dias[13] = {31, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return k == n && f->m <= 12 && (!strchr(patron, 'm') || f->m > 0) && (!strchr(patron, 'd') || f->d > 0) && f->d <= dias[f->m] &&
           (f->m != 2 || f->d < 29 || !f->a || (f->a % 4 == 0 && (f->a % 100 != 0 || f->a % 400 == 0))) &&
           f->h < 24 && f->min < 60 && f->s < 60;
}

static bool escribir_fecha(kv_buf *b, const char *patron, const fecha *f) {
    for (const char *p = patron; *p;) {
        char c = *p;
        int l = 1, doce = f->h % 12 ? f->h % 12 : 12;
        while (p[l] == c) l++;
        p += l;
        switch (c) {
        case 'd': if (l > 2) return false; kv_buf_f(b, "%0*d", l, f->d); break; /* el día de la semana */
        case 'm':
            if (l < 3) kv_buf_f(b, "%0*d", l, f->m);
            else kv_buf_f(b, "%.*s", l == 3 ? 3 : 9, MESES[f->m - 1]);
            break;
        case 'y': if (l >= 4) kv_buf_f(b, "%04d", f->a); else kv_buf_f(b, "%02d", f->a % 100); break;
        case 'H': kv_buf_f(b, "%0*d", l < 2 ? 1 : 2, f->h); break;
        case 'h': kv_buf_f(b, "%0*d", l < 2 ? 1 : 2, doce); break;
        case 'M': kv_buf_f(b, "%0*d", l < 2 ? 1 : 2, f->min); break;
        case 's': kv_buf_f(b, "%0*d", l < 2 ? 1 : 2, f->s); break;
        case 't': kv_buf_f(b, l < 2 ? "%.1s" : "%.2s", f->h < 12 ? "am" : "pm"); break;
        case '\\': if (*p) kv_buf_car(b, (uint8_t)*p++); break;
        default: while (l--) kv_buf_mas(b, &c, 1);
        }
    }
    return true;
}

/* ==================== Formatos ==================== */

typedef enum clase { F_NADA, F_NUMERO, F_PORCENTAJE, F_FECHA, F_ESPECIAL } clase;
typedef struct formato {
    clase clase;
    int dec, estilo, negativo; /* negativo: 0 «-», 1 rojo, 2 entre paréntesis, 3 las dos cosas. Especial: dec dice cuál */
    bool delante;              /* la moneda o el % */
    char texto[TOPE_CADENA];   /* moneda, o patrón de la fecha */
} formato;

static formato leer_formato(const char *js) {
    static const char *const fechas[] = {"m/d", "m/d/yy", "mm/dd/yy", "mm/yy", "d-mmm", "d-mmm-yy", "dd-mmm-yy", "yy-mm-dd", "mmm-yy",
                                         "mmmm-yy", "mmm d, yyyy", "mmmm d, yyyy", "m/d/yy h:MM tt", "m/d/yy HH:MM"};
    static const char *const horas[] = {"HH:MM", "h:MM tt", "HH:MM:ss", "h:MM:ss tt"};
    static const struct { const char *n; clase c; int minimos; } fn[] = {
        {"AFNumber_Format", F_NUMERO, 2}, {"AFPercent_Format", F_PORCENTAJE, 2}, {"AFDate_Format", F_FECHA, 1},
        {"AFDate_FormatEx", F_FECHA, 1}, {"AFTime_Format", F_FECHA, 1}, {"AFTime_FormatEx", F_FECHA, 1}, {"AFSpecial_Format", F_ESPECIAL, 1}};
    const formato nada = {F_NADA, 0, 0, 0, false, ""};
    formato f = nada;
    lector l = {.s = js};
    double x[6] = {0};
    int n = 0, cual = -1;
    if (!js) return nada;
    seguir(&l);
    for (int i = 0; l.p == P_NOMBRE && i < 7; i++)
        if (strcmp(l.t, fn[i].n) == 0) cual = i;
    if (cual < 0) return nada;
    seguir(&l);
    if (!signo(&l, '(')) return nada;
    while (!signo(&l, ')')) {
        if (n == 6 || (n && !signo(&l, ','))) return nada;
        bool menos = signo(&l, '-');
        if (l.p == P_NUMERO) x[n] = menos ? -l.x : l.x;
        else if (l.p == P_NOMBRE) x[n] = strcmp(l.t, "true") == 0;
        else if (l.p == P_CADENA) memcpy(f.texto, l.t, sizeof(f.texto));
        else return nada;
        if (l.p == P_CADENA && l.t[0] && !l.t[1] && cifra(l.t[0])) x[n] = l.t[0] - '0'; /* AFSpecial_Format("0") */
        n++;
        seguir(&l);
    }
    if (!acaba(&l) || n < fn[cual].minimos) return nada;
    f.clase = fn[cual].c;
    f.dec = (int)bp_clampd(x[0], 0.0, 15.0);
    f.estilo = (int)bp_clampd(x[1], 0.0, 4.0);
    f.negativo = f.clase == F_NUMERO ? (int)bp_clampd(x[2], 0.0, 3.0) : 0;
    f.delante = f.clase == F_NUMERO ? x[5] != 0.0 : x[2] != 0.0;
    if (f.clase == F_FECHA && fn[cual].n[strlen(fn[cual].n) - 1] != 'x') { /* un número de la lista; algunos ponen el patrón */
        const char *const *v = cual == 2 ? fechas : horas;
        int tope = cual == 2 ? 14 : 4;
        if (!f.texto[0] || cifra(f.texto[0])) {
            if (f.dec >= tope) return nada;
            snprintf(f.texto, sizeof(f.texto), "%s", v[f.dec]);
        }
    }
    if (f.clase == F_FECHA && !f.texto[0]) return nada;
    return f;
}

bool kv_formato_conocido(const char *js) { return leer_formato(js).clase != F_NADA; }

char *kv_formato_guardar(const char *js, const char *s) {
    formato f = leer_formato(js);
    double x;
    if (f.clase != F_NUMERO && f.clase != F_PORCENTAJE) return strdup(s);
    char *t = strdup(s);
    if (!t) return NULL;
    /* un solo signo que no es el de los decimales de este campo puede ser el de los miles */
    char otro = f.estilo == 2 || f.estilo == 3 ? '.' : ',';
    char decimal = otro == '.' ? ',' : '.';
    if (f.estilo != 1 && f.estilo != 3 && !strchr(t, decimal) && son_miles(t, otro))
        for (char *p = t; *p; p++)
            if (*p == otro) *p = ' ';
    bool vale = numero(t, &x) && fabs(x) < 1e15;
    if (vale && f.clase == F_PORCENTAJE && strchr(s, '%')) x /= 100.0;
    free(t);
    return vale ? numero_a_texto(x) : strdup(s);
}

char *kv_formato_editar(const char *js, const char *s) {
    formato f = leer_formato(js);
    char *t = strdup(s), *punto = t ? strchr(t, '.') : NULL;
    if (!punto || (f.clase != F_NUMERO && f.clase != F_PORCENTAJE) || (f.estilo != 2 && f.estilo != 3)) return t;
    for (const char *p = t + (*t == '-'); *p; p++)
        if (p != punto && !cifra(*p)) return t; /* no lo hemos guardado así nosotros ni Acrobat */
    *punto = ',';
    return t;
}

/* Cifras de un código postal o un teléfono, en su dibujo. */
static bool especial(kv_buf *b, int cual, const char *s) {
    static const char *const dibujo[] = {"00000", "00000-0000", "(000) 000-0000", "000-00-0000"};
    char t[16];
    int n = 0, k = 0;
    for (; *s; s++)
        if (cifra(*s)) { if (n == 15) return false; t[n++] = *s; }
        else if (letra(*s)) return false;
    if (cual > 3) return false;
    const char *d = cual == 2 && n == 7 ? "000-0000" : dibujo[cual];
    for (const char *p = d; *p; p++) k += *p == '0';
    if (k != n) return false;
    for (k = 0; *d; d++) kv_buf_mas(b, *d == '0' ? &t[k++] : d, 1);
    return true;
}

char *kv_formato_ver(const char *js, const char *s, bool *rojo) {
    formato f = leer_formato(js);
    kv_buf b = {0};
    bool bien = false;
    if (rojo) *rojo = false;
    if (f.clase == F_NUMERO || f.clase == F_PORCENTAJE) {
        double x, cero = 0.5 * pow(10.0, -f.dec);
        if ((bien = numero(s, &x) && fabs(x) < 1e15 / pow(10.0, f.dec))) {
            if (f.clase == F_PORCENTAJE) x *= 100.0;
            bool menos = x < 0.0 && fabs(x) >= cero * (1.0 - 1e-9);
            if (menos && f.negativo >= 2) kv_buf_car(&b, '(');
            else if (menos && f.negativo == 0) kv_buf_car(&b, '-');
            const char *con = f.clase == F_NUMERO ? f.texto : "%";
            if (f.delante) kv_buf_f(&b, "%s", con);
            cifras(&b, x, f.dec, f.estilo);
            if (!f.delante) kv_buf_f(&b, "%s", con);
            if (menos && f.negativo >= 2) kv_buf_car(&b, ')');
            if (rojo) *rojo = menos && f.negativo % 2 == 1;
        }
    } else if (f.clase == F_FECHA) {
        fecha q;
        bien = leer_fecha(f.texto, s, &q) && escribir_fecha(&b, f.texto, &q);
    } else if (f.clase == F_ESPECIAL) {
        bien = especial(&b, f.dec, s);
    }
    char *r = bien ? kv_buf_fin(&b) : NULL;
    if (!bien) free(b.s);
    return r ? r : strdup(s);
}

/* ==================== Cálculos ==================== */

typedef struct cuenta {
    lector l;
    kv_cada *cada;
    void *ctx;
    bool mal;
    int hondo;
} cuenta;

typedef struct dato { double x; bool vacio; } dato;
typedef struct lote { double suma, producto, menor, mayor; int n; dato ultimo; } lote;

static void acumular(void *a, const char *valor) {
    lote *t = a;
    double x = 0.0;
    t->ultimo.vacio = !valor || !numero(valor, &x);
    t->ultimo.x = x;
    t->menor = t->n ? fmin(t->menor, x) : x;
    t->mayor = t->n ? fmax(t->mayor, x) : x;
    t->suma += x;
    t->producto *= x;
    t->n++;
}

static dato leer_uno(cuenta *q, const char *n) {
    lote t = {.producto = 1.0, .ultimo = {0.0, true}};
    if (q->cada) q->cada(q->ctx, n, acumular, &t);
    return t.n == 1 ? t.ultimo : (dato){0.0, true};
}

static dato suma(cuenta *q);

static dato factor(cuenta *q) {
    lector *l = &q->l;
    dato r = {0.0, false};
    if (++q->hondo > HONDO) q->mal = true;
    if (q->mal) {
        /* nada */
    } else if (signo(l, '-')) {
        r = factor(q);
        r.x = -r.x;
        r.vacio = false;
    } else if (signo(l, '(')) {
        r = suma(q);
        q->mal |= !signo(l, ')');
    } else if (l->p == P_NUMERO) {
        r.x = l->x;
        seguir(l);
    } else if (nombre(l, "Math")) {
        q->mal = !signo(l, '.') || !nombre(l, "round") || !signo(l, '(');
        r = suma(q);
        r.x = floor(r.x * (1.0 + (r.x < 0.0 ? -1e-14 : 1e-14)) + 0.5);
        q->mal |= !signo(l, ')');
    } else if (nombre(l, "AFMakeNumber") || nombre(l, "Number") || nombre(l, "parseFloat")) {
        q->mal |= !signo(l, '(');
        r = suma(q);
        r.vacio = false;
        q->mal |= !signo(l, ')');
    } else {
        if (nombre(l, "this")) q->mal |= !signo(l, '.');
        q->mal = q->mal || !nombre(l, "getField") || !signo(l, '(') || l->p != P_CADENA;
        if (!q->mal) {
            r = leer_uno(q, l->t);
            seguir(l);
            q->mal = !signo(l, ')') || !signo(l, '.') || !nombre(l, "value");
        }
    }
    q->hondo--;
    return r;
}

static dato producto(cuenta *q) {
    dato r = factor(q);
    while (!q->mal && q->l.p == P_SIGNO && (q->l.c == '*' || q->l.c == '/')) {
        bool por = q->l.c == '*';
        seguir(&q->l);
        dato b = factor(q);
        r.x = por ? r.x * b.x : r.x / b.x;
        r.vacio = false;
    }
    return r;
}

static dato suma(cuenta *q) {
    dato r = producto(q);
    while (!q->mal && q->l.p == P_SIGNO && (q->l.c == '+' || q->l.c == '-')) {
        bool mas = q->l.c == '+';
        seguir(&q->l);
        dato b = producto(q);
        r.x += mas ? b.x : -b.x;
        r.vacio = mas && r.vacio && b.vacio;
    }
    return r;
}

static char *resultado(dato r) {
    return r.vacio || !isfinite(r.x) ? calloc(1, 1) : numero_a_texto(r.x);
}

/* AFSimple_Calculate("SUM", new Array("a", "b")), o la lista en una cadena separada por comas. */
static char *simple(cuenta *q) {
    lector *l = &q->l;
    char op[TOPE_CADENA];
    lote t = {.producto = 1.0};
    if (!signo(l, '(') || l->p != P_CADENA) return NULL;
    memcpy(op, l->t, sizeof(op));
    seguir(l);
    if (!signo(l, ',')) return NULL;
    if (l->p == P_CADENA) {
        for (char *p = l->t, *fin; p; p = fin) {
            while (*p == ' ') p++;
            if ((fin = strchr(p, ','))) *fin++ = 0;
            if (*p && q->cada) q->cada(q->ctx, p, acumular, &t);
        }
        seguir(l);
    } else {
        bool array = nombre(l, "new");
        if (array ? !nombre(l, "Array") || !signo(l, '(') : !signo(l, '[')) return NULL;
        while (!signo(l, array ? ')' : ']')) {
            if (l->p != P_CADENA) return NULL;
            if (q->cada) q->cada(q->ctx, l->t, acumular, &t);
            seguir(l);
            (void)signo(l, ',');
        }
    }
    if (!signo(l, ')') || !acaba(l)) return NULL;
    double x = strcmp(op, "SUM") == 0 ? t.suma : strcmp(op, "PRD") == 0 ? t.producto : strcmp(op, "AVG") == 0 ? t.suma / (t.n ? t.n : 1)
               : strcmp(op, "MIN") == 0 ? t.menor : strcmp(op, "MAX") == 0 ? t.mayor : NAN;
    return isnan(x) ? NULL : numero_a_texto(t.n ? x : 0.0);
}

/* De la notación simplificada («N\.CASS - 2 * otro») a la misma cuenta con getField, que es lo que se sabe leer. */
static char *desplegar(const char *s, size_t n) {
    kv_buf b = {0};
    for (size_t i = 0; i < n;) {
        if (blanco(s[i]) || strchr("+-*/()", s[i])) {
            kv_buf_mas(&b, s + i++, 1);
            continue;
        }
        size_t j = i;
        bool es_numero = true;
        while (j < n && !blanco(s[j]) && !strchr("+-*/()", s[j])) {
            es_numero &= cifra(s[j]) || s[j] == '.';
            j += s[j] == '\\' && j + 1 < n ? 2 : 1;
        }
        if (es_numero) {
            kv_buf_mas(&b, s + i, j - i);
        } else {
            kv_buf_f(&b, "getField(\"");
            for (; i < j; i++) {
                if (s[i] == '\\' && i + 1 < j) i++;
                if (s[i] == '"' || s[i] == '\\') kv_buf_car(&b, '\\');
                kv_buf_mas(&b, s + i, 1);
            }
            kv_buf_f(&b, "\").value");
        }
        i = j;
    }
    return kv_buf_fin(&b);
}

char *kv_calcular(const char *js, kv_cada *cada, void *ctx) {
    static const char DE[] = "BVCALC", A[] = "EVCALC";
    cuenta q = {.cada = cada, .ctx = ctx};
    const char *a = js ? strstr(js, DE) : NULL, *b = a ? strstr(a, A) : NULL;
    char *cuerpo = b ? desplegar(a + sizeof(DE) - 1, (size_t)(b - a) - (sizeof(DE) - 1)) : NULL;
    if (!js || (b && !cuerpo)) return NULL;
    q.l.s = cuerpo ? cuerpo : js;
    seguir(&q.l);
    char *r = NULL;
    if (!cuerpo && nombre(&q.l, "AFSimple_Calculate")) {
        r = simple(&q);
    } else if (cuerpo || (nombre(&q.l, "event") && signo(&q.l, '.') && nombre(&q.l, "value") && signo(&q.l, '='))) {
        dato x = suma(&q);
        if (!q.mal && acaba(&q.l)) r = resultado(x);
    }
    free(cuerpo);
    return r;
}
