# Arquitectura

Un núcleo en C11 y cuatro interfaces nativas finas. El núcleo decide **qué** se ve y **cuándo** se pinta; la plataforma pone la ventana, la entrada, las texturas y los diálogos.

```
 interfaz (AppKit · Win32 · vistas de Android · GTK 3)  hilo de interfaz: nunca espera
   │  entrada                      ▲ piezas que dibujar
   ▼                               │
 kv_vista  ── hojas visibles ──▶ kv_teselas ──▶ hilo de dibujo ──▶ kv_doc_pintar ──▶ KriptaPDF
   ▲ tamaños                       │ caché de texturas con tope de memoria
   │                               ▼
 kv_doc ◀── texto, enlaces, índice, búsqueda (hilos de lectura)
```

## Reglas

1. **El hilo de interfaz no llama a nada que pueda tardar.** En `kv.h`, esas funciones están marcadas «bloquea».
2. **Siempre hay algo que enseñar.** Mientras llega la imagen nítida se estira la que haya de otro tamaño.
3. **Todo lo que toca las tripas del motor pasa por `kv_interno.h`.** El motor va fijado a una versión: si al subirla cambia algo, se rompe en un solo sitio.

## Decisiones

**El fichero se abre hasta cuatro veces en el motor**: una para leer texto, enlaces e índice, y de una a tres para dibujar. El motor lleva dentro del documento parte de la cuenta de lo gastado en cada página; compartirlo haría que buscar texto quitase presupuesto al dibujo. Tampoco admite dos dibujos a la vez sobre el mismo documento, ni interrumpir uno: si una página tarda segundos, la segunda instancia de dibujo, que se abre solo entonces, sigue con las demás. La tercera hace las otras miniaturas cuando una pasa de un segundo y, si además se atasca una página, lo que se ve de las demás. Se cierra cuando ya no queda nada que dibujar.

**Se lee de una copia fija.** Si otro programa trunca el fichero abierto (LaTeX al recompilar), leer una proyección en memoria mata el proceso. En APFS se abre un clon, que no ocupa ni copia nada; en Linux y Android, los ficheros de hasta 16 MiB se leen a memoria. Los mayores se proyectan, y ahí el riesgo sigue. Windows no deja truncar un fichero proyectado; si lo que falla es el disco o la red, lo que no se puede leer se da como ceros y el programa sigue.

**Con páginas pesadas, primero una vista rápida.** El planificador mide lo que tarda en llenar la pantalla, contando como mucho una página. Si una página lleva 40 ms a la vista sin nada que enseñar (100 en equipos con menos de cuatro núcleos), o si el documento viene tardando más que eso, dibuja antes la página entera en pequeño y la estira. A partir de 25 ms por pantalla prepara así también las páginas vecinas, más hacia donde se avanza. Al deslizar más deprisa de lo que da tiempo a afinar, la imagen nítida se aplaza y se afina de una en una, menos veces cuanto más deprisa se va. Un documento ligero no hace nada de esto, salvo que una página suelta tarde: gastaría sin que se notase y pasaría por borroso sin necesidad.

**La posición es (fila, fracción de fila), no píxeles.** Así el zoom, el giro, un cambio de ventana o un tamaño de página corregido no mueven lo que se está leyendo. Las alturas van en un árbol de Fenwick: pasar de posición a página cuesta O(log n).

**Los tamaños de página llegan en segundo plano.** Al abrir se miden los que caben en 2 ms; el resto se supone igual a la primera página y se corrige sin saltos.

**Los recortes usan la escala exacta de la página entera.** El motor no estira la página hasta el tamaño redondeado en píxeles: conserva la proporción. Un recorte con el tamaño redondeado sale desplazado hasta medio píxel. `kv_costuras` lo comprueba con documentos reales.

**Los colores de la página se cambian sobre el dibujo ya hecho** (`kv_color.c`), y por eso nunca llegan al PDF ni a la impresora. Los modos de papel oscuro invierten la luminosidad y conservan el tono: un enlace azul sigue siendo azul. Las fotos se invierten también, porque a esa altura ya son píxeles. No tienen que ver con el aspecto claro u oscuro de la aplicación.

**Las anotaciones las dibuja el motor.** También las de dibujo (resaltados, subrayados, líneas, figuras) que el PDF trae sin una apariencia guardada: el motor las traza con lo que dice su diccionario. Las que añade el lector llevan siempre la suya.

**Las letras que faltan las pone el programa.** Muchos PDF usan Helvetica, Times o Courier sin llevarlas dentro. En Windows, Android y Linux el motor las busca en `nucleo/fuentes` (Arimo, Tinos y Cousine, con las mismas medidas), tanto para dibujar como para medir el texto, así que el resultado no depende de lo que haya instalado. En macOS usa las del sistema.

Las chinas, japonesas y coreanas pesan demasiado para llevarlas dentro. El motor mira en las rutas habituales de cada sistema y, si no las encuentra, llama a la función que la aplicación haya puesto con `kv_fuentes_pedir`: CoreText en macOS y iOS, DirectWrite en Windows, Fontconfig en Linux, `AFontMatcher` en Android. La web las pide a su servidor en trozos (Noto CJK), solo los que hagan falta. `kv_doc_sin_letra` dice de qué escrituras ha faltado alguna.

**Guardar no reescribe el documento.** Detrás del original, intacto, se añade una sola actualización incremental con los campos y las anotaciones (`kv_escribir.c`), y el fichero se sustituye de una vez al acabar: o están todos los cambios o no hay ninguno. Se escribe aparte, así que si algo falla el original queda como estaba. Después se abre lo guardado y la vista cambia de documento sin moverse. Si el PDF está firmado, se pregunta antes.

**Un PDF dañado se arregla fuera del motor.** Si no se puede abrir o no aparece la primera página, `kv_reparar.c` busca los objetos en los bytes y añade una tabla de referencias nueva, en memoria.

**Las capas cambian la versión del documento.** Encender o apagar una sube `kv_doc_version`, que va en la clave de cada textura y de cada texto guardado: nada anterior se da por bueno, y mientras llega lo nuevo se ve lo de antes.

**Buscar cede el paso.** La búsqueda suelta el motor a mitad de página si alguien quiere leer, y guarda las letras de cada página en forma compacta: la segunda búsqueda no vuelve a tocar el PDF.

## Comprobaciones

| Qué | Cómo |
|---|---|
| Pruebas del núcleo | `ctest --test-dir build` |
| Memoria y comportamiento indefinido | compilar con `-fsanitize=address,undefined` |
| Carreras | compilar con `-fsanitize=thread` y pasar `hilos` |
| PDF estropeados | `kv_mutar semilla segundos contraseña *.pdf`, con saneadores |
| Costuras entre teselas | `kv_costuras *.pdf` |
| Fluidez y blancos | `kv_lectura *.pdf`; `generar_pesado.py salida.pdf` hace un PDF pesado para medir |
