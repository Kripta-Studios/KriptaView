// SPDX-License-Identifier: AGPL-3.0-only
// Lo que comparten las piezas de la aplicación. Lo rellena app.js. Está aparte porque app.js espera a que se abra el
// documento con el que arranca: quien lo importara a medias se quedaría esperando también.
/** @type {{ visor, ed, doc, ordenes, movil: boolean, [k: string]: any }} */
export const app = { doc: null, movil: false, ordenes: {} };
