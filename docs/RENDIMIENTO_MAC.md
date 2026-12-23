# Rendimiento de KriptaView en macOS

Comparación con PDFKit, el motor de Vista Previa, en el mismo proceso y sin ventana: abrir un PDF y dibujar sus páginas a 1600 píxeles de ancho.

## Resultado

KriptaView `552ded1` con KriptaPDF `The_Fellowship_of_the_Ring` (`8a7b71b`). Mac mini con Apple M6 (12 núcleos, 24 GB), macOS 27.2.1. Medianas de 11 procesos nuevos por programa y documento, alternados y con los ficheros ya en la caché del disco. **La máquina no estaba en reposo** (carga de 8 a 12), así que sirve la comparación entre columnas, no la cifra absoluta.

| Documento | Primera página, KriptaView | PDFKit | 20 páginas seguidas, KriptaView | PDFKit | Memoria con una página, KriptaView | PDFKit | Memoria con 20, KriptaView | PDFKit |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Tabla Unicode (`unicode_c0`) | **4,2 ms** | 26,5 | **38 ms** | 64 | 33 MiB | **29** | 95 MiB | **34** |
| arXiv 2005.14165 | **8,5 ms** | 23,2 | 396 ms | **256** | 75 MiB | **31** | 319 MiB | **69** |
| arXiv 1706.03762 (15 páginas) | **11,7 ms** | 31,0 | 320 ms | **217** | 75 MiB | **31** | 248 MiB | **60** |
| arXiv 2103.00020 | **15,5 ms** | 35,8 | 271 ms | **228** | 76 MiB | **32** | 145 MiB | **59** |
| Constitución española (BOE) | **15,7 ms** | 23,8 | 72 ms | **62** | 80 MiB | **32** | 91 MiB | **33** |
| Formulario 1040 del IRS | **20,1 ms** | 38,9 | **40 ms** | 50 | 74 MiB | **36** | 82 MiB | **41** |
| Artículo de USENIX | **20,7 ms** | 22,3 | 220 ms | **86** | 76 MiB | **31** | 97 MiB | **45** |
| Publicación del NIST | **22,2 ms** | 33,2 | **70 ms** | 100 | 77 MiB | **32** | 94 MiB | **37** |
| Instrucciones del 1040 del IRS | **69,1 ms** | 125,5 | 317 ms | **184** | 220 MiB | **56** | 235 MiB | **60** |
| Referencia de PDF de Adobe (22 MB) | 128,7 ms | **31,9** | 174 ms | **72** | 50 MiB | **38** | 145 MiB | **43** |

- **La primera página sale antes** en nueve de los diez: entre 1,1 y 6 veces. La excepción es la referencia de Adobe, que va cifrada sin contraseña: el motor la descifra entera al abrirla.
- **Al dibujar muchas páginas seguidas solo gana en tres.** En el lector se dibujan en segundo plano y con antelación, y la interfaz no espera.
- **Gasta más memoria en todos.** Estas cifras son el máximo del proceso dibujando páginas enteras. El lector dibuja por piezas, y la tabla siguiente mide ese caso.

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

macOS conserva los bloques grandes que un programa ya ha liberado. Desde `b8ccd76` se devuelven cuando pasa un segundo sin nada que dibujar. Es una sola pasada por documento.

## Cómo repetir la medida

```sh
cmake -B build && cmake --build build --parallel --target kv_primera kv_lectura
clang -O2 -fobjc-arc nucleo/herramientas/primera_pdfkit.m -framework PDFKit -framework AppKit -o primera_pdfkit
bash nucleo/herramientas/primera.sh build/nucleo/tests/kv_primera ./primera_pdfkit 11 documento.pdf…
build/nucleo/tests/kv_lectura -w 1600 -h 1000 -m 128 documento.pdf…
```

Cada proceso cuenta desde que empieza `main` hasta que la página está dibujada en memoria. La memoria de la primera tabla es `ru_maxrss`.
