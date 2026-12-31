// SPDX-License-Identifier: AGPL-3.0-only
// KriptaView y el visor de pdf.js haciendo lo mismo. Uso: node medir.mjs NAVEGADOR kv|pdfjs SITIO REPETICIONES pdf...
// Los dos: ventana de 1280×800, ajuste al ancho, todo servido desde este equipo. «Listo» es que todo lo que se ve está
// dibujado, mirado en cada fotograma. Una línea JSON por PDF, con la mediana y el máximo.
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { execFileSync } from 'node:child_process'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright');
const [,, nav, lector, sitio, reps, ...pdfs] = process.argv, TIPOS = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.wasm': 'application/wasm', '.pdf': 'application/pdf' };
const s = http.createServer((q, r) => {
  const c = decodeURIComponent(new URL(q.url, 'http://x').pathname), f = c.startsWith('/pdf/') ? pdfs[+c.split('/')[2]] : path.join(sitio, c.endsWith('/') ? c + 'index.html' : c);
  if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
  const b = fs.readFileSync(f); r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream', 'content-length': b.length, 'cache-control': 'no-cache' }); r.end(b);
});
await new Promise(a => s.listen(0, '127.0.0.1', a)); const base = `http://127.0.0.1:${s.address().port}`;
const procesos = () => execFileSync('ps', ['-axo', 'pid=,rss=,command='], { encoding: 'utf8', maxBuffer: 1 << 26 }).split('\n').filter(l => l.includes(process.env.PLAYWRIGHT_BROWSERS_PATH)).map(l => l.trim().split(/\s+/, 2).map(Number));
const antes = new Set(procesos().map(p => p[0])), b = await pw[nav].launch(), megas = () => Math.round(procesos().filter(p => !antes.has(p[0])).reduce((a, p) => a + p[1], 0) / 1024);
const opciones = { viewport: { width: 1280, height: 800 }, deviceScaleFactor: 1, serviceWorkers: 'block' }, med = v => v.sort((a, b) => a - b)[v.length >> 1], red = v => Math.round(v * 10) / 10;

// Se mira al acabar el fotograma, cuando ya han corrido los requestAnimationFrame del lector.
const comun = () => { const c = new MessageChannel(), cola = []; c.port1.onmessage = () => cola.shift()(performance.now()); globalThis.fotograma = () => new Promise(si => requestAnimationFrame(() => { cola.push(si); c.port2.postMessage(0); })); };
const dentro = lector === 'kv' ? url => {
  globalThis.banco = { listo: () => !!globalThis.kv?.visor.completo, paginas: () => kv.visor.vista.paginas, marco: () => kv.visor.marco,
    zoom: () => { kv.visor.completo = false; kv.visor.cambiar((v, x, y) => v.zoom(2, x, y)); }, ancho: () => { kv.visor.completo = false; kv.visor.cambiar(v => v.ajustar(1)); },
    ir: n => { kv.visor.completo = false; kv.visor.cambiar(v => v.irAPagina(n)); } };
  if (url) addEventListener('DOMContentLoaded', async () => { const pdf = fetch(url).then(r => r.blob()); while (!globalThis.kv) await new Promise(r => setTimeout(r)); kv.abrir({ bytes: await pdf, nombre: 'p.pdf' }); });
} : () => {
  const v = () => globalThis.PDFViewerApplication?.pdfViewer;
  globalThis.banco = { listo: () => { const p = v(); if (!p?.pagesCount) return false; const w = p._getVisiblePages().views; return w.length > 0 && w.every(x => x.view.renderingState === 3 && (!x.view.detailView || x.view.detailView.renderingState === 3)); }, paginas: () => v().pagesCount, marco: () => document.getElementById('viewerContainer'),
    zoom: () => { v().currentScale = 2; }, ancho: () => { v().currentScaleValue = 'page-width'; }, ir: n => { v().currentPageNumber = n + 1; } };
};
const esperar = p => p.evaluate(async () => { const fin = performance.now() + 20000; while (!banco.listo()) { if (performance.now() > fin) return NaN; await fotograma(); } return performance.now(); });
const accion = (p, que, arg) => p.evaluate(async ([que, arg]) => { const t = performance.now(); banco[que](arg); const sucio = !banco.listo(); do await fotograma(); while (!banco.listo() && performance.now() - t < 20000); return sucio ? performance.now() - t : 0; }, [que, arg]);
const quieto = p => p.waitForTimeout(400);

for (let i = 0; i < pdfs.length; i++) {
  const m = { fria: [], cache: [], zoom: [], salto: [] }; let paginas, memoria = 0, fluidez;
  try {
    const url = `${base}/pdf/${i}/p.pdf`, pagina = lector === 'kv' ? `${base}/index.html` : `${base}/web/viewer.html?file=${encodeURIComponent(url)}#zoom=page-width`;
    for (let k = 0; k < +reps; k++) {
      const c = await b.newContext(opciones), p = await c.newPage(); await p.addInitScript(comun); await p.addInitScript(dentro, url);
      await p.goto(pagina, { waitUntil: 'commit' }); m.fria.push(await esperar(p));
      await p.goto('about:blank'); await p.goto(pagina, { waitUntil: 'commit' }); m.cache.push(await esperar(p)); await quieto(p);
      paginas = await p.evaluate(() => banco.paginas());
      m.zoom.push(await accion(p, 'zoom')); await quieto(p); await accion(p, 'ancho'); await quieto(p);
      if (paginas > 3) for (const n of [paginas >> 1, paginas - 1]) { m.salto.push(await accion(p, 'ir', n)); await quieto(p); }
      if (k === +reps - 1) {
        await accion(p, 'ir', 0); await quieto(p); memoria = megas();
        fluidez = await p.evaluate(async () => {   // 2,5 s a 3.000 px/s, unas tres pantallas y media por segundo
          const e = banco.marco(), t0 = performance.now(), saltos = []; let antes = t0, sin = 0, n = 0;
          while (antes - t0 < 2500) { const t = await fotograma(); saltos.push(t - antes); antes = t; e.scrollTop = Math.max(0, t - t0) * 3; n++; if (!banco.listo()) sin++; if (e.scrollTop >= e.scrollHeight - e.clientHeight - 2) break; }
          saltos.shift(); saltos.sort((a, b) => a - b); return { fps: 1000 * saltos.length / saltos.reduce((a, b) => a + b, 0), p95: saltos[Math.floor(saltos.length * .95)], peor: saltos.at(-1), sin: 100 * sin / n };
        });
        memoria = Math.max(memoria, megas());
      }
      await c.close();
    }
    const dar = v => v.length ? [red(med(v)), red(Math.max(...v))] : null;
    console.log(JSON.stringify({ nav, lector, pdf: path.basename(pdfs[i]), paginas, fria: dar(m.fria), cache: dar(m.cache), zoom: dar(m.zoom), salto: dar(m.salto), fps: red(fluidez.fps), p95: red(fluidez.p95), peor: red(fluidez.peor), sinDibujar: red(fluidez.sin), MB: memoria }));
  } catch (e) { console.log(JSON.stringify({ nav, lector, pdf: path.basename(pdfs[i]), fallo: e.message.split('\n')[0] })); }
}
await b.close(); s.close(); process.exit(0);
