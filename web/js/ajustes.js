// SPDX-License-Identifier: AGPL-3.0-only
// Lo que se abre desde los menús y no hace falta para leer: ajustes de lectura, propiedades, atajos y acerca de.
import { app } from './contexto.js';
import { h, svg, boton, botonTexto, dialogo, hoja, selector, interruptor, emblema, icono } from './base.js';
import { Tema } from './vista.js';
import { T, tamano, fecha, ingles } from './textos.js';

const VERSION = '2.4.0';

/* ---------- ajustes de lectura ---------- */

const aHsv = rgb => { const [r, g, b] = [rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255].map(x => x / 255), m = Math.max(r, g, b), d = m - Math.min(r, g, b), t = !d ? 0 : m === r ? (g - b) / d % 6 : m === g ? (b - r) / d + 2 : (r - g) / d + 4; return [(t * 60 + 360) % 360, m ? d / m * 100 : 0, m * 100]; };
const deHsv = (t, s, v) => { const f = n => { const k = (n + t / 60) % 6; return Math.round(255 * (v / 100 - v / 100 * s / 100 * Math.max(0, Math.min(k, 4 - k, 1)))); }; return f(5) << 16 | f(3) << 8 | f(1); };

export function ajustesDeLectura() {
  const { ajustes, visor } = app, propio = visor.tema > 3, mando = h('div', { className: 'mandos', hidden: !propio });
  const poner = v => { app.ordenes.papel(v === 4 ? Tema.propio(ajustes.propio) : v); mando.hidden = v !== 4; };
  const muestra = h('p', { className: 'muestra' }, T('Texto sobre este fondo')), hsv = aHsv(ajustes.propio);
  const pintar = () => { muestra.style.background = visor.vista?.color(Tema.propio(ajustes.propio), 0xffffff) ?? ''; muestra.style.color = visor.vista?.color(Tema.propio(ajustes.propio), 0) ?? ''; mando.style.setProperty('--tono', hsv[0]); };
  mando.append(muestra, ...[['Tono', 359], ['Saturación', 100], ['Brillo', 100]].map(([t, max], i) => h('label', { className: `mando m${i}` }, h('span', {}, T(t)), h('input', { type: 'range', min: 0, max, value: hsv[i], oninput: e => { hsv[i] = +e.target.value; ajustes.propio = deHsv(...hsv); pintar(); app.ordenes.papel(Tema.propio(ajustes.propio)); } }))));
  pintar();
  const d = ajustes.disposicion, cambiar = x => { Object.assign(d, x); app.disponer(); }, parte = (t, e) => [h('h3', {}, T(t)), e];
  hoja({ titulo: T('Ajustes de lectura'), clase: 'ajustes', cuerpo: [
    ...parte('Colores de la página', selector(T('Colores de la página'), [[0, T('Original')], [1, T('Sepia')], [2, T('Gris')], [3, T('Invertir')], [4, T('Otro')]], propio ? 4 : visor.tema, poner)), mando,
    ...parte('Aspecto', selector(T('Aspecto'), [['light dark', T('Sistema')], ['light', T('Claro')], ['dark', T('Oscuro')]], ajustes.aspecto, app.ordenes.aspecto)),
    ...parte('Disposición', selector(T('Disposición'), [[0, T('Continua'), 'continua'], [1, T('Por páginas'), 'pagina'], [2, T('Doble'), 'doble']], d.modo, modo => cambiar({ modo }))),
    interruptor(T(app.movil ? 'Doble con el teléfono en horizontal' : 'Doble con la ventana ancha'), d.ancha, ancha => cambiar({ ancha })),
    interruptor(T('Primera página sola'), d.portada, portada => cambiar({ portada })),
    h('button', { type: 'button', className: 'fila', onclick: () => visor.girar(90) }, h('span', {}, T('Girar las páginas')), icono('girar')),
    !app.movil && h('button', { type: 'button', className: 'fila', onclick: () => visor.girar(-90) }, h('span', {}, T('Girar a la izquierda'))),
  ] });
}

/* ---------- acerca de ---------- */

export function acerca() {
  const e = h('div', { className: 'acerca' }), p = t => h('p', {}, t);
  const portada = () => { d.titulo(T('Acerca de')); e.replaceChildren(emblema(), h('h2', {}, 'KriptaView'), h('p', { className: 'suave' }, T('Versión %s', VERSION)),
    p(T('Tus documentos no salen de este equipo.')), p(T('© 2026 Kripta Studios. Software libre con la licencia GNU Affero General Public License, versión 3 (AGPL-3.0-only): se puede usar, estudiar, compartir y cambiar. Se ofrece sin garantía.')),
    p(T('Nombres y logotipos. El código es libre bajo la AGPL-3.0: se puede usar, modificar y redistribuir según esa licencia. La licencia no concede derechos sobre los nombres «Kripta Studios», «KriptaPDF» y «KriptaView» ni sobre sus logotipos e iconos (AGPL-3.0, sección 7, apartado e). Las versiones modificadas deben usar otro nombre y no presentarse como oficiales. Sí se puede, y se agradece, decir que un proyecto deriva de KriptaPDF o es compatible con él, y hay que conservar los avisos de autoría. Los nombres y el código de terceros son de sus autores.')),
    h('a', { className: 'texto', href: 'https://github.com/Kripta-Studios/KriptaView', target: '_blank', rel: 'noopener noreferrer' }, T('Código fuente')), botonTexto(T('Licencia y avisos de terceros'), avisos)); };
  const avisos = async () => {
    d.titulo(T('Licencia y avisos de terceros'), [T('Volver a «Acerca de»'), portada]);
    const texto = h('pre', { tabIndex: 0 }, T('Cargando…')); e.replaceChildren(texto);
    texto.textContent = await fetch(new URL('../avisos.txt', import.meta.url)).then(r => r.ok ? r.text() : Promise.reject()).catch(() => T('No se pudo leer el texto.'));
  };
  const d = hoja({ titulo: T('Acerca de'), cuerpo: e });
  portada();
}

/* ---------- propiedades ---------- */

export async function propiedades() {
  const { doc, visor } = app, { meta } = await visor.motor.leer('meta', {}).catch(() => ({ meta: {} })), [w, a] = visor.medidas(visor.vista.pagina), mm = x => Math.round(x * 25.4 / 72);
  const filas = [['Fichero', doc.nombre], ['Ubicación', doc.direccion], ['Tamaño del fichero', tamano(doc.tamano)], ['Páginas', visor.vista.paginas], ['Tamaño de página', `${mm(w)} × ${mm(a)} mm`], ['Título', meta.Title], ['Autor', meta.Author], ['Asunto', meta.Subject], ['Palabras clave', meta.Keywords],
    ['Creado con', meta.Creator], ['Generador del PDF', meta.Producer], ['Creación', fecha(meta.CreationDate)], ['Modificación', fecha(meta.ModDate)], ['Versión de PDF', meta.Version]];
  const lista = h('dl', {}, filas.filter(f => f[1]).flatMap(([k, v]) => [h('dt', {}, T(k)), h('dd', {}, String(v))]));
  if (app.movil) hoja({ titulo: T('Propiedades'), cuerpo: lista }); else dialogo({ titulo: T('Propiedades'), clase: 'ancho', cuerpo: lista, botones: [[T('Cerrar'), '', true]] });
}

/* ---------- atajos ---------- */

const mac = /Mac|iPhone|iPad/.test(navigator.platform), tecla = s => { const t = T(s); return mac ? t.replace(/Ctrl\+/g, '⌘').replace(/(Mayús|Shift)\+/g, '⇧').replace(/Alt\+/g, '⌥') : t; };
const ATAJOS = [
  ['Moverse', [['Página anterior', 'Ctrl+Re Pág'], ['Página siguiente', 'Ctrl+Av Pág'], ['Principio del documento', 'Ctrl+Inicio'], ['Final del documento', 'Ctrl+Fin'], ['Ir a la página', 'Ctrl+Alt+G'], ['Volver a la página de antes', 'Alt+←'], ['Adelante', 'Alt+→'], ['Páginas, índice y marcadores', 'F4'], ['Añadir o quitar marcador', 'Ctrl+D'], ['Quitar el marcador elegido en la lista', 'Supr']]],
  ['Ver', [['Acercar', 'Ctrl++'], ['Alejar', 'Ctrl+−'], ['Tamaño real', 'Ctrl+0'], ['Ajustar al ancho', 'Ctrl+9'], ['Ajustar a la página', 'Ctrl+8'], ['Girar a la derecha', 'R'], ['Girar a la izquierda', 'Mayús+R'], ['Continua o por páginas', 'C'], ['Doble', 'D'], ['Primera página sola', 'Mayús+D'], ['Colores de la página', 'I'], ['Pantalla completa', 'F11'], ['Presentación', 'F5']]],
  ['Documento', [['Abrir PDF', 'Ctrl+O'], ['Volver a los recientes', 'Alt+Inicio'], ['Guardar', 'Ctrl+S'], ['Guardar una copia', 'Ctrl+Mayús+S'], ['Imprimir', 'Ctrl+P'], ['Propiedades', 'Ctrl+I'], ['Organizar páginas y unir PDF', 'Ctrl+Mayús+O'], ['Comprobar firmas digitales', 'F12'], ['Volver a cargar', 'Ctrl+R'], ['Ver atajos', 'F1']]],
  ['Leer con el teclado', [['Recorrer zonas', 'F6'], ['Recorrer en sentido inverso', 'Mayús+F6'], ['Leer el texto', 'F7'], ['Enlaces, notas, campos y adjuntos', 'F8'], ['Volver al documento', 'Escape']]],
  ['Buscar y seleccionar', [['Buscar', 'Ctrl+F'], ['Siguiente resultado', 'F3'], ['Resultado anterior', 'Mayús+F3'], ['Seleccionar todo', 'Ctrl+A'], ['Toda la página', 'Ctrl+Mayús+A'], ['Copiar', 'Ctrl+C'], ['Menú de la selección', 'Mayús+F10']]],
  ['Anotar', [['Resaltar', 'Ctrl+Mayús+H'], ['Subrayar', 'Ctrl+U'], ['Tachar', 'Ctrl+Mayús+X'], ['Comentar o poner una nota', 'Ctrl+Mayús+M'], ['Dibujar', 'Ctrl+Mayús+P'], ['Insertar imagen', 'Ctrl+Mayús+I'], ['Dibujar firma', 'Ctrl+Mayús+D'], ['Colocar la nota en el centro', 'Intro'], ['Confirmar comentario', 'Ctrl+Intro'], ['Editar la anotación abierta en F8', 'Ctrl+E'], ['Mover la anotación', 'Flechas'], ['Mover diez puntos', 'Mayús+Flechas'], ['Tamaño del sello', '+ / −'], ['Confirmar posición', 'Intro'], ['Deshacer', 'Ctrl+Z'], ['Rehacer', 'Ctrl+Mayús+Z'], ['Salir de la herramienta', 'Escape']]],
];
const llano = s => s.normalize('NFD').replace(/\p{M}/gu, '').toLowerCase();
export function atajos() {
  const nada = h('p', { className: 'nada', hidden: true }, T('Sin coincidencias')), busca = h('input', { type: 'search', placeholder: T('Buscar acción o tecla'), 'aria-label': T('Buscar un atajo de teclado') });
  const grupos = ATAJOS.map(([g, v]) => h('section', {}, h('h3', {}, T(g)), h('dl', { className: 'atajos' }, v.map(([a, k]) => { const t = tecla(k); return Object.assign(h('div', {}, h('dt', {}, T(a)), h('dd', {}, h('kbd', {}, t))), { busca: llano(`${T(a)} ${t}`) }); }))));
  busca.oninput = () => {
    const q = llano(busca.value.trim()); let hay = false;
    for (const g of grupos) { let si = false; for (const f of g.lastChild.children) { f.hidden = !f.busca.includes(q); si ||= !f.hidden; } g.hidden = !si; hay ||= si; }
    nada.hidden = hay;
  };
  dialogo({ titulo: T('Atajos de teclado'), clase: 'ancho lista-atajos', foco: busca, cuerpo: [busca, h('div', { className: 'columnas', tabIndex: 0 }, grupos), nada], botones: [[T('Cerrar'), '', true]] });
}
