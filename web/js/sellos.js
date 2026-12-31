// SPDX-License-Identifier: AGPL-3.0-only
// Imágenes sobre la página: un PNG, un JPEG o una firma dibujada. El JPEG va tal cual al PDF; lo demás, en píxeles.
import { app } from './contexto.js';
import { h, boton, botonTexto, aviso, dialogo, svg } from './base.js';
import { caminoTinta } from './edicion.js';
import { T } from './textos.js';

const LADO_MAX = 8192, FICHERO_MAX = 64 << 20;

const mapa = (blob, o) => createImageBitmap(blob, { premultiplyAlpha: 'none', colorSpaceConversion: 'default', imageOrientation: 'from-image', ...o });
async function pixeles(lienzo, w, a, url) {
  const { data } = lienzo.getContext('2d').getImageData(0, 0, w, a);
  return { rgba: data.buffer, ancho: w, alto: a, url };
}

/** Lee la imagen elegida. Falla con el texto que hay que enseñar. */
export async function deFichero(f) {
  if (f.size > FICHERO_MAX) throw T('El archivo de imagen es demasiado grande.');
  const b = new Uint8Array(await f.slice(0, 4).arrayBuffer()), url = URL.createObjectURL(f);
  if (b[0] === 0xff && b[1] === 0xd8) {
    const jpeg = await f.arrayBuffer(), t = await app.visor.motor.leer('imagenTam', { jpeg }).catch(() => null);
    if (t) return { jpeg, ...t, url };
  } else if (b[0] !== 0x89 || b[1] !== 0x50) throw T('No se pudo leer la imagen. Elige un PNG o un JPEG.');
  const m = await mapa(f).catch(() => { throw T('No se pudo leer la imagen. Elige un PNG o un JPEG.'); });
  if (Math.max(m.width, m.height) > LADO_MAX) throw T('La imagen es demasiado grande para el PDF.');
  const c = h('canvas', { width: m.width, height: m.height });
  c.getContext('2d').drawImage(m, 0, 0); m.close();
  return pixeles(c, c.width, c.height, url);
}
export function elegirImagen() {
  const e = h('input', { type: 'file', accept: 'image/png,image/jpeg' });
  e.onchange = async () => { try { if (e.files[0]) (await app.anotador()).situarImagen(await deFichero(e.files[0])); } catch (x) { aviso(typeof x === 'string' ? x : T('No se pudo leer la imagen. Elige un PNG o un JPEG.')); } };
  e.click();
}

const W = 504, A = 184, GUIA = 132.5, GROSOR = 2.4, ESCALA = 3, TINTAS = [['#123169', 'Azul oscuro'], ['#0d0f12', 'Negro']];
/** Curva por los puntos medios: un trazo a mano no tiene esquinas. */
function suave(v) {
  if (v.length < 6) return caminoTinta(v);
  let d = `M${v[0]},${v[1]}`;
  for (let i = 2; i < v.length - 2; i += 2) d += `Q${v[i]},${v[i + 1]} ${(v[i] + v[i + 2]) / 2},${(v[i + 1] + v[i + 3]) / 2}`;
  return `${d}L${v.at(-2)},${v.at(-1)}`;
}

/** `campo`: el espacio de firma del formulario que se va a llenar, si lo hay. */
export function dibujarFirma(campo) {
  const trazos = [], quitados = [], g = svg('g', { fill: 'none', 'stroke-width': GROSOR, 'stroke-linecap': 'round', 'stroke-linejoin': 'round', stroke: TINTAS[0][0] });
  const papel = svg('svg', { viewBox: `0 0 ${W} ${A}`, class: 'papel-firma', role: 'img', tabindex: 0, 'aria-label': T('Zona para dibujar la firma') }, svg('path', { d: `M24,${GUIA}H${W - 24}`, class: 'guia' }), g);
  let vivo = null;
  const pintar = () => { g.replaceChildren(...trazos.map(t => svg('path', { d: suave(t) }))); des.disabled = borrar.disabled = ok.disabled = !trazos.length; re.disabled = !quitados.length; };
  const punto = e => { const c = papel.getBoundingClientRect(); return [(e.clientX - c.left) * W / c.width, (e.clientY - c.top) * A / c.height]; };
  papel.addEventListener('pointerdown', e => { if (e.button || vivo) return; e.preventDefault(); papel.setPointerCapture(e.pointerId); vivo = punto(e); trazos.push(vivo); quitados.length = 0; pintar(); });
  papel.addEventListener('pointermove', e => { if (!vivo) return; const v = e.getCoalescedEvents?.() ?? []; for (const x of v.length ? v : [e]) { const p = punto(x); if (Math.hypot(p[0] - vivo.at(-2), p[1] - vivo.at(-1)) > .8) vivo.push(...p); } g.lastChild.setAttribute('d', suave(vivo)); });
  for (const t of ['pointerup', 'pointercancel']) papel.addEventListener(t, () => { vivo = null; });
  const pasar = (de, a) => { if (de.length) { a.push(de.pop()); pintar(); } };
  const des = boton('deshacer', T('Deshacer el último trazo (Ctrl+Z)'), () => pasar(trazos, quitados)), re = boton('rehacer', T('Rehacer el trazo (Ctrl+Mayús+Z)'), () => pasar(quitados, trazos));
  const borrar = botonTexto(T('Borrar todo'), () => { quitados.push(...trazos.reverse()); trazos.length = 0; pintar(); }, { title: T('Borrar todos los trazos') });
  const tinta = h('select', { onchange: () => g.setAttribute('stroke', tinta.value) }, TINTAS.map(([v, t]) => h('option', { value: v }, T(t))));
  const d = dialogo({ titulo: T('Dibujar firma'), clase: 'firma', foco: papel, botones: [[T('Cancelar'), ''], [T('Colocar'), 'si', true]],
    cuerpo: [h('p', {}, T('Dibuja tu firma con el ratón, el lápiz o el dedo.')), papel, h('div', { className: 'linea' }, h('label', {}, `${T('Tinta')} `, tinta), h('i', { className: 'hueco' }), des, re, borrar),
      h('p', { className: 'suave' }, T(campo ? 'Se añadirá una imagen sobre el espacio de firma. La firma digital seguirá pendiente.' : 'La firma se inserta como imagen. No se aplica una firma digital.'))] });
  const ok = d.pie.querySelector('.principal'); ok.title = T('Colocar sobre la página (Ctrl+Intro)');
  d.e.addEventListener('keydown', e => {
    if (!(e.ctrlKey || e.metaKey)) return;
    const k = e.key.toLowerCase();
    if (k === 'z' || k === 'y') { e.preventDefault(); e.stopPropagation(); (k === 'y' || e.shiftKey ? re : des).click(); }
    if (k === 'enter') { e.preventDefault(); ok.click(); }
  });
  pintar();
  d.fin.then(async v => {
    if (v !== 'si' || !trazos.length) return;
    const n = trazos.flat(), xs = n.filter((_, i) => !(i % 2)), ys = n.filter((_, i) => i % 2), x0 = Math.min(...xs) - 4, y0 = Math.min(...ys) - 4;
    const w = Math.ceil((Math.max(...xs) + 4 - x0) * ESCALA), a = Math.ceil((Math.max(...ys) + 4 - y0) * ESCALA), c = h('canvas', { width: w, height: a }), p = c.getContext('2d');
    p.scale(ESCALA, ESCALA); p.translate(-x0, -y0);
    Object.assign(p, { lineWidth: GROSOR, lineCap: 'round', lineJoin: 'round', strokeStyle: tinta.value });
    for (const t of trazos) p.stroke(new Path2D(suave(t)));
    const png = await new Promise(si => c.toBlob(si));
    if (!png) return aviso(T('No se pudo preparar la firma.'));
    (await app.anotador()).situarImagen(await pixeles(c, w, a, URL.createObjectURL(png)), campo);
  });
}
