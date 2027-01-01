# Cambios

Lo principal de cada versión. El detalle está en las notas enlazadas.

## [2.4.1](docs/versiones/2.4.1.md)

- Arreglado: al poner la web en un servidor con `sudo`, el guion no podía escribir el Caddyfile si era de otro usuario y su carpeta tenía el bit *sticky*. Lo deshacía todo y no quedaba puesta.

## [2.4](docs/versiones/2.4.0.md)

- Nuevo: KriptaView en el navegador, en el ordenador y en el teléfono. Los PDF no salen del equipo, y se puede poner en un servidor propio.
- Nuevo: KriptaView para iPhone y iPad, con iOS 16 o posterior. Se descarga sin firmar.
- Arreglado: los PDF en chino, japonés o coreano que no llevan su letra dentro podían salir sin texto si KriptaView no encontraba una en el equipo. Ahora se la pide al sistema.
- Arreglado: los campos y las notas de texto en chino, japonés o coreano que no traen su propio dibujo no se veían bien, y al rellenar un campo se guardaban interrogaciones.

## [2.3](docs/versiones/2.3.0.md)

- Arreglado: las líneas de grosor 0 salían más finas o más gruesas en algunos formularios y dibujos estirados.
- Arreglado: los rellenos de rayas muy juntas podían salir de un solo color.
- Arreglado: una letra opaca se transparentaba bajo otra translúcida del mismo bloque de texto.
- Arreglado: en los grupos *knockout* con más de quince dibujos grandes se veían los de debajo.
- Arreglado: con cientos de megas de comentarios delante, el dibujo de la página no salía.
- Arreglado: con una miniatura y una página atascadas a la vez, las otras páginas salían en blanco.
- Arreglado: si faltaba memoria, una firma digital buena podía salir como mala, o faltar.

## [2.2.1](docs/versiones/2.2.1.md)

- Arreglado: si faltaba memoria justo al guardar, podía perderse una nota, el valor de un campo o el contenido de una página sin aviso. Ahora lo dice y no guarda.
- Arreglado: si faltaba memoria al abrir un PDF, podía abrirse con contenido de menos, y al organizar sus páginas la copia salía igual. Ahora lo abre otra vez y, si sigue faltando, no deja editarlo.
- Arreglado: si faltaba memoria al buscar, podía decir «Sin resultados» aunque los hubiera. Ahora dice «Búsqueda incompleta» y se puede repetir.
- Arreglado: un PDF grande que otro programa cambiaba nada más abrirlo podía pasar por no cambiado.
- Arreglado: con una miniatura atascada, las que tardan un poco también salen.

## [2.2](docs/versiones/2.2.0.md)

- Arreglado: en algunos PDF había páginas en blanco, o con trozos sin fotos y con otra letra.
- Mejorado: dibujar cuesta menos procesador; a tamaño de pantalla, menos de la mitad en total, medido con 996 PDF públicos en un Mac.
- Arreglado: el valor de los campos y las notas de texto que no traen su propio dibujo no salía en algunos sistemas.
- Arreglado: en Android, lo escrito en un formulario se perdía si pasaba de 100.000 letras y el sistema cerraba la aplicación.
- Arreglado: en Android, lo escrito sin guardar se quedaba en la caché al cambiar el aspecto, el idioma o el tamaño de letra.
- Arreglado: una miniatura que tardaba impedía ver las demás de ese PDF.
- Arreglado: en Windows, guardar en una memoria USB o en red esperaba a la página que se estuviera dibujando.
- Arreglado: en Windows, salir esperaba hasta diez segundos a la página que se estuviera dibujando.
- Arreglado: si faltaba memoria para dibujar una página, salía incompleta sin aviso. Ahora lo dice y lo vuelve a intentar al volver a ella.
- Mejorado: en Linux se devuelve la mayor parte de la memoria de los PDF cerrados, y al minimizar, parte de la de lo dibujado.

## [2.1.1](docs/versiones/2.1.1.md)

- Arreglado: en memorias USB (FAT32 y exFAT) y en red, si otro programa escribía en el PDF mientras lo abrías o lo guardabas, lo guardado podía quedar con partes en blanco sin aviso.
- Arreglado: si otro programa vaciaba un PDF grande mientras guardabas uno de sus adjuntos, el adjunto podía salir cortado y se daba por bueno.
- Arreglado: una miniatura que tardaba minutos en dibujarse impedía ver las demás páginas; en Android, también abrir otro PDF y guardar.
- Mejorado: organizar páginas aguanta que otro programa toque el fichero, igual que anotar.

## [2.1](docs/versiones/2.1.0.md)

- Arreglado: si otro programa cambia un PDF grande mientras lo lees, KriptaView ya no se cierra; los cambios sin guardar casi siempre se pueden guardar.
- Arreglado: Windows y Android guardaban encima de lo que otro programa acababa de cambiar.
- Arreglado: en Android, los cambios que no se podían guardar se perdían. Ahora van a Descargas.
- Arreglado: en macOS se perdía lo escrito mientras el PDF se volvía a cargar.
- Arreglado: un PDF con una protección que no se admite pedía la contraseña una y otra vez.
- Arreglado: un PDF pequeño que anunciaba millones de páginas dejaba el programa parado.
- Arreglado: enlaces e índice que iban a otra página en PDF con la lista de páginas mal hecha.
- Arreglado: donde se pisan dos líneas se seleccionaba la letra de la otra.

## [2.0.0](docs/versiones/2.0.0.md)

- Nuevo: Windows 10 y 11 (x86-64) y Linux en ARM de 64 bits.
- Nuevo: pantalla de inicio con los documentos recientes, y cada uno se abre por donde se dejó.
- Nuevo: anotar, capas y adjuntos en macOS.
- Nuevo: pregunta antes de guardar encima de un PDF firmado.
- Cambia: la misma interfaz en todas las plataformas, en español y en inglés.
- Cambia: Guardar escribe en el propio fichero también en Linux. Guardar una copia sigue.
- Cambia: las páginas pesadas enseñan primero una vista rápida.
- Motor: KriptaPDF `The_Two_Towers_f5d7853`.
- Arreglado: un fichero con el nombre muy largo no se podía guardar.
- Arreglado: en Android, una nota bloqueada se ofrecía para cambiar y luego no se podía guardar.

## [1.0.0](docs/versiones/1.0.0.md)

- La primera versión, para macOS, Android y Linux.
