# KriptaView en Linux

Los paquetes contienen el mismo lector, las fuentes de sustitución, el lanzador de escritorio, el icono, la [guía de atajos](../docs/ATAJOS.md) y las licencias. Se enlazan con las bibliotecas de la distribución. Se prueban en Ubuntu 24.04 con GTK 3.24. Para ver todos los símbolos en Ubuntu instala `adwaita-icon-theme` y `librsvg2-common`. El paquete Debian ya los pide. Los iconos principales los dibuja el propio lector. En los demás, si faltan, se usan flechas y rótulos breves.

La interfaz sale en español o en inglés, según el idioma del escritorio.

## Probarlo sin instalar

Extrae el archivo en una carpeta nueva. Puedes abrir varios PDF a la vez.

```sh
mkdir -p prueba-kriptaview
tar -xzf KriptaView-linux-x86_64.tar.gz -C prueba-kriptaview
prueba-kriptaview/usr/bin/kriptaview --version
prueba-kriptaview/usr/bin/kriptaview "mi documento.pdf"
```

Para integrarlo en el escritorio, abre `KriptaView-linux-x86_64.deb` con el instalador de aplicaciones. Comprueba qué dependencias propone antes de instalar. Si la distribución usa otros nombres o versiones de las bibliotecas, puedes compilar el lector en tu equipo.

## Qué hay en esta carpeta

| Carpeta o fichero | Contenido |
|---|---|
| `fuente/` | la aplicación |
| `recursos/` | el lanzador, los recursos de GTK y el aviso de licencia del paquete |
| `pruebas/` | las pruebas de la ventana |
| `herramientas/` | la medida de rendimiento y los programas que hacen las capturas |
| `pantalla.sh` | abre un programa en una pantalla virtual con carpetas propias |
| `empaquetar.sh` | hace el `.deb` y el `.tar.gz` |

## Compilar e instalar para tu usuario

En Ubuntu necesitas un compilador C11, CMake 3.22 o posterior, `pkg-config`, `libgtk-3-dev`, `libglib2.0-dev-bin` y `zlib1g-dev`. Ejecuta estas órdenes desde la raíz del [repositorio con su submódulo](../README.md).

Para que el lector pueda comprobar la cadena de certificados con las autoridades locales añade `libssl-dev` (OpenSSL 3 o posterior) antes de configurar. En ejecución busca la biblioteca de esa misma versión principal solo cuando consultas una firma. Si falta, podrás seguir viendo la información de la firma y se indicará que la autoridad está sin comprobar. Puedes excluir esta función con `-DKV_CONFIANZA_LOCAL=OFF`.

Con **F12** puedes consultar las [firmas digitales y los sellos de tiempo](../docs/ATAJOS.md#firmas-digitales-en-linux). El resultado de la comprobación del contenido y la confianza local en el certificado se muestran por separado. El lector conserva las versiones anteriores en ventanas independientes mientras las examinas. Si una firma cubre una versión anterior, **Comparar páginas** muestra los cambios visibles y permite ampliar la zona que cambió.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKV_NATIVO=OFF
cmake --build build --parallel 2 --target kriptaview_gtk
build/linux/kriptaview --version
cmake --install build --prefix "$HOME/.local" --strip
```

El ejecutable queda en `~/.local/bin/kriptaview`. El lanzador necesita que `~/.local/bin` esté en el `PATH` de la sesión gráfica. Para usarlo antes de instalar basta con ejecutar `build/linux/kriptaview`.

## Probar el lector con un ejemplo

Abre el [Atlas de mareas](../docs/muestras/mareas.pdf). Este cuaderno ficticio contiene ocho páginas con ilustraciones, un gráfico, enlaces internos y cinco campos de formulario. Prueba a abrir la ficha del final desde el índice y rellenar el lugar. Para combinar la ficha con otro documento, pulsa **Ctrl+Mayús+O**, elige **Añadir PDF** y mueve las páginas nuevas a la posición que quieras. **Intervalos** permite seleccionar páginas de cada PDF en el orden que indiques. Al guardar la copia, el original se mantiene abierto. La [guía del organizador](../docs/ATAJOS.md#organizar-páginas-en-linux) explica qué ocurre con las firmas digitales, las propiedades y los formularios.

![Organizador con una página girada, la vista previa y el botón Añadir PDF](../docs/capturas/linux-organizar.png)

En **Ajustes de lectura**, en la barra de abajo, puedes cambiar dos cosas por separado.

- **Aspecto** aplica el tema del sistema o elige controles claros u oscuros para todas las ventanas. El alto contraste del escritorio tiene prioridad. También está en la pantalla de inicio.
- **Colores de la página** conserva de entrada los colores del PDF. La tecla **i** recorre original, sepia, gris e invertido sobre fondo negro. Con **Otro** eliges el fondo con tres barras: tono, saturación y brillo. El lector ajusta la tinta para que contraste. Al invertir la luminosidad mantiene el tono de los colores y también cambia las fotos.

El papel se aplica a la ventana activa y sus miniaturas. Las demás ventanas mantienen su papel. El lector recuerda ambos ajustes al cerrar y usa el último papel elegido en los documentos que abras después. Estos cambios de vista no alteran las copias guardadas, la impresión ni el texto que copias.

![La interfaz oscura muestra el PDF en sus colores originales junto a los dos ajustes](../docs/capturas/linux-color.png)

![Lectura en modo oscuro con miniaturas y un gráfico de las mareas](../docs/capturas/linux-oscuro.png)

## Pruebas y capturas

En Ubuntu añade `xvfb`, `xauth` y `dbus-daemon`. CTest abre la aplicación en una pantalla virtual con su propio directorio temporal y comprueba, entre otros casos, la búsqueda, los formularios, la impresión y el cierre. Si falta el entorno gráfico de prueba, el ensayo falla e indica qué instalar.

```sh
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --no-tests=error
```

Para reproducir las ilustraciones de la guía usa una carpeta de salida nueva o vacía. El guion abre el cuaderno de ejemplo en otra pantalla virtual.

```sh
cmake --build build --parallel 2 --target kv_capturas
bash linux/pantalla.sh build/linux/kv_capturas capturas
```

`kv_pantallas` recorre de la misma forma todas las pantallas, desde el inicio vacío hasta la de error, y guarda una imagen de cada una. Admite `claro` u `oscuro` y el tamaño de la ventana. `GTK_THEME=HighContrast` y `GDK_DPI_SCALE=1.5` sirven para revisar el alto contraste y la letra grande.

```sh
cmake --build build --parallel 2 --target kv_pantallas
bash linux/pantalla.sh build/linux/kv_pantallas pantallas oscuro 1100 780
```

El lector y las pruebas usan el PDF incluido. Solo para regenerar el cuaderno se necesita Python con ReportLab. El original se generó con ReportLab 4.5.0 y `python3 docs/muestras/mareas.py`.

## Generar los paquetes

En Debian o Ubuntu añade `dpkg-dev`, `file`, `gzip` y Bash. Compila en la arquitectura de destino y usa `KV_NATIVO=OFF` para que el ejecutable pueda usarse también en otras CPU de la misma arquitectura.

```sh
export SOURCE_DATE_EPOCH="$(git log -1 --format=%ct)"
bash linux/empaquetar.sh build
```

El resultado aparece en `build/paquetes/`. Puedes indicar otra carpeta como segundo argumento. CPack añade las dependencias detectadas por `dpkg-shlibdeps` al tema de iconos y al cargador de SVG. El archivo comprimido se obtiene directamente del árbol de ficheros del paquete Debian. El script muestra las sumas SHA-256 de ambos ficheros. La fecha fija permite repetir el empaquetado con el mismo ejecutable y herramientas.

Consulta también [cómo medir el arranque, el desplazamiento, la pinza y el uso de memoria](../docs/RENDIMIENTO_LINUX.md).
