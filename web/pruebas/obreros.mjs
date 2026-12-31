// SPDX-License-Identifier: AGPL-3.0-only
// Cuántos Workers hay en cada momento: dos, cuatro con una página pesada, y uno tras un rato quieto. Y que al volver se dibuje lo mismo,
// también con las notas cambiadas, y no se caiga nada si el fichero ya no se puede leer.
// Uso: KV_PW=… node obreros.mjs SITIO [navegador…]. SITIO: la carpeta de la web ya montada (js/, motor/, letras/).
import http from 'node:http'; import fs from 'node:fs'; import path from 'node:path'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright'), [,, sitio, ...cuales] = process.argv;
const TIPOS = { '.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm' };
const s = http.createServer((q, r) => {
  const c = new URL(q.url, 'http://x').pathname, f = path.join(sitio, c);
  if (c === '/') { r.writeHead(200, { 'content-type': 'text/html' }); return r.end('<!doctype html>'); }
  if (!fs.existsSync(f)) { r.writeHead(404); return r.end(); }
  r.writeHead(200, { 'content-type': TIPOS[path.extname(f)] ?? 'application/octet-stream' }); r.end(fs.readFileSync(f));
});
await new Promise(a => s.listen(0, '127.0.0.1', a));

// Una página con un cuadrado azul y, encima, una nota roja. `relleno`: bytes de contenido de más.
const pdf = relleno => {
  const c = '0 0 1 rg 50 50 200 200 re f\n'.padEnd(relleno), ap = '1 0 0 rg 0 0 100 100 re f';
  const o = ['<</Type/Catalog/Pages 2 0 R>>', '<</Type/Pages/Count 1/Kids[3 0 R]>>', '<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 300]/Contents 4 0 R/Annots[5 0 R]>>',
    `<</Length ${c.length}>>stream\n${c}\nendstream`, '<</Type/Annot/Subtype/Highlight/Rect[100 100 200 200]/QuadPoints[100 200 200 200 100 100 200 100]/F 4/C[1 0 0]/AP<</N 6 0 R>>>>',
    `<</Type/XObject/Subtype/Form/BBox[0 0 100 100]/Length ${ap.length}>>stream\n${ap}\nendstream`];
  let t = '%PDF-1.7\n'; const en = o.map((v, i) => { const a = t.length; t += `${i + 1} 0 obj\n${v}\nendobj\n`; return a; }), x = t.length;
  return t + `xref\n0 7\n0000000000 65535 f \n${en.map(a => `${String(a).padStart(10, 0)} 00000 n \n`).join('')}trailer\n<</Size 7/Root 1 0 R>>\nstartxref\n${x}\n%%EOF\n`;
};

async function probar(nav, cual, que, relleno, muchos) {
  const p = await (await nav.newContext()).newPage(), hay = () => p.workers().length, falta = [];
  const ve = (n, bien) => { if (!bien) falta.push(n); };
  const llegar = async n => { for (let i = 0; i < 100 && hay() !== n; i++) await p.waitForTimeout(50); await p.waitForTimeout(300); return hay() === n; };
  await p.goto(`http://127.0.0.1:${s.address().port}/`);
  await p.evaluate(async t => {
    const { Motor } = await import('/js/motor.js');
    globalThis.m = await Motor.abrir(new Blob([t]));
    // como visor.js: pregunta cuántos hay y luego pide. El color del centro: rojo con la nota, azul sin ella
    globalThis.centros = async () => {
      const n = m.libres + m.porAbrir;
      for (const t = Date.now(); (m.porAbrir || m.libres < n) && Date.now() - t < 3000;) await new Promise(r => setTimeout(r, 10));
      const v = await Promise.all(Array.from({ length: m.libres }, () => m.pintar({ pagina: 0, ancho: 300, alto: 300, x: 0, y: 0, w: 300, h: 300 })));
      return [n, v.map(i => { const c = new OffscreenCanvas(300, 300).getContext('2d'); c.drawImage(i, 0, 0); const [r, , b] = c.getImageData(150, 150, 1, 1).data; return r > 200 ? 'rojo' : b > 200 ? 'azul' : '?'; }).join()];
    };
  }, pdf(relleno));
  const todos = color => Array(muchos).fill(color).join(), centros = () => p.evaluate(() => centros());
  let c = await centros();
  ve(`al abrir, ${muchos}: ${c}, ${hay()}`, c[1] === todos('rojo') && await llegar(muchos));
  await p.evaluate(async () => { const { lista: [n] } = await m.leer('notas', { pagina: 0 }); await m.fondo([{ pagina: 0, id: n.id, borrar: true }]); });
  c = await centros(); ve(`sin la nota: ${c}`, c[1] === todos('azul'));
  await p.waitForTimeout(5000); ve(`en calma, uno: ${hay()}`, await llegar(1));
  c = await centros(); ve(`al volver, ${muchos} y sin la nota: ${c}`, c[0] === muchos && c[1] === todos('azul') && await llegar(muchos));
  await p.waitForTimeout(5000); ve(`otra vez en calma: ${hay()}`, await llegar(1));
  await p.evaluate(() => { const b = new Blob(['x']); Object.defineProperty(b, 'size', { value: 9 }); m.cambiarFuente(b); });   // ya no es el PDF
  c = await centros(); ve(`sin poder leer el fichero, sigue uno: ${c}`, c[1] === 'azul' && await llegar(1));
  c = await centros(); ve(`y no lo intenta más: ${c}`, c[0] === 1 && c[1] === 'azul');
  const cuantos = await p.evaluate(async () => (await Promise.all(Array.from({ length: 9 }, () => m.pintar({ pagina: 0, ancho: 30, alto: 30, x: 0, y: 0, w: 30, h: 30 }).then(() => 1, () => 0)))).reduce((a, b) => a + b));
  ve(`nueve a la vez, por turnos: ${cuantos}`, cuantos === 9);
  await p.evaluate(() => m.cerrar()); ve(`cerrado: ${hay()}`, await llegar(0));
  await p.context().close();
  console.log(cual, falta.length ? 'MAL ' : 'bien', que, falta.join(' | '));
  return falta.length;
}

const fallos = await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(async cual => {
  const nav = await pw[cual].launch(), v = await Promise.all([probar(nav, cual, 'normal', 0, 2), probar(nav, cual, 'pesada', 1200000, 4)]);
  await nav.close(); return v[0] + v[1];
}));
s.close(); process.exit(fallos.some(Boolean) ? 1 : 0);
