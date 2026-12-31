// SPDX-License-Identifier: AGPL-3.0-only
// Primera página con red lenta: KriptaView espera al fichero entero; pdf.js pide trozos si el servidor los da.
// Uso: node red.mjs SITIO_KV SITIO_PDFJS|- PDF [Mbit/s] [ms de ida y vuelta]. Solo Chromium. El programa ya está en la caché.
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright'), [,, kv, pdfjs, pdf, mbit = 20, ida = 40] = process.argv, bytes = fs.readFileSync(pdf);
const TIPOS = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.wasm': 'application/wasm' };
const s = http.createServer(async (q, r) => {
  const c = decodeURIComponent(new URL(q.url, 'http://x').pathname);
  if (c !== '/p.pdf') { const f = path.join(c.startsWith('/kv/') ? kv : pdfjs, c.replace(/^\/(kv|pdfjs)\//, '')); if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); } r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream' }); return r.end(fs.readFileSync(f)); }
  const m = /bytes=(\d+)-(\d*)/.exec(q.headers.range ?? ''), a = m ? +m[1] : 0, z = m && m[2] ? +m[2] + 1 : bytes.length, porTurno = mbit * 1e6 / 8 / 50;
  await new Promise(x => setTimeout(x, +ida)); r.writeHead(m ? 206 : 200, { 'content-type': 'application/pdf', 'accept-ranges': 'bytes', 'content-length': z - a, ...(m ? { 'content-range': `bytes ${a}-${z - 1}/${bytes.length}` } : {}) });
  for (let i = a; i < z && !r.destroyed; i += porTurno) { r.write(bytes.subarray(i, Math.min(z, i + porTurno))); await new Promise(x => setTimeout(x, 20)); } r.end();
});
await new Promise(a => s.listen(0, '127.0.0.1', a)); const b = `http://127.0.0.1:${s.address().port}`, n = await pw.chromium.launch();
for (const quien of pdfjs === '-' ? ['kv'] : ['kv', 'pdfjs']) { const t = []; for (let k = 0; k < 3; k++) {
  const p = await (await n.newContext({ viewport: { width: 1280, height: 800 }, serviceWorkers: 'block' })).newPage();
  if (quien === 'kv') { await p.goto(`${b}/kv/index.html`); t.push(await p.evaluate(async () => { while (!globalThis.kv) await new Promise(r => setTimeout(r, 5)); const t = performance.now(); kv.abrir({ bytes: await (await fetch('/p.pdf')).blob(), nombre: 'p' }); while (!kv.visor.completo) await new Promise(requestAnimationFrame); return performance.now() - t; })); }
  else { await p.goto(`${b}/pdfjs/web/viewer.html?file=#zoom=page-width`); t.push(await p.evaluate(async () => { await PDFViewerApplication.initializedPromise; const t = performance.now(); PDFViewerApplication.open({ url: '/p.pdf' }); while (PDFViewerApplication.pdfViewer.getPageView(0)?.renderingState !== 3) await new Promise(requestAnimationFrame); return performance.now() - t; })); }
  await p.context().close(); }
  console.log(path.basename(pdf), `${(bytes.length / 1e6).toFixed(1)} MB a ${mbit} Mbit/s:`, quien, t.sort((a, b) => a - b).map(x => Math.round(x)).join(' / '), 'ms'); }
await n.close(); s.close(); process.exit(0);
