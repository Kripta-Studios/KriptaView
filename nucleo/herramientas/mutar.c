/* SPDX-License-Identifier: AGPL-3.0-only */
/* Estropea PDF al azar y los abre como haría el lector. Para compilar con saneadores:
 *   mutar semilla segundos contraseña fichero.pdf... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "kv.h"
#include "../tests/mapa.h"

static uint64_t s;
static uint32_t azar(uint32_t n) {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return (uint32_t)((s >> 16) % (n ? n : 1));
}

static void nada(void *ctx) { (void)ctx; }

static void adjuntos(kv_doc *d, int pagina) {
    kv_adjunto *a;
    int n = kv_doc_adjuntos(d, pagina, &a);
    FILE *f = n ? fopen("/dev/null", "wb") : NULL;
    for (int i = 0; f && i < n && i < 8; i++) kv_doc_adjunto_guardar(d, a[i].id, fileno(f), 1 << 22, NULL);
    if (f) fclose(f);
    kv_adjuntos_liberar(a, n);
}

/* Cambia algo en la página, lo guarda en `ruta` y vuelve a abrirlo: lo guardado tiene que abrirse. */
static bool guardar(kv_doc *d, int pagina, const char *ruta, const char *clave) {
    kv_nota *no;
    kv_campo *ca;
    int notas = kv_doc_notas(d, pagina, &no), campos = kv_doc_campos(d, pagina, &ca);
    const kv_rect sitio = {15, 25, azar(2) ? 90 : 0, 60};
    kv_nota_cambio cambio = {.pagina = pagina, .color = 0x123456, .texto = "otro"};
    if (notas > 0) {
        cambio.id = no[azar((uint32_t)notas)].id;
        cambio.borrar = azar(3) == 0;
        if (azar(2)) cambio.caja = &sitio;
        if (azar(2)) cambio.color = -1;
    }
    kv_cambio campo = {0};
    if (campos > 0) {
        const kv_campo *c = &ca[azar((uint32_t)campos)];
        campo = (kv_cambio){c->id, c->n_opciones > 0 ? c->opciones[0] : "si"};
        (void)kv_campo_cuerpo(c, "texto más largo");
    }
    kv_cuad q = {{10, 90, 90, 10}, {10, 10, 30, 30}};
    kv_punto pt[3] = {{5, 5}, {50, 60}, {70, 20}};
    kv_nota_nueva nueva = {.pagina = pagina, .clase = (kv_nota_clase)(1 + azar(7)), .color = 0xFFCC00, .opacidad = 0.5f,
                           .texto = "nota", .cuadros = &q, .n_cuadros = 1, .caja = {20, 20, 80, 40}, .puntos = pt, .n_puntos = 3,
                           .imagen = &(kv_imagen){.rgba = (const uint8_t *)"\xFF\0\0\xFF\0\0\0\0", .ancho = 2, .alto = 1}};
    uint32_t que = azar(8);
    kv_edicion e = {.campos = &campo, .n_campos = campos > 0 && que & 1, .nuevas = &nueva, .n_nuevas = que & 2 ? 1 : 0,
                    .notas = &cambio, .n_notas = cambio.id && que & 4 ? 1 : 0};
    kv_err r = kv_doc_guardar(d, &e, ruta, -1);
    kv_notas_liberar(no, notas);
    kv_campos_liberar(ca, campos);
    if (r != KV_OK) return true;
    kv_doc *otro = kv_doc_abrir_clave(ruta, -1, clave, NULL);
    bool bien = otro && kv_doc_paginas(otro) == kv_doc_paginas(d);
    if (otro) kv_doc_cerrar(otro);
    return bien;
}

/* Una copia de unas cuantas páginas al azar: si se hace, se abre y tiene las que se pidieron. */
static bool paginas(kv_doc *d, const char *original, const char *ruta, const char *clave) {
    kv_copiada v[6];
    int total = kv_doc_paginas(d), n = 1 + (int)azar(6);
    if (total <= 0) return true;
    for (int i = 0; i < n; i++) v[i] = (kv_copiada){(int)azar((uint32_t)(total < 50 ? total : 50)), 90 * (int)azar(4)};
    (void)kv_doc_rasgos(d);
    if (azar(2)) { /* con otro ejemplar de sí mismo, para que coincidan todos los nombres */
        kv_unida w[6];
        for (int i = 0; i < n; i++) w[i] = (kv_unida){(int)azar(2), v[i].pagina, v[i].giro};
        kv_doc *mas = kv_doc_abrir_clave(original, -1, clave, NULL);
        kv_err e = mas ? kv_doc_unir((kv_doc *[]){d, mas}, 2, w, n, ruta, -1) : KV_E_FORMATO;
        kv_doc_cerrar(mas);
        if (e != KV_OK) return true;
    } else if (kv_doc_copiar_paginas(d, v, n, ruta, -1) != KV_OK) return true;
    kv_doc *otro = kv_doc_abrir_clave(ruta, -1, clave, NULL);
    bool bien = otro && kv_doc_paginas(otro) == n;
    for (int i = 0; i < n && bien; i++) {
        kv_campo *c;
        int m = kv_doc_campos(otro, i, &c);
        kv_campos_liberar(c, m);
    }
    if (otro) kv_doc_cerrar(otro);
    return bien;
}

int main(int argc, char **argv) {
    if (argc < 5) return 2;
    s = strtoull(argv[1], NULL, 10) * 0x9E3779B97F4A7C15ull + 1;
    time_t fin = time(NULL) + atoi(argv[2]);
    const char *guarda = getenv("KV_MUTAR_GUARDA"); /* aquí queda el último caso, por si falla */
    char ruta[4096], copia[4096 + 8];
    snprintf(ruta, sizeof(ruta), "%s/kv_mutar_%s.pdf", guarda ? guarda : "/tmp", argv[1]);
    snprintf(copia, sizeof(copia), "%s.g.pdf", ruta);
    unsigned long casos = 0, abiertos = 0;
    static uint8_t px[64 * 64 * 4];
    while (time(NULL) < fin) {
        FILE *f = fopen(argv[4 + azar((uint32_t)(argc - 4))], "rb");
        if (!f) return 2;
        fseek(f, 0, SEEK_END);
        int64_t n = ftell(f);
        rewind(f);
        uint8_t *b = malloc((size_t)n + 1);
        n = (int64_t)fread(b, 1, (size_t)n, f);
        fclose(f);
        for (uint32_t i = 1 + azar(8); n > 8 && i > 0; i--) {
            uint32_t p = azar((uint32_t)n);
            switch (azar(5)) {
            case 0: b[p] = (uint8_t)azar(256); break;
            case 1: b[p] ^= (uint8_t)(1u << azar(8)); break;
            case 2: b[p] = (uint8_t)"0123456789<>[]()/ R"[azar(19)]; break;
            case 3: { uint32_t q = azar((uint32_t)n), l = azar(32); if (p + l < n && q + l < n) memmove(b + p, b + q, l); break; }
            default: if (azar(20) == 0) n = p + 8 < n ? (int64_t)p + 8 : n; break;
            }
        }
        f = fopen(ruta, "wb");
        if (!f) return 2;
        fwrite(b, 1, (size_t)n, f);
        fclose(f);
        free(b);
        kv_err e;
        kv_doc *d = kv_doc_abrir_clave(ruta, -1, argv[3], &e);
        casos++;
        if (!d) continue;
        abiertos++;
        for (int i = 0; i < kv_doc_paginas(d) && i < 3; i++) {
            kv_pintar p = {.pagina = i, .ancho = 64, .alto = 64, .w = 64, .h = 64, .hilos = 1};
            kv_doc_pintar(d, &p, px, 256);
            kv_enlace *en;
            int k = kv_doc_enlaces(d, i, &en);
            const kv_texto *t = kv_doc_texto(d, i);
            if (t && !mapa_valido(t)) {
                printf("semilla %s: mapa del texto incorrecto, caso %lu, página %d\n", argv[1], casos, i);
                return 1;
            }
            kv_enlace *mas;
            int m = kv_texto_enlaces(t, en, k, &mas);
            kv_enlaces_liberar(mas, m);
            kv_texto_soltar(t);
            kv_enlaces_liberar(en, k);
            kv_nota *no;
            k = kv_doc_notas(d, i, &no);
            kv_notas_liberar(no, k);
            free(kv_doc_etiqueta(d, i));
            adjuntos(d, i);
            if (azar(3) == 0 && !guardar(d, i, copia, argv[3])) {
                printf("semilla %s: lo guardado no se abre, caso %lu, página %d\n", argv[1], casos, i);
                return 1; /* quedan los dos ficheros */
            }
        }
        if (azar(4) == 0 && !paginas(d, ruta, copia, argv[3])) {
            printf("semilla %s: la copia de páginas no se abre, caso %lu\n", argv[1], casos);
            return 1;
        }
        kv_firma *fi;
        int nf = kv_doc_firmas(d, &fi);
        kv_firmas_liberar(fi, nf);
        free(kv_doc_meta(d, "Title"));
        kv_busqueda *bus = kv_busqueda_nueva(d, "e", 0, 0, nada, NULL);
        bool acabada = false;
        for (int i = 0; bus && !acabada && i < 50; i++) { /* a veces acaba y a veces se cierra a medias */
            nanosleep(&(struct timespec){0, 1000000}, NULL);
            kv_busqueda_estado(bus, NULL, NULL, &acabada);
        }
        if (bus) kv_busqueda_cerrar(bus);
        kv_entrada *in;
        int k = kv_doc_indice(d, &in);
        kv_indice_liberar(in, k);
        adjuntos(d, -1);
        kv_capa *ca;
        k = kv_doc_capas(d, &ca);
        for (int i = 0; i < k && i < 8; i++) kv_doc_capa_poner(d, ca[i].id, !ca[i].encendida);
        kv_capas_liberar(ca, k);
        if (k) {
            kv_pintar p = {.ancho = 64, .alto = 64, .w = 64, .h = 64, .hilos = 1};
            kv_doc_pintar(d, &p, px, 256);
            kv_texto_soltar(kv_doc_texto(d, 0));
        }
        kv_doc_cerrar(d);
    }
    remove(ruta);
    remove(copia);
    printf("semilla %s: %lu casos, %lu abiertos\n", argv[1], casos, abiertos);
    return 0;
}
