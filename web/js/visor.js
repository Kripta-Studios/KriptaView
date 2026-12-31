// SPDX-License-Identifier: AGPL-3.0-only
// El documento en pantalla. El navegador desplaza (inercia, barra, táctil); kv_vista dice dónde cae cada hoja y el plan
// de teselas, qué lienzos la cubren. Mientras no cambie lo que hay a la vista, desplazarse no toca el DOM.
// Avisa con: cambio, dibujo, atasco, seleccion, elegida (se ha soltado), hoja (hay que vestir una página), toque, libre
// (un toque donde no hay nada), salto (de otra página) y arrastre (de la barra de desplazamiento).
import { Vista, Ajuste, Modo, Tema } from './vista.js';
import { h, svg, limitar } from './base.js';
import { T } from './textos.js';

const ALTO_MAX = 8e6;            // píxeles CSS: Firefox no pasa de unos 17 millones y Chrome, de 33
const TOPE = matchMedia('(pointer: coarse)').matches ? 64 << 20 : 128 << 20;
const PPP = 96 / 72;             // píxeles CSS por punto al 100 %
const LARGA = 450, DOBLE = 280;  // milisegundos

const caja = c => [Math.min(...c.subarray(0, 4)), Math.min(...c.subarray(4)), Math.max(...c.subarray(0, 4)), Math.max(...c.subarray(4))];
export const trazarCuadros = v => v.map(c => `M${c[0]},${c[4]}L${c[1]},${c[5]}L${c[2]},${c[6]}L${c[3]},${c[7]}Z`).join('');

export class Visor extends EventTarget {
  /** @param {HTMLElement} marco el que se desplaza */
  constructor(marco) {
    super();
    this.marco = marco;
    this.fondo = h('div', { className: 'fondo' }); marco.append(this.fondo);
    this.tema = Tema.CLARO; this.disposicion = { modo: Modo.CONTINUO, columnas: 1, portada: true };
    this.margen = { sup: 0, inf: 0 }; this.desfase = 0;
    this.texturas = new Map(); this.libres = []; this.nTextura = 0;
    this.hojas = new Map(); this.porLeer = new Set(); this.textos = new Map(); this.enlaces = new Map();
    this.base = 0; this.velocidad = 0; this.enGesto = false; this.seleccion = null; this.hallazgos = null; this.version = 0;
    /** Quien quiera el puntero antes que la selección: `(evento, lugar, larga)` devuelve { mover, soltar, cancelar } o nada. */
    this.alBajar = () => null;
    this.tiradores = [0, 1].map(k => { const b = h('b', { className: `tirador ${k ? 'fin' : 'inicio'}` }); this.#tirar(b, k); return b; });
    marco.addEventListener('scroll', () => this.#desplazado(), { passive: true });
    marco.addEventListener('wheel', e => this.#rueda(e), { passive: false });
    marco.addEventListener('pointerdown', e => this.#pulsar(e));
    marco.addEventListener('pointermove', e => this.#mover(e));
    for (const t of ['pointerup', 'pointercancel']) marco.addEventListener(t, e => this.#soltar(e));
    marco.addEventListener('click', e => this.#clic(e));
    this.#tactil();
    new ResizeObserver(() => this.#medir()).observe(marco);
  }
  #di(tipo, datos) { const e = Object.assign(new Event(tipo, { cancelable: true }), datos); this.dispatchEvent(e); return e.defaultPrevented; }

  async abrir(motor, estado = {}) {
    this.cerrar();
    const { paginas, tam, sabidos } = motor.info;
    const vista = await Vista.nueva(paginas, tam, sabidos, t => this.#soltarTextura(t), TOPE);
    this.motor = motor; this.vista = vista; this.fallidas = new Map();
    motor.addEventListener('tamanos', e => { if (this.motor !== motor) return; vista.tamanos(e.datos.desde, e.datos.tam, e.datos.desde + e.datos.tam.length / 2); this.#recolocar(); });
    motor.addEventListener('libre', () => this.motor === motor && this.pedir());
    // Han llegado letras que el PDF no lleva dentro: lo dibujado sigue a la vista hasta que sale lo nuevo.
    motor.addEventListener('letras', () => this.motor === motor && this.renovar());
    if (motor.info.sabidos > sabidos) vista.tamanos(0, tam, motor.info.sabidos);   // los que han llegado entre tanto
    Object.assign(this.disposicion, estado.disposicion);
    this.tema = estado.tema ?? this.tema; this.version = 0;
    this.#medir(true);
    const { modo, columnas, portada } = this.disposicion;
    vista.modo(modo, columnas, portada);
    vista.girar(estado.giro ?? 0);
    if (estado.zoom) vista.zoom(estado.zoom, 0, 0); else vista.ajustar(estado.ajuste ?? Ajuste.AUTO);
    if (estado.pagina || estado.y > 0) vista.ir({ pagina: estado.pagina ?? 0, x: NaN, y: estado.y ?? NaN, zoom: 0 });
    this.desfase = -this.margen.sup;
    this.#recolocar(); this.#cuantoAntes();
  }
  cerrar() {
    if (!this.vista) return;
    this.#olvidarTextos();
    this.vista.soltar(); this.motor.cerrar();
    this.vista = this.motor = this.seleccion = this.hallazgos = null; this.arrastra = false; this.volverZoom = 0;
    this.hojas.clear(); this.porLeer.clear(); clearTimeout(this.lectura); this.lectura = 0; this.texturas.clear(); this.libres = [];
    this.fondo.replaceChildren();
  }
  #olvidarTextos() { for (const t of this.textos.values()) t.then(x => x?.soltar()); this.textos.clear(); this.enlaces.clear(); }

  /** Ha cambiado el dibujo (notas de antes) o, con `todo`, también el texto y los enlaces (capas). */
  renovar(todo) {
    if (!this.vista) return;
    this.vista.version(++this.version); this.fallidas.clear();
    if (todo) { this.quitarSeleccion(); this.#olvidarTextos(); for (const p of this.hojas.keys()) this.porLeer.add(p); }
    this.pedir();
  }

  /* ---------- posición ---------- */

  get dpr() { return this.escalaPantalla; }
  #medir(callado) {
    this.escalaPantalla = devicePixelRatio || 1;
    if (!this.vista) return;
    this.vista.ventana(Math.round(this.marco.clientWidth * this.dpr), Math.round(this.marco.clientHeight * this.dpr), PPP * this.dpr);
    if (!callado) this.#recolocar();
  }
  /** Lo que tapan las barras: se puede recorrer ese poco de más por arriba y por abajo. */
  ponerMargen(sup, inf) {
    if (this.margen.sup === sup && this.margen.inf === inf) return;
    this.margen = { sup, inf };
    this.marco.style.paddingTop = `${sup}px`; this.marco.style.paddingBottom = `${inf}px`;
    this.#recolocar();
  }
  /** kv_vista ha cambiado de sitio o de tamaño: que el navegador esté donde ella dice. */
  #recolocar() {
    if (!this.vista) return;
    const p = this.vista.posicion(), l = this.vista.tramo(), r = this.dpr, arriba = l.arriba / r, alto = (l.abajo - l.arriba + this.vista.h) / r;
    const { sup, inf } = this.margen, primera = p.y <= l.arriba + 1, ultima = p.y >= l.abajo - 1;
    this.fondo.style.width = `${Math.max(p.ancho / r, 1)}px`;
    this.fondo.style.height = `${Math.min(alto, ALTO_MAX)}px`;
    if (primera && !this.#arriba && !ultima) this.desfase = -sup;
    this.desfase = limitar(this.desfase, primera ? -sup : 0, ultima ? inf : 0); this.#arriba = primera;
    // El fondo es solo lo que se puede recorrer, y `base` dice dónde empieza. En documentos larguísimos, un tramo de eso.
    const y = p.y / r, sobra = alto - ALTO_MAX;
    this.base = arriba + (sobra > 0 ? limitar(y - arriba - ALTO_MAX / 2, 0, sobra) : 0);
    this.alto = alto;
    this.#puesto = { x: p.x / r, y: y - this.base + sup + this.desfase };
    this.marco.scrollTo({ left: this.#puesto.x, top: this.#puesto.y, behavior: 'instant' });
    this.pedir();
    this.#di('cambio');
  }
  #arriba = true; #puesto; #antes = { y: 0, t: 0 };
  #desplazado() {
    if (!this.vista) return;
    const x = this.marco.scrollLeft, y = this.marco.scrollTop, t = performance.now();
    if (this.#puesto && Math.abs(x - this.#puesto.x) < 1 && Math.abs(y - this.#puesto.y) < 1) { this.#puesto = null; return; }
    this.#puesto = null;
    const dt = t - this.#antes.t, dy = y - this.#antes.y;
    this.velocidad = dt > 0 && dt < 200 ? dy * this.dpr * 1000 / dt : 0;
    this.#antes = { y, t };
    const real = y - this.margen.sup + this.base;
    this.vista.poner(x * this.dpr, real * this.dpr);
    const p = this.vista.posicion(), l = this.vista.tramo();
    this.desfase = real - p.y / this.dpr; this.#arriba = p.y <= l.arriba + 1;
    clearTimeout(this.quieto);
    this.quieto = setTimeout(() => {
      this.velocidad = 0;
      const cerca = this.marco.scrollTop < 1e5 || this.marco.scrollTop > ALTO_MAX - 1e5;
      if (this.alto > ALTO_MAX && cerca) this.#recolocar(); else this.pedir();
    }, 120);
    this.pedir();
    this.#di('cambio', { desplazado: dy });
  }

  /** Aplica un cambio a la vista: `hacer(vista, cx, cy)`, con el centro de la ventana en píxeles. */
  cambiar(hacer) {
    if (!this.vista) return;
    hacer(this.vista, this.vista.w / 2, this.vista.h / 2);
    this.#recolocar();
    this.#cuantoAntes();
  }
  /** Ir a otro sitio del documento pudiendo volver. @param {{pagina:number, x?:number, y?:number, zoom?:number}} d */
  saltar(d) {
    if (!this.vista || !(d.pagina >= 0)) return;
    const de = this.vista.pagina;
    this.cambiar(v => v.ir({ x: NaN, y: NaN, zoom: 0, ...d }));
    if (de !== this.vista.pagina) this.#di('salto', { de });
  }
  girar(n) { this.cambiar(v => v.girar((v.giro + n + 360) % 360)); this.revestir(); }
  disponer(d) { Object.assign(this.disposicion, d); this.cambiar(v => v.modo(this.disposicion.modo, this.disposicion.columnas, this.disposicion.portada)); }
  ponerTema(t) { this.tema = t; this.revestir(); this.pedir(); this.#di('cambio'); }
  desplazar(dx, dy) { this.marco.scrollBy({ left: dx, top: dy, behavior: matchMedia('(prefers-reduced-motion: reduce)').matches ? 'instant' : 'smooth' }); }
  /** Una pantalla menos un poco de contexto; página a página, pasa a la siguiente cuando ya no queda. */
  pantalla(n) {
    if (this.#enBorde(n)) return this.pasar(Math.sign(n));
    this.desplazar(0, n * (this.marco.clientHeight - this.margen.sup - 40));
  }
  #enBorde(n) { const m = this.marco; return this.disposicion.modo === Modo.PAGINA && (n > 0 ? m.scrollTop >= m.scrollHeight - m.clientHeight - 1 : m.scrollTop <= 1); }
  pasar(n) { this.cambiar(v => v.irAPagina(limitar(v.pagina + n * this.disposicion.columnas, 0, v.paginas - 1))); }
  final() { this.cambiar(v => { v.irAPagina(v.paginas - 1); v.poner(v.posicion().x, v.tramo().abajo); }); }

  /* ---------- fotograma ---------- */

  pedir() { this.#fotograma ??= requestAnimationFrame(() => { this.#fotograma = null; this.#pintar(); }); }
  #fotograma;
  /** Sin esperar al fotograma siguiente: así los Workers llegan a tiempo de salir en él. Una vez por fotograma. */
  #cuantoAntes() {
    if (this.#puntual) return;
    this.#puntual = true; requestAnimationFrame(() => { this.#puntual = false; });
    cancelAnimationFrame(this.#fotograma); this.#fotograma = null;
    this.#pintar();
  }
  #puntual = false;

  #pintar() {
    if (!this.vista) return;
    const { hojas, piezas } = this.vista.fotograma(this.velocidad, this.enGesto, this.tema), r = this.dpr, p = this.vista.posicion();
    // De la ventana al fondo: lo que cuenta es dónde está cada hoja en el documento, no el desplazamiento.
    const dx = p.x / r, dy = p.y / r - this.base, vistas = new Set();
    for (const x of hojas) {
      vistas.add(x.pagina);
      const e = this.hojas.get(x.pagina) ?? this.#hoja(x.pagina);
      const sitio = `translate(${x.x / r + dx}px, ${x.y / r + dy}px)`;
      if (e.sitio !== sitio) e.style.transform = e.sitio = sitio;
      if (e.w !== x.w || e.h !== x.h) { e.w = x.w; e.h = x.h; e.style.width = `${x.w / r}px`; e.style.height = `${x.h / r}px`; e.style.setProperty('--pt', `${x.w / r / this.#medidas(x.pagina)[this.vista.giro % 180 ? 1 : 0]}px`); }
      e.x0 = x.x; e.y0 = x.y;
    }
    for (const [n, e] of this.hojas) if (!vistas.has(n) && !e.contains(document.activeElement)) { e.remove(); this.hojas.delete(n); }
    const usadas = new Set();
    piezas.forEach((z, i) => {
      const c = this.texturas.get(z.textura), e = c && this.hojas.get(c.pagina);
      if (!e || usadas.has(c)) return;             // las del mismo lote comparten lienzo y sitio
      usadas.add(c);
      const estilo = `left:${(z.x - e.x0) / r}px;top:${(z.y - e.y0) / r}px;width:${z.w / r}px;height:${z.h / r}px;z-index:${i}`;
      if (c.puesto !== estilo) c.style.cssText = c.puesto = estilo;
      if (c.parentNode !== e.lienzos) e.lienzos.append(c);
    });
    for (const c of this.texturas.values()) if (!usadas.has(c) && c.parentNode) c.remove();
    this.completo = this.vista.completa;
    this.#repartir();
    // El texto lo lee un Worker que también dibuja: después de lo que se ve, o al poco si tarda.
    if (this.completo) this.#leer(); else if (this.porLeer.size) this.lectura ||= setTimeout(() => this.#leer(), 400);
  }
  #leer() {
    clearTimeout(this.lectura); this.lectura = 0;
    for (const p of this.porLeer) if (this.hojas.has(p)) this.#contenido(p, this.hojas.get(p));
    this.porLeer.clear();
  }
  /** Una hoja: las teselas; lo que se mezcla con ellas (resaltados y selección); lo que va encima; lo que se pulsa, y el
   *  texto para el lector de pantalla. Los dos dibujos van en puntos de la página: el zoom no los toca. */
  #hoja(pagina) {
    const e = h('section', { className: 'hoja', 'aria-label': T('Página %d', pagina + 1) });
    const dibujo = clase => { const g = svg('g'); const s = svg('svg', { class: `capa ${clase}`, preserveAspectRatio: 'none', 'aria-hidden': 'true' }, g); return g; };
    e.pagina = pagina; e.lienzos = h('div', { className: 'lienzos' }); e.mezcla = dibujo('mezcla'); e.encima = dibujo('encima');
    e.resaltes = e.mezcla.appendChild(svg('g'));
    for (const c of ['hallazgo', 'actual', 'elegido']) e[c] = e.mezcla.appendChild(svg('path', { class: c }));
    e.marcas = h('div', { className: 'marcas' }); e.lectura = h('div', { className: 'lectura' });
    e.append(e.lienzos, e.mezcla.parentNode, e.encima.parentNode, e.lectura, e.marcas);
    this.fondo.append(e); this.hojas.set(pagina, e);
    this.porLeer.add(pagina);
    this.#orientar(e); this.#di('hoja', { hoja: e, pagina });
    return e;
  }
  #medidas(p) { const t = this.motor.info.tam; return [t[2 * p] || t[0] || 1, t[2 * p + 1] || t[1] || 1]; }
  medidas(p) { return this.#medidas(p); }
  #orientar(e) {
    const [w, a] = this.#medidas(e.pagina), g = this.vista.giro;
    for (const c of [e.mezcla, e.encima]) {
      c.parentNode.setAttribute('viewBox', g % 180 ? `0 0 ${a} ${w}` : `0 0 ${w} ${a}`);
      c.setAttribute('transform', { 0: '', 90: `matrix(0 1 -1 0 ${a} 0)`, 180: `matrix(-1 0 0 -1 ${w} ${a})`, 270: `matrix(0 -1 1 0 0 ${w})` }[g]);
    }
  }

  /** Da trabajo a los Workers libres, un lote a cada uno (y deja su parte a los que están al abrirse): así lo que ya no se ve
   *  ni siquiera llega a pedirse. */
  #repartir() {
    for (let libres; (libres = this.motor.libres) > 0;) {
      const e = this.vista.lote(libres + this.motor.porAbrir);
      if (typeof e === 'number') { clearTimeout(this.espera); if (e) this.espera = setTimeout(() => this.pedir(), e); return; }
      const { ids, pintar } = e, vista = this.vista;
      // Los campos sin aspecto los escribe formularios.js encima; en las miniaturas, el motor.
      this.motor.pintar({ ...pintar, sinValores: pintar.ancho > 300 }).then(imagen => {
        if (this.vista !== vista) return imagen.close();
        this.#guardar(ids, pintar, imagen);
        this.#di('dibujo');
      }).catch(() => {
        if (this.vista !== vista) return;
        // A la segunda se deja la página en blanco: si se volviera a encargar, tiraría un Worker tras otro.
        const veces = (this.fallidas.get(pintar.pagina) ?? 0) + 1;
        this.fallidas.set(pintar.pagina, veces);
        if (veces < 2) for (const id of ids) vista.entregar(id, 0, 0);
        else { this.#guardar(ids, pintar, null); this.#di('atasco'); }
        this.pedir();
      });
    }
  }
  /** Un lienzo para todo el lote, que recibe la imagen sin copiarla. Se suelta cuando no le queda ninguna tesela. */
  #guardar(ids, { pagina, w, h: alto }, imagen) {
    const c = this.libres.pop() ?? document.createElement('canvas'), t = ++this.nTextura;
    c.width = w; c.height = alto; c.pagina = pagina; c.puesto = ''; c.teselas = ids.length;
    c.getContext('bitmaprenderer').transferFromImageBitmap(imagen);
    this.texturas.set(t, c);
    let nuevo = false;
    for (const id of ids) nuevo = this.vista.entregar(id, t, Math.ceil(w * alto * 4 / ids.length)) || nuevo;
    if (nuevo) this.pedir();
    this.#repartir();                              // sin esperar al fotograma: el que ha acabado sigue con lo que quede
  }
  #soltarTextura(t) {
    const c = this.texturas.get(t);
    if (!c || --c.teselas > 0) return;
    c.remove(); this.texturas.delete(t);
    c.width = c.height = 0;                        // devuelve la memoria ya, sin esperar al recolector
    if (this.libres.length < 16) this.libres.push(c);
  }

  /* ---------- texto, enlaces y marcas ---------- */

  /** @returns {Promise<import('./vista.js').Texto>} */
  texto(pagina) {
    let t = this.textos.get(pagina);
    if (!t) {
      const vista = this.vista, version = this.version;
      t = this.motor.leer('texto', { pagina }).then(r => this.vista === vista && this.version === version ? vista.texto(r) : null, () => { if (this.vista === vista) this.textos.delete(pagina); return null; });
      this.textos.set(pagina, t);
      if (this.textos.size > 40) {                 // las más antiguas que no estén a la vista
        for (const [p, x] of this.textos) if (!this.hojas.has(p) && p !== pagina && !this.seleccion) { this.textos.delete(p); x.then(y => y?.soltar()); break; }
      }
    }
    return t;
  }
  async #contenido(pagina, e) {
    const vista = this.vista, version = this.version;
    const [t, enlaces] = await Promise.all([this.texto(pagina), this.motor.leer('enlaces', { pagina }).then(r => r.lista, () => [])]);
    if (this.vista !== vista || this.version !== version || this.hojas.get(pagina) !== e) return;
    e.texto = t; e.leida = true;
    e.lectura.textContent = t?.texto() ?? '';      // para el lector de pantalla
    this.enlaces.set(pagina, enlaces);
    this.#vestir(e);
  }
  /** Coloca un elemento sobre una caja de la página, en porcentaje de la hoja: el zoom no obliga a recalcularlo. */
  colocar(e, pagina, [x0, y0, x1, y1]) {
    const [w, a] = this.#medidas(pagina), g = this.vista.giro;
    const [l, t, r, b] = { 0: [x0 / w, y0 / a, x1 / w, y1 / a], 90: [1 - y1 / a, x0 / w, 1 - y0 / a, x1 / w], 180: [1 - x1 / w, 1 - y1 / a, 1 - x0 / w, 1 - y0 / a], 270: [y0 / a, 1 - x1 / w, y1 / a, 1 - x0 / w] }[g];
    Object.assign(e.style, { left: `${l * 100}%`, top: `${t * 100}%`, width: `${(r - l) * 100}%`, height: `${(b - t) * 100}%` });
    return e;
  }
  /** Enlaces, y que los demás pongan lo suyo: solo al llegar el contenido, girar o cambiar de colores. */
  #vestir(e) {
    this.#orientar(e);
    e.marcas.replaceChildren(...(this.enlaces.get(e.pagina) ?? []).map(l => {
      const c = l.caja.x0 === undefined ? l.caja : [l.caja.x0, l.caja.y0, l.caja.x1, l.caja.y1];
      const a = this.colocar(h('a', { className: c[3] - c[1] > 40 ? 'enlace' : 'enlace raya' }), e.pagina, c);
      a.href = l.uri ?? `#page=${l.destino.pagina + 1}`; a.title = l.uri ?? T('Ir a la página %d', l.destino.pagina + 1);
      a.setAttribute('aria-label', l.uri ? T('Enlace · %s', l.uri) : T('Enlace · Ir a la página %d', l.destino.pagina + 1));
      a.onclick = x => { x.preventDefault(); if (x.detail && this.movido) return; if (l.uri) this.#di('enlace', { uri: l.uri }); else this.saltar(l.destino); };
      a.draggable = false;
      return a;
    }));
    this.#di('hoja', { hoja: e, pagina: e.pagina });
    this.#marcas(e);
  }
  revestir() { for (const e of this.hojas.values()) this.#vestir(e); }
  #marcas(e) {
    const camino = (desde, hasta) => trazarCuadros(e.texto?.cajas(desde, hasta) ?? []), a = this.hallazgos?.actual;
    e.hallazgo.setAttribute('d', (this.hallazgos?.porPagina.get(e.pagina) ?? []).filter(x => x !== a).map(x => camino(x.desde, x.hasta)).join(''));
    e.actual.setAttribute('d', a?.pagina === e.pagina ? camino(a.desde, a.hasta) : '');
    const s = this.tramo(), p = e.pagina, si = s && p >= s[0].pagina && p <= s[1].pagina && e.texto;
    e.elegido.setAttribute('d', si ? camino(p === s[0].pagina ? s[0].i : 0, p === s[1].pagina ? s[1].i : e.texto.n) : '');
    this.tiradores.forEach((b, k) => {             // siempre los mismos dos: si se quitan a medio arrastrar, se pierde el dedo
      const l = this.conDedo && si ? s[k] : null, c = l?.pagina === p && e.texto.cajas(k ? l.i - 1 : l.i, k ? l.i : l.i + 1)[0];
      if (!c) { if (b.parentNode === e.marcas && !(s && this.conDedo && s[k].pagina === p)) b.remove(); return; }
      const [x0, y0, x1, y1] = caja(c);
      this.colocar(b, p, [k ? x1 : x0, y0, k ? x1 : x0, y1]);
      if (b.parentNode !== e.marcas) e.marcas.append(b);
    });
  }
  repasarMarcas() { for (const e of this.hojas.values()) this.#marcas(e); }

  /* ---------- selección ---------- */

  /** Los dos extremos en orden, o null si no hay nada elegido. */
  tramo() {
    const s = this.seleccion;
    if (!s) return null;
    const { a, b } = s, orden = a.pagina - b.pagina || a.i - b.i;
    return orden === 0 ? null : orden < 0 ? [a, b] : [b, a];
  }
  /** El punto de la página que hay bajo el puntero. */
  lugar({ clientX, clientY }) { const c = this.marco.getBoundingClientRect(); return this.vista.aPagina((clientX - c.left) * this.dpr, (clientY - c.top + this.desfase) * this.dpr); }
  elegir(a, b, dedo = this.conDedo) { this.conDedo = dedo; this.seleccion = a && { a, b }; this.repasarMarcas(); this.#di('seleccion'); }
  /** Dónde queda en la ventana lo que se ve de la selección. */
  cajaSeleccion() {
    const v = [...this.hojas.values()].map(e => e.elegido).filter(e => e.getAttribute('d')).map(e => e.getBoundingClientRect());
    const c = this.marco.getBoundingClientRect(), r = { top: Math.max(c.top, Math.min(...v.map(x => x.top))), bottom: Math.min(c.bottom, Math.max(...v.map(x => x.bottom))), left: Math.min(...v.map(x => x.left)), right: Math.max(...v.map(x => x.right)) };
    return v.length && r.bottom > r.top ? r : null;
  }
  #gesto; #clics;
  async #pulsar(e) {
    if (!this.vista || this.#gesto || (e.button !== 0 && e.button !== 5) || e.target.closest('button, .tirador')) return;
    this.tactil = e.pointerType === 'touch';
    const c = this.marco.getBoundingClientRect();
    if (e.clientX - c.left > this.marco.clientWidth) { this.#di('arrastre', { si: true }); addEventListener('pointerup', () => this.#di('arrastre', { si: false }), { once: true }); return; }
    this.marco.focus({ preventScroll: true });
    this.movido = false; this.desde = { x: e.clientX, y: e.clientY };
    const l = this.lugar(e), g = this.alBajar(e, l, false);
    if (g) { this.#gesto = g; this.marco.setPointerCapture(e.pointerId); return; }
    if (this.tactil) return;
    // Los eventos de puntero no traen el número de clics.
    const k = this.#clics, ahora = performance.now(), seguido = k && ahora - k.t < 450 && Math.hypot(e.clientX - k.x, e.clientY - k.y) < 5;
    const veces = seguido ? k.veces % 3 + 1 : 1;
    this.#clics = { t: ahora, x: e.clientX, y: e.clientY, veces };
    const vista = this.vista, t = await this.texto(l.pagina);
    if (!t || this.vista !== vista) return;
    this.arrastra = false;
    if (veces >= 2) {                              // doble clic, la palabra; triple, la línea
      const i = t.carEnPunto(l.x, l.y, 4);
      if (i < 0) return;
      const [d, a] = veces === 2 ? t.palabra(i) : t.linea(i);
      this.elegir({ pagina: l.pagina, i: d }, { pagina: l.pagina, i: a }, false);
      if (!this.desde) this.#di('elegida');
      return;
    }
    const i = t.enPunto(l.x, l.y, l.dentro ? 24 : -1), aqui = { pagina: l.pagina, i };
    if (e.shiftKey && this.seleccion && i >= 0) return this.elegir(this.seleccion.a, aqui, false);
    this.habia = !!this.tramo();
    this.arrastra = i >= 0 && !!this.desde;        // puede haber soltado mientras llegaba el texto
    this.elegir(i < 0 ? null : aqui, aqui, false);
  }
  async #mover(e) {
    if (!this.vista) return;
    if (this.desde && Math.hypot(e.clientX - this.desde.x, e.clientY - this.desde.y) > 5) this.movido = true;
    const l = this.lugar(e);
    if (this.#gesto) { for (const x of e.getCoalescedEvents?.() ?? []) this.#gesto.mover(this.lugar(x), x); if (!e.getCoalescedEvents?.().length) this.#gesto.mover(l, e); return; }
    if (e.pointerType === 'touch') return;
    if (!(e.buttons & 1)) this.arrastra = false;
    const t = this.hojas.get(l.pagina)?.texto;
    if (!this.arrastra) {
      this.marco.classList.toggle('sobre-texto', !!t && l.dentro && t.carEnPunto(l.x, l.y, 2) >= 0);
      this.#di('sobre', { lugar: l });
      return;
    }
    // Al bajar no: el clic en un enlace dejaría de ser suyo.
    if (this.movido && !this.marco.hasPointerCapture(e.pointerId)) this.marco.setPointerCapture(e.pointerId);
    this.#empujar(e.clientY);
    const i = t?.enPunto(l.x, l.y, -1) ?? -1;
    if (i >= 0 && this.seleccion) this.elegir(this.seleccion.a, { pagina: l.pagina, i }, false);
  }
  /** Al arrastrar hasta el borde, el documento sigue. */
  #empujar(y) { const c = this.marco.getBoundingClientRect(), fuera = Math.min(y - c.top - 8, 0) + Math.max(y - c.bottom + 8, 0); if (fuera) this.marco.scrollBy(0, fuera / 3); }
  #soltar(e) {
    const g = this.#gesto; this.#gesto = null; this.desde = null;
    if (g) { if (e.type === 'pointerup') g.soltar?.(this.lugar(e), e); else g.cancelar?.(); return; }
    if (this.arrastra || this.#clics?.veces > 1) { this.arrastra = false; if (this.tramo() && !this.tactil) this.#di('elegida'); }
  }
  get ocupado() { return !!this.#gesto; }
  cancelarGesto() { const g = this.#gesto; this.#gesto = null; g?.cancelar?.(); return !!g; }
  #clic(e) {
    if (!this.vista || this.movido || e.target.closest('a, button, .tirador') || this.trasLarga) { this.trasLarga = false; return; }
    if (this.tramo()) { if (this.tactil) { const l = this.lugar(e), s = this.tramo(), i = this.hojas.get(l.pagina)?.texto?.carEnPunto(l.x, l.y, 4) ?? -1, k = (a, b) => a.pagina - b.pagina || a.i - b.i; if (i >= 0 && k({ pagina: l.pagina, i }, s[0]) >= 0 && k({ pagina: l.pagina, i }, s[1]) < 0) this.#di('elegida'); else this.quitarSeleccion(); } return; }
    if (!this.tactil && (this.habia || this.#clics?.veces > 1)) return;
    if (this.#di('toque', { lugar: this.lugar(e), tactil: this.tactil, x: e.clientX, y: e.clientY }) || !this.tactil) return;
    clearTimeout(this.unToque); this.unToque = setTimeout(() => this.#di('libre'), DOBLE);
  }
  /** Todo lo de un documento, o solo una página. */
  async elegirTodo(p) {
    const a = p ?? 0, u = p ?? this.vista.paginas - 1, vista = this.vista, t = await this.texto(u);
    if (this.vista !== vista) return;
    this.elegir({ pagina: a, i: 0 }, { pagina: u, i: t?.n ?? 0 });
    this.#di('elegida');
  }
  quitarSeleccion() { const habia = !!this.tramo(); if (this.seleccion) this.elegir(null); return habia; }
  get haySeleccion() { return !!this.tramo(); }
  /** Lo elegido, página a página: `hacer(texto, desde, hasta, pagina)`. */
  async porPaginas(hacer) {
    const s = this.tramo(), v = [];
    for (let p = s?.[0].pagina; s && p <= s[1].pagina; p++) {
      const t = await this.texto(p);
      if (t) v.push(hacer(t, p === s[0].pagina ? s[0].i : 0, p === s[1].pagina ? s[1].i : t.n, p));
    }
    return v;
  }
  async textoElegido() { return (await this.porPaginas((t, a, b) => t.texto(a, b))).join('\n'); }

  /* ---------- zoom con rueda y dedos ---------- */

  #enMarcha(hacer) {
    this.enGesto = true;
    hacer();
    this.#recolocar();
    clearTimeout(this.finGesto);
    this.finGesto = setTimeout(() => { this.enGesto = false; this.pedir(); }, 180);
  }
  #ultimaRueda = -1e9;
  #rueda(e) {
    if (!this.vista) return;
    if (!(e.ctrlKey || e.metaKey)) {               // página a página, en el borde pasa de hoja; una sola por gesto
      const seguido = e.timeStamp - this.#ultimaRueda < 200; this.#ultimaRueda = e.timeStamp;
      if (!seguido && e.deltaY && this.#enBorde(e.deltaY)) { e.preventDefault(); this.pasar(Math.sign(e.deltaY)); if (e.deltaY < 0) this.cambiar(v => v.poner(v.posicion().x, v.tramo().abajo)); }
      return;
    }
    e.preventDefault();
    const c = this.marco.getBoundingClientRect(), paso = e.deltaMode ? e.deltaY * 16 : e.deltaY;
    const factor = Math.exp(-limitar(paso, -60, 60) * 0.008);
    this.#enMarcha(() => this.vista.zoom(this.vista.escala * factor, (e.clientX - c.left) * this.dpr, (e.clientY - c.top + this.desfase) * this.dpr));
  }
  #tactil() {
    let antes = null, toque = 0, larga = 0, de = null;
    const m = this.marco, dos = e => { const [a, b] = e.touches, c = m.getBoundingClientRect(); return { d: Math.hypot(a.clientX - b.clientX, a.clientY - b.clientY), x: (a.clientX + b.clientX) / 2 - c.left, y: (a.clientY + b.clientY) / 2 - c.top }; };
    m.addEventListener('touchstart', e => {
      clearTimeout(larga); antes = e.touches.length === 2 ? dos(e) : null;
      if (antes) { this.cancelarGesto(); this.porDedo = null; this.movido = true; return; }
      de = e.touches[0]; this.porDedo = null;
      if (!this.#gesto && !e.target.closest?.('.tirador')) larga = setTimeout(() => this.#pulsacionLarga(de), LARGA);
    }, { passive: true });
    m.addEventListener('touchmove', e => {
      const t = e.touches[0];
      if (de && Math.hypot(t.clientX - de.clientX, t.clientY - de.clientY) > 10) clearTimeout(larga);
      if (this.porDedo) { e.preventDefault(); this.porDedo.mover(this.lugar(t), t); this.#empujar(t.clientY); return; }
      if (e.touches.length !== 2 || !antes || !this.vista) return;
      e.preventDefault();
      const n = dos(e), a = antes; antes = n;
      this.#enMarcha(() => { this.vista.zoom(this.vista.escala * n.d / a.d, n.x * this.dpr, (n.y + this.desfase) * this.dpr); const p = this.vista.posicion(); this.vista.poner(p.x - (n.x - a.x) * this.dpr, p.y - (n.y - a.y) * this.dpr); });
    }, { passive: false });
    const fin = e => {
      clearTimeout(larga);
      if (this.porDedo) { const g = this.porDedo; this.porDedo = null; if (e.cancelable) e.preventDefault(); if (e.type === 'touchend') g.soltar(this.lugar(e.changedTouches[0]), e.changedTouches[0]); else g.cancelar?.(); return; }
      if (e.type === 'touchcancel' || e.touches.length || antes || !this.vista || this.movido || e.target.closest?.('a, button')) return;
      const t = performance.now(), doble = t - toque < DOBLE; toque = doble ? 0 : t;
      if (!doble || this.sinDoble) return;
      e.preventDefault(); clearTimeout(this.unToque);
      this.zoomInteligente(this.lugar(e.changedTouches[0]), e.changedTouches[0]);
    };
    m.addEventListener('touchend', fin); m.addEventListener('touchcancel', fin);
    m.addEventListener('contextmenu', e => { if (this.tactil) e.preventDefault(); });
  }
  /** Dedo quieto: coge lo que haya debajo o elige la palabra, y se puede seguir sin levantarlo. */
  async #pulsacionLarga(t) {
    if (!this.vista || this.movido) return;
    const l = this.lugar(t), g = this.alBajar(t, l, true);
    this.trasLarga = true; setTimeout(() => { this.trasLarga = false; }, 700);
    if (g) { this.cancelarGesto(); navigator.vibrate?.(10); this.porDedo = g; return; }
    if (this.#gesto) return;
    const x = await this.texto(l.pagina), i = x?.carEnPunto(l.x, l.y, 12) ?? -1;
    if (i < 0) return;
    navigator.vibrate?.(10);
    const [d, a] = x.palabra(i), pagina = l.pagina;
    this.elegir({ pagina, i: d }, { pagina, i: a }, true);
    this.porDedo = {
      mover: n => {
        const j = this.hojas.get(n.pagina)?.texto?.enPunto(n.x, n.y, -1) ?? -1;
        if (j < 0) return;
        const antes = n.pagina < pagina || n.pagina === pagina && j < d;
        this.elegir({ pagina, i: antes ? a : d }, { pagina: n.pagina, i: antes || n.pagina !== pagina ? j : Math.max(j, a) }, true);
      },
      soltar: () => this.tramo() && this.#di('elegida'), cancelar: () => this.tramo() && this.#di('elegida'),
    };
  }
  /** Los círculos de los extremos: el dedo tapa lo que señala, así que se apunta un poco más arriba. */
  #tirar(b, k) {
    b.addEventListener('pointerdown', e => {
      if (!this.tramo()) return;
      e.preventDefault(); e.stopPropagation();
      const fijo = this.tramo()[1 - k], r = b.getBoundingClientRect(), dx = r.left - e.clientX, dy = (r.top + r.bottom) / 2 - e.clientY;
      const mover = x => {
        const l = this.lugar({ clientX: x.clientX + dx, clientY: x.clientY + dy }), i = this.hojas.get(l.pagina)?.texto?.enPunto(l.x, l.y, -1) ?? -1;
        this.#empujar(x.clientY);
        if (i >= 0 && (l.pagina !== fijo.pagina || i !== fijo.i)) this.elegir(fijo, { pagina: l.pagina, i }, true);
      };
      const fin = () => { removeEventListener('pointermove', mover); removeEventListener('pointerup', fin); removeEventListener('pointercancel', fin); this.#di('elegida'); };
      addEventListener('pointermove', mover); addEventListener('pointerup', fin); addEventListener('pointercancel', fin);
      this.#di('seleccion');
    });
  }
  /** Doble toque: al bloque de debajo, y otra vez para volver. */
  async zoomInteligente(l, { clientX, clientY }) {
    const c = this.marco.getBoundingClientRect(), x = (clientX - c.left) * this.dpr, y = (clientY - c.top + this.desfase) * this.dpr;
    if (this.volverZoom) { const z = this.volverZoom; this.volverZoom = 0; return this.cambiar(v => v.zoom(z, x, y)); }
    const b = (await this.texto(l.pagina))?.bloque(l.x, l.y);
    if (!this.vista) return;
    this.volverZoom = this.vista.escala;
    this.cambiar(v => b ? v.encuadrar(l.pagina, b, x, y) : v.zoom(v.escala * 2, x, y));
  }

  /** Para volver a abrirlo como estaba. */
  estado() {
    const v = this.vista, p = v.aPagina(v.w / 2, 0);
    return { pagina: v.pagina, y: p.pagina === v.pagina && p.y > 0 ? p.y : NaN, zoom: v.ajuste === Ajuste.LIBRE ? v.escala : 0, ajuste: v.ajuste, giro: v.giro, disposicion: { ...this.disposicion } };
  }
}
