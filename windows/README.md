# KriptaView en Windows

Para Windows 10 y 11 de 64 bits (x86-64). Es un solo programa, sin nada más que instalar: no usa .NET ni las bibliotecas de Visual C++.

![Lectura con el panel de páginas en Windows](../docs/capturas/windows-lectura.png)

## Abrirlo la primera vez

KriptaView no lleva firma de editor, que es de pago. Al abrir lo descargado, Windows puede decir que «protegió su PC»: pulsa **Más información** y **Ejecutar de todas formas**. Antes puedes comparar el fichero con las sumas publicadas en `SHA256SUMS`:

```powershell
Get-FileHash .\KriptaView-windows-x86_64-instalador.exe
```

## Instalador o carpeta

- **`KriptaView-windows-x86_64-instalador.exe`** instala solo para tu cuenta, en `%LOCALAPPDATA%\Programs\KriptaView`, y no pide permisos de administrador. Pone el acceso del menú Inicio y ofrece KriptaView en **Abrir con**. Para actualizar, abre el instalador nuevo; el programa puede estar en marcha. Se quita desde **Configuración, Aplicaciones, Aplicaciones instaladas**. Sin preguntas: `/S`; en otra carpeta: `/D=C:\mi carpeta`, y si esa carpeta ya tiene otras cosas, en una `KriptaView` dentro de ella.
- **`KriptaView-windows-x86_64.zip`** no instala nada. Los ajustes y los recientes se guardan en su carpeta `datos`; sin esa carpeta van a `%LOCALAPPDATA%\KriptaView`.

El instalador no cambia con qué se abren los PDF. Para usar siempre KriptaView, elígelo en **Configuración, Aplicaciones, Aplicaciones predeterminadas**.

## Usarlo

Es la misma aplicación que en Android, con ratón, teclado, panel de precisión y pantalla táctil. Los [atajos](../docs/ATAJOS.md) también se ven dentro, en **Más opciones, Atajos de teclado**. Para abrir un PDF: el botón **Abrir**, arrastrarlo a la ventana, el doble clic si lo has elegido como predeterminado, o la línea de órdenes:

```bat
KriptaView.exe "mi documento.pdf"
```

Cada documento va en su ventana y en su proceso.

**Guardar** escribe los cambios detrás del original y lo sustituye de una vez. Si algo falla (disco lleno, otro programa que lo tiene bloqueado, sin permiso), el original queda como estaba, los cambios siguen en la ventana y se puede guardar una copia en otro sitio.

Mientras un PDF está abierto, otros programas pueden leerlo, moverlo o borrarlo, pero algunos no podrán sustituirlo. Si lo vuelves a generar (con LaTeX, por ejemplo), cierra antes su ventana.

La cadena de certificados de una firma se comprueba con las autoridades que ya tiene Windows. No se conecta a la red ni mira si el certificado está revocado.

## Qué hay en esta carpeta

| Carpeta o fichero | Contenido |
|---|---|
| `fuente/` | la aplicación |
| `recursos/` | el icono, el manifiesto y los datos de versión |
| `instalador/` | el instalador y el programa que lo monta |
| `pruebas/` | los guiones de la ventana, el programa que los sigue y la prueba del instalador |
| `textos.py` | genera `letreros.inc` e `iconos.inc` desde `android/res`; con `--mirar` solo comprueba que están al día |
| `avisos.cmake` | reúne las licencias que van en el programa |

## Compilar

Hace falta GCC de [mingw-w64](https://www.mingw-w64.org) (con UCRT y `posix-seh`) y su zlib estática, CMake 3.22 y Ninja. No sirve el compilador de Visual Studio: el motor usa extensiones de GCC.

```sh
cmake -B build -G Ninja -DCMAKE_C_COMPILER=C:/mingw64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/mingw64/bin/g++.exe -DCMAKE_PREFIX_PATH=C:/mingw64/x86_64-w64-mingw32
cmake --build build
ctest --test-dir build --output-on-failure
cmake --build build --target paquetes
```

El programa queda en `build/windows/KriptaView.exe` y los paquetes, en `build/paquetes/`.

`build/windows/prueba_ventana.exe CARPETA < guión` maneja la ventana sin enseñarla, con los mismos mensajes que mandaría Windows, y guarda capturas de lo que dibuja ([las órdenes](pruebas/guion.cpp)). `windows/pruebas/instalador.ps1` instala, actualiza y desinstala en una carpeta de prueba, y comprueba que el registro queda igual.
