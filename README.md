# KriptaView

[English](README.en.md)

Lector de PDF ligero para **macOS**, **Windows**, **Linux**, **Android**, **iPhone** y **iPad**, y también en el navegador, de Kripta Studios. Usa el motor [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF).

> La versión actual es la 2.4.1: [descargarla](https://github.com/Kripta-Studios/KriptaView/releases) y [qué trae](docs/versiones/2.4.1.md).

![KriptaView en Linux: el índice y las miniaturas junto a la página](docs/capturas/linux-lectura.png)

## Qué busca

- Abrir al instante y desplazarse sin tirones: el dibujo va siempre en segundo plano y la interfaz no espera nunca al motor.
- Pesar poco: un núcleo en C11 común a todas las plataformas y una capa fina de interfaz en cada una (AppKit, UIKit, Win32, vistas de Android, GTK 3; en la web, HTML y JavaScript sin librerías).
- Lo que se espera de un lector, sin ruido: miniaturas, índice, búsqueda, selección y copia, enlaces, modos de página, aspecto claro y oscuro, y atajos de teclado y gestos estándar.

## Qué hace ya

Al abrirlo sin un documento aparecen los recientes, con su portada, y cada uno sigue por la página en la que se dejó. La aplicación es la misma en todas las plataformas, en español y en inglés, con los menús y atajos propios de cada sistema.

Búsqueda con todos los resultados resaltados, sin distinguir acentos ni mayúsculas · selección y copia que respetan columnas y párrafos · índice, miniaturas, marcadores, enlaces, notas y etiquetas de página · páginas en continuo, de una en una o de dos en dos · ajuste al ancho, a la página o a una columna con doble toque · giro · aspecto claro u oscuro, y aparte los colores de la página: los suyos, sepia, gris, invertidos o el fondo que se elija · PDF con contraseña, que siguen protegidos al guardar cambios (en Android, los que la piden solo se leen) · recarga sola si el fichero cambia en disco (macOS) · impresión.

Se puede resaltar, subrayar, tachar, comentar y dibujar a mano, con deshacer y rehacer. Las anotaciones se guardan en el propio PDF, sin tocar lo que ya había, y se ven en otros lectores. También se encienden y apagan capas y se guardan aparte los ficheros adjuntos.

**Guardar** escribe en el mismo fichero, y lo sustituye solo cuando lo nuevo está completo: si algo falla, el original queda como estaba y se ofrece guardar una copia. Si el PDF está firmado, pregunta antes.

En Linux y en la web, además, se escribe sobre la página, se colocan imágenes y firmas dibujadas, se mueve lo que se ha añadido, y **Organizar páginas** permite extraer, reordenar, repetir, quitar o girar páginas, añadir las de otros PDF y guardar una copia. El original sigue como estaba. Si una página con campos se repite, el campo sigue siendo uno solo, y las firmas pasan a la copia como dibujo.

Windows, Linux y la web comprueban además las **firmas digitales**: si el documento ha cambiado desde que se firmó, quién lo firmó y, salvo en la web, si su certificado depende de una autoridad en la que confía el equipo. La versión que se firmó se puede guardar aparte en Windows, y en Linux y en la web abrirla y compararla con la actual. La comprobación es local: no dice si el certificado está revocado.

En la web, **los PDF no salen del equipo**: el servidor solo entrega el programa, y el documento se abre, se cambia y se guarda en el navegador. Se puede instalar y funciona sin conexión. Desde el código se compila también como [extensión de Chrome, Edge y Firefox](web/README.md); no está en sus tiendas.

Los formularios se rellenan y se guardan en todas las plataformas. Los importes, porcentajes y fechas toman el formato que pide cada campo, y los totales se calculan al guardar (en Linux, también al aplicar cada cambio) con las funciones habituales de Acrobat, sin ejecutar JavaScript. Si un campo o una nota de texto no trae su propio dibujo, se escribe con letras latinas, griegas o cirílicas, y las chinas, japonesas y coreanas, con las del sistema; las de otras escrituras, como el árabe, pueden faltar: en una nota sale un recuadro en su sitio y en un campo no sale el valor, salvo en la ventana de Linux y de Windows y al imprimir desde Linux. Los PDF en chino, japonés o coreano que no llevan su letra dentro se dibujan con la del sistema o, en la web, con Noto, que se pide al mismo servidor solo cuando hace falta. Abre también PDF con la tabla de referencias dañada. No pide permisos en Android ni se conecta a la red en ninguna plataforma; la web, solo con el servidor que la entrega.

## Instalar

Los paquetes de cada versión se publican en [Releases](https://github.com/Kripta-Studios/KriptaView/releases), con sus sumas SHA-256 en `SHA256SUMS`.

| Sistema | Fichero | Cómo |
|---|---|---|
| macOS 12 o posterior, Apple Silicon | `KriptaView-macos-arm64.dmg` | arrastra KriptaView a Aplicaciones. No está notarizada por Apple: la primera vez hay que [permitirla en Ajustes](mac/README.md#abrirlo-la-primera-vez) |
| Windows 10 u 11 de 64 bits (x86-64) | `KriptaView-windows-x86_64-instalador.exe` | se instala solo para tu cuenta, sin permisos de administrador. No lleva firma de editor: la primera vez Windows avisa, y hay que pulsar [Más información y Ejecutar de todas formas](windows/README.md#abrirlo-la-primera-vez) |
| Windows, sin instalar | `KriptaView-windows-x86_64.zip` | descomprime la carpeta y abre `KriptaView.exe` |
| Android 10 o posterior, 64 bits (arm64) | `KriptaView.apk` | ábrelo en el teléfono y permite instalar desde esa aplicación, o `adb install KriptaView.apk` |
| iPhone y iPad, iOS 16 o posterior | `KriptaView-ios.ipa` | va sin firmar y así no se instala: hay que [firmarla con una cuenta de Apple](docs/IOS.md#instalarla-en-tu-iphone). Probada en simuladores, no en un iPhone de verdad |
| Ubuntu 24.04 o posterior, x86-64 o ARM de 64 bits | `KriptaView-linux-x86_64.deb` o `KriptaView-linux-aarch64.deb` | `sudo apt install ./KriptaView-linux-x86_64.deb`, o el de `aarch64` |
| Otros Linux, x86-64 o ARM de 64 bits, con glibc 2.38 o posterior y GTK 3.24 | `KriptaView-linux-x86_64.tar.gz` o `KriptaView-linux-aarch64.tar.gz` | lleva el mismo árbol `usr/` que el `.deb`; [cómo usarlo](linux/README.md) |
| Servidor web propio | `KriptaView-web.zip` | la web ya construida, con [los guiones para ponerla en un servidor con Caddy](web/despliegue/LEEME.md) |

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
| iPhone y iPad | Xcode 26 o posterior, CMake, Ninja y Python 3 | `ios/compilar.sh dispositivo`; [más en su guía](docs/IOS.md) | `ios/build/iphoneos/ipa/KriptaView-ios.ipa` |
| Web | [Emscripten](https://emscripten.org) 7.0.5, CMake y Node 22 o posterior | `web/despliegue/construir.sh`; [más en su guía](web/README.md) | `dist/` |

Los avisos del compilador son errores. Si uno más nuevo que los de la CI avisa de algo, `-DKV_ESTRICTO=OFF` deja compilar.

## Pruebas

| Qué prueba | Orden |
|---|---|
| El núcleo y, en Windows y Linux, también la aplicación | `ctest --test-dir build --output-on-failure` |
| La aplicación de macOS, con un guion que la maneja | lo mismo, configurando con `-DKV_GUION=ON` |
| Android, sin teléfono: la parte que no depende de sus vistas, con el puente al núcleo | `android/compilar.sh pruebas` |
| iPhone y iPad: núcleo y lógica en un Mac, sin Xcode; con él, también [en el simulador](docs/IOS.md#cómo-se-prueba) | `ios/compilar.sh pruebas` |
| La web, en Chromium, Firefox y WebKit, con [Playwright](web/README.md#pruebas) | `web/pruebas/todo.sh dist` |
| Que el núcleo no dependa de ninguna interfaz, ni una interfaz de otra | `python3 .github/fronteras.py` |

En Linux, las de la aplicación necesitan [una pantalla virtual](linux/README.md#pruebas-y-capturas). [Arquitectura](docs/ARQUITECTURA.md#comprobaciones) explica además cómo buscar errores de memoria, carreras y fallos con PDF estropeados.

## Organización

| Carpeta | Contenido |
|---|---|
| `motor/` | KriptaPDF, como submódulo fijado a una versión |
| `nucleo/` | lo común a todas las plataformas: documento, texto, enlaces, formularios, firmas, disposición, teselas y caché. Su API está en `nucleo/include/kv.h`; el código, en `src/`; las pruebas, en `tests/`; los programas para medir y generar tablas, en `herramientas/`, y las letras de sustitución, en `fuentes/` |
| `mac/` | la aplicación en AppKit: `fuente/`, `recursos/` y `pruebas/` ([guía](mac/README.md)) |
| `windows/` | la aplicación en Win32: `fuente/`, `recursos/`, `pruebas/` e `instalador/` ([guía](windows/README.md)) |
| `linux/` | la aplicación en GTK 3: `fuente/`, `recursos/`, `pruebas/` y `herramientas/` para medir y hacer capturas ([guía](linux/README.md)) |
| `android/` | la aplicación en Java (`java/`), su puente con el núcleo (`jni/`), los textos e iconos (`res/`, de donde salen también los de Windows) y `pruebas/` |
| `ios/` | la aplicación de iPhone y iPad en Objective-C (`fuente/`), sus textos propios e iconos (`recursos/`), `herramientas/` y `pruebas/`; los demás textos e iconos salen de `android/res/` |
| `web/` | la aplicación web y las extensiones de navegador, en JavaScript (`js/`), con el motor en WebAssembly (`motor/`, `vista/`), `pruebas/` y `despliegue/` ([guía](web/README.md)) |
| `docs/` | [arquitectura](docs/ARQUITECTURA.md), [atajos](docs/ATAJOS.md), rendimiento en [Linux](docs/RENDIMIENTO_LINUX.md) y [macOS](docs/RENDIMIENTO_MAC.md), las notas de cada versión y un PDF de muestra |

[CHANGELOG.md](CHANGELOG.md) resume lo que cambia en cada versión.

## Límites conocidos

- Escribir sobre la página, colocar imágenes, dibujar firmas y organizar páginas solo se puede en Linux y en la web. Las firmas digitales se comprueban en Windows, Linux y la web; la web no dice si el certificado depende de una autoridad de confianza.
- La web guarda en el propio fichero solo en Chrome y Edge de escritorio; en Firefox y Safari descarga una copia, porque no dejan escribir en el disco.
- No ejecuta el JavaScript de los formularios, solo las funciones habituales de Acrobat para dar formato y sumar.
- No firma documentos con certificado, ni dice si el de una firma está revocado.
- Un campo o una nota sin dibujo propio, en árabe u otra escritura que no sea la latina, la griega, la cirílica, la china, la japonesa o la coreana, puede no verse entero.
- Las letras chinas, japonesas y coreanas que el PDF no lleva dentro dependen de las que haya en el equipo; si en Linux no hay ninguna, lo dice.
- En Android, los PDF que piden contraseña solo se leen.
- La aplicación de macOS no está notarizada y la de Windows no lleva firma de editor, así que el sistema avisa la primera vez.

Las [notas de cada versión](docs/versiones/) dicen qué falla todavía y qué no se ha probado.

## Licencia

**AGPL-3.0-only** ([LICENSE](LICENSE)). El motor KriptaPDF, derivado de [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) de no0bie, se distribuye bajo AGPL-3.0-only y KriptaView lo enlaza en el mismo programa, así que el conjunto es una obra derivada y lleva la misma licencia.

**Agradecimientos.** A no0bie, por kret-pdf-engine, del que sale el motor. También a los autores de Arimo, Tinos y Cousine, de fontTools, de zlib y de los datos de Unicode y Adobe que lleva el programa. Los créditos y las licencias de cada uno están en [NOTICE](NOTICE), y los del motor, en [su NOTICE](https://github.com/Kripta-Studios/KriptaPDF/blob/main/NOTICE).

**Nombres y logotipos.** El código es libre bajo la AGPL-3.0: se puede usar, modificar y redistribuir según esa licencia. La licencia no concede derechos sobre los nombres «Kripta Studios», «KriptaPDF» y «KriptaView» ni sobre sus logotipos e iconos (AGPL-3.0, sección 7, apartado e). Las versiones modificadas deben usar otro nombre y no presentarse como oficiales. Sí se puede, y se agradece, decir que un proyecto deriva de KriptaPDF o es compatible con él, y hay que conservar los avisos de autoría. Los nombres y el código de terceros son de sus autores.
