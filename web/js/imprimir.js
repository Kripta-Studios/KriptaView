// SPDX-License-Identifier: AGPL-3.0-only
// Imprimir: cada página, en una imagen a 200 puntos por pulgada, con los cambios que haya sin guardar.
import { app } from './contexto.js';
import { Motor } from './motor.js';
import { $, h, aviso, dialogo } from './base.js';
import { T, Tn } from './textos.js';
import { leerIntervalos } from './intervalos.js';

const PUNTOS = 200, PIXELES = 16e6;
let enMarcha = false;

export async function imprimir() {
  if (enMarcha) return;
  const { visor, doc, ed } = app, { paginas } = visor.vista;
  let cuales = Array.from({ length: paginas }, (_, i) => i);
  if (paginas > 1) {
    const actual = visor.vista.pagina + 1, campo = h('input', { value: `1-${paginas}`, inputMode: 'text', autocomplete: 'off', 'aria-label': T('Páginas') }), error = h('p', { className: 'error', role: 'alert' });
    const poner = s => { campo.value = s; error.textContent = ''; campo.focus(); };
    const d = dialogo({ titulo: T('Imprimir'), clase: 'pregunta', foco: campo, botones: [[T('Cancelar'), ''], [T('Imprimir'), 'si', true]],
      cuerpo: [h('label', {}, T('Páginas del PDF, de 1 a %d', paginas), campo), h('div', { className: 'linea' }, h('button', { type: 'button', className: 'texto', onclick: () => poner(`1-${paginas}`) }, T('Todas')), h('button', { type: 'button', className: 'texto', onclick: () => poner(String(actual)) }, T('Página actual'))), error] });
    d.e.querySelector('form').addEventListener('submit', e => { try { cuales = leerIntervalos(campo.value, paginas); } catch (x) { e.preventDefault(); error.textContent = T(x.message); } });
    if (await d.fin !== 'si') return;
  }
  enMarcha = true;
  const papel = $('papel'), direcciones = [], recoger = () => { papel.replaceChildren(); direcciones.splice(0).forEach(u => URL.revokeObjectURL(u)); };
  let motor;
  try {
    aviso(T('Preparando la impresión…'), 0);
    // Aparte: el visor sigue libre, y salen también las notas y los campos sin guardar.
    motor = await Motor.abrir(ed.vacia ? await visor.motor.bytes() : await app.conLosCambios(), doc.clave, { obreros: 1 });
    for (const [i, p] of cuales.entries()) {
      if (app.doc !== doc) return recoger();
      // El tamaño de cada una puede no saberse aún: se espera a que el Worker lo mida.
      while (motor.info.sabidos <= p) await new Promise(si => motor.addEventListener('tamanos', si, { once: true }));
      const w = motor.info.tam[2 * p], a = motor.info.tam[2 * p + 1], z = Math.min(PUNTOS / 72, Math.sqrt(PIXELES / (w * a))), ancho = Math.max(1, Math.round(w * z)), alto = Math.max(1, Math.round(a * z));
      const m = await motor.pintar({ pagina: p, ancho, alto, x: 0, y: 0, w: ancho, h: alto, giro: visor.vista.giro, tema: 0, esperar: true }).catch(() => { throw 'No se pudo dibujar una página para imprimir.'; });
      const c = h('canvas', { width: m.width, height: m.height }); c.getContext('bitmaprenderer').transferFromImageBitmap(m);
      direcciones.push(URL.createObjectURL(await new Promise(si => c.toBlob(si))));
      const e = h('img', { src: direcciones.at(-1), alt: '' }); papel.append(e); await e.decode();
      if (cuales.length > 1) aviso(T('Preparando la impresión… %d de %d', i + 1, cuales.length), 0);
    }
    aviso('');
    addEventListener('afterprint', () => setTimeout(recoger, 1000), { once: true });
    print();
  } catch (e) { recoger(); aviso(T(typeof e === 'string' ? e : 'No se pudo completar la impresión.')); } finally { motor?.cerrar(); enMarcha = false; }
}
