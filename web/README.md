# KriptaView web

El mismo núcleo y el mismo motor, en WebAssembly. Es una carpeta de ficheros estáticos: vale como página, como aplicación instalable y como extensión de Chrome, Edge y Firefox. Los PDF no salen del equipo.

## Compilar
Hacen falta [Emscripten](https://emscripten.org) 7.0.5, CMake y Node 22 o posterior. Desde la raíz del repositorio:
```sh
git submodule update --init
web/despliegue/construir.sh        # dist/: la web, con la suma en los nombres y sus .br y .gz ya hechos
```
Para trabajar, y para las extensiones, por partes:
```sh
embuilder build zlib        # solo la primera vez
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web -j2
web/vista/compilar.sh build-web/vista.wasm
node web/empaquetar.mjs build-web reparto        # reparto/{web,chrome,firefox}; no puede existir antes
```

## Poner en un servidor
Son ficheros estáticos, con todas las rutas relativas: valen en cualquier carpeta de cualquier dominio con HTTPS. [despliegue/](despliegue/LEEME.md) la pone en `/kriptaview/` de un dominio con otras webs, con ensayo y vuelta atrás. Lo que guarda en el navegador (recientes, ajustes, caché) lleva el prefijo `kriptaview`, porque el origen puede ser común a otras webs.

## Probar
- **Página:** `node web/servir.mjs reparto/web 8080` y abrir `http://localhost:8080/`.
- **Chrome 151+ y Edge 151+:** `chrome://extensions`, modo de desarrollador, «Cargar descomprimida», `reparto/chrome`. Para los PDF del disco, activar «Permitir acceso a URL de archivo» en su ficha.
- **Firefox 140+:** `about:debugging#/runtime/this-firefox`, «Cargar complemento temporal», `reparto/firefox/manifest.json`. Se quita al cerrar Firefox. Los PDF del disco los sigue abriendo Firefox, porque no deja que los lea ninguna extensión: hay que elegirlos o arrastrarlos.

## Cómo está hecho
- `motor/`: un Worker con el motor y su copia del documento. `js/motor.js` lleva dos (hasta cuatro si la página es pesada, uno tras un rato quieto) y reparte el dibujo; si uno se cae o se atasca, abre otro.
- `vista/`: `vista.wasm`, lo que del núcleo va en el hilo de la interfaz: qué página se ve, qué trozos hay que dibujar y qué texto se elige.
- `js/visor.js`: la hoja. El desplazamiento es el del navegador, y cada trozo dibujado es un `<canvas>`; los enlaces, los campos y lo que se está dibujando van encima.
- `js/app.js`: los menús, las barras y el teclado. En el ordenador es como la de Linux y en el teléfono como la de Android; los iconos y los textos salen de ellas con `herramientas/`. Lo que no hace falta para leer (`organizar.js`, `firmas.js`, `anotar.js`, `lectura.js`…) se pide al usarlo.
- `js/edicion.js`: cada cambio es una copia nueva del PDF, y deshacer es volver a la anterior.
- `js/origen.js`: de dónde llega el PDF y dónde se guarda. Es lo único que cambia entre la página y las extensiones.
- `sw.js`: la guarda entera para usarla sin conexión, y solo toca sus cachés.
- `extension/`: Chrome tiene una API para registrar un visor. En Firefox se cambia la respuesta por una página con KriptaView, sin quitar ninguna cabecera de seguridad del sitio.

## Pruebas
Con [Playwright](https://playwright.dev) en la carpeta `KV_PW`. Se sirven desde `/kriptaview/`, como en un dominio compartido:
```sh
web/pruebas/todo.sh dist capturas        # todas las de la interfaz, en los tres navegadores; deja una captura de cada pantalla
SOLO=palabra node web/pruebas/editar.mjs dist firefox        # solo las que lleven esa palabra, en uno
node web/pruebas/azar.mjs dist x.pdf 40        # acciones al azar; repite una con la semilla que escribe
web/pruebas/despliegue.sh dist "$(command -v caddy)"        # poner, volver y quitar, con otras webs delante
node web/pruebas/extension-chrome.mjs reparto/chrome x.pdf capturas        # y extension-firefox.mjs con reparto/firefox
node web/pruebas/trozos.mjs dist        # abrir mientras se baja, y cortes de red
node web/pruebas/obreros.mjs dist        # cuántos Workers hay en cada momento
node web/pruebas/caidas-webkit.mjs dist x.pdf 60        # pestañas que se caen en WebKit
node web/pruebas/medir.mjs chromium kv dist 5 x.pdf        # tiempos; o pdfjs y la carpeta de pdf.js
```
`node web/herramientas/textos.mjs --comprobar` mira que no falte ni sobre ninguna traducción.
