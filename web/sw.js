// SPDX-License-Identifier: AGPL-3.0-only
// Sin conexión: guarda los ficheros de esta versión al instalarse y ya no vuelve a la red por ellos. empaquetar.mjs
// pone la versión y la lista. Una versión nueva entra cuando se cierran las pestañas de la anterior: nunca se mezclan.
const VERSION = 'desarrollo', FICHEROS = [];
self.addEventListener('install', e => e.waitUntil(caches.open(VERSION).then(c => c.addAll(FICHEROS))));
self.addEventListener('activate', e => e.waitUntil(caches.keys().then(v => Promise.all(v.filter(k => k !== VERSION).map(k => caches.delete(k)))).then(() => self.clients.claim())));
self.addEventListener('fetch', e => {
  const u = new URL(e.request.url);
  if (VERSION === 'desarrollo' || e.request.method !== 'GET' || u.origin !== location.origin) return;
  e.respondWith(caches.open(VERSION).then(async c => await c.match(e.request, { ignoreSearch: true }) ?? fetch(e.request)));
});
