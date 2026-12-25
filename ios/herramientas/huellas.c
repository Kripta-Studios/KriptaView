/* SPDX-License-Identifier: AGPL-3.0-only */
/* huellas LETRAS PDF...: una línea por página con la huella de sus píxeles, a 1000 de ancho, y las instrucciones que ha
 * costado. Para comprobar que el motor dibuja lo mismo, byte a byte, compilado para iOS (sin código en marcha) y para macOS. */
#include "kv_ajeno.h"

#include <libproc.h>
#include <sys/resource.h>

static uint64_t instrucciones(void) {
    struct rusage_info_v4 r;
    return proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r) ? 0 : r.ri_instructions;
}

int main(int n, char **v) {
    for (int i = 2; i < n; i++) {
        char error[128] = "";
        bp_doc *b = bp_open_file(v[i], error, sizeof(error));
        if (!b) continue;
        b->font_dir = strdup(v[1]);
        int paginas = bp_page_count(b);
        for (int p = 0; p < paginas && p < 4; p++) {
            bp_page_box c;
            if (bp_page_info(b, p, &c)) continue;
            double an = fabs(c.x1 - c.x0), al = fabs(c.y1 - c.y0), g;
            if (c.rotate % 180) g = an, an = al, al = g;
            if (an <= 0) an = al = 1;
            int w = 1000, h = (int)fmax(1, fmin(4000, 1000 * al / an));
            uint8_t *px = malloc((size_t)w * (size_t)h * 4);
            if (!px) break;
            bp_render_opts o = {.num_threads = 1};
            uint64_t t = instrucciones();
            int r = bp_render_page(b, p, w, h, &o, px);
            t = instrucciones() - t;
            uint64_t k = 1469598103934665603u;
            for (size_t q = 0; q < (size_t)w * (size_t)h * 4; q++) k = (k ^ px[q]) * 1099511628211u;
            printf("%s %d %d %016llx %.1f\n", strrchr(v[i], '/') ? strrchr(v[i], '/') + 1 : v[i], p, r, (unsigned long long)k, (double)t / 1e6);
            free(px);
        }
        bp_close(b);
    }
    return 0;
}
