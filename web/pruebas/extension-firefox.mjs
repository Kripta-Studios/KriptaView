// SPDX-License-Identifier: AGPL-3.0-only
// La extensión de Firefox, instalada por WebDriver BiDi en un perfil temporal. Uso: node extension-firefox.mjs EXTENSION PDF CAPTURAS [sitio|csp: con una descarga de 40 s]
import { spawn } from 'node:child_process'; import fs from 'node:fs'; import path from 'node:path'; import { createRequire } from 'node:module'; import { pathToFileURL } from 'node:url'; import { servidor } from './procedencias.mjs';
const pw = createRequire(process.env.KV_PW + '/')('playwright'); const [,, ext, pdf, capturas, lento] = process.argv, perfil = fs.mkdtempSync('/tmp/kvperfil-'), puerto = 9300 + process.pid % 500;
fs.writeFileSync(`${perfil}/user.js`, Object.entries({ 'browser.shell.checkDefaultBrowser': false, 'app.update.enabled': false, 'datareporting.policy.dataSubmissionEnabled': false, 'browser.aboutwelcome.enabled': false }).map(([k, v]) => `user_pref("${k}", ${v});`).join('\n'));
// sin ese permiso, BiDi no deja mirar una pestaña cuya página principal es de una extensión
const h = spawn(pw.firefox.executablePath(), ['--headless', '--no-remote', '--profile', perfil, '--remote-debugging-port', puerto, '--width', '1100', '--height', '800', 'about:blank'], { detached: true, env: { ...process.env, MOZ_REMOTE_ALLOW_SYSTEM_ACCESS: '1' } });
const s = await servidor(pdf), dormir = ms => new Promise(r => setTimeout(r, ms)); let mal = 0, n = 0;
try {
  await new Promise((si, no) => { let t = ''; setTimeout(() => no(new Error('no arranca')), 15000); h.stderr.on('data', d => { t += d; if (t.includes('BiDi listening')) si(); }); });
  const ws = new WebSocket(`ws://127.0.0.1:${puerto}/session`), espera = new Map(), registro = []; await new Promise((si, no) => { ws.onopen = si; ws.onerror = no; });
  ws.onmessage = e => { const m = JSON.parse(e.data); if (m.type === 'event') return registro.push(m.params); const p = espera.get(m.id); espera.delete(m.id); m.type === 'error' ? p?.[1](new Error(m.message)) : p?.[0](m.result); };
  const pedir = (method, params = {}, plazo = 6000) => new Promise((si, no) => { espera.set(++n, [si, no]); setTimeout(() => no(new Error('plazo ' + method)), plazo); ws.send(JSON.stringify({ id: n, method, params })); });
  const evaluar = async (context, expression) => { const r = await pedir('script.evaluate', { target: { context }, expression, awaitPromise: true }, 500); if (r.type === 'exception') throw new Error(r.exceptionDetails.text); return r.result.value; };
  await pedir('session.new', { capabilities: {} }); await pedir('session.subscribe', { events: ['log.entryAdded'] });
  const { extension } = await pedir('webExtension.install', { extensionData: { type: 'path', path: path.resolve(ext) } });
  const { context } = (await pedir('browsingContext.getTree')).contexts[0], casos = lento ? { [lento]: s.lento[lento] } : { ...s.casos, 'file://': pathToFileURL(path.resolve(pdf)).href };
  for (const [que, url] of Object.entries(casos)) {
    await pedir('browsingContext.navigate', { context, url: 'about:blank', wait: 'complete' }).catch(() => {});
    const t = Date.now(); pedir('browsingContext.navigate', { context, url, wait: 'none' }).catch(() => {}); let r = null, barra = '';
    while (!r && Date.now() - t < (lento ? 48000 : /blob|file/.test(que) ? 2500 : 6000)) {
      await dormir(40); const arbol = await pedir('browsingContext.getTree', { root: context }, 500).catch(() => null), marcos = [];
      const ver = c => { marcos.push(c); c.children?.forEach(ver); }; arbol?.contexts.forEach(ver); barra = marcos[0]?.url ?? '';
      const visor = marcos.find(c => c.url.startsWith('moz-extension://')); if (visor) r = await evaluar(visor.context, 'globalThis.kv?.visor.completo ? document.title + (document.body.classList.contains("incrustado") ? " (incrustado)" : "") : ""').catch(() => null);
    }
    const previsto = /blob|file/.test(que);  // estos se quedan en el visor de Firefox
    if (!r !== previsto) mal++;
    console.log(!r === previsto ? 'bien ' : 'FALLA', que.padEnd(20), r ? `${Date.now() - t} ms ${r}` : 'lo abre Firefox', '| barra', barra.replace(/^file:.*\//, 'file:…/').slice(0, 75));
    if (r && que === 'enlace' && capturas) fs.writeFileSync(`${capturas}/extension-firefox-enlace.png`, Buffer.from((await pedir('browsingContext.captureScreenshot', { context })).data, 'base64'));
  }
  console.log('pedidos al servidor, más de uno por PDF:', JSON.stringify(Object.entries(s.pedidos).filter(([k, v]) => /pdf/.test(k) && v > 1)));
  const errores = [...new Set(registro.filter(x => x.level === 'error').map(x => x.text.slice(0, 220)))]; if (errores.length) console.log(errores.slice(0, 8).join('\n'));
} catch (e) { mal++; console.log('FALLO', e.message); }
try { process.kill(-h.pid, 'SIGKILL'); } catch { /* ya no está */ }
await dormir(300); fs.rmSync(perfil, { recursive: true, force: true }); process.exit(mal ? 1 : 0);
