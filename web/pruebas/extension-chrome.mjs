// SPDX-License-Identifier: AGPL-3.0-only
// La extensión de Chrome con PDF de todas las procedencias. Uso: node extension-chrome.mjs EXTENSION PDF CAPTURAS
// Con KV_CHROME, en ese Chrome for Testing en vez del de Playwright.
import { createRequire } from 'node:module'; import fs from 'node:fs'; import path from 'node:path'; import { pathToFileURL } from 'node:url'; import { servidor } from './procedencias.mjs';
const pw = createRequire(process.env.KV_PW + '/')('playwright'); const [,, ext, pdf, capturas] = process.argv, dir = path.resolve(ext);
const s = await servidor(pdf), errores = []; let mal = 0;
const c = await pw.chromium.launchPersistentContext('', { ...(process.env.KV_CHROME ? { executablePath: process.env.KV_CHROME } : { channel: 'chromium' }), viewport: { width: 1100, height: 800 }, locale: 'es-ES', args: [`--disable-extensions-except=${dir}`, `--load-extension=${dir}`] });
const casos = { ...s.casos, 'file://': pathToFileURL(path.resolve(pdf)).href };
await Promise.all(Object.entries(casos).map(async ([que, url]) => {
  const p = await c.newPage(); p.on('console', m => m.type() === 'error' && errores.push(que + ': ' + m.text().slice(0, 200)));
  const t = Date.now(); await p.goto(url).catch(() => {});
  let visor; for (; !visor && Date.now() - t < 12000; await p.waitForTimeout(50)) visor = p.frames().find(f => f.url().startsWith('chrome-extension://'));
  try {
    await visor.waitForFunction(() => globalThis.kv?.visor.completo, null, { timeout: 10000 }); const r = await visor.evaluate(() => ({ n: kv.visor.vista.paginas, titulo: document.title, inc: document.body.classList.contains('incrustado') }));
    console.log('bien ', que.padEnd(16), `${Date.now() - t} ms`, r.titulo, r.inc ? '(incrustado)' : '', '| barra', p.url().replace(/^file:.*\//, 'file:…/')); if (capturas && ['enlace', 'embed'].includes(que)) { await p.bringToFront(); await p.screenshot({ path: `${capturas}/extension-chrome-${que}.png` }); }
  } catch (e) {
    // Chrome 161 no carga el visor de una extensión si el sitio manda COEP, declare lo que declare su manifiesto
    if (que === 'COEP y COOP') return console.log('límite', que); mal++; console.log('FALLA', que, e.message.split('\n')[0], await visor?.evaluate(() => document.getElementById('aviso')?.textContent).catch(() => '')); }
}));
console.log('pedidos al servidor, más de uno por PDF:', JSON.stringify(Object.entries(s.pedidos).filter(([k, v]) => /pdf/.test(k) && v > 1))); if (errores.length) console.log([...new Set(errores)].slice(0, 6).join('\n'));
await c.close(); s.cerrar(); process.exitCode = mal ? 1 : 0;
