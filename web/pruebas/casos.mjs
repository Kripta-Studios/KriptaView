// SPDX-License-Identifier: AGPL-3.0-only
// Lo que no pasa todos los días: Workers que se caen, pantallas densas, 20.000 hojas, zoom, ventanas estrechas, colores forzados. Uso: node casos.mjs SITIO PDF [navegadores]
import fs from 'node:fs'; import { probar, muestra } from './comun.mjs';
const [,, sitio, pdf, ...cuales] = process.argv, mareas = fs.readFileSync(pdf), HOJAS = 20000;
/** 20.000 hojas A4 que comparten el mismo contenido. */
function enorme() {
  const o = ['<</Type/Catalog/Pages 2 0 R>>', `<</Type/Pages/Count ${HOJAS}/Kids[${Array.from({ length: HOJAS }, (_, i) => `${i + 5} 0 R`).join(' ')}]>>`, '<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>', '<</Length 44>>stream\nBT /F 60 Tf 90 400 Td (KriptaView hoja) Tj ET\nendstream'];
  for (let i = 0; i < HOJAS; i++) o.push('<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]/Contents 4 0 R/Resources<</Font<</F 3 0 R>>>>>>');
  let t = '%PDF-1.4\n'; const donde = o.map((x, i) => { const n = t.length; t += `${i + 1} 0 obj${x}endobj\n`; return n; }), x = t.length;
  return t + `xref\n0 ${o.length + 1}\n0000000000 65535 f \n${donde.map(n => String(n).padStart(10, '0') + ' 00000 n \n').join('')}trailer<</Size ${o.length + 1}/Root 1 0 R>>\nstartxref\n${x}\n%%EOF`;
}
const espia = () => { const W = Worker; globalThis.obreros = []; globalThis.Worker = class extends W { pendientes = new Set(); constructor(...a) { super(...a); obreros.push(this); this.addEventListener('message', ({ data }) => this.pendientes.delete(data.id)); } terminate() { this.pendientes.clear(); this.tirado = true; super.terminate(); } postMessage(m, ...r) { if (m?.id) this.pendientes.add(m.id); if (globalThis.atascar && (this.atascado ||= m?.op === 'texto' && !obreros.some(w => w.atascado))) return; const x = m?.datos?.modulo ?? m?.modulo; if (x) (globalThis.modulos ??= []).push(x); super.postMessage(m, ...r); } }; };
const pag = p => p.v(() => kv.visor.vista.pagina);
/** Dónde falta dibujo nítido en lo que se ve, tras cada cambio. */
const huecos = p => p.v(async () => {
  const malos = [], m = kv.visor.marco.getBoundingClientRect();
  for (const [que, f] of [['abrir'], ['zoom', (v, x, y) => v.zoom(2, x, y)], ['alejar', (v, x, y) => v.zoom(.2, x, y)], ['fin', v => v.irAPagina(v.paginas - 1)]]) {
    if (f) { kv.visor.completo = false; kv.visor.cambiar(f); } while (!kv.visor.completo) await new Promise(requestAnimationFrame);
    for (const h of document.querySelectorAll('section.hoja')) {
      const r = h.getBoundingClientRect(), cs = [...h.querySelectorAll('.lienzos canvas')].filter(c => Math.abs(c.width / c.getBoundingClientRect().width - devicePixelRatio) < .02).map(c => c.getBoundingClientRect());
      for (let y = Math.max(r.top, m.top) + 1.5; y < Math.min(r.bottom, m.bottom) - 1; y += 9) for (let x = Math.max(r.left, m.left) + 1.5; x < Math.min(r.right, m.right) - 1; x += 9) if (!cs.some(q => x >= q.left && x < q.right && y >= q.top && y < q.bottom)) { malos.push(que); y = 1e9; break; }
    }
  } return malos.join();
});
probar('casos', sitio, cuales, {
  async motor(paso, n, nueva) {
    const p = await nueva({ iniciar: espia }); await p.abrir(mareas);
    await paso('módulo compartido, salvo en WebKit', async () => await p.v(() => new Set(modulos).size) === (n === 'webkit' ? await p.v(() => modulos.length) : 1));
    await paso('lo que se ve, entero y nítido', async () => { const r = await huecos(p); if (r) throw new Error(r); });
    await paso('tres Workers que se caen a la vez', async () => { await p.v(() => { for (const w of obreros.slice(0, 3)) w.onerror(new Event('error', { cancelable: true })); }); await p.keyboard.press('Home'); await p.waitForTimeout(150); await p.listo(); return p.v(async () => (await kv.visor.texto(7)).texto().length > 0); });
    await paso('y con cambios sin guardar, los cambios siguen', async () => { await p.v(() => { kv.ed.anadir({ pagina: 0, clase: 4, color: 1, texto: 'sigo aquí', caja: [10, 10, 34, 34] }); for (const w of [...obreros]) w.onerror(new Event('error', { cancelable: true })); }); await p.waitForTimeout(700); const t = await p.v(async () => { const b = await kv.app.conLosCambios(); return b.size; }); await p.v(() => { kv.ed.guardada = kv.ed.ahora; }); return t > mareas.length; });
    const q = await nueva({ iniciar: espia }); await q.clock.install(); await q.abrir(mareas);
    await paso('un Worker atascado al leer', async () => {
      // El reloj, a pasos, y entre uno y otro se espera a los que sí trabajan: si saltara de golpe, también se les daría por atascados.
      const trabajan = () => q.waitForFunction(() => obreros.every(w => w.atascado || !w.pendientes.size)), tirado = () => q.v(() => obreros.some(w => w.atascado && w.tirado));
      await trabajan(); await q.v(() => { globalThis.atascar = true; globalThis.quinta = kv.visor.texto(5); }); await q.waitForFunction(() => obreros.some(w => w.atascado));
      for (let i = 0; i < 32 && !await tirado(); i++) { await q.clock.runFor(500); await trabajan(); }
      return q.v(async () => (await quinta).texto().length > 0 && obreros.filter(w => w.atascado && w.tirado).length === 1);
    });
  },
  async pantallas(paso, n, nueva) {
    const p = await nueva({ deviceScaleFactor: 2 }); await p.abrir(mareas);
    await paso('pantalla densa', async () => p.v(() => { const c = document.querySelector('.lienzos canvas'); return Math.abs(c.width / c.getBoundingClientRect().width - 2) < .01; }));
    const q = await nueva({ viewport: { width: 320, height: 256 } }); await q.abrir(muestra());
    await paso('320×256, como con el zoom del navegador al 400 %: todo se alcanza', async () => { for (const [o, s] of [['ajustes', 'dialog'], ['atajos', 'dialog'], ['organizar', '.orden-fila']]) { await q.v(o => { kv.app.ordenes[o](); }, o); await q.waitForSelector(s); await q.waitForTimeout(400); const r = await q.v(() => { const d = [...document.querySelectorAll('dialog')].at(-1), c = d.getBoundingClientRect(), v = [...d.querySelectorAll('button, input')].filter(e => e.checkVisibility()); let mal = c.top < -1 || c.bottom > innerHeight + 1 ? 'el diálogo se sale' : ''; for (const e of v) { e.scrollIntoView({ block: 'nearest', inline: 'nearest' }); const r = e.getBoundingClientRect(); if (r.bottom < 1 || r.top > innerHeight - 1 || r.right < 1 || r.left > innerWidth - 1) mal ||= `no se llega a «${e.ariaLabel || e.textContent}»`; } return mal; }); await q.keyboard.press('Escape'); await q.waitForFunction(() => !document.querySelector('dialog')); if (r) throw new Error(`${o}: ${r}`); } });
    const f = await nueva({ forcedColors: 'active', reducedMotion: 'reduce' }); await f.abrir(muestra());
    await paso('colores forzados y sin animaciones', async () => { await f.v(() => { kv.app.ordenes.ajustes(); }); await f.waitForSelector('dialog'); return n === 'webkit' || f.v(() => matchMedia('(forced-colors: active)').matches && getComputedStyle(document.querySelector('dialog')).borderStyle === 'solid'); });
  },
  async enorme(paso, n, nueva) {
    const p = await nueva(); await paso(`${HOJAS} hojas: abrir`, async () => { await p.abrir(Buffer.from(enorme(), 'latin1')); });
    await paso('ir al final y a la 10.000', async () => { await p.keyboard.press('End'); await p.waitForFunction(h => kv.visor.vista.pagina === h, HOJAS - 1); await p.listo(); await p.fill('#pagina', '10000'); await p.press('#pagina', 'Enter'); await p.waitForFunction(() => kv.visor.vista.pagina === 9999); await p.listo(); });
    await paso('la rueda avanza lo que toca', async () => { await p.mouse.move(600, 500); for (let i = 0; i < 10; i++) { await p.mouse.wheel(0, 1200); await p.waitForTimeout(60); } await p.waitForTimeout(400); await p.listo(); const f = await pag(p), alto = await p.v(() => kv.visor.vista.fotograma(0, false, 0).hojas[0].h / kv.visor.dpr); if (Math.abs(f - 9999 - 12000 / alto) > 2) throw new Error(`${f}, hoja de ${alto}`); });
    await paso('pocas hojas en el DOM, también en las miniaturas', async () => { await p.keyboard.press('F4'); await p.waitForSelector('.mini canvas'); return p.v(() => kv.visor.hojas.size < 12 && document.querySelectorAll('.mini').length < 60); });
  },
});
