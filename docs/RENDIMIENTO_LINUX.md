# Rendimiento de KriptaView en Linux

## Cómo repetir la medida

Con el submódulo del motor ya descargado, usa las dependencias de [compilación en Linux](../README.md), Python 3 y un enlazador que admita `--wrap`. La opción `--sway` necesita también Sway y `dbus-run-session`. Abre un escritorio Wayland privado con una salida virtual de 1280 × 900 y renderizado por software con Pixman. Sin esa opción, el lector se abre en el escritorio actual. Mantén su ventana visible durante la prueba.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DKV_NATIVO=OFF -DKV_PRUEBAS=ON
cmake --build build --parallel 2 --target kriptaview_gtk kv_medicion
python3 linux/herramientas/medir.py build/linux/kv_medicion --sway --salida medidas
```

[El lanzador](../linux/herramientas/medir.py) crea un perfil temporal y un [atlas de veinte páginas](../linux/herramientas/atlas.py), alterna texto, curvas e imágenes y gira el papel cada tres páginas. En la primera hay enlaces, un comentario y dos campos de formulario. Ejecuta siete procesos seguidos y conserva sus resultados en la carpeta nueva `medidas`. Muestra medianas, mínimos y máximos. Puedes añadir `--pdf ejemplo.pdf` para usar un documento propio y cambiar `--repeticiones`, `--velocidad` y `--segundos`. Usa un PDF con suficientes páginas para que el desplazamiento no llegue al final.

El objetivo [kv_medicion](../linux/herramientas/medicion.c) lleva los mismos objetos de la interfaz y del núcleo que el lector. Cambia la función de entrada y observa las piezas que el planificador devuelve al lienzo. Se compila solo al pedirlo y queda fuera de la instalación.

## Qué miden los números

- **Arranque.** `primera_pieza_ms` empieza en `nueva_aplicacion`, antes de inicializar GTK. `apertura_ms` empieza al pedir el archivo. Ambas terminan cuando Cairo ha dibujado por primera vez con al menos una pieza del PDF. El proceso ya está cargado en memoria. Se deja al sistema operativo gestionar sus cachés.
- **Desplazamiento.** Tras ajustar el ancho, el banco espera 900 ms. Durante cuatro segundos desplaza la vista dos alturas de ventana por segundo.
- **Zoom.** Vuelve a la primera página y espera 600 ms. Durante otros cuatro segundos simula una pinza entre 0,72× y 2,66× con un periodo de 2,4 s. El centro está al 50 % del ancho y el 47 % del alto. Se conservan las texturas disponibles durante el gesto.
- **Fotogramas.** Cada entrega después de pintar en `GdkFrameClock` cuenta una vez si pasó por el lienzo. Los fps incluyen todo el tiempo de la fase, también los extremos sin entregas. `cuadro_p95_ms` mide desde el inicio del ciclo de GTK hasta después de pintar. `plan_p95_ms` corresponde solo a la llamada a `kv_teselas_fotograma` en la interfaz. El trabajo de rasterización en segundo plano queda fuera de esa llamada. Estos tiempos pertenecen a GTK y Cairo. La salida virtual no permite medir cuándo se iluminan los píxeles de un monitor.
- **Cobertura.** Se calcula la unión en píxeles de las piezas y se recorta al papel visible. Márgenes y huecos entre hojas quedan fuera. El área sin pintar y la que usa la resolución final se suman por fotograma y se dividen por la suma del área de papel. `observador_p95_ms` mide el coste de hacer estas cuentas, incluido en el tiempo del ciclo.
- **Recuperación.** Al soltar la pinza se actualiza la vista una vez y se retira la animación. `nitidez_ms` termina en la primera entrega con el 100 % del papel cubierto por piezas a resolución final. Si tarda más de cinco segundos, la prueba falla.
- **Memoria.** `rss_pico_kib` es el máximo residente del proceso hasta ese instante, en KiB, según `getrusage`. Incluye GTK, el motor y la instrumentación.

## Resultado con The Fellowship of the Ring

Desde la 2.0.0 son otros el motor y la interfaz, y estas medidas no se han repetido. Las cifras que siguen son de versiones anteriores. La memoria al cerrar documentos sí se midió en la [2.2](versiones/2.2.0.md#memoria).

KriptaView `9bfa2b6` con KriptaPDF `The_Fellowship_of_the_Ring` (`8a7b71b`). Se usó Ubuntu 24.04.4 en WSL2 x86-64, Linux 6.6.87.2, un AMD Ryzen 9 9955HX con 32 procesadores lógicos, GCC 13.3, GTK 3.24.41, Cairo 1.18 y Sway 1.9. El lienzo midió 1280 × 847 píxeles a escala 1. El ejecutable de escritorio ocupó 5.467.096 bytes y quedó en 5.339.608 tras quitar los símbolos. Las bibliotecas compartidas del sistema se cuentan aparte.

La tabla resume las siete ejecuciones del comando anterior. Para cada p95 se calcula el percentil dentro de cada proceso y luego se toma la mediana de esos siete valores.

| Medida | Mediana | Mínimo | Máximo |
|---|---:|---:|---:|
| Primera pieza desde el inicio de la aplicación | 116,8 ms | 110,4 ms | 126,6 ms |
| Primera pieza desde la petición de abrir | 46,8 ms | 45,1 ms | 49,7 ms |
| Desplazamiento | 59,55 fps | 59,46 fps | 59,79 fps |
| Zoom | 59,52 fps | 59,28 fps | 59,65 fps |
| p95 del ciclo de GTK durante el desplazamiento | 4,190 ms | 4,000 ms | 5,209 ms |
| p95 del ciclo de GTK durante el zoom | 7,473 ms | 7,316 ms | 7,693 ms |
| p95 del planificador durante el desplazamiento | 0,011 ms | 0,009 ms | 0,022 ms |
| p95 del planificador durante el zoom | 0,012 ms | 0,010 ms | 0,013 ms |
| Recuperación de nitidez después del zoom | 21,5 ms | 20,8 ms | 22,5 ms |
| Memoria máxima hasta la primera pieza | 74.456 KiB | 73.952 KiB | 74.752 KiB |
| Memoria máxima hasta recuperar la nitidez | 150.224 KiB | 149.184 KiB | 151.296 KiB |

Los 1.672 fotogramas de desplazamiento cubrieron a resolución final el 100 % del papel visible. Tampoco hubo huecos en los 1.670 fotogramas de zoom. Durante la pinza se reutilizaron texturas a otra escala y la mediana de superficie a resolución final fue del 0 %. Las siete veces se recuperó la nitidez completa en dos entregas después de soltar.

La carga de la máquina y las funciones de la aplicación cambiaron entre esta serie y la anterior. Para atribuir una diferencia a un componente hay que alternar los dos ejecutables bajo la misma carga y variar solo ese componente.

## Referencia anterior con KriptaPDF v1.0.0

Ejecutables de KriptaView `5fcde03`, KriptaPDF `v1.0.0` (`c537ff4`). Ubuntu 24.04.4 en WSL2 x86-64, Linux 6.6.87.2, AMD Ryzen 9 9955HX con 32 procesadores lógicos, GCC 13.3, GTK 3.24.41, Cairo 1.18 y Sway 1.9. El escritorio virtual dio un lienzo de 1280 × 847 píxeles a escala 1. El archivo generado ocupó 234.418 bytes. El ejecutable del lector ocupó 2.042.160 bytes y, tras quitar los símbolos con `strip`, 1.964.504 bytes. Las bibliotecas compartidas del sistema se cuentan aparte.

La tabla recoge las siete ejecuciones del comando anterior. Para el p95 se calculó primero el percentil en cada proceso y después la mediana de esos siete valores.

| Medida | Mediana | Mínimo | Máximo |
|---|---:|---:|---:|
| Primera pieza desde el inicio de la aplicación | 156,5 ms | 135,4 ms | 260,0 ms |
| Primera pieza desde la petición de abrir | 58,6 ms | 53,3 ms | 85,8 ms |
| Desplazamiento | 57,86 fps | 57,50 fps | 58,77 fps |
| Zoom | 57,90 fps | 56,78 fps | 58,69 fps |
| p95 del ciclo de GTK durante el desplazamiento | 8,408 ms | 5,312 ms | 10,467 ms |
| p95 del ciclo de GTK durante el zoom | 13,703 ms | 9,598 ms | 16,343 ms |
| p95 del planificador durante el desplazamiento | 0,015 ms | 0,012 ms | 0,051 ms |
| p95 del planificador durante el zoom | 0,013 ms | 0,012 ms | 0,020 ms |
| Recuperación de nitidez después del zoom | 22,9 ms | 22,4 ms | 68,3 ms |
| Memoria máxima hasta la primera pieza | 62.884 KiB | 62.560 KiB | 63.116 KiB |
| Memoria máxima hasta recuperar la nitidez | 148.584 KiB | 145.016 KiB | 152.152 KiB |

Los 1.631 fotogramas de desplazamiento y los 1.624 de zoom cubrieron todo el papel visible. Durante el desplazamiento el 100 % del área se dibujó a resolución final. Durante el zoom la mediana fue del 0 %, porque se estiraron las texturas disponibles. Al terminar el gesto hicieron falta de dos a cuatro entregas para recuperar la nitidez.

La carga de la máquina influye mucho. En otra tanda de siete procesos con los mismos ejecutables y el mismo atlas, también sin huecos, las medianas fueron 260,7 ms hasta la primera pieza, 55,20 fps al desplazar, 49,51 fps al ampliar y 55,3 ms para recuperar la nitidez. Para comparar cambios conviene alternar las versiones en una misma sesión y registrar dimensiones, escala y carga.

## Comprobar el ajuste de ancho

En un escritorio donde la aplicación pueda cambiar el tamaño de la ventana, se puede comprobar que la aparición de la barra de desplazamiento no cambie la escala al cruzar el umbral en que cabe una página A4.

```sh
python3 linux/herramientas/atlas.py a4.pdf --a4 --paginas 1
build/linux/kv_medicion a4.pdf barra
```

Con Xvfb y un lienzo de 700 píxeles de ancho, a alturas de 957, 963, 967, 971 y 976 píxeles se mantuvieron el ancho y la escala del 84,20 %. A 992 píxeles de alto la barra ya se ocultaba.
