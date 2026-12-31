// SPDX-License-Identifier: AGPL-3.0-only
export const MAX_HOJAS = 1 << 20;
/** «1-3, 8, 11-9» en páginas desde 0. Falla con el motivo. Como linux/fuente/orden.c. */
export function leerIntervalos(texto, paginas) {
  const v = [];
  for (const t of texto.split(',')) {
    const m = /^\s*(\d+)\s*(?:[-–—]\s*(\d+)\s*)?$/.exec(t);
    if (!m) throw new Error(/^[\d\s–—-]*$/.test(t) ? 'Usa números de página del PDF original, empezando por 1.' : 'Separa las páginas con comas. Para un intervalo usa un guion.');
    const a = +m[1], b = +(m[2] ?? a);
    if (!a || !b || a > paginas || b > paginas) throw new Error('Usa números de página del PDF original, empezando por 1.');
    if (v.length + Math.abs(a - b) + 1 > MAX_HOJAS) throw new Error('La copia supera las 1.048.576 páginas.');
    for (let i = a; ; i += a <= b ? 1 : -1) { v.push(i - 1); if (i === b) break; }
  }
  return v;
}
