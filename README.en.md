# KriptaView

[Español](README.md)

A light PDF reader for **macOS**, **Windows**, **Linux**, **Android**, **iPhone** and **iPad**, and for the browser, by Kripta Studios. It renders with the [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF) engine.

> The current version is 2.4.1: [download it](https://github.com/Kripta-Studios/KriptaView/releases) or see [what is in it](docs/versiones/2.4.1.md) (in Spanish).

![KriptaView on Linux: outline and thumbnails next to the page](docs/capturas/linux-lectura.png)

## Goals

- Open instantly and scroll without stutter: drawing always happens in the background, and the interface never waits for the engine.
- Stay small: one C11 core shared by every platform, with a thin interface on each (AppKit, UIKit, Win32, Android views, GTK 3; on the web, HTML and JavaScript without libraries).
- Do what a good reader does, quietly: thumbnails, outline, search, selection and copy, links, page modes, light and dark appearance, and standard shortcuts and gestures.

## What works today

Open it without a document and you get your recent files, each with its cover, and each one picks up on the page where you left it. It is the same application on every platform, in English and Spanish, with the menus and shortcuts of each system.

Search with every match highlighted, ignoring accents and case · selection and copy that respect columns and paragraphs · outline, thumbnails, bookmarks, links, notes and page labels · continuous, single-page and two-page layouts · fit to width, to page, or to a column with a double tap · rotation · light or dark appearance and, separately, page colours: the original ones, sepia, grey, inverted or a background of your choice · password-protected PDFs, which stay protected when saved (on Android, those that ask for a password are read-only) · automatic reload when the file changes on disk (macOS) · printing.

You can highlight, underline, strike out, comment and draw by hand, with undo and redo. Annotations are saved inside the PDF itself, leaving what was already there untouched, and show up in other readers. Layers can be switched on and off, and attached files saved separately.

**Save** writes to the same file, and replaces it only once the new one is complete: if anything fails, the original stays as it was and you are offered to save a copy. If the PDF is signed, it asks first.

On Linux and on the web you can also type on the page, place images and hand-drawn signatures, move what you have added, and extract, reorder, repeat, remove or rotate pages, or add those of other PDFs, into a new copy. The original stays as it was. When a page with form fields is repeated, each field is still a single field, and signatures carry over as drawings.

Windows, Linux and the web also check **digital signatures**: whether the document has changed since it was signed, who signed it and, except on the web, whether their certificate leads to an authority your system trusts. The version that was signed can be saved separately on Windows, and opened and compared with the current one on Linux and on the web. The check is local: it does not tell whether a certificate has been revoked.

On the web, **PDFs never leave your computer**: the server only delivers the program, and documents are opened, edited and saved in the browser. It can be installed and works offline. From the source it can also be built as an [extension for Chrome, Edge and Firefox](web/README.md) (in Spanish); it is not in their stores.

Forms can be filled in and saved on every platform. Amounts, percentages and dates take the format each field asks for, and totals from the usual Acrobat functions are worked out when saving (on Linux, also as each change is applied) without running any JavaScript. When a field or a text note comes without its own appearance, it is drawn with Latin, Greek or Cyrillic letters, and with the system fonts for Chinese, Japanese and Korean; other scripts, such as Arabic, may be missing: a note shows an empty box for each missing letter and a field shows no value, except in the Linux and Windows windows and when printing from Linux. PDFs in Chinese, Japanese or Korean that come without their fonts are drawn with the system ones or, on the web, with Noto, requested from the same server only when needed. PDF files with a damaged cross-reference table open too. The Android app asks for no permissions, and no platform connects to the network; the web application only talks to the server that delivers it.

## Install

Packages for each version are published under [Releases](https://github.com/Kripta-Studios/KriptaView/releases), with their SHA-256 sums in `SHA256SUMS`.

| System | File | How |
|---|---|---|
| macOS 12 or later, Apple Silicon | `KriptaView-macos-arm64.dmg` | drag KriptaView to Applications. It is not notarized by Apple: the first time, open it, dismiss the warning, then choose **Open Anyway** in System Settings → Privacy & Security |
| Windows 10 or 11, 64-bit (x86-64) | `KriptaView-windows-x86_64-instalador.exe` | installs for your account only, without administrator rights. It carries no publisher signature: the first time, Windows shows a warning, and you have to choose **More info** and then **Run anyway** |
| Windows, without installing | `KriptaView-windows-x86_64.zip` | unzip the folder and open `KriptaView.exe` |
| Android 10 or later, 64-bit (arm64) | `KriptaView.apk` | open it on the phone and allow installing from that app, or `adb install KriptaView.apk` |
| iPhone and iPad, iOS 16 or later | `KriptaView-ios.ipa` | it is unsigned and will not install as it is: you have to [sign it with an Apple account](docs/IOS.md#instalarla-en-tu-iphone) (in Spanish). Tested on simulators, not on a real iPhone |
| Ubuntu 24.04 or later, x86-64 or 64-bit ARM | `KriptaView-linux-x86_64.deb` or `KriptaView-linux-aarch64.deb` | `sudo apt install ./KriptaView-linux-x86_64.deb`, or the `aarch64` one |
| Other Linux, x86-64 or 64-bit ARM, with glibc 2.38 or later and GTK 3.24 | `KriptaView-linux-x86_64.tar.gz` or `KriptaView-linux-aarch64.tar.gz` | same `usr/` tree as the `.deb`; [how to use it](linux/README.md) (in Spanish) |
| Your own web server | `KriptaView-web.zip` | the web application, already built, with [the scripts that put it on a server running Caddy](web/despliegue/LEEME.md) (in Spanish) |

## Build

```sh
git clone --recurse-submodules https://github.com/Kripta-Studios/KriptaView
cd KriptaView
```

| Platform | You need | Commands | Result |
|---|---|---|---|
| macOS | Xcode command line tools, CMake | `cmake -B build && cmake --build build --parallel` | `build/mac/KriptaView.app` |
| Windows | [mingw-w64](https://www.mingw-w64.org) with GCC 14 or later and zlib, CMake and Ninja | [in its guide](windows/README.md#compilar) (in Spanish) | `build/windows/KriptaView.exe` |
| Linux | CMake, `libgtk-3-dev`, `pkg-config`, `libglib2.0-dev-bin`, `zlib1g-dev`; `libssl-dev` is optional, to check who vouches for a signature | `cmake -B build && cmake --build build --parallel` | `build/linux/kriptaview` |
| Android | SDK with NDK, JDK 17 or later, CMake and Ninja; no Gradle | `ANDROID_HOME=… JAVA_HOME=… android/compilar.sh` | `android/build/KriptaView.apk` |
| iPhone and iPad | Xcode 26 or later, CMake, Ninja and Python 3 | `ios/compilar.sh dispositivo`; [more in its guide](docs/IOS.md) (in Spanish) | `ios/build/iphoneos/ipa/KriptaView-ios.ipa` |
| Web | [Emscripten](https://emscripten.org) 7.0.5, CMake and Node 22 or later | `web/despliegue/construir.sh`; [more in its guide](web/README.md) (in Spanish) | `dist/` |

Compiler warnings are errors. If a compiler newer than the ones in CI warns about something, `-DKV_ESTRICTO=OFF` lets it build.

## Tests

| What it tests | Command |
|---|---|
| The core and, on Windows and Linux, the application too | `ctest --test-dir build --output-on-failure` |
| The macOS application, driven by a script | the same, configuring with `-DKV_GUION=ON` |
| Android, without a phone: the part that does not depend on its views, with the bridge to the core | `android/compilar.sh pruebas` |
| iPhone and iPad: core and logic on a Mac, without Xcode; with it, also [on the simulator](docs/IOS.md#cómo-se-prueba) (in Spanish) | `ios/compilar.sh pruebas` |
| The web application, on Chromium, Firefox and WebKit, with [Playwright](web/README.md#pruebas) | `web/pruebas/todo.sh dist` |
| That the core depends on no interface, and no interface on another | `python3 .github/fronteras.py` |

On Linux the application tests need [a virtual display](linux/README.md#pruebas-y-capturas) (in Spanish).

## Layout

| Folder | Contents |
|---|---|
| `motor/` | KriptaPDF, as a submodule pinned to one version |
| `nucleo/` | what every platform shares: document, text, links, forms, signatures, layout, tiles and cache. Its API is in `nucleo/include/kv.h`, the code in `src/`, the tests in `tests/`, the programs that measure and generate tables in `herramientas/`, and the substitute fonts in `fuentes/` |
| `mac/` | the AppKit application: `fuente/` (source), `recursos/` (resources) and `pruebas/` (tests) |
| `windows/` | the Win32 application: `fuente/`, `recursos/`, `pruebas/` and `instalador/` (installer) |
| `linux/` | the GTK 3 application: `fuente/`, `recursos/`, `pruebas/`, and `herramientas/` to measure and take screenshots |
| `android/` | the Java application (`java/`), its bridge to the core (`jni/`), the texts and icons (`res/`, which Windows uses too) and `pruebas/` |
| `ios/` | the iPhone and iPad application in Objective-C (`fuente/`), its own texts and icons (`recursos/`), `herramientas/` and `pruebas/`; the other texts and icons come from `android/res/` |
| `web/` | the web application and the browser extensions, in JavaScript (`js/`), with the engine in WebAssembly (`motor/`, `vista/`), `pruebas/` and `despliegue/` (deployment) |
| `docs/` | [architecture](docs/ARQUITECTURA.md), [shortcuts](docs/ATAJOS.md), performance on [Linux](docs/RENDIMIENTO_LINUX.md) and [macOS](docs/RENDIMIENTO_MAC.md), release notes and a sample PDF (in Spanish) |

[CHANGELOG.md](CHANGELOG.md) sums up what changes in each version (in Spanish).

## Known limits

- Writing on the page, placing images, drawing signatures and organizing pages are only available on Linux and on the web. Digital signatures are checked on Windows, on Linux and on the web, which cannot tell whether the certificate leads to a trusted authority.
- The web application saves to the same file only on desktop Chrome and Edge; on Firefox and Safari it downloads a copy, because they do not allow writing to disk.
- It does not run the JavaScript in forms, only the usual Acrobat functions for formatting and adding up.
- It does not sign documents with a certificate, or tell whether the one behind a signature has been revoked.
- A field or note with no appearance of its own, in Arabic or any script other than Latin, Greek, Cyrillic, Chinese, Japanese or Korean, may not show in full.
- Chinese, Japanese and Korean letters that the PDF does not carry depend on the fonts installed; on Linux, it tells you when there are none.
- On Android, PDFs that ask for a password are read-only.
- The macOS application is not notarized and the Windows one has no publisher signature, so the system warns you the first time.

The [notes for each version](docs/versiones/) list what still fails and what has not been tested (in Spanish).

## License

**AGPL-3.0-only** ([LICENSE](LICENSE)). KriptaPDF, derived from [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) by no0bie, is AGPL-3.0-only and KriptaView links it into the same program, so the whole is a derivative work under the same license.

**Thanks.** To no0bie for kret-pdf-engine, which the engine comes from, and to the authors of Arimo, Tinos and Cousine, fontTools, zlib, and the Unicode and Adobe data in the program. Credits and licences are in [NOTICE](NOTICE), and those of the engine in [its own NOTICE](https://github.com/Kripta-Studios/KriptaPDF/blob/main/NOTICE).

**Names and logos.** The code is free under the AGPL-3.0: you may use, modify and redistribute it under that licence. The licence grants no rights in the names “Kripta Studios”, “KriptaPDF” and “KriptaView”, or in their logos and icons (AGPL-3.0, section 7(e)). Modified versions must use a different name and must not be presented as official. You may, and are welcome to, state that a project derives from or is compatible with KriptaPDF, and authorship notices must be kept. Third-party names and code belong to their authors.
