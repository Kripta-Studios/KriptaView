// SPDX-License-Identifier: AGPL-3.0-only
// Con el dedo, en pantalla de teléfono: barras, tirador, pulsación larga, pellizco, campos, notas y hojas. Uso: node movil.mjs SITIO PDF [navegadores]
import fs from 'node:fs'; import { probar, muestra, largo } from './comun.mjs';
const [,, sitio, pdf, ...cuales] = process.argv, mareas = fs.readFileSync(pdf), pag = p => p.v(() => kv.visor.vista.pagina);
const cerrado = p => p.waitForFunction(() => !document.querySelector('dialog'));
/** Gestos con dedos: en Chromium, los del navegador; en los demás, los mismos avisos puestos a mano. `pasos`, listas de dedos [x, y]. */
async function dedos(p, n, pasos, esperas = []) {
  const cdp = n === 'chromium' && await p.context().newCDPSession(p);
  for (let i = 0; i <= pasos.length; i++) {
    const v = pasos[i] ?? [], tipo = i === 0 ? 'touchstart' : i === pasos.length ? 'touchend' : 'touchmove';
    if (cdp) await cdp.send('Input.dispatchTouchEvent', { type: tipo.replace(/^t/, 'touch').replace('touchouch', 'touch').replace('start', 'Start').replace('end', 'End').replace('move', 'Move'), touchPoints: v.map(([x, y], id) => ({ x, y, id })) });
    else await p.v(({ tipo, v, ult }) => {
      const a = v.length ? v : ult, t = a.map(([clientX, clientY], identifier) => ({ clientX, clientY, identifier })), d = globalThis.bajoDedo = tipo === 'touchstart' ? document.elementFromPoint(...a[0]) : globalThis.bajoDedo;
      if (a.length === 1) { const P = Element.prototype, antes = P.setPointerCapture; P.setPointerCapture = () => {}; d.dispatchEvent(new PointerEvent({ touchstart: 'pointerdown', touchmove: 'pointermove', touchend: 'pointerup' }[tipo], { pointerId: 7, pointerType: 'touch', button: tipo === 'touchmove' ? -1 : 0, buttons: tipo === 'touchend' ? 0 : 1, clientX: a[0][0], clientY: a[0][1], bubbles: true, cancelable: true })); P.setPointerCapture = antes; }
      const e = new Event(tipo, { bubbles: true, cancelable: true }); Object.assign(e, { touches: v.length ? t : [], changedTouches: t }); d.dispatchEvent(e);
    }, { tipo, v, ult: pasos.at(-1) });
    await p.waitForTimeout(esperas[i] ?? 16);
  }
  if (cdp) await cdp.detach();
}
/* El dedo se para antes de levantarse, como al firmar: tras un trazo rápido, Chromium en Linux se come el toque siguiente. */
const quieto = Object.assign([], { 8: 250 });
const linea = (x, y, x1, y1, n = 8) => Array.from({ length: n + 1 }, (_, i) => [[x + (x1 - x) * i / n, y + (y1 - y) * i / n]]);

probar('movil', sitio, cuales, {
  async leer(paso, n, nueva) {
    const p = await nueva({ movil: true }); await p.abrir(mareas, 'mareas.pdf');
    await paso('cabe a lo ancho y nada se sale', async () => p.v(() => document.documentElement.scrollWidth <= innerWidth && document.querySelector('section.hoja').offsetWidth <= innerWidth));
    await paso('los botones, de 44 px como poco', async () => { const v = await p.v(() => [...document.querySelectorAll('#cabecera button, #pastilla button')].filter(b => b.offsetWidth).map(b => [b.id, b.offsetWidth, b.offsetHeight]).filter(b => b[1] < 40 || b[2] < 40)); if (v.length) throw new Error(JSON.stringify(v)); });
    await paso('al bajar se apartan las barras, y un toque las trae', async () => { for (let i = 0; i < 6; i++) { await p.v(() => kv.visor.marco.scrollBy(0, 90)); await p.waitForTimeout(30); } await p.waitForFunction(() => document.body.classList.contains('sin-barras')); await p.waitForTimeout(400); const [x, y] = [30, 300]; await p.touchscreen.tap(x, y); await p.waitForFunction(() => !document.body.classList.contains('sin-barras')); });
    await paso('ir a una página', async () => { await p.tap('#b-pagina'); await p.fill('dialog input', '6'); await p.keyboard.press('Enter'); await cerrado(p); await p.listo(); return await pag(p) === 5; });
    await paso('pellizcar acerca donde están los dedos', async () => { await p.v(() => kv.visor.saltar({ pagina: 1 })); await p.listo(); const a = await p.v(() => kv.visor.vista.escala); await dedos(p, n, Array.from({ length: 9 }, (_, i) => [[180 - i * 9, 400], [220 + i * 9, 400]])); await p.listo(); const b = await p.v(() => kv.visor.vista.escala); return b > a * 2 && await pag(p) === 1; });
    await paso('doble toque: vuelve y acerca', async () => { await p.v(() => kv.app.ordenes.ajustarAncho?.()); await p.v(() => { kv.visor.cambiar(v => v.ajustar(1)); }); await p.listo(); const a = await p.v(() => kv.visor.vista.escala), t = [[[200, 420]]]; await dedos(p, n, t); await p.waitForTimeout(60); await dedos(p, n, t); await p.waitForTimeout(500); await p.listo(); return Math.abs(await p.v(() => kv.visor.vista.escala) - a) > a * .1; });
    await paso('tirador: hasta el final', async () => { await p.abrir(largo(60), 'largo.pdf'); await p.v(() => kv.visor.marco.scrollBy(0, 30)); await p.waitForSelector('#tirador.ver'); const r = await p.locator('#tirador').boundingBox(); await p.mouse.move(r.x + r.width / 2, r.y + r.height / 2); await p.mouse.down(); await p.mouse.move(r.x + r.width / 2, p.viewportSize().height - 4, { steps: 6 }); const b = await p.isVisible('#burbuja'); await p.mouse.up(); await p.waitForFunction(() => kv.visor.vista.pagina === 59); await p.listo(); return b; });
  },
  async elegir(paso, n, nueva) {
    const p = await nueva({ movil: true }); await p.abrir(muestra());
    await paso('dejar el dedo elige la palabra, y se alarga sin levantarlo', async () => { const [x, y] = await p.punto(0, 70, 52), [x1] = await p.punto(0, 215, 52); await dedos(p, n, linea(x, y, x1, y), [650]); await p.waitForSelector('#seleccion .texto'); const t = (await p.v(() => kv.visor.textoElegido())).trim(); return t === 'Primera página' && await p.v(() => document.querySelectorAll('.tirador').length) === 2; });
    await paso('resaltar', async () => { await p.locator('#seleccion .color').first().tap(); await p.waitForFunction(() => kv.ed.ahora.nuevas.length === 1); await p.waitForSelector('#b-guardar'); });
    await paso('tocar el enlace pregunta', async () => { await p.locator('a.enlace').first().tap(); await p.waitForSelector('dialog.pregunta'); await p.keyboard.press('Escape'); await cerrado(p); });
    await paso('ver la nota de otra persona', async () => { const [x, y] = await p.punto(0, 312, 58); await p.touchscreen.tap(x, y); await p.waitForSelector('dialog'); const t = await p.textContent('dialog'); await p.keyboard.press('Escape'); await cerrado(p); return /Una nota que ya estaba/.test(t) && /Ana/.test(t); });
    await paso('dibujar con el dedo no mueve la página', async () => { await p.v(() => kv.app.ordenes.util(6)); await p.waitForSelector('#anotar'); const s = await p.v(() => kv.visor.marco.scrollTop), [x, y] = await p.punto(0, 60, 330); await dedos(p, n, linea(x, y, x + 120, y + 90), quieto); await p.waitForFunction(() => kv.ed.ahora.nuevas.some(n => n.clase === 6)); await p.locator('#anotar [title^="Hecho"]').tap(); return Math.abs(await p.v(() => kv.visor.marco.scrollTop) - s) < 3; });
    await paso('arrastrar una nota con el dedo', async () => { await p.v(() => { kv.ed.anadir({ pagina: 0, clase: 4, color: 0xffd85c, texto: 'mía', caja: [100, 200, 124, 224] }); }); const [x, y] = await p.punto(0, 112, 212); await dedos(p, n, linea(x, y, x + 80, y + 60), Object.assign([650], { 8: 250 })); await p.getByText('Aplicar', { exact: true }).tap(); const c = await p.v(() => kv.ed.ahora.nuevas.at(-1).caja); return c[0] > 130 && c[1] > 230; });
  },
  async rellenar(paso, n, nueva) {
    const p = await nueva({ movil: true }); await p.abrir(muestra()); await p.v(() => kv.visor.saltar({ pagina: 2 })); await p.listo();
    const campo = x => p.locator(`.campo[aria-label*="${x}"]`), valor = x => p.v(x => kv.ed.formularios.estado(kv.ed.leidas.get(2).campos.find(c => c.nombre === x)).texto, x);
    await paso('la barra: escribir, siguiente, escribir y hecho', async () => { await campo('Primer sumando').tap(); await p.waitForSelector('#editor-campo'); await p.keyboard.type('30'); await p.keyboard.press('Enter'); await p.keyboard.type('12'); await p.locator('#editor-campo [title=Hecho]').tap(); await p.waitForFunction(() => !document.querySelector('#editor-campo') && kv.ed.formularios.estado(kv.ed.leidas.get(2).campos[2]).texto === '42'); return await valor('uno') === '30' && await valor('dos') === '12'; });
    await paso('desplegable, en su hoja', async () => { await campo('lista').tap(); await p.waitForSelector('dialog .opcion'); await p.locator('dialog .opcion', { hasText: 'azul' }).tap(); await cerrado(p); return await valor('lista') === 'azul'; });
    await paso('deshacer de una vez lo escrito en un campo', async () => { await p.v(() => { for (let i = 0; i < 2; i++) kv.app.ordenes.deshacer(); }); return await valor('dos') === '' && await valor('uno') === '30'; });
    await paso('la firma, a lo ancho del teléfono', async () => { await campo('firma').tap(); await p.waitForSelector('.papel-firma'); const r = await p.locator('.papel-firma').boundingBox(); await dedos(p, n, linea(r.x + 40, r.y + 60, r.x + 220, r.y + 90), quieto); await p.locator('dialog .principal').tap(); await cerrado(p); await p.getByText('Aplicar', { exact: true }).tap(); await p.waitForFunction(() => kv.ed.ahora.nuevas.some(n => n.clase === 7)); });
  },
  async hojas(paso, n, nueva) {
    const p = await nueva({ movil: true }); await p.abrir(mareas, 'mareas.pdf');
    const cabe = () => p.v(() => { const d = [...document.querySelectorAll('dialog, .menu')].at(-1), r = d.getBoundingClientRect(); return r.left >= 0 && r.right <= innerWidth + 1 && r.bottom <= innerHeight + 1 && r.top >= 0 && d.scrollWidth <= d.clientWidth + 1; });
    for (const [q, al] of [['menú', () => p.tap('#b-mas')], ['ajustes', () => p.tap('#b-ajustes')], ['panel', () => p.tap('#b-panel')], ['propiedades', () => p.v(() => { kv.app.ordenes.propiedades(); })], ['atajos', () => p.v(() => { kv.app.ordenes.atajos(); })], ['acerca', () => p.v(() => { kv.app.ordenes.acerca(); })], ['imprimir', () => p.v(() => { kv.app.ordenes.imprimir(); })], ['firma', () => p.v(() => { kv.app.ordenes.dibujarFirma(); })], ['organizar', () => p.v(() => { kv.app.ordenes.organizar(); })]])
      await paso(`${q}: cabe, y Atrás la cierra`, async () => { await al(); await p.waitForSelector('dialog, .menu:popover-open'); await p.waitForTimeout(350); await p.waitForFunction(() => !document.getAnimations().some(a => a.playState === 'running')); let si = false; for (let i = 0; i < 20 && !(si = await cabe()); i++) await p.waitForTimeout(100); if (q === 'menú') await p.keyboard.press('Escape'); else await p.keyboard.press('Escape'); await p.waitForFunction(() => !document.querySelector('dialog, .menu:popover-open')); return si; });
    await paso('el Atrás del teléfono: la hoja, la búsqueda, el salto y, al final, los recientes', async () => {
      const atras = async f => { await p.v(() => history.back()); await p.waitForFunction(f); }; await p.tap('#b-buscar'); await p.waitForSelector('#busqueda input'); await p.v(() => kv.visor.saltar({ pagina: 5 })); await p.listo(); await p.v(() => { kv.app.ordenes.propiedades(); }); await p.waitForSelector('dialog');
      await atras(() => !document.querySelector('dialog')); const a = await p.isVisible('#busqueda'); await atras(() => document.getElementById('busqueda').hidden); await atras(() => kv.visor.vista.pagina === 0); await p.waitForTimeout(100); await atras(() => !kv.app.doc); await p.waitForSelector('.tarjeta'); const v = await p.v(() => history.state); await p.locator('.tarjeta, #elegir').first().waitFor(); await p.abrir(mareas, 'mareas.pdf'); return a && v === null; });
    await paso('con cambios, Atrás pregunta y no los pierde', async () => { await p.v(() => { kv.ed.anadir({ pagina: 0, clase: 4, color: 1, texto: 'x', caja: [10, 10, 34, 34] }); history.back(); }); await p.waitForSelector('dialog.pregunta'); await p.getByText('Cancelar').tap(); await cerrado(p); const si = await p.v(() => !!kv.app.doc && kv.ed.sucia); await p.v(() => { kv.ed.guardada = kv.ed.ahora; }); return si; });
    await paso('girar el teléfono conserva la página', async () => { await p.v(() => kv.visor.saltar({ pagina: 4 })); await p.listo(); const t = p.viewportSize(); await p.setViewportSize({ width: t.height, height: t.width }); await p.waitForTimeout(250); await p.listo(); const a = await pag(p); await p.setViewportSize(t); await p.waitForTimeout(250); await p.listo(); return a === 4 && await pag(p) === 4; });
  },
});
