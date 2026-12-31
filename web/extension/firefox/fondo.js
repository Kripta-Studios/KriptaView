// SPDX-License-Identifier: AGPL-3.0-only
// Firefox no deja registrar un visor de PDF. Se cambia la respuesta por una página con KriptaView en un marco, y los
// bytes que llegan se le pasan a él: la dirección se queda en la barra y el PDF no se pide dos veces.
const VISOR = browser.runtime.getURL('index.html');
const envios = new Map();                          // id -> lo que ha llegado y a quién dárselo
const olvidar = id => setTimeout(() => envios.delete(id), 60000);   // se cerró la pestaña antes de recogerlo

const escapar = s => s.replace(/[&<>"]/g, c => `&#${c.charCodeAt(0)};`);
const pagina = (titulo, id) => `<!doctype html><meta charset="utf-8"><title>${escapar(titulo)}</title>
<style>html,body,iframe{margin:0;border:0;width:100%;height:100%;display:block;overflow:hidden}</style>
<iframe allow="fullscreen; clipboard-write" src="${VISOR}?id=${id}"></iframe>`;
const nombre = url => { const n = new URL(url).pathname.split('/').pop(); try { return decodeURIComponent(n) || 'PDF'; } catch { return n; } };

function esPdf(d, h) {
  if (d.statusCode !== 200 || d.method === 'HEAD' || /^\s*attachment/i.test(h('content-disposition'))) return false;
  const tipo = h('content-type').split(';')[0].trim().toLowerCase();
  return tipo === 'application/pdf' || tipo === 'application/x-pdf' || (tipo === 'application/octet-stream' && /\.pdf$/i.test(new URL(d.url).pathname));
}

browser.webRequest.onHeadersReceived.addListener(d => {
  const h = n => d.responseHeaders.filter(x => x.name.toLowerCase() === n).map(x => x.value).join(', ');
  if (!esPdf(d, h)) return;
  // La política del sitio se respeta. Si no permite nuestro marco, el PDF va a una página de la extensión; dentro de
  // otra página no hay dónde llevarlo, y lo abre Firefox.
  const aparte = /\b(sandbox|default-src|frame-src|child-src)\b/i.test(h('content-security-policy'));
  if (aparte && d.type !== 'main_frame') return;

  const id = crypto.randomUUID(), filtro = browser.webRequest.filterResponseData(d.requestId);
  const e = { trozos: [], total: +h('content-length') || 0, puerto: null };
  const dar = m => e.puerto ? e.puerto.postMessage(m) : e.trozos.push(m);
  envios.set(id, e);
  filtro.onstart = () => {
    filtro.write(new TextEncoder().encode(aparte ? `<!doctype html><meta charset="utf-8"><title>${escapar(nombre(d.url))}</title>` : pagina(nombre(d.url), id)));
  };
  filtro.ondata = x => dar({ trozo: x.data, total: e.total });
  filtro.onstop = () => {
    filtro.close(); olvidar(id);
    dar({ fin: { direccion: d.url, tipo: d.type, disposicion: h('content-disposition') } });
    // Solo al final: cambiar antes la pestaña de dirección cancela la descarga.
    if (aparte) browser.tabs.update(d.tabId, { url: `${VISOR}?id=${id}`, loadReplace: true });
  };
  filtro.onerror = () => { dar({ error: filtro.error }); olvidar(id); };
  return { responseHeaders: [...d.responseHeaders.filter(x => !['content-type', 'content-length'].includes(x.name.toLowerCase())), { name: 'content-type', value: 'text/html; charset=utf-8' }] };
}, { urls: ['http://*/*', 'https://*/*'], types: ['main_frame', 'sub_frame', 'object'] }, ['blocking', 'responseHeaders']);

browser.runtime.onConnect.addListener(p => {
  const e = envios.get(p.name);
  if (!e) return p.postMessage({ error: 'caducado' });
  envios.delete(p.name);
  for (const m of e.trozos) p.postMessage(m);
  e.trozos = []; e.puerto = p;
  p.onDisconnect.addListener(() => { e.puerto = { postMessage() {} }; });
});

// file:// se queda en el visor de Firefox: no deja leer esos ficheros a ninguna extensión, tampoco con su permiso.
// Con el botón se abre KriptaView, y el PDF se elige o se arrastra.
browser.action.onClicked.addListener(() => browser.tabs.create({ url: VISOR }));
