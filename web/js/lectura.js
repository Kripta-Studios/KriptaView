// SPDX-License-Identifier: AGPL-3.0-only
// F7, el texto de la página para leerlo y marcarlo con el teclado; F8, lo que se puede pulsar en ella. Las dos comparten
// ventana, como linux/fuente/accesible.c.
import { app } from './contexto.js';
import { h, boton, botonTexto, dialogo, decir } from './base.js';
import { Clase, COLOR, nombreClase } from './edicion.js';
import { T, tamano, porciento } from './textos.js';

let ventana = null, cuerpo = 16;

export async function lectura(modo) {
  if (ventana) return ventana.cambiar(modo);
  const { visor, ed } = app;
  let pagina = visor.vista.pagina, turno = 0, texto = '', posiciones = null, elementos = [];
  const titulo = h('h2'), zona = h('textarea', { readOnly: true, className: 'leido', spellcheck: false }), lista = h('div', { role: 'listbox', tabIndex: 0, className: 'elementos', 'aria-label': T('Elementos') }), estado = h('p', { className: 'suave', role: 'status' });
  const antes = boton('subir', T('Página anterior (Ctrl+Re Pág)'), () => pasar(-1)), despues = boton('bajar', T('Página siguiente (Ctrl+Av Pág)'), () => pasar(1)), otro = botonTexto('', () => cambiar(modo === 'texto' ? 'elementos' : 'texto')), abrir = botonTexto(T('Abrir elemento'), () => activar());
  const d = dialogo({ titulo: '', clase: 'ancho lectura-pagina', cuerpo: [h('header', {}, titulo, antes, despues), estado, zona, lista, h('div', { className: 'linea' }, otro, h('i', { className: 'hueco' }), abrir)], botones: [[T('Volver al documento'), '', true]], alCerrar: () => { ventana = null; visor.marco.focus({ preventScroll: true }); } });
  const letra = () => { zona.style.fontSize = lista.style.fontSize = `${cuerpo}px`; };
  const opcion = i => { [...lista.children].forEach((x, k) => { x.ariaSelected = String(k === i); }); lista.setAttribute('aria-activedescendant', i >= 0 ? `el${i}` : ''); lista.children[i]?.scrollIntoView({ block: 'nearest' }); };
  const elegido = () => [...lista.children].findIndex(x => x.ariaSelected === 'true');

  async function cargar() {
    const t = ++turno, motor = visor.motor;
    titulo.textContent = T('%s · Página %d de %d', T(modo === 'texto' ? 'Texto' : 'Elementos'), pagina + 1, visor.vista.paginas);
    d.e.ariaLabel = titulo.textContent;
    antes.disabled = pagina === 0; despues.disabled = pagina === visor.vista.paginas - 1;
    zona.hidden = modo !== 'texto'; lista.hidden = abrir.hidden = modo === 'texto'; otro.textContent = T(modo === 'texto' ? 'Ver elementos (F8)' : 'Ver texto (F7)');
    estado.textContent = T('Preparando el texto de la página…');
    if (modo === 'texto') {
      const r = await motor.leer('lectura', { pagina }).catch(() => null);
      if (t !== turno) return;
      if (!r) { texto = ''; estado.textContent = T('No se pudo leer el texto.'); zona.value = ''; return; }
      texto = r.texto; posiciones = r.posiciones; zona.value = texto; zona.setSelectionRange(0, 0); zona.scrollTop = 0; zona.ariaLabel = T('Texto');
      estado.textContent = texto.trim() ? '' : T('Esta página no tiene texto seleccionable.'); zona.focus();
      if (!texto.trim()) decir(estado.textContent);
    } else {
      const [{ lista: enlaces }, x] = await Promise.all([motor.leer('enlaces', { pagina }).catch(() => ({ lista: [] })), ed.contenido(pagina)]);
      if (t !== turno) return;
      elementos = [
        ...enlaces.map(l => ({ t: l.uri ? T('Enlace · %s', l.uri) : T('Enlace · Ir a la página %d', l.destino.pagina + 1), al: () => l.uri ? app.ordenes.enlace(l.uri) : visor.saltar(l.destino) })),
        ...ed.notasDe(pagina).map(n => ({ nota: n, t: `${nombreClase(n)} · ${n.texto || T('Sin comentario')}`, al: () => app.ordenes.verNota(n) })),
        ...x.campos.map(c => ({ t: ed.formularios.describir(c), al: () => ed.formularios.editar(c), sigue: c.tipo === 1 || c.tipo === 2 })),
        ...x.adjuntos.map(a => ({ t: T('Adjunto · %s%s%s', a.nombre, a.descripcion ? ` · ${a.descripcion}` : '', a.tam >= 0 ? ` · ${tamano(a.tam)}` : ''), al: () => app.ordenes.guardarAdjunto(a) }))];
      lista.replaceChildren(...elementos.map((q, i) => h('div', { role: 'option', id: `el${i}`, 'aria-selected': 'false', onclick: () => opcion(i), ondblclick: () => { opcion(i); activar(); } }, q.t)));
      estado.textContent = elementos.length ? '' : T('Esta página no contiene enlaces, notas, campos ni adjuntos.'); abrir.disabled = !elementos.length;
      if (elementos.length) opcion(0); else decir(estado.textContent);
      lista.focus();
    }
  }
  async function activar() {
    const i = elegido(), q = elementos[i];
    if (!q) return;
    if (q.sigue) { q.al(); await cargar(); return opcion(i); }   // marcar una casilla no saca de la lista
    d.cerrar(); visor.cambiar(v => v.irAPagina(pagina)); q.al();
  }
  const pasar = n => { const p = pagina + n; if (p < 0 || p >= visor.vista.paginas) return; pagina = p; visor.cambiar(v => v.irAPagina(p)); cargar(); };
  const cambiar = m => { modo = m; cargar(); };
  /** Lo elegido en el cuadro de texto, como intervalo de caracteres del PDF. */
  const intervalo = () => {
    const { selectionStart: a, selectionEnd: b } = zona;
    if (a === b || !posiciones) return null;
    const n = i => [...zona.value.slice(0, i)].length, v = [...posiciones.slice(n(a), n(b))].filter(x => x >= 0);   // van por caracteres, no por unidades de JavaScript
    return v.length ? [Math.min(...v), Math.max(...v) + 1] : null;
  };
  async function marcar(clase) {
    const r = intervalo();
    if (!r) return decir(T('Selecciona el texto que quieres anotar'));
    visor.elegir({ pagina, i: r[0] }, { pagina, i: r[1] }, false);
    if (clase) { await app.ordenes.marcar(clase, COLOR[clase]); return; }
    d.cerrar(); app.ordenes.comentar();
  }
  d.e.addEventListener('keydown', e => {
    const mod = e.ctrlKey || e.metaKey, k = e.key.length === 1 ? e.key.toLowerCase() : e.key, si = f => { e.preventDefault(); e.stopPropagation(); f(); };
    if (k === 'F7' || k === 'F8') return si(() => cambiar(k === 'F7' ? 'texto' : 'elementos'));
    if (mod && (k === 'PageDown' || k === 'PageUp')) return si(() => pasar(k === 'PageDown' ? 1 : -1));
    if (mod && '+=-0'.includes(k)) return si(() => { cuerpo = k === '0' ? 16 : Math.min(48, Math.max(10, cuerpo * (k === '-' ? 1 / 1.15 : 1.15))); letra(); decir(porciento(cuerpo / 16 * 100)); });
    if (modo === 'texto') {
      if (mod && e.shiftKey && 'hxm'.includes(k)) return si(() => marcar({ h: Clase.RESALTADO, x: Clase.TACHADO, m: 0 }[k]));
      if (mod && k === 'u') return si(() => marcar(Clase.SUBRAYADO));
      return;
    }
    const i = elegido(), n = { ArrowDown: i + 1, ArrowUp: i - 1, Home: 0, End: elementos.length - 1 }[k];
    if (n !== undefined && document.activeElement === lista) return si(() => opcion(Math.min(Math.max(n, 0), elementos.length - 1)));
    if ((k === 'Enter' || k === ' ') && document.activeElement === lista) return si(activar);
    if (mod && k === 'e' && elementos[i]?.nota) return si(activar);
  });
  ventana = { cambiar }; letra(); cargar();
}
