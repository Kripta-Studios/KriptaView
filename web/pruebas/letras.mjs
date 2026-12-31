// SPDX-License-Identifier: AGPL-3.0-only
// Los PDF chinos, japoneses y coreanos que no llevan su letra: que se vean, que solo pidan lo suyo y qué pasa si la red va lenta o falla.
// Uso: KV_PW=… node letras.mjs SITIO [navegador…]. SITIO: la carpeta de la web ya montada (js/, motor/, letras/).
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright'), [,, sitio, ...cuales] = process.argv;
const dormir = ms => new Promise(r => setTimeout(r, ms));
const TIPOS = { '.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm' };

// Una página por idioma: arriba, letra latina; debajo, la suya, sin nada dentro
const TEXTOS = [['UniGB', 'GB1', 'STSong-Light', '中文显示直角海与骨'], ['UniCNS', 'CNS1', 'MSung-Light', '中文顯示直角海與骨'], ['UniJIS', 'Japan1', 'Ryumin-Light', '日本語の表示直す角'], ['UniKS', 'Korea1', 'HYSMyeongJo-Medium', '한국어표시서울의산']];
const hex = t => [...t].map(c => c.charCodeAt(0).toString(16).padStart(4, 0)).join('');
function pdf(textos) {
  const o = ['<</Type/Catalog/Pages 2 0 R>>', `<</Type/Pages/Count ${textos.length}/Kids[${textos.map((_, i) => `${4 + 4 * i} 0 R`).join(' ')}]>>`, '<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>'];
  textos.forEach(([cmap, orden, letra, t], i) => {
    const n = 4 + 4 * i, c = `BT /L 20 Tf 20 160 Td (Latina) Tj /A 30 Tf 0 -80 Td <${t && hex(t)}> Tj ET`;
    o.push(`<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 200]/Contents ${n + 1} 0 R/Resources<</Font<</L 3 0 R/A ${n + 2} 0 R>>>>>>`, `<</Length ${c.length}>>stream\n${c}\nendstream`,
      `<</Type/Font/Subtype/Type0/BaseFont/${letra}/Encoding/${cmap}-UTF16-H/DescendantFonts[${n + 3} 0 R]>>`, `<</Type/Font/Subtype/CIDFontType0/BaseFont/${letra}/CIDSystemInfo<</Registry(Adobe)/Ordering(${orden})/Supplement 2>>/DW 1000>>`);
  });
  let t = '%PDF-1.7\n'; const en = o.map((v, i) => { const a = t.length; t += `${i + 1} 0 obj\n${v}\nendobj\n`; return a; }), x = t.length;
  t += `xref\n0 ${o.length + 1}\n0000000000 65535 f \n${en.map(a => `${String(a).padStart(10, 0)} 00000 n \n`).join('')}trailer\n<</Size ${o.length + 1}/Root 1 0 R>>\nstartxref\n${x}\n%%EOF\n`;
  return Buffer.from(t, 'latin1');
}
const PDFS = { '/asia.pdf': pdf(TEXTOS), '/latina.pdf': pdf([['UniGB', 'GB1', 'STSong-Light', '']]) };

async function probar(cual) {
  let modo = '', pedidos = [], mal = 0;
  const s = http.createServer(async (q, r) => {
    const c = new URL(q.url, 'http://x').pathname;
    if (c === '/') { r.writeHead(200, { 'content-type': 'text/html' }); return r.end('<!doctype html>'); }
    if (c === '/modo') { modo = q.url.split('?')[1]; return r.end(); }
    if (PDFS[c]) return r.end(PDFS[c]);
    const f = path.join(sitio, c), suya = /asia|trozo\.js|js\/letras\.js/.test(c);
    if (suya) pedidos.push(c);
    if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
    if (suya && modo === 'lenta') await dormir(1000);
    if (/\.bin$/.test(c) && c.includes('asia') && modo === 'muerta') return q.socket.destroy();
    r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream' }); r.end(fs.readFileSync(f));
  });
  await new Promise(a => s.listen(0, '127.0.0.1', a));
  const nav = await pw[cual].launch(), origen = `http://127.0.0.1:${s.address().port}`;
  const ver = async (que, m, f, dato, bien) => {
    modo = m; pedidos = [];
    const p = await (await nav.newContext()).newPage(), fuera = [];
    p.on('request', q => { if (!/^(blob|data):/.test(q.url()) && !q.url().startsWith(origen)) fuera.push(q.url()); });
    await p.goto(`${origen}/`);
    const r = await p.evaluate(f, dato).catch(e => ({ error: String(e) })), ok = bien(r) && !fuera.length;
    mal += !ok; console.log(cual, ok ? 'bien' : 'MAL ', que, `(${pedidos.length} peticiones de letras)`, JSON.stringify(r));
    await p.context().close();
    return r;
  };
  await ver('sin nada de Asia no se pide nada', '', usar, ['/latina.pdf', 1], r => r.paginas[0].latina && !r.paginas[0].primera && !r.sucesos.length && !pedidos.length);
  const una = await ver('las cuatro', '', usar, ['/asia.pdf', 1], r => r.paginas.every(p => p.primera && p.latina && p.antes === 0 && p.despues > 2000 && p.igual) && r.texto === TEXTOS[2][3] && r.busca === 2 && !r.sucesos.includes('sinLetras'));
  await ver('con cuatro Workers, lo mismo', '', usar, ['/asia.pdf', 4], r => r.paginas?.every((p, i) => p.suma === una.paginas[i].suma));
  await ver('red lenta: la página sale antes que sus letras', 'lenta', usar, ['/asia.pdf', 2], r => r.paginas[0].tarda < 900 && r.paginas.every((p, i) => p.primera && p.latina && p.suma === una.paginas[i].suma));
  await ver('la red falla y vuelve', 'muerta', reintentar, '/asia.pdf', r => r.avisos === 1 && r.latina && r.sin === 0 && r.despues > 2000 && r.otra === 2);
  await nav.close(); s.close();
  return mal;
}

// En la página
async function usar([pdf, obreros]) {
  const { Motor } = await import('/js/motor.js'), m = await Motor.abrir({ url: pdf }, null, { obreros }), sucesos = [], paginas = [];
  for (const q of ['letras', 'sinLetras']) m.addEventListener(q, () => sucesos.push(q));
  while (m.porAbrir) await new Promise(si => setTimeout(si, 20));
  const pide = pagina => ({ pagina, ancho: 600, alto: 400, x: 0, y: 0, w: 600, h: 400 });
  const mirar = i => {
    const c = new OffscreenCanvas(600, 400).getContext('2d'); c.drawImage(i, 0, 0);
    const d = c.getImageData(0, 0, 600, 400).data, tinta = (a, b) => { let n = 0; for (let k = a * 2400; k < b * 2400; k += 4) n += d[k] < 128; return n; };
    let suma = 0; for (const v of d) suma = Math.imul(suma, 31) + v | 0;
    return { latina: tinta(0, 110) > 200, suya: tinta(110, 400), suma };
  };
  for (let p = 0; p < m.info.paginas; p++) {
    const llegan = new Promise(si => m.addEventListener('letras', si, { once: true })), t = performance.now();
    const a = await m.pintar(pide(p)), tarda = Math.round(performance.now() - t), primera = !!a.incompleta, x = mirar(a);
    let b = a;
    if (primera) { while (b.incompleta) { await Promise.race([llegan, new Promise(si => setTimeout(si, 3000))]); await new Promise(si => setTimeout(si, 50)); b = await m.pintar(pide(p)); } }
    const y = mirar(b), z = mirar(await m.pintar({ ...pide(p), esperar: true }));
    paginas.push({ primera, tarda, latina: x.latina, antes: x.suya, despues: y.suya, suma: y.suma, igual: y.suma === z.suma });
  }
  const r = { paginas, sucesos };
  if (paginas.length > 2) {
    r.texto = String.fromCodePoint(...(await m.leer('texto', { pagina: 2 })).u).replace(/\s|Latina|\0/g, '');
    m.addEventListener('hallazgos', e => { r.busca = e.datos.total; });
    await m.leer('buscar', { id: 1, consulta: '直角' });
    for (let i = 0; i < 100 && !r.busca; i++) await new Promise(si => setTimeout(si, 20));
  }
  m.cerrar();
  return r;
}
async function reintentar(pdf) {
  const { Motor } = await import('/js/motor.js'), m = await Motor.abrir({ url: pdf }, null, { obreros: 1 });
  let avisos = 0; m.addEventListener('sinLetras', () => avisos++);
  const pide = { pagina: 0, ancho: 600, alto: 400, x: 0, y: 0, w: 600, h: 400 };
  const tinta = (i, a, b) => { const c = new OffscreenCanvas(600, 400).getContext('2d'); c.drawImage(i, 0, 0); const d = c.getImageData(0, a, 600, b - a).data; let n = 0; for (let k = 0; k < d.length; k += 4) n += d[k] < 128; return n; };
  const una = await m.pintar({ ...pide, esperar: true }); await m.pintar({ ...pide, esperar: true });
  const r = { avisos, latina: tinta(una, 0, 110) > 200, sin: tinta(una, 110, 400) };
  m.reintentarLetras(); await m.pintar({ ...pide, esperar: true }); r.otra = avisos;
  await fetch('/modo?'); m.reintentarLetras();
  r.despues = tinta(await m.pintar({ ...pide, esperar: true }), 110, 400);
  m.cerrar();
  return r;
}

const r = await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(probar));
process.exit(r.some(n => n) ? 1 : 0);
