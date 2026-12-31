// SPDX-License-Identifier: AGPL-3.0-only
// Parte Noto Sans CJK y Noto Serif CJK (OFL 1.1) en los trozos de letras/asia. Lo llama CMake.
// Uso: node generar.mjs BAJADO SALIDA. En BAJADO deja las cuatro colecciones, si no están ya; se comprueba su suma.
import fs from 'node:fs'; import path from 'node:path'; import os from 'node:os'; import { createHash } from 'node:crypto'; import { Worker, isMainThread, workerData, parentPort } from 'node:worker_threads';
import { Coleccion } from './cff.mjs'; import { trozo } from '../trozo.js';

// El orden de los estilos, el de kf_cara en el motor: palo seco o con serifa, y negrita
const DE = 'https://raw.githubusercontent.com/notofonts/noto-cjk/f8d157532fbfaeda587e826d4cd5b21a49186f7c/';
const ESTILOS = [['s', 'Sans/OTC/NotoSansCJK-Regular.ttc', 'b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a'], ['sn', 'Sans/OTC/NotoSansCJK-Bold.ttc', 'faa5f3656a78b2e2d450d27fe8382c778bc2b6bb5ea29c986664a6a435056ceb'], ['m', 'Serif/OTC/NotoSerifCJK-Regular.ttc', '5d9c31a059600193c9d7968a998bde886ccdc77e934006ad243b41794c496a7d'], ['mn', 'Serif/OTC/NotoSerifCJK-Bold.ttc', '1505ee3b9c0890fae6302ee0e9c6fd74d690f4a55a6ace1d9944f3f6352d622d']];
const CARA = { ja: 0, ko: 1, 'zh-Hans': 2, 'zh-Hant': 3 };   // la de cada idioma en las colecciones; es también su número en el mapa
const CORRIENTE = 256, RARO = 512;     // letras por trozo. Los de las raras, sin negrita: salen con el peso normal

// Los signos de las normas nacionales, o de sus formas verticales, que no están en Noto: se componen con otros suyos. De cada parte, el
// carácter, cuánto se mueve y, si no va entera, qué contornos (por su caja) y a qué escala.
const PUNTO = (x, y) => [0x2235, x, y, c => c[1] > 400 && c[0] < 400], BARRA = c => c[3] - c[1] > 600;
const COMPUESTAS = new Map([
  [0x205D, [[0xFE19, 0, 0]]], [0x22EE, [[0xFE19, 0, 0]]], [0x223C, [[0xFF5E, 0, 0]]],   // ⁝ ⋮ ∼
  [0x2252, [[0xFF1D, 0, 0], PUNTO(0, 80), PUNTO(528, -540)]],   // ≒
  [0x25C8, [[0x25C7, 0, 0], [0x25C6, 250, 190, null, 0.5]]],   // ◈
  [0x2081, [[0xB9, 0, -560]]], [0x2082, [[0xB2, 0, -560]]], [0x2083, [[0xB3, 0, -560]]], [0x2084, [[0x2074, 0, -560]]],   // ₁₂₃₄
  [0x2153, [[0xBD, 0, 0, BARRA], [0xB9, -20, -142], [0xB3, 500, -440]]], [0x2154, [[0xBD, 0, 0, BARRA], [0xB2, -10, -142], [0xB3, 500, -440]]],   // ⅓⅔
]);

const abrir = f => new Coleccion(fs.readFileSync(f));
// El último trazo de un contorno sobra si es la línea que lo cierra
function letra(c, gid) {
  const l = c.contorno(gid);
  for (const k of l.contornos) {
    let { x, y } = k; for (const t of k.trazos) for (let i = 0; i < t.length; i += 2) { x += t[i]; y += t[i + 1]; }
    if (x === k.x && y === k.y && k.trazos.at(-1)?.length === 2) k.trazos.pop();
  }
  l.contornos = l.contornos.filter(k => k.trazos.length);
  return l;
}
const caja = ({ x, y, trazos }) => { const c = [x, y, x, y]; for (const t of trazos) for (let i = 0; i < t.length; i += 2) { x += t[i]; y += t[i + 1]; c[0] = Math.min(c[0], x); c[1] = Math.min(c[1], y); c[2] = Math.max(c[2], x); c[3] = Math.max(c[3], y); } return c; };
function compuesta(c, cara, u) {
  const r = { avance: 0, contornos: [] };
  for (const [de, dx, dy, cuales, z = 1] of COMPUESTAS.get(u)) {
    const l = letra(c, cara.glifos.get(de)); r.avance ||= l.avance;
    for (const k of l.contornos.filter(k => !cuales || cuales(caja(k)))) {
      let { x, y } = k, a = Math.round(x * z), b = Math.round(y * z); const n = { x: a + dx, y: b + dy, trazos: [] };
      for (const t of k.trazos) n.trazos.push(t.map((d, i) => { if (i & 1) { y += d; const q = Math.round(y * z), e = q - b; b = q; return e; } x += d; const q = Math.round(x * z), e = q - a; a = q; return e; }));
      r.contornos.push(n);
    }
  }
  return r;
}

if (!isMainThread) {
  const { fichero, todo, trozos } = workerData, c = abrir(fichero);
  let otra;   // las pocas que solo tiene la de palo seco, o la que tiene serifa, salen de la otra
  for (;;) {
    const i = Atomics.add(workerData.turno, 0, 1), t = trozos[i];
    if (!t) break;
    const cara = c.caras[t.cara], v = t.letras.map(u => {
      if (COMPUESTAS.has(u)) return { u, letra: compuesta(c, cara, u), girada: null };
      if (!cara.glifos.has(u)) { otra ??= abrir(todo); return { u, letra: letra(otra, otra.caras[t.cara].glifos.get(u)), girada: null }; }
      const g = cara.glifos.get(u), w = cara.vertical.get(g);
      return { u, letra: letra(c, g), girada: w === undefined || w === g ? null : letra(c, w) };
    }), b = trozo(null, v);
    if (JSON.stringify(trozo(b)) !== JSON.stringify(v)) throw new Error(`El trozo ${i + 1} no se lee igual que se ha escrito`);
    parentPort.postMessage({ i, b });
  }
} else {
  const [,, bajado, salida] = process.argv, suma = b => createHash('sha256').update(b).digest('hex');
  fs.mkdirSync(bajado, { recursive: true });
  const ficheros = await Promise.all(ESTILOS.map(async ([, de, sha]) => {
    const f = path.join(bajado, path.basename(de));
    if (!fs.existsSync(f)) {
      const r = await fetch(DE + de); if (!r.ok) throw new Error(`${r.status} ${DE}${de}`);
      fs.writeFileSync(`${f}.parte`, new Uint8Array(await r.arrayBuffer())); fs.renameSync(`${f}.parte`, f);
    }
    if (suma(fs.readFileSync(f)) !== sha) throw new Error(`${f} no es el que se espera`);
    return f;
  }));
  const letras = ficheros.map(abrir), trozos = [], mapa = new Map();
  const poner = (u, r, t) => { if (!mapa.has(u)) mapa.set(u, [0, 0, 0, 0]); mapa.get(u)[r] = t; };   // 0, no está; si no, el trozo más uno
  const partir = (v, cara, tam) => { for (let i = 0; i < v.length; i += tam) { trozos.push({ cara, letras: v.slice(i, i + tam).sort((a, b) => a - b) }); for (const u of trozos.at(-1).letras) poner(u, cara, trozos.length); } };
  const igual = (u, a, b) => letras.every(c => c.caras[a].glifos.get(u) === c.caras[b].glifos.get(u));
  const hay = u => COMPUESTAS.has(u) || letras.some(c => c.caras[0].glifos.has(u));
  const orden = fs.readFileSync(path.join(import.meta.dirname, 'orden.txt'), 'utf8').trim().split('\n').map(l => { const [, nombre, n, resto] = /^(\S+) (\d+) (.*)$/s.exec(l), v = Array.from(resto, x => x.codePointAt(0)).filter(u => hay(u) && !COMPUESTAS.has(u)); v.splice(v.indexOf(0x2026), 0, ...COMPUESTAS.keys()); return { cara: CARA[nombre], corrientes: v.slice(0, n), raros: v.slice(n) }; });
  for (const o of orden) partir(o.corrientes, o.cara, CORRIENTE);
  const corrientes = trozos.length;
  // De los raros, los que en otro idioma tienen la misma forma van una vez. Primero, los del chino, que tiene más.
  for (const o of [orden[2], orden[3], orden[0], orden[1]]) partir(o.raros.filter(u => {
    const de = mapa.get(u)?.findIndex((t, r) => t && igual(u, r, o.cara)) ?? -1;
    if (de >= 0) poner(u, o.cara, mapa.get(u)[de]);
    return de < 0;
  }), o.cara, RARO);
  // Lo que tiene la letra y no está en ninguna colección
  partir([...new Set(letras.flatMap(c => [...c.caras[2].glifos.keys()]))].filter(u => u > 32 && !mapa.has(u)).sort((a, b) => a - b), 2, RARO);
  if (trozos.length > 255) throw new Error('Más trozos de los que caben en el mapa');

  const total = createHash('sha256'), hechos = [];
  for (const [k, [estilo]] of ESTILOS.entries()) {
    const turno = new Int32Array(new SharedArrayBuffer(4)), n = Math.min(3, os.availableParallelism()), r = [], suyos = estilo.endsWith('n') ? trozos.slice(0, corrientes) : trozos;
    await Promise.all(Array.from({ length: n }, () => new Promise((si, no) => new Worker(new URL(import.meta.url), { workerData: { fichero: ficheros[k], todo: ficheros[k ^ 2], trozos: suyos, turno } }).on('message', m => { r[m.i] = m.b; }).on('error', no).on('exit', si))));
    r.forEach((b, i) => { total.update(b); hechos.push([`${estilo}${i + 1}.bin`, b]); });
    console.log(`${estilo}: ${r.length} trozos, ${r.reduce((a, b) => a + b.length, 0)} bytes; el mayor, ${Math.max(...r.map(b => b.length))}`);
  }
  // El mapa: por carácter, cuánto va desde el anterior (con 255, siguen tres bytes) y su trozo en cada idioma
  const m = []; let antes = 0;
  for (const u of [...mapa.keys()].sort((a, b) => a - b)) { const d = u - antes; antes = u; if (d < 255) m.push(d); else m.push(255, d >> 16, d >> 8 & 255, d & 255); m.push(...mapa.get(u)); }
  const carpeta = total.digest('hex').slice(0, 10);
  fs.rmSync(salida, { recursive: true, force: true });
  fs.mkdirSync(path.join(salida, carpeta), { recursive: true });
  fs.copyFileSync(path.join(import.meta.dirname, 'OFL.txt'), path.join(salida, 'OFL.txt'));
  for (const [f, b] of hechos) fs.writeFileSync(path.join(salida, carpeta, f), b);
  fs.writeFileSync(path.join(salida, 'mapa.bin'), Uint8Array.from(m));
  fs.writeFileSync(path.join(salida, 'carpeta.js'), `// La de los trozos: su nombre es la suma de lo que llevan.\nexport const CARPETA = new URL('./${carpeta}/', import.meta.url).href;\n// Cuántos trozos hay en negrita: los de las letras corrientes, que van primero.\nexport const CORRIENTES = ${corrientes};\n`);
  console.log(`${mapa.size} caracteres, ${trozos.length} trozos por estilo, ${carpeta}`);
}
