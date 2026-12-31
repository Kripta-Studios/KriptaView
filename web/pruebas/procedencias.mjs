// SPDX-License-Identifier: AGPL-3.0-only
// Un sitio que sirve el mismo PDF de todas las maneras en que llega de verdad.
import http from 'node:http'; import fs from 'node:fs';
export async function servidor(pdf) {
  const bytes = fs.readFileSync(pdf), pedidos = {}, usados = new Set();
  const dar = (r, h = {}) => { r.writeHead(200, { 'content-type': 'application/pdf', 'content-length': bytes.length, ...h }); r.end(bytes); };
  const html = (r, t, h = {}) => { r.writeHead(200, { 'content-type': 'text/html', ...h }); r.end(t); };
  const despacio = async (r, h = {}) => {          // 40 s: más que los 30 que aguanta sin hacer nada una página de fondo
    r.writeHead(200, { 'content-type': 'application/pdf', 'content-length': bytes.length, ...h });
    r.write(bytes.subarray(0, 1000)); await new Promise(a => setTimeout(a, 40000)); r.end(bytes.subarray(1000));
  };
  const rutas = {
    '/post': (q, r) => html(r, '<form method=post action=/post.pdf><input name=a value=1></form><script>document.forms[0].submit()</script>'),
    '/post.pdf': (q, r) => { q.resume(); if (q.method === 'POST') dar(r); else { r.writeHead(405); r.end(); } },
    '/unico.pdf': (q, r) => { if (usados.has('u')) { r.writeHead(410); return r.end(); } usados.add('u'); dar(r, { 'cache-control': 'no-store' }); },
    '/entrar': (q, r) => html(r, '<script>location="/sesion.pdf"</script>', { 'set-cookie': 's=1; HttpOnly; SameSite=Lax' }),
    '/sesion.pdf': (q, r) => { if (/s=1/.test(q.headers.cookie ?? '')) dar(r); else { r.writeHead(403); r.end(); } },
    '/csp.pdf': (q, r) => dar(r, { 'content-security-policy': "default-src 'none'; frame-src 'none'; script-src 'none'", 'x-frame-options': 'DENY' }),
    '/coep.pdf': (q, r) => dar(r, { 'cross-origin-embedder-policy': 'require-corp', 'cross-origin-opener-policy': 'same-origin' }),
    '/sandbox.pdf': (q, r) => dar(r, { 'content-security-policy': 'sandbox' }),
    '/lento.pdf': (q, r) => despacio(r),
    '/csp-lento.pdf': (q, r) => despacio(r, { 'content-security-policy': "default-src 'none'; sandbox" }),
    '/embed': (q, r) => html(r, '<embed src=/en-embed.pdf type=application/pdf width=900 height=600>'),
    '/object': (q, r) => html(r, '<object data=/en-object.pdf type=application/pdf width=900 height=600></object>'),
    '/iframe': (q, r) => html(r, '<iframe src=/en-iframe.pdf width=900 height=600></iframe>'),
    '/blob': (q, r) => html(r, '<script>fetch("/datos").then(r=>r.arrayBuffer()).then(b=>location=URL.createObjectURL(new Blob([b],{type:"application/pdf"})))</script>'),
    '/datos': (q, r) => dar(r, { 'content-type': 'application/x-datos' }),
  };
  const s = http.createServer((q, r) => {
    const c = new URL(q.url, 'http://x').pathname; pedidos[c] = (pedidos[c] ?? 0) + 1;
    if (rutas[c]) return rutas[c](q, r);
    if (c.endsWith('.pdf')) return dar(r);
    if (c === '/favicon.ico') { r.writeHead(204); return r.end(); }
    r.writeHead(404); r.end();
  });
  await new Promise(a => s.listen(0, '127.0.0.1', a));
  const b = `http://127.0.0.1:${s.address().port}`;
  return { b, pedidos, lento: { sitio: `${b}/lento.pdf`, csp: `${b}/csp-lento.pdf` }, cerrar: () => { s.closeAllConnections(); s.close(); }, casos: { enlace: `${b}/enlace.pdf`, POST: `${b}/post`, 'un solo uso': `${b}/unico.pdf`, 'con sesión': `${b}/entrar`, 'CSP estricta': `${b}/csp.pdf`, 'CSP con sandbox': `${b}/sandbox.pdf`, 'COEP y COOP': `${b}/coep.pdf`, embed: `${b}/embed`, object: `${b}/object`, iframe: `${b}/iframe`, blob: `${b}/blob` } };
}
