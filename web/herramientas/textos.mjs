// SPDX-License-Identifier: AGPL-3.0-only
// js/en.js: la traducción de los textos que usa la web, y de ninguno más. Salen de linux/fuente/textos.inc y de los de
// Android; los que solo tiene la web, de textos.json. Uso: node web/herramientas/textos.mjs [--comprobar]
import fs from 'node:fs';
const web = `${import.meta.dirname}/..`, repo = `${web}/..`, dic = new Map();
const sin = s => s.replace(/_(?=\S)/g, '');
const xml = f => Object.fromEntries([...fs.readFileSync(f, 'utf8').matchAll(/<string name="(\w+)"[^>]*>([^<]*)</g)].map(x => [x[1], x[2].replace(/%\d\$/g, '%').replace(/\\(['"])/g, '$1').replace(/&amp;/g, '&')]));
const es = xml(`${repo}/android/res/values-es/textos.xml`), en = xml(`${repo}/android/res/values/textos.xml`);
for (const k in es) dic.set(es[k], en[k]);
const c = '((?:"(?:[^"\\\\]|\\\\.)*"\\s*)+)', juntar = s => [...s.matchAll(/"((?:[^"\\]|\\.)*)"/g)].map(x => x[1]).join('').replace(/\\n/g, '\n').replace(/\\"/g, '"');
for (const [, a, b] of fs.readFileSync(`${repo}/linux/fuente/textos.inc`, 'utf8').matchAll(new RegExp(`\\{${c},\\s*${c}\\}`, 'g'))) dic.set(sin(juntar(a)), sin(juntar(b)));
for (const [a, b] of Object.entries(JSON.parse(fs.readFileSync(`${import.meta.dirname}/textos.json`, 'utf8')))) dic.set(a, b);

const usados = new Map(), faltan = new Set();
for (const f of ['index.html', ...fs.readdirSync(`${web}/js`).filter(f => !['en.js', 'trazos.js'].includes(f)).map(f => `js/${f}`)]) {
  const s = fs.readFileSync(`${web}/${f}`, 'utf8');
  for (const [, , t] of s.matchAll(/(['"`>])((?:(?!\1)[^\\\n]|\\.)+?)(?=\1|<)/g)) { const k = t.replace(/\\(.)/g, '$1'); if (dic.has(k)) usados.set(k, dic.get(k)); }
  // Todo lo escrito dentro de un T(…) o Tn(…), también en las dos ramas de una condición
  for (const m of s.matchAll(/\bTn?\(/g)) {
    let i = m.index + m[0].length, nivel = 1, c;
    for (; nivel && i < s.length; i++) {
      c = s[i];
      if (c === '(') nivel++; else if (c === ')') nivel--;
      else if (c === "'" || c === '"') { let j = i + 1; while (s[j] !== c) j += s[j] === '\\' ? 2 : 1; const k = s.slice(i + 1, j).replace(/\\(.)/g, '$1'); i = j; if (dic.has(k)) usados.set(k, dic.get(k)); else if (/[a-záéíóú]{3}/i.test(k) && !/^([a-z]+|KV_E.*|NotFoundError)$/.test(k)) faltan.add(`${f}: ${k}`); }
      else if (c === '`') { let j = i + 1; while (s[j] !== '`') j++; i = j; }
    }
  }
  for (const [, t] of s.matchAll(/data-t="([^"]+)"/g)) if (dic.has(t)) usados.set(t, dic.get(t)); else faltan.add(`${f}: ${t}`);
}
if (faltan.size) { console.error(`Sin traducir:\n${[...faltan].join('\n')}`); process.exitCode = 1; }
const salida = `// SPDX-License-Identifier: AGPL-3.0-only
// Lo escribe herramientas/textos.mjs: no lo cambies aquí.
export default {
${[...usados].filter(([a, b]) => a !== b).sort((a, b) => a[0] < b[0] ? -1 : 1).map(([a, b]) => `  ${JSON.stringify(a)}: ${JSON.stringify(b)},`).join('\n')}
};
`, destino = `${web}/js/en.js`;
if (process.argv[2] !== '--comprobar') fs.writeFileSync(destino, salida);
else if (fs.readFileSync(destino, 'utf8') !== salida) { console.error('js/en.js no está al día'); process.exitCode = 1; }
console.log(`${usados.size} textos`);
