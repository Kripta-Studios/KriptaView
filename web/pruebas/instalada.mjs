// SPDX-License-Identifier: AGPL-3.0-only
// Instalada: sin conexión, versión nueva, y sin tocar nada de las otras webs del dominio. Uso: node instalada.mjs SITIO PDF [navegadores]
import fs from 'node:fs'; import os from 'node:os'; import path from 'node:path'; import { PLAZO, pw, servir } from './comun.mjs';
const [,, sitio, pdf, ...cuales] = process.argv, datos = fs.readFileSync(pdf).toString('base64'); let mal = 0, bien = 0;
/** Otra versión del mismo sitio: cambia la entrada y el service worker, y los que llevan su suma en el nombre siguen igual. */
function siguiente() {
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'kv-sig-')); fs.cpSync(sitio, d, { recursive: true });
  const sw = fs.readFileSync(`${d}/sw.js`, 'utf8'); fs.writeFileSync(`${d}/sw.js`, sw.replace(/VERSION = '([^']+)'/, "VERSION = '$1-b'")); fs.writeFileSync(`${d}/index.html`, fs.readFileSync(`${d}/index.html`, 'utf8').replace('</body>', '<!-- b --></body>'));
  return d;
}
await Promise.all((cuales.length ? cuales : ['chromium', 'firefox', 'webkit']).map(async n => {
  const ver = (que, si, mas = '') => { if (si) bien++; else { mal++; console.log(`${n} FALLA instalada: ${que} ${mas}`); } };
  const raiz = fs.mkdtempSync(path.join(os.tmpdir(), 'kv-ins-')), b2 = siguiente(); fs.symlinkSync(path.resolve(sitio), `${raiz}/actual`);
  const s = await servir(`${raiz}/actual`), b = await pw[n].launch(n === 'chromium' ? { channel: 'chromium' } : {}), c = await b.newContext(), p = await c.newPage(); p.setDefaultTimeout(Math.max(10000, PLAZO)); let fase = 'primera visita';
  const origen = new URL(s.u).origin, fallos = []; p.on('pageerror', e => fallos.push(`${fase}: ${e.message} ${e.stack ?? ''}`)); p.on('requestfailed', r => fase === 'sin conexión' && fallos.push(`${fase}: no llega ${r.url()} ${r.failure()?.errorText}`));
  const abrir = () => p.evaluate(async d => { await kv.abrir({ bytes: new Blob([Uint8Array.from(atob(d), x => x.charCodeAt(0))]), nombre: 'x.pdf' }); while (!kv.visor.completo) await new Promise(requestAnimationFrame); return kv.visor.vista.paginas; }, datos);
  try {
    // Lo que otra web del dominio tiene guardado en el mismo origen.
    await p.goto(`${origen}/otra/`); await p.evaluate(async () => { localStorage.setItem('ajustes', 'suyos'); await (await caches.open('otra-v1')).put('/otra/x', new Response('x')); await (await caches.open('kriptav')).put('/otra/y', new Response('y')); await new Promise((si, no) => { const r = indexedDB.open('otra', 1); r.onupgradeneeded = () => r.result.createObjectStore('a'); r.onsuccess = () => { r.result.close(); si(); }; r.onerror = no; }); });
    await p.goto(s.u); await p.waitForFunction(() => globalThis.kv); const ambito = await p.evaluate(() => Promise.race([navigator.serviceWorker?.ready.then(r => new URL(r.scope).pathname), new Promise(si => setTimeout(() => si('plazo'), 9000))]));
    ver('el service worker solo manda en /kriptaview/', ambito === '/kriptaview/', ambito);
    ver('las demás rutas no pasan por él', await p.evaluate(async () => { const r = await navigator.serviceWorker.getRegistrations(); return r.length === 1; }));
    fase = 'sin conexión'; await p.waitForFunction(async () => (await caches.keys()).some(k => k.startsWith('kriptaview-'))); s.cortar?.(true);
    await p.reload(); ver('abre sin conexión', await p.waitForFunction(() => globalThis.kv).then(() => true, () => false)); ver('y lee un PDF', await abrir() === 8);
    ver('cada parte, también sin conexión', await p.evaluate(async () => { for (const f of ['ajustes', 'atajos', 'leerTexto', 'organizar']) { await kv.app.ordenes[f](); await new Promise(si => setTimeout(si, 60)); if (!document.querySelector('dialog[open], #panel:not([hidden])')) return false; document.querySelectorAll('dialog[open]').forEach(d => d.close()); await new Promise(si => setTimeout(si, 60)); } return true; }));
    fase = 'versión nueva'; s.cortar?.(false); s.pedidos.length = 0; fs.symlinkSync(b2, `${raiz}/nuevo`); fs.renameSync(`${raiz}/nuevo`, `${raiz}/actual`);
    await p.evaluate(() => navigator.serviceWorker.getRegistration().then(r => r.update())); await p.waitForFunction(() => navigator.serviceWorker.getRegistration().then(r => !!r.waiting));
    ver('mientras hay una pestaña abierta, sigue la de antes', !(await p.content()).includes('<!-- b -->') && await p.evaluate(async () => (await caches.keys()).filter(k => k.startsWith('kriptaview-') && k !== 'kriptaview-letras').length === 2));
    const otraVez = s.pedidos.filter(x => /\.[0-9a-f]{10}\.\w+$/.test(x)); ver('no vuelve a bajar lo que no ha cambiado', otraVez.length === 0, otraVez.slice(0, 3).join());
    await p.goto('about:blank'); await p.waitForTimeout(300); await p.goto(s.u); await p.waitForFunction(() => globalThis.kv);
    let nueva = (await p.content()).includes('<!-- b -->'); if (!nueva) { await p.goto('about:blank'); await p.waitForTimeout(700); await p.goto(s.u); nueva = (await p.content()).includes('<!-- b -->'); }
    ver('al cerrarla entra la nueva, y borra solo la suya de antes', nueva && await p.evaluate(async () => { const v = await caches.keys(); return v.filter(k => k.startsWith('kriptaview-') && k !== 'kriptaview-letras').length === 1 && v.includes('otra-v1') && v.includes('kriptav'); }), await p.evaluate(async () => (await caches.keys()).join()));
    await abrir(); await p.evaluate(() => { kv.app.ordenes.papel(1); return kv.app.ordenes.cerrar(); });
    ver('localStorage, solo con su prefijo', await p.evaluate(() => localStorage.getItem('ajustes') === 'suyos' && Object.keys(localStorage).every(k => k === 'ajustes' || k.startsWith('kriptaview.'))), await p.evaluate(() => Object.keys(localStorage).join()));
    ver('IndexedDB, solo la suya', await p.evaluate(async () => (await indexedDB.databases()).map(x => x.name).sort().join() === 'kriptaview,otra'));
    ver('nada pedido fuera de /kriptaview/', s.ajenas.every(x => x === '/otra/'), s.ajenas.join());
  } catch (e) { mal++; console.log(`${n} FALLO instalada, ${fase}: ${e.message.split('\n')[0]}`); }
  if (fallos.length) { mal++; console.log(n, [...new Set(fallos)].join('\n')); }
  await b.close(); s.cerrar(); fs.rmSync(raiz, { recursive: true }); fs.rmSync(b2, { recursive: true });
}));
console.log(`instalada: ${bien} bien, ${mal} mal`); process.exit(mal ? 1 : 0);
