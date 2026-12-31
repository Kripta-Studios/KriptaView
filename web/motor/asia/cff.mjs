// SPDX-License-Identifier: AGPL-3.0-only
// Lee lo que generar.mjs necesita de una colección OpenType con CFF (Noto Sans CJK y Noto Serif CJK): qué glifo tiene cada carácter en
// cada cara, su forma vertical, su avance y su contorno. Solo para preparar los trozos: no viaja con la web.

const latin = (b, o, n) => String.fromCharCode(...b.subarray(o, o + n));

export class Coleccion {
  constructor(bytes) {
    this.b = bytes; this.v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    if (latin(bytes, 0, 4) !== 'ttcf') throw new Error('No es una colección OpenType');
    this.caras = Array.from({ length: this.v.getUint32(8) }, (_, i) => this.#cara(this.v.getUint32(12 + 4 * i)));
    this.#cff(this.caras[0].tablas['CFF ']);
  }
  #cara(base) {
    const tablas = {}, n = this.v.getUint16(base + 4);
    for (let i = 0; i < n; i++) { const e = base + 12 + 16 * i; tablas[latin(this.b, e, 4)] = this.v.getUint32(e + 8); }
    return { tablas, nombre: this.#nombre(tablas.name), glifos: this.#cmap(tablas.cmap), vertical: this.#vert(tablas.GSUB) };
  }
  #nombre(o) {
    for (let i = 0, n = this.v.getUint16(o + 2), s = o + this.v.getUint16(o + 4); i < n; i++) {
      const e = o + 6 + 12 * i;
      if (this.v.getUint16(e) === 3 && this.v.getUint16(e + 6) === 6) return latin(this.b, s + this.v.getUint16(e + 10), this.v.getUint16(e + 8)).replaceAll('\0', '');
    }
  }
  #cmap(o) {
    const m = new Map();
    for (let i = 0; i < this.v.getUint16(o + 2); i++) {
      const s = o + this.v.getUint32(o + 8 + 8 * i);
      if (this.v.getUint16(s) !== 12) continue;
      for (let k = 0, n = this.v.getUint32(s + 12); k < n; k++) {
        const g = s + 16 + 12 * k, a = this.v.getUint32(g), z = this.v.getUint32(g + 4), id = this.v.getUint32(g + 8);
        for (let u = a; u <= z; u++) m.set(u, id + u - a);
      }
      return m;
    }
    throw new Error('Sin cmap de 32 bits');
  }
  #cobertura(o) {
    const r = [], n = this.v.getUint16(o + 2);
    if (this.v.getUint16(o) === 1) for (let i = 0; i < n; i++) r.push(this.v.getUint16(o + 4 + 2 * i));
    else for (let i = 0; i < n; i++) for (let g = this.v.getUint16(o + 4 + 6 * i), z = this.v.getUint16(o + 6 + 6 * i); g <= z; g++) r.push(g);
    return r;
  }
  #vert(o) {
    const m = new Map(), u = p => this.v.getUint16(p), rasgos = o + u(o + 6), listas = o + u(o + 8);
    for (let i = 0; i < u(rasgos); i++) {
      if (latin(this.b, rasgos + 2 + 6 * i, 4) !== 'vert') continue;
      const r = rasgos + u(rasgos + 6 + 6 * i);
      for (let k = 0; k < u(r + 2); k++) {
        const l = listas + u(listas + 2 + 2 * u(r + 4 + 2 * k));
        for (let s = 0; s < u(l + 4); s++) {
          let t = l + u(l + 6 + 2 * s), tipo = u(l);
          if (tipo === 7) { tipo = u(t + 2); t += this.v.getUint32(t + 4); }
          if (tipo !== 1) continue;
          const c = this.#cobertura(t + u(t + 2)), forma = u(t);
          c.forEach((g, j) => { if (!m.has(g)) m.set(g, forma === 1 ? g + u(t + 4) & 0xffff : u(t + 6 + 2 * j)); });
        }
      }
      break;
    }
    return m;
  }

  // ---------- CFF (notas técnicas 5176 y 5177 de Adobe) ----------
  #indice(p) {
    const n = this.v.getUint16(p), t = n && this.b[p + 2], en = i => { let v = 0; for (let k = 0; k < t; k++) v = v * 256 + this.b[p + 3 + i * t + k]; return v; };
    const base = p + 2 + (n ? 1 + (n + 1) * t : 0) - 1;
    return { n, de: i => this.b.subarray(base + en(i), base + en(i + 1)), fin: n ? base + en(n) : p + 2 };
  }
  #dic(b) {
    const d = {}, st = [];
    for (let p = 0; p < b.length;) {
      const v = b[p++];
      if (v >= 32 && v <= 246) st.push(v - 139);
      else if (v >= 247 && v <= 250) st.push((v - 247) * 256 + b[p++] + 108);
      else if (v >= 251 && v <= 254) st.push(-(v - 251) * 256 - b[p++] - 108);
      else if (v === 28) { st.push((b[p] << 24 >> 16) | b[p + 1]); p += 2; }
      else if (v === 29) { st.push(b[p] << 24 | b[p + 1] << 16 | b[p + 2] << 8 | b[p + 3]); p += 4; }
      else if (v === 30) { while ((b[p] & 15) !== 15 && b[p] >> 4 !== 15) p++; p++; st.push(NaN); }
      else { d[v === 12 ? 1200 + b[p++] : v] = st.slice(); st.length = 0; }
    }
    return d;
  }
  #cff(o) {
    const nombres = this.#indice(o + this.b[o + 2]), tops = this.#indice(nombres.fin), textos = this.#indice(tops.fin), top = this.#dic(tops.de(0));
    this.gsubrs = this.#indice(textos.fin); this.letras = this.#indice(o + top[17][0]);
    const fds = this.#indice(o + top[1236][0]);
    this.fd = Array.from({ length: fds.n }, (_, i) => {
      const [tam, en] = this.#dic(fds.de(i))[18], p = this.#dic(this.b.subarray(o + en, o + en + tam));
      return { subrs: p[19] ? this.#indice(o + en + p[19][0]) : { n: 0 }, normal: p[20]?.[0] ?? 0, base: p[21]?.[0] ?? 0 };
    });
    const s = o + top[1237][0]; this.cual = new Uint8Array(this.letras.n);
    if (this.b[s] === 0) this.cual.set(this.b.subarray(s + 1, s + 1 + this.letras.n));
    else for (let i = 0, n = this.v.getUint16(s + 1); i < n; i++) this.cual.fill(this.b[s + 5 + 3 * i], this.v.getUint16(s + 3 + 3 * i), this.v.getUint16(s + 6 + 3 * i));
  }
  /** {avance, contornos: [[x, y, …trazos]]}; cada trazo, [dx, dy] o [dx1, dy1, dx2, dy2, dx3, dy3], cada par desde el anterior. */
  contorno(gid) {
    const fd = this.fd[this.cual[gid]], st = [], contornos = [];
    let x = 0, y = 0, guias = 0, ancho = null, c = null, fin = false;
    const sesgo = n => n < 1240 ? 107 : n < 33900 ? 1131 : 32768;
    const quitar = sobra => { if (ancho === null) ancho = sobra ? fd.base + st.shift() : fd.normal; };
    const mover = (dx, dy) => { x += dx; y += dy; contornos.push(c = { x, y, trazos: [] }); };
    const linea = (dx, dy) => { x += dx; y += dy; c.trazos.push([dx, dy]); };
    const curva = (...v) => { x += v[0] + v[2] + v[4]; y += v[1] + v[3] + v[5]; c.trazos.push(v); };
    const correr = (b, prof) => {
      if (prof > 10) throw new Error('Subrutinas sin fin');
      for (let p = 0; p < b.length && !fin;) {
        const v = b[p++];
        if (v >= 32 && v <= 246) st.push(v - 139);
        else if (v >= 247 && v <= 250) st.push((v - 247) * 256 + b[p++] + 108);
        else if (v >= 251 && v <= 254) st.push(-(v - 251) * 256 - b[p++] - 108);
        else if (v === 28) { st.push((b[p] << 24 >> 16) | b[p + 1]); p += 2; }
        else if (v === 255) { st.push((b[p] << 24 | b[p + 1] << 16 | b[p + 2] << 8 | b[p + 3]) / 65536); p += 4; }
        else if (v === 10 || v === 29) { const s = v === 10 ? fd.subrs : this.gsubrs; correr(s.de(st.pop() + sesgo(s.n)), prof + 1); }
        else if (v === 11) return;
        else {
          if ([1, 3, 18, 23].includes(v)) { quitar(st.length & 1); guias += st.length >> 1; }
          else if (v === 19 || v === 20) { quitar(st.length & 1); guias += st.length >> 1; p += guias + 7 >> 3; }
          else if (v === 21) { quitar(st.length > 2); mover(st[0], st[1]); }
          else if (v === 22) { quitar(st.length > 1); mover(st[0], 0); }
          else if (v === 4) { quitar(st.length > 1); mover(0, st[0]); }
          else if (v === 14) { quitar(st.length > 0); fin = true; }
          else if (v === 5) for (let i = 0; i < st.length; i += 2) linea(st[i], st[i + 1]);
          else if (v === 6 || v === 7) st.forEach((d, i) => (v === 6) === !(i & 1) ? linea(d, 0) : linea(0, d));
          else if (v === 8) for (let i = 0; i < st.length; i += 6) curva(...st.slice(i, i + 6));
          else if (v === 24) { let i = 0; for (; i < st.length - 2; i += 6) curva(...st.slice(i, i + 6)); linea(st[i], st[i + 1]); }
          else if (v === 25) { let i = 0; for (; i < st.length - 6; i += 2) linea(st[i], st[i + 1]); curva(...st.slice(i, i + 6)); }
          else if (v === 26) { let i = st.length & 1, d = i ? st[0] : 0; for (; i < st.length; i += 4, d = 0) curva(d, st[i], st[i + 1], st[i + 2], 0, st[i + 3]); }
          else if (v === 27) { let i = st.length & 1, d = i ? st[0] : 0; for (; i < st.length; i += 4, d = 0) curva(st[i], d, st[i + 1], st[i + 2], st[i + 3], 0); }
          else if (v === 30 || v === 31) {
            for (let i = 0, h = v === 31; i + 4 <= st.length; i += 4, h = !h) {
              const z = st.length - i === 5 ? st[i + 4] : 0;
              if (h) curva(st[i], 0, st[i + 1], st[i + 2], z, st[i + 3]); else curva(0, st[i], st[i + 1], st[i + 2], st[i + 3], z);
            }
          } else throw new Error(`Orden ${v} de CFF que no se espera en el glifo ${gid}`);
          st.length = 0;
        }
      }
    };
    correr(this.letras.de(gid), 0);
    return { avance: ancho, contornos };
  }
}
