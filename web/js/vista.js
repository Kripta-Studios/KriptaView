// SPDX-License-Identifier: AGPL-3.0-only
// kv_vista, el plan de teselas y la selección del núcleo, en el hilo de la interfaz (vista/vista.c). Todo es síncrono.
// Las coordenadas de pantalla van en píxeles físicos, como en kv.h.

export const Modo = { CONTINUO: 0, PAGINA: 1 };
export const Ajuste = { LIBRE: 0, ANCHO: 1, PAGINA: 2, AUTO: 3 };
export const Tema = { CLARO: 0, SEPIA: 1, OSCURO: 2, INVERTIR: 3, propio: rgb => (1 << 24) | (rgb & 0xffffff) };

const CAR = 40, HOJA = 32, PIEZA = 64, CUAD = 32;   // tamaños de kv_car, kv_hoja, kv_pieza y kv_cuad en wasm32

let compilado;
export const precargar = () => (compilado ??= WebAssembly.compileStreaming(fetch(new URL('../vista.wasm', import.meta.url))));

export class Vista {
  /** @param {Float32Array} tamanos ancho y alto de cada página, en puntos; los que falten, a 0
   *  @param {(textura: number) => void} alSoltar la textura ya no se usa */
  static async nueva(paginas, tamanos, sabidos, alSoltar, topeBytes) {
    const wasi = new Proxy({}, { get: (_, n) => n === 'clock_time_get' ? (_id, _precision, p) => v.#reloj(p) : () => 0 });
    const v = new Vista();
    const { exports } = await WebAssembly.instantiate(await precargar(), { kv: { soltar: alSoltar }, wasi_snapshot_preview1: wasi, env: wasi })
      .then(i => ({ exports: i.exports }));
    exports._initialize?.();
    v.n = exports; v.paginas = paginas;
    v.doc = exports.v_doc(paginas);
    v.tamanos(0, tamanos, sabidos);
    v.v = exports.kv_vista_nueva(v.doc);
    v.t = exports.v_teselas(v.doc, topeBytes);
    if (!v.v || !v.t) throw new Error('Falta memoria');
    v.p = exports.v_paso();
    return v;
  }

  #reloj(p) { this.#ver().setBigUint64(p, BigInt(Math.round(performance.now() * 1e6)), true); return 0; }
  #dv;
  #ver() { const b = this.n.memory.buffer; return this.#dv?.buffer === b ? this.#dv : (this.#dv = new DataView(b)); }
  #doble(i) { return this.#ver().getFloat64(this.p + 8 * i, true); }
  #real(i) { return this.#ver().getFloat32(this.p + 64 + 4 * i, true); }
  #entero(i) { return this.#ver().getInt32(this.p + 96 + 4 * i, true); }
  #rect(c) { c.forEach((x, i) => this.#ver().setFloat32(this.p + 64 + 4 * i, x, true)); return this.p + 64; }

  /** Han llegado tamaños de páginas: las que no se saben se suponen como la primera. */
  tamanos(desde, tam, sabidos) {
    const t = new Float32Array(this.n.memory.buffer, this.n.v_doc_tam(this.doc), this.paginas * 2);
    t.set(tam, desde * 2);
    for (let i = Math.max(sabidos, 1); i < this.paginas; i++) { t[2 * i] = t[0]; t[2 * i + 1] = t[1]; }
    this.n.v_doc_sabidos(this.doc, sabidos);
  }

  ventana(w, h, densidad) { this.w = w; this.h = h; this.n.kv_vista_ventana(this.v, w, h, densidad); }
  modo(modo, columnas, portada) { this.n.kv_vista_modo(this.v, modo, columnas, portada ? 1 : 0); }
  girar(giro) { this.n.kv_vista_giro(this.v, giro); }
  ajustar(a) { this.n.kv_vista_ajustar(this.v, a); }
  zoom(z, x, y) { this.n.kv_vista_zoom(this.v, z, x, y); }
  zoomPaso(n, x, y) { this.n.kv_vista_zoom_paso(this.v, n, x, y); }
  encuadrar(pagina, caja, x, y) { this.n.kv_vista_encuadrar(this.v, pagina, this.#rect(caja), x, y); }
  mostrar(pagina, caja) { this.n.kv_vista_mostrar(this.v, pagina, this.#rect(caja)); }
  poner(x, y) { this.n.kv_vista_poner(this.v, x, y); }
  irAPagina(p) { this.n.kv_vista_ir_pagina(this.v, p); }
  /** @param {{pagina:number, x:number, y:number, zoom:number}} d un kv_destino */
  ir(d) {
    const v = this.#ver(), p = this.p + 96;
    v.setInt32(p, d.pagina, true);
    [d.x ?? NaN, d.y ?? NaN, d.zoom ?? 0].forEach((x, i) => v.setFloat32(p + 4 + 4 * i, x, true));
    this.n.kv_vista_ir(this.v, p);
  }
  atras() { return !!this.n.kv_vista_atras(this.v); }
  adelante() { return !!this.n.kv_vista_adelante(this.v); }

  get pagina() { return this.n.kv_vista_pagina(this.v); }
  get escala() { return this.n.kv_vista_zoom_actual(this.v); }
  get ajuste() { return this.n.kv_vista_ajuste_actual(this.v); }
  get giro() { return this.n.kv_vista_giro_actual(this.v); }
  posicion() {
    this.n.kv_vista_posicion(this.v, this.p, this.p + 8, this.p + 16, this.p + 24);
    return { x: this.#doble(0), y: this.#doble(1), ancho: this.#doble(2), alto: this.#doble(3) };
  }
  /** Entre qué dos alturas se puede mover: en página a página, solo por la actual. */
  tramo() { this.n.kv_vista_tramo(this.v, this.p, this.p + 8); return { arriba: this.#doble(0), abajo: this.#doble(1) }; }
  /** El punto de la página que hay en ese píxel de la ventana. */
  aPagina(x, y) {
    const dentro = !!this.n.kv_vista_a_pagina(this.v, x, y, this.p + 96, this.p + 64, this.p + 68);
    return { pagina: this.#entero(0), x: this.#real(0), y: this.#real(1), dentro };
  }
  aPantalla(pagina, x, y) {
    this.n.kv_vista_a_pantalla(this.v, pagina, x, y, this.p, this.p + 8);
    return [this.#doble(0), this.#doble(1)];
  }

  /** Qué hojas hay a la vista y con qué texturas se cubren; de paso, decide qué falta por dibujar. */
  fotograma(velocidad, enGesto, tema) {
    const r = this.n.v_fotograma(this.v, this.t, this.w, this.h, velocidad, enGesto ? 1 : 0, tema);
    const v = this.#ver(), hojas = [], piezas = [];
    for (let i = 0, p = this.n.v_hojas(); i < (r >> 8 & 255); i++, p += HOJA)
      hojas.push({ pagina: v.getInt32(p, true), x: v.getFloat64(p + 8, true), y: v.getFloat64(p + 16, true), w: v.getInt32(p + 24, true), h: v.getInt32(p + 28, true) });
    for (let i = 0, p = this.n.v_piezas(); i < r >>> 16; i++, p += PIEZA) {
      const [u0, v0, u1, v1] = [4, 8, 12, 16].map(k => v.getFloat32(p + k, true));
      const [x, y, w, h] = [24, 32, 40, 48].map(k => v.getFloat64(p + k, true));
      const W = w / (u1 - u0), H = h / (v1 - v0);   // la textura entera, con el solape
      piezas.push({ textura: v.getInt32(p, true), x: x - u0 * W, y: y - v0 * H, w: W, h: H, nitida: !!v.getUint8(p + 56) });
    }
    return { hojas, piezas };
  }

  /** ¿Lo visible estaba entero y nítido en el último fotograma? */
  get completa() { return !!this.n.kv_teselas_completo(this.t); }
  /** Lo que más urge, para uno de los `partes` Workers libres: teselas que se pintan de una vez. Un número: ahora no hay, vuelve a preguntar en esos milisegundos (0, no hace falta). */
  lote(partes) {
    const n = this.n.v_lote(this.t, partes);
    if (n <= 0) return -n;
    const [pagina, ancho, alto, x, y, w, h, tema, giro] = Array.from({ length: 9 }, (_, i) => this.#entero(i));
    return { ids: Array.from(new Int32Array(this.n.memory.buffer, this.n.v_ids(), n)), pintar: { pagina, ancho, alto, x, y, w, h, giro, tema } };
  }
  /** `textura` 0: no se ha podido dibujar. */
  entregar(id, textura, bytes) { return !!this.n.kv_teselas_entregar(this.t, id, textura, bytes); }
  /** La textura de la miniatura, o 0 si hay que esperar a que se dibuje. */
  miniatura(pagina, ancho, tema) { return this.n.kv_teselas_miniatura_tema(this.t, pagina, ancho, tema, this.p + 96, this.p + 100); }

  /** El texto de una página, como lo da el Worker: letras, marcas y ocho números de caja por letra. */
  texto({ u, marcas, cajas }) {
    const n = u.length, p = this.n.v_pedir(Math.max(n * CAR, 1)), i32 = new Uint32Array(this.n.memory.buffer, p, n * CAR / 4), f32 = new Float32Array(i32.buffer, p, i32.length);
    for (let i = 0, k = 0; i < n; i++, k += CAR / 4) { i32[k] = u[i]; i32[k + 1] = marcas[i]; f32.set(cajas.subarray(8 * i, 8 * i + 8), k + 2); }
    return new Texto(this, this.n.v_texto(p, n), n);
  }

  /** Con otra versión, lo dibujado hasta ahora se sigue viendo hasta que llega lo nuevo. */
  version(n) { this.n.v_doc_version(this.doc, n); }
  /** Cómo se ve un color de la página con ese tema, en «#rrggbb». */
  color(tema, rgb) { return `#${(this.n.kv_tema_color(tema, rgb) & 0xffffff).toString(16).padStart(6, '0')}`; }
  oscuro(tema) { return !!this.n.kv_tema_es_oscuro(tema); }

  soltar() {   // la instancia y su memoria se van con el objeto; las texturas hay que devolverlas
    this.n.kv_teselas_liberar(this.t);
    this.n.kv_vista_liberar(this.v);
    this.n.v_doc_soltar(this.doc);
  }

  _cajas(t, desde, hasta) {
    const n = this.n.v_texto_cajas(t, desde, hasta), f = new Float32Array(this.n.memory.buffer, this.n.v_cajas(), n * CUAD / 4);
    return Array.from({ length: n }, (_, i) => f.slice(i * 8, i * 8 + 8));
  }
  _intervalo(f, t, i) { f(t, i, this.p + 96, this.p + 100); return [this.#entero(0), this.#entero(1)]; }
  _bloque(t, x, y) { return this.n.kv_texto_bloque(t, x, y, this.p + 64) ? [0, 1, 2, 3].map(i => this.#real(i)) : null; }
  _utf8(t, desde, hasta) {
    const p = this.n.kv_texto_utf8(t, desde, hasta);
    if (!p) return '';
    const b = new Uint8Array(this.n.memory.buffer), s = new TextDecoder().decode(b.subarray(p, b.indexOf(0, p)));
    this.n.v_soltar(p);
    return s;
  }
}

/** El texto de una página. Los índices son de carácter, como en kv_texto. */
export class Texto {
  constructor(vista, t, n) { this.vista = vista; this.t = t; this.n = n; }
  enPunto(x, y, margen) { return this.vista.n.kv_texto_en_punto(this.t, x, y, margen); }
  carEnPunto(x, y, margen) { return this.vista.n.kv_texto_car_en_punto(this.t, x, y, margen); }
  palabra(i) { return this.vista._intervalo(this.vista.n.kv_texto_palabra, this.t, i); }
  linea(i) { return this.vista._intervalo(this.vista.n.kv_texto_linea, this.t, i); }
  bloque(x, y) { return this.vista._bloque(this.t, x, y); }
  cajas(desde, hasta) { return this.vista._cajas(this.t, desde, hasta); }   // ocho números por caja: x de las cuatro esquinas y luego y
  texto(desde = 0, hasta = this.n) { return this.vista._utf8(this.t, desde, hasta); }
  soltar() { this.vista.n.kv_texto_soltar(this.t); }
}
