// SPDX-License-Identifier: AGPL-3.0-only
// Leer: lo que hace una persona, con ratón y teclado, en los tres navegadores. Uso: node uso.mjs SITIO PDF [navegadores]
import fs from 'node:fs'; import { probar, muestra } from './comun.mjs';
const [,, sitio, pdf, ...cuales] = process.argv, mareas = fs.readFileSync(pdf);
const pag = p => p.v(() => kv.visor.vista.pagina), tecla = async (p, k) => { await p.keyboard.press(k); await p.waitForTimeout(40); await p.listo(); };
const texto = async (p, s, k = 'aviso') => p.waitForFunction(([s, k]) => document.getElementById(k).textContent.includes(s), [s, k]);
probar('uso', sitio, cuales, {
  async abrir(paso, n, nueva) {
    const p = await nueva({ iniciar: () => { delete globalThis.showOpenFilePicker; } });
    await paso('vacío: lo dice y ofrece abrir', async () => await p.textContent('.vacio h1') === 'Aún no hay nada' && await p.isVisible('#elegir') && !await p.isVisible('#pastilla'));
    await paso('con el selector', async () => { const [f] = await Promise.all([p.waitForEvent('filechooser'), p.click('#elegir')]); await f.setFiles(pdf); await p.waitForFunction(() => kv.app.doc); await p.listo(); return await p.textContent('#titulo') === 'mareas.pdf' && /mareas\.pdf — KriptaView/.test(await p.title()); });
    await paso('página siguiente', async () => { await tecla(p, 'Control+PageDown'); return await pag(p) === 1; });
    await paso('ir a la 5', async () => { await p.fill('#pagina', '5'); await p.press('#pagina', 'Enter'); await p.listo(); return await pag(p) === 4; });
    await paso('una que no existe', async () => { await p.fill('#pagina', '99'); await p.press('#pagina', 'Enter'); await texto(p, 'No existe esa página'); await p.press('#pagina', 'Escape'); });
    await paso('«Volver a la página» y atrás', async () => { await p.v(() => kv.visor.saltar({ pagina: 7 })); await p.listo(); await p.click('#volver'); await p.listo(); return await pag(p) === 4; });
    await paso('acercar y ajustar', async () => { const a = await p.v(() => kv.visor.vista.escala); await tecla(p, 'Control+='); const b = await p.v(() => kv.visor.vista.escala); await tecla(p, 'Control+8'); return b > a && await p.v(() => document.querySelector('section.hoja').offsetHeight <= innerHeight); });
    await paso('escala escrita', async () => { await p.click('#b-zoom'); await p.fill('.entrada-zoom input', '137'); await p.keyboard.press('Enter'); await p.listo(); return Math.abs(await p.v(() => kv.visor.vista.escala) - 1.37) < .01 && !await p.v(() => document.querySelector('.menu')); });
    await paso('girar', async () => { await p.focus('#documento'); await tecla(p, 'r'); const g = await p.v(() => { const e = document.querySelector('section.hoja'); return e.offsetWidth > e.offsetHeight; }); await tecla(p, 'Shift+R'); return g; });
    await paso('rueda: se aparta la barra y vuelve con el ratón', async () => {
      // en WebKit de Linux la página se desliza: si el ratón se mueve antes de que pare, lo que queda aparta la barra otra vez
      await p.v(() => { const m = kv.visor.marco, fin = m.scrollTop + 699; globalThis.parada = false; m.addEventListener('scroll', () => { globalThis.parada = m.scrollTop >= fin; }); });
      await p.mouse.move(600, 400); await p.mouse.wheel(0, 700); await p.waitForFunction(() => globalThis.parada && document.body.classList.contains('sin-barras')); await p.mouse.move(620, 420); await p.mouse.move(640, 430); await p.waitForFunction(() => !document.body.classList.contains('sin-barras')); });
    await paso('marcador, y sigue al recargar', async () => { await tecla(p, 'Home'); await tecla(p, 'Control+d'); await tecla(p, 'Control+PageDown'); await tecla(p, 'Control+PageDown'); await p.v(() => kv.app.ordenes.cerrar()); await p.waitForSelector('.tarjeta'); return /mareas\.pdf/.test(await p.textContent('.tarjeta')) && /Página 3 de 8/.test(await p.textContent('.tarjeta')); });
    await paso('portada en recientes', async () => p.v(() => { const i = document.querySelector('.portada img'); return !!i && i.decode().then(() => i.naturalWidth > 50); }));
    await paso('al volver a abrirlo, la misma página y el marcador', async () => { await p.abrir(mareas, 'mareas.pdf'); return await pag(p) === 2 && await p.v(() => kv.app.doc.marcas.join() === '0'); });
    await paso('quitar de recientes', async () => { await p.v(() => kv.app.ordenes.cerrar()); await p.focus('.tarjeta'); await p.keyboard.press('Delete'); await p.waitForSelector('.vacio'); });
  },
  async buscar(paso, n, nueva) {
    const p = await nueva(); await p.abrir(mareas, 'mareas.pdf');
    await paso('nada más pulsar se escribe', async () => { await p.keyboard.press('Control+f'); await p.keyboard.type('marea'); await p.waitForFunction(() => /^1 de [2-9]$/.test(document.querySelector('#busqueda output').textContent)); });
    await paso('siguiente y anterior', async () => { const c = () => p.textContent('#busqueda output'), a = await c(); await p.keyboard.press('Enter'); await p.waitForTimeout(80); const b = await c(); await p.keyboard.press('Shift+Enter'); await p.waitForTimeout(80); return b !== a && await c() === a; });
    await paso('se ve marcado', async () => { await p.waitForFunction(() => [...document.querySelectorAll('.actual')].some(e => e.getAttribute('d')) && !document.querySelector('.marcas i')); });
    await paso('sin resultados', async () => { await p.fill('#busqueda input', 'zzzz'); await texto(p, 'Sin resultados', 'busqueda'); });
    await paso('Esc la cierra', async () => { await p.keyboard.press('Escape'); return !await p.isVisible('#busqueda'); });
  },
  async seleccionar(paso, n, nueva) {
    const p = await nueva(); await p.abrir(muestra());
    await paso('arrastrar elige y sale el menú', async () => { const [x, y] = await p.punto(0, 40, 92), [x1] = await p.punto(0, 300, 92); await p.mouse.move(x, y); await p.mouse.down(); await p.mouse.move(x1, y, { steps: 5 }); await p.mouse.up(); await p.waitForSelector('#seleccion .texto'); return (await p.v(() => kv.visor.textoElegido())).trim() === 'Texto con acentos: camión'; });
    await paso('resaltar desde el menú', async () => { await p.click('#seleccion .color'); await p.waitForFunction(() => kv.ed.ahora.nuevas.length === 1); return await p.isVisible('#b-guardar') && await p.v(() => !kv.visor.haySeleccion); });
    await paso('doble clic, una palabra', async () => { const [x, y] = await p.punto(0, 60, 55); await p.mouse.dblclick(x, y); await p.waitForFunction(() => kv.visor.haySeleccion); return (await p.v(() => kv.visor.textoElegido())).trim() === 'Primera'; });
    await paso('elegir todo', async () => { await p.keyboard.press('Escape'); await p.keyboard.press('Control+a'); await p.waitForFunction(() => kv.visor.haySeleccion); return /Primera[^]*Segunda[^]*Formulario/.test(await p.v(() => kv.visor.textoElegido())); });
    await paso('un resaltado sobre un enlace manda más que él', async () => { await p.keyboard.press('Escape'); await p.keyboard.press('Escape'); const [x, y] = await p.punto(0, 60, 97); await p.mouse.click(x, y); await p.waitForSelector('dialog'); const t = await p.locator('dialog.pregunta').count(); await p.keyboard.press('Escape'); await p.waitForFunction(() => !document.querySelector('dialog')); await p.keyboard.press('Control+z'); return !t && p.v(() => !kv.ed.ahora.nuevas.length); });
    await paso('enlace: pregunta antes de abrirlo', async () => { await p.locator('a.enlace').first().click(); await p.waitForSelector('dialog.pregunta'); const t = await p.textContent('dialog.pregunta'); await p.keyboard.press('Escape'); return t.includes('https://example.org/a?b=1'); });
    await paso('etiquetas de página del documento', async () => await p.inputValue('#pagina') === 'i');
  },
  async paneles(paso, n, nueva) {
    const p = await nueva(); await p.abrir(muestra());
    await paso('miniaturas', async () => { await p.keyboard.press('F4'); await p.waitForFunction(() => document.querySelectorAll('.mini canvas').length === 3); });
    await paso('índice', async () => { await p.click('#p-indice'); await p.waitForSelector('[role=treeitem]'); await p.locator('[role=treeitem]').nth(1).click(); await p.listo(); return await pag(p) === 2; });
    await paso('capas: apagar una la quita de la página', async () => {
      await p.v(() => kv.visor.saltar({ pagina: 0 })); await p.listo(); const rojo = async () => { const [x, y] = await p.punto(0, 80, 270); return p.v(([x, y]) => { for (const c of document.querySelectorAll('.lienzos canvas')) { const r = c.getBoundingClientRect(); if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) continue; const d = document.createElement('canvas'); d.width = d.height = 1; d.getContext('2d').drawImage(c, -(x - r.left) * c.width / r.width, -(y - r.top) * c.height / r.height); const [a, b] = d.getContext('2d').getImageData(0, 0, 1, 1).data; if (a > 200 && b < 60) return true; } return false; }, [x, y]); };
      const antes = await rojo(); await p.click('#p-capas'); await p.locator('.capa-fila input').first().click(); await p.waitForFunction(() => kv.app.doc.capas[0].encendida === false); await p.waitForTimeout(100); await p.listo(); return antes && !await rojo(); });
    await paso('capas: dejarlas como estaban', async () => { await p.getByText('Dejarlas como estaban').click(); await p.waitForFunction(() => kv.app.doc.capas[0].encendida); });
    await paso('adjuntos: guardar', async () => { await p.v(() => { delete globalThis.showSaveFilePicker; }); await p.click('#p-adjuntos'); await p.waitForSelector('#v-adjuntos .fila-doble'); const [d] = await Promise.all([p.waitForEvent('download'), p.click('#v-adjuntos .fila-doble')]); return d.suggestedFilename() === 'datos.csv' && fs.readFileSync(await d.path(), 'utf8') === 'a;b\n1;2\n'; });
    await paso('propiedades', async () => { await p.keyboard.press('Control+i'); await p.waitForSelector('dialog dl'); const t = await p.textContent('dialog'); await p.keyboard.press('Escape'); return /Muestra/.test(t) && /141 × 176 mm/.test(t); });
    await paso('ajustes: gris, doble y aspecto oscuro', async () => { await p.click('#b-ajustes'); for (const x of ['Gris', 'Oscuro', 'Doble']) await p.getByRole('radio', { name: x, exact: true }).check(); await p.listo(); await p.keyboard.press('Escape'); await p.waitForFunction(() => !document.querySelector('dialog')); return p.v(() => kv.visor.tema === 2 && document.documentElement.style.colorScheme === 'dark' && kv.visor.disposicion.columnas === 2 && getComputedStyle(document.getElementById('cabecera')).backgroundColor === 'rgb(31, 31, 37)'); });
  },
  async presentar(paso, n, nueva) {
    const p = await nueva(); await p.abrir(mareas, 'mareas.pdf');
    await paso('F5: sin barras, una página entera', async () => { await p.keyboard.press('F5'); await p.waitForFunction(() => document.body.classList.contains('presentacion')); await p.waitForTimeout(500); await p.listo(); return !await p.isVisible('#cabecera') && !await p.isVisible('#pastilla') && p.v(() => document.querySelector('section.hoja').offsetHeight <= innerHeight); });
    await paso('clic a la derecha, adelante; a la izquierda, atrás', async () => { const w = await p.v(() => innerWidth); await p.mouse.click(w * .8, 300); await p.listo(); const a = await pag(p); await p.mouse.click(w * .1, 300); await p.listo(); return a === 1 && await pag(p) === 0; });
    await paso('espacio y Retroceso', async () => { await tecla(p, 'Space'); await tecla(p, 'Space'); await tecla(p, 'Backspace'); return await pag(p) === 1; });
    await paso('Esc la deja donde iba y como estaba', async () => { await p.keyboard.press('Escape'); await p.waitForFunction(() => !document.body.matches('.presentacion, .completa')); await p.listo(); return await pag(p) === 1 && await p.isVisible('#cabecera') && p.v(() => kv.visor.disposicion.modo === 0); });
  },
  async imprimir(paso, n, nueva) {
    const p = await nueva({ iniciar: () => { globalThis.print = () => { globalThis.impresas = [...document.querySelectorAll('#papel img')].map(i => [i.naturalWidth, i.naturalHeight]); dispatchEvent(new Event('afterprint')); }; } }); await p.abrir(muestra());
    await paso('elige páginas y sale cada una a 200 ppp', async () => { await p.keyboard.press('Control+p'); await p.waitForSelector('dialog input'); await p.fill('dialog input', '1, 3'); await p.keyboard.press('Enter'); await p.waitForFunction(() => globalThis.impresas); return p.v(() => impresas.length === 2 && impresas[0][0] === 1111 && impresas[0][1] === 1389); });
    await paso('y no deja nada detrás', async () => { await p.waitForFunction(() => !document.querySelector('#papel img')); });
    await paso('un intervalo mal escrito se dice', async () => { await p.keyboard.press('Control+p'); await p.fill('dialog input', '7'); await p.keyboard.press('Enter'); const t = await p.textContent('dialog .error'); await p.keyboard.press('Escape'); return /empezando por 1/.test(t); });
  },
  async raros(paso, n, nueva) {
    const p = await nueva();
    await paso('no es un PDF', async () => { await p.abrir(Buffer.from('hola'.repeat(99)), 'x.pdf', { espera: true }); await p.waitForFunction(() => /No es un PDF/.test(document.getElementById('inicio').textContent)); });
    await paso('contraseña: una mala y la buena', async () => {
      const f = fs.readFileSync(`${import.meta.dirname}/../../nucleo/tests/datos/aes_256.pdf`); await p.abrir(f, 'c.pdf', { espera: true }); await p.waitForSelector('input[type=password]'); await p.fill('input[type=password]', 'mala'); await p.keyboard.press('Enter'); await p.waitForFunction(() => /no es correcta/.test(document.querySelector('dialog')?.textContent)); await p.fill('input[type=password]', 'clavé'); await p.keyboard.press('Enter'); await p.waitForFunction(() => kv.app.doc?.nombre === 'c.pdf'); await p.listo(); });
    await paso('arrastrar un fichero', async () => { await p.v(d => { const t = new DataTransfer(); t.items.add(new File([new Uint8Array(d)], 'soltado.pdf', { type: 'application/pdf' })); document.body.dispatchEvent(new DragEvent('drop', { dataTransfer: t, bubbles: true, cancelable: true })); }, [...muestra()]); await p.waitForFunction(() => kv.app.doc?.nombre === 'soltado.pdf'); });
  },
});
