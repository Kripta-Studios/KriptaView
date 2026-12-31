// SPDX-License-Identifier: AGPL-3.0-only
// Habla con los Workers del motor (motor/obrero.js). Cada uno tiene su copia del documento. Lo que se está viendo lo
// dibujan entre todos, por lotes de teselas; el primero, además, lee. Si uno se cae o se atasca, se tira y se abre otro.

const PLAZO = 15000, LARGO = 60000;   // sin decir nada en este tiempo, y con algo pendiente, un Worker se da por atascado
const LARGAS = new Set(['abrir', 'fondo', 'guardar', 'copiarPaginas', 'unir', 'firmado', 'firmas', 'comparar', 'adjunto']);
const GRANDE = 64 << 20;          // por encima, una sola copia del PDF en memoria
const cuantos = () => Math.min(4, Math.max(1, (navigator.hardwareConcurrency || 2) - 1));

// El motor se compila una vez y se reparte. En WebKit, una vez por Worker: si comparten el módulo, su compilador se cae
// a veces (BBQPlan, tryReserveCalleeForInstall) y se lleva la pestaña. Lo cuenta pruebas/caidas-webkit.mjs.
const WEBKIT = navigator.vendor.startsWith('Apple'), bajar = () => fetch(new URL('../motor/kv.wasm', import.meta.url));
let modulo, codigo;
const compilar = async () => WEBKIT ? WebAssembly.compile(await (codigo ??= bajar().then(r => r.arrayBuffer()))) : WebAssembly.compileStreaming(bajar());
export const precargarMotor = () => (modulo ??= compilar());
const moduloDeObrero = () => { const m = precargarMotor(); if (WEBKIT) modulo = null; return m; };

export class ErrorMotor extends Error {
  constructor(codigo) { super(codigo); this.codigo = codigo; }
}

class Obrero {
  #w; #n = 0; #espera = new Map(); #plazo;
  get leyendo() { return this.#espera.size > 0; }
  constructor(alAviso, alCaer) {
    this.dibujando = false;
    this.caer = () => { if (this.#w) { this.matar(); alCaer(this); } };
    this.#w = new Worker(new URL('../motor/obrero.js', import.meta.url), { type: 'module' });
    this.#w.onmessage = ({ data }) => {
      if (data.aviso) { this.#vigilar(); return alAviso(data); }
      const p = this.#espera.get(data.id);
      if (!p) return data.imagen?.close();
      this.#espera.delete(data.id); this.#vigilar();
      if (data.error === 'CAIDO') { p.no(new ErrorMotor('CAIDO')); return this.caer(); }
      if (data.error) p.no(new ErrorMotor(data.error)); else p.si(data);
    };
    this.#w.onerror = e => { e.preventDefault(); this.caer(); };
  }
  #vigilar() {
    clearTimeout(this.#plazo);
    const p = this.#espera.values().next().value;
    if (p) this.#plazo = setTimeout(this.caer, LARGAS.has(p.op) ? LARGO : PLAZO);
  }
  pedir(op, datos) {
    return new Promise((si, no) => {
      if (!this.#w) return no(new ErrorMotor('CAIDO'));
      this.#espera.set(++this.#n, { si, no, op });
      this.#w.postMessage({ id: this.#n, op, datos });
      if (this.#espera.size === 1) this.#vigilar();
    });
  }
  matar() {
    this.#w?.terminate(); this.#w = null; clearTimeout(this.#plazo);
    for (const p of this.#espera.values()) p.no(new ErrorMotor('CAIDO'));
    this.#espera.clear();
  }
}

export class Motor extends EventTarget {
  #obreros = []; #bytes; #clave; #cerrado = false; #capas = new Map(); #fondo = [];
  /** Cuántos están abriendo el documento todavía. */
  porAbrir = 0;

  /**
   * Falla con ErrorMotor: KV_E_CONTRASENA, KV_E_FORMATO, KV_E_RED…
   * @param {Blob | {url: string}} fuente
   * @param {{obreros?: number, alProgreso?: (bajado: number, total: number) => void}} opciones  `total`, 0 si no se sabe
   */
  static async abrir(fuente, clave, { obreros = cuantos(), alProgreso } = {}) {
    const m = new Motor(), bytes = fuente instanceof Blob ? fuente : await m.#bajar(fuente.url, alProgreso);
    m.#bytes = bytes; m.#clave = clave;
    const n = bytes.size > GRANDE ? 1 : obreros;
    // En WebKit, si varios arrancan a la vez, a alguno se le escapa el service worker: sin conexión, se cae al nacer.
    const todos = Array.from({ length: WEBKIT ? 1 : n }, () => m.#nuevo());
    const abiertos = todos.map(async o => o.pedir('abrir', { bytes, clave, modulo: await moduloDeObrero() }));
    m.porAbrir = todos.length;
    // Con el primero que abre ya se puede dibujar; los demás se van sumando.
    todos.forEach((o, i) => abiertos[i].then(r => m.#abierto(o, r), () => { m.porAbrir--; o.matar(); }));
    try { await Promise.any(abiertos); } catch (e) { m.cerrar(); throw e.errors[0]; }
    for (let i = todos.length; i < n; i++) m.#sumar();
    return m;
  }
  async #bajar(url, alProgreso) {
    try {
      const r = await fetch(url), trozos = [];
      if (!r.ok) throw 0;
      const total = r.headers.has('Content-Encoding') ? 0 : +r.headers.get('Content-Length') || 0;
      let bajado = 0;
      for (const lector = r.body.getReader(); ;) {
        const { done, value } = await lector.read();
        if (done) return new Blob(trozos);
        trozos.push(value); alProgreso?.(bajado += value.length, total);
      }
    } catch { throw new ErrorMotor('KV_E_RED'); }
  }
  #abierto(o, info) {
    this.porAbrir--;
    if (this.#cerrado) return o.matar();
    this.info ??= info;
    // Lo que se haya cambiado mientras abría. Va por delante de todo lo que se le pida.
    for (const [id, encendida] of this.#capas) o.pedir('cambiarCapa', { id, encendida }).catch(() => {});
    if (this.#fondo.length) o.pedir('fondo', { notas: this.#fondo }).catch(() => {});
    this.#obreros.push(o);
    this.dispatchEvent(new Event('libre'));
  }
  #nuevo() {
    return new Obrero(a => {
      if (a.aviso === 'tamanos' && this.info) {
        this.info.tam.set(a.tam, 2 * a.desde);
        this.info.sabidos = Math.max(this.info.sabidos, a.desde + a.tam.length / 2);
      }
      this.dispatchEvent(Object.assign(new Event(a.aviso), { datos: a }));
    }, o => this.#caido(o));
  }
  async #sumar() {
    const o = this.#nuevo();
    this.porAbrir++;
    try { this.#abierto(o, await o.pedir('abrir', { bytes: this.#bytes, clave: this.#clave, modulo: await moduloDeObrero() })); }
    catch { this.porAbrir--; o.matar(); }
  }
  async #caido(o) {
    this.#obreros = this.#obreros.filter(x => x !== o);
    if (this.#cerrado || !this.info) return;       // mientras se abre, de eso se ocupa abrir
    await this.#sumar();
    this.dispatchEvent(new Event(this.#obreros.length ? 'libre' : 'perdido'));
  }

  /** Cuántos pueden dibujar ahora. */
  get libres() { return this.#obreros.reduce((n, o) => n + this.#libre(o), 0); }
  #libre(o) { return !o.dibujando && !o.leyendo; }

  /** Lo pedido, en un Worker libre. @returns {Promise<ImageBitmap>} */
  async pintar(p) {
    const o = this.#obreros.findLast(o => this.#libre(o));
    if (!o) throw new ErrorMotor('CAIDO');
    o.dibujando = true;
    try { return (await o.pedir('pintar', p)).imagen; } finally { o.dibujando = false; }
  }
  /** Todo lo que no es dibujar: texto, enlaces, indice, meta, buscar, guardar… Si el Worker cae, se prueba una vez en otro. */
  async leer(op, datos, repetir = true) {
    if (!this.#obreros.length) throw new ErrorMotor('CAIDO');
    const o = this.#obreros[0];
    try { return await o.pedir(op, datos); }
    catch (e) { if (e.codigo !== 'CAIDO' || !repetir || this.#cerrado) throw e; return this.leer(op, datos, false); }
    finally { if (this.#libre(o)) this.dispatchEvent(new Event('libre')); }
  }
  // A todos los Workers. Lo que se les pida después ya sale con el cambio.
  async #aTodos(op, datos) {
    if (!this.#obreros.length) throw new ErrorMotor('CAIDO');
    const r = await Promise.allSettled(this.#obreros.map(o => o.pedir(op, datos)));
    this.dispatchEvent(new Event('libre'));
    const bien = r.find(x => x.status === 'fulfilled');
    if (!bien) throw r[0].reason;
    return bien.value;
  }
  /** Enciende o apaga una capa; con 0, todas como las trae el documento. @returns {Promise<{lista, version}>} */
  async cambiarCapa(id, encendida) {
    const antes = new Map(this.#capas);
    if (id) { this.#capas.delete(id); this.#capas.set(id, encendida); } else this.#capas.clear();
    try { return await this.#aTodos('cambiarCapa', { id, encendida }); }
    catch (e) { if (e.codigo !== 'CAIDO') this.#capas = antes; throw e; }
  }
  /** Lo que se dibuja desde ahora: el original con estos cambios en las notas que ya tenía. Sin ninguno, el original. */
  async fondo(notas) {
    const antes = this.#fondo;
    this.#fondo = notas;
    try { await this.#aTodos('fondo', { notas }); } catch (e) { if (e.codigo !== 'CAIDO') this.#fondo = antes; throw e; }
  }
  /** Un PDF nuevo, sin tocar lo abierto: guardar, copiarPaginas, unir, firmado. @returns {Promise<{bytes: Blob}>} */
  producir(op, datos) { return this.leer(op, datos); }

  /** El documento como se abrió. @returns {Promise<Blob>} */
  async bytes() { return this.#bytes; }
  /** El mismo contenido en otro Blob, para los Workers que se abran después: el File de antes puede dejar de leerse. */
  cambiarFuente(blob) { this.#bytes = blob; }
  cerrar() { this.#cerrado = true; for (const o of this.#obreros) o.matar(); this.#obreros = []; }
}
