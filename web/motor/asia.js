// SPDX-License-Identifier: AGPL-3.0-only
// Un Worker aparte que convierte los trozos de letras/asia en fuentes, para no parar ni la interfaz ni los que dibujan. js/letras.js lo
// abre con el primer PDF que las necesita.
import { trozo, fuente } from './trozo.js';
onmessage = ({ data: { nombre, bytes } }) => {
  try { const f = fuente(trozo(new Uint8Array(bytes))); postMessage({ nombre, fuente: f }, [f.buffer]); } catch { postMessage({ nombre }); }
};
