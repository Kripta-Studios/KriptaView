// SPDX-License-Identifier: AGPL-3.0-only
// Hace orden.txt: qué caracteres lleva cada idioma y en qué orden, de más a menos usados. Una línea por idioma: su nombre, cuántos son
// los de uso corriente y los caracteres. El repertorio es el de la colección de Adobe (cmap-resources, BSD) y el orden, el de las
// listas de Google Fonts (nam-files, Apache 2.0). Solo hace falta para rehacerlo.
// Uso: node orden.mjs CMAP NAM > orden.txt, con CMAP/{Japan1,…} (los UniXX-UTF32-H) y NAM/{japanese,…}.txt
import fs from 'node:fs';
const [,, cmap, nam] = process.argv;
for (const [nombre, coleccion, lista, corrientes] of [['ja', 'Japan1', 'japanese', 4096], ['ko', 'Korea1', 'korean', 3328], ['zh-Hans', 'GB1', 'simplified-chinese', 7168], ['zh-Hant', 'CNS1', 'traditional-chinese', 6144]]) {
  const suyos = new Set(), orden = new Set();
  for (const [, a, b] of fs.readFileSync(`${cmap}/${coleccion}`, 'latin1').matchAll(/^<([0-9a-f]{8})>\s*(?:<([0-9a-f]{8})>)?\s*\d+\s*$/gm))
    for (let u = parseInt(a, 16); u <= parseInt(b ?? a, 16); u++) if (u > 32) suyos.add(u);
  for (let u = 33; u < 127; u++) if (suyos.has(u)) orden.add(u);
  for (const t of fs.readFileSync(`${nam}/${lista}.txt`, 'utf8').split(/^subsets \{/m).slice(1).reverse())
    for (const [, u] of t.matchAll(/codepoints: (\d+)/g)) if (suyos.has(+u)) orden.add(+u);
  // los signos del idioma y de ancho completo, con lo corriente, aunque la lista los deje para el final
  const signos = [...suyos].filter(u => (u >= 0x3000 && u <= 0x30ff) || (u >= 0xff01 && u <= 0xff5e)), v = [...orden];
  const primeros = [...new Set([...v.slice(0, 192), ...signos, ...v])], raros = primeros.slice(corrientes).concat([...suyos].filter(u => !orden.has(u) && !signos.includes(u)));
  console.log(`${nombre} ${corrientes} ${String.fromCodePoint(...primeros.slice(0, corrientes))}${raros.sort((a, b) => a - b).map(u => String.fromCodePoint(u)).join('')}`);
}
