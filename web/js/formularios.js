// SPDX-License-Identifier: AGPL-3.0-only
// Formularios: cómo se ve cada campo mientras se rellena, y dónde se escribe. Solo se carga si el PDF tiene campos.
// Las medidas, los colores y los textos, como linux/fuente/rotulos.c y formulario.c.
import { app } from './contexto.js';
import { h, svg, boton, dialogo, hoja, aviso, icono } from './base.js';
import { T } from './textos.js';

export const Tipo = { TEXTO: 0, CASILLA: 1, RADIO: 2, DESPLEGABLE: 3, LISTA: 4, BOTON: 5, FIRMA: 6 };
const M = { LECTURA: 1, OBLIGATORIO: 2, VARIAS: 4, CONTRASENA: 8, EDITABLE: 16, CASILLAS: 64, AUTOMATICO: 128, CALCULADO: 256, SIN_CALCULAR: 512, SIN_ASPECTO: 1024 };
const claveDe = c => c.nombre || `#${c.id}`;
const deMarcar = c => c.tipo === Tipo.CASILLA || c.tipo === Tipo.RADIO;
const nombreDe = (c, si) => c.rotulo || c.nombre || T(si);

export class Formularios {
  constructor(ed) { this.ed = ed; this.vaciar(); }
  vaciar() { this.totales = new Map(); this.vistos = new Map(); this.avisado = false; this.calculando = false; this.cerrarBarra(); }

  /* ---------- valores ---------- */

  editable(c) { return !!c.id && !!app.doc?.guardable && !(c.marcas & (M.LECTURA | M.CONTRASENA)) && c.tipo !== Tipo.BOTON && c.tipo !== Tipo.FIRMA; }
  firmable(c) { return c.tipo === Tipo.FIRMA && !c.marcado && !!app.doc?.guardable && !(c.marcas & M.LECTURA) && c.caja[0] < c.caja[2] && c.caja[1] < c.caja[3]; }
  estado(c) {
    const e = this.ed.ahora.campos[claveDe(c)], total = e ? undefined : this.totales.get(c.nombre), casilla = deMarcar(c);
    return { texto: e ? e.valor : total ?? c.valor ?? '', manual: !!e, cambio: !!e || total !== undefined, casilla, marcado: casilla && (e ? !!e.valor && e.valor === (c.valor || 'Yes') : !!c.marcado),
      espera: !e && !!(c.marcas & M.CALCULADO) && this.calculando };
  }
  cambiar(c, valor, clave) {
    this.ed.hacer({ campos: { ...this.ed.ahora.campos, [claveDe(c)]: { id: c.id, valor, nombre: c.nombre, pagina: c.pagina } } }, clave);
  }
  /** Los totales que dependen de lo escrito. Lo último que se pida es lo que vale. */
  async recalcular() {
    const motor = this.ed.motor, turno = this.turno = (this.turno ?? 0) + 1, { campos } = this.ed.paraGuardar();
    this.vistos.clear();
    this.calculando = campos.length > 0;
    const { lista } = campos.length ? await motor.leer('calcular', { campos }).catch(() => ({ lista: [] })) : { lista: [] };
    if (this.ed.motor !== motor || this.turno !== turno) return;
    this.calculando = false; this.totales = new Map(lista.map(x => [x.nombre, x.valor])); this.vistos.clear();
    this.ed.revestir();
  }
  /** Cómo se escribe cada valor nuevo: con su formato y el tamaño de letra que le toque. */
  async #verPagina(p, campos) {
    const cambiados = campos.filter(c => c.id && !deMarcar(c) && this.estado(c).cambio);
    if (!cambiados.length || this.vistos.has(p)) return;
    const mapa = new Map(); this.vistos.set(p, mapa);
    const { lista } = await this.ed.motor.leer('vistos', { pagina: p, valores: cambiados.map(c => ({ id: c.id, valor: this.estado(c).texto })) }).catch(() => ({ lista: [] }));
    if (this.vistos.get(p) !== mapa) return;
    for (const x of lista) mapa.set(x.id, x);
    const e = this.ed.visor.hojas.get(p);
    if (e) this.vestir(e, campos);
  }
  llegan(p) {
    if (this.avisado || !this.ed.leidas.get(p).campos.some(c => c.marcas & M.SIN_CALCULAR)) return;
    this.avisado = true;
    aviso(T('Algunos campos de este formulario no se pueden calcular. Revisa los totales antes de guardar.'), 9000);
  }

  /* ---------- en la página ---------- */

  vestir(e, campos) {
    const v = this.ed.visor, p = e.pagina;
    if (!campos.length) { e.campos.replaceChildren(); return; }
    this.#verPagina(p, campos);
    e.campos.replaceChildren(...campos.map(c => this.#dibujo(c)).filter(Boolean));
    for (const c of campos) {
      const id = `c${p}-${c.id}-${c.caja.join('-')}`, x = this.estado(c);
      let b = e.marcas.querySelector(`[data-campo="${id}"]`);
      if (!b) {
        b = v.colocar(h('button', { type: 'button', className: 'campo', 'data-campo': id, onclick: () => this.editar(c) }), p, c.caja);
        e.marcas.append(b);
      }
      b.classList.toggle('fijo', !this.editable(c) && !this.firmable(c) && c.tipo !== Tipo.FIRMA);
      b.setAttribute('role', c.tipo === Tipo.CASILLA ? 'checkbox' : c.tipo === Tipo.RADIO ? 'radio' : 'button');
      if (x.casilla) { b.setAttribute('aria-checked', String(x.marcado)); b.setAttribute('aria-label', nombreDe(c, 'Sin nombre')); } else b.setAttribute('aria-label', this.describir(c));
    }
  }
  /** Lo que se oye, y lo que sale en F8. */
  describir(c) {
    const x = this.estado(c), v = this.vistos.get(c.pagina)?.get(c.id);
    let tipo = T('Campo'), s = v?.visto ?? (x.cambio ? x.texto : c.visto || x.texto), detalle = '';
    if (c.marcas & M.CONTRASENA) s = T('contenido oculto');
    else if (x.casilla) { tipo = T(c.tipo === Tipo.RADIO ? 'Opción' : 'Casilla'); s = T(x.marcado ? 'marcada' : 'sin marcar'); }
    else if (c.tipo === Tipo.FIRMA) { tipo = T('Firma digital'); s = T(c.marcado ? 'sin verificar' : 'sin firmar'); }
    else if (c.tipo === Tipo.BOTON) tipo = T('Botón');
    else if (c.tipo === Tipo.LISTA || c.tipo === Tipo.DESPLEGABLE) tipo = T('Lista');
    else {
      if (v ? v.rojo : c.rojo && !x.cambio) detalle = T(' · negativo');
      if (c.marcas & M.SIN_CALCULAR) tipo = T('Campo sin cálculo automático');
      else if (c.marcas & M.CALCULADO) { tipo = T(x.manual ? 'Campo editado manualmente' : 'Campo calculado'); if (x.espera) { s = T('calculando…'); detalle = ''; } }
    }
    return `${tipo} · ${nombreDe(c, 'Sin nombre')} · ${s || T('vacío')}${detalle}${c.marcas & M.OBLIGATORIO ? T(' · obligatorio') : ''}${this.firmable(c) ? T(' · Intro para colocar una imagen de la firma') : this.editable(c) || c.tipo === Tipo.FIRMA ? '' : T(' · solo lectura')}`;
  }
  #tinta(color, rojo) {
    const oscuro = this.ed.visor.vista.oscuro(this.ed.visor.tema);
    if (rojo) return oscuro ? '#ff918f' : '#ab0a14';
    const [r, g, b] = [color >> 16 & 255, color >> 8 & 255, color & 255], brillo = (.21 * r + .72 * g + .07 * b) / 255;
    return oscuro && brillo < .72 ? '#e6edfc' : !oscuro && brillo > .38 ? '#142942' : `rgb(${r} ${g} ${b})`;
  }
  #dibujo(c) {
    const [x0, y0, x1, y1] = c.caja, w = x1 - x0, a = y1 - y0, { vista, tema } = this.ed.visor;
    if (w <= 0 || a <= 0 || c.tipo === Tipo.BOTON || c.marcas & M.CONTRASENA) return null;
    if (c.tipo === Tipo.FIRMA) return this.firmable(c) ? svg('path', { class: 'pauta', d: `M${x0},${y1 - .5}H${x1}` }) : null;
    const x = this.estado(c), editando = this.editable(c), propio = !x.cambio && !x.espera && !(c.marcas & M.SIN_ASPECTO);
    if (!editando && (propio || !x.cambio && !x.espera && !x.casilla && !x.texto)) return null;
    // Un svg dentro de otro: recorta a la caja y pone el origen en su esquina.
    const g = svg('svg', { x: x0, y: y0, width: w, height: a });
    if (!propio) g.append(svg('rect', { width: w, height: a, fill: vista.color(tema, editando ? 0xe9f2ff : 0xffffff) }));
    if (!propio && x.casilla) this.#casilla(g, c.tipo === Tipo.RADIO, w, a, x.marcado);
    else if (!propio) {
      const v = this.vistos.get(c.pagina)?.get(c.id), s = x.espera ? '…' : x.cambio ? v?.visto ?? x.texto : c.visto ?? x.texto;
      if (s) this.#rotular(g, c, s, (x.cambio && v?.cuerpo) || c.cuerpo, w, a, this.#tinta(c.color, !x.espera && (x.cambio ? v?.rojo : c.rojo)));
    }
    if (editando && !x.casilla) g.append(svg('rect', { y: a - 1, width: w, height: 1, fill: '#2e73d1', 'fill-opacity': x.cambio ? .9 : .52 }));
    return g;
  }
  #casilla(g, radio, w, a, si) {
    const l = Math.min(w, a), t = this.#tinta(0x142942);
    g.append(radio ? svg('circle', { cx: w / 2, cy: a / 2, r: l * .435, fill: 'none', stroke: t, 'stroke-width': l * .06 })
      : svg('rect', { x: .07 * l, y: .07 * l, width: w - .14 * l, height: a - .14 * l, fill: 'none', stroke: t, 'stroke-width': l * .06 }));
    if (si) g.append(radio ? svg('circle', { cx: w / 2, cy: a / 2, r: l * .26, fill: t }) : svg('path', { d: `M${w * .21},${a * .52}L${w * .42},${a * .73}L${w * .8},${a * .25}`, fill: 'none', stroke: t, 'stroke-width': l * .11 }));
  }
  #rotular(donde, c, s, cuerpo, w, a, tinta) {
    const g = svg('g', { fill: tinta, class: c.fija ? 'letra fija' : 'letra' });
    donde.append(g);
    if (c.giro) {
      g.setAttribute('transform', `translate(${c.giro === 90 || c.giro === 180 ? w : 0} ${c.giro >= 180 ? a : 0}) rotate(${c.giro})`);
      if (c.giro !== 180) [w, a] = [a, w];
    }
    const varias = c.marcas & M.VARIAS, margen = Math.max(2 * c.borde, 2 * (c.unidad > 0 ? c.unidad : 1)), util = Math.max(1, w - 2 * margen);
    if (!(cuerpo > 0)) cuerpo = Math.min(11, a * .68);
    g.setAttribute('font-size', cuerpo);
    let y = varias ? margen + cuerpo * .8 : (a + cuerpo * .7) / 2;
    const linea = (t, x, ancla, ancho) => { const e = svg('text', { x, y, 'text-anchor': ancla, textLength: ancho, lengthAdjust: ancho ? 'spacingAndGlyphs' : null }); e.textContent = t; g.append(e); };
    if (c.marcas & M.CASILLAS && c.largo > 0) { [...s].slice(0, c.largo).forEach((t, i) => linea(t, (i + .5) * w / c.largo, 'middle')); return; }
    const pincel = Formularios.pincel ??= document.createElement('canvas').getContext('2d');
    pincel.font = `100px ${c.fija ? '"Courier New", "Liberation Mono", monospace' : 'Helvetica, "Liberation Sans", Arial, sans-serif'}`;
    const medir = t => pincel.measureText(t).width * cuerpo / 100;
    for (const t of varias ? partir(s, util, medir) : [s.replace(/\s*\n\s*/g, ' ')]) {
      if (y >= a + cuerpo) break;
      const n = medir(t);
      linea(t, margen + util * c.alineacion / 2, ['start', 'middle', 'end'][c.alineacion], c.marcas & M.AUTOMATICO && n > util ? util : null);
      y += cuerpo * 1.15;
    }
  }

  /* ---------- rellenar ---------- */

  /** Pulsar un campo: marcarlo, escribirlo, elegir, firmar o decir por qué no se puede. */
  editar(c) {
    if (c.tipo === Tipo.FIRMA && c.marcado) return app.ordenes.firmas(c.id);
    if (this.firmable(c)) return app.ordenes.dibujarFirma(c);
    if (!this.editable(c)) {
      return aviso(T(!app.doc.guardable && c.tipo !== Tipo.BOTON && c.tipo !== Tipo.FIRMA ? 'Este documento está protegido y no se puede modificar.' : c.tipo === Tipo.FIRMA ? 'Espacio reservado para una firma.' : c.tipo === Tipo.BOTON ? 'Este botón del formulario no está disponible.'
        : c.marcas & M.CONTRASENA ? 'No se admiten campos de contraseña.' : 'Este campo es de solo lectura.'));
    }
    const x = this.estado(c);
    if (x.casilla) {
      this.cerrarBarra();
      if (c.tipo === Tipo.RADIO && x.marcado) return;
      navigator.vibrate?.(5);
      return this.cambiar(c, x.marcado ? '' : c.valor || 'Yes');
    }
    if (!app.movil) return this.#cuadro(c);
    return c.tipo === Tipo.TEXTO ? this.#barra(c) : this.#opciones(c);
  }
  /** El de antes o el de después en los que se puede escribir, en esta página o en las de al lado que estén leídas. */
  #vecino(c, paso) {
    for (let p = c.pagina; Math.abs(p - c.pagina) < 4; p += paso) {
      const v = (this.ed.leidas.get(p)?.campos ?? []).filter(x => this.editable(x) && !deMarcar(x) || x === c);
      const x = p === c.pagina ? v[v.indexOf(c) + paso] : v.at(paso > 0 ? 0 : -1);
      if (x) return x;
    }
    return null;
  }
  #ir(c) { this.ed.visor.cambiar(v => v.mostrar(c.pagina, c.caja)); return this.editar(c); }
  async #ensenar(c, valor, donde) {
    const turno = donde.turno = (donde.turno ?? 0) + 1;
    const v = (await this.ed.motor.leer('vistos', { pagina: c.pagina, valores: [{ id: c.id, valor }] }).catch(() => null))?.lista[0];
    if (donde.turno === turno) donde.textContent = T('Vista previa · %s%s', v?.visto || T('vacío'), v?.rojo ? T(' · negativo') : '');
  }

  /** En pantallas grandes, el cuadro de diálogo de Linux. */
  #cuadro(c) {
    const inicial = this.estado(c).texto, nombre = nombreDe(c, 'Campo de formulario'), lista = c.tipo !== Tipo.TEXTO, escribe = !lista || c.marcas & M.EDITABLE;
    const id = `o${c.id}`;
    const control = lista && !escribe ? h('select', {}, !c.opciones.includes(inicial) && h('option', { value: '', disabled: true, selected: true }, ''), c.opciones.map(o => h('option', { value: o, selected: o === inicial }, o)))
      : c.marcas & M.VARIAS ? h('textarea', { rows: 5, value: inicial }) : h('input', { value: inicial, autocomplete: 'off' });
    if (lista && escribe) control.setAttribute('list', id);
    control.ariaLabel = nombre;
    const muestra = c.formato && h('p', { className: 'suave' }), error = h('p', { className: 'error', role: 'alert' });
    if (muestra) { this.#ensenar(c, inicial, muestra); control.oninput = () => this.#ensenar(c, control.value, muestra); }
    const aplicar = () => {
      if (lista && !escribe && !control.value) { error.textContent = T('Elige una opción.'); return false; }
      if (c.largo && [...control.value].length > c.largo) { error.textContent = T('Máximo de %d caracteres.', c.largo); return false; }
      if (control.value !== inicial) this.cambiar(c, control.value);
      return true;
    };
    const seguir = paso => { const x = this.#vecino(c, paso); return h('button', { type: 'button', className: 'texto', disabled: !x, onclick: () => { if (aplicar()) { d.cerrar(); this.#ir(x); } } }, T(paso < 0 ? 'Campo anterior' : 'Campo siguiente')); };
    const d = dialogo({ titulo: T('Rellenar formulario'), clase: 'campos', foco: control, botones: [[T('Cancelar'), ''], [T('Aplicar'), 'si', true]],
      cuerpo: [h('p', {}, nombre + (c.marcas & M.OBLIGATORIO ? T(' (obligatorio)') : '')), control, lista && escribe && h('datalist', { id }, c.opciones.map(o => h('option', { value: o }))), muestra,
        c.marcas & M.CALCULADO && h('p', { className: 'suave' }, T('Si cambias este valor, se usará en lugar del cálculo automático.')), error] });
    d.pie.prepend(seguir(-1), seguir(1), h('i', { className: 'hueco' }));
    d.e.querySelector('form').addEventListener('submit', e => { if (!aplicar()) e.preventDefault(); });
    if (c.marcas & M.VARIAS) control.addEventListener('keydown', e => { if (e.key === 'Enter' && (e.ctrlKey || e.metaKey)) { e.preventDefault(); d.pie.querySelector('.principal').click(); } });
  }

  /** En el teléfono, una barra pegada al teclado: lo escrito se va viendo en la página, como en Android. */
  #barra(c) {
    this.cerrarBarra();
    const varias = c.marcas & M.VARIAS, nombre = c.rotulo || c.nombre, t = varias ? h('textarea', { rows: 3 }) : h('input', { autocomplete: 'off', enterKeyHint: this.#vecino(c, 1) ? 'next' : 'done' });
    t.value = this.estado(c).texto; t.ariaLabel = nombre || T('Campo de formulario'); t.placeholder = nombre;
    t.oninput = () => { if (c.largo && [...t.value].length > c.largo) t.value = [...t.value].slice(0, c.largo).join(''); this.cambiar(c, t.value, `campo${c.id}`); };
    const seguir = paso => { const x = this.#vecino(c, paso); if (x) this.#ir(x); else if (paso > 0) this.cerrarBarra(); };
    t.onkeydown = e => { if (e.key === 'Enter' && !varias) { e.preventDefault(); seguir(1); } };
    this.enBarra = h('div', { id: 'editor-campo' }, nombre && h('p', { className: 'suave' }, c.marcas & M.OBLIGATORIO ? T('%s (obligatorio)', nombre) : nombre),
      h('div', { className: 'linea' }, t, boton('subir', T('Campo anterior'), () => seguir(-1)), boton('bajar', T('Campo siguiente'), () => seguir(1)), boton('hecho', T('Hecho'), () => this.cerrarBarra())));
    document.body.append(this.enBarra); document.body.classList.add('escribiendo');
    // El teclado encoge lo que se ve, no la página: la barra le sigue.
    const vv = visualViewport, seguirTeclado = () => { this.enBarra?.style.setProperty('bottom', `${Math.max(0, innerHeight - vv.height - vv.offsetTop)}px`); };
    vv?.addEventListener('resize', seguirTeclado); vv?.addEventListener('scroll', seguirTeclado); seguirTeclado();
    this.alCerrarBarra = () => { vv?.removeEventListener('resize', seguirTeclado); vv?.removeEventListener('scroll', seguirTeclado); };
    t.focus({ preventScroll: true });
    setTimeout(() => this.enBarra && this.ed.visor.vista && this.ed.visor.cambiar(v => v.mostrar(c.pagina, c.caja)), 300);
  }
  cerrarBarra() {
    if (!this.enBarra) return false;
    this.enBarra.remove(); this.enBarra = null; this.alCerrarBarra(); this.ed.clave = null;
    document.body.classList.remove('escribiendo');
    return true;
  }
  #opciones(c) {
    this.cerrarBarra();
    const ahora = this.estado(c).texto, fila = (t, si, al) => h('button', { type: 'button', className: 'opcion', 'aria-pressed': String(si), onclick: () => { d.cerrar(); al(); } }, h('span', {}, t), si && icono('hecho'));
    const d = hoja({ titulo: T('Elige una opción'), cuerpo: [(c.rotulo || c.nombre) && h('h3', {}, c.rotulo || c.nombre), c.marcas & M.EDITABLE && fila(T('Escribir otro valor…'), false, () => this.#barra(c)), ...c.opciones.map(o => fila(o, o === ahora, () => this.cambiar(c, o)))] });
  }
}

/** Reparte el texto en renglones por palabras, y si una no cabe, por letras. */
function partir(s, ancho, medir) {
  const v = [];
  for (const parrafo of s.split('\n')) {
    let linea = '';
    for (const t of parrafo.match(/\s+|\S+/g) ?? ['']) {
      if (medir(linea + t.trimEnd()) <= ancho) { linea += t; continue; }
      if (linea.trim()) { v.push(linea.trimEnd()); linea = ''; }
      let resto = t.trimStart();
      while (medir(resto) > ancho) { let n = resto.length; while (n > 1 && medir(resto.slice(0, n)) > ancho) n--; v.push(resto.slice(0, n)); resto = resto.slice(n); }
      linea = resto;
    }
    v.push(linea.trimEnd());
  }
  return v;
}
