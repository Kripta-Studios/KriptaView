// SPDX-License-Identifier: AGPL-3.0-only
// La aplicación web sin conexión: se visita una vez, se apaga el servidor y se abre un PDF. Uso: node instalada.mjs SITIO PDF navegador
import { createRequire } from 'node:module'; import { spawn } from 'node:child_process'; import fs from 'node:fs';
const pw = createRequire(process.env.KV_PW + '/')('playwright'), [,, sitio, pdf, cual] = process.argv, puerto = 9900 + process.pid % 90;
const servir = spawn(process.execPath, [new URL('../servir.mjs', import.meta.url).pathname, sitio, puerto], { stdio: 'ignore' }); await new Promise(r => setTimeout(r, 400));
const n = await pw[cual].launch(), p = await (await n.newContext()).newPage(), fallos = []; let paso = 'primera visita'; p.on('pageerror', e => fallos.push(paso + ': ' + e.message)); p.on('requestfailed', r => fallos.push(`${paso}: ${r.url()} ${r.failure()?.errorText}`));
let mal = 0; const ver = (que, bien, mas = '') => { if (!bien) mal++; console.log(cual, bien ? 'bien ' : 'FALLA', que, mas); };
try {
  const u = `http://localhost:${puerto}/`; await p.goto(u); const c = await p.evaluate(() => Promise.race([navigator.serviceWorker?.ready.then(r => !!r.active) ?? false, new Promise(s => setTimeout(() => s('plazo'), 8000))])); ver('service worker activo', c === true, c);
  await p.waitForTimeout(500); paso = 'sin servidor'; servir.kill('SIGKILL'); await p.waitForTimeout(200);
  await p.reload().catch(e => fallos.push('recarga: ' + e.message.split('\n')[0])); ver('abre sin servidor', await p.evaluate(() => !!globalThis.kv));
  const datos = [...fs.readFileSync(pdf)], ms = await p.evaluate(async d => { const t = performance.now(); await kv.abrir({ bytes: new Blob([new Uint8Array(d)]), nombre: 'x.pdf' }); while (!kv.visor.completo) { await new Promise(requestAnimationFrame); if (performance.now() - t > 8000) return 0; } return performance.now() - t; }, datos); ver('dibuja un PDF sin conexión', ms > 0, Math.round(ms) + ' ms');
  const m = JSON.parse(fs.readFileSync(`${sitio}/app.webmanifest`)); ver('declara los PDF', m.file_handlers?.[0]?.accept?.['application/pdf']?.includes('.pdf'), JSON.stringify(m.file_handlers));
} catch (e) { mal++; console.log(cual, 'FALLO', e.message.split('\n')[0]); }
if (fallos.length) console.log(cual, [...new Set(fallos)].join('\n')); await n.close(); servir.kill('SIGKILL'); process.exit(mal ? 1 : 0);
