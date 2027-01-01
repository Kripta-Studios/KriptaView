# KriptaView en iPhone y iPad

La misma aplicación que en Android, con su interfaz, sus opciones y sus textos, escrita en UIKit y sin dependencias. Funciona con iOS y iPadOS 16 o posterior.

**Estado:** compila con Xcode 26 para iPhone y iPad, sin firmar, y pasa sus pruebas en los simuladores de iPhone y de iPad con iOS 26. **No se ha probado en un iPhone ni en un iPad de verdad**, porque para instalarla hay que firmarla con una cuenta de Apple; tampoco con ficheros en iCloud, que piden una sesión iniciada.

## Compilar

**Sin Xcode**, en un Mac con CMake, Ninja, Python 3 y las herramientas de línea de órdenes de Apple. La aplicación sale para ese Mac (Catalyst), y sirve para probarla:

```sh
git submodule update --init
ios/compilar.sh pruebas        # núcleo y lógica, con el destino de iOS
ios/compilar.sh saneadores     # lo mismo con AddressSanitizer y UBSan
ios/compilar.sh abrir [PDF]    # la aplicación en este Mac
```

**Con Xcode 26 o posterior:**

```sh
ios/compilar.sh dispositivo    # para iPhone y iPad: KriptaView.app y KriptaView-ios.ipa
KV_GUION=ON ios/compilar.sh simulador && ios/compilar.sh pruebas-sim   # para el simulador, con sus pruebas
ios/pruebas/simulador.sh iphone SALIDA nucleo guion interfaz           # las pasa; también con ipad
ios/compilar.sh xcode          # el proyecto, para firmar, instalar y archivar
```

**En GitHub**, `.github/workflows/ios.yml` hace lo mismo en una máquina con macOS y deja el `.ipa` sin firmar, los registros y las capturas como artefactos. Las pruebas de interfaz van en dos máquinas por aparato, según `ios/pruebas/partes.txt`; una prueba nueva tiene que estar en una de las dos. No sale con cada cambio, porque en un repositorio privado los minutos de macOS cuentan por diez: se lanza a mano o subiendo una rama `ci/dispositivo/…`, `ci/iphone/…`, `ci/ipad/…`, `ci/simulador/…` o `ci/todo/…`.

En iOS una aplicación no puede generar código en marcha. El motor tiene que llevar el cambio de su rama `ios/sin-codigo-en-marcha`; si no lo lleva, `compilar.sh` se niega a compilar para el teléfono.

## Instalarla en tu iPhone

iOS solo instala aplicaciones firmadas, y firmar exige una cuenta de Apple. Hacen falta un Mac con Xcode, el iPhone o el iPad con iOS 16 o posterior, y un cable.

1. Instala Xcode desde la App Store del Mac y ábrelo una vez, para que añada la plataforma iOS.
2. Ejecuta `sudo xcode-select -s /Applications/Xcode.app`.
3. En Xcode › Settings › Accounts, entra con tu cuenta de Apple. Vale una gratuita.
4. Ejecuta `ios/compilar.sh xcode` y abre el proyecto que indica.
5. En el objetivo KriptaViewApp › Signing & Capabilities, elige tu equipo. Si el identificador `com.kriptastudios.kriptaview` ya es de otra cuenta, genera el proyecto con otro: `KV_PAQUETE=com.tunombre.kriptaview ios/compilar.sh xcode`.
6. Conecta el iPhone, acepta confiar en el Mac y activa Ajustes › Privacidad y seguridad › Modo de desarrollador.
7. Elige el iPhone arriba, en la barra de Xcode, y pulsa ▶. La primera vez hay que confiar en el certificado, en Ajustes › General › VPN y gestión de dispositivos.

| | Cuenta gratuita | Programa de desarrolladores (de pago) |
|---|---|---|
| Lo que dura instalada | [7 días](https://developer.apple.com/support/compare-memberships); después hay que volver a pulsar ▶ | Alrededor de un año |
| Aplicaciones propias por dispositivo | 3 | Sin ese límite |
| TestFlight y App Store | No | Sí |

**Con el `.ipa` ya hecho**, sin compilar en ese Mac, hacen falta un certificado de desarrollo y un perfil para ese identificador y ese iPhone. Los crea Xcode al instalar cualquier proyecto con el mismo identificador:

```sh
unzip KriptaView-ios.ipa
cp perfil.mobileprovision Payload/KriptaView.app/embedded.mobileprovision
security cms -D -i perfil.mobileprovision | plutil -extract Entitlements xml1 -o permisos.plist -
codesign -f -s "Apple Development: …" --entitlements permisos.plist Payload/KriptaView.app
xcrun devicectl device install app --device "nombre del iPhone" Payload/KriptaView.app
```

Estos cinco pasos están escritos según la documentación de Apple y **no se han probado**: piden una cuenta.

## TestFlight y App Store

Las dos exigen el programa de desarrolladores de Apple, dar de alta la aplicación en App Store Connect y subirla desde Xcode (Product › Archive).

| | TestFlight | App Store |
|---|---|---|
| A quién llega | [100 personas del equipo y 10.000 de fuera](https://developer.apple.com/help/app-store-connect/test-a-beta-version/testflight-overview) | A cualquiera |
| Revisión de Apple | Solo para los de fuera | Siempre |
| Duración | 90 días cada versión | Sin límite |

Antes de subirla faltan:

- **Firmarla para distribuir**, con el certificado y el perfil del programa. El SDK ya es el que Apple [exige desde el 28 de abril de 2026](https://developer.apple.com/news/upcoming-requirements/?id=02032026a), iOS 26 o posterior.
- **La declaración sobre cifrado.** La aplicación descifra y cifra PDF con AES y RC4. Hay que contestar al cuestionario de App Store Connect; no hemos puesto la respuesta en `Info.plist` porque es una declaración legal de quien publica.
- **Capturas, descripción y dirección de la política de privacidad.** La aplicación no recoge datos ni se conecta a la red, y así lo dice `PrivacyInfo.xcprivacy`.

## La licencia y la App Store

**Sin decidir.** KriptaView y su motor son AGPL-3.0-only, y su encaje con la App Store es dudoso:

- La AGPL deja a quien recibe el programa copiarlo, cambiarlo y redistribuirlo, y prohíbe a quien lo entrega añadir restricciones.
- Las [condiciones estándar de la App Store](https://www.apple.com/legal/internet-services/itunes/dev/stdeula/) prohíben copiar, transferir y redistribuir la aplicación salvo en lo que ellas permiten. Tienen una salvedad para componentes de código abierto, pero solo sobre descompilar y modificar.
- La Free Software Foundation [las consideró incompatibles con la GPL](https://mailman.videolan.org/pipermail/vlc-devel/2010-November/077027.html) en 2010, y VLC salió de la tienda por una reclamación así. Hubo desarrolladores de VLC que no estaban de acuerdo.

Quien tiene los derechos puede dar un permiso adicional para la App Store (sección 7 de la licencia). **Kripta Studios no puede darlo sola**, porque en la aplicación hay código y datos AGPL de otros, según `motor/NOTICE`:

- **[kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine), de no0bie:** es la base del motor.
- **Las fuentes de reserva [URW base35](https://github.com/ArtifexSoftware/urw-base35-fonts), de (URW)++:** van dentro del motor. Aquí se podrían quitar o cambiar por otras más libres, como Arimo, Tinos y Cousine, que la aplicación ya lleva; faltaría sustituir Symbol y ZapfDingbats.

De otros proyectos AGPL (Ghostscript, Legio y ZigZagPdf), el `NOTICE` dice que solo se tomaron ideas, no código.

Los caminos posibles:

1. Pedir a no0bie, por escrito, un permiso adicional para distribuirla en la App Store, y quitar las fuentes URW o pedir también el suyo. Es el camino más claro.
2. Publicarla sin esos permisos, con el riesgo de que alguno pida retirarla.
3. No publicarla ahí. Compilar el código e instalarlo en el teléfono propio no plantea este problema.

TestFlight también distribuye la aplicación a otras personas, así que la duda es la misma. Antes de elegir conviene consultarlo con alguien que conozca estas licencias.

## Diferencias con Android

| En Android | En iPhone y iPad |
|---|---|
| Paneles que suben desde abajo | Igual en el iPhone; en el iPad, globos junto al botón y, si la ventana es ancha, un panel lateral como en macOS |
| Botón o gesto de atrás | Gesto desde el borde izquierdo, botón de la barra y Esc |
| Tiradores de selección de Android | Los de iOS, con lupa a partir de iOS 17 |
| El menú de selección ofrece las aplicaciones instaladas | «Consultar», el diccionario del sistema |
| — | Tocar la barra de estado lleva al principio |
| — | Apple Pencil: dibuja al apoyarlo; el doble toque cambia a la goma |
| — | Soltar un PDF en la ventana lo abre |
| — | En el iPad, varias ventanas, presentación, y menús con los atajos de `ATAJOS.md` |
| Si falla a mitad un guardado sobre un fichero de otra aplicación, avisa | Lo termina al volver a abrirse; si otro ha cambiado el fichero mientras, no lo toca y deja aparte lo que se guardaba |
| No enseña las firmas digitales | «Firmas digitales», en Más opciones, si el documento las tiene |
| Guarda en un documento firmado sin decir nada | Pregunta antes, una vez, y propone una copia |
| Si el fichero cambia de tamaño con la aplicación cerrada, los cambios sin guardar se pierden | Pregunta si se recuperan |

**Las firmas** se comprueban sin conectarse a la red. Se dice por separado si lo firmado sigue igual y si el certificado llega a una autoridad de las que trae el sistema. No se comprueba si se ha revocado.

Si otra aplicación ha cambiado el fichero desde que se abrió, KriptaView pregunta antes de guardar encima.

## Qué queda en el teléfono

- **Recientes:** nombre, sitio, página y marcadores de cada documento, y la portada, salvo si tiene contraseña.
- **Cambios sin guardar**, por si el sistema cierra la aplicación: se apuntan a los dos segundos de cada cambio, también un comentario a medio escribir, y se ofrecen al volver a abrir el documento. Llevan lo que se haya escrito en el documento, también si tiene contraseña. iOS los cifra mientras el teléfono está bloqueado, si tiene código; no van en la copia de seguridad y se borran al guardar o descartar, o a los 30 días.
- **Un guardado cortado a mitad** en el fichero de otra aplicación, hasta que se termina. Si el fichero ha cambiado después, no se toca: lo que se guardaba aparece en la carpeta KriptaView de Archivos, con «(recuperado)» en el nombre.

## Lo que no llega

Nada de esto tiene botón:

- Abrir la versión que se firmó y compararla con la actual, como en Linux.
- Traducir la selección.
- Organizar páginas, insertar imágenes y la firma manuscrita, que por ahora solo están en Linux.
- Una extensión propia para el menú de compartir. Desde otra aplicación se usa «Abrir en KriptaView».

## Cómo se prueba

- **Núcleo y lógica:** las pruebas del núcleo y `ios/pruebas/logica.m`, dentro del simulador y en Catalyst. La lógica prueba sin pantalla los recientes, los formularios, las notas, la búsqueda, el desplazamiento y el guardado, incluidos los fallos que pueden dejar un fichero a medias: disco lleno, sin permiso, cambiado por otro, documento que no se puede escribir y corte a mitad.
- **Los mismos dibujos que en macOS:** `ios/herramientas/huellas.c` pinta páginas de prueba y saca una huella de sus píxeles. Tienen que salir las de `ios/pruebas/huellas.txt`, hechas en macOS con `ios/compilar.sh huellas`.
- **La aplicación en marcha:** `ios/pruebas/arranque.guion`, con tiempos, memoria, un aviso de memoria y capturas. Lo ejecuta `ios/pruebas/guion.m`, que solo se compila con `-DKV_GUION=ON` y nunca va en lo que se distribuye.
- **La interfaz:** `ios/pruebas/interfaz`, con XCUITest: toca la pantalla como una persona, también en el selector de Archivos.
- **El `.ipa`:** `ios/pruebas/mirar_ipa.sh` comprueba la arquitectura, que solo use bibliotecas del sistema, que no pida memoria ejecutable y que lleve las letras y las licencias.
