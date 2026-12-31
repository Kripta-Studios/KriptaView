// SPDX-License-Identifier: AGPL-3.0-only
// El documento en pantalla. El navegador desplaza (inercia, barra, táctil); kv_vista dice dónde cae cada hoja y el plan
// de teselas, qué lienzos la cubren. Mientras no cambie lo que hay a la vista, desplazarse no toca el DOM.
import { Vista, Ajuste, Modo, Tema } from './vista.js';

const ALTO_MAX = 8e6;            // píxeles CSS: Firefox no pasa de unos 17 millones y Chrome, de 33
const TOPE = matchMedia('(pointer: coarse)').matches ? 64 << 20 : 128 << 20;
const PPP = 96 / 72;             // píxeles CSS por punto al 100 %

const crear = (tipo, clase, padre) => { const e = document.createElement(tipo); e.className = clase; padre?.append(e); return e; };

export class Visor extends EventTarget {
  /** @param {HTMLElement} marco el que se desplaza */
  constructor(marco) {
    super();
    this.marco = marco;
    this.fondo = crear('div', 'fondo', marco);
    this.tema = Tema.CLARO; this.disposicion = { modo: Modo.CONTINUO, columnas: 1, portada: false };
    this.texturas = new Map(); this.libres = []; this.nTextura = 0;
    this.hojas = new Map(); this.porLeer = new Set(); this.textos = new Map(); this.enlaces = new Map();
    this.base = 0; this.velocidad = 0; this.enGesto = false; this.seleccion = null; this.hallazgos = null;
    marco.addEventListener('scroll', () => this.#desplazado(), { passive: true });
    marco.addEventListener('wheel', e => this.#rueda(e), { passive: false });
    marco.addEventListener('pointerdown', e => this.#pulsar(e));
    marco.addEventListener('pointermove', e => this.#mover(e));
    marco.addEventListener('dblclick', e => e.preventDefault());
    this.#tactil();
    new ResizeObserver(() => this.#medir()).observe(marco);
  }

  async abrir(motor, estado = {}) {
    this.cerrar();
    const { paginas, tam, sabidos } = motor.info;
    const vista = await Vista.nueva(paginas, tam, sabidos, t => this.#soltarTextura(t), TOPE);
    this.motor = motor; this.vista = vista; this.fallidas = new Map();
    motor.addEventListener('tamanos', e => { this.vista.tamanos(e.datos.desde, e.datos.tam, e.datos.desde + e.datos.tam.length / 2); this.#recolocar(); });
    motor.addEventListener('libre', () => this.pedir());
    if (motor.info.sabidos > sabidos) vista.tamanos(0, tam, motor.info.sabidos);   // los que han llegado entre tanto
    Object.assign(this.disposicion, estado.disposicion);
    this.tema = estado.tema ?? this.tema;
    this.#medir(true);
    const { modo, columnas, portada } = this.disposicion;
    vista.modo(modo, columnas, portada);
    vista.girar(estado.giro ?? 0);
    if (estado.zoom) vista.zoom(estado.zoom, 0, 0); else vista.ajustar(estado.ajuste ?? Ajuste.AUTO);
    if (estado.pagina) vista.ir({ pagina: estado.pagina, x: NaN, y: estado.y ?? NaN, zoom: 0 });
    this.#recolocar(); this.#cuantoAntes();
  }
  cerrar() {
    if (!this.vista) return;
    for (const t of this.textos.values()) t.then(x => x?.soltar());
    this.vista.soltar(); this.motor.cerrar();
    this.vista = this.motor = this.seleccion = this.hallazgos = null; this.arrastra = false;
    this.hojas.clear(); this.porLeer.clear(); clearTimeout(this.lectura); this.lectura = 0; this.textos.clear(); this.enlaces.clear(); this.texturas.clear(); this.libres = [];
    this.fondo.replaceChildren();
  }

  /* ---------- posición ---------- */

  get dpr() { return this.escalaPantalla; }
  #medir(callado) {
    this.escalaPantalla = devicePixelRatio || 1;
    if (!this.vista) return;
    this.vista.ventana(Math.round(this.marco.clientWidth * this.dpr), Math.round(this.marco.clientHeight * this.dpr), PPP * this.dpr);
    if (!callado) this.#recolocar();
  }
  /** kv_vista ha cambiado de sitio o de tamaño: que el navegador esté donde ella dice. */
  #recolocar() {
    if (!this.vista) return;
    const p = this.vista.posicion(), l = this.vista.tramo(), r = this.dpr, arriba = l.arriba / r, alto = (l.abajo - l.arriba + this.vista.h) / r;
    this.fondo.style.width = `${Math.max(p.ancho / r, 1)}px`;
    this.fondo.style.height = `${Math.min(alto, ALTO_MAX)}px`;
    // El fondo es solo lo que se puede recorrer, y `base` dice dónde empieza. En documentos larguísimos, un tramo de eso.
    const y = p.y / r, sobra = alto - ALTO_MAX;
    this.base = arriba + (sobra > 0 ? Math.min(Math.max(y - arriba - ALTO_MAX / 2, 0), sobra) : 0);
    this.alto = alto;
    this.#puesto = { x: p.x / r, y: y - this.base };
    this.marco.scrollTo({ left: this.#puesto.x, top: this.#puesto.y, behavior: 'instant' });
    this.pedir();
    this.dispatchEvent(new Event('cambio'));
  }
  #puesto; #antes = { y: 0, t: 0 };
  #desplazado() {
    if (!this.vista) return;
    const x = this.marco.scrollLeft, y = this.marco.scrollTop, t = performance.now();
    if (this.#puesto && Math.abs(x - this.#puesto.x) < 1 && Math.abs(y - this.#puesto.y) < 1) { this.#puesto = null; return; }
    this.#puesto = null;
    const dt = t - this.#antes.t;
    this.velocidad = dt > 0 && dt < 200 ? (y - this.#antes.y) * this.dpr * 1000 / dt : 0;
    this.#antes = { y, t };
    this.vista.poner(x * this.dpr, (y + this.base) * this.dpr);
    clearTimeout(this.quieto);
    this.quieto = setTimeout(() => {
      this.velocidad = 0;
      const cerca = this.marco.scrollTop < 1e5 || this.marco.scrollTop > ALTO_MAX - 1e5;
      if (this.alto > ALTO_MAX && cerca) this.#recolocar(); else this.pedir();
    }, 120);
    this.pedir();
    this.dispatchEvent(new Event('cambio'));
  }

  /** Aplica un cambio a la vista: `hacer(vista, cx, cy)`, con el centro de la ventana en píxeles. */
  cambiar(hacer) {
    if (!this.vista) return;
    hacer(this.vista, this.vista.w / 2, this.vista.h / 2);
    this.#recolocar();
    this.#cuantoAntes();
  }
  disponer(d) { Object.assign(this.disposicion, d); this.cambiar(v => v.modo(this.disposicion.modo, this.disposicion.columnas, this.disposicion.portada)); }
  ponerTema(t) { this.tema = t; this.pedir(); this.dispatchEvent(new Event('cambio')); }
  desplazar(dx, dy) { this.marco.scrollBy({ left: dx, top: dy, behavior: 'smooth' }); }
  /** Una pantalla menos un poco de contexto; página a página, pasa a la siguiente cuando ya no queda. */
  pantalla(n) {
    if (this.#enBorde(n)) return this.pasar(Math.sign(n));
    this.desplazar(0, n * (this.marco.clientHeight - 40));
  }
  #enBorde(n) { const m = this.marco; return this.disposicion.modo === Modo.PAGINA && (n > 0 ? m.scrollTop >= m.scrollHeight - m.clientHeight - 1 : m.scrollTop <= 1); }
  pasar(n) { this.cambiar(v => v.irAPagina(Math.min(Math.max(v.pagina + n * this.disposicion.columnas, 0), v.paginas - 1))); }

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
    for (const h of hojas) {
      vistas.add(h.pagina);
      const e = this.hojas.get(h.pagina) ?? this.#hoja(h.pagina);
      const clave = `translate(${h.x / r + dx}px, ${h.y / r + dy}px)`;
      if (e.sitio !== clave) e.style.transform = e.sitio = clave;
      if (e.w !== h.w || e.h !== h.h) { e.w = h.w; e.h = h.h; e.style.width = `${h.w / r}px`; e.style.height = `${h.h / r}px`; this.#marcas(h.pagina); }
      e.x0 = h.x; e.y0 = h.y;
    }
    for (const [n, e] of this.hojas) if (!vistas.has(n)) { e.remove(); this.hojas.delete(n); }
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
  #hoja(pagina) {
    const e = crear('section', 'hoja', this.fondo);
    e.setAttribute('aria-label', `${pagina + 1}`);
    e.lienzos = crear('div', 'lienzos', e); e.marcas = crear('div', 'marcas', e); e.lectura = crear('div', 'lectura', e);
    this.hojas.set(pagina, e);
    this.porLeer.add(pagina);
    return e;
  }

  /** Da trabajo a los Workers libres, un lote a cada uno (y deja su parte a los que están al abrirse): así lo que ya no se ve
   *  ni siquiera llega a pedirse. */
  #repartir() {
    for (let libres; (libres = this.motor.libres) > 0;) {
      const e = this.vista.lote(libres + this.motor.porAbrir);
      if (typeof e === 'number') { clearTimeout(this.espera); if (e) this.espera = setTimeout(() => this.pedir(), e); return; }
      const { ids, pintar } = e, vista = this.vista;
      this.motor.pintar(pintar).then(imagen => {
        if (this.vista !== vista) return imagen.close();
        this.#guardar(ids, pintar, imagen);
        this.dispatchEvent(new Event('dibujo'));
      }).catch(() => {
        if (this.vista !== vista) return;
        // A la segunda se deja la página en blanco: si se volviera a encargar, tiraría un Worker tras otro.
        const veces = (this.fallidas.get(pintar.pagina) ?? 0) + 1;
        this.fallidas.set(pintar.pagina, veces);
        if (veces < 2) for (const id of ids) vista.entregar(id, 0, 0);
        else { this.#guardar(ids, pintar, null); this.dispatchEvent(new Event('atasco')); }
        this.pedir();
      });
    }
  }
  /** Un lienzo para todo el lote, que recibe la imagen sin copiarla. Se suelta cuando no le queda ninguna tesela. */
  #guardar(ids, { pagina, w, h }, imagen) {
    const c = this.libres.pop() ?? document.createElement('canvas'), t = ++this.nTextura;
    c.width = w; c.height = h; c.pagina = pagina; c.puesto = ''; c.teselas = ids.length;
    c.getContext('bitmaprenderer').transferFromImageBitmap(imagen);
    this.texturas.set(t, c);
    let nuevo = false;
    for (const id of ids) nuevo = this.vista.entregar(id, t, Math.ceil(w * h * 4 / ids.length)) || nuevo;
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
      const vista = this.vista;
      t = this.motor.leer('texto', { pagina }).then(r => this.vista === vista ? vista.texto(r) : null, () => { if (this.vista === vista) this.textos.delete(pagina); return null; });
      this.textos.set(pagina, t);
      if (this.textos.size > 40) {                 // las más antiguas que no estén a la vista
        for (const [p, x] of this.textos) if (!this.hojas.has(p) && p !== pagina && !this.seleccion) { this.textos.delete(p); x.then(y => y?.soltar()); break; }
      }
    }
    return t;
  }
  async #contenido(pagina, e) {
    const vista = this.vista;
    const [t, enlaces] = await Promise.all([this.texto(pagina), this.motor.leer('enlaces', { pagina }).then(r => r.lista, () => [])]);
    if (this.vista !== vista || this.hojas.get(pagina) !== e) return;
    e.texto = t;
    e.lectura.textContent = t?.texto() ?? '';      // para el lector de pantalla
    this.enlaces.set(pagina, enlaces);
    this.#marcas(pagina);
  }
  /** La caja en porcentaje de la hoja: el zoom no obliga a recalcularla. */
  #poner(e, pagina, clase, x0, y0, x1, y1) {
    const h = this.hojas.get(pagina), [ax, ay] = this.vista.aPantalla(pagina, x0, y0), [bx, by] = this.vista.aPantalla(pagina, x1, y1);
    const [ox, oy] = this.#esquina(pagina);
    e.className = clase;
    Object.assign(e.style, { left: `${(Math.min(ax, bx) - ox) / h.w * 100}%`, top: `${(Math.min(ay, by) - oy) / h.h * 100}%`,
      width: `${Math.abs(bx - ax) / h.w * 100}%`, height: `${Math.abs(by - ay) / h.h * 100}%` });
    return e;
  }
  #esquina(pagina) {                               // la de arriba a la izquierda de la hoja, girada o no
    const [w, h] = [0, 1].map(i => this.motor.info.tam[2 * pagina + i] || 1);
    const a = this.vista.aPantalla(pagina, 0, 0), b = this.vista.aPantalla(pagina, w, h);
    return [Math.min(a[0], b[0]), Math.min(a[1], b[1])];
  }
  #marcas(pagina) {
    const e = this.hojas.get(pagina);
    if (!e?.w) return;
    const nuevas = [];
    const cuadros = (clase, desde, hasta) => {
      for (const c of e.texto?.cajas(desde, hasta) ?? [])
        nuevas.push(this.#poner(document.createElement('i'), pagina, clase, Math.min(...c.subarray(0, 4)), Math.min(...c.subarray(4)), Math.max(...c.subarray(0, 4)), Math.max(...c.subarray(4))));
    };
    for (const h of this.hallazgos?.porPagina.get(pagina) ?? []) cuadros(h === this.hallazgos.actual ? 'hallazgo actual' : 'hallazgo', h.desde, h.hasta);
    const s = this.#tramo();
    if (s && pagina >= s[0].pagina && pagina <= s[1].pagina && e.texto)
      cuadros('elegido', pagina === s[0].pagina ? s[0].i : 0, pagina === s[1].pagina ? s[1].i : e.texto.n);
    for (const l of this.enlaces.get(pagina) ?? []) {
      const a = this.#poner(document.createElement('a'), pagina, 'enlace', l.caja.x0, l.caja.y0, l.caja.x1, l.caja.y1);
      if (l.uri) { a.href = l.uri; a.target = '_blank'; a.rel = 'noopener noreferrer'; a.title = l.uri; }
      else { a.href = `#page=${l.destino.pagina + 1}`; a.onclick = ev => { ev.preventDefault(); this.cambiar(v => v.ir(l.destino)); }; }
      nuevas.push(a);
    }
    e.marcas.replaceChildren(...nuevas);
  }
  repasarMarcas() { for (const p of this.hojas.keys()) this.#marcas(p); }

  /* ---------- selección ---------- */

  #tramo() {
    const s = this.seleccion;
    if (!s) return null;
    const { a, b } = s, orden = a.pagina - b.pagina || a.i - b.i;
    return orden === 0 ? null : orden < 0 ? [a, b] : [b, a];
  }
  #lugar(e) { const c = this.marco.getBoundingClientRect(); return this.vista.aPagina((e.clientX - c.left) * this.dpr, (e.clientY - c.top) * this.dpr); }
  #clic;
  async #pulsar(e) {
    if (!this.vista || e.button !== 0 || e.pointerType === 'touch' || e.target.closest('a')) return;
    if (e.clientX - this.marco.getBoundingClientRect().left > this.marco.clientWidth) return;   // la barra de desplazamiento
    this.marco.focus({ preventScroll: true });
    // Los eventos de puntero no traen el número de clics.
    const c = this.#clic, ahora = performance.now(), seguido = c && ahora - c.t < 450 && Math.hypot(e.clientX - c.x, e.clientY - c.y) < 5;
    const veces = seguido ? c.veces % 3 + 1 : 1;
    this.#clic = { t: ahora, x: e.clientX, y: e.clientY, veces };
    const vista = this.vista, l = this.#lugar(e), t = await this.texto(l.pagina);
    if (!t || this.vista !== vista) return;
    this.arrastra = false;
    if (veces >= 2) {                              // doble clic, la palabra; triple, la línea
      const i = t.carEnPunto(l.x, l.y, 4);
      if (i < 0) return;
      const [d, h] = veces === 2 ? t.palabra(i) : t.linea(i);
      this.seleccion = { a: { pagina: l.pagina, i: d }, b: { pagina: l.pagina, i: h } };
    } else {
      const i = t.enPunto(l.x, l.y, l.dentro ? 24 : -1);
      if (e.shiftKey && this.seleccion && i >= 0) this.seleccion.b = { pagina: l.pagina, i };
      else { this.seleccion = i < 0 ? null : { a: { pagina: l.pagina, i }, b: { pagina: l.pagina, i } }; this.arrastra = i >= 0 && e.buttons === 1; }
    }
    if (this.arrastra) this.marco.setPointerCapture(e.pointerId);
    this.repasarMarcas(); this.dispatchEvent(new Event('seleccion'));
  }
  async #mover(e) {
    if (!this.vista || e.pointerType === 'touch') return;
    if (!(e.buttons & 1)) this.arrastra = false;
    const l = this.#lugar(e), hoja = this.hojas.get(l.pagina);
    if (!this.arrastra) {
      this.marco.classList.toggle('sobre-texto', !!hoja?.texto && l.dentro && hoja.texto.carEnPunto(l.x, l.y, 2) >= 0);
      return;
    }
    const c = this.marco.getBoundingClientRect(), fuera = Math.min(e.clientY - c.top, 0) + Math.max(e.clientY - c.bottom, 0);
    if (fuera) this.marco.scrollBy(0, fuera / 3);
    const i = hoja?.texto?.enPunto(l.x, l.y, -1) ?? -1;
    if (i < 0 || !this.seleccion) return;
    this.seleccion.b = { pagina: l.pagina, i };
    this.repasarMarcas(); this.dispatchEvent(new Event('seleccion'));
  }
  async elegirTodo() {
    const u = this.vista.paginas - 1, t = await this.texto(u);
    this.seleccion = { a: { pagina: 0, i: 0 }, b: { pagina: u, i: t?.n ?? 0 } };
    this.repasarMarcas(); this.dispatchEvent(new Event('seleccion'));
  }
  quitarSeleccion() { const habia = !!this.#tramo(); this.seleccion = null; this.repasarMarcas(); this.dispatchEvent(new Event('seleccion')); return habia; }
  get haySeleccion() { return !!this.#tramo(); }
  async textoElegido() {
    const s = this.#tramo(), partes = [];
    for (let p = s?.[0].pagina; s && p <= s[1].pagina; p++) {
      const t = await this.texto(p);
      if (t) partes.push(t.texto(p === s[0].pagina ? s[0].i : 0, p === s[1].pagina ? s[1].i : t.n));
    }
    return partes.join('\n');
  }

  /* ---------- zoom con rueda y dedos ---------- */

  #gesto(hacer) {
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
    const factor = Math.exp(-Math.min(Math.max(paso, -60), 60) * 0.008);
    this.#gesto(() => this.vista.zoom(this.vista.escala * factor, (e.clientX - c.left) * this.dpr, (e.clientY - c.top) * this.dpr));
  }
  #tactil() {
    let antes = null, toque = 0;
    const dos = e => { const [a, b] = e.touches, c = this.marco.getBoundingClientRect(); return { d: Math.hypot(a.clientX - b.clientX, a.clientY - b.clientY), x: (a.clientX + b.clientX) / 2 - c.left, y: (a.clientY + b.clientY) / 2 - c.top }; };
    this.marco.addEventListener('touchstart', e => { antes = e.touches.length === 2 ? dos(e) : null; }, { passive: true });
    this.marco.addEventListener('touchmove', e => {
      if (e.touches.length !== 2 || !antes || !this.vista) return;
      e.preventDefault();
      const n = dos(e), a = antes; antes = n;
      this.#gesto(() => { this.vista.zoom(this.vista.escala * n.d / a.d, n.x * this.dpr, n.y * this.dpr); const p = this.vista.posicion(); this.vista.poner(p.x - (n.x - a.x) * this.dpr, p.y - (n.y - a.y) * this.dpr); });
    }, { passive: false });
    this.marco.addEventListener('touchend', async e => {
      if (e.touches.length || antes || !this.vista) return;
      const t = performance.now(), doble = t - toque < 300; toque = doble ? 0 : t;
      if (!doble) return;
      e.preventDefault();
      this.zoomInteligente(this.#lugar(e.changedTouches[0]), e.changedTouches[0]);
    });
  }
  /** Doble toque: al bloque de debajo, y otra vez para volver. */
  async zoomInteligente(l, { clientX, clientY }) {
    const c = this.marco.getBoundingClientRect(), x = (clientX - c.left) * this.dpr, y = (clientY - c.top) * this.dpr;
    if (this.volver) { const z = this.volver; this.volver = 0; return this.cambiar(v => v.zoom(z, x, y)); }
    const caja = (await this.texto(l.pagina))?.bloque(l.x, l.y);
    this.volver = this.vista.escala;
    this.cambiar(v => caja ? v.encuadrar(l.pagina, caja, x, y) : v.zoom(v.escala * 2, x, y));
  }

  /** Para volver a abrirlo como estaba. */
  estado() {
    const v = this.vista, p = v.aPagina(v.w / 2, 0);
    return { pagina: v.pagina, y: p.pagina === v.pagina ? p.y : NaN, zoom: v.ajuste === Ajuste.LIBRE ? v.escala : 0, ajuste: v.ajuste, giro: v.giro, disposicion: { ...this.disposicion } };
  }
}
