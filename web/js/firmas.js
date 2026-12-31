// SPDX-License-Identifier: AGPL-3.0-only
// Las firmas digitales del PDF abierto y la comparación con lo que se firmó. La cuenta la hace el motor, aquí, sin
// preguntar a nadie. Un navegador no enseña sus autoridades de confianza: por eso eso queda siempre sin comprobar.
import { app } from './contexto.js';
import { Motor } from './motor.js';
import { h, svg, botonTexto, dialogo, decir, limitar } from './base.js';
import { T, Tn, fecha } from './textos.js';

const ENTERO = 1, SELLO_TIEMPO = 2, SOLO_FECHA = 4, CERTIFICA = 8, AUTOFIRMADA = 16, FUERA_DE_FECHA = 32, DEBIL = 64, CUADRA = 0, NO_CUADRA = 1;

function resumen({ estado, marcas }) {
  const s = marcas & SOLO_FECHA;
  if (estado === NO_CUADRA) return T(s ? 'El sello de tiempo no coincide' : 'La firma no coincide');
  if (estado !== CUADRA) return T(s ? 'No se pudo comprobar el sello de tiempo' : 'No se pudo comprobar la firma');
  if (marcas & ENTERO) return T(s ? 'El sello de tiempo cubre todo el archivo' : 'La firma coincide con el archivo completo');
  return T(s ? 'El sello cubre una versión anterior' : 'La firma coincide con una versión anterior');
}
function descripcion({ estado, marcas }) {
  if (estado === NO_CUADRA) return T('Los datos no coinciden. No se puede atribuir este documento a la identidad indicada.');
  if (estado !== CUADRA) return T('Faltan datos o el formato de la firma no es compatible. No se ha confirmado la autoría.');
  if (marcas & SOLO_FECHA) return T(marcas & ENTERO ? 'El sello registra una fecha. No identifica al autor del documento.' : 'Se añadieron datos después del sello. El sello no identifica al autor del documento.');
  return T(marcas & ENTERO ? 'El contenido guardado coincide con lo firmado. La confianza en el certificado se indica aparte.' : 'Se añadieron datos después de firmar. Puedes comparar ambas versiones.');
}
function certificado(f) {
  const sello = f.marcas & SOLO_FECHA, hora = f.marcas & SELLO_TIEMPO, sin = T('Autoridad sin comprobar en este equipo.'), hay = f.certificados.length > 0;
  return [f.marcas & AUTOFIRMADA && ['Certificado', T('Autofirmado. Por sí solo no confirma la identidad.')], f.marcas & FUERA_DE_FECHA && ['Vigencia', T('El certificado no estaba en vigor en la fecha indicada.')], f.marcas & DEBIL && ['Método', T('Se utilizó un algoritmo antiguo o una clave corta.')],
    !sello && ['Autoridad', sin], hay && [sello ? 'Sellador' : 'Titular del certificado', f.firmante], hay && ['Organización', f.organizacion], hay && ['Emisor', f.emisor],
    [hora || sello ? 'Fecha del sello' : 'Fecha declarada', fecha(f.fecha)], !sello && hora && ['Sellador', f.sellador], (sello || hora) && ['Autoridad del sello', sin],
    f.marcas & CERTIFICA && ['Cambios permitidos', T({ 1: 'Ningún cambio.', 2: 'Rellenar y firmar.', 3: 'Rellenar, firmar y anotar.' }[f.permite] ?? 'No se conocen.')],
    ['Motivo', f.motivo], ['Lugar', f.lugar], ['Contacto', f.contacto], ['Válido desde', fecha(f.desde)], ['Válido hasta', fecha(f.hasta)], ['Alcance', T('No se consultó por Internet si el certificado fue revocado.')]];
}

/** `campo`: el que se ha pulsado en la página, si viene de ahí. */
export async function firmas(campo) {
  const { visor, doc } = app, motor = visor.motor, titulo = h('h3', { className: 'fuerte' }, T('Comprobando las firmas…')), texto = h('p', {}, T('Puedes cerrar esta ventana mientras se lee el archivo.')), detalle = h('dl');
  const cual = h('select', { hidden: true, 'aria-label': T('Firma o sello de tiempo'), title: T('Cambiar de firma con Ctrl+Re Pág y Ctrl+Av Pág'), onchange: () => ver() });
  let v = [], cerrado = false;
  const f = () => v[cual.selectedIndex];
  const ir = botonTexto(T('Ir a la página'), () => { d.cerrar(); visor.saltar({ pagina: f().pagina }); }, { hidden: true }), version = botonTexto(T('Ver versión firmada'), () => verFirmado(f().largo, f().pagina), { hidden: true }), comp = botonTexto(T('Comparar páginas…'), () => comparar(f().largo, () => d.cerrar()), { hidden: true });
  const d = dialogo({ titulo: T('Firmas digitales'), clase: 'ancho firmas', botones: [[T('Cerrar'), '', true]], alCerrar: () => { cerrado = true; }, cuerpo: [cual, titulo, texto, doc.revision && h('p', { className: 'suave' }, T('Se comprueba el archivo abierto, sin las ediciones de esta ventana.')), detalle] });
  d.pie.prepend(ir, version, comp);
  const decirlo = (a, b) => { titulo.textContent = a; texto.textContent = b; decir(a); };
  function ver() {
    const x = f(), anterior = x.estado === CUADRA && x.largo > 0 && !(x.marcas & ENTERO), pagina = x.pagina >= 0 && x.pagina < motor.info.paginas;
    version.hidden = comp.hidden = !anterior; ir.hidden = !pagina;
    decirlo(resumen(x), descripcion(x)); titulo.classList.toggle('error', x.estado === NO_CUADRA);
    detalle.replaceChildren(...[...x.estado === CUADRA ? certificado(x) : [], ['Campo', x.nombre], pagina && ['Página', String(x.pagina + 1)]].filter(q => q?.[1]).flatMap(([k, s]) => [h('dt', {}, T(k)), h('dd', {}, s.length > 1024 ? `${s.slice(0, 1023)}…` : s)]));
  }
  d.e.addEventListener('keydown', e => { const n = { PageDown: 1, PageUp: -1 }[e.key]; if (!n || !(e.ctrlKey || e.metaKey) || v.length < 2) return; e.preventDefault(); cual.selectedIndex = limitar(cual.selectedIndex + n, 0, v.length - 1); ver(); });
  try { v = (await motor.leer('firmas', {})).lista; }
  catch { return cerrado || decirlo(T('No se pudieron leer las firmas'), T('No se ha podido comprobar si el documento está firmado.')); }
  if (cerrado) return;
  if (!v.length) return decirlo(T('El archivo no contiene firmas digitales'), T('Una firma dibujada o insertada como imagen no acredita la autoría del PDF.'));
  cual.append(...v.map((x, i) => h('option', {}, T('%d de %d · %s', i + 1, v.length, T(x.marcas & SOLO_FECHA ? 'Sello de tiempo' : x.marcas & CERTIFICA ? 'Certificación' : 'Firma digital')))));
  cual.hidden = v.length < 2; cual.selectedIndex = Math.max(0, campo ? v.findIndex(x => x.campo === campo) : 0);
  ver(); if (v.length > 1) cual.focus();
}
async function verFirmado(largo, pagina) {
  const { visor, doc } = app, { bytes } = await visor.motor.producir('firmado', { largo });
  app.otraVentana({ bytes, nombre: `${doc.nombre}${T(' · Versión firmada')}`, clave: doc.clave, revision: true, sitio: { pagina: Math.max(0, pagina) } });
}

/* ---------- comparar ---------- */

const ANTES = 1, AHORA = 2, TAMANO = 3, CAMBIO = 4, FALLO = 5, LADO = 720, AUMENTO = 6;
const ZONAS = [['Cambio arriba a la izquierda', 'Cambio arriba en el centro', 'Cambio arriba a la derecha'], ['Cambio en el lado izquierdo', 'Cambio en el centro', 'Cambio en el lado derecho'], ['Cambio abajo a la izquierda', 'Cambio abajo en el centro', 'Cambio abajo a la derecha']];
function tipo({ clase, zona: z }) {
  if (clase !== CAMBIO) return T({ [ANTES]: 'Solo en la versión firmada', [AHORA]: 'Solo en el archivo abierto', [TAMANO]: 'Cambió el tamaño de la página', [FALLO]: 'No se pudo comparar esta página por un error de dibujo' }[clase]);
  if (z[2] - z[0] > .6 || z[3] - z[1] > .6) return T('Cambios en una zona amplia');
  return T(ZONAS[limitar(Math.floor((z[1] + z[3]) * 1.5), 0, 2)][limitar(Math.floor((z[0] + z[2]) * 1.5), 0, 2)]);
}
/** El mismo encuadre en las dos versiones, con un margen alrededor de lo que cambió. */
function ampliada(z) {
  const w = limitar(1.2 * (z[2] - z[0]), 1 / AUMENTO, 1), a = limitar(1.2 * (z[3] - z[1]), 1 / AUMENTO, 1), x = limitar((z[0] + z[2] - w) / 2, 0, 1 - w), y = limitar((z[1] + z[3] - a) / 2, 0, 1 - a);
  return [x, y, x + w, y + a];
}

async function comparar(largo, cerrarFirmas) {
  const { visor, doc } = app, filas = [], clases = ['Versión firmada', 'Archivo abierto'];
  let motores = [], total = 0, hasta = 0, errores = 0, i = 0, pausa = false, cerrado = false, turno = 0, seguir;
  const estado = h('p', { role: 'status' }, T('Preparando la versión firmada…')), avance = h('progress', { max: 1, value: 0, 'aria-label': T('Páginas comparadas') }), parar = botonTexto(T('Pausar'), () => { pausa = !pausa; parar.textContent = T(pausa ? 'Continuar' : 'Pausar'); if (!pausa) seguir?.(); contar(); }, { disabled: true }), marcha = h('div', { className: 'linea' }, avance, parar);
  const titulo = h('h3', { className: 'fuerte' }), marco = h('input', { type: 'checkbox', checked: true, onchange: () => pintar() }), zoom = h('input', { type: 'checkbox', checked: true, onchange: () => pintar() }), lMarco = h('label', { className: 'linea' }, marco, T('Mostrar marco')), lZoom = h('label', { className: 'linea' }, zoom, T('Ampliar zona'));
  const papel = clases.map(() => h('div', { className: 'orden-papel', role: 'img' })), pie = clases.map(() => h('p', { className: 'suave' }));
  const antes = botonTexto(T('Anterior'), () => elegir(i - 1), { title: T('Página anterior para revisar (Ctrl+Re Pág)') }), despues = botonTexto(T('Siguiente'), () => elegir(i + 1), { title: T('Página siguiente para revisar (Ctrl+Av Pág)') }), numero = h('input', { type: 'number', min: 1, 'aria-label': T('Posición entre las páginas que revisar'), onchange: () => elegir(numero.value - 1) }), cuantas = h('span'), nav = h('div', { className: 'linea centrada' }, antes, numero, cuantas, despues);
  const zona = h('div', { className: 'resultados', hidden: true }, h('div', { className: 'linea' }, titulo, h('i', { className: 'hueco' }), lMarco, lZoom), h('div', { className: 'orden-dos iguales' }, papel.map((p, k) => h('div', {}, p, pie[k]))), nav);
  const abrir = [botonTexto(T('Abrir versión firmada'), () => { const p = filas[i].pagina; d.cerrar(); cerrarFirmas(); verFirmado(largo, p); }, { hidden: true }), botonTexto(T('Ir al archivo abierto'), () => { const p = filas[i].pagina; d.cerrar(); cerrarFirmas(); visor.saltar({ pagina: p }); }, { hidden: true })];
  const d = dialogo({ titulo: T('Comparar páginas'), clase: 'comparar', botones: [[T('Cerrar'), '', true]], alCerrar: () => { cerrado = true; seguir?.(); motores.forEach(m => m.cerrar()); }, cuerpo: [estado, marcha, zona, h('p', { className: 'suave' }, T('Se compara la apariencia guardada por número de página. No se incluyen enlaces, adjuntos ni ediciones de esta ventana. Insertar una página puede desplazar las siguientes.'))] });
  d.pie.prepend(...abrir);
  d.e.addEventListener('keydown', e => { const n = { PageDown: 1, PageUp: -1 }[e.key]; if (n && (e.ctrlKey || e.metaKey)) { e.preventDefault(); e.stopPropagation(); elegir(i + n); } });

  function contar() {
    const fin = hasta === total, n = filas.length;
    estado.textContent = fin && !n ? Tn(total, 'Sin cambios visibles · %d página comparada', 'Sin cambios visibles · %d páginas comparadas', total) : fin && errores ? Tn(n - errores, '%d página con cambios · %d sin comparar', '%d páginas con cambios · %d sin comparar', n - errores, errores) : fin ? Tn(n, '%d página para revisar', '%d páginas para revisar', n) : T('%s · %d de %d', T(pausa ? 'En pausa' : 'Comparando páginas'), hasta, total);
    marcha.hidden = fin; avance.value = hasta / total; parar.disabled = !total; numero.max = n; cuantas.textContent = T('de %d', n); nav.hidden = n < 2; despues.disabled = i + 1 >= n;
  }
  function elegir(k) {
    if (!(k >= 0 && k < filas.length)) return;
    i = k; const f = filas[i]; numero.value = i + 1; antes.disabled = !i; despues.disabled = i + 1 >= filas.length;
    titulo.textContent = T('Página %d · %s', f.pagina + 1, tipo(f)); decir(titulo.textContent);
    lMarco.hidden = f.clase !== CAMBIO; const z = f.clase === CAMBIO && ampliada(f.zona); lZoom.hidden = !z || z[2] - z[0] >= .999 && z[3] - z[1] >= .999;
    abrir[0].hidden = abrir[1].hidden = false; abrir[0].disabled = f.clase === AHORA; abrir[1].disabled = f.clase === ANTES;
    pintar();
  }
  async function pintar() {
    const f = filas[i], t = ++turno, r = !lZoom.hidden && zoom.checked ? ampliada(f.zona) : [0, 0, 1, 1];
    await Promise.all(papel.map(async (e, k) => {
      const existe = f.clase !== (k ? ANTES : AHORA), rotulo = s => { pie[k].textContent = `${T(clases[k])}${s}`; e.ariaLabel = T('%s · Página %d · %s%s', T(clases[k]), f.pagina + 1, tipo(f), s); };
      if (!existe) { e.replaceChildren(); return rotulo(T(' · Sin página')); }
      rotulo(T(' · Cargando…'));
      const { tam } = motores[k].info, w = tam[2 * f.pagina], a = tam[2 * f.pagina + 1], z = Math.min(LADO / Math.max(w * (r[2] - r[0]), a * (r[3] - r[1])), LADO * AUMENTO / Math.max(w, a)), W = Math.max(1, Math.round(w * z)), A = Math.max(1, Math.round(a * z));
      const x = Math.min(Math.round(r[0] * W), W - 1), y = Math.min(Math.round(r[1] * A), A - 1), an = limitar(Math.round((r[2] - r[0]) * W), 1, W - x), al = limitar(Math.round((r[3] - r[1]) * A), 1, A - y);
      const m = await motores[k].leer('pintar', { pagina: f.pagina, ancho: W, alto: A, x, y, w: an, h: al, tema: 0 }).then(q => q.imagen, () => null);
      if (t !== turno || cerrado) return m?.close();
      if (!m) { e.replaceChildren(); return rotulo(T(' · Vista no disponible')); }
      const c = h('canvas', { width: an, height: al }); c.getContext('bitmaprenderer').transferFromImageBitmap(m);
      const caja = h('span', { className: 'comparada' }, c), q = f.zona;
      if (f.clase === CAMBIO && marco.checked) caja.append(svg('svg', { viewBox: `${x} ${y} ${an} ${al}`, class: 'capa', 'aria-hidden': 'true' }, ...['marco blanco', 'marco'].map(clase => svg('rect', { class: clase, x: q[0] * W - 3, y: q[1] * A - 3, width: (q[2] - q[0]) * W + 6, height: (q[3] - q[1]) * A + 6 }))));
      e.replaceChildren(caja); rotulo('');
    }));
  }

  try {
    // Dos motores aparte: el visor sigue libre, y las capas que se hayan cambiado en él no cuentan.
    const { bytes } = await visor.motor.producir('firmado', { largo });
    motores = await Promise.all([bytes, await visor.motor.bytes()].map(b => Motor.abrir(b, doc.clave, { obreros: 1 })));
    if (cerrado) return motores.forEach(m => m.cerrar());
  } catch { if (!cerrado) { estado.textContent = T('No se pudieron abrir las dos versiones para compararlas.'); marcha.hidden = true; } return; }
  const [a, b] = motores, na = a.info.paginas, nb = b.info.paginas; total = Math.max(na, nb);
  const medida = async (m, p) => { while (m.info.sabidos <= p) await new Promise(si => m.addEventListener('tamanos', si, { once: true })); return [m.info.tam[2 * p], m.info.tam[2 * p + 1]]; };
  for (let p = 0; p < total && !cerrado; p++) {
    if (pausa) await new Promise(si => { seguir = si; });
    if (cerrado) return;
    let f = null;
    if (p >= na) f = { clase: AHORA }; else if (p >= nb) f = { clase: ANTES };
    else {
      const [w, l] = await medida(a, p), [w1, l1] = await medida(b, p);
      if (Math.abs(w - w1) > .01 || Math.abs(l - l1) > .01) f = { clase: TAMANO };
      else {
        const r = await b.leer('comparar', { largo, pagina: p }).catch(() => ({ cambia: -1 })), c = r.caja;
        if (r.cambia < 0 || r.cambia && !(c[2] > c[0] && c[3] > c[1])) { f = { clase: FALLO }; errores++; } else if (r.cambia) f = { clase: CAMBIO, zona: [c[0] / w, c[1] / l, c[2] / w, c[3] / l].map(x => limitar(x, 0, 1)) };
      }
    }
    if (cerrado) return;
    hasta = p + 1;
    if (f) { filas.push({ ...f, pagina: p }); if (filas.length === 1) { zona.hidden = false; elegir(0); } }
    contar();
  }
  decir(estado.textContent);
}
