// SPDX-License-Identifier: AGPL-3.0-only
// Sin conexión: guarda los ficheros de esta versión al instalarse y ya no vuelve a la red por ellos. empaquetar.mjs pone
// la versión y la lista. Una versión nueva entra cuando se cierran las pestañas de la anterior: nunca se mezclan.
// El dominio es de más webs: solo se miran y se borran las cachés que empiezan por PREFIJO.
const VERSION = 'desarrollo', FICHEROS = [];
const PREFIJO = 'kriptaview-', CACHE = PREFIJO + VERSION, BASE = new URL('./', location).href, SUYOS = new Set(FICHEROS.map(f => new URL(f, BASE).href));
const mias = async () => (await caches.keys()).filter(k => k.startsWith(PREFIJO));
self.addEventListener('install', e => e.waitUntil((async () => {
  const nueva = await caches.open(CACHE), viejas = await Promise.all((await mias()).filter(k => k !== CACHE).map(k => caches.open(k)));
  // Los que llevan su suma en el nombre no cambian: si ya están de la versión anterior, no se vuelven a bajar.
  await Promise.all([...SUYOS].map(async u => {
    if (/\.[0-9a-f]{10}\.\w+$/.test(u)) for (const c of viejas) { const r = await c.match(u); if (r) return nueva.put(u, r); }
    const r = await fetch(u, { cache: 'no-cache' }); if (!r.ok) throw new Error(`${r.status} ${u}`);
    return nueva.put(u, r);
  }));
})()));
self.addEventListener('activate', e => e.waitUntil(mias().then(v => Promise.all(v.filter(k => k !== CACHE).map(k => caches.delete(k)))).then(() => self.clients.claim())));
self.addEventListener('fetch', e => {
  const u = new URL(e.request.url); u.search = u.hash = '';
  if (e.request.method !== 'GET' || !SUYOS.has(u.href)) return;   // lo demás, como si no hubiera service worker
  e.respondWith(caches.open(CACHE).then(async c => await c.match(u.href) ?? fetch(e.request)));
});
