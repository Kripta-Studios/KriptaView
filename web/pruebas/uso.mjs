// SPDX-License-Identifier: AGPL-3.0-only
// Lo que hace una persona al leer, en los tres navegadores a la vez. Uso: node uso.mjs SITIO PDF CAPTURAS [navegadores]
import { spawn } from 'node:child_process'; import fs from 'node:fs'; import { createRequire } from 'node:module';
const pw = createRequire(process.env.KV_PW + '/')('playwright'); const [,, sitio, pdf, capturas, ...cuales] = process.argv;
const s = spawn('node', [new URL('../servir.mjs', import.meta.url).pathname, sitio, 0]), puerto = /:(\d+)/.exec(await new Promise(r => s.stdout.once('data', r)))[1];
let mal = 0; fs.mkdirSync(capturas, { recursive: true });
await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(async n => {
  const b = await pw[n].launch(n === 'chromium' ? { channel: 'chromium' } : {}), errores = [], hechas = [];
  const p = await b.newPage({ viewport: { width: 1200, height: 850 }, locale: 'es-ES' }); p.setDefaultTimeout(6000);
  p.on('console', m => m.type() === 'error' && errores.push(m.text().slice(0, 200))); p.on('pageerror', e => errores.push(String(e.stack || e).slice(0, 300)));
  const v = f => p.evaluate(f), nitida = () => p.waitForFunction(() => kv.visor.completo && !kv.visor.enGesto);
  const elegir = async () => { await v(() => { delete globalThis.showOpenFilePicker; }); const [f] = await Promise.all([p.waitForEvent('filechooser'), p.click('#elegir')]); await f.setFiles(pdf); await p.waitForFunction(() => kv.visor.vista); await nitida(); };
  const hoja = () => v(() => kv.visor.vista.fotograma(0, false, kv.visor.tema).hojas[0]);
  const paso = async (que, f) => { try { if (await f() === false) throw new Error('no se cumple'); hechas.push(que); } catch (e) { mal++; console.log(n, 'FALLA', que, '-', e.message.split('\n')[0].slice(0, 200)); } };
  try {
    await p.goto(`http://localhost:${puerto}/`); await p.waitForFunction(() => globalThis.kv);
    await paso('abrir con el selector', async () => { await elegir(); return await p.title() === pdf.split('/').pop(); });
    await paso('página siguiente', async () => { await p.click('#siguiente'); await nitida(); return await v(() => kv.visor.vista.pagina) === 1; });
    await paso('ir a la 5', async () => { await p.fill('#pagina', '5'); await p.press('#pagina', 'Enter'); await nitida(); return await v(() => kv.visor.vista.pagina) === 4; });
    await paso('atrás en el historial', async () => { await p.keyboard.press('Alt+ArrowLeft'); await nitida(); return await v(() => kv.visor.vista.pagina) === 1; });
    await paso('acercar', async () => { const a = await v(() => kv.visor.vista.escala); await p.keyboard.press('Control+='); await nitida(); return await v(() => kv.visor.vista.escala) > a; });
    await paso('ajustar la página', async () => { await p.keyboard.press('Control+8'); await nitida(); return (await hoja()).h < 810; });
    await paso('desplazar con la rueda', async () => { const a = await v(() => kv.visor.marco.scrollTop); await p.mouse.move(600, 500); await p.mouse.wheel(0, 900); await p.waitForFunction(x => kv.visor.marco.scrollTop > x + 500, a); await nitida(); });
    await paso('girar', async () => { await p.keyboard.press('r'); await nitida(); const h = await hoja(); await p.keyboard.press('Shift+R'); await nitida(); return h.w > h.h; });
    await paso('buscar', async () => { await p.keyboard.press('Home'); await p.keyboard.press('Control+f'); await p.fill('#consulta', 'marea'); await p.waitForFunction(() => /^\d+ de \d+$/.test(document.getElementById('cuenta').textContent)); await p.waitForSelector('.hallazgo.actual'); await nitida(); await p.screenshot({ path: `${capturas}/${n}-buscar.png` }); });
    await paso('resultado siguiente y cerrar', async () => { const a = await p.textContent('#cuenta'); await p.keyboard.press('Enter'); await p.waitForFunction(x => document.getElementById('cuenta').textContent !== x, a); await p.keyboard.press('Escape'); return await p.isHidden('#busqueda'); });
    await paso('elegir palabra con doble clic', async () => {
      await p.keyboard.press('Home'); await p.keyboard.press('Control+9'); await nitida();
      const [x, y] = await v(async () => { const t = await kv.visor.texto(0), i = t.texto().indexOf('Atlas'), c = t.cajas(i, i + 5)[0], m = kv.visor.marco.getBoundingClientRect(), [a, b] = kv.visor.vista.aPantalla(0, (c[0] + c[1]) / 2, (c[4] + c[6]) / 2); return [a / kv.visor.dpr + m.left, b / kv.visor.dpr + m.top]; });
      await p.mouse.dblclick(x, y); await p.waitForFunction(() => kv.visor.haySeleccion); const s = await v(() => kv.visor.textoElegido()); await p.screenshot({ path: `${capturas}/${n}-elegir.png` }); if (s !== 'Atlas') throw new Error('sale «' + s + '»'); });
    await paso('elegir todo', async () => { await p.keyboard.press('Control+a'); await p.waitForFunction(() => kv.visor.seleccion?.b.pagina === 7); return (await v(() => kv.visor.textoElegido())).length > 1500; });
    await paso('página en gris oscuro', async () => { await p.keyboard.press('Escape'); await p.keyboard.press('i'); await p.keyboard.press('i'); await p.waitForTimeout(150); await nitida(); await p.screenshot({ path: `${capturas}/${n}-oscuro.png` });
      const r = await v(() => { const c = document.querySelector('.lienzos canvas'), d = document.createElement('canvas'); d.width = d.height = 1; d.getContext('2d').drawImage(c, -30, -30); return d.getContext('2d').getImageData(0, 0, 1, 1).data[0]; }); await p.keyboard.press('i'); await p.keyboard.press('i'); if (r > 40) throw new Error('papel ' + r); });
    await paso('panel e índice', async () => { await p.keyboard.press('F4'); await p.waitForSelector('.mini canvas'); await p.click('#p-indice'); return (await p.textContent('#indice')).length > 5; });
    await paso('doble página', async () => { await p.focus('#documento'); await p.keyboard.press('d'); await nitida(); return await v(() => new Set(kv.visor.vista.fotograma(0, false, kv.visor.tema).hojas.slice(0, 2).map(h => h.y)).size) === 1; });
    await paso('página a página con la rueda', async () => { await p.keyboard.press('d'); await p.keyboard.press('c'); await p.keyboard.press('Control+8'); await p.keyboard.press('Home'); await nitida(); await p.mouse.move(600, 500); await p.waitForTimeout(250); await p.mouse.wheel(0, 300); await p.waitForFunction(() => kv.visor.vista.pagina === 1); const alto = await v(() => kv.visor.marco.scrollHeight - kv.visor.marco.clientHeight); await p.waitForTimeout(250); await p.mouse.wheel(0, -300); await p.waitForFunction(() => kv.visor.vista.pagina === 0); await p.keyboard.press('c'); await nitida(); return alto <= 1; });
    await paso('marcadores, y siguen al recargar', async () => { await p.fill('#pagina', '3'); await p.press('#pagina', 'Enter'); await nitida(); await p.keyboard.press('Control+d'); { const s = await p.textContent('#marcas nav'); if (s !== 'Página 3') throw new Error('pone «' + s + '»'); } await p.keyboard.press('Home'); await p.click('#p-marcas'); await p.click('#marcas a'); await nitida(); const a = await v(() => kv.visor.vista.pagina); await p.reload(); await p.waitForFunction(() => globalThis.kv); await elegir(); await p.waitForSelector('#marcas a', { state: 'attached' }); const b = await p.textContent('#marcas a'); await p.focus('#documento'); await p.fill('#pagina', '3'); await p.press('#pagina', 'Enter'); await nitida(); await p.keyboard.press('Control+d'); const c = await p.textContent('#marcas nav'); if (a !== 2 || b !== 'Página 3' || /Página/.test(c)) throw new Error([a, b, c].join(' / ')); });
    await paso('propiedades', async () => { await p.keyboard.press('Control+i'); await p.waitForSelector('dialog#propiedades[open]'); const t = await p.textContent('#propiedades dl'); await p.keyboard.press('Escape'); return /8/.test(t); });
    await paso('recordar dónde estaba', async () => { await p.fill('#pagina', '4'); await p.press('#pagina', 'Enter'); await nitida(); const a = await v(() => kv.visor.vista.pagina); await p.reload(); await p.waitForFunction(() => globalThis.kv); await elegir(); const c = await v(() => kv.visor.vista.pagina); if (a !== c) throw new Error(`${a} y ${c}`); });
  } catch (e) { mal++; console.log(n, 'FALLO', e.message.slice(0, 300)); }
  console.log(n, hechas.length, 'de 19 bien;', errores.length ? 'errores: ' + [...new Set(errores)].slice(0, 5).join(' || ') : 'sin errores en la consola');
  await b.close();
}));
s.kill(); process.exitCode = mal ? 1 : 0;
