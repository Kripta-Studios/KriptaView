# KriptaView en iPhone y iPad

La misma aplicación que en Android, con su interfaz, sus opciones y sus textos, escrita en UIKit y sin dependencias. Funciona con iOS y iPadOS 16 o posterior.

**Estado:** compilada y probada en un Mac con Catalyst, que ejecuta el mismo código. En un iPhone o un iPad de verdad **no se ha compilado ni probado todavía**: hace falta Xcode.

## Compilar

Con CMake, Ninja, Python 3 y las herramientas de línea de órdenes de Apple:

```sh
git submodule update --init
ios/compilar.sh pruebas        # núcleo y lógica, con el destino de iOS
ios/compilar.sh saneadores     # lo mismo con AddressSanitizer y UBSan
ios/compilar.sh abrir [PDF]    # la aplicación en este Mac, solo para probarla
```

Con Xcode:

```sh
ios/compilar.sh simulador      # KriptaView.app para el simulador
ios/compilar.sh dispositivo    # para iPhone y iPad, sin firmar
ios/compilar.sh xcode          # el proyecto, para firmar, instalar y archivar
```

En iOS una aplicación no puede generar código en marcha. El motor tiene que llevar el cambio de su rama `ios/sin-codigo-en-marcha`; si no lo lleva, `compilar.sh` se niega a compilar para el teléfono.

## Instalarla en tu iPhone

1. Instala Xcode desde la App Store del Mac y ábrelo una vez, para que añada la plataforma iOS.
2. Ejecuta `sudo xcode-select -s /Applications/Xcode.app`.
3. En Xcode › Settings › Accounts, entra con tu cuenta de Apple. Vale una gratuita.
4. Ejecuta `ios/compilar.sh xcode` y abre el proyecto que indica.
5. En el objetivo KriptaViewApp › Signing & Capabilities, elige tu equipo. Si el identificador `com.kriptastudios.kriptaview` ya es de otra cuenta, genera el proyecto con otro: `KV_PAQUETE=com.tunombre.kriptaview ios/compilar.sh xcode`.
6. Conecta el iPhone, acepta confiar en el Mac y activa Ajustes › Privacidad y seguridad › Modo de desarrollador.
7. Elige el iPhone arriba, en la barra de Xcode, y pulsa ▶. La primera vez hay que confiar en el certificado, en Ajustes › General › VPN y gestión de dispositivos.

Con una cuenta gratuita, [Apple limita](https://developer.apple.com/support/compare-memberships) la firma a 7 días: después hay que volver a pulsar ▶. También limita a 3 los dispositivos y a 3 las aplicaciones en cada uno. Con el programa de desarrolladores, de pago, dura alrededor de un año.

## TestFlight y App Store

Las dos exigen el programa de desarrolladores de Apple, dar de alta la aplicación en App Store Connect y subirla desde Xcode (Product › Archive).

| | TestFlight | App Store |
|---|---|---|
| A quién llega | [100 personas del equipo y 10.000 de fuera](https://developer.apple.com/help/app-store-connect/test-a-beta-version/testflight-overview) | A cualquiera |
| Revisión de Apple | Solo para los de fuera | Siempre |
| Duración | 90 días cada versión | Sin límite |

Antes de subirla faltan:

- **El SDK de iOS 26 o posterior**, que Apple [exige desde el 28 de abril de 2026](https://developer.apple.com/news/upcoming-requirements/?id=02032026a).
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
| Paneles que suben desde abajo | Igual en el iPhone; en el iPad, globos junto al botón |
| Botón o gesto de atrás | Gesto desde el borde izquierdo, botón de la barra y Esc |
| Tiradores de selección de Android | Los de iOS, con lupa a partir de iOS 17 |
| El menú de selección ofrece las aplicaciones instaladas | «Consultar», el diccionario del sistema |
| — | Tocar la barra de estado lleva al principio |
| — | Apple Pencil: dibuja al apoyarlo; el doble toque cambia a la goma |
| — | Soltar un PDF en la ventana lo abre |
| — | Varias ventanas en el iPad, y menús con los atajos de `ATAJOS.md` |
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
- La presentación a pantalla completa, los atajos de una sola letra y ⌘8, que están en macOS.
- Una extensión propia para el menú de compartir. Desde otra aplicación se usa «Abrir en KriptaView».

## Cómo se prueba

`-DKV_GUION=ON` añade `ios/pruebas/guion.m`, que maneja la aplicación con un guion y guarda capturas. Nunca va en lo que se distribuye. `ios/pruebas/logica.m` prueba sin pantalla los recientes, los formularios, las notas, la búsqueda, el desplazamiento y el guardado, incluidos los fallos que pueden dejar un fichero a medias: disco lleno, sin permiso, cambiado por otro, documento que no se puede escribir y corte a mitad.
