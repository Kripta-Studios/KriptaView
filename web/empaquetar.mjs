// SPDX-License-Identifier: AGPL-3.0-only
// Lo que se reparte: SALIDA/{web,chrome,firefox}. SALIDA no puede existir; aquí no se borra nada.
// Uso: node web/empaquetar.mjs COMPILADO SALIDA. COMPILADO es la carpeta de emcmake, con vista.wasm dentro.
import fs from 'node:fs'; import path from 'node:path'; import { createHash } from 'node:crypto';
const [,, compilado, salida] = process.argv, aqui = import.meta.dirname, repo = path.dirname(aqui);
const version = /KV_VERSION "([\d.]+)"/.exec(fs.readFileSync(`${repo}/nucleo/include/kv.h`, 'utf8'))[1];
const COMUN = {
  ...Object.fromEntries(['index.html', 'estilo.css', 'iconos.svg', 'js', 'motor/obrero.js'].map(f => [f, `${aqui}/${f}`])),
  'icono.svg': `${repo}/docs/icono.svg`, 'icono.png': `${repo}/docs/icono.png`, letras: `${repo}/nucleo/fuentes`,
  'motor/kv.mjs': `${compilado}/web/motor/kv.mjs`, 'motor/kv.wasm': `${compilado}/web/motor/kv.wasm`, 'vista.wasm': `${compilado}/vista.wasm`,
};
const editar = (f, hacer) => fs.writeFileSync(f, hacer(fs.readFileSync(f, 'utf8')));
fs.mkdirSync(salida);
for (const d of ['web', 'chrome', 'firefox']) for (const [a, de] of Object.entries(COMUN)) fs.cpSync(de, path.join(salida, d, a), { recursive: true });
for (const d of ['chrome', 'firefox']) {
  fs.cpSync(`${aqui}/extension/${d}`, `${salida}/${d}`, { recursive: true });
  editar(`${salida}/${d}/manifest.json`, s => s.replace(/"version": ".*"/, `"version": "${version}"`));
  // la política va en el manifiesto; el resto de esas líneas es de la aplicación instalable
  editar(`${salida}/${d}/index.html`, s => s.replace(/^.*(Content-Security-Policy|rel="manifest").*\n/gm, ''));
}
fs.copyFileSync(`${aqui}/app.webmanifest`, `${salida}/web/app.webmanifest`);
const todos = fs.readdirSync(`${salida}/web`, { recursive: true, withFileTypes: true }).filter(e => e.isFile()).map(e => path.relative(`${salida}/web`, path.join(e.parentPath, e.name))).sort();
const suma = createHash('sha256'); for (const f of todos) suma.update(f).update(fs.readFileSync(`${salida}/web/${f}`));
fs.writeFileSync(`${salida}/web/sw.js`, fs.readFileSync(`${aqui}/sw.js`, 'utf8').replace("'desarrollo', FICHEROS = []", `'${version}-${suma.digest('hex').slice(0, 12)}', FICHEROS = ${JSON.stringify(['./', ...todos])}`));
