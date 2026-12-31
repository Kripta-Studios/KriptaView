// SPDX-License-Identifier: AGPL-3.0-only
// Las letras que el Worker pide cuando hacen falta: las de nucleo/fuentes y las doce de reserva del motor, que en los demás
// sistemas van dentro del programa, como las tablas de letras orientales y de símbolos. Lo llama CMake.
// Uso: node letras.mjs REPOSITORIO MOTOR SALIDA GENERADO
import fs from 'node:fs';
const [,, repo, motor, salida, generado] = process.argv, CARAS = 12;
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

// Las tablas grandes de CMap, de caracteres y de símbolos: a un fichero cada una, y en su .inc solo queda el sitio.
const bytes = t => Uint8Array.from(t.replace(/\/\*.*?\*\//g, '').split(',').filter(x => x.trim()).map(Number)), GRANDE = 2048;
fs.mkdirSync(`${generado}/fuentes`, { recursive: true });
function sacar(de, a, matriz, fichero) {
  let n = 0;
  const t = fs.readFileSync(de, 'latin1').replace(/^static const uint8_t (\w+)\[\d*\] = \{([^}]*)\};/gm, (todo, nombre, datos) => {
    const m = matriz.exec(nombre), v = m && bytes(datos);
    if (!m || v.length < GRANDE) return todo;
    fs.writeFileSync(`${salida}/${fichero(m)}.bin`, v); n++;
    return `static uint8_t ${nombre}[${v.length}];`;
  });
  if (!n) throw new Error(`Ninguna tabla en ${de}`);
  fs.writeFileSync(`${generado}/${a}`, t, 'latin1');
}
sacar(`${motor}/src/fuentes/kripta_cmaps.inc`, 'fuentes/kripta_cmaps.inc', /^kf_cmap_(\d+)$/, m => `cmap-${m[1]}`);
sacar(`${motor}/src/fuentes/kripta_fnt_reserva.inc`, 'fuentes/kripta_fnt_reserva.inc', /^kf_simbolos_(\d)$/, m => `simbolos-${m[1]}`);
const CID = ['cid_Japan1', 'cid_GB1', 'cid_CNS1', 'cid_Korea1', 'cmap_datos'];   // el orden de kv_cid.c
sacar(`${repo}/nucleo/src/kv_cid_tablas.inc`, 'kv_cid_tablas.inc', /^(cid_\w+|cmap_datos)$/, m => `cid-${CID.indexOf(m[1])}`);
