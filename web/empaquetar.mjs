// SPDX-License-Identifier: AGPL-3.0-only
// Lo que se reparte: SALIDA/{web,chrome,firefox}. SALIDA no puede existir; aquí no se borra nada.
// Uso: node web/empaquetar.mjs COMPILADO SALIDA. COMPILADO es la carpeta de emcmake, con vista.wasm dentro.
// En web/, cada fichero lleva su suma en el nombre (app.0123456789.js) y va también en Brotli y gzip. Todo son rutas relativas.
import fs from 'node:fs'; import path from 'node:path'; import zlib from 'node:zlib'; import { createHash } from 'node:crypto';
const [,, compilado, salida] = process.argv, aqui = import.meta.dirname, repo = path.dirname(aqui);
const version = /KV_VERSION "([\d.]+)"/.exec(fs.readFileSync(`${repo}/nucleo/include/kv.h`, 'utf8'))[1];
if (!fs.readFileSync(`${aqui}/js/ajustes.js`, 'utf8').includes(`VERSION = '${version}'`)) throw new Error('js/ajustes.js no dice la versión del núcleo');
const COMUN = {
  ...Object.fromEntries(['index.html', 'estilo.css', 'js', 'motor/obrero.js', 'motor/asia.js', 'motor/trozo.js'].map(f => [f, `${aqui}/${f}`])),
  'icono.svg': `${repo}/docs/icono.svg`, 'icono.png': `${repo}/docs/icono.png`, letras: `${compilado}/web/motor/letras`,
  'motor/kv.mjs': `${compilado}/web/motor/kv.mjs`, 'motor/kv.wasm': `${compilado}/web/motor/kv.wasm`, 'vista.wasm': `${compilado}/vista.wasm`,
};
const editar = (f, hacer) => fs.writeFileSync(f, hacer(fs.readFileSync(f, 'utf8')));
const listar = d => fs.readdirSync(d, { recursive: true, withFileTypes: true }).filter(e => e.isFile()).map(e => path.relative(d, path.join(e.parentPath, e.name)).replaceAll(path.sep, '/')).sort();

// La licencia y los avisos de lo que va dentro, como en las demás versiones.
const texto = f => fs.readFileSync(f, 'utf8').trim(), letras = `${compilado}/web/motor/letras`;
const licencias = fs.readdirSync(`${repo}/motor/LICENSES`).sort().map(f => [f, `${repo}/motor/LICENSES/${f}`]).concat(listar(letras).filter(f => f.endsWith('.txt')).map(f => [f, `${letras}/${f}`]), fs.readdirSync(`${repo}/motor`).filter(f => f.startsWith('COPYING.')).map(f => [f, `${repo}/motor/${f}`]));
const avisos = [texto(`${repo}/NOTICE`), texto(`${repo}/motor/NOTICE`), ...licencias.map(([n, f]) => `${n}\n\n${texto(f)}`), texto(`${repo}/LICENSE`)].join(`\n\n${'-'.repeat(72)}\n\n`);

fs.mkdirSync(salida);
for (const d of ['web', 'chrome', 'firefox']) {
  for (const [a, de] of Object.entries(COMUN)) fs.cpSync(de, path.join(salida, d, a), { recursive: true, filter: f => !/(?<!OFL)\.txt$|\.DS_Store$/.test(f) });
  fs.writeFileSync(`${salida}/${d}/avisos.txt`, avisos);
}
for (const d of ['chrome', 'firefox']) {
  fs.cpSync(`${aqui}/extension/${d}`, `${salida}/${d}`, { recursive: true });
  editar(`${salida}/${d}/manifest.json`, s => s.replace(/"version": ".*"/, `"version": "${version}"`));
  // la política va en el manifiesto; el resto de esas líneas es de la aplicación instalable
  editar(`${salida}/${d}/index.html`, s => s.replace(/^.*(Content-Security-Policy|rel="manifest").*\n/gm, ''));
}

/* ---------- la web: cada nombre, con la suma de lo que lleva dentro ---------- */

const web = `${salida}/web`, suma = b => createHash('sha256').update(b).digest('hex');
// letras/asia/SUMA/: los trozos de letras ya van comprimidos y con la suma en la carpeta. Se dejan como están.
const TROZO = /^letras\/asia\/[0-9a-f]{10}\//;
const nuevos = new Map(), enCurso = new Set(), hay = new Set(listar(web));
/** Cambia en `f` lo que nombre a otro fichero de la web: '../motor/kv.wasm' es una ruta desde la carpeta de `f`. */
const enlazar = (f, s) => s.replace(/(["'])((?:\.{1,2}\/)*[\w-][\w./-]*\.\w+)\1/g, (todo, q, r) => {
  const a = path.posix.join(path.posix.dirname(f), r);
  if (!hay.has(a) || a === f) return todo;
  const b = path.posix.relative(path.posix.dirname(f), nombrar(a));
  return q + (r.startsWith('.') && !b.startsWith('.') ? `./${b}` : b) + q;
});
function nombrar(f) {
  if (nuevos.has(f)) return nuevos.get(f);
  if (enCurso.has(f)) throw new Error(`${f} se nombra a sí mismo a través de otros`);
  enCurso.add(f);
  const e = path.posix.extname(f), esTexto = ['.js', '.mjs'].includes(e), b = esTexto ? Buffer.from(enlazar(f, fs.readFileSync(`${web}/${f}`, 'utf8'))) : fs.readFileSync(`${web}/${f}`);
  const n = `${f.slice(0, -e.length)}.${suma(b).slice(0, 10)}${e}`;
  if (esTexto) fs.writeFileSync(`${web}/${f}`, b);
  fs.renameSync(`${web}/${f}`, `${web}/${n}`); nuevos.set(f, n);
  return n;
}
// Sin sangría ni comentarios de línea entera, salvo la licencia: los ficheros originales están en el repositorio.
for (const f of hay) if (/^(js|motor)\/.*\.js$|\.css$/.test(f)) editar(`${web}/${f}`, s => s.split('\n').map((l, i) => i ? l.trimStart() : l).filter(l => l && !/^(\/\/(?! SPDX)|\/\*.*\*\/$)/.test(l)).join('\n').replace(/^\/\*\*?(?! SPDX)[^]*?\*\/\n/gm, ''));
for (const f of hay) if (f !== 'index.html' && !TROZO.test(f)) nombrar(f);
editar(`${web}/index.html`, s => enlazar('index.html', s));
fs.writeFileSync(`${web}/app.webmanifest`, enlazar('app.webmanifest', fs.readFileSync(`${aqui}/app.webmanifest`, 'utf8')));
const todos = listar(web), total = createHash('sha256');
for (const f of todos) total.update(f).update(fs.readFileSync(`${web}/${f}`));
const nombre = `${version}-${total.digest('hex').slice(0, 12)}`;
fs.writeFileSync(`${web}/sw.js`, fs.readFileSync(`${aqui}/sw.js`, 'utf8').replace("'desarrollo'", `'${nombre}'`)
  .replace('FICHEROS = []', `FICHEROS = ${JSON.stringify(['./', ...todos.filter(f => f !== 'index.html' && !f.startsWith('letras/asia/'))])}`).replace('AL_PEDIR = []', `AL_PEDIR = ${JSON.stringify(todos.filter(f => f.startsWith('letras/asia/')))}`));

const cuenta = { interfaz: 0, motor: 0, letras: 0, trozos: 0 };
for (const f of listar(web)) {
  if (TROZO.test(f)) { cuenta.trozos += fs.statSync(`${web}/${f}`).size; continue; }
  const b = fs.readFileSync(`${web}/${f}`), br = zlib.brotliCompressSync(b, { params: { [zlib.constants.BROTLI_PARAM_QUALITY]: 11, [zlib.constants.BROTLI_PARAM_LGWIN]: 24, [zlib.constants.BROTLI_PARAM_SIZE_HINT]: b.length } }), gz = zlib.gzipSync(b, { level: 9 });
  if (!f.endsWith('.png')) { fs.writeFileSync(`${web}/${f}.br`, br); fs.writeFileSync(`${web}/${f}.gz`, gz); }
  if (/^(js|estilo|index|sw)/.test(f)) cuenta.interfaz += br.length; else if (/^(motor|vista)/.test(f)) cuenta.motor += br.length; else if (f.startsWith('letras')) cuenta.letras += br.length;
}
fs.writeFileSync(`${web}/version.txt`, `${nombre}\n`);
console.log(`${nombre} · en Brotli: interfaz ${cuenta.interfaz} B, motor ${cuenta.motor} B, letras ${cuenta.letras} B, trozos de letras al pedirlos ${cuenta.trozos} B`);
