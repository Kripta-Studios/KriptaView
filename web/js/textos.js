// SPDX-License-Identifier: AGPL-3.0-only
// El español es la clave; aquí, su traducción.
const EN = {
  'Abrir (Ctrl+O)': 'Open (Ctrl+O)', 'Panel lateral (F4)': 'Side panel (F4)', 'Página anterior': 'Previous page', 'Página siguiente': 'Next page',
  'Página': 'Page', 'Alejar': 'Zoom out', 'Acercar': 'Zoom in', 'Zoom': 'Zoom', 'Buscar (Ctrl+F)': 'Find (Ctrl+F)', 'Menú': 'Menu', 'de {0}': 'of {0}',
  'Marcas': 'Bookmarks', 'Añadir marcador': 'Add bookmark', 'Quitar marcador': 'Remove bookmark', 'Aún no hay marcadores.': 'No bookmarks yet.', 'Marcador puesto': 'Bookmark added', 'Marcador quitado': 'Bookmark removed',
  'Páginas': 'Pages', 'Índice': 'Contents', 'Este documento no tiene índice.': 'This document has no table of contents.',
  'Automático': 'Automatic', 'Ajustar al ancho': 'Fit width', 'Ajustar la página': 'Fit page', 'Tamaño real': 'Actual size',
  'Aspecto': 'Appearance', 'Sistema': 'System', 'Claro': 'Light', 'Oscuro': 'Dark', 'Color de la página': 'Page colour', 'Colores originales': 'Original colours',
  'Sepia': 'Sepia', 'Gris oscuro': 'Dark grey', 'Invertir (fondo negro)': 'Invert (black background)', 'Fondo personalizado…': 'Custom background…',
  'Vista': 'View', 'Continuo': 'Continuous', 'Página a página': 'Page by page', 'Doble página': 'Two pages', 'Portada suelta': 'Separate cover',
  'Girar a la derecha': 'Rotate right', 'Girar a la izquierda': 'Rotate left', 'Pantalla completa': 'Full screen', 'Guardar una copia': 'Save a copy',
  'Imprimir': 'Print', 'Propiedades': 'Properties', 'Abrir con el visor del navegador': 'Open in the browser’s viewer', 'Buscar en el documento': 'Find in document',
  'Resultado anterior': 'Previous result', 'Resultado siguiente': 'Next result', 'Cerrar': 'Close', '{0} de {1}': '{0} of {1}', 'Nada': 'None', 'Buscando…': 'Searching…',
  'Abre un PDF': 'Open a PDF', 'O arrástralo aquí. No sale de este equipo.': 'Or drop it here. It never leaves this computer.', 'Elegir fichero': 'Choose file',
  'Este PDF pide una contraseña': 'This PDF needs a password', 'Contraseña': 'Password', 'Esa no es. Prueba otra vez.': 'That is not it. Try again.', 'Abrir': 'Open', 'Cancelar': 'Cancel',
  'No es un PDF o está demasiado dañado.': 'This is not a PDF, or it is too damaged.', 'No se ha podido abrir: {0}': 'Could not open it: {0}',
  'Falta memoria para este PDF.': 'Not enough memory for this PDF.', 'Descargando… {0} MB': 'Downloading… {0} MB', 'Abriendo…': 'Opening…',
  'El dibujo de esta página se ha parado.': 'Drawing this page has stopped.', 'Copiado': 'Copied', 'Preparando la impresión… {0} de {1}': 'Preparing to print… {0} of {1}',
  'Título': 'Title', 'Autor': 'Author', 'Asunto': 'Subject', 'Creado con': 'Created with', 'Productor': 'Producer', 'Creado': 'Created', 'Modificado': 'Modified', 'Versión': 'Version', 'Tamaño': 'Size', 'Fichero': 'File',
};
const ingles = !/^(es|ca|gl|eu)\b/i.test(navigator.language);
document.documentElement.lang = ingles ? 'en' : 'es';
/** Traduce y pone los datos en {0}, {1}… */
export const T = (s, ...datos) => (ingles ? EN[s] ?? s : s).replace(/\{(\d)\}/g, (_, i) => datos[i]);
/** Los textos y rótulos que vienen escritos en el HTML. */
export function traducir(raiz) {
  for (const e of raiz.querySelectorAll('[data-t]')) e.textContent = T(e.dataset.t);
  for (const e of raiz.querySelectorAll('[title]')) { e.title = T(e.title); if (!e.textContent.trim()) e.ariaLabel = e.title; }
  for (const e of raiz.querySelectorAll('[placeholder]')) { e.placeholder = T(e.placeholder); e.ariaLabel = e.placeholder; }
}
