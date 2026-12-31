// SPDX-License-Identifier: AGPL-3.0-only
// Abre, amplía y salta sin parar en WebKit y cuenta las pestañas que se caen. Uso: node caidas-webkit.mjs SITIO PDF SEGUNDOS
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/x.js')('playwright'); const [web, pdf, seg] = process.argv.slice(2);
const tipos = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm', '.css': 'text/css', '.svg': 'image/svg+xml', '.webmanifest': 'application/json' };
const s = http.createServer((q, r) => { const u = decodeURIComponent(q.url.split('?')[0]); const f = u === '/p.pdf' ? pdf : path.join(web, u === '/' ? 'index.html' : u); fs.readFile(f, (e, d) => { r.writeHead(e ? 404 : 200, { 'content-type': tipos[path.extname(f)] ?? 'application/octet-stream' }); r.end(d); }); });
await new Promise(r => s.listen(0, '127.0.0.1', r)); const base = 'http://127.0.0.1:' + s.address().port;
const b = await pw.webkit.launch(), fin = Date.now() + seg * 1000; let n = 0, caidas = 0, otros = 0; const cuando = [];
while (Date.now() < fin) {
  const c = await b.newContext({ serviceWorkers: 'block' }), p = await c.newPage(); let caida = false, paso = 'abrir'; p.on('crash', () => { caida = true; }); n++;
  try {
    await p.goto(base + '/index.html'); await p.waitForFunction(() => globalThis.kv, null, { timeout: 15000 });
    await p.evaluate(async () => { kv.abrir({ bytes: await (await fetch('/p.pdf')).blob(), nombre: 'p.pdf' }); });
    await p.waitForFunction(() => kv.visor.completo, null, { timeout: 15000 });
    for (paso of ['zoom', 'ancho', 'salto', 'salto2']) { await p.evaluate(q => { kv.visor.completo = false; kv.visor.cambiar((v, x, y) => q === 'zoom' ? v.zoom(2, x, y) : q === 'ancho' ? v.ajustar(1) : v.irAPagina(q === 'salto' ? v.paginas >> 1 : v.paginas - 1)); }, paso); await p.waitForTimeout(120); }
  } catch (e) { if (caida || /closed|crash/i.test(e.message)) caida = true; else { otros++; cuando.push(e.message.slice(0, 80)); } }
  if (caida) { caidas++; cuando.push(paso); }
  await c.close().catch(() => {});
}
console.log(JSON.stringify({ aperturas: n, caidas, otros, cuando: cuando.slice(0, 8) })); await b.close(); process.exit(caidas || otros ? 1 : 0);
