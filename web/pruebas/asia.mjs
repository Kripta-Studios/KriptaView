// SPDX-License-Identifier: AGPL-3.0-only
// PDF chinos, japoneses y coreanos que no llevan su letra dentro: se ven, se baja solo lo que piden, se avisa si no llega y,
// una vez vistos, también salen sin conexión. Uso: node asia.mjs SITIO [navegadores]
import { PLAZO, pw, servir } from './comun.mjs';
const [,, sitio, ...cuales] = process.argv; let bien = 0, mal = 0;
const PAGINAS = [['Adobe', 'Japan1', 'HeiseiKakuGo-W5', 'UniJIS-UTF16-H', '東京都渋谷区の天気'], ['Adobe', 'GB1', 'STSong-Light', 'UniGB-UTF16-H', '中华人民共和国的汉字'], ['Adobe', 'Korea1', 'HYSMyeongJo-Medium', 'UniKS-UTF16-H', '대한민국 서울특별시']];
const pdf = (() => {
  const o = ['<</Type/Catalog/Pages 2 0 R>>', `<</Type/Pages/Count 3/Kids[${PAGINAS.map((_, i) => `${3 + 5 * i} 0 R`).join(' ')}]>>`], hex = t => [...t].map(c => c.charCodeAt(0).toString(16).padStart(4, 0)).join('');
  PAGINAS.forEach(([r, q, f, e, t], i) => { const n = 3 + 5 * i, c = `BT /F 30 Tf 20 100 Td <${hex(t)}> Tj ET`; o.push(`<</Type/Page/Parent 2 0 R/MediaBox[0 0 340 200]/Contents ${n + 1} 0 R/Resources<</Font<</F ${n + 2} 0 R>>>>>>`, `<</Length ${c.length}>>stream\n${c}\nendstream`, `<</Type/Font/Subtype/Type0/BaseFont/${f}/Encoding/${e}/DescendantFonts[${n + 3} 0 R]>>`, `<</Type/Font/Subtype/CIDFontType0/BaseFont/${f}/CIDSystemInfo<</Registry(${r})/Ordering(${q})/Supplement 0>>/FontDescriptor ${n + 4} 0 R/DW 1000>>`, `<</Type/FontDescriptor/FontName/${f}/Flags 4/FontBBox[0 -200 1000 900]/ItalicAngle 0/Ascent 880/Descent -120/CapHeight 700/StemV 90>>`); });
  let t = '%PDF-1.7\n'; const en = o.map((v, i) => { const a = t.length; t += `${i + 1} 0 obj\n${v}\nendobj\n`; return a; }), x = t.length;
  return `${t}xref\n0 ${o.length + 1}\n0000000000 65535 f \n${en.map(a => `${String(a).padStart(10, 0)} 00000 n \n`).join('')}trailer\n<</Size ${o.length + 1}/Root 1 0 R>>\nstartxref\n${x}\n%%EOF\n`;
})();
await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(async n => {
  const ver = (que, si, mas = '') => { if (si) bien++; else { mal++; console.log(`${n} FALLA asia: ${que} ${mas}`); } };
  const s = await servir(sitio), b = await pw[n].launch(n === 'chromium' ? { channel: 'chromium' } : {}), c = await b.newContext({ locale: 'es-ES', viewport: { width: 900, height: 700 } }), p = await c.newPage(), fallos = []; let fase = 'instalar'; const plazo = setTimeout(async () => { mal++; console.log(`${n} FALLO asia: se para en «${fase}»`); b.close(); }, Math.max(60000, 6 * PLAZO)); p.setDefaultTimeout(Math.max(15000, PLAZO)); p.on('pageerror', e => fallos.push(e.message));
  const abrir = async () => { await p.waitForFunction(() => globalThis.kv); await p.evaluate(d => kv.abrir({ bytes: new Blob([d]), nombre: 'asia.pdf' }), pdf); };
  /** Tinta de cada página, en tantos por mil de lo que ocupa: sin letras, cero. */
  const tinta = () => p.evaluate(async () => {
    const r = [];
    for (let i = 0; i < 3; i++) { const m = await kv.visor.motor.pintar({ pagina: i, ancho: 340, alto: 200, x: 0, y: 0, w: 340, h: 200, giro: 0, tema: 0, esperar: true }).catch(() => null); if (!m) { r.push(-1); continue; }
      const l = new OffscreenCanvas(340, 200).getContext('2d'); l.drawImage(m, 0, 0); const d = l.getImageData(0, 0, 340, 200).data; let k = 0; for (let j = 0; j < d.length; j += 4) if (d[j] < 128) k++; r.push(k); }
    return r;
  });
  /** Lo mismo, en lo que se ve en la ventana. */
  const aLaVista = () => p.evaluate(() => { let k = 0; for (const e of document.querySelectorAll('.hoja canvas')) { const l = new OffscreenCanvas(e.width, e.height).getContext('2d'); l.drawImage(e, 0, 0); const d = l.getImageData(0, 0, e.width, e.height).data; for (let j = 0; j < d.length; j += 4) if (d[j + 3] && d[j] < 128) k++; } return k; });
  const llegan = () => p.waitForFunction(() => { for (const e of document.querySelectorAll('.hoja canvas')) { const l = new OffscreenCanvas(e.width, e.height).getContext('2d'); l.drawImage(e, 0, 0); const d = l.getImageData(0, 0, e.width, e.height).data; for (let j = 0; j < d.length; j += 4) if (d[j + 3] && d[j] < 128) return true; } return false; }, null, { polling: 100 }).then(() => true, () => false);
  const trozos = () => s.pedidos.filter(x => /\/asia\/[0-9a-f]{10}\//.test(x));
  try {
    // 1. Sin las letras: la página sale sin ellas y se dice.
    await p.goto(s.u); await p.evaluate(() => navigator.serviceWorker?.ready); await p.reload(); s.cortar(/\/letras\/asia\//);
    ver('al instalarse no baja ninguna', trozos().length === 0, trozos().length);
    fase = 'abrir'; await abrir(); fase = 'avisar';
    const aviso = () => p.waitForFunction(() => !document.getElementById('aviso').hidden && /chinas, japonesas o coreanas/.test(document.getElementById('aviso').textContent), null, { timeout: Math.max(20000, PLAZO) }).then(() => true, () => false);
    ver('si no se pueden bajar, avisa', await aviso()); ver('y la página se ve sin ellas', await aLaVista() === 0);
    await p.getByRole('button', { name: 'Reintentar' }).click(); ver('si vuelve a fallar, avisa otra vez', await aviso());
    // 2. Vuelve la red.
    fase = 'reintentar'; s.cortar(false); await p.getByRole('button', { name: 'Reintentar' }).click();
    ver('al reintentar, la página se repinta con ellas', await llegan()); ver('y el aviso se va', await p.evaluate(() => document.getElementById('aviso').hidden));
    await p.waitForTimeout(500); const t = await tinta(); ver('los tres idiomas', t.every(k => k > 300), t.join());
    const v = new Set(trozos()); ver('solo baja lo que hace falta', v.size > 0 && v.size < 30, `${v.size} de 514`); ver('y cada trozo una vez', v.size === trozos().length || n === 'webkit' && trozos().length < 2 * v.size, `${trozos().length} de ${v.size}`);
    // 3. Imprimir espera a tenerlas.
    fase = 'imprimir'; const impresa = await p.evaluate(async () => { let k = -1; globalThis.print = () => { const e = document.querySelector('#papel img'), l = new OffscreenCanvas(e.naturalWidth, e.naturalHeight).getContext('2d'); l.drawImage(e, 0, 0); const d = l.getImageData(0, 0, e.naturalWidth, e.naturalHeight).data; k = 0; for (let j = 0; j < d.length; j += 4) if (d[j] < 128) k++; }; kv.app.ordenes.imprimir(); await new Promise(r => setTimeout(r, 600)); const si = [...document.querySelectorAll('dialog[open] button')].find(x => /Imprimir/.test(x.textContent)); si?.click(); for (let i = 0; i < 100 && k < 0; i++) await new Promise(r => setTimeout(r, 100)); return k; });
    ver('al imprimir salen', impresa > 300, impresa);
    // 4. Sin conexión, lo ya visto.
    fase = 'sin conexión'; s.cortar(true); await p.reload(); await abrir(); ver('sin conexión, también', await llegan()); const t2 = await tinta(); ver('y las tres páginas igual', t2.join() === t.join(), t2.join());
  } catch (e) { mal++; console.log(`${n} FALLO asia: ${e.message.split('\n')[0]}`); if (process.env.KV_FALLOS) await p.screenshot({ path: `${process.env.KV_FALLOS}/asia-${n}.png` }).catch(() => {}); }
  if (fallos.length) { mal++; console.log(n, [...new Set(fallos)].join('\n')); }
  clearTimeout(plazo); await b.close(); s.cerrar();
}));
console.log(`asia: ${bien} bien, ${mal} mal`); process.exit(mal ? 1 : 0);
