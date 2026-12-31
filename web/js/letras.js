// SPDX-License-Identifier: AGPL-3.0-only
// Las letras chinas, japonesas y coreanas de los PDF que no las llevan dentro. Se bajan del mismo servidor, a trozos y solo los que hacen
// falta; cada uno, una vez para todos los documentos abiertos. motor.js lo carga cuando el motor echa en falta alguna.
const VECES = [0, 600, 2000];   // ms de espera antes de cada intento
const dormir = ms => new Promise(si => setTimeout(si, ms));
const hechas = new Map(), haciendo = new Map();
let obrero, carpeta;

async function bajar(url) {
  for (const [i, ms] of VECES.entries()) {
    await dormir(ms);
    try { const r = await fetch(url); if (r.ok) return await r.arrayBuffer(); if (r.status === 404) break; } catch { if (!navigator.onLine && i) break; }
  }
  throw new Error(`No se ha podido bajar ${url}`);
}
function convertir(nombre, bytes) {
  if (!obrero) {
    obrero = new Worker(new URL('../motor/asia.js', import.meta.url), { type: 'module' });
    obrero.onmessage = ({ data }) => { const p = haciendo.get(data.nombre); haciendo.delete(data.nombre); if (data.fuente) p?.si(data.fuente); else p?.no(new Error('Trozo de letras roto')); };
    obrero.onerror = e => { e.preventDefault(); obrero.terminate(); obrero = null; for (const p of haciendo.values()) p.no(new Error('Sin Worker de letras')); haciendo.clear(); };
  }
  return new Promise((si, no) => { haciendo.set(nombre, { si, no }); obrero.postMessage({ nombre, bytes }, [bytes]); });
}
async function hacer(nombre) {
  carpeta ??= import('../letras/asia/carpeta.js').catch(e => { carpeta = null; throw e; });
  const { CARPETA, CORRIENTES } = await carpeta;
  if (nombre === 'mapa') return { nombre, corrientes: CORRIENTES, bytes: new Uint8Array(await bajar(new URL('../letras/asia/mapa.bin', import.meta.url))) };
  return { nombre, bytes: await convertir(nombre, await bajar(`${CARPETA}${nombre}.bin`)) };
}
/** Una fuente con un trozo de letras, o el mapa que dice en cuál está cada una. Falla si no se puede bajar; se puede volver a pedir. */
export function letras(nombre) {
  if (!hechas.has(nombre)) { const p = hacer(nombre); hechas.set(nombre, p); p.catch(() => hechas.delete(nombre)); }
  return hechas.get(nombre);
}
