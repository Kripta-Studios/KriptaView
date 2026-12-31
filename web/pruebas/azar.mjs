// SPDX-License-Identifier: AGPL-3.0-only
// Acciones al azar durante un rato; después de cada una, lo que tiene que ser cierto siempre. Uso: node azar.mjs SITIO PDF SEGUNDOS [semilla]
import { spawn } from 'node:child_process'; import fs from 'node:fs'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright'), [,, sitio, pdf, segundos = 40, semilla = Date.now() % 1e6] = process.argv;
const s = spawn('node', [new URL('../servir.mjs', import.meta.url).pathname, sitio, 0]), puerto = /:(\d+)/.exec(await new Promise(r => s.stdout.once('data', r)))[1]; const datos = [...fs.readFileSync(pdf)]; let mal = 0;
const conTope = x => Promise.race([x, new Promise((_, no) => setTimeout(() => no(new Error('la página no contesta en 20 s')), 20000))]);
await Promise.all(['chromium', 'firefox', 'webkit'].map(async nav => {
  let x = +semilla; const azar = n => { x = (x * 1103515245 + 12345) % 2147483648; return Math.floor(x / 65536) % n; };
  const b = await pw[nav].launch(), p = await (await b.newContext({ viewport: { width: 1100, height: 750 }, serviceWorkers: 'block', locale: 'es-ES' })).newPage(), errores = [], hechas = []; p.setDefaultTimeout(4000); p.on('pageerror', e => errores.push(String(e.stack ?? e).slice(0, 300)));
  await p.addInitScript(() => { globalThis.print = () => setTimeout(() => dispatchEvent(new Event('afterprint'))); });
  await p.goto(`http://localhost:${puerto}/`); await p.waitForFunction(() => globalThis.kv); const abrir = () => p.evaluate(d => kv.abrir({ bytes: new Blob([new Uint8Array(d)]), nombre: 'x.pdf' }), datos); await abrir();
  const TECLAS = ['PageDown', 'PageUp', 'End', 'Home', 'ArrowDown', 'ArrowRight', 'ArrowLeft', 'n', 'p', 'c', 'd', 'Shift+D', 'r', 'Shift+R', 'i', 'F4', 'Control+=', 'Control+-', 'Control+0', 'Control+8', 'Control+9', 'Alt+ArrowLeft', 'Alt+ArrowRight', 'Control+a', 'Escape', 'Space', 'Control+z', 'Control+Shift+z', 'Control+Shift+h', 'Control+u', 'Control+Shift+p', 'Control+d', 'F5', 'Control+f', 'Control+i', 'F1', 'Tab', 'Enter'];
  const ACCIONES = [async () => { const t = TECLAS[azar(TECLAS.length)]; await p.keyboard.press(t); return t; }, async () => { const d = azar(3000) - 1500; await p.mouse.move(500, 400); await p.mouse.wheel(0, d); return 'rueda ' + d; },
    async () => { const v = [0, 0, 0, 0].map((_, i) => 100 + azar(i % 2 ? 600 : 900)); await p.mouse.move(v[0], v[1]); await p.mouse.down(); await p.mouse.move(v[2], v[3], { steps: 3 }); await p.mouse.up(); return 'arrastra ' + v; },
    async () => { const w = 400 + azar(900), h = 400 + azar(600); await p.evaluate(() => document.fullscreenElement && document.exitFullscreen()); await p.setViewportSize({ width: w, height: h }); return `ventana ${w}x${h}`; }, async () => { await p.evaluate(() => { document.getElementById('panel').querySelectorAll('button')[Math.floor(Math.random() * 2)]?.click(); }); return 'pestaña'; },
    async () => { await p.evaluate(q => kv.visor.cambiar((v, x, y) => v.zoom(q, x, y)), [.1, .5, 1, 3, 8][azar(5)]); return 'zoom'; }, async () => { await p.evaluate(d => { kv.abrir({ bytes: new Blob([new Uint8Array(d)]), nombre: 'x.pdf' }); }, datos); return 'reabrir'; }];
  const PESO = [0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 3, 4, 5, 6], fin = Date.now() + segundos * 1000;
  while (Date.now() < fin && !errores.length) {
    try { const n = 1 + azar(4); for (let i = 0; i < n; i++) hechas.push(await conTope(ACCIONES[PESO[azar(PESO.length)]]()));
      const r = await conTope(p.evaluate(async () => { const t = performance.now(), v = kv.visor; await new Promise(r => setTimeout(r, 30)); while (!v.completo && performance.now() - t < 6000) await new Promise(r => setTimeout(r, 10)); for (let y = -1; y !== v.marco.scrollTop;) { y = v.marco.scrollTop; await new Promise(r => setTimeout(r, 160)); }
        const a = v.vista, q = a.posicion(), m = v.marco, y = Math.abs((m.scrollTop - v.margen.sup - v.desfase + v.base) * v.dpr - q.y), h = a.fotograma(0, false, v.tema).hojas[0], c = h && v.hojas.get(h.pagina)?.getBoundingClientRect(), k = m.getBoundingClientRect(), fuera = c ? Math.hypot(c.x - k.x - h.x / v.dpr, c.y - k.y - h.y / v.dpr + v.desfase) : 0, aviso = document.getElementById('aviso');
        return [!v.completo && 'no acaba de dibujar', !(a.pagina >= 0 && a.pagina < a.paginas) && 'página ' + a.pagina, !(a.escala > 0.01 && a.escala < 100) && 'escala ' + a.escala, fuera > 2 && `la hoja está a ${fuera} px de donde cree la vista`, y > 2 && `la barra y la vista no coinciden: ${JSON.stringify({ barra: m.scrollTop, base: v.base, margen: v.margen, desfase: v.desfase, q, dpr: v.dpr, fondo: m.scrollHeight, ventana: [m.clientWidth, m.clientHeight], v: [a.w, a.h], modo: v.disposicion })}`, v.hojas.size > 60 && `${v.hojas.size} hojas en el DOM`, !aviso.hidden && /parado|Falta/.test(aviso.textContent) && aviso.textContent].filter(Boolean).join('; '); }));
      if (r) throw new Error(r);
    } catch (e) { errores.push(e.message.split('\n')[0]); }
  }
  if (errores.length) { mal++; console.log(nav, 'FALLA tras', hechas.length, 'acciones:', errores[0], '\n   últimas:', hechas.slice(-8).join(' > ')); } else console.log(nav, 'bien:', hechas.length, 'acciones');
  await b.close();
}));
console.log('semilla', semilla); s.kill(); process.exitCode = mal ? 1 : 0;
