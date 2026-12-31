// SPDX-License-Identifier: AGPL-3.0-only
// Las letras que el Worker pide cuando hacen falta: las de nucleo/fuentes y las doce de reserva del motor, que en los demás
// sistemas van dentro del programa. Lo llama CMake. Uso: node letras.mjs REPOSITORIO MOTOR SALIDA
import fs from 'node:fs';
const [,, repo, motor, salida] = process.argv, CARAS = 12;
fs.mkdirSync(salida, { recursive: true });
for (const f of fs.readdirSync(`${repo}/nucleo/fuentes`)) fs.copyFileSync(`${repo}/nucleo/fuentes/${f}`, `${salida}/${f}`);
const c = fs.readFileSync(`${motor}/src/fuentes/kripta_fnt_reserva.inc`, 'latin1');
for (let i = 0; i < CARAS; i++) {
  const m = new RegExp(`kf_reserva_${i}\\[(\\d+)\\] = \\{([\\d,\\s]+)\\}`).exec(c), v = m?.[2].split(',').filter(x => x.trim()).map(Number);
  if (v?.length !== +m?.[1]) throw new Error(`No se entiende la cara ${i} de la reserva`);
  fs.writeFileSync(`${salida}/reserva-${i}.otf`, Uint8Array.from(v));
}
// el aviso de licencia de las de reserva
fs.writeFileSync(`${salida}/reserva.txt`, /\/\* Caras de reserva[\s\S]*?\*\//.exec(c)[0] + '\n');
