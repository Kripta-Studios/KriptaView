# KriptaView

[English](README.en.md)

Lector de PDF ligero para **macOS**, **Windows**, **Android** y **Linux**, de Kripta Studios. Usa el motor [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF).

> La versión actual es la 1.0.0: [descargarla](https://github.com/Kripta-Studios/KriptaView/releases) y [qué trae](docs/versiones/1.0.0.md).

![KriptaView en Linux: el índice y las miniaturas junto a la página](docs/capturas/linux-lectura.png)

## Qué busca

- Abrir al instante y desplazarse sin tirones: el dibujo va siempre en segundo plano y la interfaz no espera nunca al motor.
- Pesar poco: un núcleo en C11 común a las tres plataformas y una capa fina de interfaz nativa en cada una (AppKit, vistas de Android, GTK 3).
- Lo que se espera de un lector, sin ruido: miniaturas, índice, búsqueda, selección y copia, enlaces, modos de página, aspecto claro y oscuro, y atajos de teclado y gestos estándar.

## Qué hace ya

Búsqueda con todos los resultados resaltados, sin distinguir acentos ni mayúsculas · selección y copia que respetan columnas y párrafos · índice, miniaturas, enlaces, notas y etiquetas de página · continuo, página a página y doble página · ajuste al ancho, a la página o a una columna con doble toque · giro · aspecto claro u oscuro, y aparte los colores de la página: los suyos, sepia, gris oscuro, invertidos o el fondo que se elija · PDF con contraseña, que siguen protegidos al guardar cambios (en Android, los que piden contraseña solo se leen) · recarga sola si el fichero cambia en disco (macOS) · impresión · ficheros recientes.

En Windows, Android y Linux se puede resaltar, subrayar, tachar, comentar y dibujar a mano, con deshacer y rehacer. Las anotaciones se guardan en el propio PDF, sin tocar lo que ya había, y se ven en cualquier otro lector. También se encienden y apagan capas y se guardan aparte los ficheros adjuntos.

En Linux, además, se escribe sobre la página, se colocan imágenes y firmas dibujadas, se mueve lo que se ha añadido, y **Organizar páginas** permite extraer, reordenar, repetir, quitar o girar páginas, añadir las de otros PDF y guardar una copia. El original sigue como estaba. Si una página con campos se repite, el campo sigue siendo uno solo, y las firmas pasan a la copia como dibujo.

Windows y Linux comprueban además las **firmas digitales**: si el documento ha cambiado desde que se firmó, quién lo firmó y si su certificado depende de una autoridad en la que confía el equipo. Se puede abrir la versión que se firmó y compararla con la actual. La comprobación es local: no dice si el certificado está revocado.

Los formularios se rellenan y se guardan en todas las plataformas. Los importes, porcentajes y fechas toman el formato que pide cada campo, y los totales se calculan al guardar (en Linux, también al aplicar cada cambio) con las funciones habituales de Acrobat, sin ejecutar JavaScript. Abre también PDF con la tabla de referencias dañada. No pide permisos en Android ni se conecta a la red en ninguna plataforma.

## Instalar

Los paquetes de cada versión se publican en [Releases](https://github.com/Kripta-Studios/KriptaView/releases), con sus sumas SHA-256 en `SHA256SUMS`.

| Sistema | Fichero | Cómo |
|---|---|---|
| macOS 12 o posterior, Apple Silicon | `KriptaView-macos-arm64.dmg` | arrastra KriptaView a Aplicaciones. No está notarizada por Apple: la primera vez hay que [permitirla en Ajustes](mac/README.md#abrirlo-la-primera-vez) |
| Windows 10 u 11 de 64 bits (x86-64) | `KriptaView-windows-x86_64-instalador.exe` | se instala solo para tu cuenta, sin permisos de administrador. No lleva firma de editor: la primera vez Windows avisa, y hay que pulsar [Más información y Ejecutar de todas formas](windows/README.md#abrirlo-la-primera-vez) |
| Windows, sin instalar | `KriptaView-windows-x86_64.zip` | descomprime la carpeta y abre `KriptaView.exe` |
| Android 10 o posterior, 64 bits (arm64) | `KriptaView.apk` | ábrelo en el teléfono y permite instalar desde esa aplicación, o `adb install KriptaView.apk` |
| Ubuntu 24.04 o posterior, x86-64 | `KriptaView-linux-x86_64.deb` | `sudo apt install ./KriptaView-linux-x86_64.deb` |
| Otros Linux x86-64 con glibc 2.38 o posterior y GTK 3.24 | `KriptaView-linux-x86_64.tar.gz` | lleva el mismo árbol `usr/` que el `.deb`; [cómo usarlo](linux/README.md) |

## Compilar

```sh
git clone --recurse-submodules https://github.com/Kripta-Studios/KriptaView
cd KriptaView
```

| Plataforma | Hace falta | Órdenes | Resultado |
|---|---|---|---|
| macOS | herramientas de línea de órdenes de Xcode, CMake | `cmake -B build && cmake --build build --parallel` | `build/mac/KriptaView.app` |
| Windows | [mingw-w64](https://www.mingw-w64.org) con GCC 14 o posterior y zlib, CMake y Ninja | [en su guía](windows/README.md#compilar) | `build/windows/KriptaView.exe` |
| Linux | CMake, `libgtk-3-dev`, `pkg-config`, `libglib2.0-dev-bin`, `zlib1g-dev`; `libssl-dev` es opcional, para comprobar la autoridad de las firmas | `cmake -B build && cmake --build build --parallel` | `build/linux/kriptaview` |
| Android | SDK con NDK, JDK 17 o posterior, CMake y Ninja; sin Gradle | `ANDROID_HOME=… JAVA_HOME=… android/compilar.sh` | `android/build/KriptaView.apk` |

Los avisos del compilador son errores. Si uno más nuevo que los de la CI avisa de algo, `-DKV_ESTRICTO=OFF` deja compilar.

Pruebas del núcleo: `ctest --test-dir build`. Las de Android, sin teléfono: `android/compilar.sh pruebas`.

## Organización

| Carpeta | Contenido |
|---|---|
| `motor/` | KriptaPDF, como submódulo fijado a una etiqueta |
| `nucleo/` | documento, texto, enlaces, disposición, teselas y caché (`include/kv.h`) |
| `mac/`, `windows/`, `android/`, `linux/` | la interfaz de cada plataforma |
| `docs/` | [arquitectura](docs/ARQUITECTURA.md), [atajos](docs/ATAJOS.md) y rendimiento en [Linux](docs/RENDIMIENTO_LINUX.md) y [macOS](docs/RENDIMIENTO_MAC.md) |

## Licencia

**AGPL-3.0-only** ([LICENSE](LICENSE)). El motor KriptaPDF, derivado de [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) de no0bie, se distribuye bajo AGPL-3.0-only y KriptaView lo enlaza en el mismo programa, así que el conjunto es una obra derivada y lleva la misma licencia. Créditos en [NOTICE](NOTICE).

**Nombres y logotipos.** El código es libre bajo la AGPL-3.0: se puede usar, modificar y redistribuir según esa licencia. La licencia no concede derechos sobre los nombres «Kripta Studios», «KriptaPDF» y «KriptaView» ni sobre sus logotipos e iconos (AGPL-3.0, sección 7, apartado e). Las versiones modificadas deben usar otro nombre y no presentarse como oficiales. Sí se puede, y se agradece, decir que un proyecto deriva de KriptaPDF o es compatible con él, y hay que conservar los avisos de autoría. Los nombres y el código de terceros son de sus autores.
