// SPDX-License-Identifier: AGPL-3.0-only
// js/trazos.js sale de los iconos de Linux, que son los de Android: node web/herramientas/trazos.mjs
import fs from 'node:fs';
const repo = `${import.meta.dirname}/../..`;
const v = {};
for (const [, n, modo, d] of fs.readFileSync(`${repo}/linux/fuente/trazos.c`, 'utf8').matchAll(/\{"(\w+)", (LINEA|RELLENO|AMBOS), "([^"]+)"\}/g)) {
  const t = v[n] ??= ['', ''];
  if (modo !== 'RELLENO') t[0] += d;
  if (modo !== 'LINEA') t[1] += d;
}
// El de las firmas digitales es del tema de iconos del escritorio: aquí hace falta uno.
v.firmas = ['M12,3a5.5,5.5 0 1 0 .01,0zM8.7,13.2V21l3.3,-2l3.3,2V13.200M9.700,8.600l1.700,1.700l3,-3.200', ''];
const emblema = [...fs.readFileSync(`${repo}/linux/fuente/trazos.c`, 'utf8').matchAll(/recorrer\(cr, ((?:\s*"[^"]+")+)\)/g)].map(x => x[1].replace(/["\s]+(?=")|"/g, '').replace(/\n\s*/g, '')).join('');
fs.writeFileSync(`${import.meta.dirname}/../js/trazos.js`, `// SPDX-License-Identifier: AGPL-3.0-only
// Lo escribe herramientas/trazos.mjs a partir de linux/fuente/trazos.c. De cada uno, la línea y el relleno.
export default {
${Object.entries(v).map(([n, t]) => `  ${n}: ${JSON.stringify(t[1] ? t : [t[0]])},`).join('\n')}
};
export const EMBLEMA = ${JSON.stringify(emblema)};
`);
