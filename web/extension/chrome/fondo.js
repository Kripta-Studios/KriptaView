// SPDX-License-Identifier: AGPL-3.0-only
// Los PDF los trae el propio Chrome (mime_types_handler). Esto solo abre KriptaView vacío desde su botón.
chrome.action.onClicked.addListener(() => chrome.tabs.create({ url: 'index.html' }));
