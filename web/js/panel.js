// SPDX-License-Identifier: AGPL-3.0-only
// Páginas (solo existen las miniaturas que están a la vista), índice, marcadores, capas y adjuntos. En pantallas grandes
// va al lado, como en Linux; en el teléfono, en la hoja de abajo, como en Android. Se carga al abrirlo la primera vez.
import { app } from './contexto.js';
import { $, h, boton, botonTexto, aviso, decir, hoja, preguntar } from './base.js';
import { T, Tn, tamano } from './textos.js';
import { guardarFichero } from './origen.js';

const ANCHO = 108, ROTULO = 34, CELDA = 128;
const PESTANAS = [['paginas', 'Páginas', 'Pág.'], ['indice', 'Índice', 'Índ.'], ['marcas', 'Marcadores', 'Marcadores'], ['capas', 'Capas', 'Cap.'], ['adjuntos', 'Adjuntos', 'Adj.']];

export class Panel {
  constructor(visor) {
    this.visor = visor; this.minis = new Map(); this.cual = 'paginas'; this.vista = {};
    this.pestanas = h('div', { className: 'pestanas', role: 'tablist' }, PESTANAS.map(([id, t]) => h('button', { type: 'button', role: 'tab', id: `p-${id}`, 'aria-controls': `v-${id}`, onclick: () => this.pestana(id) }, T(t))));
    this.pestanas.addEventListener('keydown', e => {
      const v = [...this.pestanas.children].filter(b => !b.hidden), i = v.indexOf(document.activeElement), n = { ArrowRight: 1, ArrowLeft: -1 }[e.key];
      if (n && i >= 0) { e.preventDefault(); const b = v[(i + n + v.length) % v.length]; b.click(); b.focus(); }
    });
    for (const [id, t] of PESTANAS) this.vista[id] = h('div', { id: `v-${id}`, className: 'vista-panel', role: 'tabpanel', 'aria-label': T(t), hidden: true });
    this.e = h('div', { className: 'panel' }, this.pestanas, Object.values(this.vista));
    this.largo = h('div'); this.lista = this.vista.paginas; this.lista.tabIndex = 0; this.lista.append(this.largo);
    this.lista.addEventListener('scroll', () => this.pedir(), { passive: true });
    this.lista.addEventListener('keydown', e => {
      const c = this.columnas, n = { ArrowDown: c, ArrowUp: -c, ArrowRight: 1, ArrowLeft: -1, PageDown: 5 * c, PageUp: -5 * c, Home: -1e9, End: 1e9 }[e.key], v = visor.vista;
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); this.#elegida(v.pagina); return; }
      if (!n || e.ctrlKey || e.altKey || e.metaKey) return;
      e.preventDefault(); e.stopPropagation();
      visor.cambiar(x => x.irAPagina(Math.min(Math.max(v.pagina + n, 0), v.paginas - 1)));
    });
    new ResizeObserver(() => { this.sitios = null; this.actual = -1; this.#actual(); this.pedir(); }).observe(this.lista);
    visor.addEventListener('dibujo', () => this.pedir());
    visor.addEventListener('cambio', () => this.#actual());
  }
  get abierto() { return this.e.isConnected; }
  /** Abre o cierra; con `id`, en esa pestaña. */
  alternar(id) {
    if (this.abierto && (!id || id === this.cual)) return this.cerrar();
    if (id) this.cual = id;
    if (this.cual === 'capas' && !app.doc.capas?.length) this.cual = 'paginas';
    if (!this.abierto) {
      if (app.movil) this.hoja = hoja({ titulo: T('Páginas, índice y marcadores'), clase: 'alta', cuerpo: this.e, alCerrar: () => { this.hoja = null; this.e.remove(); this.pararAdjuntos(); app.alPanel?.(); } });
      else { $('panel').append(this.e); $('panel').hidden = false; }
    }
    this.pestana(this.cual); this.#abrirVista();
    app.alPanel?.();
  }
  cerrar() { if (this.hoja) this.hoja.cerrar(); else { this.e.remove(); $('panel').hidden = true; } this.pararAdjuntos(); app.alPanel?.(); }
  #abrirVista() { this.sitios = null; this.actual = -1; this.#actual(); this.pedir(); }
  pestana(id) {
    this.cual = id; if (id !== 'adjuntos') this.pararAdjuntos();
    this.pintarPestanas();
    for (const k in this.vista) this.vista[k].hidden = k !== id;
    if (id === 'paginas') this.#abrirVista();
    else if (id === 'indice') this.#ponerIndice();
    else if (id === 'marcas') this.ponerMarcas();
    else if (id === 'capas') this.ponerCapas();
    else this.#ponerAdjuntos();
  }
  pintarPestanas() {
    const si = { capas: app.doc?.capas?.length, adjuntos: app.doc?.adjuntos?.length || this.cual === 'adjuntos' }, v = [...this.pestanas.children], n = v.filter(b => !(b.id.slice(2) in si) || si[b.id.slice(2)]).length;
    v.forEach((b, i) => { const [id, t, corto] = PESTANAS[i]; b.hidden = id in si && !si[id]; b.textContent = T(n > 3 ? corto : t); b.title = T(t); b.ariaSelected = String(id === this.cual); b.tabIndex = id === this.cual ? 0 : -1; });
  }
  /** Otro documento: se olvida lo del anterior. */
  empezar() { this.minis.forEach(e => e.remove()); this.minis.clear(); this.sitios = null; this.indiceDe = null; this.pararAdjuntos(); this.escaneadas = 0; if (this.abierto) this.pestana(['capas', 'adjuntos'].includes(this.cual) ? 'paginas' : this.cual); }
  #elegida(p) { if (p !== undefined) this.visor.saltar({ pagina: p }); if (app.movil) this.hoja?.cerrar(); else this.visor.marco.focus({ preventScroll: true }); }

  /* ---------- miniaturas ---------- */

  /** Dónde empieza cada fila: en una sola columna, cada página tiene su alto. */
  #medir() {
    const { paginas, tam } = this.visor.motor.info, c = this.columnas = app.movil ? Math.max(2, Math.floor(this.lista.clientWidth / (ANCHO + 4))) : 1, filas = Math.ceil(paginas / c), s = this.sitios = new Float64Array(filas + 1);
    for (let i = 0; i < filas; i++) s[i + 1] = s[i] + ROTULO + (c > 1 ? CELDA + 8 : ANCHO * this.#forma(i, tam));
    this.largo.style.height = `${s[filas]}px`;
  }
  #forma(p, tam) { return Math.min((tam[2 * p + 1] || tam[1]) / (tam[2 * p] || tam[0]) || 1.41, 3); }
  #en(y) { let a = 0, b = this.sitios.length - 1; while (b - a > 1) { const m = a + b >> 1; if (this.sitios[m] <= y) a = m; else b = m; } return a; }
  #actual() {
    const v = this.visor.vista;
    if (!v || !this.abierto || v.pagina === this.actual) return;
    this.actual = v.pagina;
    if (this.cual === 'indice') this.#senalarIndice();
    if (this.cual === 'marcas') this.ponerMarcas();
    if (this.lista.hidden || !this.lista.clientHeight) return;
    if (!this.sitios) this.#medir();
    const f = Math.floor(this.actual / this.columnas), y = this.sitios[f], fin = this.sitios[f + 1], l = this.lista;
    if (y < l.scrollTop || fin > l.scrollTop + l.clientHeight) l.scrollTop = y - (l.clientHeight - (fin - y)) / 2;
    l.ariaLabel = T('Miniaturas. Página %d de %d', this.actual + 1, v.paginas);
    this.pedir();
  }
  pedir() { this.fotograma ??= requestAnimationFrame(() => { this.fotograma = null; this.#pintar(); }); }
  #pintar() {
    const v = this.visor;
    if (!v.vista || !this.abierto || this.lista.hidden || !this.lista.clientHeight) return;
    if (!this.sitios) this.#medir();
    const c = this.columnas, y = this.lista.scrollTop, a = this.#en(y) * c, b = Math.min((this.#en(y + this.lista.clientHeight) + 1) * c, v.vista.paginas) - 1, px = Math.round(ANCHO * v.dpr), clave = `${v.tema}.${v.version}`;
    for (const [n, e] of this.minis) if (n < a || n > b) { e.remove(); this.minis.delete(n); }
    for (let n = a; n <= b; n++) {
      let e = this.minis.get(n);
      if (!e) {
        const w = c > 1 ? Math.min(ANCHO, CELDA / this.#forma(n, v.motor.info.tam)) : ANCHO, hueco = h('i');
        e = h('button', { type: 'button', className: 'mini', tabIndex: -1, 'aria-label': T('Página %s', app.etiqueta(n)), onclick: () => this.#elegida(n) }, hueco, h('span', {}, app.etiqueta(n)));
        hueco.style.width = `${w}px`; hueco.style.height = `${w * this.#forma(n, v.motor.info.tam)}px`; e.ancho = w;
        this.minis.set(n, e); this.lista.append(e);
      }
      e.style.top = `${this.sitios[Math.floor(n / c)]}px`; e.style.left = `${(n % c) * 100 / c}%`; e.style.width = `${100 / c}%`;
      if (n === v.vista.pagina) e.setAttribute('aria-current', 'page'); else e.removeAttribute('aria-current');
      if (e.hecha === clave) continue;
      const t = v.texturas.get(v.vista.miniatura(n, px, v.tema));
      if (!t) continue;
      // La textura es prestada hasta el fotograma siguiente: aquí se guarda una copia pequeña.
      const m = h('canvas', { width: t.width, height: t.height }); m.style.width = `${e.ancho}px`;
      m.getContext('2d').drawImage(t, 0, 0);
      e.firstChild.replaceWith(m); e.hecha = clave;
    }
    v.pedir();
  }

  /* ---------- índice ---------- */

  async #ponerIndice() {
    const e = this.vista.indice, motor = this.visor.motor;
    if (this.indiceDe === motor) return this.#senalarIndice();
    this.indiceDe = motor; e.replaceChildren(h('p', { className: 'suave' }, T('Cargando…')));
    const v = await app.indice();
    if (this.visor.motor !== motor) return;
    if (!v.length) { this.entradas = []; return e.replaceChildren(h('p', { className: 'nada' }, T('Este documento no tiene índice'))); }
    this.entradas = v.map((n, i) => {
      const hijos = v[i + 1]?.nivel > n.nivel, p = n.destino?.pagina ?? -1;
      const f = h('div', { role: 'treeitem', className: 'entrada', tabIndex: -1, 'aria-level': n.nivel + 1, 'aria-expanded': hijos ? String(!!n.abierta) : null }, hijos ? h('i', { className: 'plegar' }) : h('i'), h('span', {}, n.titulo || '—'), p >= 0 && h('small', {}, app.etiqueta(p)));
      f.style.paddingInlineStart = `${4 + Math.min(n.nivel, 6) * 16}px`;
      f.onclick = x => { if (x.target.matches('.plegar')) return this.#plegar(i); if (n.uri) app.ordenes.enlace(n.uri); else if (p >= 0) { this.visor.saltar(n.destino); this.#elegida(); } };
      return Object.assign(f, { nivel: n.nivel, pagina: p, hijos });
    });
    const arbol = h('div', { role: 'tree', 'aria-label': T('Índice del documento') }, this.entradas);
    arbol.addEventListener('keydown', x => {
      const vis = this.entradas.filter(f => !f.hidden), f = document.activeElement, i = vis.indexOf(f), n = { ArrowDown: i + 1, ArrowUp: i - 1, Home: 0, End: vis.length - 1 }[x.key];
      if (n !== undefined) { x.preventDefault(); x.stopPropagation(); vis[Math.min(Math.max(n, 0), vis.length - 1)].focus(); }
      else if (x.key === 'Enter' || x.key === ' ') { x.preventDefault(); x.stopPropagation(); f.click(); }
      else if (f.hijos && (x.key === 'ArrowRight') !== (f.ariaExpanded === 'true') && /Arrow(Left|Right)/.test(x.key)) { x.preventDefault(); x.stopPropagation(); this.#plegar(this.entradas.indexOf(f)); }
    });
    e.replaceChildren(arbol); this.#replegar(); this.#senalarIndice(true);
  }
  #plegar(i) { const f = this.entradas[i]; f.ariaExpanded = String(f.ariaExpanded !== 'true'); this.#replegar(); }
  #replegar() { let tope = 1e9; for (const f of this.entradas) { f.hidden = f.nivel > tope; if (f.hidden) continue; tope = f.hijos && f.ariaExpanded !== 'true' ? f.nivel : 1e9; } }
  #senalarIndice(asomar) {
    let cual = null;
    for (const f of this.entradas ?? []) { f.removeAttribute('aria-current'); if (!f.hidden && f.pagina >= 0 && f.pagina <= this.visor.vista.pagina) cual = f; }
    cual?.setAttribute('aria-current', 'true');
    const foco = cual ?? this.entradas?.[0]; if (foco) foco.tabIndex = 0;
    if (asomar) cual?.scrollIntoView({ block: 'center' });
  }

  /* ---------- marcadores ---------- */

  async ponerMarcas() {
    const e = this.vista.marcas, v = app.doc.marcas;
    if (!this.abierto || this.cual !== 'marcas') return;
    if (!v.length) return e.replaceChildren(h('p', { className: 'nada' }, T('Aquí aparecerán las páginas que marques con el botón de la barra de arriba')));
    const indice = await app.indice(), foco = e.contains(document.activeElement);
    e.replaceChildren(h('ul', { className: 'filas' }, v.map(p => {
      const titulo = indice.findLast(n => n.destino?.pagina >= 0 && n.destino.pagina <= p)?.titulo, n = T('Página %s', app.etiqueta(p)), quitar = () => { app.ordenes.marcador(p); };
      return h('li', {}, h('button', { type: 'button', className: 'fila-doble', 'aria-current': p === this.visor.vista.pagina ? 'page' : null, onclick: () => this.#elegida(p), onkeydown: x => { if (x.key === 'Delete') { x.preventDefault(); quitar(); } } }, h('span', {}, n), titulo && h('small', {}, titulo)),
        boton('quitar', T('Quitar marcador (Supr)'), quitar, { 'aria-label': `${T('Quitar marcador')}: ${n}` }));
    })));
    if (foco) e.querySelector('button')?.focus();
  }

  /* ---------- capas ---------- */

  ponerCapas() {
    const e = this.vista.capas, v = app.doc.capas ?? [], foco = document.activeElement?.dataset.capa;
    const fila = (c, i) => {
      const nombre = c.nombre || (c.id ? T('Capa %d', i + 1) : T('Sin nombre')), rotulo = c.bloqueada ? T('%s (bloqueada)', nombre) : nombre;
      const f = c.id ? h('label', { className: 'capa-fila' }, h('input', { type: 'checkbox', role: c.grupo ? 'radio' : null, className: c.grupo ? 'redonda' : '', checked: c.encendida, disabled: c.bloqueada, 'data-capa': c.id, onchange: x => this.#cambiar(c, x.target) }), h('span', {}, rotulo)) : h('p', { className: 'capa-fila' }, rotulo);
      if (c.bloqueada) f.title = T('Capa bloqueada por el documento');
      f.style.paddingInlineStart = `${8 + Math.min(c.nivel, 6) * 18}px`;
      return f;
    };
    const suyas = v.filter(c => !c.aparte), otras = v.filter(c => c.aparte);
    e.replaceChildren(h('div', { role: 'group', 'aria-label': T('Capas del documento') }, suyas.map(fila), otras.length > 0 && h('h3', {}, T('Otras capas')), otras.map(fila)),
      botonTexto(T('Dejarlas como estaban'), async () => { await app.ordenes.cambiarCapa(0); decir(T('Capas restablecidas')); }));
    if (foco) e.querySelector(`[data-capa="${foco}"]`)?.focus();
  }
  async #cambiar(c, x) {
    try { await app.ordenes.cambiarCapa(c.id, x.checked); decir(`${c.nombre}: ${T(x.checked ? 'visible' : 'oculta')}`); }
    catch { x.checked = c.encendida; aviso(T('El documento no permite cambiar esta capa o una de las de su grupo.')); }
  }

  /* ---------- adjuntos ---------- */

  pararAdjuntos() { this.turno = (this.turno ?? 0) + 1; }
  /** Los del documento y, poco a poco, los de cada página: solo mientras se mira la lista. */
  async #ponerAdjuntos() {
    const e = this.vista.adjuntos, motor = this.visor.motor, turno = this.turno = (this.turno ?? 0) + 1, v = app.doc.adjuntos ??= [], n = motor.info.paginas;
    const estado = h('p', { className: 'suave', role: 'status' }), lista = h('ul', { className: 'filas' });
    e.replaceChildren(estado, lista);
    const fila = a => h('li', {}, h('button', { type: 'button', className: 'fila-doble', title: T('Guardar adjunto…'), onclick: () => guardarAdjunto(a) }, h('span', {}, a.nombre), h('small', {}, [a.descripcion, a.pagina >= 0 ? T('Página %s', app.etiqueta(a.pagina)) : T('Documento'), a.tam >= 0 && tamano(a.tam)].filter(Boolean).join(' · '))));
    const pintar = hasta => { lista.replaceChildren(...v.map(fila)); estado.textContent = hasta < n ? T('Buscando… %d de %d', hasta, n) : v.length ? Tn(v.length, '%d adjunto', '%d adjuntos', v.length) : T('No hay adjuntos'); };
    pintar(this.escaneadas ?? 0);
    for (let p = this.escaneadas ?? 0, cuando = 0; p < n; p++) {
      const { lista: x } = await motor.leer('adjuntos', { pagina: p }).catch(() => ({ lista: [] }));
      if (this.turno !== turno || this.visor.motor !== motor) return;
      v.push(...x.map(a => ({ ...a, pagina: p }))); this.escaneadas = p + 1;
      if (x.length || performance.now() - cuando > 200 || p === n - 1) { cuando = performance.now(); pintar(p + 1); }
    }
    this.pintarPestanas();
  }
}

/** Un adjunto solo se guarda, y donde diga el usuario: nunca se abre. */
export async function guardarAdjunto(a, tope = 256 << 20) {
  aviso(T('Guardando el adjunto…'), 0);
  try {
    const { bytes } = await app.visor.motor.leer('adjunto', { id: a.id, tope });
    const r = await guardarFichero(new Blob([bytes]), a.nombre, false);
    aviso(r ? T('Adjunto guardado · %s', r.nombre) : '');
  } catch (e) {
    aviso('');
    if (e.codigo === 'KV_E_ARGUMENTO' && tope < 1 << 30) {
      if (await preguntar(T('Guardar adjunto'), T('El adjunto supera el límite elegido. Vuelve a guardarlo con un límite mayor.'), [[T('Cancelar'), ''], ['1 GB', 'si', true]])) guardarAdjunto(a, 1 << 30);
    } else aviso(T(e.codigo === 'KV_E_ARGUMENTO' ? 'El adjunto ocupa más de 1 GB y no se ha guardado.' : e.codigo === 'KV_E_FORMATO' ? 'El adjunto está dañado y no se puede leer.' : e.codigo ? 'No se pudo leer el adjunto.' : 'No se pudo guardar el adjunto. Comprueba el espacio y los permisos.'));
  }
}
