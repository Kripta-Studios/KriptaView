// SPDX-License-Identifier: AGPL-3.0-only
// Un trozo de letras/asia: contornos de letras chinas, japonesas o coreanas. `trozo` los lee y `fuente` hace con ellos una fuente OpenType
// que el motor sabe leer. Los hace asia/generar.mjs con las mismas funciones: quien codifica da los valores y quien descodifica los
// recibe, y así no pueden dejar de entenderse.
//
// Son números enteros. Cada bit se predice mezclando lo que ha pasado antes en varios contextos y se escribe con un codificador
// aritmético, como en los compresores PAQ. Todas las cuentas son con enteros: sale igual en todos los navegadores.

const MARCA = [0x4B, 0x41, 1];   // «KA» y la versión del formato
const ESTIRA = new Int16Array(4096), APLASTA = new Uint16Array(4096), TASA = new Uint16Array(256);
{
  // 4096 / (1 + e^(-x/256)), por tramos: con Math.exp no hay garantía de que dé lo mismo en todas partes
  const t = [1, 2, 3, 6, 10, 16, 27, 45, 73, 120, 194, 310, 488, 747, 1101, 1546, 2047, 2549, 2994, 3348, 3607, 3785, 3901, 3975, 4022,
    4050, 4068, 4079, 4085, 4089, 4092, 4093, 4094];
  for (let i = 0, p = 0; i < 4096; i++) {
    const x = Math.min(Math.max(i - 2048, -2047), 2047), k = (x >> 7) + 16, w = x & 127;
    APLASTA[i] = t[k] * (128 - w) + t[k + 1] * w + 64 >> 7;
    for (; p <= APLASTA[i]; p++) ESTIRA[p] = x;
    if (i === 4095) for (; p < 4096; p++) ESTIRA[p] = 2047;
  }
  for (let n = 0; n < 256; n++) TASA[n] = 65536 / (n + 1.6);
}
const N = 8, BITS = 20, LIMITE = 250;   // contextos por bit, sitios de la tabla (2^20) y cuánto se fía de lo de antes

/** Los bits, uno a uno. Con `entrada` (Uint8Array), los lee y no mira el valor que se le da; sin ella, los escribe en `salida`. */
class Codigo {
  constructor(entrada) {
    this.e = entrada; this.salida = []; this.p = 0; this.a = 0; this.z = -1 >>> 0; this.x = 0;
    if (entrada) for (let i = 0; i < 4; i++) this.x = (this.x << 8 | entrada[this.p++]) >>> 0;
    this.prob = new Uint16Array(1 << BITS).fill(32768); this.veces = new Uint8Array(1 << BITS);
    this.pesos = new Int32Array(1024 * N).fill(18000); this.h = new Int32Array(N); this.en = new Int32Array(N); this.st = new Int32Array(N);
  }
  /** Un bit en el nodo `nodo` de su árbol; `grupo`, qué pesos. Los contextos están en this.h. */
  bit(nodo, grupo, valor) {
    const { h, en, st, prob, veces, pesos } = this, w = (grupo & 1023) * N;
    let s = 0;
    for (let i = 0; i < N; i++) {
      let k = Math.imul(h[i] + Math.imul(nodo, 0x2F0B4C47), 0x9E3779B1); k ^= k >>> 15;
      en[i] = k = Math.imul(k, 0x85EBCA6B) >>> 32 - BITS;
      s += Math.imul(st[i] = ESTIRA[prob[k] >> 4], pesos[w + i]) >> 8;
    }
    s >>= 8;
    const p = Math.min(4095, Math.max(1, APLASTA[Math.min(Math.max(s, -2047), 2047) + 2048]));
    const m = (this.a + Math.floor((this.z - this.a) / 4096) * p) >>> 0;
    const b = this.e ? +(this.x <= m) : valor;
    if (b) this.z = m; else this.a = m + 1 >>> 0;
    while (((this.a ^ this.z) & 0xff000000) === 0) {
      if (this.e) this.x = (this.x << 8 | (this.p < this.e.length ? this.e[this.p++] : 0)) >>> 0; else this.salida.push(this.z >>> 24);
      this.a = this.a << 8 >>> 0; this.z = (this.z << 8 | 255) >>> 0;
    }
    const falla = Math.imul((b << 12) - p, 10);
    for (let i = 0; i < N; i++) {
      pesos[w + i] += Math.imul(st[i], falla) + 8192 >> 14;
      const k = en[i], v = prob[k], n = veces[k];
      prob[k] = v + (((b ? 65535 : 0) - v) * TASA[n] >> 16); if (n < LIMITE) veces[k] = n + 1;
    }
    return b;
  }
  acabar() { this.salida.push(this.a >>> 24, this.a >>> 16 & 255, this.a >>> 8 & 255, this.a & 255); return Uint8Array.from(this.salida); }
}

// Los trazos de un contorno: FIN; línea horizontal, vertical o inclinada; y curva, según salga y llegue en horizontal, en vertical o inclinada.
const FIN = 0, LINEA = 1, CURVA = 4, DIR = (dx, dy) => dy === 0 ? 0 : dx === 0 ? 1 : 2;
const cubo = v => v < 0 ? -(32 - Math.clz32(-v)) : 32 - Math.clz32(v);
const mezcla = (a, b, c = 0, d = 0) => Math.imul(Math.imul(Math.imul(a + 1, 0x2545F491) + b, 0x3C6EF372) + c, 0x1B873593) + d | 0;

class Modelo {
  constructor(entrada) { this.c = new Codigo(entrada); this.k = new Int32Array(8); this.va = new Uint8Array(3); this.q1 = this.q2 = 0; }

  /** Un entero con signo. `papel` dice qué es (menos de 200); a, el anterior en ese eje; las tres candidatas, lo que puede ser que valga. */
  numero(papel, valor, a, tipo, c1, c2, c3) {
    const { c } = this, h = c.h, q1 = this.q1, q2 = this.q2;
    const f0 = mezcla(1, papel), f1 = mezcla(2, papel, a), f2 = mezcla(3, papel, q1), f3 = mezcla(4, papel, tipo, cubo(q1) * 32 + cubo(a)), f4 = mezcla(5, papel, cubo(q1), q2);
    const m1 = Math.abs(c1), m2 = Math.abs(c2), m3 = Math.abs(c3), n1 = 32 - Math.clz32(m1), n2 = 32 - Math.clz32(m2), n3 = 32 - Math.clz32(m3);
    let v1 = 1, v2 = 1, v3 = 1, nodo = 1;
    // cada bit, con lo que diría cada candidata mientras coincida con lo que ya se ha dicho
    const bit = (sitio, b, e1, e2, e3) => {
      h[0] = f0; h[1] = f1; h[2] = f2; h[3] = f3; h[4] = f4;
      const d1 = v1 ? e1 : 2, d2 = v2 ? e2 : 2, d3 = v3 ? e3 : 2, s = Math.imul(nodo, -0x2F0B4C47);
      h[5] = mezcla(6, papel, d1 * 9 + d2 * 3 + d3, sitio) + s; h[6] = mezcla(7, papel, d1 * 64 + sitio, n1) + s; h[7] = mezcla(8, papel, d2 * 3 + d3, mezcla(sitio, n2, n3)) + s;
      const r = c.bit(nodo, papel * 5 + (sitio < 2 ? 0 : sitio < 20 ? 1 : 2) + (d1 < 2 ? 0 : 2), b);
      if (d1 !== r) v1 = 0; if (d2 !== r) v2 = 0; if (d3 !== r) v3 = 0;
      nodo = nodo * 2 + r; return r;
    };
    const m = Math.abs(valor), n = 32 - Math.clz32(m);
    let r = 0;
    if (!bit(0, +(m === 0), +(m1 === 0), +(m2 === 0), +(m3 === 0))) {
      const signo = bit(1, +(valor < 0), +(c1 < 0), +(c2 < 0), +(c3 < 0));
      let k = 1; while (k < 18 && bit(1 + k, +(n > k), +(n1 > k), +(n2 > k), +(n3 > k))) k++;
      nodo = 65536 + 16 * k + signo; r = 1;
      for (let i = k - 2; i >= 0; i--) { r = r << 1 | bit(20 + i, m >> i & 1, m1 >> i & 1, m2 >> i & 1, m3 >> i & 1); }
      if (signo) r = -r;
    }
    this.q2 = q1; this.q1 = r;
    return r;
  }
  tipo(valor, n, cerrado, otro) {
    const { c, k } = this, h = c.h, t = k[0] | k[1] << 4, u = t | k[2] << 8 | k[3] << 12;
    h[0] = mezcla(20, k[0]); h[1] = mezcla(21, t, cerrado); h[2] = mezcla(22, t | k[2] << 8, cerrado); h[3] = mezcla(23, u, cerrado); h[4] = mezcla(24, u, k[4] | k[5] << 4);
    h[5] = mezcla(25, Math.min(n, 20), k[0], cerrado); h[6] = mezcla(26, otro, t, cerrado); h[7] = mezcla(27, k[0], cubo(this.q1), cubo(this.q2));
    let nodo = 1;
    for (let i = 3; i >= 0; i--) nodo = nodo * 2 + c.bit(nodo, 1000 + cerrado * 2 + (i === 3), valor >> i & 1);
    for (let i = 7; i > 0; i--) k[i] = k[i - 1];
    return k[0] = nodo - 16;
  }
}

/** Una letra: {avance, contornos: [{x, y, trazos}]}. Los contornos se cierran solos. */
function letra(m, g) {
  const lee = !g, r = { avance: 0, contornos: [] };
  m.q1 = m.q2 = 0;
  r.avance = m.numero(0, lee ? 0 : g.avance, m.avance ?? 1000, 0, m.avance ?? 1000, 1000, 500); m.avance = r.avance;
  const n = m.numero(1, lee ? 0 : g.contornos.length, 0, 0, 0, 0, 0);
  let X = 0, Y = 0, antes = [];
  for (let i = 0; i < n; i++) {
    const c = lee ? null : g.contornos[i], o = { x: 0, y: 0, trazos: [] };
    const j = Math.min(i, 3);
    o.x = X + m.numero(2 + j, lee ? 0 : c.x - X, X, 0, 0, 500 - X, 0); o.y = Y + m.numero(6 + j, lee ? 0 : c.y - Y, Y, 0, 0, 380 - Y, 0);
    let x = X = o.x, y = Y = o.y, ax = 0, ay = 0, bx = 0, by = 0, cx = 0, cy = 0;
    m.k.fill(15);
    const esta = [];
    for (let s = 0; ; s++) {
      const z = lee ? null : c.trazos[s], cerrado = (x === X) + 2 * (y === Y);
      let t = lee || !z ? FIN : z.length === 2 ? LINEA + DIR(z[0], z[1]) : CURVA + 3 * DIR(z[0], z[1]) + DIR(z[4], z[5]);
      t = m.tipo(t, s, cerrado, antes[s] ?? 15); esta.push(t);
      if (t === FIN) break;
      const p = m.k[1], e = (papel, v) => { const d = m.numero(papel, v, ax, p, -ax, X - x, -cx); x += d; cx = bx; bx = ax; ax = d; return d; };
      const f = (papel, v) => { const d = m.numero(papel, v, ay, p, -ay, Y - y, -cy); y += d; cy = by; by = ay; ay = d; return d; };
      if (t < CURVA) {
        const d = t - LINEA; o.trazos.push([d === 1 ? 0 : e(10 + t, z?.[0]), d === 0 ? 0 : f(14 + t, z?.[1])]);
      } else {
        const d = t - CURVA, a = Math.floor(d / 3), b = d % 3, w = [0, 0, 0, 0, 0, 0];
        if (a !== 1) w[0] = e(20 + d, z?.[0]); if (a !== 0) w[1] = f(30 + d, z?.[1]);
        w[2] = e(40 + d, z?.[2]); w[3] = f(50 + d, z?.[3]);
        if (b !== 1) w[4] = e(60 + d, z?.[4]); if (b !== 0) w[5] = f(70 + d, z?.[5]);
        o.trazos.push(w);
      }
    }
    antes = esta; r.contornos.push(o);
  }
  return r;
}

/** Un trozo: [{u, letra, girada}], por orden de carácter; `girada`, la forma para escribir en vertical, si tiene otra. */
export function trozo(entrada, v) {
  if (entrada && MARCA.some((x, i) => entrada[i] !== x)) throw new Error('No es un trozo de letras');
  const m = new Modelo(entrada?.subarray(MARCA.length)), n = m.numero(90, v?.length, 0, 0, 0, 0, 0), r = [];
  for (let i = 0, u = 0; i < n; i++) {
    const e = v?.[i], hay = (m.q1 = 0, m.numero(92, e ? +!!e.girada : 0, 0, 0, 0, 0, 0));
    u += m.numero(91, e ? e.u - u : 0, 0, 0, 1, 0, 0);
    r.push({ u, letra: letra(m, e?.letra), girada: hay ? letra(m, e?.girada) : null });
  }
  return entrada ? r : Uint8Array.from([...MARCA, ...m.c.acabar()]);
}

// ---------- de un trozo a una fuente OpenType, con lo justo para el motor ----------
class Bytes {
  constructor(n) { this.b = new Uint8Array(n); this.n = 0; }
  u8(...v) { if (this.n + v.length > this.b.length) { const b = new Uint8Array(2 * this.b.length + v.length); b.set(this.b); this.b = b; } for (const x of v) this.b[this.n++] = x; return this; }
  u16(...v) { for (const x of v) this.u8(x >> 8 & 255, x & 255); return this; }
  u32(...v) { for (const x of v) this.u16(x >>> 16, x & 65535); return this; }
  texto(t) { return this.u8(...Array.from(t, c => c.charCodeAt(0))); }
  bytes(v) { if (this.n + v.length > this.b.length) { const b = new Uint8Array(2 * this.b.length + v.length); b.set(this.b); this.b = b; } this.b.set(v, this.n); this.n += v.length; return this; }
  /** Un número en un contorno de CFF. */
  num(v) {
    if (v >= -107 && v <= 107) this.u8(v + 139);
    else if (v >= 108 && v <= 1131) this.u8(247 + (v - 108 >> 8), v - 108 & 255);
    else if (v <= -108 && v >= -1131) this.u8(251 + (-v - 108 >> 8), -v - 108 & 255);
    else this.u8(28, v >> 8 & 255, v & 255);
    return this;
  }
  get todo() { return this.b.subarray(0, this.n); }
}
/** La fuente con esas letras. @returns {Uint8Array} */
export function fuente(letras) {
  const glifos = [{ avance: 1000, contornos: [] }], cmap = new Bytes(16 * letras.length + 64), giros = [];
  for (const e of letras) { glifos.push(e.letra); if (e.girada) { giros.push([glifos.length - 1, glifos.length]); glifos.push(e.girada); } }
  const n = glifos.length, trazos = new Bytes(200 * n), en = [1];
  for (const g of glifos) {
    let x = 0, y = 0;
    trazos.num(g.avance);   // va delante de la primera orden (nota 5177, 3.1)
    for (const c of g.contornos) {
      trazos.num(c.x - x).num(c.y - y).u8(21); x = c.x; y = c.y;
      for (const t of c.trazos) { for (let i = 0; i < t.length; i += 2) { trazos.num(t[i]).num(t[i + 1]); x += t[i]; y += t[i + 1]; } trazos.u8(t.length === 2 ? 5 : 8); }
    }
    trazos.u8(14); en.push(trazos.n + 1);
  }
  // cabecera, nombre, un diccionario con el sitio de los contornos (op. 17), sin textos ni subrutinas, y los contornos
  const cff = new Bytes(trazos.n + 4 * n + 64).u8(1, 0, 4, 4).u16(1).u8(1, 1, 2, 75).u16(1).u8(1, 1, 7, 29).u32(4 + 6 + 11 + 4).u8(17).u16(0, 0);
  cff.u16(n).u8(4).u32(...en).bytes(trazos.todo);
  cmap.u16(0, 1, 3, 10).u32(12).u16(12, 0).u32(16 + 12 * letras.length, 0, letras.length);
  let g = 1; for (const e of letras) { cmap.u32(e.u, e.u, g); g += e.girada ? 2 : 1; }
  const hmtx = new Bytes(4 * n); for (const x of glifos) hmtx.u16(x.avance, 0);
  const tablas = [['CFF ', cff], ['cmap', cmap], ['head', new Bytes(54).u16(1, 0, 1, 0).u32(0, 0x5F0F3CF5).u16(0, 1000).u32(0, 0, 0, 0).u16(0, -200, 1000, 900, 0, 8, 2, 0, 0)],
    ['hhea', new Bytes(36).u16(1, 0, 880, -120, 0, 1000, 0, 0, 1000, 1, 0, 0, 0, 0, 0, 0, 0, n)], ['hmtx', hmtx], ['maxp', new Bytes(6).u16(0, 0x5000, n)]];
  if (giros.length) { // GSUB con un solo rasgo, 'vert', de una sustitución de una en una
    const v = new Bytes(64 + 4 * giros.length).u16(1, 0, 10, 30, 44, 1).texto('DFLT').u16(8, 4, 0, 0, 0xFFFF, 1, 0, 1).texto('vert').u16(8, 0, 1, 0, 1, 4, 1, 0, 1, 8);
    v.u16(2, 6 + 2 * giros.length, giros.length, ...giros.map(x => x[1]), 1, giros.length, ...giros.map(x => x[0]));
    tablas.splice(1, 0, ['GSUB', v]);
  }
  const f = new Bytes(12 + 16 * tablas.length + tablas.reduce((a, t) => a + t[1].n + 3, 0)).texto('OTTO').u16(tablas.length, 0, 0, 0);
  let sitio = 12 + 16 * tablas.length;
  for (const [t, b] of tablas) { f.texto(t).u32(0, sitio, b.n); sitio += b.n + 3 & ~3; }
  for (const [, b] of tablas) { f.bytes(b.todo); while (f.n & 3) f.u8(0); }
  return f.todo.slice();
}
