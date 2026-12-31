# Rendimiento de KriptaView en macOS

Comparación con PDFKit, el motor de Vista Previa, en el mismo proceso y sin ventana: abrir un PDF y dibujar sus páginas a 1600 píxeles de ancho.

Desde la 2.0.0 el motor es otro, las páginas pesadas tienen una vista rápida y la interfaz es nueva, y estas medidas no se han repetido. Las cifras que siguen son de versiones anteriores a la 1.0.0: cada apartado dice cuál. Las notas de la [2.2](versiones/2.2.0.md) comparan su procesador y su memoria con los de la 2.1.1.

## Resultado

KriptaView `f404473` con KriptaPDF `The_Fellowship_of_the_Ring` (`8a7b71b`). Mac mini con Apple M6 (12 núcleos, 24 GB), macOS 27.2.1. Medianas de 11 procesos nuevos por programa y documento, alternados y con los ficheros ya en la caché del disco. Carga del sistema de 2 a 4: hay otros programas en marcha, así que las cifras absolutas pueden bajar algo más.

| Documento | Primera página, KriptaView | PDFKit | 20 páginas seguidas, KriptaView | PDFKit | Memoria con 20, KriptaView | PDFKit |
|---|---:|---:|---:|---:|---:|---:|
| Tabla Unicode (`unicode_c0`) | **3,8 ms** | 19,8 | **27 ms** | 45 | 91 MiB | **34** |
| arXiv 2005.14165 | **8,0 ms** | 22,5 | 334 ms | **202** | 315 MiB | **69** |
| arXiv 1706.03762 (15 páginas) | **10,6 ms** | 23,8 | 251 ms | **173** | 244 MiB | **60** |
| Constitución española (BOE) | **13,6 ms** | 21,0 | 58 ms | **41** | 88 MiB | **33** |
| arXiv 2103.00020 | **14,0 ms** | 25,8 | 234 ms | **170** | 141 MiB | **59** |
| Publicación del NIST | **16,6 ms** | 24,0 | **49 ms** | 61 | 90 MiB | **37** |
| Formulario 1040 del IRS | **16,9 ms** | 34,1 | **33 ms** | 44 | 78 MiB | **40** |
| Artículo de USENIX | **19,1 ms** | 20,6 | 182 ms | **67** | 93 MiB | **45** |
| Instrucciones del 1040 del IRS | **59,4 ms** | 104,4 | 262 ms | **150** | 231 MiB | **60** |
| Referencia de PDF de Adobe (22 MB) | 123,5 ms | **23,2** | 163 ms | **56** | 141 MiB | **43** |

- **La primera página sale antes** en nueve de los diez: entre 1,1 y 5 veces. La excepción es la referencia de Adobe, que va cifrada sin contraseña: el motor la descifra entera al abrirla.
- **Al dibujar muchas páginas seguidas solo gana en tres.** En el lector se dibujan en segundo plano y con antelación, y la interfaz no espera.
- **Gasta más memoria en todos.** Estas cifras son el máximo del proceso dibujando páginas enteras. El lector dibuja por piezas, y la tabla siguiente mide ese caso.

## Mientras se lee

`kv_lectura` recorre el documento con el mismo planificador que las aplicaciones, a 120 fotogramas por segundo, y cuenta cuánta página se ve vacía o borrosa. Media de tres documentos, con 128 MB de páginas dibujadas en la caché, antes y después del cambio del planificador del 23 de diciembre de 2026.

| Ventana | Página vacía al desplazarse a impulsos | Página vacía durante la pinza | Nítido tras la pinza |
|---|---:|---:|---:|
| 1600 × 1000 | 1,9 % → **0,1 %** | 0,7 % → **0,0 %** | 61 → **48 ms** |
| 1080 × 2424 | 0,0 % → 0,0 % | 0,2 % → 0,2 % | 70 → **47 ms** |
| 2560 × 1300 | 1,9 % → **0,1 %** | 5,4 % → **0,1 %** | 50 → **43 ms** |

Documentos: arXiv 2005.14165, arXiv 2103.00020 e instrucciones del 1040. Preparar un fotograma ocupa a la interfaz menos de 0,1 ms. Es una sola pasada por caso.

## Memoria mientras se lee

`kv_lectura` recorre el documento con el mismo planificador que las aplicaciones (1600 × 1000, 128 MB de páginas dibujadas en la caché) y anota la memoria que enseña el Monitor de Actividad.

| Documento | Al acabar de moverse | Tras 1,5 s quieto | Con el documento cerrado |
|---|---:|---:|---:|
| arXiv 2103.00020, antes de `b8ccd76` | 739 MB | 742 | 362 |
| arXiv 2103.00020, después | 728 MB | **224** | **78** |
| arXiv 2005.14165, antes | 410 MB | 412 | 412 |
| arXiv 2005.14165, después | 298 MB | **187** | **32** |
| Instrucciones del 1040, antes | 298 MB | 300 | 299 |
| Instrucciones del 1040, después | 186 MB | **179** | **28** |
| NIST, antes | 191 MB | 195 | 195 |
| NIST, después | 175 MB | **174** | **32** |

macOS conserva los bloques grandes que un programa ya ha liberado. Desde `b8ccd76` se devuelven cuando pasa un segundo sin nada que dibujar. Es una sola pasada por documento. La tabla es anterior al cambio del planificador del apartado de antes, que gasta entre 15 y 30 MB más mientras se lee.

## Cómo repetir la medida

```sh
cmake -B build && cmake --build build --parallel --target kv_primera kv_lectura
clang -O2 -fobjc-arc nucleo/herramientas/primera_pdfkit.m -framework PDFKit -framework AppKit -o primera_pdfkit
bash nucleo/herramientas/primera.sh build/nucleo/tests/kv_primera ./primera_pdfkit 11 documento.pdf…
build/nucleo/tests/kv_lectura -w 1600 -h 1000 -m 128 documento.pdf…
```

Cada proceso cuenta desde que empieza `main` hasta que la página está dibujada en memoria. La memoria de la primera tabla es `ru_maxrss`.
