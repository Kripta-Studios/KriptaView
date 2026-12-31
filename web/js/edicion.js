// SPDX-License-Identifier: AGPL-3.0-only
// Los cambios sin guardar. Cada paso es una foto { campos, nuevas, notas }: deshacer es volver a la de antes, y guardar,
// mandar la de ahora sobre el original. Aquí también se pinta lo que el motor todavía no sabe. Como linux/fuente/edicion.c.
import { app } from './contexto.js';
import { h, svg } from './base.js';
import { trazarCuadros } from './visor.js';
import { T } from './textos.js';

export const Clase = { OTRA: 0, RESALTADO: 1, SUBRAYADO: 2, TACHADO: 3, ICONO: 4, TEXTO: 5, TRAZO: 6, SELLO: 7 };
export const COLOR = [0, 0xffdc38, 0x2866cd, 0xc43830, 0xffd85c, 0x1e3657, 0x245fbb, 0];   // el de cada clase si no se elige otro
const PASOS = 100, VACIA = { campos: {}, nuevas: [], notas: {} };

export const hex = c => `#${(c & 0xffffff).toString(16).padStart(6, '0')}`;
const cuadros = v => Array.from({ length: v.length >> 3 }, (_, i) => v.slice(8 * i, 8 * i + 8));
export const nombreClase = n => T(['Anotación', 'Resaltado', 'Subrayado', 'Tachado', 'Nota', 'Texto', 'Trazo', 'Sello'][n.clase] ?? 'Anotación');
export const tituloNota = n => n.autor ? T('%s de %s', nombreClase(n), n.autor) : nombreClase(n);
export const caminoTinta = (puntos, tramos) => {
  let d = '', k = 0;
  for (const n of tramos?.length ? tramos : [puntos.length / 2]) {
    for (let i = 0; i < n; i++, k += 2) d += `${i ? 'L' : 'M'}${puntos[k]},${puntos[k + 1]}`;
    if (n === 1) d += 'h0';                        // un punto suelto también se ve
  }
  return d;
};
export const movible = n => !!n?.id && n.caja[2] > n.caja[0] && n.caja[3] > n.caja[1]
  && (n.clase === Clase.ICONO || n.clase === Clase.SELLO || n.clase === Clase.TRAZO && n.puntos?.length > 0 || n.clase === Clase.TEXTO && (n.id < 0 || n.recolorea));
/** La misma nota en otro sitio. */
export function movida(n, caja) {
  const dx = caja[0] - n.caja[0], dy = caja[1] - n.caja[1];
  return { ...n, caja, puntos: n.puntos?.map((x, i) => x + (i % 2 ? dy : dx)), lineas: n.lineas?.map(l => ({ ...l, x: l.x + dx, y: l.y + dy })) };
}

function toca(n, x, y, margen) {
  const c = n.caja, tinta = n.puntos?.length > 0, r = tinta ? margen + n.grosor / 2 : 0;
  if (c[2] <= c[0] || c[3] <= c[1] || x < c[0] - r || x > c[2] + r || y < c[1] - r || y > c[3] + r) return false;
  if (n.cuadros?.length) return cuadros(n.cuadros).some(q => x >= Math.min(...q.slice(0, 4)) && x <= Math.max(...q.slice(0, 4)) && y >= Math.min(...q.slice(4)) && y <= Math.max(...q.slice(4)));
  if (!tinta) return true;
  let k = 0;
  for (const m of n.tramos?.length ? n.tramos : [n.puntos.length / 2]) {
    for (let i = 0; i < m; i++, k += 2) {
      const j = i ? k - 2 : k, vx = n.puntos[k] - n.puntos[j], vy = n.puntos[k + 1] - n.puntos[j + 1], l = vx * vx + vy * vy;
      const t = l ? Math.min(Math.max(((x - n.puntos[j]) * vx + (y - n.puntos[j + 1]) * vy) / l, 0), 1) : 0;
      if (Math.hypot(n.puntos[j] + t * vx - x, n.puntos[j + 1] + t * vy - y) <= r) return true;
    }
  }
  return false;
}

export class Edicion extends EventTarget {
  constructor(visor) {
    super();
    this.visor = visor; this.leidas = new Map(); this.cargas = new Map(); this.sig = 0; this.#vaciar();
    visor.addEventListener('hoja', e => { if (e.hoja.leida) this.contenido(e.pagina); this.vestir(e.hoja); });
  }
  #vaciar() { this.ahora = this.guardada = this.enSitio = VACIA; this.atras = []; this.delante = []; }
  empezar(motor) { this.motor = motor; this.olvidar(); this.#vaciar(); this.formularios?.vaciar(); this.#avisar(); }
  #avisar() { this.dispatchEvent(new Event('cambio')); }
  /** Hay cambios que no están en ningún fichero. */
  get sucia() { return this.ahora !== this.guardada && this.ahora !== this.enSitio; }
  get vacia() { return this.ahora === VACIA; }

  /* ---------- fotos ---------- */

  /** Un paso. `clave`: los seguidos con la misma (teclear en un campo) cuentan como uno. */
  hacer(cambio, clave) {
    if (!clave || clave !== this.clave) { this.atras.push(this.ahora); if (this.atras.length > PASOS) this.atras.shift(); }
    this.clave = clave; this.delante = [];
    this.#poner({ ...this.ahora, ...cambio });
  }
  deshacer(alReves) {
    const de = alReves ? this.delante : this.atras, a = alReves ? this.atras : this.delante;
    if (!de.length) return false;
    a.push(this.ahora); this.clave = null;
    const antes = this.ahora, foto = de.pop(), p = this.#dondeCambia(antes, foto);
    this.#poner(foto);
    if (p >= 0 && !this.visor.hojas.has(p)) this.visor.saltar({ pagina: p });   // que se vea qué ha cambiado
    return true;
  }
  #dondeCambia(a, b) {
    const n = [...a.nuevas, ...b.nuevas].find(x => !a.nuevas.includes(x) || !b.nuevas.includes(x));
    if (n) return n.pagina;
    for (const k of new Set([...Object.keys(a.notas), ...Object.keys(b.notas)])) if (a.notas[k] !== b.notas[k]) return (a.notas[k] ?? b.notas[k]).pagina;
    for (const k of new Set([...Object.keys(a.campos), ...Object.keys(b.campos)])) if (a.campos[k] !== b.campos[k]) return (a.campos[k] ?? b.campos[k]).pagina;
    return -1;
  }
  #poner(foto) {
    const antes = this.ahora; this.ahora = foto;
    if (foto.notas !== antes.notas) this.#fondo();
    if (foto.campos !== antes.campos) this.formularios?.recalcular();
    this.revestir(); this.#avisar();
  }
  /** Las notas que ya estaban las dibuja el motor: si cambian, que rehaga la página. De una en una. */
  async #fondo() {
    this.hayFondo = true;
    if (this.fondoEnMarcha) return;
    this.fondoEnMarcha = true;
    const motor = this.motor;
    while (this.hayFondo && this.motor === motor) {
      this.hayFondo = false;
      try { await motor.fondo(this.cambiosDeNotas()); if (this.motor === motor) this.visor.renovar(); }
      catch { app.aviso?.(T('No se pudo actualizar la vista de las anotaciones. Los cambios siguen en el historial.')); }
    }
    this.fondoEnMarcha = false;
  }
  cambiosDeNotas() { return Object.values(this.ahora.notas); }
  /** Lo que se le da al motor para guardar. */
  paraGuardar(foto = this.ahora) {
    return {
      campos: Object.values(foto.campos).map(({ id, valor }) => ({ id, valor })), notas: Object.values(foto.notas),
      nuevas: foto.nuevas.map(({ id, lineas, imagen, ...n }) => imagen ? { ...n, imagen: imagen.jpeg ? { jpeg: imagen.jpeg } : { rgba: imagen.rgba, ancho: imagen.ancho, alto: imagen.alto } } : n),
    };
  }

  /* ---------- notas ---------- */

  async #leer(p) {
    const motor = this.motor, pedir = op => motor.leer(op, { pagina: p }).then(r => r.lista, () => []);
    const [notas, campos, adjuntos] = await Promise.all([pedir('notas'), pedir('campos'), pedir('adjuntos')]);
    if (this.motor !== motor) return;
    if (campos.length) this.formularios ??= new (await import('./formularios.js')).Formularios(this);
    if (this.motor !== motor || !this.cargas.has(p)) return;
    this.leidas.set(p, { notas: notas.map(n => ({ ...n, pagina: p })), campos: campos.map(c => ({ ...c, pagina: p })), adjuntos });
    this.formularios?.llegan(p);
    const e = this.visor.hojas.get(p);
    if (e) this.vestir(e);
    this.dispatchEvent(Object.assign(new Event('leida'), { pagina: p }));
  }
  /** Lo de una página, aunque no esté a la vista. */
  async contenido(p) {
    if (!this.cargas.has(p)) this.cargas.set(p, this.#leer(p));
    await this.cargas.get(p);
    return this.leidas.get(p) ?? { notas: [], campos: [], adjuntos: [] };
  }
  /** Han cambiado las capas: hay que volver a preguntar. */
  olvidar() { this.leidas.clear(); this.cargas.clear(); }
  /** Las que se ven ahora en la página: las del PDF, con sus cambios, y las nuevas. */
  notasDe(p) {
    const v = [];
    for (const n of this.leidas.get(p)?.notas ?? []) {
      const c = n.id ? this.ahora.notas[n.id] : null;
      if (c?.borrar) continue;
      let x = n;
      if (c) { if (c.caja) x = movida(n, c.caja); x = { ...x, color: c.color ?? n.color, texto: c.texto ?? n.texto }; }
      v.push(x);
    }
    return v.concat(this.ahora.nuevas.filter(n => n.pagina === p));
  }
  /** La nota que hay en ese punto. Los sellos nuevos van encima de todo. */
  notaEn({ pagina, x, y, dentro }, margen = 4) {
    const v = dentro ? this.notasDe(pagina) : [], sello = v.findLast(n => n.id < 0 && n.clase === Clase.SELLO && toca(n, x, y, margen));
    return sello ?? v.findLast(n => toca(n, x, y, margen)) ?? null;
  }
  nota(p, id) { return this.notasDe(p).find(n => n.id === id) ?? null; }

  anadir(...nuevas) { this.hacer({ nuevas: [...this.ahora.nuevas, ...nuevas.map(n => ({ opacidad: 1, ...n, id: --this.sig }))] }); return this.sig; }
  /** `cambio`: { color, texto, caja, borrar }; lo que falte se queda como está. */
  cambiar(n, cambio) {
    if (n.id < 0) {
      const { caja, borrar, ...resto } = cambio;
      this.hacer({ nuevas: this.ahora.nuevas.flatMap(x => x.id !== n.id ? [x] : borrar ? [] : [{ ...(caja ? movida(x, caja) : x), ...resto }]) });
    } else if (n.id > 0) this.hacer({ notas: { ...this.ahora.notas, [n.id]: { ...this.ahora.notas[n.id], ...cambio, pagina: n.pagina, id: n.id } } });
  }
  editable(n) { return !!n.id && app.doc?.guardable; }

  /* ---------- lo que se pinta encima ---------- */

  revestir() { for (const e of this.visor.hojas.values()) this.vestir(e); }
  vestir(e) {
    if (!this.motor || !this.visor.vista) return;
    const p = e.pagina, d = this.leidas.get(p), notas = this.notasDe(p), foco = e.contains(document.activeElement) ? document.activeElement.dataset.nota : null;
    if (!e.previa) for (const k of ['notas', 'campos', 'sellos', 'previa']) e[k] = e.encima.appendChild(svg('g'));
    e.resaltes.replaceChildren(...notas.filter(n => n.id < 0 && n.clase === Clase.RESALTADO).map(n => this.dibujo(n)));
    e.notas.replaceChildren(...notas.filter(n => n.clase === Clase.ICONO || n.id < 0 && n.clase !== Clase.RESALTADO && n.clase !== Clase.SELLO).map(n => this.dibujo(n)), ...(d?.adjuntos ?? []).map(a => this.#clip(a.caja)));
    e.sellos.replaceChildren(...notas.filter(n => n.id < 0 && n.clase === Clase.SELLO).map(n => this.dibujo(n)));
    this.formularios?.vestir(e, d?.campos ?? []);
    e.marcas.querySelectorAll('.nota, .clip').forEach(x => x.remove());
    // Las notas se pulsan por su dibujo (notaEn): estos botones son para el teclado y el lector de pantalla.
    for (const n of notas) {
      if (n.caja[2] <= n.caja[0]) continue;
      e.marcas.append(this.visor.colocar(h('button', { type: 'button', className: 'nota', 'data-nota': n.id, 'aria-label': [tituloNota(n), n.texto].filter(Boolean).join('. '), onclick: () => app.ordenes.verNota(n) }), p, n.caja));
    }
    for (const a of d?.adjuntos ?? []) e.marcas.append(this.visor.colocar(h('button', { type: 'button', className: 'clip', title: T('Guardar adjunto «%s»', a.nombre), onclick: () => app.ordenes.guardarAdjunto(a) }), p, a.caja));
    if (foco) e.marcas.querySelector(`[data-nota="${foco}"]`)?.focus({ preventScroll: true });
    this.dispatchEvent(Object.assign(new Event('vestida'), { hoja: e, pagina: p }));
  }
  /** Una nota como quedará, en puntos de la página. */
  dibujo(n) {
    const { visor: { vista, tema } } = this, tinta = vista.color(tema, n.color >= 0 ? n.color : 0), [x0, y0, x1, y1] = n.caja ?? [0, 0, 0, 0];
    switch (n.clase) {
      case Clase.RESALTADO: return svg('path', { d: trazarCuadros(cuadros(n.cuadros)), fill: hex(n.color), 'fill-opacity': n.opacidad });
      case Clase.SUBRAYADO: case Clase.TACHADO: {
        const t = n.clase === Clase.TACHADO ? .5 : .94, g = svg('g', { stroke: tinta });
        for (const c of cuadros(n.cuadros)) g.append(svg('path', { d: `M${(1 - t) * c[0] + t * c[3]},${(1 - t) * c[4] + t * c[7]}L${(1 - t) * c[1] + t * c[2]},${(1 - t) * c[5] + t * c[6]}`, 'stroke-width': Math.max(.6, Math.hypot(c[3] - c[0], c[7] - c[4]) * .07) }));
        return g;
      }
      case Clase.ICONO: {
        const l = Math.min(x1 - x0, y1 - y0), g = svg('g', { class: 'icono-nota', fill: n.color >= 0 ? hex(n.color) : '#ffd85c' });
        g.append(svg('path', { d: `M${x0},${y0}h${l}v${l}h${-l}zM${x0 + .18 * l},${y0 + .24 * l}h${.64 * l}M${x0 + .18 * l},${y0 + .48 * l}h${.64 * l}M${x0 + .18 * l},${y0 + .72 * l}h${.38 * l}` }));
        return g;
      }
      case Clase.TEXTO: return svg('g', { fill: tinta, class: 'letra', 'font-size': n.cuerpo ?? 12 }, ...(n.lineas ?? []).map(l => { const t = svg('text', { x: l.x, y: l.y, textLength: l.ancho > 0 ? l.ancho : null }); t.textContent = l.texto; return t; }));
      case Clase.TRAZO: return svg('path', { d: caminoTinta(n.puntos, n.tramos), class: 'tinta', stroke: tinta, 'stroke-width': n.grosor || 1 });
      case Clase.SELLO: return svg('image', { href: n.imagen.url, x: x0, y: y0, width: x1 - x0, height: y1 - y0, preserveAspectRatio: 'none' });
      default: return svg('g');
    }
  }
  #clip([x0, y0, x1, y1]) {
    const l = Math.min(x1 - x0, y1 - y0);
    if (l <= 0) return svg('g');
    return svg('g', { class: 'dibujo-clip', transform: `translate(${(x0 + x1 - l) / 2} ${(y0 + y1 - l) / 2}) scale(${l / 24})` }, svg('circle', { cx: 12, cy: 12, r: 11.5 }),
      svg('path', { transform: 'translate(12 12) rotate(45)', d: 'M-4.5,-4V3.5A4.5,4.5 0 0 0 4.5,3.5V-4.5A3.25,3.25 0 0 0 -2,-4.5V3A2,2 0 0 0 2,3V-4' }));
  }
}
