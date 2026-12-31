// SPDX-License-Identifier: AGPL-3.0-only
// Lo común de las pruebas: el sitio servido desde /kriptaview/ dentro de un dominio con más webs, un PDF hecho aquí con
// un poco de todo y los pasos. Hace falta KV_PW, la carpeta con Playwright. Con KV_CADDY, sirve el Caddy de verdad con
// despliegue/kriptaview.caddy; sin él, un servidor de Node con las mismas cabeceras.
import http from 'node:http'; import fs from 'node:fs'; import os from 'node:os'; import path from 'node:path'; import { spawn } from 'node:child_process'; import { createRequire } from 'node:module';
/** Lo que se espera a cada cosa, en ms. En una máquina lenta, más: KV_PLAZO. */
export const PLAZO = +process.env.KV_PLAZO || 6000;
export const pw = createRequire(process.env.KV_PW + '/')('playwright');
const web = path.join(import.meta.dirname, '..'), TIPOS = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.png': 'image/png', '.wasm': 'application/wasm', '.webmanifest': 'application/manifest+json', '.txt': 'text/plain; charset=utf-8' };
const libre = () => new Promise(si => { const s = http.createServer().listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => si(port)); }); });

/** { u, ajenas, cerrar }: `ajenas`, lo pedido fuera de /kriptaview/, que tiene que quedar vacío. */
export async function servir(sitio) {
  sitio = path.resolve(sitio); const ajenas = [], pedidos = []; let cortado = false; const fragmento = fs.readFileSync(`${web}/despliegue/kriptaview.caddy`, 'utf8'), CSP = /Content-Security-Policy "([^"]+)"/.exec(fragmento)[1];
  const s = http.createServer((q, r) => {
    if (cortado === true || cortado && cortado.test(q.url)) return q.socket.destroy();
    pedidos.push(q.url);
    const c = decodeURIComponent(new URL(q.url, 'http://x').pathname), f = path.join(sitio, c.replace('/kriptaview/', '/').replace(/\/$/, '/index.html'));
    if (process.env.KV_CADDY || !c.startsWith('/kriptaview/')) { if (c !== '/favicon.ico') ajenas.push(q.url); r.writeHead(200, { 'content-type': 'text/html' }); return r.end('<!doctype html><title>otra web</title>'); }
    if (!f.startsWith(sitio + path.sep) || !fs.existsSync(f)) { r.writeHead(404); return r.end(); }
    r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream', 'cache-control': /\.[0-9a-f]{10}\.\w+$|\/asia\/[0-9a-f]{10}\//.test(f) ? 'public, max-age=31536000, immutable' : 'no-cache', 'content-security-policy': CSP, 'cross-origin-opener-policy': 'same-origin' }); fs.createReadStream(f).pipe(r);
  });
  await new Promise(si => s.listen(0, '127.0.0.1', si));
  const nodo = s.address().port;
  if (!process.env.KV_CADDY) return { u: `http://localhost:${nodo}/kriptaview/`, ajenas, pedidos, cortar: si => { cortado = si; if (si === true) s.closeAllConnections(); }, cerrar: () => { s.closeAllConnections(); s.close(); } };
  const t = fs.mkdtempSync(path.join(os.tmpdir(), 'kv-')), puerto = await libre();
  fs.mkdirSync(`${t}/kv`); fs.symlinkSync(sitio, `${t}/kv/actual`); fs.writeFileSync(`${t}/k.caddy`, fragmento.replaceAll('/srv/kriptaview', `${t}/kv`));
  fs.writeFileSync(`${t}/Caddyfile`, `{\n\tadmin off\n\tauto_https off\n}\nhttp://localhost:${puerto} {\n\timport ${t}/k.caddy\n\treverse_proxy 127.0.0.1:${nodo}\n}\n`);
  const c = spawn(process.env.KV_CADDY, ['run', '--config', `${t}/Caddyfile`, '--adapter', 'caddyfile'], { stdio: 'ignore', env: { ...process.env, HOME: t, XDG_DATA_HOME: t, XDG_CONFIG_HOME: t } });
  for (let i = 0; i < 100; i++) { try { await fetch(`http://localhost:${puerto}/kriptaview/`); break; } catch { await new Promise(si => setTimeout(si, 50)); } }
  return { u: `http://localhost:${puerto}/kriptaview/`, ajenas, pedidos, cerrar: () => { c.kill(); s.closeAllConnections(); s.close(); fs.rmSync(t, { recursive: true }); } };
}

/** Tres páginas: texto, enlace, nota, dos capas, adjuntos, y un formulario con una suma y un hueco para firmar. */
export function muestra() {
  const o = [], poner = x => o.push(x), js = 'AFSimple_Calculate("SUM", new Array("uno","dos"));', flujo = (d, s) => `<<${d}/Length ${Buffer.byteLength(s, 'latin1')}>>stream\n${s}\nendstream`;
  poner('<</Type/Catalog/Pages 2 0 R/PageLabels<</Nums[0<</S/r>>1<</S/D>>]>>/OCProperties<</OCGs[10 0 R 11 0 R]/D<</Order[10 0 R 11 0 R]/ON[10 0 R]/OFF[11 0 R]>>>>/Names<</EmbeddedFiles<</Names[(datos.csv)12 0 R]>>>>/AcroForm<</Fields[20 0 R 21 0 R 22 0 R 23 0 R 24 0 R 25 0 R 26 0 R]/CO[22 0 R]/DA(/F 12 Tf 0 g)/DR<</Font<</F 3 0 R>>>>>>/Outlines 30 0 R>>');
  poner('<</Type/Pages/Count 3/Kids[4 0 R 5 0 R 6 0 R]>>');
  poner('<</Type/Font/Subtype/Type1/BaseFont/Helvetica/Encoding/WinAnsiEncoding>>');
  const pag = (c, mas) => `<</Type/Page/Parent 2 0 R/MediaBox[0 0 400 500]/Contents ${c} 0 R/Resources<</Font<</F 3 0 R>>/Properties<</A 10 0 R/B 11 0 R>>>>/Annots[${mas}]>>`;
  poner(pag(7, '14 0 R 15 0 R 16 0 R')); poner(pag(8, '')); poner(pag(9, '20 0 R 21 0 R 22 0 R 23 0 R 24 0 R 25 0 R 26 0 R'));
  poner(flujo('', 'BT /F 24 Tf 40 440 Td (Primera p\xe1gina) Tj 0 -40 Td /F 14 Tf (Texto con acentos: cami\xf3n) Tj ET /OC/A BDC 1 0 0 rg 40 200 80 60 re f EMC /OC/B BDC 0 0 1 rg 160 200 80 60 re f EMC'));
  poner(flujo('', 'BT /F 24 Tf 40 440 Td (Segunda p\xe1gina) Tj ET')); poner(flujo('', 'BT /F 24 Tf 40 440 Td (Formulario) Tj ET'));
  poner('<</Type/OCG/Name(Roja)>>'); poner('<</Type/OCG/Name(Azul)>>');
  poner('<</Type/Filespec/F(datos.csv)/UF(datos.csv)/Desc(Datos de prueba)/EF<</F 13 0 R>>>>'); poner(flujo('/Type/EmbeddedFile', 'a;b\n1;2\n'));
  poner('<</Type/Annot/Subtype/Link/Rect[40 380 240 420]/Border[0 0 0]/A<</S/URI/URI(https://example.org/a?b=1)>>>>');
  poner('<</Type/Annot/Subtype/Text/Rect[300 430 324 454]/Contents(Una nota que ya estaba)/T(Ana)/C[1 .8 .2]/F 28>>'); poner('<</Type/Annot/Subtype/Link/Rect[40 60 140 100]/Border[0 0 0]/Dest[6 0 R/Fit]>>');
  poner('null'); poner('null'); poner('null');
  const campo = (t, n, r, mas) => `<</Type/Annot/Subtype/Widget/P 6 0 R/F 4/FT/${t}/T(${n})/Rect[${r}]/DA(/F 12 Tf 0 g)/MK<</BC[0 0 0]>>${mas}>>`;
  poner(campo('Tx', 'uno', '40 380 160 400', '/TU(Primer sumando)')); poner(campo('Tx', 'dos', '40 340 160 360', '')); poner(campo('Tx', 'total', '40 300 160 320', `/AA<</C<</S/JavaScript/JS(${js.replace(/[()]/g, '\\$&')})>>>>`));
  poner(campo('Btn', 'casilla', '40 260 56 276', '/AS/Off/AP<</N<</Si 17 0 R/Off 17 0 R>>>>')); poner(campo('Ch', 'lista', '200 380 340 400', '/Ff 131072/Opt[(rojo)(verde)(azul)]/V(rojo)')); poner(campo('Tx', 'varias', '200 280 360 360', '/Ff 4096')); poner(campo('Sig', 'firma', '40 100 240 160', ''));
  o[16] = flujo('/Type/XObject/Subtype/Form/BBox[0 0 16 16]', '');
  poner('null'); poner('null'); poner('null');
  poner('<</Type/Outlines/First 31 0 R/Last 32 0 R/Count 2>>'); poner('<</Title(Principio)/Parent 30 0 R/Next 32 0 R/Dest[4 0 R/Fit]>>'); poner('<</Title(Formulario)/Parent 30 0 R/Prev 31 0 R/Dest[6 0 R/Fit]>>'); poner('<</Title(Muestra)>>');
  let t = '%PDF-1.7\n'; const donde = o.map((x, i) => { const n = t.length; t += `${i + 1} 0 obj\n${x}\nendobj\n`; return n; }), x = t.length;
  t += `xref\n0 ${o.length + 1}\n0000000000 65535 f \n${donde.map(n => `${String(n).padStart(10, '0')} 00000 n \n`).join('')}trailer<</Size ${o.length + 1}/Root 1 0 R/Info 33 0 R>>\nstartxref\n${x}\n%%EOF`;
  return Buffer.from(t, 'latin1');
}

/** `n` páginas iguales, para lo que solo pasa en un documento largo. */
export function largo(n) {
  const o = ['<</Type/Catalog/Pages 2 0 R>>', `<</Type/Pages/Count ${n}/Kids[${Array.from({ length: n }, (_, i) => `${i + 4} 0 R`).join(' ')}]>>`, '<</Length 21>>stream\n40 40 320 420 re S    \nendstream', ...Array(n).fill('<</Type/Page/Parent 2 0 R/MediaBox[0 0 400 500]/Contents 3 0 R>>')];
  let t = '%PDF-1.7\n'; const donde = o.map((x, i) => { const d = t.length; t += `${i + 1} 0 obj\n${x}\nendobj\n`; return d; }), x = t.length;
  return Buffer.from(`${t}xref\n0 ${o.length + 1}\n0000000000 65535 f \n${donde.map(d => `${String(d).padStart(10, '0')} 00000 n \n`).join('')}trailer<</Size ${o.length + 1}/Root 1 0 R>>\nstartxref\n${x}\n%%EOF`, 'latin1');
}

/** Una página ya preparada. `p.abrir(bytes, nombre)`, `p.listo()`, `p.v(f, x)` evalúa. */
export async function pagina(n, u, { movil, iniciar, ...mas } = {}) {
  const { defaultBrowserType, isMobile, ...tel } = pw.devices[n === 'webkit' ? 'iPhone 15' : 'Pixel 7'], b = await navegador(n);
  const c = await b.newContext({ locale: 'es-ES', colorScheme: 'light', ...movil ? { ...tel, ...n === 'firefox' ? {} : { isMobile } } : { viewport: { width: 1200, height: 800 } }, ...mas });
  const p = await c.newPage(), errores = p.errores = []; p.setDefaultTimeout(PLAZO);
  p.on('console', m => m.type() === 'error' && !/interactive-widget/.test(m.text()) && !(n === 'webkit' && p.fotografiando) && errores.push(m.text().slice(0, 300))); p.on('pageerror', e => errores.push(String(e.stack ?? e).slice(0, 400)));
  p.on('request', r => { if (!r.url().startsWith(u) && !/^(blob|data):/.test(r.url())) errores.push(`pide ${r.url()}`); });
  if (process.env.KV_NUCLEOS) await p.addInitScript(n => Object.defineProperty(Navigator.prototype, 'hardwareConcurrency', { get: () => n }), +process.env.KV_NUCLEOS);   // como en un equipo con menos
  if (iniciar) await p.addInitScript(iniciar);
  await p.goto(u); await p.waitForFunction(() => globalThis.kv);
  if (process.env.KV_FRENO && n === 'chromium') await (await c.newCDPSession(p)).send('Emulation.setCPUThrottlingRate', { rate: +process.env.KV_FRENO });
  p.v = (f, x) => p.evaluate(f, x);
  p.listo = async () => { await p.waitForFunction(() => kv.visor.vista && kv.visor.completo && !kv.visor.enGesto && !document.body.classList.contains('abriendo')); };
  p.abrir = async (bytes, nombre = 'muestra.pdf', o = {}) => {
    await p.v(({ d, nombre, o }) => { const s = atob(d), b = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i); kv.abrir({ bytes: new Blob([b], { type: 'application/pdf' }), nombre, ...o }); }, { d: Buffer.from(bytes).toString('base64'), nombre, o });
    if (!o.espera) { await p.waitForFunction(x => kv.app.doc?.nombre === x, nombre); await p.listo(); }
  };
  /** Un punto de la página (en puntos del PDF, desde arriba), en la ventana. */
  p.punto = (pag, x, y) => p.v(([pag, x, y]) => { const e = kv.visor.hojas.get(pag), [w, a] = kv.visor.medidas(pag), r = e.getBoundingClientRect(); return [r.left + x / w * r.width, r.top + y / a * r.height]; }, [pag, x, y]);
  p.foto = async f => { p.fotografiando = true; await p.screenshot({ path: f }); await p.waitForTimeout(30); p.fotografiando = false; };
  return p;
}
const abiertos = new Map();
const navegador = n => { if (!abiertos.has(n)) abiertos.set(n, pw[n].launch(n === 'chromium' ? { channel: 'chromium' } : {})); return abiertos.get(n); };

/** Ejecuta `grupos` en cada navegador: { nombre: async (paso, n, u) => … }. Los grupos van a la vez; los pasos de uno, seguidos. */
export async function probar(titulo, sitio, cuales, grupos) {
  const s = await servir(sitio); let mal = 0, bien = 0; const solo = process.env.SOLO, t0 = Date.now();
  await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(async n => {
    const cola = Object.entries(grupos).filter(([g]) => !solo || g.includes(solo));
    await Promise.all([0, 1].map(async () => {
      for (let g; (g = cola.shift());) {
        const paginas = [], paso = async (que, f) => { try { if (await f() === false) throw new Error('no se cumple'); bien++; } catch (e) { mal++; console.log(`${n} FALLA ${g[0]}: ${que} - ${e.message.split('\n').slice(0, 2).join(' ').slice(0, 260)}`); if (process.env.KV_FALLOS) await paginas.at(-1)?.foto(`${process.env.KV_FALLOS}/${n}-${g[0]}-${mal}.png`).catch(() => {}); } };
        const nueva = async o => { const p = await pagina(n, s.u, o); paginas.push(p); return p; };
        try { await g[1](paso, n, nueva); } catch (e) { mal++; console.log(`${n} FALLO ${g[0]}: ${e.message.slice(0, 300)}`); }
        for (const p of paginas) { if (p.errores.length) { mal++; console.log(`${n} ERRORES ${g[0]}: ${[...new Set(p.errores)].slice(0, 4).join(' || ')}`); } await p.context().close(); }
      }
    }));
  }));
  if (s.ajenas.length) { mal++; console.log('PIDE FUERA DE /kriptaview/:', [...new Set(s.ajenas)].join(' ')); }
  for (const b of abiertos.values()) await (await b).close(); s.cerrar();
  console.log(`${titulo}: ${bien} bien, ${mal} mal, ${((Date.now() - t0) / 1000).toFixed(0)} s`); process.exit(mal ? 1 : 0);
}
