# KriptaView

[English](README.en.md)

Lector de PDF ligero para **macOS**, **Android** y **Linux**, de Kripta Studios. Usa el motor [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF).

> En desarrollo: todavía no hay una versión publicada.

## Qué busca

- Abrir al instante y desplazarse sin tirones: el dibujo va siempre en segundo plano y la interfaz no espera nunca al motor.
- Pesar poco: un núcleo en C11 común a las tres plataformas y una capa fina de interfaz nativa en cada una (AppKit, vistas de Android, GTK 3).
- Lo que se espera de un lector, sin ruido: miniaturas, índice, búsqueda, selección y copia, enlaces, modos de página, oscuro y sepia, y atajos de teclado y gestos estándar.

## Compilar

```sh
git clone --recurse-submodules https://github.com/Kripta-Studios/KriptaView
cd KriptaView
cmake -B build && cmake --build build --parallel
ctest --test-dir build
```

## Organización

| Carpeta | Contenido |
|---|---|
| `motor/` | KriptaPDF, como submódulo fijado a una etiqueta |
| `nucleo/` | documento, texto, enlaces, disposición, teselas y caché (`include/kv.h`) |
| `mac/`, `android/`, `linux/` | la interfaz de cada plataforma |
| `docs/` | [arquitectura](docs/ARQUITECTURA.md) y [atajos](docs/ATAJOS.md) |

## Licencia

**AGPL-3.0-only** ([LICENSE](LICENSE)). El motor KriptaPDF, derivado de [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) de no0bie, se distribuye bajo AGPL-3.0-only y KriptaView lo enlaza en el mismo programa, así que el conjunto es una obra derivada y lleva la misma licencia. Créditos en [NOTICE](NOTICE).
