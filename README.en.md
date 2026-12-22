# KriptaView

[Español](README.md)

A light PDF reader for **macOS**, **Android** and **Linux**, by Kripta Studios. It renders with the [KriptaPDF](https://github.com/Kripta-Studios/KriptaPDF) engine.

> Under development: there is no release yet.

## Goals

- Open instantly and scroll without stutter: drawing always happens in the background, and the interface never waits for the engine.
- Stay small: one C11 core shared by the three platforms, with a thin native interface on each (AppKit, Android views, GTK 3).
- Do what a good reader does, quietly: thumbnails, outline, search, selection and copy, links, page modes, dark and sepia themes, and standard shortcuts and gestures.

## Build

```sh
git clone --recurse-submodules https://github.com/Kripta-Studios/KriptaView
cd KriptaView
cmake -B build && cmake --build build --parallel
ctest --test-dir build
```

## Layout

| Folder | Contents |
|---|---|
| `motor/` | KriptaPDF, as a submodule pinned to a tag |
| `nucleo/` | the core: document, text, links, layout, tiles and cache (`include/kv.h`) |
| `mac/`, `android/`, `linux/` | the interface for each platform |
| `docs/` | [architecture](docs/ARQUITECTURA.md) and [shortcuts](docs/ATAJOS.md) (in Spanish) |

## License

**AGPL-3.0-only** ([LICENSE](LICENSE)). KriptaPDF, derived from [kret-pdf-engine](https://github.com/no0bie/kret-pdf-engine) by no0bie, is AGPL-3.0-only and KriptaView links it into the same program, so the whole is a derivative work under the same license. Credits are in [NOTICE](NOTICE).
