// SPDX-License-Identifier: AGPL-3.0-only
import { Motor, precargarMotor } from './motor.js';
import { Visor } from './visor.js';
import { Panel } from './panel.js';
import { Buscador } from './buscar.js';
import { Ajuste, Modo, Tema, precargar } from './vista.js';
import { T, traducir } from './textos.js';
import * as origen from './origen.js';

const $ = id => document.getElementById(id);
traducir(document);
precargar(); precargarMotor();
const visor = new Visor($('documento')), panel = new Panel(visor), buscador = new Buscador(visor);
let actual = null;                                 // lo que ha dado origen.js

/* ---------- ajustes: no salen de este equipo ---------- */

const leer = (k, si) => { try { return JSON.parse(localStorage.getItem(k)) ?? si; } catch { return si; } };
const guardar = (k, v) => { try { localStorage.setItem(k, JSON.stringify(v)); } catch { /* sin almacén: se olvida al cerrar */ } };

/** Sin la ruta ni el nombre: con esto se reconoce el fichero la próxima vez. */
async function huella(b) {
  const trozos = await new Blob([b.slice(0, 65536), b.slice(-65536), String(b.size)]).arrayBuffer();
  return [...new Uint8Array(await crypto.subtle.digest('SHA-256', trozos)).subarray(0, 12)].map(x => x.toString(16).padStart(2, '0')).join('');
}
function recordar() {
  if (!actual?.huella || !visor.vista) return;
  const v = leer('sitios', []).filter(x => x[0] !== actual.huella);
  v.unshift([actual.huella, visor.estado()]);
  guardar('sitios', v.slice(0, 200));
}

/* ---------- abrir ---------- */

let reloj;
function aviso(texto, dura = 0) { clearTimeout(reloj); $('aviso').textContent = texto; $('aviso').hidden = !texto; if (dura) reloj = setTimeout(() => ($('aviso').hidden = true), dura); }

$('clave').querySelector('[type=button]').onclick = () => $('clave').close('');
async function pedirClave(mal) {
  const d = $('clave'); $('clave-mal').textContent = mal ? T('Esa no es. Prueba otra vez.') : ''; $('clave-valor').value = '';
  d.returnValue = ''; d.showModal();
  await new Promise(r => d.addEventListener('close', r, { once: true }));
  const c = $('clave-valor').value; $('clave-valor').value = '';
  return d.returnValue ? c : null;
}

async function abrir(o) {
  if (!o) return;
  recordar();
  aviso(T('Abriendo…'));
  let motor, clave;
  while (!motor) {
    try { motor = await Motor.abrir(o.bytes, clave); }
    catch (e) {
      aviso('');
      if (e.codigo === 'KV_E_CONTRASENA') { clave = await pedirClave(clave !== undefined); if (clave !== null) continue; }
      else fallo(e.codigo === 'KV_E_FORMATO' ? T('No es un PDF o está demasiado dañado.') : e.codigo === 'KV_E_MEMORIA' ? T('Falta memoria para este PDF.') : T('No se ha podido abrir: {0}', e.message));
      if (!actual) $('inicio').hidden = false;
      return;
    }
  }
  o.huella = await huella(o.bytes).catch(() => null);
  actual = o; $('inicio').hidden = true;
  const estado = leer('sitios', []).find(x => x[0] === o.huella)?.[1] ?? {};
  const pedida = /[#&]page=(\d+)/.exec(o.direccion ?? location.hash);
  if (pedida) Object.assign(estado, { pagina: Math.min(+pedida[1], motor.info.paginas) - 1, y: undefined });
  buscador.escuchar(motor);
  await visor.abrir(motor, { ...estado, tema: leer('papel', Tema.CLARO) });
  aviso('');
  document.title = o.nombre;
  $('total').textContent = T('de {0}', motor.info.paginas);
  panel.abrir();
  panel.ponerMarcas((leer('marcas', {})[o.huella] ?? []).filter(p => p < motor.info.paginas));
  panel.alMarcar = v => { const { [o.huella]: _, ...resto } = leer('marcas', {}); if (o.huella) guardar('marcas', v.length ? { ...resto, [o.huella]: v } : resto); };
  visor.marco.focus();
}
const fallo = texto => aviso(texto, 8000);

/* ---------- órdenes ---------- */

const girar = n => { visor.cambiar(v => v.girar((v.giro + n + 360) % 360)); visor.repasarMarcas(); };
const papeles = [Tema.CLARO, Tema.SEPIA, Tema.OSCURO, Tema.INVERTIR];
const ponerPapel = t => { guardar('papel', t); visor.ponerTema(t); pintarPapel(t); };
function pintarPapel(t) {
  const fijos = ['#fff', '#f4ecd8', '#181818', '#000'], color = t < 4 ? fijos[t] : `#${(t & 0xffffff).toString(16).padStart(6, '0')}`;
  visor.marco.style.setProperty('--papel', color);
  const [r, g, b] = t < 4 ? [t > 1 ? 0 : 255, t > 1 ? 0 : 255, t > 1 ? 0 : 255] : [t >> 16 & 255, t >> 8 & 255, t & 255];
  visor.marco.classList.toggle('oscuras', r * .2126 + g * .7152 + b * .0722 < 118);
  document.querySelector(`[name=papel][value="${t < 4 ? t : 'propio'}"]`).checked = true;
}

const ordenes = {
  abrir: async () => abrir(await origen.elegir()),
  guardar: async () => actual && origen.guardarCopia(actual.bytes, actual.nombre),
  imprimir, propiedades,
  derecha: () => girar(90), izquierda: () => girar(-90),
  completa: () => document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen(),
  devolver: () => origen.devolver(),
};

async function propiedades() {
  if (!visor.vista) return;
  const { meta } = await visor.motor.leer('meta', {}).catch(() => ({ meta: {} }));
  const fecha = s => { const d = new Date(s); return s && !isNaN(d) ? d.toLocaleString() : s; };
  const filas = [['Fichero', actual.nombre], ['Título', meta.Title], ['Autor', meta.Author], ['Asunto', meta.Subject], ['Creado con', meta.Creator], ['Productor', meta.Producer], ['Creado', fecha(meta.CreationDate)], ['Modificado', fecha(meta.ModDate)],
    ['Versión', meta.Version], ['Páginas', visor.vista.paginas], ['Tamaño', `${(actual.bytes.size / 1048576).toLocaleString(undefined, { maximumFractionDigits: 2 })} MB`]];
  $('propiedades').querySelector('dl').replaceChildren(...filas.filter(f => f[1]).flatMap(([k, v]) => [Object.assign(document.createElement('dt'), { textContent: T(k) }), Object.assign(document.createElement('dd'), { textContent: v })]));
  $('propiedades').showModal();
}

/** Cada página, como imagen a 200 ppp y con sus colores, y al diálogo del navegador. */
async function imprimir() {
  if (!visor.vista) return;
  const { paginas, tam } = visor.motor.info, papel = $('papel'), direcciones = [];
  const recoger = () => { papel.replaceChildren(); direcciones.forEach(d => URL.revokeObjectURL(d)); };
  try {
    for (let i = 0; i < paginas; i++) {
      aviso(T('Preparando la impresión… {0} de {1}', i + 1, paginas));
      const w = Math.round((tam[2 * i] || tam[0]) * 200 / 72), h = Math.round((tam[2 * i + 1] || tam[1]) * 200 / 72);
      const { imagen } = await visor.motor.leer('pintar', { pagina: i, ancho: w, alto: h, x: 0, y: 0, w, h, giro: 0, tema: Tema.CLARO });
      const c = document.createElement('canvas'); c.width = imagen.width; c.height = imagen.height;
      c.getContext('bitmaprenderer').transferFromImageBitmap(imagen);
      direcciones.push(URL.createObjectURL(await new Promise(r => c.toBlob(r)))); c.width = 0;
      const e = new Image(); e.src = direcciones.at(-1); papel.append(e); await e.decode();
    }
    aviso(''); addEventListener('afterprint', recoger, { once: true }); print();   // no en todos espera a que se cierre el diálogo
  } catch (e) { recoger(); fallo(e.message); }
}

async function copiar() {
  const s = await visor.textoElegido();
  if (s) { await navigator.clipboard.writeText(s); aviso(T('Copiado'), 1200); }
}

/* ---------- cabecera ---------- */

$('abrir').onclick = $('elegir').onclick = ordenes.abrir;
$('ver-panel').onclick = () => panel.alternar();
$('anterior').onclick = () => visor.pasar(-1); $('siguiente').onclick = () => visor.pasar(1);
$('alejar').onclick = () => visor.cambiar((v, x, y) => v.zoomPaso(-1, x, y)); $('acercar').onclick = () => visor.cambiar((v, x, y) => v.zoomPaso(1, x, y));
$('buscar').onclick = () => buscador.abierto ? buscador.cerrar() : buscador.abrir();
$('pagina').onfocus = () => $('pagina').select();
$('pagina').onkeydown = e => { if (e.key === 'Enter') visor.marco.focus(); };
$('pagina').onchange = () => { const n = parseInt($('pagina').value, 10); if (n >= 1 && n <= visor.vista?.paginas) visor.cambiar(v => v.ir({ pagina: n - 1, x: NaN, y: NaN, zoom: 0 })); pintarEstado(); visor.marco.focus(); };
for (const b of document.querySelectorAll('#menu-zoom button')) b.onclick = () => { $('menu-zoom').hidePopover(); visor.cambiar((v, x, y) => b.dataset.ajuste ? v.ajustar(+b.dataset.ajuste) : v.zoom(+b.dataset.zoom, x, y)); };
for (const b of document.querySelectorAll('#menu [data-orden]')) b.onclick = () => { $('menu').hidePopover(); ordenes[b.dataset.orden](); };
for (const r of document.querySelectorAll('[name=papel]')) r.onchange = () => ponerPapel(r.value === 'propio' ? Tema.propio(parseInt($('fondo').value.slice(1), 16)) : +r.value);
$('fondo').oninput = () => ponerPapel(Tema.propio(parseInt($('fondo').value.slice(1), 16)));
const aspecto = a => { document.documentElement.style.colorScheme = a; guardar('aspecto', a); };
for (const r of document.querySelectorAll('[name=aspecto]')) r.onchange = () => aspecto(r.value);
$('m-continuo').onchange = e => visor.disponer({ modo: e.target.checked ? Modo.CONTINUO : Modo.PAGINA });
$('m-doble').onchange = e => visor.disponer({ columnas: e.target.checked ? 2 : 1 });
$('m-portada').onchange = e => visor.disponer({ portada: e.target.checked });
$('devolver').hidden = !origen.devolver;

function pintarEstado() {
  const v = visor.vista, d = visor.disposicion;
  for (const id of ['anterior', 'siguiente', 'alejar', 'acercar', 'zoom', 'pagina', 'buscar']) $(id).disabled = !v;
  if (!v) return;
  if (document.activeElement !== $('pagina')) $('pagina').value = v.pagina + 1;
  $('zoom').textContent = `${Math.round(v.escala * 100)} %`;
  $('anterior').disabled = v.pagina === 0; $('siguiente').disabled = v.pagina >= v.paginas - 1;
  $('m-continuo').checked = d.modo === Modo.CONTINUO; $('m-doble').checked = d.columnas === 2; $('m-portada').checked = d.portada;
}
visor.addEventListener('cambio', pintarEstado);
visor.addEventListener('atasco', () => fallo(T('El dibujo de esta página se ha parado.')));

/* ---------- teclado: docs/ATAJOS.md ---------- */

let g = 0;
document.addEventListener('keydown', e => {
  const mod = e.ctrlKey || e.metaKey, k = e.key.length === 1 ? e.key.toLowerCase() : e.key, v = visor.vista;
  const escribe = e.target.closest('input:not([type=radio]):not([type=checkbox]), textarea, dialog');
  const hacer = f => { e.preventDefault(); f(); };
  if (mod && !e.altKey) {
    if (k === 'o' && !e.shiftKey) return hacer(ordenes.abrir);
    if (k === 'f' && !e.shiftKey) return hacer(async () => buscador.abrir(visor.haySeleccion ? (await visor.textoElegido()).slice(0, 200) : ''));
    if (k === 'g') return hacer(() => buscador.ir(e.shiftKey ? -1 : 1));
    if (k === 's' && !e.shiftKey) return hacer(ordenes.guardar);
    if (k === 'p' && !e.shiftKey) return hacer(ordenes.imprimir);
    if (k === 'i' && !e.shiftKey) return hacer(ordenes.propiedades);
    if (k === '+' || k === '=') return hacer(() => $('acercar').click());
    if (k === '-') return hacer(() => $('alejar').click());
    if (k === '0') return hacer(() => visor.cambiar((x, cx, cy) => x.zoom(1, cx, cy)));
    if (k === '9' || k === '8') return hacer(() => visor.cambiar(x => x.ajustar(k === '9' ? Ajuste.ANCHO : Ajuste.PAGINA)));
    if (escribe || !v) return;
    if (k === 'd' && !e.shiftKey) return hacer(() => { panel.marcar(); aviso(T(panel.marcas.includes(v.pagina) ? 'Marcador puesto' : 'Marcador quitado'), 1200); });
    if (k === 'c') return visor.haySeleccion ? hacer(copiar) : undefined;
    if (k === 'a') return hacer(() => visor.elegirTodo());
    return;
  }
  if (mod && e.altKey && k === 'g') return hacer(() => $('pagina').focus());
  if (e.altKey) {
    if (k === 'ArrowLeft') return hacer(() => visor.cambiar(x => x.atras()));
    if (k === 'ArrowRight') return hacer(() => visor.cambiar(x => x.adelante()));
    return;
  }
  if (k === 'F3') return hacer(() => buscador.ir(e.shiftKey ? -1 : 1));
  if (k === 'F4') return hacer(() => panel.alternar());
  if (k === 'Escape') { if (buscador.abierto) return hacer(() => buscador.cerrar()); if (visor.quitarSeleccion()) e.preventDefault(); return; }
  if (escribe || !v || e.target.closest('.menu, #cabecera, #panel')) return;
  const cabe = visor.marco.scrollWidth <= visor.marco.clientWidth + 1;
  const dosG = k === 'g' && !e.shiftKey && performance.now() - g < 600; g = k === 'g' && !dosG ? performance.now() : 0;
  const tecla = {
    ArrowUp: () => visor.desplazar(0, -60), k: () => visor.desplazar(0, -60), ArrowDown: () => visor.desplazar(0, 60), j: () => visor.desplazar(0, 60),
    ' ': () => visor.pantalla(e.shiftKey ? -1 : 1), PageDown: () => visor.pantalla(1), PageUp: () => visor.pantalla(-1),
    ArrowRight: () => cabe ? visor.pasar(1) : visor.desplazar(60, 0), ArrowLeft: () => cabe ? visor.pasar(-1) : visor.desplazar(-60, 0), n: () => visor.pasar(1), p: () => visor.pasar(-1),
    Home: () => visor.cambiar(x => x.irAPagina(0)), End: () => visor.cambiar(x => { x.irAPagina(x.paginas - 1); x.poner(0, x.posicion().alto); }),
    r: () => girar(e.shiftKey ? -90 : 90), c: () => $('m-continuo').click(), d: () => $(e.shiftKey ? 'm-portada' : 'm-doble').click(),
    i: () => ponerPapel(papeles[(papeles.indexOf(visor.tema) + 1) % 4]), '/': () => buscador.abrir(), F11: ordenes.completa,
    g: () => { if (dosG) visor.cambiar(x => x.irAPagina(0)); else if (e.shiftKey) visor.cambiar(x => { x.irAPagina(x.paginas - 1); x.poner(0, x.posicion().alto); }); },
  }[k];
  if (tecla) hacer(tecla);
});

/* ---------- arrastrar y soltar ---------- */

addEventListener('dragover', e => { if ([...e.dataTransfer.types].includes('Files')) { e.preventDefault(); document.body.classList.add('arrastre'); } });
addEventListener('dragleave', e => { if (!e.relatedTarget) document.body.classList.remove('arrastre'); });
addEventListener('drop', async e => {
  e.preventDefault(); document.body.classList.remove('arrastre');
  const i = [...e.dataTransfer.items].find(x => x.kind === 'file'), f = i?.getAsFile();
  if (!f) return;
  const asa = await i.getAsFileSystemHandle?.().catch(() => null);
  abrir(asa?.kind === 'file' ? await origen.deAsa(asa) : origen.deFichero(f));
});
addEventListener('pagehide', recordar);
document.addEventListener('visibilitychange', () => { if (document.hidden) recordar(); });

/* ---------- arranque ---------- */

const a = leer('aspecto', 'light dark'); aspecto(a); document.querySelector(`[name=aspecto][value="${a}"]`).checked = true;
pintarPapel(leer('papel', Tema.CLARO)); pintarEstado();
if (/^http/.test(location.protocol) && navigator.serviceWorker) navigator.serviceWorker.register('sw.js').catch(() => {});
origen.alLanzar(abrir);
try {
  const o = await origen.inicial((van, total) => aviso(T('Descargando… {0} MB', (van / 1048576).toFixed(1) + (total ? ` / ${(total / 1048576).toFixed(1)}` : ''))));
  if (o?.incrustado) document.body.classList.add('incrustado');
  if (o) await abrir(o); else { aviso(''); $('inicio').hidden = false; }
} catch (e) { fallo(T('No se ha podido abrir: {0}', e.message)); $('inicio').hidden = false; }
Object.assign(globalThis, { kv: { visor, abrir, origen } });   // para las pruebas y la consola
