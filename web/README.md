# KriptaView web

El mismo núcleo y el mismo motor, en WebAssembly. Es una carpeta de ficheros estáticos: vale como página, como aplicación instalable y como extensión de Chrome, Edge y Firefox. Los PDF no salen del equipo.

## Compilar
Hacen falta [Emscripten](https://emscripten.org) 7.0.5 y Node 22 o posterior. Desde la raíz del repositorio:
```sh
git submodule update --init
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web -j2
web/vista/compilar.sh build-web/vista.wasm
node web/empaquetar.mjs build-web reparto        # reparto/{web,chrome,firefox}; no puede existir antes
```

## Probar
- **Página:** `node web/servir.mjs reparto/web 8080` y abrir `http://localhost:8080/`.
- **Chrome 151+ y Edge 151+:** `chrome://extensions`, modo de desarrollador, «Cargar descomprimida», `reparto/chrome`. Para los PDF del disco, activar «Permitir acceso a URL de archivo» en su ficha.
- **Firefox 140+:** `about:debugging#/runtime/this-firefox`, «Cargar complemento temporal», `reparto/firefox/manifest.json`. Se quita al cerrar Firefox. Los PDF del disco los sigue abriendo Firefox, porque no deja que los lea ninguna extensión: hay que elegirlos o arrastrarlos.

## Cómo está hecho
- `motor/`: un Worker con el motor y su copia del documento. `js/motor.js` lleva hasta cuatro y reparte el dibujo; si uno se cae o se atasca, abre otro.
- `vista/`: `vista.wasm`, lo que del núcleo va en el hilo de la interfaz: qué página se ve, qué trozos hay que dibujar y qué texto se elige.
- `js/visor.js`: la hoja. El desplazamiento es el del navegador, y cada trozo dibujado es un `<canvas>`.
- `js/origen.js`: de dónde llega el PDF. Es lo único que cambia entre la página y las extensiones.
- `extension/`: Chrome tiene una API para registrar un visor. En Firefox se cambia la respuesta por una página con KriptaView, sin quitar ninguna cabecera de seguridad del sitio.

## Pruebas
Con [Playwright](https://playwright.dev) en la carpeta `KV_PW`:
```sh
node web/pruebas/uso.mjs reparto/web x.pdf capturas              # leer, en Chromium, Firefox y WebKit
node web/pruebas/instalada.mjs reparto/web x.pdf chromium        # sin conexión
node web/pruebas/extension-chrome.mjs reparto/chrome x.pdf capturas
node web/pruebas/extension-firefox.mjs reparto/firefox x.pdf capturas
node web/pruebas/trozos.mjs reparto/web                          # abrir mientras se baja, y cortes de red
node web/pruebas/caidas-webkit.mjs reparto/web x.pdf 60    # pestañas que se caen en WebKit
node web/pruebas/medir.mjs chromium kv reparto/web 5 x.pdf       # o pdfjs y la carpeta de pdf.js
```
