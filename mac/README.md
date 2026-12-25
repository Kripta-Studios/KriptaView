# KriptaView para macOS

Objective-C y AppKit, sin dependencias ni Xcode: bastan las herramientas de línea de órdenes (`xcode-select --install`) y CMake. Necesita macOS 12 o posterior.

![Lectura con las miniaturas en macOS](../docs/capturas/mac-lectura.png)

## Compilar

Desde la raíz del repositorio:

```sh
cmake -B build && cmake --build build --parallel
open build/mac/KriptaView.app
```

Para que funcione en versiones de macOS anteriores a la del equipo, añade `-DCMAKE_OSX_DEPLOYMENT_TARGET=12.0`.

## Repartir

```sh
mac/empaquetar.sh                # deja build/KriptaView-macos-arm64.dmg y escribe su SHA-256
```

El mismo código con las mismas herramientas da la misma `KriptaView.app` byte a byte, así que cualquiera puede comprobar que sale de este código. La licencia y los créditos, también los del motor, van dentro, en `Contents/Resources/licencias`.

## Abrirlo la primera vez

La aplicación va firmada *ad hoc*: sin certificado de Apple y sin notarizar. Si se ha descargado con un navegador, macOS no la abre a la primera:

1. Abre el `.dmg` y arrastra KriptaView a Aplicaciones.
2. Ábrela. macOS dirá que no puede comprobarla: pulsa **OK** (no la muevas a la papelera).
3. En **Ajustes del Sistema → Privacidad y seguridad**, abajo, pulsa **Abrir igualmente** y confírmalo.

O, desde el terminal, si te fías de dónde la has descargado:

```sh
xattr -d com.apple.quarantine /Applications/KriptaView.app
```

Solo hace falta una vez. Si la compilas tú, se abre directamente.

Para que sea el lector de PDF habitual: en el Finder, selecciona un PDF, ⌘I, **Abrir con** → KriptaView → **Cambiar todo**.

## Cómo está hecho

| Fichero | Qué hace |
|---|---|
| `KVVisor`, `KVPintor` | el documento en pantalla: `NSScrollView`, y teselas en `IOSurface` puestas tal cual en capas |
| `KVInicio`, `KVRecientes` | la pantalla de inicio y los documentos recientes, con su portada y por dónde se iban |
| `KVLienzo`, `KVAccesible` | ratón, teclado, selección, enlaces, notas y VoiceOver |
| `KVFormulario` | campos de formulario, como controles nativos encima de la página |
| `KVNotas` | anotaciones: crearlas, su ficha, el dibujo a mano y lo que aún no se ha guardado |
| `KVFichero`, `KVDocumento` | abrir, recargar si el fichero cambia, guardar y recordar la posición |
| `KVVentana`, `KVLateral`, `KVBuscador`, `KVIndicador` | ventana, panel lateral, búsqueda y número de página |
| `KVAjustes`, `KVExtras`, `KVAcerca` | ajustes de lectura; capas y adjuntos; versión, licencia y avisos |
| `KVEstilo` | colores, letra e iconos comunes |
| `KVImpresion`, `KVPropiedades`, `KVMenus` | lo demás |
| `KVGuion` | pruebas sin interacción; solo con `-DKV_GUION=ON` |

Los textos están en español en el código y la traducción, en `recursos/en.lproj`. Los atajos, en [docs/ATAJOS.md](../docs/ATAJOS.md).

### Pruebas sin interacción

Con `-DKV_GUION=ON`, la aplicación sigue un guion sin activarse y se cierra sola. No guarda nada, salvo con `KV_GUARDAR=1`:

```sh
KV_GUION="nitida; buscar casa; espera 300; captura /tmp/a.png" \
  build/mac/KriptaView.app/Contents/MacOS/KriptaView documento.pdf
```

Las órdenes están en `fuente/KVGuion.m`. Con `KV_TIEMPOS=1` escribe cuánto tarda en arrancar.
