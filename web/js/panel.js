// SPDX-License-Identifier: AGPL-3.0-only
// El panel lateral: miniaturas (solo existen las que están a la vista), índice y marcadores.
import { T } from './textos.js';

const ANCHO = 108, ROTULO = 34;

export class Panel {
  constructor(visor) {
    this.visor = visor;
    this.e = document.getElementById('panel'); this.lista = document.getElementById('paginas'); this.indice = document.getElementById('indice');
    this.eMarcas = document.getElementById('marcas'); this.boton = document.getElementById('marcar'); this.boton.onclick = () => this.marcar();
    this.marcas = []; this.alMarcar = () => {};
    this.largo = document.createElement('div'); this.minis = new Map();
    this.lista.addEventListener('scroll', () => this.pedir(), { passive: true });
    new ResizeObserver(() => this.pedir()).observe(this.lista);
    for (const b of this.e.querySelectorAll('[role=tab]')) b.onclick = () => this.pestana(b.getAttribute('aria-controls'));
    visor.addEventListener('dibujo', () => this.pedir());
    visor.addEventListener('cambio', () => this.#actual());
  }
  get abierto() { return !this.e.hidden; }
  alternar(si = !this.abierto) { this.e.hidden = !si; document.getElementById('ver-panel').ariaPressed = String(si); if (si) { this.actual = -1; this.#actual(); this.pedir(); } }
  pestana(id) {
    for (const b of this.e.querySelectorAll('[role=tab]')) b.ariaSelected = String(b.getAttribute('aria-controls') === id);
    this.lista.hidden = id !== 'paginas'; this.indice.hidden = id !== 'indice'; this.eMarcas.hidden = id !== 'marcas';
    this.pedir();
  }

  async abrir() {
    const v = this.visor;
    this.minis.clear(); this.lista.replaceChildren(this.largo); this.actual = -1;
    this.sitios = null; this.pedir();
    const entradas = await v.motor.leer('indice', {}).then(r => r.lista, () => []);
    this.indice.replaceChildren(...entradas.map(n => {
      const a = document.createElement('a');
      a.textContent = n.titulo || '—'; a.style.paddingLeft = `${6 + n.nivel * 14}px`; a.href = n.uri ?? '#';
      if (n.uri) { a.target = '_blank'; a.rel = 'noopener noreferrer'; } else a.onclick = e => { e.preventDefault(); if (n.destino.pagina >= 0) v.cambiar(x => x.ir(n.destino)); };
      return a;
    }));
    if (!entradas.length) this.indice.textContent = T('Este documento no tiene índice.');
  }

  /** Pone o quita el marcador de la página que se está leyendo. */
  marcar() {
    const p = this.visor.vista?.pagina;
    if (p === undefined) return;
    this.ponerMarcas(this.marcas.includes(p) ? this.marcas.filter(x => x !== p) : [...this.marcas, p].sort((a, b) => a - b));
    this.alMarcar(this.marcas);
  }
  ponerMarcas(v) {
    this.marcas = v;
    this.eMarcas.firstElementChild.replaceChildren(...v.map(p => {
      const a = document.createElement('a'); a.href = '#'; a.textContent = `${T('Página')} ${p + 1}`;
      a.onclick = e => { e.preventDefault(); this.visor.cambiar(x => x.ir({ pagina: p, x: NaN, y: NaN, zoom: 0 })); };
      return a;
    }));
    if (!v.length) this.eMarcas.firstElementChild.textContent = T('Aún no hay marcadores.');
    this.#rotulo();
  }
  #rotulo() { this.boton.textContent = T(this.marcas.includes(this.visor.vista?.pagina) ? 'Quitar marcador' : 'Añadir marcador'); }

  /** Dónde empieza cada miniatura: cada página tiene su alto. */
  #medir() {
    const { paginas, tam } = this.visor.motor.info, s = this.sitios = new Float64Array(paginas + 1);
    for (let i = 0; i < paginas; i++) s[i + 1] = s[i] + ROTULO + ANCHO * Math.min((tam[2 * i + 1] || tam[1]) / (tam[2 * i] || tam[0]) || 1.41, 3);
    this.largo.style.height = `${s[paginas]}px`;
  }
  #en(y) { let a = 0, b = this.sitios.length - 1; while (b - a > 1) { const m = a + b >> 1; if (this.sitios[m] <= y) a = m; else b = m; } return a; }
  #actual() {
    const v = this.visor.vista;
    if (!v || !this.abierto || v.pagina === this.actual) return;
    this.actual = v.pagina; this.#rotulo();
    if (!this.sitios) this.#medir();
    const y = this.sitios[this.actual], fin = this.sitios[this.actual + 1], l = this.lista;
    if (y < l.scrollTop || fin > l.scrollTop + l.clientHeight) l.scrollTop = y - (l.clientHeight - (fin - y)) / 2;
    this.pedir();
  }
  pedir() { this.fotograma ??= requestAnimationFrame(() => { this.fotograma = null; this.#pintar(); }); }
  #pintar() {
    const v = this.visor;
    if (!v.vista || !this.abierto || this.lista.hidden) return;
    if (!this.sitios) this.#medir();
    const y = this.lista.scrollTop, a = this.#en(y), b = this.#en(y + this.lista.clientHeight), ancho = Math.round(ANCHO * v.dpr);
    for (const [n, e] of this.minis) if (n < a || n > b) { e.remove(); this.minis.delete(n); }
    for (let n = a; n <= b && n < v.vista.paginas; n++) {
      let e = this.minis.get(n);
      if (!e) {
        e = document.createElement('button'); e.className = 'mini'; e.style.top = `${this.sitios[n]}px`;
        const hueco = document.createElement('i'); hueco.style.cssText = `width:${ANCHO}px;height:${this.sitios[n + 1] - this.sitios[n] - ROTULO}px`;
        e.append(hueco, String(n + 1)); e.ariaLabel = `${T('Página')} ${n + 1}`;
        e.onclick = () => v.cambiar(x => x.ir({ pagina: n, x: NaN, y: NaN, zoom: 0 }));
        this.minis.set(n, e); this.lista.append(e);
      }
      if (n === v.vista.pagina) e.setAttribute('aria-current', 'page'); else e.removeAttribute('aria-current');
      if (e.tema === v.tema && e.hecha) continue;
      const c = v.texturas.get(v.vista.miniatura(n, ancho, v.tema));
      if (!c) continue;
      // La textura es prestada hasta el fotograma siguiente: aquí se guarda una copia pequeña.
      const m = document.createElement('canvas'); m.width = c.width; m.height = c.height; m.style.width = `${ANCHO}px`;
      m.getContext('2d').drawImage(c, 0, 0);
      e.firstChild.replaceWith(m); e.hecha = true; e.tema = v.tema;
    }
    v.pedir();
  }
}
