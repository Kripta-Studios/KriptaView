# KriptaView en Linux

Los dos paquetes para x86-64 contienen el mismo lector, el lanzador de escritorio, el icono, la [guía de atajos](../docs/ATAJOS.md) y las licencias. Se enlazan con las bibliotecas de la distribución. Se prueban en Ubuntu 24.04 con GTK 3.24.

## Probarlo sin instalar

Extrae el archivo en una carpeta nueva. Puedes abrir varios PDF a la vez.

```sh
mkdir -p prueba-kriptaview
tar -xzf KriptaView-linux-x86_64.tar.gz -C prueba-kriptaview
prueba-kriptaview/usr/bin/kriptaview --version
prueba-kriptaview/usr/bin/kriptaview "mi documento.pdf"
```

Para integrarlo en el escritorio, abre `KriptaView-linux-x86_64.deb` con el instalador de aplicaciones. Comprueba qué dependencias propone antes de instalar. Si la distribución usa otros nombres o versiones de las bibliotecas, puedes compilar el lector en tu equipo.

## Compilar e instalar para tu usuario

En Ubuntu necesitas un compilador C11, CMake 3.22 o posterior, `pkg-config`, `libgtk-3-dev`, `libglib2.0-dev-bin` y `zlib1g-dev`. Ejecuta estas órdenes desde la raíz del [repositorio con su submódulo](../README.md).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKV_NATIVO=OFF
cmake --build build --parallel 2 --target kriptaview_gtk
build/linux/kriptaview --version
cmake --install build --prefix "$HOME/.local" --strip
```

El ejecutable queda en `~/.local/bin/kriptaview`. El lanzador necesita que `~/.local/bin` esté en el `PATH` de la sesión gráfica. Para usarlo antes de instalar basta con ejecutar `build/linux/kriptaview`.

## Generar los paquetes

En Debian o Ubuntu añade `dpkg-dev`, `file`, `gzip` y Bash. Compila en la arquitectura de destino y usa `KV_NATIVO=OFF` para que el ejecutable pueda usarse también en otras CPU de la misma arquitectura.

```sh
export SOURCE_DATE_EPOCH="$(git log -1 --format=%ct)"
bash linux/empaquetar.sh build
```

El resultado aparece en `build/paquetes/`. Puedes indicar otra carpeta como segundo argumento. CPack calcula las dependencias con `dpkg-shlibdeps`. El archivo comprimido se obtiene directamente del árbol de ficheros del paquete Debian. El script muestra las sumas SHA-256 de ambos ficheros. La fecha fija permite repetir el empaquetado con el mismo ejecutable y herramientas.

Consulta también [cómo medir el arranque, el desplazamiento, la pinza y el uso de memoria](../docs/RENDIMIENTO_LINUX.md).
