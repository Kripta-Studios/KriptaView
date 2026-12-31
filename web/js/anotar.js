// SPDX-License-Identifier: AGPL-3.0-only
// Poner, cambiar, mover y quitar anotaciones. En pantallas grandes, la barra y los cuadros de Linux; en el teléfono, los
// de Android. Lo escrito se guarda en edicion.js; aquí solo se decide. Se carga la primera vez que hace falta.
import { app } from './contexto.js';
import { $, h, svg, boton, botonTexto, icono, aviso, decir, dialogo, hoja, junto, limitar, poner } from './base.js';
import { Clase, COLOR, hex, nombreClase, tituloNota, movible, movida, caminoTinta } from './edicion.js';
import { T, Tn, fecha } from './textos.js';

export const CLAROS = [[0xffdc38, 'Amarillo', 'Resaltar en amarillo'], [0x7ed87e, 'Verde claro', 'Resaltar en verde'], [0x7cc0ff, 'Azul claro', 'Resaltar en azul'], [0xff8fbc, 'Rosa', 'Resaltar en rosa']];
const VIVOS = [[0x245fbb, 'Azul'], [0xc43830, 'Rojo'], [0x2a8a4a, 'Verde'], [0x202020, 'Negro']], PALETA = [...CLAROS, ...VIVOS];
const GROSOR = 2, CUERPO = 12, LADO = 24;
const { ICONO, TEXTO, TRAZO, SELLO, RESALTADO, SUBRAYADO, TACHADO } = Clase;
const marca = c => c >= RESALTADO && c <= TACHADO;
const PISTA = { [RESALTADO]: 'Selecciona el texto que quieres resaltar', [SUBRAYADO]: 'Selecciona el texto que quieres subrayar', [TACHADO]: 'Selecciona el texto que quieres tachar',
  [ICONO]: 'Pulsa donde quieras la nota, o Intro para dejarla en el centro', [TEXTO]: 'Pulsa donde quieras escribir, o Intro para hacerlo en el centro', [TRAZO]: 'Dibuja sobre la página. Esc para soltar el lápiz' };
const HERRAMIENTAS = [[RESALTADO, 'Resaltar (Ctrl+Mayús+H)'], [SUBRAYADO, 'Subrayar (Ctrl+U)'], [TACHADO, 'Tachar (Ctrl+Mayús+X)'], [ICONO, 'Comentar o poner una nota (Ctrl+Mayús+M)'], [TEXTO, 'Escribir sobre la página'], [TRAZO, 'Dibujar (Ctrl+Mayús+P)']];

const numero = x => (Math.round(x * 10) / 10).toLocaleString(document.documentElement.lang, { maximumFractionDigits: 1, useGrouping: false });
const circulo = (color, titulo, al, si) => { const b = h('button', { type: 'button', className: 'color', title: titulo, 'aria-label': titulo, 'aria-pressed': si === undefined ? null : String(si), onclick: al }, h('i')); b.firstChild.style.background = hex(color); return b; };
/** Los de las herramientas: la letra que se marca, y los demás de siempre. */
function dibujoUtil(c) {
  const s = (d, mas) => svg('svg', { viewBox: '0 0 24 24', class: 'icono', 'aria-hidden': 'true' }, svg('path', { d }), ...mas ? [svg('path', { d: mas, class: 'tono' })] : []);
  return { [RESALTADO]: () => s('M8,15L12,4L16,15M9.3,11.5h5.4', 'M5,20h14'), [SUBRAYADO]: () => s('M7,4v7a5,5 0 0 0 10,0V4', 'M6,20h12'), [TACHADO]: () => s('M16,7.5c-.6-2.2-2-3.5-4.2-3.5c-2.400,0-4,1.300-4,3.200c0,4.800,8.600,2.600,8.600,8c0,2.300-1.900,3.800-4.500,3.800c-2.700,0-4.400-1.400-4.900-3.800', 'M4,12h16'),
    [ICONO]: () => s('M4.500,5h15v11h-8l-4,3.500V16h-3z', 'M8,9h8M8,12h5'), [TEXTO]: () => s('M5,7V4.500h14V7M12,4.500v15M9.500,19.500h5'), [TRAZO]: () => icono('lapiz') }[c]();
}

export class Anotador {
  constructor(visor, ed) {
    Object.assign(this, { visor, ed, util: 0, colores: [...COLOR], pos: null, abierta: false });
    this.#barra();
    visor.alBajar = (e, l, larga) => this.#bajar(e, l, larga);
    ed.addEventListener('vestida', e => this.pos?.pagina === e.pagina && this.#previa());
    ed.addEventListener('cambio', () => this.pintar());
  }
  sePuede() {
    if (app.doc?.guardable) return true;
    if (app.doc) aviso(T('Este documento está protegido y no se puede modificar.'));
    return false;
  }
  /** El documento se cierra. */
  soltar() { this.pos = null; this.elegir(0); this.cerrar(); }

  /* ---------- la barra ---------- */

  #barra() {
    this.indicacion = h('p', { id: 'indicacion', role: 'status', hidden: true });
    this.utiles = HERRAMIENTAS.map(([c, t]) => poner(boton('lapiz', T(t), () => this.elegir(this.util === c ? 0 : c)), { 'data-util': c, 'aria-pressed': 'false' }));
    this.utiles.forEach((b, i) => b.replaceChildren(dibujoUtil(HERRAMIENTAS[i][0])));
    this.insertar = boton('lapiz', T('Insertar una imagen o dibujar una firma'), () => app.menu(this.insertar, [{ t: T('Insertar imagen…'), atajo: T('Ctrl+Mayús+I'), al: () => app.ordenes.insertarImagen() }, { t: T('Dibujar firma…'), atajo: T('Ctrl+Mayús+D'), al: () => app.ordenes.dibujarFirma() }], { titulo: T('Imagen o firma') }), { 'aria-haspopup': 'menu' });
    this.insertar.replaceChildren(svg('svg', { viewBox: '0 0 24 24', class: 'icono', 'aria-hidden': 'true' }, svg('path', { d: 'M4,5h16v14H4zM4,16l4.500,-4.500l3.500,3.500l3,-3l5,4.500M9,8.500h.01' })));
    this.tono = circulo(0, T('Color de la anotación'), () => this.paleta(this.tono, this.colores[this.util], c => this.color(c), COLOR[this.util]));
    this.fijos = h('span', { className: 'grupo vivos' }, VIVOS.map(([c, t]) => circulo(c, T(t), () => this.color(c), false)));
    this.des = boton('deshacer', T('Deshacer (Ctrl+Z)'), () => app.ordenes.deshacer()); this.re = boton('rehacer', T('Rehacer (Ctrl+Mayús+Z)'), () => app.ordenes.rehacer());
    this.sitio = boton('subir', T('Mover herramientas arriba'), () => { const si = $('anotar').classList.toggle('arriba'); this.sitio.replaceChildren(icono(si ? 'bajar' : 'subir')); this.sitio.title = this.sitio.ariaLabel = T(si ? 'Mover herramientas abajo' : 'Mover herramientas arriba'); }, { className: 'redondo sitio' });
    this.fin = boton('hecho', T('Hecho (Esc)'), () => this.cerrar());
    this.normal = h('div', { className: 'grupo', role: 'toolbar', 'aria-label': T('Herramientas de anotación') }, h('span', { className: 'grupo ancho' }, this.utiles, this.insertar), this.tono, this.fijos, this.des, this.re, this.sitio, this.fin);
    this.coordenadas = h('output', { className: 'coordenadas' });
    this.escalar = h('span', { className: 'grupo' }, boton('alejar', T('Reducir el sello (−)'), () => this.#escala(1 / 1.1)), boton('acercar', T('Agrandar el sello (+)'), () => this.#escala(1.1)));
    this.colocar = h('div', { className: 'grupo', role: 'toolbar', hidden: true }, this.coordenadas, this.escalar, botonTexto(T('Aplicar'), () => this.confirmar(), { className: 'principal', title: T('Aplicar la posición (Intro)') }), boton('cerrar', T('Cancelar el movimiento (Esc)'), () => this.cancelarPos()));
    $('anotar').append(this.indicacion, this.normal, this.colocar);
  }
  abrir() { if (!this.sePuede()) return; this.abierta = true; this.pintar(); if (!this.util && !app.movil) this.utiles[0].focus({ preventScroll: true }); }
  cerrar() { this.abierta = false; this.elegir(0); }
  alternar() { if (this.abierta) this.cerrar(); else this.abrir(); }
  /** Coge una herramienta (0, ninguna). Con texto elegido, marcar es inmediato. */
  elegir(c) {
    if (c && !this.sePuede()) return;
    if (c && this.pos) this.cancelarPos();
    if (marca(c) && this.visor.haySeleccion) return this.marcar(c, this.colores[c]);
    this.visor.cancelarGesto();
    this.util = c;
    if (c) this.abierta = true;
    if (c && !marca(c)) this.visor.quitarSeleccion();
    this.visor.sinDoble = !!c;
    this.visor.marco.classList.toggle('dibujando', c === TRAZO); this.visor.marco.classList.toggle('colocando', c === ICONO || c === TEXTO);
    if (c) { decir(T(PISTA[c])); this.visor.marco.focus({ preventScroll: true }); }
    this.pintar();
  }
  color(c) { this.colores[this.util] = c; this.pintar(); }
  pintar() {
    const u = this.util, manual = !!this.pos?.manual, si = this.abierta || manual;
    $('anotar').hidden = !si; document.body.classList.toggle('anotando', si); document.body.classList.toggle('lapiz', u === TRAZO);
    this.normal.hidden = manual; this.colocar.hidden = !manual;
    for (const b of this.utiles) b.ariaPressed = String(+b.dataset.util === u);
    this.tono.disabled = !u; this.tono.firstChild.style.background = hex(u ? this.colores[u] : 0x808080);
    this.utiles.forEach((b, i) => b.style.setProperty('--tono', hex(this.colores[HERRAMIENTAS[i][0]])));
    [...this.fijos.children].forEach((b, i) => { b.ariaPressed = String(VIVOS[i][0] === this.colores[TRAZO]); });
    this.des.disabled = !this.ed.atras.length; this.re.disabled = !this.ed.delante.length;
    const pista = manual ? app.movil ? 'Arrastra hasta su sitio y pulsa Aplicar' : 'Arrastra o usa las flechas. Intro para aplicar' : app.movil && u === ICONO ? 'Toca donde quieras la nota' : app.movil && u === TRAZO ? '' : PISTA[u] ?? '';
    this.indicacion.textContent = pista && T(pista); this.indicacion.hidden = !pista;
  }
  /** Los ocho colores, y otro cualquiera. */
  paleta(ancla, color, al, defecto) {
    const elegir = c => { m.hidePopover(); al(c); }, libre = h('input', { type: 'color', value: hex(color), oninput: e => al(parseInt(e.target.value.slice(1), 16)) });
    const m = app.menu(ancla, [h('div', { className: 'paleta' }, PALETA.map(([c, t]) => circulo(c, T(t), () => elegir(c), c === color))), h('label', {}, h('span', {}, T('Otro')), libre), defecto !== undefined && { t: T('Color predeterminado'), al: () => al(defecto) }], { titulo: T('Color de la anotación') });
  }

  /* ---------- marcar lo elegido ---------- */

  async marcar(clase, color = this.colores[clase], texto) {
    if (!this.sePuede()) return;
    const v = await this.visor.porPaginas((t, a, b, pagina) => ({ pagina, cuadros: t.cajas(a, b).flatMap(c => [...c]) })).catch(() => null);
    if (!v) return aviso(T('No se pudo leer el texto de la selección.'));
    const nuevas = v.filter(x => x.cuadros.length).map(({ pagina, cuadros }) => ({ pagina, clase, color, opacidad: clase === RESALTADO ? .45 : 1, texto, cuadros, caja: rodear(cuadros) }));
    if (!nuevas.length) return aviso(T('La selección no contiene texto que se pueda marcar.'));
    this.ed.anadir(...nuevas); this.visor.quitarSeleccion(); navigator.vibrate?.(5); decir(T('Anotación añadida'));
  }
  /** Para lo elegido o, si no hay nada, suelto donde se pulse. */
  comentar() {
    if (!this.sePuede()) return;
    if (!this.visor.haySeleccion) return this.elegir(this.util === ICONO ? 0 : ICONO);
    this.#cuadro({ clase: RESALTADO, color: this.colores[RESALTADO], seleccion: true });
  }
  /** Se ha soltado una selección con una herramienta de marcar en la mano. */
  soltada() { if (!marca(this.util)) return false; this.marcar(this.util); return true; }

  /* ---------- pulsar la página ---------- */

  /** Un toque: coloca la nota o el texto, o abre la que haya. Devuelve si ha hecho algo. */
  toque(l) {
    if (this.pos) return true;
    if (this.util === ICONO || this.util === TEXTO) { if (l.dentro) this.#nueva(l); return true; }
    if (this.util) return true;
    const n = this.ed.notaEn(l, app.movil ? 10 : 4);
    if (!n || !n.texto && !this.ed.editable(n)) return false;
    this.ver(n);
    return true;
  }
  /** Intro con una herramienta de colocar: en el centro de lo que se ve. */
  centro() {
    if (this.util !== ICONO && this.util !== TEXTO) return false;
    const { vista } = this.visor, l = vista.aPagina(vista.w / 2, vista.h / 2);
    if (!l.dentro) { const [w, a] = this.visor.medidas(l.pagina); l.x = w / 2; l.y = a / 2; }
    this.#nueva(l);
    return true;
  }
  #nueva({ pagina, x, y }) {
    const clase = this.util, [w, a] = this.visor.medidas(pagina), ancho = clase === TEXTO ? Math.min(210, w) : LADO;
    if (clase === ICONO) { x -= LADO / 2; y -= LADO / 2; }
    x = limitar(x, 0, Math.max(0, w - ancho)); y = limitar(y, 0, Math.max(0, a - LADO));
    if (app.movil) this.cerrar();
    this.#cuadro({ clase, pagina, color: this.colores[clase], caja: [x, y, x + ancho, y + LADO] });
  }
  #bajar(e, l, larga) {
    const dedo = larga || e.pointerType === 'touch';
    if (this.pos?.manual) return larga ? null : this.#arrastrarPos(l);
    if (this.util === TRAZO && !larga) return e.pointerType === 'pen' && (e.button === 5 || e.buttons & 32) ? this.#goma(l) : this.#trazo(l);
    if (this.util || dedo && !larga) return null;
    const n = this.ed.notaEn(l, dedo ? 10 : 4);
    if (!movible(n) || !this.ed.editable(n) || this.ed.nota(n.pagina, n.id) !== n && n.id < 0) return null;
    return this.#coger(n, l, dedo);
  }

  /* ---------- lápiz ---------- */

  #trazo(l) {
    if (!l.dentro) return { mover() {} };
    const { pagina } = l, puntos = [l.x, l.y], color = this.colores[TRAZO], g = this.visor.hojas.get(pagina)?.previa;
    const p = svg('path', { class: 'tinta', stroke: this.visor.vista.color(this.visor.tema, color), 'stroke-width': GROSOR, d: caminoTinta(puntos) });
    g?.append(p);
    return {
      mover: ({ pagina: q, x, y }) => {
        if (q !== pagina || Math.hypot(x - puntos.at(-2), y - puntos.at(-1)) < .35) return;
        puntos.push(x, y); p.setAttribute('d', caminoTinta(puntos));
      },
      soltar: () => { p.remove(); this.ed.anadir({ pagina, clase: TRAZO, color, grosor: GROSOR, puntos, tramos: [puntos.length / 2], caja: rodear(puntos, true, GROSOR / 2) }); },
      cancelar: () => p.remove(),
    };
  }
  /** La goma de un lápiz de tableta quita trazos enteros. */
  #goma(l) {
    const quitar = q => { const n = this.ed.notaEn(q, 5); if (n?.clase === TRAZO && this.ed.editable(n)) this.ed.cambiar(n, { borrar: true }); };
    quitar(l);
    return { mover: quitar };
  }

  /* ---------- mover y colocar ---------- */

  #coger(n, l, dedo) {
    this.pos = { pagina: n.pagina, nota: n, clase: n.clase, origen: n.caja, caja: n.caja, manual: dedo, umbral: dedo };
    if (dedo) this.#manual();
    const g = this.#arrastrarPos(l, true);
    return { mover: (q, e) => { if (this.visor.movido || dedo) { this.pos.umbral = true; g.mover(q, e); } }, soltar: () => { if (dedo) return; if (this.pos?.umbral) this.confirmar(); else this.cancelarPos(); }, cancelar: () => this.cancelarPos() };
  }
  /** Desde dentro se conserva el punto agarrado; fuera, la caja va a donde se pulsa. */
  #arrastrarPos(l, ya) {
    const u = this.pos, r = u.caja, w = r[2] - r[0], a = r[3] - r[1];
    if (l.pagina !== u.pagina) return { mover() {} };
    if (!ya && (l.x < r[0] || l.x > r[2] || l.y < r[1] || l.y > r[3])) this.#ajustar(l.x - w / 2, l.y - a / 2, w, a);
    const [x0, y0] = u.caja, previa = r;
    return { mover: q => { if (q.pagina === u.pagina && this.pos === u) this.#ajustar(x0 + q.x - l.x, y0 + q.y - l.y, w, a); }, soltar() {}, cancelar: () => { if (this.pos === u) { u.caja = previa; this.#previa(); } } };
  }
  #ajustar(x, y, w, a) {
    const [W, A] = this.visor.medidas(this.pos.pagina);
    x = limitar(x, 0, Math.max(0, W - w)); y = limitar(y, 0, Math.max(0, A - a));
    this.pos.caja = [x, y, x + w, y + a]; this.#previa();
  }
  #previa() {
    const u = this.pos, e = this.visor.hojas.get(u.pagina);
    if (!e?.previa) return;
    if (!u.umbral && !u.manual) return e.previa.replaceChildren();
    const [x0, y0, x1, y1] = u.caja, d = { x: x0, y: y0, width: x1 - x0, height: y1 - y0 };
    e.previa.replaceChildren(...u.imagen ? [this.ed.dibujo({ clase: SELLO, imagen: u.imagen, caja: u.caja })] : u.nota.clase !== SELLO ? [this.ed.dibujo(movida(u.nota.lineas || u.nota.puntos || u.nota.clase === ICONO ? u.nota : { ...u.nota, clase: 0 }, u.caja))] : [],
      svg('rect', { ...d, class: u.imagen ? 'marco blanco' : 'marco blanco velo' }), svg('rect', { ...d, class: 'marco' }));
    if (!u.manual) return;
    const v = [x0, y0, x1 - x0, y1 - y0].map(numero);
    this.coordenadas.textContent = `X ${v[0]}   Y ${v[1]}     ${v[2]} × ${v[3]} pt`;
    clearTimeout(this.alDecir); this.alDecir = setTimeout(() => decir(T('Desde la izquierda %s, desde arriba %s. Ancho %s, alto %s puntos', ...v)), 330);
  }
  #manual() {
    this.pos.manual = this.pos.umbral = true; this.escalar.hidden = this.pos.clase !== SELLO; this.util = 0; this.visor.quitarSeleccion();
    this.visor.marco.classList.add('situando'); this.visor.marco.classList.remove('dibujando', 'colocando'); this.visor.sinDoble = true;
    this.#previa(); this.pintar(); this.visor.marco.focus({ preventScroll: true });
    decir(T(this.pos.clase === SELLO ? 'Mover sello con las flechas. Más o menos para cambiar el tamaño. Intro para aplicar. Esc para cancelar' : 'Mover con las flechas. Mayús para avanzar diez puntos. Intro para aplicar. Esc para cancelar'));
  }
  situarNota(n) { if (!this.sePuede()) return; this.visor.cambiar(v => v.mostrar(n.pagina, n.caja)); this.pos = { pagina: n.pagina, nota: n, clase: n.clase, origen: n.caja, caja: n.caja }; this.#manual(); }
  /** Una imagen por colocar. `hueco`: el de una firma del formulario. */
  situarImagen(imagen, hueco) {
    const { vista } = this.visor, p = hueco?.pagina ?? vista.pagina, [w, a] = this.visor.medidas(p);
    let x, y, f;
    if (hueco) { const c = hueco.caja; x = (c[0] + c[2]) / 2; y = (c[1] + c[3]) / 2; f = .94 * Math.min(Math.min(c[2] - c[0], w) / imagen.ancho, Math.min(c[3] - c[1], a) / imagen.alto); }
    else { const l = vista.aPagina(vista.w / 2, vista.h / 2); [x, y] = l.dentro && l.pagina === p ? [l.x, l.y] : [w / 2, a / 2]; f = Math.min(Math.min(w * .5, 216) / imagen.ancho, a * .35 / imagen.alto); }
    this.pos = { pagina: p, clase: SELLO, imagen, caja: [0, 0, 0, 0] };
    this.#ajustar(x - f * imagen.ancho / 2, y - f * imagen.alto / 2, f * imagen.ancho, f * imagen.alto);
    this.visor.cambiar(v => v.mostrar(p, this.pos.caja)); this.#manual();
  }
  #escala(f) {
    const u = this.pos, [W, A] = this.visor.medidas(u.pagina), [x, y] = u.caja, w = u.caja[2] - x, a = u.caja[3] - y;
    if (u.clase !== SELLO) return;
    f = Math.min(Math.max(f, 8 / Math.max(w, a)), W / w, A / a);
    this.#ajustar(x + w * (1 - f) / 2, y + a * (1 - f) / 2, w * f, a * f);
  }
  #dejarPos() {
    const u = this.pos; this.pos = null; clearTimeout(this.alDecir);
    if (u) this.visor.hojas.get(u.pagina)?.previa?.replaceChildren();
    this.visor.marco.classList.remove('situando'); this.visor.sinDoble = false; this.pintar();
    return u;
  }
  cancelarPos() { if (!this.pos) return false; const manual = this.pos.manual; this.#dejarPos(); if (manual) decir(T('Movimiento cancelado')); return true; }
  confirmar() {
    const u = this.#dejarPos();
    if (!u) return;
    if (u.imagen) { this.ed.anadir({ pagina: u.pagina, clase: SELLO, imagen: u.imagen, caja: u.caja, color: 0 }); return decir(T('Imagen insertada. Ctrl+Z para deshacer')); }
    if (u.caja.every((x, i) => Math.abs(x - u.origen[i]) < .001)) return;
    this.ed.cambiar(u.nota, { caja: u.caja }); decir(T('Anotación movida. Ctrl+Z para deshacer'));
  }
  /** Las teclas de colocar. Devuelve si ha usado la que le dan. */
  tecla(e) {
    const u = this.pos;
    if (!u?.manual) return e.key === 'Enter' && this.centro();
    if (e.key === 'Enter') { this.confirmar(); return true; }
    if ('+=-'.includes(e.key)) { this.#escala(e.key === '-' ? 1 / 1.1 : 1.1); return true; }
    let [dx, dy] = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] }[e.key] ?? [];
    if (dx === undefined) return false;
    for (let g = this.visor.vista.giro; g > 0; g -= 90) [dx, dy] = [dy, -dx];
    const n = e.shiftKey ? 10 : 1, [x0, y0, x1, y1] = u.caja;
    this.#ajustar(x0 + dx * n, y0 + dy * n, x1 - x0, y1 - y0);
    this.visor.cambiar(v => v.mostrar(u.pagina, u.caja));
    return true;
  }

  /* ---------- leer y cambiar ---------- */

  ver(n) { if (app.movil) this.#ficha(n); else if (this.ed.editable(n)) this.#cuadro(n); else this.#ficha(n); }
  /** La ficha de Android: lo que dice, su color, editarla y borrarla. */
  #ficha(n) {
    const si = this.ed.editable(n), colores = n.clase === RESALTADO || n.clase === ICONO ? [[COLOR[n.clase], 'Amarillo'], ...CLAROS.slice(1)] : n.clase === SUBRAYADO || n.clase === TACHADO ? [[COLOR[SUBRAYADO], 'Azul'], ...VIVOS.slice(1)] : VIVOS;
    const cambiar = c => { d.cerrar(); this.ed.cambiar(n, c); };
    const d = hoja({ titulo: tituloNota(n), clase: 'ficha', cuerpo: [n.fecha && h('p', { className: 'suave' }, fecha(n.fecha, true)), n.texto && h('p', { className: 'escrito' }, n.texto),
      si && n.clase !== SELLO && (n.id < 0 || n.recolorea) && h('div', { className: 'grupo' }, colores.map(([c, t]) => circulo(c, T(t), () => cambiar({ color: c }), c === n.color))),
      si && h('menu', {}, botonTexto(T('Borrar'), () => cambiar({ borrar: true })), movible(n) && botonTexto(T('Mover…'), () => { d.cerrar(); this.situarNota(n); }), botonTexto(T(n.texto ? 'Editar' : 'Comentar'), () => { d.cerrar(); this.#cuadro(n); }))] });
  }
  /** El cuadro de una nota nueva (sin id) o de una que ya está. */
  #cuadro(n) {
    const nueva = !n.id, texto = h('textarea', { rows: 5, value: n.texto ?? '', placeholder: T('Escribe aquí') }), error = h('p', { className: 'error', role: 'alert' }), conVista = n.clase === TEXTO && !(n.id > 0);
    texto.ariaLabel = T(n.clase === TEXTO ? 'Texto sobre la página' : 'Comentario');
    let color = n.color >= 0 ? n.color : COLOR[n.clase], medido, turno = 0, reloj;
    const resumen = h('p', { className: 'suave' }, T('Vista previa')), lienzo = svg('svg', { class: 'vista-previa', role: 'img', 'aria-label': T('Aspecto del texto sobre la página') });
    const medir = async () => {
      const t = ++turno, r = texto.value ? await this.#renglones(n, texto.value) : null;
      if (t !== turno) return medido;
      medido = r; error.textContent = r?.error ?? ''; lienzo.replaceChildren();
      const v = r?.lineas;
      resumen.textContent = v ? Tn(v.length, 'Vista previa · %d línea%s', 'Vista previa · %d líneas%s', v.length, r.pie ? T(' · Ajustado al pie') : '') : T('Vista previa');
      if (v) { const [x0, y0, x1, y1] = r.caja; lienzo.setAttribute('viewBox', `${x0 - 6} ${y0 - 4} ${Math.max(x1 - x0, 210) + 12} ${y1 - y0 + 8}`); const g = this.ed.dibujo({ clase: TEXTO, color, lineas: v, caja: r.caja }); g.setAttribute('fill', hex(color)); lienzo.append(g); }
      return r;
    };
    if (conVista) { texto.oninput = () => { clearTimeout(reloj); reloj = setTimeout(medir, 65); }; medir(); }
    const muestra = circulo(color, T('Color de la anotación'), () => this.paleta(muestra, color, c => { color = c; muestra.firstChild.style.background = hex(c); if (conVista) medir(); }));
    if (n.id > 0 && !n.recolorea) { muestra.disabled = true; muestra.title = T('Esta anotación no admite otro color.'); }
    const aplicar = async () => {
      const s = texto.value;
      if ((nueva || n.clase === TEXTO) && !s.trim()) { error.textContent = T('Escribe un texto para la anotación.'); texto.focus(); return false; }
      if (conVista) { clearTimeout(reloj); const r = await medir(); if (!r || r.error) { texto.focus(); return false; } }
      if (n.seleccion) await this.marcar(RESALTADO, color, s);
      else if (nueva) { this.ed.anadir({ pagina: n.pagina, clase: n.clase, color, texto: s, caja: medido?.caja ?? n.caja, ...n.clase === TEXTO ? { cuerpo: CUERPO, lineas: medido.lineas } : {} }); decir(T('Anotación añadida')); }
      else if (s !== (n.texto ?? '') || color !== n.color && n.clase !== SELLO && !muestra.disabled) {
        this.ed.cambiar(n, { ...s !== (n.texto ?? '') ? { texto: s } : {}, ...color !== n.color && n.color >= 0 || n.color < 0 && color !== COLOR[n.clase] ? { color } : {}, ...conVista ? { lineas: medido.lineas, cuerpo: CUERPO } : {} });
        decir(T('Anotación modificada'));
      }
      return true;
    };
    const mover = !nueva && movible(n) && botonTexto(T('Mover…'), async () => { if (await aplicar()) { d.cerrar(); this.situarNota(this.ed.nota(n.pagina, n.id)); } }, { title: T('Aplica los cambios y permite mover la anotación con el puntero o las flechas') });
    const quitar = !nueva && botonTexto(T('Eliminar'), () => { d.cerrar(); this.ed.cambiar(n, { borrar: true }); decir(T('Anotación eliminada. Ctrl+Z para deshacer')); }, { className: 'texto peligro', title: T('Eliminar la anotación y sus respuestas. Ctrl+Z para deshacer') });
    const linea = [n.autor && tituloNota(n), n.fecha && fecha(n.fecha, true)].filter(Boolean).join(' · ');
    const d = dialogo({ titulo: nueva ? T(n.seleccion ? 'Comentar selección' : n.clase === ICONO ? 'Añadir nota' : 'Añadir texto') : nombreClase(n), clase: 'comentario', foco: texto, botones: [[T('Cancelar'), ''], [T(nueva ? 'Añadir' : 'Aplicar'), 'si', true]],
      cuerpo: [linea && h('p', { className: 'suave' }, linea), texto, conVista && resumen, conVista && h('div', { className: 'marco-previa' }, lienzo), error, h('div', { className: 'linea' }, n.clase !== SELLO && muestra, mover, h('i', { className: 'hueco' }), quitar)] });
    const ok = d.pie.querySelector('.principal'); ok.title = T('Aplicar (Ctrl+Intro)');
    d.e.querySelector('form').addEventListener('submit', async e => { e.preventDefault(); if (await aplicar()) d.cerrar('si'); });
    d.e.addEventListener('keydown', e => { if (e.key === 'Enter' && (e.ctrlKey || e.metaKey)) { e.preventDefault(); ok.click(); } });
  }
  /** Dónde se parte cada renglón, como quedará en el PDF. Si no cabe por abajo, sube. */
  async #renglones(n, texto) {
    let r;
    try { r = await this.ed.motor.leer('renglones', { pagina: n.pagina, clase: TEXTO, texto, cuerpo: CUERPO, caja: n.caja }); }
    catch (e) { return { error: T(e.codigo === 'KV_E_LETRA' ? 'Hay caracteres que la fuente del PDF no puede dibujar. Puedes escribirlos en una nota.' : e.codigo === 'KV_E_ARGUMENTO' ? 'El texto no cabe en la página. Acórtalo o usa una nota.' : 'No se pudo preparar el texto.') }; }
    const sobra = r.caja[3] - this.visor.medidas(n.pagina)[1];
    if (sobra <= 0) return r;
    if (r.caja[1] - sobra < 0) return { error: T('El texto no cabe en la página. Acórtalo o usa una nota.') };
    return { ...movida(r, [r.caja[0], r.caja[1] - sobra, r.caja[2], r.caja[3] - sobra]), pie: true };
  }
}

/** La caja de unos cuadros (x0..x3, y0..y3) o de unos puntos (x, y). */
function rodear(v, puntos, m = 0) {
  const c = [1e9, 1e9, -1e9, -1e9];
  v.forEach((n, i) => { const k = puntos ? i % 2 : i % 8 > 3 ? 1 : 0; c[k] = Math.min(c[k], n - m); c[k + 2] = Math.max(c[k + 2], n + m); });
  return c;
}

/* ---------- acciones de la selección ---------- */

/** El menú que sale al soltar una selección, encima o debajo de ella. */
export function accionesDeSeleccion() {
  const { visor, ordenes, doc } = app, c = visor.cajaSeleccion(), e = $('seleccion');
  if (!c) { e.hidden = true; return; }
  const b = (t, al) => botonTexto(T(t), () => { e.hidden = true; al(); });
  e.replaceChildren(...[b('Copiar', ordenes.copiar), ...doc.guardable ? [...CLAROS.map(([k, , t]) => circulo(k, T(t), () => { e.hidden = true; ordenes.marcar(RESALTADO, k); })), b('Subrayar', () => ordenes.marcar(SUBRAYADO)), b('Tachar', () => ordenes.marcar(TACHADO)), b('Comentar', ordenes.comentar)] : [], b('Buscar', ordenes.buscarSeleccion), app.movil && navigator.share && b('Compartir', ordenes.compartirTexto), b('Toda la página', () => ordenes.seleccionarPagina())].filter(Boolean));
  e.hidden = false;
  junto(e, { x: (c.left + c.right) / 2, y: c.top, y1: c.bottom + (app.movil ? 18 : 0), centro: true }, true);
}
