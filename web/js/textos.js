// SPDX-License-Identifier: AGPL-3.0-only
// El español es la clave, como en las demás versiones; en.js, la traducción, solo se baja si hace falta.
export const ingles = !/^(es|ca|gl|eu)\b/i.test(navigator.language);
const EN = ingles ? (await import('./en.js')).default : {};
document.documentElement.lang = ingles ? 'en' : 'es';
/** Traduce y pone los datos, por orden, en los %s y %d. */
export const T = (s, ...datos) => (EN[s] ?? s).replace(/%[sd]/g, () => datos.shift());
/** «1 página» o «3 páginas»: el singular y el plural. */
export const Tn = (n, uno, varios, ...datos) => T(n === 1 ? uno : varios, ...datos);

const numero = (n, d = 1) => n.toLocaleString(ingles ? 'en' : 'es', { maximumFractionDigits: d });
export const tamano = b => b < 1000 ? `${b} B` : b < 1e6 ? `${numero(b / 1e3)} kB` : b < 1e9 ? `${numero(b / 1e6)} MB` : `${numero(b / 1e9)} GB`;
export const porciento = x => ingles ? `${Math.round(x)}%` : `${Math.round(x)} %`;
export function fecha(s, corta) {
  const d = new Date(s);
  return !s || isNaN(d) || s.length < 10 ? s : d.toLocaleString(ingles ? 'en' : 'es', corta ? { dateStyle: 'medium' } : { dateStyle: 'medium', timeStyle: 'short' });
}
export function hace(t) {
  const m = Math.floor((Date.now() - t) / 60000), h = Math.floor(m / 60), d = Math.floor(h / 24);
  if (m < 1) return T('Ahora mismo');
  if (h < 1) return Tn(m, 'hace 1 minuto', 'hace %d minutos', m);
  if (d < 1) return Tn(h, 'hace 1 hora', 'hace %d horas', h);
  return d === 1 ? T('ayer') : d < 7 ? T('hace %d días', d) : fecha(new Date(t).toISOString(), true);
}
