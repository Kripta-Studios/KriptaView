// SPDX-License-Identifier: AGPL-3.0-only
// La barra de búsqueda. El Worker busca desde la página actual y avisa según encuentra.
import { T } from './textos.js';

export class Buscador {
  constructor(visor) {
    this.visor = visor; this.turno = 0;
    for (const id of ['busqueda', 'consulta', 'cuenta']) this[id] = document.getElementById(id);
    this.consulta.oninput = () => { clearTimeout(this.espera); this.espera = setTimeout(() => this.#empezar(), 150); };
    this.busqueda.onsubmit = e => { e.preventDefault(); this.ir(1); };
    this.consulta.onkeydown = e => { if (e.key === 'Enter' && e.shiftKey) { e.preventDefault(); this.ir(-1); } };
    document.getElementById('b-anterior').onclick = () => this.ir(-1);
    document.getElementById('b-cerrar').onclick = () => this.cerrar();
  }
  escuchar(motor) { motor.addEventListener('hallazgos', e => this.#llegan(e.datos)); }
  get abierto() { return !this.busqueda.hidden; }
  abrir(texto) { this.busqueda.hidden = false; if (texto) { this.consulta.value = texto; this.#empezar(); } this.consulta.focus(); this.consulta.select(); }
  cerrar() { this.busqueda.hidden = true; this.#limpiar(); this.visor.marco.focus(); }
  #limpiar() { this.turno++; this.visor.hallazgos = null; if (this.visor.vista) this.visor.repasarMarcas(); this.cuenta.textContent = ''; }

  #empezar() {
    this.#limpiar();
    const turno = this.turno, v = this.visor, consulta = this.consulta.value.trim();
    if (!consulta || !v.vista) return;
    this.todos = []; this.terminada = false; this.origen = v.vista.pagina;
    v.hallazgos = { porPagina: new Map(), actual: null };
    v.motor.leer('buscar', { consulta, opciones: 0, pagina: this.origen }).then(r => { if (this.turno === turno) this.id = r.id; }).catch(() => { this.terminada = true; this.#contar(); });
    this.#contar();
  }
  #llegan({ busqueda, hallazgos: v, terminada }) {
    const h = this.visor.hallazgos;
    if (!h || busqueda !== this.id) return;
    for (let i = 0; i < v.length; i += 3) { const x = { pagina: v[i], desde: v[i + 1], hasta: v[i + 2] }; this.todos.push(x); if (!h.porPagina.has(x.pagina)) h.porPagina.set(x.pagina, []); h.porPagina.get(x.pagina).push(x); }
    this.todos.sort((a, b) => a.pagina - b.pagina || a.desde - b.desde);
    this.terminada = !!terminada;
    if (!h.actual && this.todos.length) this.#mostrar(this.todos.find(x => x.pagina >= this.origen) ?? (this.terminada ? this.todos[0] : null));
    this.visor.repasarMarcas(); this.#contar();
  }
  ir(n) {
    const h = this.visor.hallazgos;
    if (!h || !this.todos.length) return;
    const i = this.todos.indexOf(h.actual);
    this.#mostrar(this.todos[(i + n + this.todos.length) % this.todos.length]);
    this.visor.repasarMarcas(); this.#contar();
  }
  async #mostrar(x) {
    if (!x) return;
    const v = this.visor; v.hallazgos.actual = x;
    const c = (await v.texto(x.pagina))?.cajas(x.desde, x.hasta)[0];
    if (!c || v.hallazgos?.actual !== x) return;
    v.cambiar(k => k.mostrar(x.pagina, [Math.min(...c.subarray(0, 4)), Math.min(...c.subarray(4)), Math.max(...c.subarray(0, 4)), Math.max(...c.subarray(4))]));
    v.repasarMarcas();
  }
  #contar() {
    const i = this.todos.indexOf(this.visor.hallazgos?.actual) + 1;
    this.cuenta.textContent = this.todos.length ? T('{0} de {1}', i || '–', this.todos.length + (this.terminada ? '' : '+')) : T(this.terminada ? 'Nada' : 'Buscando…');
  }
}
