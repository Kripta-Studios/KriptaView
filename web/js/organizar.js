// SPDX-License-Identifier: AGPL-3.0-only
// Organizar las páginas de una copia y unirle otros PDF. El documento abierto no se toca. La lista, los avisos y los
// atajos, como linux/fuente/organizar.c y orden.c.
import { app } from './contexto.js';
import { Motor } from './motor.js';
import { h, boton, botonTexto, aviso, decir, dialogo, limitar } from './base.js';
import { T, Tn } from './textos.js';
import { guardarFichero, elegir } from './origen.js';
import { huella } from './inicio.js';
import { MAX_HOJAS, leerIntervalos } from './intervalos.js';

const TRAMO = 512, ESTADOS = 100, FIRMADO = 1, ETIQUETADO = 2, PROTEGIDO = 4;
const FALLOS = { KV_E_CONTRASENA: 'Este PDF requiere contraseña. Ábrelo como documento principal.', KV_E_PROTECCION: 'Este tipo de protección no se admite.', KV_E_MEMORIA: 'Falta memoria para abrir el PDF.' };
const AL_GUARDAR = { KV_E_MEMORIA: 'Falta memoria para guardar estas páginas.', KV_E_LETRA: 'Hay caracteres que no se pueden dibujar. Revisa el texto añadido.', KV_E_CONTRASENA: 'No se puede conservar la protección de este documento.', KV_E_PROTECCION: 'No se puede conservar la protección de este documento.', KV_E_FORMATO: 'No se pueden organizar las páginas de este documento.', KV_E_ARGUMENTO: 'No se pueden organizar las páginas de este documento.' };

/* ---------- el orden: { hojas: [{ doc, pagina, giro }], sel: Set de posiciones } ---------- */

const orden = (hojas, sel) => {
  if (!hojas.length) throw new Error('La copia tiene que incluir al menos una página.');
  if (hojas.length > MAX_HOJAS) throw new Error('La copia supera las 1.048.576 páginas.');
  return { hojas, sel: new Set(sel) };
};
const primera = o => Math.min(...o.sel.size > 1000 ? [[...o.sel].reduce((a, b) => Math.min(a, b))] : o.sel, o.hojas.length - 1);
const serie = (a, n) => Array.from({ length: n }, (_, i) => a + i);
/** Cada paso hace un orden nuevo; el de antes queda en la historia. */
const PASOS = {
  extraer: ({ hojas, sel }) => orden(hojas.filter((_, i) => sel.has(i)), [0]),
  quitar: (o) => { const v = o.hojas.filter((_, i) => !o.sel.has(i)); return orden(v, [Math.min(primera(o), v.length - 1)]); },
  duplicar: ({ hojas, sel }) => {               // repite cada tramo en su sitio y elige las copias
    const v = [], s = [];
    for (let i = 0; i < hojas.length;) {
      if (!sel.has(i)) { v.push(hojas[i++]); continue; }
      const a = i; while (sel.has(i)) i++;
      const t = hojas.slice(a, i); v.push(...t); s.push(...serie(v.length, t.length)); v.push(...t);
    }
    return orden(v, s);
  },
  mover: ({ hojas, sel }, destino) => {
    if (!(destino >= 0 && destino <= hojas.length - sel.size)) throw new Error('Elige una posición en la que quepa toda la selección.');
    const v = hojas.filter((_, i) => !sel.has(i)), m = hojas.filter((_, i) => sel.has(i));
    return orden([...v.slice(0, destino), ...m, ...v.slice(destino)], serie(destino, m.length));
  },
  subir: o => correr(o, -1), bajar: o => correr(o, 1),
  horario: o => girar(o, 90), antihorario: o => girar(o, 270),
};
function correr({ hojas, sel }, d) {
  const v = [...hojas], s = new Set(sel);
  for (let k = 1; k < v.length; k++) { const i = d < 0 ? k : v.length - 1 - k; if (s.has(i) && !s.has(i + d)) { [v[i], v[i + d]] = [v[i + d], v[i]]; s.delete(i); s.add(i + d); } }
  return orden(v, s);
}
const girar = ({ hojas, sel }, g) => orden(hojas.map((x, i) => sel.has(i) ? { ...x, giro: (x.giro + g) % 360 } : x), sel);

/* ---------- la ventana ---------- */

let abierto = false;
export async function organizar() {
  if (abierto) return;
  abierto = true;
  const { visor, doc, ed } = app, n0 = visor.vista.paginas, actual = visor.vista.pagina;
  // El primero es el abierto; con cambios sin guardar, una copia que ya los lleva.
  const pdfs = [{ nombre: doc.nombre, paginas: n0, rasgos: visor.motor.info.rasgos, motor: visor.motor, bytes: null, clave: doc.clave, id: doc.id }];
  let historia = [orden(serie(0, n0).map(pagina => ({ doc: 0, pagina, giro: 0 })), [actual])], donde = 0, base = 0, foco = actual, ancla = actual, listo = ed.vacia, ocupado = false, cerrado = false, turno = 0;
  const o = () => historia[donde];

  const mensaje = (s, si = true) => { error.textContent = s ? T(s) : ''; error.classList.toggle('error', si); if (s && !si) decir(T(s)); };
  const des = boton('deshacer', T('Deshacer (Ctrl+Z)'), () => ir(-1)), re = boton('rehacer', T('Rehacer (Ctrl+Mayús+Z)'), () => ir(1));
  const agregar = botonTexto(T('Añadir PDF…'), async () => { const x = await elegir(); if (x) sumar(x); }, { title: T('Incorporar otro documento al final (Ctrl+O)') });
  const inter = botonTexto(T('Intervalos…'), () => intervalos(), { title: T('Indicar páginas e intervalos de un PDF (Ctrl+L)') });
  const A = { extraer: botonTexto(T('Extraer'), () => paso('extraer'), { title: T('Conservar en la copia solo la selección') }), quitar: botonTexto(T('Quitar'), () => paso('quitar'), { title: T('Quitar de la copia las páginas seleccionadas (Supr)') }), duplicar: botonTexto(T('Duplicar'), () => paso('duplicar'), { title: T('Duplicar cada bloque seleccionado (Ctrl+D)') }),
    subir: boton('subir', T('Subir una posición (Ctrl+↑)'), () => paso('subir')), bajar: boton('bajar', T('Bajar una posición (Ctrl+↓)'), () => paso('bajar')), antihorario: boton('girar', T('Girar 90° a la izquierda (Mayús+R)'), () => paso('antihorario'), { className: 'redondo espejo' }), horario: boton('girar', T('Girar 90° a la derecha (R)'), () => paso('horario')),
    mover: botonTexto(T('Mover a'), () => paso('mover', destino.value - 1), { title: T('Mover la selección a la posición indicada') }) };
  const destino = h('input', { type: 'number', min: 1, 'aria-label': T('Posición de la primera página de la selección'), onkeydown: e => { if (e.key === 'Enter') { e.preventDefault(); A.mover.click(); } } });
  const resumen = h('span', { className: 'hueco', title: T('Páginas seleccionadas del total de la copia') }), cabeza = h('div', { className: 'orden-fila titulos', 'aria-hidden': 'true' });
  const lista = h('div', { className: 'orden', role: 'listbox', tabIndex: 0, 'aria-multiselectable': 'true', 'aria-label': T('Páginas de la copia') });
  const antes = boton('subir', T('Tramo anterior (Ctrl+Re Pág)'), () => saltar(base - TRAMO)), despues = boton('bajar', T('Tramo siguiente (Ctrl+Av Pág)'), () => saltar(base + TRAMO));
  const posicion = h('input', { type: 'number', min: 1, 'aria-label': T('Ir a la posición de la copia'), onchange: () => saltar(posicion.value - 1) }), tramos = h('div', { className: 'linea' }, antes, h('span', {}, T('Ir a')), posicion, despues);
  const papel = h('div', { className: 'orden-papel', role: 'img' }), pie = h('p', { className: 'suave' }), avisos = h('p', { className: 'suave', role: 'status' }), error = h('p', { className: 'error', role: 'alert' });
  const barra = h('div', { className: 'linea herramientas' }, agregar, inter, A.extraer, A.quitar, A.duplicar, A.subir, A.bajar, A.antihorario, A.horario);
  const d = dialogo({ titulo: '', clase: 'organizar', foco: lista, alCerrar: () => { cerrado = true; abierto = false; pdfs.forEach(p => { if (p.motor !== visor.motor) p.motor?.cerrar(); }); },
    cuerpo: [h('header', { className: 'linea' }, botonTexto(T('Cancelar'), () => d.cerrar()), des, re, h('h2', { className: 'hueco' }, T('Organizar páginas')), h('button', { type: 'button', className: 'principal', onclick: () => guardar() }, T('Guardar copia…'))), barra,
      h('div', { className: 'orden-dos' }, h('div', {}, h('div', { className: 'linea' }, resumen, A.mover, destino), cabeza, lista, tramos, h('p', { className: 'suave' }, T(app.movil ? 'Toca las páginas para elegir varias.' : 'Usa Ctrl o Mayús para seleccionar varias.'))), h('div', {}, papel, pie)), avisos, error] });
  d.e.ariaLabel = T('Organizar páginas');
  const guardarB = d.e.querySelector('header .principal');

  /* lo que se ve */
  function pintar() {
    const { hojas, sel } = o(), n = hojas.length, varios = pdfs.length > 1, fin = Math.min(base + TRAMO, n);
    d.e.classList.toggle('varios', varios);
    cabeza.replaceChildren(...['Posición', varios && 'PDF de origen', 'Original', 'Giro'].filter(Boolean).map(t => h('span', {}, T(t))));
    const v = [];
    for (let i = base; i < fin; i++) {
      const x = hojas[i], p = pdfs[x.doc], f = h('div', { className: 'orden-fila', role: 'option', id: `o${i}`, 'aria-selected': String(sel.has(i)) }, h('span', {}, String(i + 1)), varios && h('span', { title: p.nombre }, p.nombre), h('span', {}, String(x.pagina + 1)), h('span', {}, `${x.giro}°`));
      f.ariaLabel = [`${T('Posición')} ${i + 1}`, varios && p.nombre, `${T('Original')} ${x.pagina + 1}`, `${T('Giro')} ${x.giro}°`].filter(Boolean).join(', '); f.posicion = i;
      v.push(f);
    }
    const y = lista.scrollTop; lista.replaceChildren(...v); lista.scrollTop = y;
    estado();
  }
  function marcar() { const { sel } = o(); for (const f of lista.children) f.ariaSelected = String(sel.has(f.posicion)); estado(); }
  function estado() {
    const { hojas, sel } = o(), n = hojas.length, k = sel.size, libre = listo && !ocupado, p = k ? primera(o()) : 0, ultima = k ? [...sel].reduce((a, b) => Math.max(a, b)) : 0;
    resumen.textContent = Tn(k, '%d seleccionada de %d', '%d seleccionadas de %d', k, n);
    des.disabled = !libre || !donde; re.disabled = !libre || donde + 1 >= historia.length; agregar.disabled = inter.disabled = guardarB.disabled = !libre;
    for (const [q, b] of Object.entries(A)) b.disabled = !libre || !k || ['extraer', 'quitar', 'mover'].includes(q) && k === n || q === 'subir' && ultima + 1 <= k || q === 'bajar' && p >= n - k;
    destino.disabled = A.mover.disabled; destino.max = n - k + 1; destino.value = p + 1;
    tramos.hidden = n <= TRAMO; antes.disabled = !base; despues.disabled = base + TRAMO >= n; posicion.max = n; posicion.value = foco + 1;
    lista.setAttribute('aria-activedescendant', `o${foco}`); for (const f of lista.children) f.classList.toggle('foco', f.posicion === foco);
    lista.children[foco - base]?.scrollIntoView({ block: 'nearest' });
    advertir(); muestra();
  }
  /** Los que ponen alguna página, en su orden: el primero manda en las propiedades y la protección. */
  const usados = () => { const s = new Set(); for (const x of o().hojas) s.add(x.doc); return [...s].sort((a, b) => a - b); };
  function advertir() {
    const { hojas } = o(), u = usados(), manda = pdfs[u[0]], varios = u.length > 1, rasgos = u.reduce((r, i) => r | pdfs[i].rasgos, 0), vistas = new Set(hojas.map(x => x.doc * MAX_HOJAS * 2 + x.pagina)), repetidas = hojas.length > vistas.size;
    const suyas = new Set(hojas.filter(x => x.doc === u[0]).map(x => x.pagina)).size, omitidas = suyas < manda.paginas, s = [];
    if (varios) s.push(T('La copia usa las propiedades y la protección del PDF %d. Los campos con el mismo nombre se separan. Los formularios XFA no se conservan. ', u[0] + 1));
    if (rasgos & FIRMADO) s.push(T('Las firmas digitales pierden su validez. '));
    if (rasgos & ETIQUETADO) { if (varios) s.push(T('Solo el primer PDF puede conservar su estructura de accesibilidad y requiere todas sus páginas. ')); else if (omitidas) s.push(T('Al quitar páginas se pierde la estructura de accesibilidad. ')); }
    if (repetidas) s.push(T('Las copias de una página comparten sus campos y se actualizan a la vez. Los enlaces apuntan a la primera copia.'));
    if (repetidas && !varios && !omitidas && rasgos & ETIQUETADO) s.push(T(' Solo la primera conserva las etiquetas de accesibilidad.'));
    const t = s.join('').trim(); if (avisos.textContent !== t) avisos.textContent = t;
  }
  async function muestra() {
    const x = o().hojas[foco], p = pdfs[x.doc], t = ++turno, r = Math.min(devicePixelRatio || 1, 2), rotulo = (mas = '') => { pie.textContent = pdfs.length > 1 ? T('%s · Página %d · Giro %d°%s', p.nombre, x.pagina + 1, x.giro, mas) : T('Original %d · Giro %d°%s', x.pagina + 1, x.giro, mas); papel.ariaLabel = pie.textContent; };
    if (papel.de === `${x.doc}.${x.pagina}.${x.giro}.${p.version}`) return rotulo();
    if (!p.motor) return;
    rotulo();
    const i = p.motor.info, w = i.tam[2 * x.pagina], a = i.tam[2 * x.pagina + 1], z = Math.min(420 / Math.max(w, a), 3) * r, ancho = Math.max(1, Math.round(w * z)), alto = Math.max(1, Math.round(a * z));
    const m = await p.motor.leer('pintar', { pagina: x.pagina, ancho, alto, x: 0, y: 0, w: x.giro % 180 ? alto : ancho, h: x.giro % 180 ? ancho : alto, giro: x.giro, tema: 0 }).then(q => q.imagen, () => null);
    if (t !== turno || cerrado) return m?.close();
    if (!m) { papel.replaceChildren(); papel.de = null; return rotulo(T(' · Sin vista previa')); }
    const c = h('canvas', { width: m.width, height: m.height }); c.getContext('bitmaprenderer').transferFromImageBitmap(m);
    papel.replaceChildren(c); papel.de = `${x.doc}.${x.pagina}.${x.giro}.${p.version}`;
  }

  /* lo que se hace */
  function poner(nuevo) {
    historia = [...historia.slice(0, donde + 1), nuevo].slice(-ESTADOS); donde = historia.length - 1;
    situar(primera(nuevo)); mensaje(''); lista.focus();
  }
  function situar(i) { foco = ancla = limitar(i, 0, o().hojas.length - 1); base = Math.floor(foco / TRAMO) * TRAMO; pintar(); }
  function paso(cual, x) { if (A[cual].disabled) return; try { poner(PASOS[cual](o(), x)); } catch (e) { mensaje(e.message); } }
  function ir(n) { if (ocupado || !historia[donde + n]) return; donde += n; situar(primera(o())); lista.focus(); }
  function saltar(i) { if (!Number.isFinite(i)) return; i = limitar(i, 0, o().hojas.length - 1); o().sel = new Set([i]); situar(i); lista.focus(); }
  /** Un clic o una flecha: `mas` suma o quita, `hasta` elige desde el ancla. */
  function elegirFila(i, mas, hasta) {
    i = limitar(i, 0, o().hojas.length - 1);
    if (hasta) { const a = Math.min(i, ancla); o().sel = new Set(serie(a, Math.abs(i - ancla) + 1)); }
    else if (mas) { const s = new Set(o().sel); if (!s.delete(i)) s.add(i); o().sel = s; ancla = i; } else { o().sel = new Set([i]); ancla = i; }
    foco = i; mensaje('');
    if (i < base || i >= base + TRAMO) { base = Math.floor(i / TRAMO) * TRAMO; pintar(); } else marcar();
  }
  lista.addEventListener('click', e => { const f = e.target.closest('.orden-fila'); if (f && !ocupado) elegirFila(f.posicion, e.ctrlKey || e.metaKey || app.movil, e.shiftKey); });
  async function sumar(x) {
    if (ocupado || !listo) return;
    ocupado = true; estado(); mensaje('Abriendo el PDF…', false);
    let motor;
    try {
      const id = await huella(x.bytes), ya = pdfs.findIndex(p => p.id === id && p.id);
      if (ya < 0) {
        if (pdfs.length >= 1024) throw new Error('El organizador admite hasta 1.024 PDF a la vez.');
        motor = await Motor.abrir(x.bytes, undefined, { obreros: 1 }).catch(e => { throw new Error(FALLOS[e.codigo] ?? 'No se pudo abrir el PDF que quieres añadir.'); });
        if (motor.info.rasgos & PROTEGIDO) throw new Error('Para conservar la protección de este PDF, ábrelo como documento principal.');
        pdfs.push({ nombre: x.nombre, paginas: motor.info.paginas, rasgos: motor.info.rasgos, motor, bytes: x.bytes, id });
      }
      if (cerrado) return motor?.cerrar();
      const k = ya < 0 ? pdfs.length - 1 : ya, { hojas } = o(), nuevas = serie(0, pdfs[k].paginas).map(pagina => ({ doc: k, pagina, giro: 0 }));
      ocupado = false; poner(orden(hojas.concat(nuevas), serie(hojas.length, nuevas.length)));
    } catch (e) { motor?.cerrar(); ocupado = false; if (!cerrado) { estado(); mensaje(e.message); agregar.focus(); } }
  }
  function intervalos() {
    const cual = h('select', { 'aria-label': T('PDF de origen'), hidden: pdfs.length < 2, onchange: () => cambiar() }, pdfs.map((p, i) => h('option', { value: i }, p.nombre))), numeros = h('input', { autocomplete: 'off' }), rotulo = h('label'), nota = h('p', { className: 'suave' }, T('Intro reemplaza la lista y los giros. Ctrl+Z deshace el cambio.')), mal = h('p', { className: 'error', role: 'alert' });
    const cambiar = () => { const n = pdfs[cual.value].paginas; rotulo.replaceChildren(T('Páginas del PDF, de 1 a %d', n), numeros); numeros.placeholder = n === 1 ? '1, 1' : n === 2 ? '2, 1' : n < 11 ? '3-1, 2' : '1-3, 8, 11-9'; };
    cual.value = o().hojas[foco].doc; cambiar();
    const usar = mas => {
      try {
        const k = +cual.value, v = leerIntervalos(numeros.value, pdfs[k].paginas).map(pagina => ({ doc: k, pagina, giro: 0 })), { hojas } = o(), nuevo = mas ? orden(hojas.concat(v), serie(hojas.length, v.length)) : orden(v, [0]);
        i.cerrar(); poner(nuevo);
      } catch (e) { mal.textContent = T(e.message); numeros.focus(); }
    };
    const i = dialogo({ titulo: T('Intervalos…').replace('…', ''), clase: 'pregunta', foco: numeros, cuerpo: [cual, rotulo, nota, mal, h('menu', {}, botonTexto(T('Añadir al final'), () => usar(true)), h('button', { className: 'principal' }, T('Reemplazar lista')))] });
    i.e.querySelector('form').addEventListener('submit', e => { e.preventDefault(); usar(false); });
  }
  async function guardar() {
    if (!listo || ocupado) return;
    ocupado = true; estado(); mensaje('Guardando la copia… Puedes cerrar esta ventana mientras termina.', false);
    const { hojas } = o(), u = usados(), varios = u.length > 1, manda = pdfs[u[0]];
    // Se hace en un motor aparte, abierto con el PDF que manda: cerrar la ventana o el documento no lo corta.
    const hecho = (async () => {
      const bytes = p => p.bytes ?? visor.motor.bytes(), m = await Motor.abrir(await bytes(manda), manda.clave, { obreros: 1 });
      try {
        if (!varios) return (await m.producir('copiarPaginas', { hojas: hojas.map(({ pagina, giro }) => ({ pagina, giro })) })).bytes;
        const docs = await Promise.all(u.slice(1).map(async i => ({ bytes: await bytes(pdfs[i]), clave: pdfs[i].clave })));
        return (await m.producir('unir', { docs, hojas: hojas.map(({ doc: k, pagina, giro }) => ({ doc: u.indexOf(k), pagina, giro })) })).bytes;
      } finally { m.cerrar(); }
    })();
    hecho.catch(() => {});
    try {
      const r = await guardarFichero(hecho, `${doc.nombre.replace(/\.pdf$/i, '')} - ${T('páginas')}.pdf`), b = await hecho;
      ocupado = false;
      if (!r) { if (!cerrado) { mensaje(''); estado(); } return; }
      d.cerrar(); app.avisarCopia({ bytes: b, nombre: r.nombre, asa: r.asa, clave: manda.clave });
    } catch (e) {
      ocupado = false; const s = AL_GUARDAR[e.codigo] ?? 'No se puede escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro.';
      if (cerrado) aviso(T(s)); else { estado(); mensaje(s); }
    }
  }

  d.e.addEventListener('keydown', e => {
    if (e.target.closest('dialog') !== d.e) return;
    const mod = e.ctrlKey || e.metaKey, k = e.key.length === 1 ? e.key.toLowerCase() : e.key, may = e.shiftKey, enLista = document.activeElement === lista, escribe = e.target.matches('input');
    const f = mod && { o: () => agregar.click(), l: () => inter.click(), s: () => guardar() }[k] || !escribe && mod && { z: () => ir(may ? 1 : -1), y: () => ir(1), a: () => { o().sel = new Set(serie(0, o().hojas.length)); marcar(); } }[k]
      || enLista && (mod ? { d: () => paso('duplicar'), ArrowUp: () => paso('subir'), ArrowDown: () => paso('bajar'), PageDown: () => saltar(base + TRAMO), PageUp: () => saltar(base - TRAMO), Home: () => saltar(0), End: () => saltar(o().hojas.length - 1), ' ': () => elegirFila(foco, true) }[k]
        : { r: () => paso(may ? 'antihorario' : 'horario'), Delete: () => paso('quitar'), ArrowUp: () => elegirFila(foco - 1, false, may), ArrowDown: () => elegirFila(foco + 1, false, may), PageUp: () => elegirFila(foco - 10, false, may), PageDown: () => elegirFila(foco + 10, false, may), Home: () => elegirFila(0, false, may), End: () => elegirFila(o().hojas.length - 1, false, may) }[k]);
    if (f) { e.preventDefault(); e.stopPropagation(); f(); }
  });

  situar(actual); lista.focus();
  if (listo) return;
  mensaje('Preparando la vista previa…', false);
  try {
    const bytes = await app.conLosCambios(), motor = await Motor.abrir(bytes, doc.clave, { obreros: 1 });
    if (cerrado) return motor.cerrar();
    Object.assign(pdfs[0], { bytes, motor, version: 1 }); listo = true; mensaje(''); estado();
  } catch { if (!cerrado) mensaje('No se pudo preparar la copia con los cambios del documento.'); }
}
