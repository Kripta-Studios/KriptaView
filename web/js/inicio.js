// SPDX-License-Identifier: AGPL-3.0-only
// La pantalla de inicio y lo que se recuerda de cada documento: página, vista, marcadores y portada. Todo se queda en
// este navegador. Del PDF no se guarda copia: donde el navegador lo permite, solo por dónde volver a abrirlo.
import { app } from './contexto.js';
import { $, h, boton, icono, emblema, aviso } from './base.js';
import { T, hace } from './textos.js';
import * as origen from './origen.js';

const MAXIMO = 200;
let base;
const bd = () => (base ??= new Promise((si, no) => {
  const p = indexedDB.open('kriptaview', 1);
  p.onupgradeneeded = () => p.result.createObjectStore('recientes', { keyPath: 'id' });
  p.onsuccess = () => si(p.result); p.onerror = () => no(p.error);
}));
async function con(modo, hacer) {
  try {
    const t = (await bd()).transaction('recientes', modo), p = hacer(t.objectStore('recientes'));
    return await new Promise((si, no) => { p.onsuccess = () => si(p.result); t.onerror = t.onabort = () => no(t.error); });
  } catch { return undefined; }                    // en una ventana privada puede no haber dónde
}
export const recientes = {
  dar: id => con('readonly', s => s.get(id)),
  todos: async () => ((await con('readonly', s => s.getAll())) ?? []).sort((a, b) => b.cuando - a.cuando),
  async poner(x) {
    // Si no se puede recordar por dónde se abrió, se guarda lo demás.
    if (await con('readwrite', s => s.put(x)) === undefined && x.asa) await con('readwrite', s => s.put({ ...x, asa: null }));
  },
  quitar: id => con('readwrite', s => s.delete(id)),
  async podar() { for (const x of (await this.todos()).slice(MAXIMO)) await this.quitar(x.id); },
};

/** Sin la ruta ni el nombre: con esto se reconoce el fichero la próxima vez. */
export async function huella(b) {
  const trozos = await new Blob([b.slice(0, 65536), b.slice(-65536), String(b.size)]).arrayBuffer();
  return [...new Uint8Array(await crypto.subtle.digest('SHA-256', trozos)).subarray(0, 12)].map(x => x.toString(16).padStart(2, '0')).join('');
}

let direcciones = [];
/** `error`: { titulo, texto } si no se ha podido abrir algo. */
export async function ensenar(error) {
  const v = error ? [] : (await recientes.todos()).filter(x => !x.oculto), e = $('inicio');
  if (app.doc) return;
  direcciones.forEach(u => URL.revokeObjectURL(u)); direcciones = [];
  const abrir = h('button', { type: 'button', id: 'elegir', className: 'principal', title: T('Abrir PDF (Ctrl+O)'), onclick: () => app.ordenes.abrir() }, icono('abrir'), T('Abrir PDF'));
  if (error || !v.length) e.replaceChildren(h('div', { className: 'vacio' }, emblema(), h('h1', {}, error?.titulo ?? T('Aún no hay nada')), h('p', {}, error?.texto ?? T('Aquí aparecerán los documentos que abras, por la página en la que los dejaste.')), !error && h('p', { className: 'suave' }, T('Tus documentos no salen de este equipo.'))), abrir);
  else e.replaceChildren(h('h2', {}, T('Recientes')), h('ul', { className: 'recientes' }, v.map(tarjeta)), abrir);
  e.hidden = false;
}
function tarjeta(x) {
  const mas = boton('mas', `${T('Más opciones')}: ${x.nombre}`, () => opciones(mas), { 'aria-haspopup': 'menu' });
  const url = x.portada && URL.createObjectURL(new Blob([x.portada], { type: 'image/jpeg' })); if (url) direcciones.push(url);
  const quitar = async () => { await recientes.poner({ ...x, oculto: true }); aviso(T('Quitado de recientes')); ensenar(); };
  const opciones = donde => app.menu(donde, [{ t: T('Abrir'), al: () => reabrir(x) }, { t: T('Quitar de recientes'), atajo: T('Supr'), al: quitar }]);
  const avance = h('progress', { max: 1, value: x.paginas > 1 ? x.pagina / (x.paginas - 1) : 1, 'aria-hidden': 'true' });
  const b = h('button', { type: 'button', className: 'tarjeta', onclick: () => reabrir(x), onkeydown: e => { if (e.key === 'Delete') quitar(); }, oncontextmenu: e => { e.preventDefault(); opciones({ x: e.clientX, y: e.clientY }); } },
    h('span', { className: 'portada' }, url ? h('img', { src: url, alt: '' }) : icono('pagina')),
    h('span', { className: 'datos' }, h('strong', {}, x.nombre), h('small', {}, `${T('Página %d de %d', x.pagina + 1, x.paginas)} · ${hace(x.cuando)}`), avance));
  return h('li', {}, b, mas);
}
async function reabrir(x) {
  if (x.asa) {
    try {
      if (await x.asa.queryPermission({ mode: 'read' }) !== 'granted' && await x.asa.requestPermission({ mode: 'read' }) !== 'granted') return;
      return app.abrir(await origen.deAsa(x.asa));
    } catch (e) { return aviso(T(e.name === 'NotFoundError' ? 'El fichero ya no está en su sitio' : 'El fichero ya no existe, o no se puede leer.')); }
  }
  aviso(T('Elige otra vez «%s»: este navegador no puede volver a abrirlo por su cuenta. Seguirás por la misma página.', x.nombre), 9000);
  app.abrir(await origen.elegir());
}

/** La primera página, en pequeño. */
export async function portada(motor) {
  const [w, a] = motor.info.tam, ancho = 168, alto = Math.round(limite(a / w) * ancho);
  const { imagen } = await motor.leer('pintar', { pagina: 0, ancho, alto, x: 0, y: 0, w: ancho, h: alto, giro: 0, tema: 0 });
  const c = h('canvas', { width: ancho, height: alto });
  c.getContext('bitmaprenderer').transferFromImageBitmap(imagen);
  // En bytes: WebKit no guarda un Blob en las ventanas privadas.
  return (await new Promise(si => c.toBlob(si, 'image/jpeg', .82))).arrayBuffer();
}
const limite = x => Math.min(Math.max(x || 1.41, .3), 3);
