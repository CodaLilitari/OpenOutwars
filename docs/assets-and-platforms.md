# OpenOutwars Retail Asset Targeting & Platform Guide

OpenOutwars ships with **zero bundled retail game assets**. Every platform build — Windows, macOS, Linux, Android, and WebAssembly — targets the player's own legal copy of *Outwars* (1998 retail CD or GOG.com release) without modifying source media.

---

## 1. Supported Retail Asset Sources

| Source Kind | Examples | How OpenOutwars Uses It |
| --- | --- | --- |
| **Installed Folder** | `C:\GOG Games\Outwars`, `~/Games/Outwars`, retail CD install | Mounts read-only directly via `ow_vfs` (`--game-dir`), or copies cleanly via `--import-assets <src> --game-dir <dest>`. |
| **Retail CD Image (`.iso` / `.bin`)** | Standard 2048-byte `.iso`, raw 2352-byte Mode 1 / Mode 2 Form 1 `.bin` | **Zero-extraction direct mount** via pure-C11 ISO 9660 + Joliet (`ow_iso9660.c` -> `ow_vfs_mount_iso`), or clean extraction via `--import-assets`. |
| **`.zip` Archive** | Player-archived install (`Outwars.zip`, nested `Outwars/` folder supported) | Extracted via self-contained pure-C11 RFC 1951 DEFLATE + STORE + CRC-32 extractor (`ow_zip_extract.c`, zero external `zlib`/`unzip` dependency). Rejects `..` traversal, absolute paths, drive letters, symlinks, and `> 2 GiB` zip bombs. |
| **GOG Inno Setup Installer (`.exe`)** | `setup_outwars_1.0_(39823).exe` | Detected by `"Inno Setup Setup Data"` / `"Inno Setup Messages"` binary magic; unpacked safely via `innoextract` using argument-array process invocation (never shell `system()`), preserving `music/Track02..31.ogg` and auto-flattening `app/` when needed. |

### Quick CLI Examples

```bash
# 1. Mount an installed retail or GOG directory (read-only)
openoutwars --game-dir "/path/to/Outwars" --mission Mik01

# 2. Mount a retail Outwars CD ISO/BIN directly (zero bytes extracted!)
openoutwars --game-iso "/path/to/Outwars_CD1.iso" --mission Mik01

# 3. Import from a ZIP archive or GOG installer into the platform data dir
#    (also saves game_dir into persistent config.ini automatically)
openoutwars --import-assets "/path/to/setup_outwars_1.0_(39823).exe"
openoutwars --mission Mik01
```

If `innoextract` is not installed when importing a GOG `.exe`, OpenOutwars returns an actionable error pointing to `https://constexpr.org/innoextract/`, or you can point `OW_INNOEXTRACT_PATH` at an existing binary (e.g. `tools/innoextract-1.9/innoextract.exe` on Windows).

---

## 2. Persistent Configuration & Auto-Detection

OpenOutwars stores user settings and asset paths atomically in `config.ini`:

| Platform | Default Config Path | Default Imported Data Path |
| --- | --- | --- |
| **Windows** | `%APPDATA%\OpenOutwars\config.ini` | `%LOCALAPPDATA%\OpenOutwars\game` |
| **macOS** | `~/Library/Application Support/OpenOutwars/config.ini` | `~/Library/Application Support/OpenOutwars/game` |
| **Linux** | `$XDG_CONFIG_HOME/openoutwars/config.ini` (or `~/.config/openoutwars/config.ini`) | `$XDG_DATA_HOME/openoutwars/game` (or `~/.local/share/openoutwars/game`) |
| **Android** | `<app filesDir>/config.ini` (`$OW_ANDROID_DATA_DIR`) | `<app filesDir>/game` |

It has the game's folder or image under `[assets]`, the way to draw and the sound under `[runtime]`, how fast the mouse is and what W, A, S and D do under `[controls]` ([the page for them](phase4.md#keys)), and the update checks under `[updates]`. Who chooses another folder in the menus keeps the rest.

Environment variable overrides (useful for portable installs and CI):
- `OW_GAME_DIR` — highest-priority retail Outwars folder override
- `OW_CONFIG_DIR` — override `config.ini` directory
- `OW_DATA_DIR` — override default asset import target directory
- `OW_INNOEXTRACT_PATH` — explicit path to `innoextract` executable

When launched without `--game-dir` or `--game-iso`, `ow_asset_autodetect()` probes `OW_GAME_DIR`, `config.ini`, the imported data directory, and standard retail/GOG locations (`C:\GOG Games\Outwars`, `C:\Program Files (x86)\GOG Galaxy\Games\Outwars`, `C:\Program Files (x86)\Microsoft Games\Outwars`, `~/Games/Outwars`, Wine prefixes, and Android storage).

---

## 3. Browser (WebAssembly + WebGL 2)

The static bundle in `web/` (`index.html`, `app.js`, `asset_picker.js`, `openoutwars.js`, `openoutwars.wasm`) processes all files **locally in the browser** — no files are ever uploaded:

1. **Open Outwars Folder**: File System Access API (`showDirectoryPicker`) or `<input webkitdirectory>` fallback loads files into Emscripten MEMFS `/game`.
2. **Mount CD Image (`.iso` / `.bin`)**: Loads the CD image into a single reusable WASM heap buffer and mounts it in-place via `ow_vfs_mount_iso_memory` (zero extraction to MEMFS).
3. **Import Archive (`.zip`)**: Extracts via pure-C11 `ow_zip_extract` inside WASM into `/game` (auto-flattening nested `Outwars/` folders) with full path-traversal and CRC-32 checks.

---

## 4. Android (SDL3 + OpenGL ES 3.0)

The Android project lives under `android/` (`minSdk 26`, `targetSdk 35`, `compileSdk 35`, universal `arm64-v8a` + `armeabi-v7a`):

- **Renderer**: Reuses `src/renderer/gl3/ow_gl3_backend.c` via `android/app/src/main/cpp/ow_android_window.c`, forcing OpenGL ES 3.0 (`#version 300 es`) with zero desktop-GL edits.
- **Audio & Input**: Full SDL3 3D audio (`ow_qmixer_math`, `.gry` MS-ADPCM, `stb_vorbis` OGG music) plus native Bluetooth/USB SDL3 gamepads and a toggleable translucent virtual touch HUD (`TouchOverlayView.java`).
- **Asset Selection (Android SAF)**: Uses `ACTION_OPEN_DOCUMENT_TREE` (installed folder) and `ACTION_OPEN_DOCUMENT` (`.iso` / `.bin` / `.zip`) without requesting broad storage permissions.

### Building the Android APK Locally

```bash
# Requires JDK 17, Gradle 8.12, Android SDK (API 35), NDK, and CMake
gradle --project-dir android assembleDebug
# Output: android/app/build/outputs/apk/debug/app-debug.apk
```

---

## 5. Multi-Platform Releases (`.github/workflows/release.yml`)

Pushing a version tag (e.g. `git tag v0.1.0 && git push origin v0.1.0`) or triggering **Workflow Dispatch** builds and uploads checksummed zero-asset packages for all targets:

- `OpenOutwars-<tag>-windows-x64.zip`
- `OpenOutwars-<tag>-windows-arm64.zip`
- `OpenOutwars-<tag>-macos-arm64.tar.gz` (`OpenOutwars.app` + tools)
- `OpenOutwars-<tag>-macos-x64.tar.gz` (`OpenOutwars.app` + tools)
- `OpenOutwars-<tag>-linux-x64.tar.gz` (engine + tools + `owformats` Python wheel)
- `OpenOutwars-<tag>-linux-arm64.tar.gz`
- `OpenOutwars-<tag>-android-universal.apk` (`arm64-v8a` + `armeabi-v7a`)
- `OpenOutwars-<tag>-wasm-webgl2.zip`
- `OpenOutwars-<tag>-hook-gog-1.00.zip` (`dinput.dll` for the GOG 1.00 `outwars.exe`, with a player note, built with Open Watcom 2.0)
- `SHA256SUMS.txt` (check with `sha256sum -c SHA256SUMS.txt`)
