// SPDX-License-Identifier: AGPL-3.0-only
// La aplicación: abre, guarda, reparte las órdenes y mueve las barras. Lo que no hace falta para leer se carga al pedirlo.
import { app } from './contexto.js';
import { Motor, precargarMotor } from './motor.js';
import { Visor } from './visor.js';
import { Edicion } from './edicion.js';
import { Ajuste, Modo, Tema, precargar } from './vista.js';
import { $, h, aviso, decir, dialogo, preguntar, hoja, menu, vestir, cambiarIcono, leer, guardar, limitar } from './base.js';
import { T, Tn, porciento } from './textos.js';
import { Buscador } from './buscar.js';
import { recientes, huella, ensenar, portada } from './inicio.js';
import * as origen from './origen.js';

precargar(); precargarMotor();
const visor = new Visor($('documento')), ed = new Edicion(visor), cuerpo = document.body.classList;
const ajustes = { papel: Tema.CLARO, propio: 0xc7edcc, aspecto: 'light dark', ...leer('ajustes', {}), disposicion: { modo: 0, ancha: false, portada: true, ...leer('ajustes', {}).disposicion } };
const guardarAjustes = () => guardar('ajustes', ajustes);
Object.assign(app, { visor, ed, ajustes, menu, aviso, abrir });

// Las partes que se cargan al usarlas. Los nombres van escritos enteros: al desplegar llevan la versión.
const una = f => { let p; return () => (p ??= f().catch(e => { p = null; aviso(T('No se ha podido cargar esta parte. Comprueba la conexión.')); throw e; })); };
const piezas = {
  ajustes: una(() => import('./ajustes.js')), sellos: una(() => import('./sellos.js')), lectura: una(() => import('./lectura.js')), firmas: una(() => import('./firmas.js')), organizar: una(() => import('./organizar.js')), imprimir: una(() => import('./imprimir.js')),
  anotar: una(async () => { const m = await import('./anotar.js'); piezas.anotador = new m.Anotador(visor, ed); return m; }),
  panel: una(async () => { const { Panel, guardarAdjunto } = await import('./panel.js'); return { panel: (piezas.elPanel = new Panel(visor)), guardarAdjunto }; }),
};
piezas.buscador = new Buscador(visor);
app.anotador = async () => (await piezas.anotar(), piezas.anotador);

/* ---------- pantalla ---------- */

const estrecha = matchMedia('(max-width: 640px), (max-height: 480px) and (pointer: coarse)');
function medirPantalla() {
  const antes = app.movil; app.movil = estrecha.matches; cuerpo.toggle('movil', app.movil);
  if (antes !== app.movil && piezas.elPanel?.abierto) piezas.elPanel.cerrar();
  margenes(); disponer(); barras(true);
}
const margenes = () => app.movil && !cuerpo.contains('presentacion') ? visor.ponerMargen($('cabecera').offsetHeight, 72) : visor.ponerMargen(0, 0);
estrecha.addEventListener('change', medirPantalla);

/** Reparte las páginas según lo elegido y la forma de la ventana. */
function disponer() {
  const d = ajustes.disposicion, w = visor.marco.clientWidth, a = visor.marco.clientHeight, ancha = d.ancha && visor.vista?.paginas > 1 && (app.movil ? w > a * 1.2 && w >= 560 : w > a);
  const n = { modo: d.modo === 1 ? Modo.PAGINA : Modo.CONTINUO, columnas: d.modo === 2 || ancha ? 2 : 1, portada: d.portada }, v = visor.disposicion;
  guardarAjustes();
  if (!cuerpo.contains('presentacion') && (n.modo !== v.modo || n.columnas !== v.columnas || n.portada !== v.portada)) visor.disponer(n);
}
app.disponer = disponer;
new ResizeObserver(() => { $('centro').style.setProperty('--ancho', `${$('centro').clientWidth}px`); const w = $('centro').clientWidth; cuerpo.toggle('sin-pasos', w < 470); cuerpo.toggle('sin-zoom', w < 400); if (visor.vista) disponer(); }).observe($('centro'));

/** Enseña o esconde las barras. En pantallas grandes solo se aparta la pastilla. */
let mover = 0, relojEtiqueta;
function barras(si) { cuerpo.toggle('sin-barras', !si); mover = 0; if (!si) $('etiqueta').classList.add('ver'); }
visor.addEventListener('libre', () => { if (app.movil) barras(cuerpo.contains('sin-barras')); });
$('centro').addEventListener('pointermove', e => { if (e.pointerType !== 'touch' && !app.movil && cuerpo.contains('sin-barras') && Math.abs(e.movementX) + Math.abs(e.movementY) > 0) barras(true); });
$('pastilla').addEventListener('focusin', () => barras(true)); $('cabecera').addEventListener('focusin', () => barras(true));

function pintarEstado(e) {
  const v = visor.vista;
  if (!v) return;
  const p = v.pagina, nombre = etiqueta(p), n = v.paginas;
  if (document.activeElement !== $('pagina')) $('pagina').value = nombre;
  $('total').textContent = `/ ${n}`; $('b-pagina').textContent = `${nombre} / ${n}`; $('b-zoom').textContent = porciento(v.escala * 100);
  $('etiqueta').textContent = $('burbuja').textContent = `${nombre} / ${n}`;
  cuerpo.toggle('por-paginas', visor.disposicion.modo === Modo.PAGINA);
  $('b-subir').disabled = p === 0; $('b-bajar').disabled = p >= n - 1;
  const si = app.doc?.marcas.includes(p); cambiarIcono($('b-marcador'), si ? 'marcado' : 'marcador', T(si ? 'Quitar marcador (Ctrl+D)' : 'Añadir marcador (Ctrl+D)')); $('b-marcador').ariaPressed = String(!!si);
  if (e?.desplazado) {
    mover += Math.abs(e.desplazado);
    if (mover > 12 && !cuerpo.contains('sin-barras') && !$('pastilla').contains(document.activeElement)) barras(false);
    $('etiqueta').classList.add('ver'); clearTimeout(relojEtiqueta);
    relojEtiqueta = setTimeout(() => { $('etiqueta').classList.remove('ver'); $('tirador').classList.remove('ver'); mover = 0; }, 1800);
    ponerTirador();
    if ($('seleccion').hidden === false) $('seleccion').hidden = true;
    clearTimeout(pintarEstado.sel); if (visor.haySeleccion && !visor.arrastra) pintarEstado.sel = setTimeout(() => visor.haySeleccion && !cuerpo.contains('anotando') && acciones(), 250);
  }
}
visor.addEventListener('cambio', pintarEstado);
visor.addEventListener('atasco', () => aviso(T('A esta página le falta contenido: no hay memoria suficiente.')));
visor.addEventListener('arrastre', e => { $('burbuja').hidden = !e.si; });
let relojVolver;
visor.addEventListener('salto', e => {
  const b = $('volver'); b.replaceChildren(T('Volver a la página %s', etiqueta(e.de))); b.hidden = false; clearTimeout(relojVolver); relojVolver = setTimeout(() => { b.hidden = true; }, 6000);
  if (app.movil) barras(false);
});
$('volver').onclick = () => { $('volver').hidden = true; visor.cambiar(v => v.atras()); };

// El tirador del borde, para recorrer deprisa un documento largo con el dedo.
const tirador = $('tirador'), pista = () => { const c = visor.marco.clientHeight; return [64, c - 64 - 72]; };
function ponerTirador() {
  const m = visor.marco, largo = m.scrollHeight - m.clientHeight, [a, b] = pista();
  tirador.hidden = !app.movil || !visor.vista || m.scrollHeight < m.clientHeight * 6;
  if (tirador.hidden || tirador.classList.contains('cogido')) return;
  tirador.classList.add('ver'); tirador.style.translate = `0 ${a + (b - a) * m.scrollTop / largo}px`;
}
tirador.addEventListener('pointerdown', e => {
  const y0 = e.clientY - (parseFloat(tirador.style.translate.split(' ')[1]) || 0), m = visor.marco, [a, b] = pista();
  tirador.setPointerCapture(e.pointerId); tirador.classList.add('cogido'); $('burbuja').hidden = false; e.preventDefault();
  tirador.onpointermove = x => { const y = limitar(x.clientY - y0, a, b); tirador.style.translate = `0 ${y}px`; $('burbuja').style.top = `${y + 14}px`; m.scrollTop = (y - a) / (b - a) * (m.scrollHeight - m.clientHeight); };
  tirador.onpointerup = tirador.onpointercancel = () => { tirador.onpointermove = tirador.onpointerup = tirador.onpointercancel = null; tirador.classList.remove('cogido'); $('burbuja').hidden = true; $('burbuja').style.top = ''; };
});

/** «iv», «A-3» o el número, según el documento. */
const etiqueta = app.etiqueta = p => app.doc?.etiquetas?.[p] || String(p + 1);
function paginaDe(s) {
  s = s.trim(); const i = app.doc.etiquetas?.findIndex(x => x && x.toLowerCase() === s.toLowerCase()) ?? -1, n = /^\d+$/.test(s) ? +s : 0;
  return i >= 0 ? i : n >= 1 && n <= visor.vista.paginas ? n - 1 : -1;
}

/* ---------- abrir ---------- */

async function pedirClave(nombre, mal) {
  const clave = h('input', { type: 'password', autocomplete: 'off', 'aria-label': T('Contraseña del documento'), placeholder: T('Contraseña') });
  const { fin } = dialogo({ titulo: T('Hace falta la contraseña'), clase: 'pregunta', foco: clave, cuerpo: [mal && h('p', { className: 'error', role: 'alert' }, T('La contraseña no es correcta')), h('p', {}, T('«%s» está protegido. La contraseña no se guarda en ningún sitio.', nombre)), clave], botones: [[T('Cancelar'), ''], [T('Abrir'), 'si', true]] });
  return await fin ? clave.value : null;
}
const FALLOS = { KV_E_FORMATO: 'No es un PDF, o está demasiado dañado para leerlo.', KV_E_MEMORIA: 'No hay memoria suficiente para abrirlo.', KV_E_PROTECCION: 'Este tipo de protección no se admite.', KV_E_FICHERO: 'El fichero ya no existe, o no se puede leer.', KV_E_CAMBIADO: 'El fichero ya no existe, o no se puede leer.', KV_E_RED: 'Se cortó la descarga. Comprueba la conexión y vuelve a intentarlo.', CAIDO: 'No hay memoria suficiente para abrirlo.' };

let abriendo = 0;
/** @param {{bytes: Blob, nombre: string, asa?, clave?, direccion?, cuando?, sitio?}} o lo que da origen.js; `sitio`, por dónde seguir */
async function abrir(o) {
  if (!o || !await conCambios()) return;
  const turno = ++abriendo;
  aviso(T('Abriendo…'), 0); cuerpo.add('abriendo');
  let motor, clave = o.clave, error;
  while (!motor && !error) {
    try { motor = await Motor.abrir(o.bytes, clave); }
    catch (e) {
      if (e.codigo !== 'KV_E_CONTRASENA') { error = e.codigo ?? 'KV_E_FICHERO'; break; }
      aviso(''); clave = await pedirClave(o.nombre, clave !== undefined);
      if (clave === null) error = 'nada';
    }
  }
  cuerpo.remove('abriendo');
  if (turno !== abriendo) return motor?.cerrar();
  aviso('');
  if (error) {
    if (error === 'nada') { if (!app.doc) ensenar(); return; }
    const texto = T(FALLOS[error] ?? FALLOS.KV_E_FORMATO);
    if (app.doc) preguntar(T('No se puede abrir el documento'), texto, [[T('Cerrar'), '', true]]); else ensenar({ titulo: T('No se puede abrir el documento'), texto });
    return;
  }
  const id = await huella(o.bytes).catch(() => null), antes = id && await recientes.dar(id), { info } = motor;
  if (turno !== abriendo) return motor.cerrar();
  await recordar();
  app.doc = { ...o, id, clave, tamano: o.bytes.size, marcas: (antes?.marcas ?? []).filter(p => p < info.paginas), guardable: info.guardable === 0 || info.guardable === true, firmado: !!(info.rasgos & 1), protegido: clave !== undefined, portada: antes?.portada };
  const estado = o.sitio ?? antes?.estado ?? {}, pedida = /[#&]page=(\d+)/.exec(o.direccion ?? location.hash);
  if (pedida) Object.assign(estado, { pagina: limitar(+pedida[1], 1, info.paginas) - 1, y: undefined });
  if (estado.reparto) Object.assign(ajustes.disposicion, estado.reparto);
  $('inicio').hidden = true; cuerpo.add('con-doc'); $('seleccion').hidden = true; $('volver').hidden = true;
  margenes();
  piezas.buscador.escuchar(motor);
  await visor.abrir(motor, { ...estado, disposicion: undefined, tema: ajustes.papel });
  ed.empezar(motor); disponer(); pintarPapel(); barras(true);
  motor.addEventListener('perdido', () => aviso(T('No hay memoria suficiente para abrirlo.')));
  motor.addEventListener('sinLetras', () => visor.motor === motor && aviso(T('Este PDF usa letras chinas, japonesas o coreanas que no lleva dentro, y no se han podido bajar. Comprueba la conexión.'), 0, [T('Reintentar'), () => motor.reintentarLetras()]));
  $('titulo').textContent = o.nombre; pintarEstado(); pintarCambios();
  $('b-firmas').hidden = !app.doc.firmado; $('b-lapiz').hidden = !app.doc.guardable;
  piezas.elPanel?.empezar(); app.indice.de = null; armarAtras();
  if (!document.querySelector('dialog[open]')) visor.marco.focus({ preventScroll: true });
  if (info.rasgos & 8) aviso(T('Este formulario XFA es dinámico. KriptaView solo muestra sus páginas estáticas. Para rellenarlo necesitas un lector compatible con XFA.'), 12000);
  else if (o.revision) aviso(T('Estás viendo la versión firmada, anterior a los cambios del archivo.'), 9000);
  completar(motor);
}
app.abierto = () => app.doc;
/** Lo que puede llegar después de la primera página. */
async function completar(motor) {
  const pedir = (op, d = {}) => motor.leer(op, d).then(r => r.lista, () => []), doc = app.doc;
  const [etiquetas, capas, adjuntos] = [await pedir('etiquetas'), await pedir('capas'), await pedir('adjuntos', { pagina: -1 })];
  if (app.doc !== doc) return;
  Object.assign(doc, { etiquetas: etiquetas.length ? etiquetas : null, capas, adjuntos: adjuntos.map(a => ({ ...a, pagina: -1 })) });
  pintarEstado(); if (piezas.elPanel?.abierto) { piezas.elPanel.empezar(); }
  if (doc.id && !doc.protegido && !doc.portada && !doc.revision) doc.portada = await portada(motor).catch(() => null);
  if (app.doc === doc) recordar();
}
/** El índice del documento; se lee una vez. */
app.indice = async () => { if (app.indice.de !== visor.motor) { app.indice.de = visor.motor; app.indice.v = visor.motor.leer('indice', {}).then(r => r.lista, () => []); } return app.indice.v; };

async function recordar() {
  const d = app.doc;
  if (!d?.id || !visor.vista || d.revision || cuerpo.contains('presentacion')) return;
  const { disposicion, ...estado } = visor.estado();
  await recientes.poner({ id: d.id, nombre: d.nombre, pagina: estado.pagina, paginas: visor.vista.paginas, cuando: Date.now(), estado: { ...estado, reparto: { ...ajustes.disposicion } }, marcas: d.marcas, portada: d.portada ?? null, asa: d.asa ?? null });
}
addEventListener('pagehide', () => recordar());
document.addEventListener('visibilitychange', () => { if (document.hidden) recordar(); });
addEventListener('beforeunload', e => { if (ed.sucia) { e.preventDefault(); e.returnValue = ''; } });

async function cerrar() {
  if (!app.doc || !await conCambios()) return;
  await recordar(); recientes.podar();
  soltarHerramientas(); if (piezas.elPanel?.abierto) piezas.elPanel.cerrar(); if (piezas.buscador?.abierto) piezas.buscador.cerrar();
  app.doc = null; if (enDoc()) history.back(); visor.cerrar(); cuerpo.remove('con-doc', 'sin-barras'); aviso(''); $('volver').hidden = $('seleccion').hidden = true;
  $('titulo').textContent = document.title = 'KriptaView'; ed.empezar(null);
  await ensenar(); ($('inicio').querySelector('.tarjeta') ?? $('elegir'))?.focus();
}
function soltarHerramientas() { piezas.anotador?.soltar(); ed.formularios?.cerrarBarra(); visor.quitarSeleccion(); }

/* ---------- guardar ---------- */

function pintarCambios() {
  const d = app.doc, b = $('b-guardar');
  if (!d) return;
  const falta = d.asa ? ed.ahora !== ed.enSitio : ed.sucia;
  b.hidden = !falta; b.disabled = !!d.guardando;
  b.textContent = T(d.asa || app.movil ? 'Guardar' : 'Guardar una copia'); b.title = T(d.asa ? 'Guardar los cambios (Ctrl+S)' : 'Guardar una copia con los cambios (Ctrl+S)');
  document.title = `${ed.sucia ? '• ' : ''}${d.nombre} — KriptaView`;
  if (falta && app.movil && cuerpo.contains('sin-barras') && !cuerpo.contains('anotando')) barras(true);
}
ed.addEventListener('cambio', pintarCambios);

const NO_GUARDADO = { KV_E_CONTRASENA: 'No se pueden guardar cambios con este tipo de cifrado.', KV_E_MEMORIA: 'Falta memoria para guardar. Tus cambios siguen aquí: cierra otros programas y vuelve a intentarlo.', KV_E_LETRA: 'Algún texto lleva caracteres que no se pueden escribir en este documento.', KV_E_ARGUMENTO: 'Revisa los valores del formulario y las anotaciones.', KV_E_FORMATO: 'El documento está dañado en alguna parte y no se han podido aplicar los cambios.',
  CAMBIADO: 'Otro programa ha cambiado este fichero o lo ha quitado de su sitio. No se ha tocado. Tus cambios siguen aquí: puedes guardar una copia.', LLENO: 'No queda espacio en el disco. El fichero está como estaba y tus cambios siguen aquí: puedes guardar una copia en otro sitio.', SITIO: 'No se puede escribir en ese sitio. Tus cambios siguen aquí: puedes guardar una copia en otro.' };
const motivo = e => e.codigo ?? (e.name === 'QuotaExceededError' ? 'LLENO' : 'SITIO');
async function noGuardado(e) {
  const d = app.doc, m = NO_GUARDADO[motivo(e)] ?? NO_GUARDADO.KV_E_FORMATO;
  return await preguntar(T('No se ha guardado'), T(m), [[T('Cancelar'), ''], [T('Guardar una copia…'), 'copia', true]]) === 'copia' && app.doc === d ? guardarCopia() : false;
}
/** El documento con los cambios. Se vuelve a abrir antes de darlo por bueno. */
async function conLosCambios(foto = ed.ahora) {
  if (!Object.keys(foto.campos).length && !foto.nuevas.length && !Object.keys(foto.notas).length) return visor.motor.bytes();
  const { bytes } = await visor.motor.producir('guardar', ed.paraGuardar(foto)), prueba = await Motor.abrir(bytes, app.doc.clave, { obreros: 1 }), n = prueba.info.paginas;
  prueba.cerrar();
  if (n !== visor.vista.paginas) throw Object.assign(new Error('KV_E_FORMATO'), { codigo: 'KV_E_FORMATO' });
  return bytes;
}
app.conLosCambios = conLosCambios;
async function guardarEnSitio() {
  const d = app.doc, foto = ed.ahora;
  if (!d) return false;
  if (d.guardando) { aviso(T('Ya se está guardando.')); return false; }
  if (foto === ed.enSitio) { aviso(T('No hay cambios que guardar.')); return true; }
  if (!d.asa) return guardarCopia();
  ed.formularios?.cerrarBarra();
  // Lo primero, el permiso: el navegador solo lo pide mientras dura la pulsación.
  try { if (await d.asa.requestPermission({ mode: 'readwrite' }) !== 'granted') return noGuardado({ codigo: 'SITIO' }); } catch { return noGuardado({ codigo: 'SITIO' }); }
  if (d.firmado && !d.firmaVista) {
    const r = await preguntar(T('Este documento está firmado'), T('La firma solo cubre el documento tal como estaba al firmarlo. Si guardas tus cambios en él, puede dejar de ser válida para quien la compruebe.'), [[T('Cancelar'), ''], [T('Guardar de todos modos'), 'si'], [T('Guardar una copia…'), 'copia', true]]);
    if (r !== 'si') return r === 'copia' && guardarCopia();
    d.firmaVista = true;
  }
  d.guardando = true; pintarCambios();
  try {
    const bytes = await conLosCambios(foto), ahora = await d.asa.getFile().catch(() => null);
    if (!ahora || ahora.lastModified !== d.cuando || ahora.size !== d.tamano) throw { codigo: 'CAMBIADO' };
    if (!d.enMemoria) {                            // al escribir encima, el File con el que se abrió deja de poder leerse
      d.bytes = new Blob([await (await visor.motor.bytes()).arrayBuffer()], { type: 'application/pdf' }); d.enMemoria = true;
      await visor.motor.cambiarFuente?.(d.bytes);
    }
    await origen.escribir(d.asa, bytes);
    const f = await d.asa.getFile(), id = await huella(bytes), viejo = d.id;
    Object.assign(d, { cuando: f.lastModified, tamano: f.size, id, guardando: false });
    ed.guardada = ed.enSitio = foto; pintarCambios();
    aviso(T(ed.ahora === foto ? 'Guardado' : 'Guardado. Hay cambios posteriores sin guardar.'));
    await recordar(); if (viejo && viejo !== id) recientes.quitar(viejo);
    return true;
  } catch (e) { d.guardando = false; pintarCambios(); return noGuardado(e); }
}
const sinPdf = s => s.replace(/\.pdf$/i, '');
async function guardarCopia() {
  const d = app.doc, foto = ed.ahora;
  if (!d) return false;
  if (d.guardando) { aviso(T('Ya se está guardando una copia.')); return false; }
  ed.formularios?.cerrarBarra(); d.guardando = true; pintarCambios();
  const listo = conLosCambios(foto); listo.catch(() => {});
  try {
    const r = await origen.guardarFichero(listo, `${sinPdf(d.nombre)} - ${T('copia')}.pdf`), bytes = await listo;
    d.guardando = false;
    if (r) { ed.guardada = foto; avisarCopia({ bytes, nombre: r.nombre, asa: r.asa, clave: d.clave, sitio: visor.vista && visor.estado() }, ed.ahora === foto ? undefined : 'Copia guardada. Hay cambios posteriores sin guardar.'); }
    if (app.doc === d) pintarCambios();
    return !!r;
  } catch (e) { d.guardando = false; pintarCambios(); return noGuardado(e); }
}
const avisarCopia = app.avisarCopia = (o, texto = 'Copia guardada. Puedes abrirla en otra ventana.') => aviso(T(texto), 12000, [T('Abrir copia'), () => otraVentana(o)]);
/** Otra pestaña con un documento recién hecho: lo recoge ella misma de esta. */
const pasados = new Map();
function otraVentana(o) {
  const id = String(pasados.size + 1); pasados.set(id, o);
  if (!open(`${location.pathname}?copia=${id}`, '_blank')) { pasados.delete(id); abrir(o); }
}
app.otraVentana = otraVentana;

/** Antes de algo que perdería los cambios. Devuelve si se puede seguir. */
async function conCambios() {
  ed.formularios?.cerrarBarra();
  if (!app.doc || !ed.sucia) return true;
  const r = await preguntar(T('¿Guardar los cambios?'), T('Hay cambios en «%s» que aún no están guardados.', app.doc.nombre), [[T('Descartar'), 'no'], [T('Cancelar'), ''], [T(app.doc.asa ? 'Guardar' : 'Guardar una copia…'), 'si', true]]);
  return r === 'no' || r === 'si' && guardarEnSitio();
}

/* ---------- órdenes ---------- */

const PAPELES = [Tema.CLARO, Tema.SEPIA, Tema.OSCURO, Tema.INVERTIR];
function pintarPapel() {
  const v = visor.vista;
  if (!v) return;
  visor.marco.style.setProperty('--papel', v.color(visor.tema, 0xffffff)); visor.marco.classList.toggle('oscuras', v.oscuro(visor.tema));
}
const acciones = async () => { const m = await piezas.anotar(); if (visor.haySeleccion) m.accionesDeSeleccion(); };
const conDoc = f => (...x) => app.doc ? f(...x) : undefined;
const irA = p => { if (p < 0) aviso(T('No existe esa página')); else visor.saltar({ pagina: p }); return p >= 0; };

const ordenes = Object.assign(app.ordenes, {
  abrir: async () => abrir(await origen.elegir()),
  cerrar,
  guardar: conDoc(guardarEnSitio), copia: conDoc(guardarCopia),
  recargar: conDoc(async () => {
    const d = app.doc;
    if (d.revision) return aviso(T('La versión firmada es una copia fija. Para ver el archivo actual, ábrelo con Ctrl+O.'));
    if (d.asa) try { return await abrir({ ...await origen.deAsa(d.asa), clave: d.clave, sitio: visor.estado() }); } catch { aviso(T('El fichero ya no existe, o no se puede leer.')); }
  }),
  imprimir: conDoc(async () => (await piezas.imprimir()).imprimir()),
  propiedades: conDoc(async () => (await piezas.ajustes()).propiedades()),
  ajustes: conDoc(async () => (await piezas.ajustes()).ajustesDeLectura()),
  atajos: async () => (await piezas.ajustes()).atajos(), acerca: async () => (await piezas.ajustes()).acerca(),
  papel(t) { ajustes.papel = t; guardarAjustes(); visor.ponerTema(t); pintarPapel(); },
  aspecto(a) { ajustes.aspecto = a; document.documentElement.style.colorScheme = a; guardarAjustes(); },
  panel: conDoc(async id => (await piezas.panel()).panel.alternar(id)),
  buscar: conDoc(async (texto, seguir) => { const b = piezas.buscador; if (seguir) b.ir(seguir); else b.abrir(texto ?? (visor.haySeleccion ? (await visor.textoElegido()).replace(/\s+/g, ' ').trim().slice(0, 200) : '')); }),
  buscarSeleccion: async () => { const s = (await visor.textoElegido()).replace(/\s+/g, ' ').trim().slice(0, 200); visor.quitarSeleccion(); ordenes.buscar(s); },
  marcador: conDoc(p => {
    const d = app.doc; p ??= visor.vista.pagina; const si = !d.marcas.includes(p);
    d.marcas = si ? [...d.marcas, p].sort((a, b) => a - b) : d.marcas.filter(x => x !== p);
    aviso(T(si ? 'Página %s marcada' : 'Página %s sin marcador', etiqueta(p)), 2500); pintarEstado(); piezas.elPanel?.ponerMarcas(); recordar();
  }),
  completa: () => document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen?.(),
  presentar: conDoc(presentar),
  organizar: conDoc(async () => { soltarHerramientas(); (await piezas.organizar()).organizar(); }),
  firmas: conDoc(async campo => (await piezas.firmas()).firmas(campo)),
  leerTexto: conDoc(async () => (await piezas.lectura()).lectura('texto')), leerElementos: conDoc(async () => (await piezas.lectura()).lectura('elementos')),
  cambiarCapa: async (id, si) => { const { lista } = await visor.motor.cambiarCapa(id, si); app.doc.capas = lista; ed.olvidar(); visor.renovar(true); piezas.elPanel?.ponerCapas(); piezas.buscador?.repetir(); },
  guardarAdjunto: async a => (await piezas.panel()).guardarAdjunto(a),
  deshacer: () => { if (!ed.deshacer()) aviso(T('Nada que deshacer.'), 2000); else decir(T('Cambio deshecho')); }, rehacer: () => { if (!ed.deshacer(true)) aviso(T('Nada que rehacer.'), 2000); else decir(T('Cambio rehecho')); },
  anotar: conDoc(async () => { const a = await app.anotador(); a.alternar(); }),
  util: conDoc(async c => { const a = await app.anotador(); a.elegir(a.util === c ? 0 : c); }),
  marcar: conDoc(async (clase, color) => { const a = await app.anotador(); if (visor.haySeleccion) return a.marcar(clase, color); a.elegir(a.util === clase ? 0 : clase); }),
  comentar: conDoc(async () => (await app.anotador()).comentar()),
  verNota: async n => (await app.anotador()).ver(n),
  insertarImagen: conDoc(async () => { if ((await app.anotador()).sePuede()) (await piezas.sellos()).elegirImagen(); }),
  dibujarFirma: conDoc(async campo => { if ((await app.anotador()).sePuede()) (await piezas.sellos()).dibujarFirma(campo); }),
  copiar: conDoc(async () => {
    if (!visor.haySeleccion) return;
    const s = visor.textoElegido();
    try {                                          // Safari solo deja copiar mientras dura la pulsación: se le da la promesa
      if (globalThis.ClipboardItem) await navigator.clipboard.write([new ClipboardItem({ 'text/plain': s.then(t => new Blob([t], { type: 'text/plain' })) })]);
      else await navigator.clipboard.writeText(await s);
      aviso(T('Copiado'), 1500);
    } catch { try { await navigator.clipboard.writeText(await s); aviso(T('Copiado'), 1500); } catch { aviso(T('No se pudo copiar el texto.')); } }
  }),
  seleccionarPagina: conDoc(() => visor.elegirTodo(visor.tramo()?.[0].pagina ?? visor.vista.pagina)),
  compartirTexto: async () => { const text = await visor.textoElegido(); navigator.share({ text }).catch(() => {}); },
  compartir: conDoc(async () => {
    const d = app.doc, r = ed.sucia ? await preguntar(T('¿Guardar los cambios?'), T('Hay cambios en «%s» que aún no están guardados.', d.nombre), [[T('Cancelar'), ''], [T('Seguir sin ellos'), 'no'], [T('Compartir'), 'si', true]]) : 'no';
    if (!r) return;
    const files = [new File([r === 'si' ? await conLosCambios() : await visor.motor.bytes()], d.nombre, { type: 'application/pdf' })];
    if (!navigator.canShare?.({ files })) return aviso(T('Este documento no se puede compartir'));
    navigator.share({ files }).catch(e => { if (e.name !== 'AbortError') aviso(T('Este documento no se puede compartir')); });
  }),
  async enlace(uri) {
    if (!/^(https?|mailto|tel):/i.test(uri)) return aviso(T('No se puede abrir este tipo de enlace.'));
    const r = await preguntar(T('¿Abrir el enlace?'), uri, [[T('Cancelar'), ''], [T('Copiar el enlace'), 'copiar'], [T('Abrir'), 'si', true]]);
    if (r === 'si') open(uri, '_blank', 'noopener,noreferrer');
    if (r === 'copiar') { await navigator.clipboard.writeText(uri).then(() => aviso(T('Copiado'), 1500), () => {}); }
  },
  irAPagina: conDoc(() => {
    if (!app.movil && !cuerpo.contains('presentacion')) { barras(true); return $('pagina').focus(); }
    const e = h('input', { value: etiqueta(visor.vista.pagina), inputMode: app.doc.etiquetas ? 'text' : 'numeric', autocomplete: 'off', enterKeyHint: 'go', 'aria-label': T('Ir a la página') }), mal = h('p', { className: 'error', role: 'alert' });
    const d = dialogo({ titulo: T('Ir a la página'), clase: 'pregunta', foco: e, cuerpo: [e, h('p', { className: 'suave' }, Tn(visor.vista.paginas, '%d página', '%d páginas', visor.vista.paginas)), mal], botones: [[T('Cancelar'), ''], [T('Ir'), 'si', true]] });
    d.e.querySelector('form').addEventListener('submit', x => { const p = paginaDe(e.value); if (p < 0) { x.preventDefault(); mal.textContent = T('No existe esa página'); } else visor.saltar({ pagina: p }); });
  }),
  acercar: () => visor.cambiar((v, x, y) => v.zoomPaso(1, x, y)), alejar: () => visor.cambiar((v, x, y) => v.zoomPaso(-1, x, y)),
  verNotaLibre: conDoc(() => ordenes.util(4)),
});
visor.addEventListener('enlace', e => ordenes.enlace(e.uri));

/** Las opciones del documento, en el orden de Linux o, en el teléfono, en el de Android. */
function opciones() {
  const d = app.doc, s = ordenes, m = app.movil, puede = d.guardable, compartir = navigator.canShare && { t: T('Compartir'), al: s.compartir };
  const comunes = [d.capas?.length > 0 && { t: T('Capas'), al: () => s.panel('capas') }, (!m || d.adjuntos?.length > 0) && { t: T('Adjuntos'), al: () => s.panel('adjuntos') }, { t: T('Propiedades'), atajo: 'Ctrl+I', al: s.propiedades }, document.fullscreenEnabled && { t: T('Pantalla completa'), atajo: 'F11', al: s.completa }];
  const lista = m ? [puede && { t: T('Dibujar'), al: () => s.util(6) }, puede && { t: T('Añadir una nota'), al: s.verNotaLibre }, puede && { t: T('Dibujar firma…'), al: () => s.dibujarFirma() }, puede && { t: T('Insertar imagen…'), al: s.insertarImagen }, compartir, { t: T('Imprimir'), al: s.imprimir }, ...comunes, null, { t: T('Guardar una copia…'), al: s.copia }, { t: T('Organizar páginas y unir PDF…'), al: s.organizar }, { t: T('Firmas digitales…'), al: () => s.firmas() }, { t: T('Leer el texto'), al: s.leerTexto }, null, { t: T('Abrir otro documento'), al: s.abrir }, { t: T('Acerca de'), al: s.acerca }]
    : [puede && { t: T('Dibujar'), atajo: T('Ctrl+Mayús+P'), al: () => s.util(6) }, puede && { t: T('Añadir una nota'), atajo: T('Ctrl+Mayús+M'), al: s.verNotaLibre }, { t: T('Imprimir'), atajo: 'Ctrl+P', al: s.imprimir }, ...comunes, { t: T('Abrir otro documento'), atajo: 'Ctrl+O', al: s.abrir }, null,
      { t: T('Guardar una copia…'), atajo: T('Ctrl+Mayús+S'), al: s.copia }, compartir, { t: T('Organizar páginas y unir PDF…'), atajo: T('Ctrl+Mayús+O'), al: s.organizar }, { t: T('Firmas digitales…'), atajo: 'F12', al: () => s.firmas() }, null,
      { t: T('Leer el texto'), atajo: 'F7', al: s.leerTexto }, { t: T('Elementos de la página'), atajo: 'F8', al: s.leerElementos }, { t: T('Presentación'), atajo: 'F5', al: s.presentar }, d.asa && { t: T('Volver a cargar'), atajo: 'Ctrl+R', al: s.recargar }, null, { t: T('Atajos de teclado'), atajo: 'F1', al: s.atajos }, { t: T('Acerca de'), al: s.acerca }, origen.devolver && { t: T('Abrir con el visor del navegador'), al: origen.devolver }, { t: T('Cerrar'), al: cerrar }];
  menu($('b-mas'), lista);
}
function menuZoom() {
  const v = visor.vista, e = h('input', { inputMode: 'decimal', autocomplete: 'off', value: porciento(v.escala * 100), 'aria-label': T('Zoom en porcentaje'), title: T('Porcentaje entre 5 y 6400. Pulsa Intro para aplicar.') });
  const z = x => () => visor.cambiar((k, cx, cy) => k.zoom(x, cx, cy)), aj = (t, a) => ({ t: T(t), tipo: 'opcion', si: v.ajuste === a, al: () => visor.cambiar(k => k.ajustar(a)) });
  const m = menu($('b-zoom'), [h('div', { className: 'entrada-zoom' }, e), aj('Ajustar al ancho', Ajuste.ANCHO), aj('Ajustar a la página', Ajuste.PAGINA), aj('Automático', Ajuste.AUTO), null, ...[50, 75, 100, 125, 150, 200].map(x => ({ t: porciento(x), tipo: 'opcion', si: !v.ajuste && Math.round(v.escala * 100) === x, al: z(x / 100) }))], { titulo: T('Escala de la página'), clase: 'corto' });
  e.onkeydown = x => {
    if (x.key !== 'Enter') return;
    x.preventDefault();                            // al cerrarse, el foco vuelve al botón: en WebKitGTK ese Intro lo pulsaba otra vez
    const n = parseFloat(e.value.replace(',', '.'));
    if (n >= 5 && n <= 6400) { m.hidePopover(); z(n / 100)(); } else { aviso(T('Indica un valor entre 5 y 6400 %.')); e.select(); }
  };
  e.select();
}

/* ---------- botones ---------- */

vestir(document);
const pulsar = (id, f) => { $(id).onclick = () => f(); };
pulsar('b-atras', () => cerrar()); pulsar('b-guardar', ordenes.guardar); pulsar('b-lapiz', ordenes.anotar); pulsar('b-marcador', ordenes.marcador); pulsar('b-firmas', () => ordenes.firmas()); pulsar('b-mas', opciones); pulsar('b-info', ordenes.acerca);
pulsar('b-buscar', () => piezas.buscador?.abierto ? piezas.buscador.cerrar() : ordenes.buscar()); pulsar('b-panel', () => ordenes.panel()); pulsar('b-ajustes', ordenes.ajustes); pulsar('b-pagina', ordenes.irAPagina); pulsar('b-zoom', menuZoom);
pulsar('b-subir', () => visor.pasar(-1)); pulsar('b-bajar', () => visor.pasar(1)); pulsar('b-alejar', ordenes.alejar); pulsar('b-acercar', ordenes.acercar);
pulsar('b-aspecto', () => menu($('b-aspecto'), [['light dark', 'Sistema'], ['light', 'Claro'], ['dark', 'Oscuro']].map(([a, t]) => ({ t: T(t), tipo: 'opcion', si: ajustes.aspecto === a, al: () => ordenes.aspecto(a) })), { titulo: T('Aspecto'), clase: 'corto' }));
$('b-pagina').title = $('pagina').title = T('Ir a la página (Ctrl+Alt+G)'); $('pagina').ariaLabel = T('Ir a la página'); $('b-zoom').title = T('Escala de la página');
$('pagina').onfocus = () => $('pagina').select();
$('pagina').onkeydown = e => {
  if (e.key === 'Enter') { e.preventDefault(); if (irA(paginaDe($('pagina').value))) visor.marco.focus({ preventScroll: true }); else $('pagina').select(); }
  if (e.key === 'Escape') { e.stopPropagation(); visor.marco.focus({ preventScroll: true }); }
  if (e.key === 'ArrowUp' || e.key === 'ArrowDown') { e.preventDefault(); visor.pasar(e.key === 'ArrowUp' ? -1 : 1); $('pagina').value = etiqueta(visor.vista.pagina); $('pagina').select(); }
};
$('pagina').onblur = () => pintarEstado();
app.alPanel = () => { $('b-panel').ariaPressed = String(!!piezas.elPanel?.abierto); };

visor.addEventListener('elegida', async () => { if (cuerpo.contains('anotando') && piezas.anotador.soltada()) return; if (!cuerpo.contains('presentacion')) acciones(); });
visor.addEventListener('seleccion', () => { $('seleccion').hidden = true; });
visor.addEventListener('sobre', e => { visor.marco.classList.toggle('sobre-nota', !cuerpo.contains('anotando') && !!ed.notaEn(e.lugar)); });
visor.addEventListener('toque', e => {
  if (cuerpo.contains('presentacion')) { e.preventDefault(); return visor.pasar(e.x < innerWidth / 3 ? -1 : 1); }
  if (piezas.anotador) { if (piezas.anotador.toque(e.lugar)) e.preventDefault(); }
  else { const n = ed.notaEn(e.lugar, app.movil ? 10 : 4); if (n && (n.texto || ed.editable(n))) { e.preventDefault(); ordenes.verNota(n); } }
});
visor.marco.addEventListener('pointerdown', () => { ed.formularios?.cerrarBarra(); $('seleccion').hidden = true; if (!piezas.anotador && app.doc?.guardable) piezas.anotar(); }, { capture: true });
// Una nota puesta sobre un enlace manda más que él.
visor.marco.addEventListener('click', e => {
  const n = e.detail && e.target.closest('.enlace') && ed.notaEn(visor.lugar(e), 4);
  if (n && (n.texto || ed.editable(n))) { e.preventDefault(); e.stopPropagation(); ordenes.verNota(n); }
}, { capture: true });
visor.marco.addEventListener('contextmenu', e => { if (e.target.closest('a')) return; e.preventDefault(); if (visor.tactil) return; if (visor.haySeleccion) acciones(); else if (app.doc && !cuerpo.contains('presentacion')) opciones(); });

/* ---------- presentación ---------- */

let antesDePresentar = null;
async function presentar() {
  if (antesDePresentar) return dejarPresentacion();
  if (piezas.elPanel?.abierto) piezas.elPanel.cerrar();
  if (piezas.buscador?.abierto) piezas.buscador.cerrar();
  soltarHerramientas(); recordar();
  antesDePresentar = { ...visor.estado(), completa: !!document.fullscreenElement };
  cuerpo.add('presentacion'); margenes();
  await document.documentElement.requestFullscreen?.().catch(() => {});
  visor.disponer({ modo: Modo.PAGINA, columnas: 1 }); visor.cambiar(v => { v.ajustar(Ajuste.PAGINA); v.irAPagina(antesDePresentar.pagina); });
  visor.marco.focus({ preventScroll: true });
}
function dejarPresentacion() {
  const a = antesDePresentar, p = visor.vista?.pagina;
  if (!a) return;
  antesDePresentar = null; cuerpo.remove('presentacion'); margenes();
  if (!a.completa && document.fullscreenElement) document.exitFullscreen();
  if (visor.vista) { disponer(); visor.cambiar(v => { if (a.zoom) v.zoom(a.zoom, 0, 0); else v.ajustar(a.ajuste); v.irAPagina(p); }); visor.revestir(); }
}
document.addEventListener('fullscreenchange', () => { if (!document.fullscreenElement) dejarPresentacion(); cuerpo.toggle('completa', !!document.fullscreenElement); });

/* ---------- teclado: docs/ATAJOS.md ---------- */

const ZONAS = ['documento', 'busqueda', 'anotar', 'panel', 'aviso', 'pastilla', 'cabecera', 'inicio'];
function recorrer(n) {
  const v = ZONAS.map($).filter(e => e.checkVisibility() && (e.id === 'documento' ? app.doc : e.querySelector('button:not(:disabled), input, [tabindex="0"]'))), i = v.findIndex(e => e.contains(document.activeElement));
  const e = v[(i + n + v.length) % v.length];
  if (!e) return;
  if (e.id === 'pastilla') barras(true);
  (e.id === 'documento' ? e : [...e.querySelectorAll('[aria-selected=true], button:not(:disabled), input, [tabindex="0"]')].find(x => x.checkVisibility()))?.focus();
}
/** Esc deshace lo último que se abrió. Devuelve si había algo. */
function escapar() {
  const a = piezas.anotador;
  if (visor.cancelarGesto()) return true;
  if (a?.cancelarPos()) return true;
  if (ed.formularios?.cerrarBarra()) return true;
  if (!$('seleccion').hidden) { $('seleccion').hidden = true; visor.quitarSeleccion(); return true; }
  if (a?.util) { a.elegir(0); if (app.movil) a.cerrar(); return true; }
  if (piezas.buscador?.abierto) { piezas.buscador.cerrar(); return true; }
  if (visor.quitarSeleccion()) return true;
  if (a?.abierta) { a.cerrar(); return true; }
  if (antesDePresentar) { dejarPresentacion(); return true; }
  return false;
}
/* El Atrás del teléfono o del navegador: cierra lo último abierto, deshace un salto y, al final, vuelve a los recientes.
   Mientras hay documento, la página tiene un paso de más en su historia. En las extensiones, la historia es la de quien navega. */
const conAtras = !(globalThis.browser ?? globalThis.chrome)?.runtime?.id, enDoc = () => history.state?.kv === 1;
const armarAtras = () => { if (conAtras && app.doc && !enDoc()) history.pushState({ kv: 1 }, ''); };
addEventListener('popstate', () => {
  if (!app.doc || enDoc()) return;
  armarAtras();
  const d = [...document.querySelectorAll('dialog[open]')].at(-1), m = document.querySelector(':popover-open'); let hecho = true;
  if (m) m.hidePopover(); else if (d) { if (d.dispatchEvent(new Event('cancel', { cancelable: true }))) d.close(''); }
  else if (piezas.elPanel?.abierto && app.movil) piezas.elPanel.cerrar(); else if (!escapar()) { visor.cambiar(v => { hecho = v.atras(); }); $('volver').hidden = true; }
  if (!hecho) cerrar();
});
if (enDoc()) history.back();                       // se ha recargado con uno abierto
let g = 0;
document.addEventListener('keydown', e => {
  const mod = e.ctrlKey || e.metaKey, k = e.key.length === 1 ? e.key.toLowerCase() : e.key, v = visor.vista, s = ordenes, may = e.shiftKey;
  if (e.defaultPrevented || document.querySelector('dialog[open]')) return;
  const escribe = e.target.closest('input:not([type=radio], [type=checkbox], [type=range]), textarea, select'), hacer = (f, ...x) => { e.preventDefault(); f(...x); };
  if (k === 'F1') return hacer(s.atajos);
  if (mod && !e.altKey) {
    if (k === 'o') return may ? v && hacer(s.organizar) : hacer(s.abrir);
    if (!v) return;
    const f = may ? { s: s.copia, h: () => s.marcar(1), x: () => s.marcar(3), m: s.comentar, p: () => s.util(6), i: s.insertarImagen, d: () => s.dibujarFirma(), a: () => s.seleccionarPagina(), g: () => s.buscar(null, -1), z: s.rehacer }[k]
      : { f: () => s.buscar(), g: () => s.buscar(null, 1), s: s.guardar, p: s.imprimir, i: s.propiedades, d: () => s.marcador(), u: () => s.marcar(2), w: cerrar, z: s.deshacer, y: s.rehacer, r: app.doc.asa || app.doc.revision ? s.recargar : null, '+': s.acercar, '=': s.acercar, '-': s.alejar, 0: () => visor.cambiar((x, a, b) => x.zoom(1, a, b)), 9: () => visor.cambiar(x => x.ajustar(Ajuste.ANCHO)), 8: () => visor.cambiar(x => x.ajustar(Ajuste.PAGINA)),
        PageUp: () => visor.pasar(-1), PageDown: () => visor.pasar(1), a: () => visor.elegirTodo(), c: visor.haySeleccion ? s.copiar : null, Home: () => visor.saltar({ pagina: 0 }), End: () => visor.final() }[k];
    if (escribe && 'zyxcauv'.includes(k) || escribe && /Home|End/.test(k)) return;
    if (f) hacer(f);
    return;
  }
  if (mod && e.altKey) { if (e.code === 'KeyG') hacer(s.irAPagina); return; }
  if (e.altKey) {
    const f = { ArrowLeft: () => visor.cambiar(x => x.atras()), ArrowRight: () => visor.cambiar(x => x.adelante()), Home: cerrar, Enter: s.propiedades }[k];
    if (f && v && !escribe) hacer(f);
    return;
  }
  if (k === 'F6') return hacer(recorrer, may ? -1 : 1);
  if (k === 'Escape') { if (!document.querySelector(':popover-open') && escapar()) e.preventDefault(); return; }
  if (!v) return;
  const f = { F3: () => s.buscar(null, may ? -1 : 1), F4: () => s.panel(), F5: s.presentar, F7: s.leerTexto, F8: s.leerElementos, F11: s.completa, F12: () => s.firmas(), ContextMenu: () => visor.haySeleccion ? acciones() : opciones(), F10: may && (() => visor.haySeleccion ? acciones() : opciones()) }[k];
  if (f) return hacer(f);
  if (escribe || e.target.closest('.menu, #seleccion, #inicio')) return;
  const enControl = e.target.closest('button, a, [role=tab], [role=treeitem], label');
  if (enControl && (k === ' ' || k === 'Enter')) return;
  if (!enControl && piezas.anotador?.tecla(e)) return e.preventDefault();
  if (antesDePresentar) { const n = { ArrowRight: 1, ArrowDown: 1, PageDown: 1, ' ': may ? -1 : 1, Enter: 1, n: 1, j: 1, ArrowLeft: -1, ArrowUp: -1, PageUp: -1, Backspace: -1, p: -1, k: -1 }[k]; if (n) return hacer(() => visor.pasar(n)); }
  const cabe = visor.marco.scrollWidth <= visor.marco.clientWidth + 1, dosG = k === 'g' && !may && performance.now() - g < 600; g = k === 'g' && !dosG && !may ? performance.now() : 0;
  const reparto = x => { Object.assign(ajustes.disposicion, x); disponer(); }, d = ajustes.disposicion;
  const tecla = {
    ArrowUp: () => visor.desplazar(0, -60), k: () => visor.desplazar(0, -60), ArrowDown: () => visor.desplazar(0, 60), j: () => visor.desplazar(0, 60),
    ' ': () => visor.pantalla(may ? -1 : 1), PageDown: () => visor.pantalla(1), PageUp: () => visor.pantalla(-1),
    ArrowRight: () => cabe ? visor.pasar(1) : visor.desplazar(60, 0), ArrowLeft: () => cabe ? visor.pasar(-1) : visor.desplazar(-60, 0), n: () => visor.pasar(1), p: () => visor.pasar(-1),
    Home: () => visor.saltar({ pagina: 0 }), End: () => visor.final(), r: () => visor.girar(may ? -90 : 90), c: () => reparto({ modo: d.modo === 1 ? 0 : 1 }), d: () => reparto(may ? { portada: !d.portada } : { modo: d.modo === 2 ? 0 : 2 }),
    i: () => { s.papel(PAPELES[(PAPELES.indexOf(visor.tema) + 1) % 4]); }, '/': () => s.buscar(), '+': s.acercar, '-': s.alejar, g: () => { if (dosG) visor.saltar({ pagina: 0 }); else if (may) visor.final(); },
  }[k];
  if (tecla) hacer(tecla);
});

/* ---------- arrastrar y soltar, ventana ---------- */

addEventListener('dragover', e => { if ([...e.dataTransfer.types].includes('Files')) { e.preventDefault(); cuerpo.add('arrastre'); } });
addEventListener('dragleave', e => { if (!e.relatedTarget) cuerpo.remove('arrastre'); });
addEventListener('drop', async e => {
  e.preventDefault(); cuerpo.remove('arrastre');
  const i = [...e.dataTransfer.items].find(x => x.kind === 'file'), f = i?.getAsFile();
  if (!f || document.querySelector('dialog[open]')) return;
  if (f.type && f.type !== 'application/pdf' && !/\.pdf$/i.test(f.name)) return aviso(T('Arrastra un archivo PDF local.'));
  const asa = await i.getAsFileSystemHandle?.().catch(() => null);
  abrir(asa?.kind === 'file' ? await origen.deAsa(asa) : origen.deFichero(f));
});
// Otro programa ha tocado el fichero: se ofrece volver a abrirlo al volver a la ventana.
addEventListener('focus', async () => {
  const d = app.doc;
  if (!d?.asa || d.guardando || d.avisado === d.cuando) return;
  const f = await d.asa.getFile().catch(() => null);
  if (!f || app.doc !== d || d.guardando || f.lastModified === d.cuando) return;
  d.avisado = d.cuando; aviso(T('Otro programa ha cambiado este fichero. Vuelve a abrirlo para ver la versión nueva.'), 0, [T('Volver a abrir'), ordenes.recargar]);
});

/* ---------- arranque ---------- */

// Para las pruebas, y para que otra ventana recoja lo que se le pasa.
globalThis.kv = { app, visor, ed, abrir, origen, recoger: id => { const o = pasados.get(id); pasados.delete(id); return o; } };
ordenes.aspecto(ajustes.aspecto); medirPantalla();
if (/^http/.test(location.protocol)) navigator.serviceWorker?.register('./sw.js', { scope: './' }).catch(() => {});
origen.alLanzar(abrir);
try {
  const o = await origen.inicial((van, total) => aviso(T('Descargando… %s MB', (van / 1048576).toFixed(1) + (total ? ` / ${(total / 1048576).toFixed(1)}` : '')), 0));
  if (o?.incrustado) cuerpo.add('incrustado');
  if (o) await abrir(o); else if (!app.doc && !abriendo) await ensenar();
} catch { ensenar({ titulo: T('No se puede abrir el documento'), texto: T('Se cortó la descarga. Comprueba la conexión y vuelve a intentarlo.') }); }
