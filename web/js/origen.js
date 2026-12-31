// SPDX-License-Identifier: AGPL-3.0-only
// De dónde llega el PDF. Es lo único que cambia entre la web, la aplicación instalada y las extensiones.
// Todas dan lo mismo: { bytes: Blob, nombre, direccion?, asa?, cuando?, clave?, incrustado? }. Con `asa` se puede guardar encima.

const api = globalThis.browser ?? globalThis.chrome;

const nombreDe = (direccion, cabeceras = '') => {
  const dicho = /filename\*=UTF-8''([^;]+)/i.exec(cabeceras)?.[1] ?? /filename="?([^";]+)/i.exec(cabeceras)?.[1];
  const ruta = dicho ?? new URL(direccion).pathname.split('/').pop();
  try { return decodeURIComponent(ruta) || 'documento.pdf'; } catch { return ruta || 'documento.pdf'; }
};

/** Lee la respuesta entera avisando de lo que lleva. */
async function recibir(respuesta, alAvanzar) {
  if (!respuesta.ok && respuesta.status !== 0) throw new Error(String(respuesta.status));
  const total = +respuesta.headers.get('content-length') || 0, trozos = [];
  let van = 0;
  for (const l = respuesta.body.getReader(); ;) {
    const { done, value } = await l.read();
    if (done) break;
    trozos.push(value); van += value.length; alAvanzar(van, total);
  }
  return new Blob(trozos, { type: 'application/pdf' });
}

/** El PDF con el que se ha abierto esta página, o null si hay que elegir uno. */
export async function inicial(alAvanzar) {
  const q = new URL(location).searchParams;
  if (q.has('copia')) {                            // otra ventana de KriptaView nos pasa un documento que acaba de hacer
    const o = globalThis.opener?.kv?.recoger(q.get('copia'));
    history.replaceState(null, '', './');
    return o ? { ...o, bytes: new Blob([o.bytes], { type: 'application/pdf' }) } : null;
  }
  if (api?.mimeHandler) {                          // extensión de Chrome y Edge
    let i = null;
    try { i = await api.mimeHandler.getStreamInfo(); } catch { /* es una pestaña normal de la extensión */ }
    if (i) {
      const cabeceras = Object.fromEntries(Object.entries(i.responseHeaders ?? {}).map(([k, v]) => [k.toLowerCase(), v]));
      return { bytes: await recibir(await fetch(i.streamUrl), alAvanzar), nombre: nombreDe(i.originalUrl, cabeceras['content-disposition']), direccion: i.originalUrl, incrustado: i.embedded };
    }
  }
  if (q.has('id') && api?.runtime) {               // extensión de Firefox: los bytes los guarda su página de fondo
    const r = await recibirDeFondo(q.get('id'), alAvanzar);
    if (r) return { ...r, nombre: nombreDe(r.direccion, r.disposicion), incrustado: r.tipo !== 'main_frame' };
  }
  return null;
}

function recibirDeFondo(id, alAvanzar) {
  return new Promise((si, no) => {
    const puerto = api.runtime.connect({ name: id }), trozos = [];
    let van = 0;
    puerto.onMessage.addListener(m => {
      if (m.trozo) { trozos.push(m.trozo); van += m.trozo.byteLength; alAvanzar(van, m.total); }
      if (m.error) no(new Error(m.error));
      if (m.fin) { si({ bytes: new Blob(trozos, { type: 'application/pdf' }), ...m.fin }); puerto.disconnect(); }
    });
    puerto.onDisconnect.addListener(() => no(new Error('fondo')));
  });
}

/** Los que se abren con un doble clic en la aplicación instalada. */
export function alLanzar(abrir) {
  globalThis.launchQueue?.setConsumer(async ({ files }) => { if (files?.length) abrir(await deAsa(files[0])); });
}
export const deAsa = async asa => { const f = await asa.getFile(); return { bytes: f, nombre: f.name, asa, cuando: f.lastModified }; };
export const deFichero = f => ({ bytes: f, nombre: f.name });

const TIPO = [{ description: 'PDF', accept: { 'application/pdf': ['.pdf'] } }];

/** Pide un fichero. Donde el navegador lo permite, con permiso para guardar encima después. */
export async function elegir() {
  if (globalThis.showOpenFilePicker) {
    try { return await deAsa((await showOpenFilePicker({ types: TIPO, id: 'kriptaview' }))[0]); }
    catch (e) { if (e.name === 'AbortError') return null; }   // en un marco incrustado no se puede: por la vía de siempre
  }
  return new Promise(si => {
    const e = Object.assign(document.createElement('input'), { type: 'file', accept: 'application/pdf,.pdf' });
    e.onchange = () => si(e.files[0] ? deFichero(e.files[0]) : null);
    e.oncancel = () => si(null);
    e.click();
  });
}

/** Guarda un fichero nuevo: con diálogo donde se puede; si no, como descarga. Devuelve { nombre, asa? }, o null si se cancela.
 *  `bytes` puede ser una promesa: así el diálogo sale con la pulsación y no cuando acaba el trabajo. */
export async function guardarFichero(bytes, nombre, pdf = true) {
  if (globalThis.showSaveFilePicker) {
    let asa;
    try { asa = await showSaveFilePicker({ suggestedName: nombre, id: 'kriptaview', ...pdf ? { types: TIPO } : {} }); }
    catch (e) { if (e.name === 'AbortError') return null; }   // en un marco, o pasado el tiempo de la pulsación: descarga
    if (asa) { await escribir(asa, await bytes); return { nombre: asa.name, asa }; }
  }
  const a = Object.assign(document.createElement('a'), { href: URL.createObjectURL(await bytes), download: nombre });
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
  return { nombre };
}
/** El navegador escribe aparte y solo al cerrar sustituye el fichero: si algo falla, queda como estaba. */
export async function escribir(asa, bytes) {
  const w = await asa.createWritable();
  try { await w.write(bytes); await w.close(); } catch (e) { await w.abort().catch(() => {}); throw e; }
}

/** Devuelve el PDF al visor del navegador, si se puede (solo Chrome y Edge). */
export const devolver = api?.mimeHandler ? () => api.mimeHandler.abortAndFallbackToNativeHandler() : null;
