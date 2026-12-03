# Development

How to build Ludonimbus for Switch, run its tests and look at its screens on a computer. How the Switch, the PC and the cloud talk is in [docs/nx-protocol.md](https://github.com/Shupian0510/Ludonimbus/blob/main/docs/nx-protocol.md) in the main repository; the PC's side is in its `crates/core/src/nxlan.rs` and `consoles.rs`.

## Layout

| Path | |
|---|---|
| `source/core/` | The shared part, plain C++17: the protocol with the PC, the three clouds (WebDAV, S3, Google Drive), the sync engine, zip, sealing. Builds for the Switch and for Linux. |
| `source/switch/` | The app: borealis screens (`ui/`), save data (`switch_store.cpp`), the console's key (`device_key.cpp`). |
| `source/preview/` | Made-up state for looking at the screens on a computer (never in the .nro). |
| `resources/` | Texts (`i18n/en-US`, `i18n/zh-Hans`), the logo, certificates. Every text is in both languages. |
| `library/borealis` | The UI library (submodule). |
| `tests/host/` | The shared part built for Linux: unit tests, and a test that plays two Switches against a running PC. |

## Build the .nro

[devkitPro](https://devkitpro.org/) with `switch-dev`, `switch-cmake`, `switch-mbedtls`, `switch-curl`, `switch-jansson`, `switch-zlib`, `switch-glfw` and `switch-mesa` (all in the `devkitpro/devkita64` Docker image), and the borealis submodule:

```bash
git submodule update --init library/borealis
cmake -B build -DPLATFORM_SWITCH=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --target ludonimbus.nro
```

CI builds it in that image for every push and pull request and keeps it as the `ludonimbus-nro` artifact.

## Tests

`tests/host/` builds the shared part for Linux with `make` (needs `libmbedtls-dev` 2.28 as on the Switch, `libjansson-dev`, `zlib1g-dev`):

- `./unit_test <work dir>` needs nothing else: S3 signatures against AWS's examples, the three clouds against a stand-in for HTTP, a Switch without its PC (inbox, outbox, taking the game's other versions), the connection choice, discovery. CI runs it.
- `./host_test <pc address> <pairing code> <work dir>` plays two Switches against a running PC (with `NX_CODE_FILE` and `NX_CTL` from the PC side; see `tests/host/main.cpp`).

Saving into a Switch save (`switch_store.cpp`) only runs on the console: check it there.

## Look at the screens

On a Linux computer (or WSL) with SDL2:

```bash
cmake -B build-preview -DPLATFORM_DESKTOP=ON -DUSE_SDL2=ON -DUSE_SYSTEM_SDL2=ON
cmake --build build-preview --target ludonimbus_preview
cd build-preview && ./ludonimbus_preview
```

Pick what it shows with environment variables (see `source/preview/app_preview.cpp` and `source/switch/main.cpp`):

| Variable | Values |
|---|---|
| `LN_PREVIEW` | `pc`, `direct`, `offline`, `unpaired`, `pair` |
| `LN_SCREEN` | `list`, `game`, `take`, `settings`, `about`, `busy`, `confirm`, `pair` |
| `LN_LOCALE` | `zh-Hans`, `en-US` |
| `LN_ROW` | which game `game` and `take` open |
| `LN_LINK` | `auto`, `pc`, `cloud` (Settings → Sync through) |
| `LN_UPDATE` | `latest`, `found`, `failed` (About → Update) |

For Chinese, put a Chinese font at `resources/font/font.ttf` next to the preview. Without a display, run it under `Xvfb` and grab the screen with `ffmpeg -f x11grab`.

## Pull requests

Into `dev`; `main` is what is released. CI (`build`) builds the .nro and runs the unit tests. Keep both languages' texts and both READMEs in step.

## Releases

A release is a tag `vX.Y.Z` on `main` (the version is set in `CMakeLists.txt`) with the `ludonimbus.nro` CI built from that commit attached, its SHA-256 and notes in Chinese and English.

Installed apps from 0.4.0 on update themselves from it (`source/core/update.cpp`, `source/switch/updater.cpp`): they ask GitHub for the **latest** release and take the asset named exactly `ludonimbus.nro`, checked against the `digest` GitHub gives for it. So publish the release only with that asset attached (draft first), mark it as latest, and don't replace the asset afterwards. A pre-release is never offered. To try an update on a console, build the same commit with a lower version and open it after the release is out.
