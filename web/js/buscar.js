// SPDX-License-Identifier: AGPL-3.0-only
// La barra de búsqueda. El Worker busca desde la página actual y avisa según encuentra.
import { app } from './contexto.js';
import { $, h, boton, decir } from './base.js';
import { T } from './textos.js';

const OPCIONES = [[1, 'Distinguir mayúsculas'], [2, 'Distinguir acentos'], [4, 'Palabras enteras']];

export class Buscador {
  constructor(visor) {
    this.visor = visor; this.turno = 0; this.opciones = 0; this.todos = [];
    const e = this.e = $('busqueda');
    this.consulta = h('input', { type: 'search', placeholder: T('Buscar en el documento'), 'aria-label': T('Buscar en el documento'), autocomplete: 'off', spellcheck: false, enterKeyHint: 'search' });
    this.cuenta = h('output', { 'aria-live': 'off' });
    const mas = boton('mas', T('Opciones de búsqueda'), () => app.menu(mas, OPCIONES.map(([n, t]) => ({ t: T(t), tipo: 'casilla', si: this.opciones & n, al: () => { this.opciones ^= n; this.#empezar(); } })), { titulo: T('Opciones de búsqueda') }), { 'aria-haspopup': 'menu' });
    this.antes = boton('subir', T('Resultado anterior (Mayús+F3)'), () => this.ir(-1)); this.despues = boton('bajar', T('Resultado siguiente (F3)'), () => this.ir(1));
    e.append(boton('atras', T('Cerrar búsqueda (Esc)'), () => this.cerrar(), { className: 'redondo solo-movil' }), this.consulta, this.cuenta, this.antes, this.despues, mas, boton('cerrar', T('Cerrar búsqueda (Esc)'), () => this.cerrar(), { className: 'redondo solo-grande' }));
    this.consulta.oninput = () => { clearTimeout(this.espera); this.espera = setTimeout(() => this.#empezar(), 200); };
    e.onsubmit = x => { x.preventDefault(); this.ir(1); if (app.movil) this.consulta.blur(); };
    this.consulta.onkeydown = x => { if (x.key === 'Enter' && x.shiftKey) { x.preventDefault(); this.ir(-1); } };
  }
  escuchar(motor) { motor.addEventListener('hallazgos', e => this.#llegan(e.datos)); if (this.abierto) this.cerrar(); }
  get abierto() { return !this.e.hidden; }
  abrir(texto) {
    this.e.hidden = false; document.body.classList.add('buscando');
    if (texto) this.consulta.value = texto;
    if (this.consulta.value && (texto || !this.visor.hallazgos)) this.#empezar();
    this.consulta.focus(); this.consulta.select();
  }
  cerrar() { this.e.hidden = true; this.e.classList.remove('abajo'); document.body.classList.remove('buscando'); this.#limpiar(); this.visor.marco.focus({ preventScroll: true }); }
  /** Con otras capas cambia el texto. */
  repetir() { if (this.abierto && this.consulta.value) this.#empezar(); }
  #limpiar() { this.turno++; this.visor.hallazgos = null; this.todos = []; if (this.visor.vista) { this.visor.repasarMarcas(); if (this.id !== undefined) this.visor.motor.leer('pararBusqueda', {}).catch(() => {}); } this.id = undefined; this.#contar(); }

  #empezar() {
    clearTimeout(this.espera);
    this.#limpiar();
    const turno = this.id = this.turno, v = this.visor, consulta = this.consulta.value.trim();
    if (!consulta || !v.vista) return;
    this.terminada = false; this.incompleta = false; this.origen = v.vista.pagina;
    v.hallazgos = { porPagina: new Map(), actual: null };
    v.motor.leer('buscar', { id: turno, consulta, opciones: this.opciones, pagina: this.origen }).catch(() => { if (this.turno !== turno) return; this.terminada = this.incompleta = true; this.#contar(); });
    this.#contar();
  }
  #llegan({ busqueda, hallazgos: v, terminada }) {
    const x = this.visor.hallazgos;
    if (!x || busqueda !== this.id) return;
    for (let i = 0; i < v.length; i += 3) { const n = { pagina: v[i], desde: v[i + 1], hasta: v[i + 2] }; this.todos.push(n); if (!x.porPagina.has(n.pagina)) x.porPagina.set(n.pagina, []); x.porPagina.get(n.pagina).push(n); }
    this.todos.sort((a, b) => a.pagina - b.pagina || a.desde - b.desde);
    this.terminada = !!terminada;
    if (!x.actual && this.todos.length) this.#mostrar(this.todos.find(n => n.pagina >= this.origen) ?? (this.terminada ? this.todos[0] : null));
    this.visor.repasarMarcas(); this.#contar();
  }
  ir(n) {
    if (!this.abierto) return this.abrir();
    if (!this.visor.hallazgos) return this.#empezar();
    if (!this.todos.length) return;
    const i = this.todos.indexOf(this.visor.hallazgos.actual);
    this.#mostrar(this.todos[(i + n + this.todos.length) % this.todos.length]);
    this.#contar();
  }
  async #mostrar(x) {
    if (!x) return;
    const v = this.visor; v.hallazgos.actual = x;
    const c = (await v.texto(x.pagina))?.cajas(x.desde, x.hasta)[0];
    if (!c || v.hallazgos?.actual !== x) return;
    v.cambiar(k => k.mostrar(x.pagina, [Math.min(...c.subarray(0, 4)), Math.min(...c.subarray(4)), Math.max(...c.subarray(0, 4)), Math.max(...c.subarray(4))]));
    v.repasarMarcas(); requestAnimationFrame(() => this.#apartarse());
  }
  /** Si la barra tapa el resultado, se va al otro extremo. */
  #apartarse() {
    const r = this.visor.hojas.get(this.visor.hallazgos?.actual?.pagina)?.actual.getBoundingClientRect(), b = this.e.getBoundingClientRect();
    if (r?.width && !app.movil && r.right > b.left - 8 && r.left < b.right + 8 && r.bottom > b.top - 8 && r.top < b.bottom + 8) this.e.classList.toggle('abajo');
  }
  #contar() {
    const n = this.todos.length, i = this.todos.indexOf(this.visor.hallazgos?.actual) + 1, si = !!this.visor.hallazgos;
    this.antes.disabled = this.despues.disabled = !n;
    this.cuenta.textContent = !si ? '' : n ? i ? T('%d de %d%s', i, n, this.terminada ? '' : '…') : `${n}…` : this.incompleta ? T('Búsqueda incompleta') : this.terminada ? T('Sin resultados') : '…';
    this.cuenta.classList.toggle('nada', si && !n && this.terminada);
    clearTimeout(this.voz);
    if (si && (this.terminada || i)) this.voz = setTimeout(() => decir(n ? T('Resultado %d de %d, página %d', i, n, (this.visor.hallazgos?.actual?.pagina ?? 0) + 1) : T('Sin resultados')), 500);
  }
}
