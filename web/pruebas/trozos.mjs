// SPDX-License-Identifier: AGPL-3.0-only
// Abrir por trozos mientras el PDF se baja: que se vea lo mismo que entero, y qué pasa si la red se corta o el fichero cambia a mitad.
// Uso: KV_PW=… node trozos.mjs SITIO [navegador…]. SITIO: la carpeta de la web ya montada (js/, motor/, letras/).
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright'), [,, sitio, ...cuales] = process.argv;
const dormir = ms => new Promise(r => setTimeout(r, ms));
const TIPOS = { '.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm' };

// 40 páginas de unos 50 KB cada una: 2 MB
const PAGINAS = 40, largo = (() => {
  const o = ['<</Type/Catalog/Pages 2 0 R>>', `<</Type/Pages/Count ${PAGINAS}/Kids[${Array.from({ length: PAGINAS }, (_, i) => `${4 + 2 * i} 0 R`).join(' ')}]>>`,
    '<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>'];
  for (let i = 0; i < PAGINAS; i++) {
    const c = `0.${i % 9} 0.5 0 rg ${i * 5} 20 90 90 re f BT /F 40 Tf 20 200 Td (Hoja ${i}) Tj ET\n`.padEnd(50000);
    o.push(`<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 400]/Contents ${5 + 2 * i} 0 R/Resources<</Font<</F 3 0 R>>>>>>`, `<</Length ${c.length}>>stream\n${c}\nendstream`);
  }
  let t = '%PDF-1.7\n'; const en = o.map((v, i) => { const a = t.length; t += `${i + 1} 0 obj\n${v}\nendobj\n`; return a; }), x = t.length;
  t += `xref\n0 ${o.length + 1}\n0000000000 65535 f \n${en.map(a => `${String(a).padStart(10, 0)} 00000 n \n`).join('')}trailer\n<</Size ${o.length + 1}/Root 1 0 R>>\nstartxref\n${x}\n%%EOF\n`;
  return Buffer.from(t, 'latin1');
})();
const cifrado = fs.readFileSync(path.join(import.meta.dirname, '../../nucleo/tests/datos/aes_256.pdf'));

// Cada navegador, con su servidor: `modo`; `n`, las peticiones del PDF, y `resto`, las que piden de una vez lo que falta, son suyos.
async function probar(cual) {
  let modo = '', n = 0, resto = 0, mal = 0;
  const s = http.createServer(async (q, r) => {
    const c = new URL(q.url, 'http://x').pathname;
    if (c === '/') { r.writeHead(200, { 'content-type': 'text/html' }); return r.end('<!doctype html>'); }
    if (!c.endsWith('.pdf')) {
      const f = path.join(sitio, c);
      if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
      r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream' }); return r.end(fs.readFileSync(f));
    }
    const b = c === '/cifrado.pdf' ? cifrado : largo, m = modo !== 'sin trozos' && /bytes=(\d+)-(\d+)/.exec(q.headers.range ?? ''), a = m ? +m[1] : 0, z = m ? +m[2] + 1 : b.length;
    n++; resto += !!m && z - a > 300000;
    if (modo === 'muere' && resto || modo === 'pronto' && n > 2) return q.socket.destroy();
    r.writeHead(m ? 206 : 200, { etag: modo === 'cambia' && resto ? '"v2"' : '"v1"', 'cache-control': 'no-store', 'content-length': z - a,
      ...(modo !== 'sin trozos' && { 'accept-ranges': 'bytes' }), ...(m && { 'content-range': `bytes ${a}-${z - 1}/${b.length}` }) });
    if (!m) { r.write(b.subarray(a, a + 1000)); await dormir(1000); return r.destroyed || r.end(b.subarray(a + 1000, z)); }
    if (z - a > 300000) {
      if (modo === 'corta' && resto < 3) { r.write(b.subarray(a, a + 200000)); await dormir(50); return q.socket.destroy(); }
      await dormir(400);
    }
    r.end(b.subarray(a, z));
  });
  await new Promise(a => s.listen(0, '127.0.0.1', a));
  const nav = await pw[cual].launch();
  const ver = async (que, m, pdf, clave, bien) => {
    modo = m; n = resto = 0;
    const p = await (await nav.newContext()).newPage();
    await p.goto(`http://127.0.0.1:${s.address().port}/`);
    const r = await p.evaluate(usar, [pdf, clave]).catch(e => ({ error: String(e) })), ok = bien(r);
    mal += !ok; console.log(cual, ok ? 'bien' : 'MAL ', que, `(${n} peticiones)`, JSON.stringify(r));
    await p.context().close();
  };
  const entero = r => r.guardar === largo.length && r.igual && r.que.includes('completo') && r.texto > 0;
  await ver('red lenta', '', '/largo.pdf', null, r => entero(r) && n < 10);
  await ver('el servidor no da trozos', 'sin trozos', '/largo.pdf', null, r => r.guardar === largo.length && r.igual && n === 2); // la otra, la de comparar
  await ver('la descarga se corta y sigue', 'corta', '/largo.pdf', null, entero);
  await ver('la red muere', 'muere', '/largo.pdf', null, r => r.que?.includes('cortado') && r.paginas === PAGINAS && r.guardar === 'KV_E_RED');
  await ver('el fichero cambia', 'cambia', '/largo.pdf', null, entero);
  await ver('muere al abrir', 'pronto', '/largo.pdf', null, r => r.abrir === 'KV_E_RED');
  await ver('cifrado', '', '/cifrado.pdf', 'clavé', r => r.pide === 'KV_E_CONTRASENA' && r.igual && r.paginas === 1 && n === 3); // empezar, su trozo y la de comparar
  await nav.close(); s.close();
  return mal;
}

// En la página
async function usar([pdf, clave]) {
  const { Motor } = await import('/js/motor.js'), sale = {}, que = [], fuente = { url: pdf };
  const plazo = (p, ms) => Promise.race([p.catch(e => e.codigo ?? String(e)), new Promise(r => setTimeout(r, ms, 'espera'))]);
  const huella = async (m, pagina) => {
    const i = await m.pintar({ pagina, ancho: 300, alto: 400, x: 0, y: 0, w: 300, h: 400 }), c = new OffscreenCanvas(300, 400).getContext('2d');
    c.drawImage(i, 0, 0);
    return [...new Uint8Array(await crypto.subtle.digest('SHA-256', c.getImageData(0, 0, 300, 400).data))].slice(0, 6).join();
  };
  let m;
  try { m = await Motor.abrir(fuente, undefined, { siempre: true }); }
  catch (e) {
    if (!clave) return { abrir: e.codigo };
    sale.pide = e.codigo;
    m = await Motor.abrir(fuente, clave);           // sin bajarlo otra vez
  }
  for (const e of ['completo', 'cortado', 'perdido']) m.addEventListener(e, () => que.push(e));
  sale.paginas = m.info.paginas;
  const ultima = sale.paginas - 1, una = await plazo(huella(m, 0), 9000), otra = await plazo(huella(m, ultima), 9000);
  sale.guardar = await plazo(m.producir('guardar', {}).then(r => r.bytes.size), 25000);
  sale.texto = await plazo(m.leer('texto', { pagina: 0 }).then(t => t.u.length), 5000);
  await new Promise(r => setTimeout(r, 300));
  sale.que = que; m.cerrar();
  // Lo mismo, bajado entero antes de abrir
  const bytes = await fetch(pdf).then(r => r.blob(), () => null);
  if (bytes) { const e = await Motor.abrir(bytes, clave ?? undefined); sale.igual = una === await huella(e, 0) && otra === await huella(e, ultima); e.cerrar(); }
  return sale;
}

const fallos = await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(probar));
process.exit(fallos.some(Boolean) ? 1 : 0);
