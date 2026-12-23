# KriptaView

[English](README.en.md)

Lector de PDF ligero para **macOS**, **Android** y **Linux**, de Kripta Studios. Usa el motor [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF).

> En desarrollo: todavía no hay una versión publicada.

![KriptaView en Linux: el índice y las miniaturas junto a la página](docs/capturas/linux-lectura.png)

## Qué busca

- Abrir al instante y desplazarse sin tirones: el dibujo va siempre en segundo plano y la interfaz no espera nunca al motor.
- Pesar poco: un núcleo en C11 común a las tres plataformas y una capa fina de interfaz nativa en cada una (AppKit, vistas de Android, GTK 3).
- Lo que se espera de un lector, sin ruido: miniaturas, índice, búsqueda, selección y copia, enlaces, modos de página, oscuro y sepia, y atajos de teclado y gestos estándar.

## Qué hace ya

Búsqueda con todos los resultados resaltados, sin distinguir acentos ni mayúsculas · selección y copia que respetan columnas y párrafos · índice, miniaturas, enlaces, notas y etiquetas de página · continuo, página a página y doble página · ajuste al ancho, a la página o a una columna con doble toque · giro · claro, sepia y oscuro · PDF con contraseña, que siguen protegidos al guardar cambios · recarga sola si el fichero cambia en disco (macOS) · impresión · ficheros recientes.

En Android y Linux se puede resaltar, subrayar, tachar, comentar, escribir y dibujar a mano, con deshacer y rehacer. Las anotaciones se guardan en el propio PDF, sin tocar lo que ya había, y se ven en cualquier otro lector. En Linux, además, se colocan imágenes y firmas dibujadas, se mueve lo que se ha añadido, y **Organizar páginas** permite extraer, reordenar, repetir, quitar o girar páginas, añadir las de otros PDF y guardar una copia. El original sigue como estaba. También se encienden y apagan capas y se sacan los ficheros adjuntos.

Los formularios se rellenan y se guardan en las tres plataformas. Los importes, porcentajes y fechas toman el formato que pide cada campo, y los totales se calculan solos con las funciones habituales de Acrobat, sin ejecutar JavaScript. Abre también PDF con la tabla de referencias dañada. No pide permisos en Android ni se conecta a la red en ninguna plataforma.

## Compilar

```sh
git clone --recurse-submodules https://github.com/Kripta-Studios/KriptaView
cd KriptaView
```

| Plataforma | Hace falta | Órdenes | Resultado |
|---|---|---|---|
| macOS | herramientas de línea de órdenes de Xcode, CMake | `cmake -B build && cmake --build build --parallel` | `build/mac/KriptaView.app` |
| Linux | CMake, `libgtk-3-dev`, `pkg-config`, `libglib2.0-dev-bin` | `cmake -B build && cmake --build build --parallel` | `build/linux/kriptaview` |
| Android | SDK con NDK, JDK 17 o posterior, CMake y Ninja; sin Gradle | `ANDROID_HOME=… JAVA_HOME=… android/compilar.sh` | `android/build/KriptaView.apk` |

Pruebas del núcleo: `ctest --test-dir build`. Las de Android, sin teléfono: `android/compilar.sh pruebas`.

## Organización

| Carpeta | Contenido |
|---|---|
| `motor/` | KriptaPDF, como submódulo fijado a una etiqueta |
| `nucleo/` | documento, texto, enlaces, disposición, teselas y caché (`include/kv.h`) |
| `mac/`, `android/`, `linux/` | la interfaz de cada plataforma |
| `docs/` | [arquitectura](docs/ARQUITECTURA.md), [atajos](docs/ATAJOS.md) y rendimiento en [Linux](docs/RENDIMIENTO_LINUX.md) y [macOS](docs/RENDIMIENTO_MAC.md) |

## Licencia

**AGPL-3.0-only** ([LICENSE](LICENSE)). El motor KriptaPDF, derivado de [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) de no0bie, se distribuye bajo AGPL-3.0-only y KriptaView lo enlaza en el mismo programa, así que el conjunto es una obra derivada y lleva la misma licencia. Créditos en [NOTICE](NOTICE).
