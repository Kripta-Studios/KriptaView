# KriptaView

[Español](README.md)

A light PDF reader for **macOS**, **Android** and **Linux**, by Kripta Studios. It renders with the [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF) engine.

> Under development: there is no release yet.

![KriptaView on Linux: outline and thumbnails next to the page](docs/capturas/linux-lectura.png)

## Goals

- Open instantly and scroll without stutter: drawing always happens in the background, and the interface never waits for the engine.
- Stay small: one C11 core shared by the three platforms, with a thin native interface on each (AppKit, Android views, GTK 3).
- Do what a good reader does, quietly: thumbnails, outline, search, selection and copy, links, page modes, dark and sepia themes, and standard shortcuts and gestures.

## What works today

Search with every match highlighted, ignoring accents and case · selection and copy that respect columns and paragraphs · outline, thumbnails, links, notes and page labels · continuous, single-page and two-page layouts · fit to width, to page, or to a column with a double tap · rotation · light, sepia and dark · password-protected PDFs, which stay protected when saved · automatic reload when the file changes on disk (macOS) · printing · recent files.

On Android and Linux you can highlight, underline, strike out, comment, type and draw by hand, with undo and redo. Annotations are saved inside the PDF itself, leaving what was already there untouched, and show up in any other reader. On Linux you can also place images and hand-drawn signatures, move what you have added, and extract, reorder, repeat, remove or rotate pages, or add those of other PDFs, into a new copy. The original stays as it was. Layers can be switched on and off and attached files taken out.

Forms can be filled in and saved on all three platforms. Amounts, percentages and dates take the format each field asks for, and totals from the usual Acrobat functions are worked out without running any JavaScript. PDF files with a damaged cross-reference table open too. The Android app asks for no permissions, and no platform connects to the network.

## Build

```sh
git clone --recurse-submodules https://github.com/Kripta-Studios/KriptaView
cd KriptaView
```

| Platform | You need | Commands | Result |
|---|---|---|---|
| macOS | Xcode command line tools, CMake | `cmake -B build && cmake --build build --parallel` | `build/mac/KriptaView.app` |
| Linux | CMake, `libgtk-3-dev`, `pkg-config`, `libglib2.0-dev-bin` | `cmake -B build && cmake --build build --parallel` | `build/linux/kriptaview` |
| Android | SDK with NDK, JDK 17 or later, CMake and Ninja; no Gradle | `ANDROID_HOME=… JAVA_HOME=… android/compilar.sh` | `android/build/KriptaView.apk` |

Core tests: `ctest --test-dir build`. Android tests, without a phone: `android/compilar.sh pruebas`.

## Layout

| Folder | Contents |
|---|---|
| `motor/` | KriptaPDF, as a submodule pinned to a tag |
| `nucleo/` | the core: document, text, links, layout, tiles and cache (`include/kv.h`) |
| `mac/`, `android/`, `linux/` | the interface for each platform |
| `docs/` | [architecture](docs/ARQUITECTURA.md), [shortcuts](docs/ATAJOS.md) and performance on [Linux](docs/RENDIMIENTO_LINUX.md) and [macOS](docs/RENDIMIENTO_MAC.md) (in Spanish) |

## License

**AGPL-3.0-only** ([LICENSE](LICENSE)). KriptaPDF, derived from [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) by no0bie, is AGPL-3.0-only and KriptaView links it into the same program, so the whole is a derivative work under the same license. Credits are in [NOTICE](NOTICE).
