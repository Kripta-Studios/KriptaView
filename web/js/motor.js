// SPDX-License-Identifier: AGPL-3.0-only
// Habla con los Workers del motor (motor/obrero.js). Cada uno tiene su copia del documento. Lo que se está viendo lo
// dibujan entre todos, por lotes de teselas; el primero, además, lee. Si uno se cae o se atasca, se tira y se abre otro.

const PLAZO = 15000, LARGO = 60000;   // sin decir nada en este tiempo, y con algo pendiente, un Worker se da por atascado
const LARGAS = new Set(['abrir', 'fondo', 'guardar', 'copiarPaginas', 'unir', 'firmado', 'firmas', 'comparar', 'adjunto']);
const GRANDE = 64 << 20;          // por encima, una sola copia del PDF en memoria
const cuantos = () => Math.min(4, Math.max(1, (navigator.hardwareConcurrency || 2) - 1));
// Cada Worker gasta la copia del PDF y lo que descomprime. Casi todo va igual de rápido con dos; un plano, con cuatro. Con peso() de
// una página, los bytes de su contenido, se sabe cuál es. Tras un rato quieto se queda uno, el que lee.
const NORMALES = 2, PESADA = 1 << 20, CALMA = 5000;

// El motor se compila una vez y se reparte. En WebKit, una vez por Worker: si comparten el módulo, su compilador se cae
// a veces (BBQPlan, tryReserveCalleeForInstall) y se lleva la pestaña. Lo cuenta pruebas/caidas-webkit.mjs.
const WEBKIT = navigator.vendor.startsWith('Apple'), bajar = () => fetch(new URL('../motor/kv.wasm', import.meta.url));
let modulo, codigo;
const compilar = async () => WEBKIT ? WebAssembly.compile(await (codigo ??= bajar().then(r => r.arrayBuffer()))) : WebAssembly.compileStreaming(bajar());
export const precargarMotor = () => (modulo ??= compilar());
const moduloDeObrero = () => { const m = precargarMotor(); if (WEBKIT) modulo = null; return m; };

// Lo que necesita el PDF entero. Lo demás se puede pedir mientras se baja.
const ENTERAS = new Set(['buscar', 'adjuntos', 'adjunto', 'firmas', 'comparar', 'fondo', 'guardar', 'copiarPaginas', 'unir', 'firmado']);

export class ErrorMotor extends Error {
  constructor(codigo) { super(codigo); this.codigo = codigo; }
}

const ROTOS = new Set(['CAIDO', 'ENTERO', 'KV_E_RED']);   // el Worker se ha quedado a medias: no sirve para más

const TROZO = 1 << 16;            // como en obrero.js
const POCO = 256 << 10;           // por debajo no compensa pedirlo por trozos
const PRUEBA = 60, ESPERA = 250;  // ms: lo que se mira la velocidad, y lo que se espera al fichero entero antes de ir por trozos
const REINTENTOS = 5;
const dormir = ms => new Promise(si => setTimeout(si, ms));

// Un PDF que se baja de una dirección. Se puede parar y seguir por donde iba, si el servidor da trozos.
class Bajada {
  #fin;
  #url; #aviso; #corte; #trozos = []; #seguir; #marca = null; #desde; #sueltos = [];
  bajado = 0; total = 0; porTrozos = false; disposicion = null;
  /** El Blob, cuando esté entero. */
  entero = new Promise((si, no) => { this.#fin = { si, no }; });
  constructor(url, aviso) { this.#url = new URL(url, location.href).href; this.#aviso = aviso; this.entero.catch(() => {}); }
  async empezar(siempre) {
    this.#corte = new AbortController();
    let r;
    try { r = await fetch(this.#url, { signal: this.#corte.signal }); } catch { throw new ErrorMotor('KV_E_RED'); }
    if (!r.ok) throw new ErrorMotor('KV_E_RED');
    const c = r.headers;
    this.disposicion = c.get('Content-Disposition');
    this.total = c.has('Content-Encoding') ? 0 : +c.get('Content-Length') || 0;
    this.#marca = c.get('ETag') ?? c.get('Last-Modified');
    this.porTrozos = this.total > (siempre ? 0 : POCO) && c.get('Accept-Ranges') === 'bytes' && !this.#marca?.startsWith('W/');
    this.#desde = performance.now();
    this.#hastaElFin(r);
  }
  async #hastaElFin(r) {
    const corte = this.#corte;
    try {
      for (; r || this.bajado < this.total; r = null) {
        if (!r) {
          const s = this.#sueltos.find(([a, v]) => a <= this.bajado && a + v.length > this.bajado);
          if (s) { this.#mas(s[1].subarray(this.bajado - s[0])); continue; }
          // hasta el siguiente que ya se tiene, si merece otra petición
          r = await this.#pedir(this.bajado, Math.min(this.total, ...this.#sueltos.filter(([a, v]) => a > this.bajado && v.length >= TROZO).map(([a]) => a)));
        }
        for (const lector = r.body.getReader(); ;) {
          const { done, value } = await lector.read();
          if (corte.signal.aborted) return;
          if (done) break;
          this.#mas(value);
        }
        if (!this.porTrozos) break;
      }
      if (this.total && this.bajado !== this.total) throw 0;
      this.#fin.si(new Blob(this.#trozos, { type: 'application/pdf' })); this.#trozos = this.#sueltos = [];
    } catch { if (!corte.signal.aborted) this.#reintentar(); }
  }
  #mas(v) { this.#trozos.push(v); this.bajado += v.length; this.#aviso(this.bajado, this.total); }
  /** Un trozo que ha pedido el Worker: ese ya no se baja otra vez. */
  apuntar(desde, bytes) { this.#sueltos.push([desde, new Uint8Array(bytes)]); }
  /** ¿Tardará bastante más en llegar entero que por trozos? */
  async vaLenta() {
    if (!this.porTrozos) return false;
    const listo = this.entero.then(() => true, () => true);
    if (await Promise.race([listo, dormir(PRUEBA)])) return false;
    const falta = () => (this.total - this.bajado) * (performance.now() - this.#desde) / Math.max(1, this.bajado);
    return falta() > ESPERA;
  }
  /** Deja de bajar. Lo que hay hasta ahora y el final, donde está la tabla del PDF. */
  async parar() {
    this.#corte.abort();
    const cabeza = new Uint8Array(await new Blob(this.#trozos).arrayBuffer()), a = Math.max(0, Math.floor((this.total - TROZO / 2) / TROZO) * TROZO);
    const tengo = [[0, cabeza.buffer]];
    if (a >= this.bajado) {
      const v = await (await this.#pedir(a, this.total)).arrayBuffer();
      tengo.push([a, v]); this.apuntar(a, v);
    }
    return { url: this.#url, total: this.total, marca: this.#marca, tengo };
  }
  async #pedir(a, b) {
    const r = await fetch(this.#url, { headers: { Range: `bytes=${a}-${b - 1}` }, signal: this.#corte.signal.aborted ? undefined : this.#corte.signal });
    if (r.status !== 206 || r.headers.get('Content-Range') !== `bytes ${a}-${b - 1}/${this.total}` || (r.headers.get('ETag') ?? r.headers.get('Last-Modified')) !== this.#marca) throw this.#otro = new ErrorMotor('KV_E_RED');
    return r;
  }
  // En el servidor hay ya otra versión, o ha dejado de dar trozos: entero y desde el principio.
  async #deNuevo() {
    this.porTrozos = false; this.#trozos = []; this.#sueltos = []; this.bajado = 0;
    try {
      const r = await fetch(this.#url, { signal: this.#corte.signal, cache: 'reload' });
      if (!r.ok) throw 0;
      this.total = r.headers.has('Content-Encoding') ? 0 : +r.headers.get('Content-Length') || 0;
      this.#hastaElFin(r);
    } catch { this.#reintentar(); }
  }
  /** Sigue con lo que falta. */
  seguir() { if (!this.#seguir) { this.#seguir = true; this.#retomar(); } }
  #retomar() {
    this.#corte = new AbortController();
    if (this.#otro) this.#deNuevo(); else this.#hastaElFin();
  }
  #veces = 0; #otro = null;
  async #reintentar() {
    if (this.#corte.signal.aborted) return;
    if (!(this.porTrozos || this.#otro) || this.#veces === REINTENTOS) return this.#fin.no(new ErrorMotor('KV_E_RED'));
    await dormir(500 * 2 ** this.#veces++);
    if (!this.#corte.signal.aborted) this.#retomar();
  }
  cortar() { this.#corte?.abort(); this.#trozos = []; this.#fin.no(new ErrorMotor('KV_E_RED')); }
}

class Obrero {
  #w; #n = 0; #espera = new Map(); #plazo;
  get leyendo() { for (const p of this.#espera.values()) if (p.op !== 'letras') return true; return false; }
  constructor(alAviso, alCaer) {
    this.dibujando = false;
    this.caer = () => { if (this.#w) { this.matar(); alCaer(this); } };
    this.#w = new Worker(new URL('../motor/obrero.js', import.meta.url), { type: 'module' });
    this.#w.onmessage = ({ data }) => {
      if (data.aviso) { this.#vigilar(); return alAviso(data); }
      const p = this.#espera.get(data.id);
      if (!p) return data.imagen?.close();
      this.#espera.delete(data.id); this.#vigilar();
      if (ROTOS.has(data.error)) { p.no(new ErrorMotor('CAIDO')); return this.caer(); }
      if (data.error) p.no(new ErrorMotor(data.error)); else p.si(data);
    };
    this.#w.onerror = e => { e.preventDefault(); this.caer(); };
  }
  #vigilar() {
    clearTimeout(this.#plazo);
    const p = this.#espera.values().next().value;
    if (p) this.#plazo = setTimeout(this.caer, this.paciente ? 5 * LARGO : LARGAS.has(p.op) ? LARGO : PLAZO);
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
  // Mientras se baja: {bajada, obrero}. Un Worker dibuja pidiendo los trozos que le hacen falta. Cuando está todo se abren los de
  // siempre, y ese se tira: así, desde entonces, todo es como si se hubiera abierto entero.
  #parcial = null; #completo = null;
  #letras = new Map(); #avisar = 0; #sinLetras = 0;   // las que se han traído para este documento (js/letras.js)
  #cola = [];      // los que esperan a que haya uno libre
  #tope = 1; #quiero = 1; #fijos = false; #calma = 0; #dormidos = 0;   // Workers: como mucho, ahora, y los que había antes de la calma
  /** Cuántos están abriendo el documento todavía. */
  porAbrir = 0;

  /**
   * Falla con ErrorMotor: KV_E_CONTRASENA, KV_E_FORMATO, KV_E_RED…
   * @param {Blob | {url: string}} fuente
   * `obreros`: esos, siempre; si no se dice, los que hagan falta.
   * @param {{obreros?: number, alProgreso?: (bajado: number, total: number) => void, siempre?: boolean}} opciones  `total`, 0 si no
   *   se sabe; `siempre`, para las pruebas: por trozos aunque la red sea rápida
   */
  static async abrir(fuente, clave, { obreros, alProgreso, siempre = false } = {}) {
    const m = new Motor();
    m.#clave = clave;
    let bytes = fuente;
    if (!(fuente instanceof Blob)) {
      bytes = fuente.bytes;                        // ya se bajó, y hacía falta la contraseña
      if (!bytes) {
        const b = new Bajada(fuente.url, (bajado, total) => { alProgreso?.(bajado, total); m.#di('progreso', { bajado, total }); });
        await b.empezar(siempre);
        fuente.disposicion = b.disposicion;
        if ((siempre ? b.porTrozos : await b.vaLenta()) && await m.#porTrozos(b, obreros)) return m;
        bytes = fuente.bytes = await b.entero;
      }
    }
    try { await m.#entero(bytes, obreros); } catch (e) { m.cerrar(); throw e; }
    return m;
  }
  #hayLibre() { for (const si of this.#cola.splice(0)) si(); this.dispatchEvent(new Event('libre')); }
  #di(que, datos) { this.dispatchEvent(Object.assign(new Event(que), { datos })); }
  // Abre con lo que haya, y el resto se baja cuando esté dibujada la primera página. false si este PDF hay que leerlo entero.
  async #porTrozos(bajada, obreros) {
    const o = this.#nuevo(), p = this.#parcial = { bajada, obrero: o };
    o.paciente = true;
    try {
      if (bajada.bajado === bajada.total) throw 0;
      const listo = moduloDeObrero().then(modulo => o.pedir('preparar', { modulo })), trozos = await bajada.parar();
      await listo;
      this.info = await o.pedir('abrir', { trozos, clave: this.#clave });
    } catch {
      this.#parcial = null; o.matar(); bajada.seguir();
      return false;
    }
    this.#obreros.push(o);
    this.#completo = bajada.entero.then(bytes => this.#cambiar(bytes, obreros, p));
    this.#completo.catch(() => { if (!this.#cerrado) this.#di('cortado'); });
    setTimeout(() => bajada.seguir(), 3000);       // si nadie dibuja
    return true;
  }
  // Ya está todo: los Workers de siempre, y fuera el que iba por trozos en cuanto acabe lo que tenga entre manos.
  async #cambiar(bytes, obreros, { obrero }) {
    if (this.#cerrado) return;
    await this.#entero(bytes, obreros);
    this.#parcial = null;
    this.#obreros = this.#obreros.filter(o => o !== obrero); this.#completar();
    for (let i = 0; i < 50 && (obrero.dibujando || obrero.leyendo); i++) await dormir(20);
    obrero.matar();
    if (this.#cerrado) return;
    const { info } = this;
    this.#di('tamanos', { aviso: 'tamanos', desde: 0, tam: info.tam.slice(0, 2 * info.sabidos) });
    this.#di('completo', { info });
    this.#hayLibre();
  }
  async #entero(bytes, obreros) {
    this.#bytes = bytes;
    this.#tope = bytes.size > GRANDE ? 1 : obreros ?? cuantos();
    this.#fijos = obreros !== undefined;
    const n = this.#quiero = this.#fijos ? this.#tope : Math.min(NORMALES, this.#tope);
    // En WebKit, si varios arrancan a la vez, a alguno se le escapa el service worker: sin conexión, se cae al nacer.
    const todos = Array.from({ length: WEBKIT ? 1 : n }, () => this.#nuevo());
    const abiertos = todos.map(async o => o.pedir('abrir', { bytes, clave: this.#clave, modulo: await moduloDeObrero() }));
    this.porAbrir = todos.length;
    // Con el primero que abre ya se puede dibujar; los demás se van sumando.
    todos.forEach((o, i) => abiertos[i].then(r => this.#abierto(o, r), () => { this.porAbrir--; o.matar(); }));
    try { await Promise.any(abiertos); } catch (e) { throw e.errors[0]; }
    this.#completar();
  }
  #abierto(o, info) {
    this.porAbrir--;
    if (this.#cerrado) return o.matar();
    if (this.#parcial && !this.#parcial.visto) { this.#parcial.visto = true; Object.assign(this.info, info); }
    this.info ??= info;
    // Lo que se haya cambiado mientras abría. Va por delante de todo lo que se le pida.
    const antes = [...this.#capas].map(([id, encendida]) => o.pedir('cambiarCapa', { id, encendida }));
    if (this.#fondo.length) antes.push(o.pedir('fondo', { notas: this.#fondo }));
    for (const l of this.#letras.values()) antes.push(o.pedir('letras', l));
    if (antes.length) Promise.allSettled(antes).then(() => this.#hayLibre());
    this.#obreros.push(o);
    this.#pesa(info.peso);
    this.#hayLibre();
  }
  #nuevo() {
    return new Obrero(a => {
      if (a.aviso === 'trozo') return void this.#parcial?.bajada.apuntar(a.desde, a.bytes);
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
    catch { this.porAbrir--; o.matar(); this.#tope = Math.max(1, this.#obreros.length); }   // no cabe, o el File ya no se lee: con los que hay
  }
  #completar() { while (this.#obreros.length + this.porAbrir < Math.min(this.#quiero, this.#tope)) this.#sumar(); }
  #pesa(peso) { if (peso > PESADA && !this.#fijos && this.#quiero < this.#tope) { this.#quiero = this.#tope; this.#completar(); } }
  // Hay trabajo: que vuelvan los que había, y a contar otra vez la calma
  #moverse() {
    if (this.#fijos || this.#parcial || this.#cerrado) return;
    clearTimeout(this.#calma); this.#calma = setTimeout(() => this.#descansar(), CALMA);
    if (this.#dormidos) { this.#quiero = this.#dormidos; this.#dormidos = 0; this.#completar(); }
  }
  #descansar() {
    if (this.#parcial || this.#cerrado) return;
    if (this.porAbrir || this.#obreros.some(o => !this.#libre(o))) return this.#moverse();
    if (this.#quiero === 1) return;
    this.#dormidos = this.#quiero; this.#quiero = 1;
    for (const o of this.#obreros.splice(1)) o.matar();
  }
  async #caido(o) {
    this.#obreros = this.#obreros.filter(x => x !== o);
    if (this.#cerrado || !this.info) return;       // mientras se abre, de eso se ocupa abrir
    if (o === this.#parcial?.obrero) return void this.#parcial.bajada.seguir();   // se sigue cuando esté todo
    await this.#sumar();
    if (this.#obreros.length) return this.#hayLibre();
    for (const si of this.#cola.splice(0)) si();
    this.dispatchEvent(new Event('perdido'));
  }

  /** Cuántos pueden dibujar ahora. Se pregunta para darles trabajo: los que faltaran se ponen a abrir y cuentan en porAbrir. */
  get libres() { this.#moverse(); return this.#obreros.reduce((n, o) => n + this.#libre(o), 0); }
  #libre(o) { return !o.dibujando && !o.leyendo; }

  /** Trae letras que el PDF no lleva dentro y las pone en todos los Workers. false si ya estaban o no se han podido bajar. */
  async #ponerLetras(nombres) {
    const nuevas = nombres.filter(n => !this.#letras.has(n));
    if (!nuevas.length) return false;
    try {
      const { letras } = await import('./letras.js');
      await Promise.all(nuevas.map(async n => {
        const l = await letras(n);
        if (this.#cerrado) throw new ErrorMotor('CAIDO');
        if (this.#letras.has(n)) return;
        this.#letras.set(n, l);
        // no hay que esperar: lo que se les pida después ya va con ellas
        for (const o of this.#obreros) o.pedir('letras', l).catch(() => {});
        this.#avisar ||= setTimeout(() => { this.#avisar = 0; this.dispatchEvent(new Event('letras')); }, 100);
      }));
      this.#sinLetras = 0;
      return true;
    } catch {
      if (!this.#cerrado && !this.#sinLetras) {
        this.#sinLetras = 1; this.dispatchEvent(new Event('sinLetras'));
        addEventListener('online', () => this.reintentarLetras(), { once: true });
      }
      return false;
    }
  }
  /** Tras `sinLetras`: hace que se vuelva a pintar, y con eso se vuelven a pedir. Al volver la conexión se hace solo. */
  reintentarLetras() { if (!this.#cerrado && this.#sinLetras) { this.#sinLetras = 0; this.dispatchEvent(new Event('letras')); } }

  /**
   * Lo pedido, en un Worker libre o en el primero que lo esté. Si faltan letras, da lo que hay, con `incompleta` a true, y las trae: al llegar avisa con el suceso `letras`,
   * y hay que volver a pintar. Con `esperar` (imprimir, copiar) no vuelve hasta que están. Si no se pueden bajar, suceso `sinLetras`.
   * @returns {Promise<ImageBitmap>}
   */
  async pintar(p) {
    if (this.#parcial && !this.#obreros.length) await this.#todo();
    let o, r;
    while (!(o = this.#obreros.findLast(o => this.#libre(o)))) {
      if (this.#cerrado || !(this.#obreros.length + this.porAbrir)) throw new ErrorMotor('CAIDO');
      await new Promise(si => this.#cola.push(si));
    }
    const parcial = o === this.#parcial?.obrero;
    o.dibujando = true; this.#moverse();
    try { r = await o.pedir('pintar', p); this.#pesa(r.peso); }
    catch (e) { if (e.codigo !== 'CAIDO' || !parcial || this.#cerrado) throw e; }
    finally { o.dibujando = false; this.#cola.shift()?.(); this.#parcial?.bajada.seguir(); }
    if (!r) {
      if (this.#parcial) await this.#todo();       // hacía falta el PDF entero
      return this.pintar(p);
    }
    if (!r.faltan) return r.imagen;
    const puestas = this.#ponerLetras(r.faltan);
    if (p.esperar && await puestas) {
      r.imagen.close();
      return this.pintar(p);
    }
    r.imagen.incompleta = true;
    return r.imagen;
  }
  /** Todo lo que no es dibujar: texto, enlaces, indice, meta, buscar, guardar… Si el Worker cae, se prueba una vez en otro. */
  async leer(op, datos, repetir = true) {
    if (this.#parcial && (ENTERAS.has(op) || !this.#obreros.length)) await this.#todo();
    await this.#alguno();
    const o = this.#obreros[0];
    try {
      const r = await o.pedir(op, datos);
      return r.faltan && await this.#ponerLetras(r.faltan) ? this.leer(op, datos, repetir) : r;
    } catch (e) { if (e.codigo !== 'CAIDO' || !repetir || this.#cerrado) throw e; return this.leer(op, datos, false); }
    finally { if (this.#libre(o)) this.#hayLibre(); }
  }
  // Si se ha caído el único que había, espera a su sustituto
  async #alguno() {
    while (!this.#obreros.length) {
      if (this.#cerrado || !this.porAbrir) throw new ErrorMotor('CAIDO');
      await new Promise(si => this.#cola.push(si));
    }
  }
  // Lo que haya que esperar a tener el PDF entero
  #todo() { this.#parcial.bajada.seguir(); return this.#completo; }
  // A todos los Workers. Lo que se les pida después ya sale con el cambio.
  async #aTodos(op, datos) {
    await this.#alguno();
    const r = await Promise.allSettled(this.#obreros.map(o => o.pedir(op, datos)));
    this.#hayLibre();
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
    try { if (this.#parcial) await this.#todo(); await this.#aTodos('fondo', { notas }); } catch (e) { if (e.codigo !== 'CAIDO') this.#fondo = antes; throw e; }
  }
  /** Un PDF nuevo, sin tocar lo abierto: guardar, copiarPaginas, unir, firmado. @returns {Promise<{bytes: Blob}>} */
  producir(op, datos) { return this.leer(op, datos); }

  /** El documento como se abrió. @returns {Promise<Blob>} */
  async bytes() { return this.#bytes ?? (this.#parcial.bajada.seguir(), this.#parcial.bajada.entero); }
  /** El mismo contenido en otro Blob, para los Workers que se abran después: el File de antes puede dejar de leerse. */
  cambiarFuente(blob) { this.#bytes = blob; }
  cerrar() { this.#cerrado = true; clearTimeout(this.#calma); this.#parcial?.bajada.cortar(); for (const o of this.#obreros) o.matar(); this.#obreros = []; for (const si of this.#cola.splice(0)) si(); }
}
