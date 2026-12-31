// SPDX-License-Identifier: AGPL-3.0-only
// Piezas de la interfaz: elementos, iconos, avisos, menús, diálogos y la hoja de abajo. Nada sabe del documento.
import TRAZOS, { EMBLEMA } from './trazos.js';
import { T } from './textos.js';

export const $ = id => document.getElementById(id);
export const limitar = (x, a, b) => Math.min(Math.max(x, a), b);

/** Un elemento con sus propiedades (o atributos, si no lo son) y lo que lleva dentro. */
export function h(tipo, props, ...hijos) {
  const e = document.createElement(tipo);
  poner(e, props);
  e.append(...hijos.flat().filter(Boolean));
  return e;
}
export function poner(e, props = {}) {
  for (const [k, v] of Object.entries(props ?? {})) {
    if (v === undefined || v === null) continue;
    if (k in e && !k.includes('-')) e[k] = v; else e.setAttribute(k, v);
  }
  return e;
}
export function svg(tipo, atributos = {}, ...hijos) {
  const e = document.createElementNS('http://www.w3.org/2000/svg', tipo);
  for (const [k, v] of Object.entries(atributos)) if (v !== undefined && v !== null) e.setAttribute(k, v);
  e.append(...hijos);
  return e;
}
export function icono(n) {
  const [linea, relleno] = TRAZOS[n];
  return svg('svg', { viewBox: '0 0 24 24', class: 'icono', 'aria-hidden': 'true' }, ...linea ? [svg('path', { d: linea })] : [], ...relleno ? [svg('path', { d: relleno, class: 'lleno' })] : []);
}
export const emblema = () => svg('svg', { viewBox: '192 192 640 640', class: 'emblema', 'aria-hidden': 'true' }, svg('path', { d: EMBLEMA, 'fill-rule': 'evenodd' }));
/** Botón con icono: el título dice qué hace y también lo lee el lector de pantalla. */
export const boton = (dibujo, titulo, onclick, props) => h('button', { type: 'button', className: 'redondo', title: titulo, 'aria-label': titulo.replace(/ \([^)]*\)$/, ''), onclick, ...props }, icono(dibujo));
export function cambiarIcono(b, dibujo, titulo) {
  if (b.dibujo !== dibujo) { b.replaceChildren(icono(dibujo)); b.dibujo = dibujo; }
  if (titulo && b.title !== titulo) { b.title = titulo; b.ariaLabel = titulo.replace(/ \([^)]*\)$/, ''); }
}
export const botonTexto = (texto, onclick, props) => h('button', { type: 'button', className: 'texto', onclick, ...props }, texto);
/** Pone los textos y los iconos de lo que viene escrito en el HTML. */
export function vestir(raiz) {
  for (const e of raiz.querySelectorAll('[data-t]')) {
    const t = T(e.dataset.t);
    if (e.dataset.i) cambiarIcono(e, e.dataset.i, t); else if (e.matches('input')) e.placeholder = e.ariaLabel = t; else if (e.childElementCount || e.dataset.rotulo !== undefined) e.ariaLabel = t; else e.textContent = t;
  }
}

/* ---------- ajustes: no salen de este equipo. El origen es de más webs, así que todo lleva prefijo ---------- */

const PREFIJO = 'kriptaview.';
export const leer = (k, si) => { try { return JSON.parse(localStorage.getItem(PREFIJO + k)) ?? si; } catch { return si; } };
export const guardar = (k, v) => { try { localStorage.setItem(PREFIJO + k, JSON.stringify(v)); } catch { /* sin almacén: se olvida al cerrar */ } };

/* ---------- avisos ---------- */

let reloj;
/** Un aviso abajo. `accion`: [texto, hacer]. `ms` 0: hasta que se cambie. */
export function aviso(texto, ms = 6000, accion) {
  const e = $('aviso');
  clearTimeout(reloj);
  e.replaceChildren(...texto ? [h('span', {}, texto)] : [], ...accion ? [botonTexto(accion[0], () => { aviso(''); accion[1](); })] : []);
  e.hidden = !texto;
  if (texto && ms) reloj = setTimeout(() => { e.hidden = true; }, ms);
}
/** Solo para el lector de pantalla. */
export function decir(texto) { $('voz').textContent = ''; setTimeout(() => { $('voz').textContent = texto; }, 30); }

/* ---------- diálogos ---------- */

/** Un `dialog` que se quita al cerrarse. Devuelve { e, fin }: `fin` se cumple con el valor del botón ('' si se cancela). */
export function dialogo({ titulo, clase = '', cuerpo = [], botones = [], alCerrar, foco }) {
  const e = h('dialog', { className: clase, 'aria-label': titulo });
  const pie = h('menu', {}, botones.filter(Boolean).map(([texto, valor, principal]) => h('button', { value: valor, className: principal ? 'principal' : 'texto', type: principal ? 'submit' : 'button', onclick: principal ? null : () => e.close(valor) }, texto)));
  const f = h('form', { method: 'dialog' }, titulo && h('h2', {}, titulo), cuerpo, botones.length && pie);
  e.append(f);
  document.body.append(e);
  e.returnValue = '';
  const antes = document.activeElement;
  const fin = new Promise(si => e.addEventListener('close', () => {
    const v = e.returnValue;
    alCerrar?.(v); e.remove(); si(v);
    if (antes?.isConnected && document.activeElement === document.body) antes.focus({ preventScroll: true });
  }));
  e.addEventListener('cancel', () => { e.returnValue = ''; });
  e.showModal();
  if (foco) { foco.focus(); foco.select?.(); }
  return { e, fin, pie, cerrar: v => e.close(v ?? '') };
}
export const preguntar = (titulo, texto, botones) => {
  const { pie, fin } = dialogo({ titulo, clase: 'pregunta', cuerpo: [].concat(texto).map(t => h('p', {}, t)), botones });
  pie.querySelector('.principal')?.focus();        // Intro nunca descarta nada
  return fin;
};

/** La hoja que sube desde abajo, como en el teléfono: se cierra con Esc, tocando fuera o arrastrándola. */
export function hoja({ titulo, clase = '', cuerpo, alCerrar }) {
  const e = h('dialog', { className: `hoja ${clase}`, 'aria-label': titulo });
  const cerrar = () => {
    if (!e.open || e.classList.contains('yendose')) return;
    e.classList.add('yendose');
    const fin = () => e.open && e.close();
    e.addEventListener('transitionend', fin, { once: true }); setTimeout(fin, 350);
  };
  const cabeza = h('header', {}, h('i', { className: 'asa' }), h('h2', { tabIndex: -1, autofocus: true }, titulo), boton('cerrar', T('Cerrar el panel (Esc)'), cerrar));
  e.append(cabeza, h('div', { className: 'dentro' }, cuerpo));
  e.addEventListener('cancel', x => { x.preventDefault(); cerrar(); });
  e.addEventListener('pointerdown', x => { if (x.target === e && x.clientY < e.getBoundingClientRect().top) cerrar(); });
  let de = null;
  cabeza.addEventListener('pointerdown', x => { if (!x.target.closest('button')) { de = x.clientY; cabeza.setPointerCapture(x.pointerId); e.classList.add('arrastrada'); } });
  cabeza.addEventListener('pointermove', x => { if (de !== null) e.style.translate = `0 ${Math.max(0, x.clientY - de)}px`; });
  const soltar = x => { if (de === null) return; const d = x.clientY - de; de = null; e.classList.remove('arrastrada'); e.style.translate = ''; if (d > 90) cerrar(); };
  cabeza.addEventListener('pointerup', soltar); cabeza.addEventListener('pointercancel', soltar);
  const antes = document.activeElement;
  e.addEventListener('close', () => { e.remove(); alCerrar?.(); if (antes?.isConnected) antes.focus({ preventScroll: true }); });
  document.body.append(e); e.showModal();
  return { e, cerrar, titulo: (t, atras) => { cabeza.children[1].textContent = t; cabeza.querySelector('.vuelta')?.remove(); if (atras) cabeza.children[1].before(boton('atras', atras[0], atras[1], { className: 'redondo vuelta' })); } };
}

/* ---------- menús ---------- */

/** Un menú junto a `ancla` (elemento o {x, y}). Entradas: { t, al, i, atajo, si (marcada), tipo: 'casilla'|'opcion', no (desactivada) }, o null para una raya. */
export function menu(ancla, entradas, { titulo = T('Más opciones'), clase = '' } = {}) {
  const m = h('div', { className: `menu ${clase}`, role: 'menu', 'aria-label': titulo, popover: 'auto' });
  for (const x of entradas) {
    if (x === null) { if (m.lastElementChild && m.lastElementChild.tagName !== 'HR') m.append(h('hr')); continue; }
    if (!x) continue;
    if (x instanceof Node) { m.append(x); continue; }
    m.append(h('button', { type: 'button', role: x.tipo === 'casilla' ? 'menuitemcheckbox' : x.tipo === 'opcion' ? 'menuitemradio' : 'menuitem', 'aria-checked': x.tipo ? String(!!x.si) : null, disabled: !!x.no, tabIndex: -1,
      onclick: () => { m.hidePopover(); x.al(); } }, x.i && icono(x.i), h('span', {}, x.t), x.atajo && h('kbd', {}, x.atajo)));
  }
  const botones = () => [...m.querySelectorAll('button:not(:disabled), input')];
  m.addEventListener('keydown', e => {
    const v = botones(), i = v.indexOf(document.activeElement), a = { ArrowDown: i + 1, ArrowUp: i < 0 ? v.length - 1 : i - 1, Home: 0, End: v.length - 1 }[e.key];
    if (e.key === 'Tab') m.hidePopover();
    if (a === undefined || e.target.matches('input') && !/Arrow(Up|Down)/.test(e.key)) return;
    e.preventDefault(); e.stopPropagation(); v[(a + v.length) % v.length]?.focus();
  });
  const antes = document.activeElement;
  m.addEventListener('toggle', e => {
    if (e.newState !== 'closed') return;
    if (m.contains(document.activeElement) || document.activeElement === document.body) antes?.focus?.({ preventScroll: true });
    m.remove(); ancla.ariaExpanded = 'false';
  });
  (ancla.closest?.('dialog') ?? document.body).append(m);
  m.showPopover();
  junto(m, ancla);
  if (ancla instanceof Element) ancla.ariaExpanded = 'true';
  botones()[0]?.focus({ preventScroll: true });
  return m;
}
/** Coloca un elemento flotante al lado de otro (o de un punto), dentro de la ventana. */
export function junto(m, ancla, encima = false) {
  const r = ancla instanceof Element ? ancla.getBoundingClientRect() : { left: ancla.x, right: ancla.x, top: ancla.y, bottom: ancla.y1 ?? ancla.y };
  const w = m.offsetWidth, a = m.offsetHeight, W = innerWidth, H = innerHeight;
  const abajo = r.bottom + 6, arriba = r.top - a - 6;
  const y = encima || abajo + a > H - 8 ? arriba >= 8 ? arriba : abajo : abajo;
  const x = ancla instanceof Element ? r.left + w > W - 8 ? r.right - w : r.left : r.left - (ancla.centro ? w / 2 : 0);
  m.style.left = `${limitar(x, 8, Math.max(8, W - w - 8))}px`; m.style.top = `${limitar(y, 8, Math.max(8, H - a - 8))}px`;
}

/** Selector de una sola opción, en fila: [[valor, texto, icono?]…]. */
export function selector(rotulo, opciones, valor, al) {
  const n = `s${selector.n = (selector.n ?? 0) + 1}`;
  return h('fieldset', { className: 'selector', 'aria-label': rotulo }, opciones.map(([v, t, i]) =>
    h('label', {}, h('input', { type: 'radio', name: n, checked: v === valor, onchange: () => al(v) }), i && icono(i), h('span', {}, t))));
}
export const interruptor = (texto, si, al) => h('label', { className: 'fila' }, h('span', {}, texto), h('input', { type: 'checkbox', role: 'switch', className: 'interruptor', checked: si, onchange: e => al(e.target.checked) }));
