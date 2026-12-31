// SPDX-License-Identifier: AGPL-3.0-only
// Servidor local para probarlo: node servir.mjs [carpeta] [puerto]. Solo ficheros, solo en este equipo.
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path';
const [,, carpeta = '.', puerto = '8080'] = process.argv, raiz = path.resolve(carpeta);
const TIPOS = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.png': 'image/png', '.wasm': 'application/wasm', '.webmanifest': 'application/manifest+json', '.pdf': 'application/pdf', '.ttf': 'font/ttf' };
const s = http.createServer((q, r) => {
  let f = path.join(raiz, decodeURIComponent(new URL(q.url, 'http://x').pathname));
  if (f.endsWith(path.sep)) f += 'index.html';
  if (!f.startsWith(raiz + path.sep) || !fs.statSync(f, { throwIfNoEntry: false })?.isFile()) { r.writeHead(404); return r.end(); }
  r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream', 'content-length': fs.statSync(f).size, 'cache-control': 'no-cache' });
  fs.createReadStream(f).pipe(r);
}).listen(+puerto, '127.0.0.1', () => console.log(`http://localhost:${s.address().port}/`));   // puerto 0: uno libre
