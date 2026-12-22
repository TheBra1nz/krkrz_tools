# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this repository is

`krkrz_tools` is the standard tool set for 吉里吉里Z (Kirikiri Z), replacing the Kirikiri2-era tools
(krdevui.dll + krkrrel / krkrsign / krkrtpc / krkrlt …, C++Builder, Windows only). The plan and progress
live in the umbrella repo: `krkrz_dev/TODO-tools.md` (SSOT — update it when a phase / tool lands).

Every tool is a native executable. The GUIs are being moved from a browser window to a native one (plan and
status: `krkrz_dev/TODO-tools-native.md`), so two kinds coexist:

- **native** (every tool but `krkrloop`): `libs/gui` — SDL3 + [kzpocket](external/kzpocket) (PocketJS). See `docs/gui.md`.
- **browser** (`krkrloop`): `libs/web` — [appserve](external/appserve), localhost HTTP + SSE + app-mode window.

**Every tool must also run headless from the command line**
(`--cli`), and the GUI and CLI must call the same processing code — never put logic only in the GUI.

## Layout

- `external/psdparse`, `external/clipparse` — submodules (wamsoft), pinned to the same commits krkrz_dev uses.
- `external/appserve` — submodule (wamsoft/appserve). Zero external deps, C++17. Read its `CLAUDE.md` /
  `docs/DESIGN.md` before changing how tools use it. Do not fork behaviour into this repo; fix appserve upstream.
- `external/kzpocket`, `external/glyphware` — submodules (wamsoft), pinned. Do not patch them here; fix upstream.
  When bumping kzpocket, re-check the screens (its ABI is not frozen).
- `cmake/KrtGui.cmake` — `KRT_GUI` = `AUTO` / `ON` / `OFF`, resolved **before** `project()` because it selects the
  vcpkg `gui` feature. Without a GUI, `libs/gui` links `Stub.cpp` and the exe is CLI only (x86 / arm64 Windows).
- `cmake/KrtTool.cmake` — `krt_add_tool(<target> SOURCES … [WEB_DIR …] LIBS …)`. Links `krt_gui`; with `WEB_DIR` it
  links `krt_web` instead, stages
  `appserve/web/lib` + `web/common` + the tool's `web/` into `build/…/tools/<tool>/web` at configure
  time (source files are CMAKE_CONFIGURE_DEPENDS, so edits re-stage on the next build) and embeds it.
- `libs/app` (`krt_app`, no GUI dependency) — `CommandLine` (`--cli`, `--help`, option parsing), `JobRunner` (one
  background job; the completion callback runs on the main thread from `poll()`), `Json` (same implementation as
  appserve's — keep it, `--json` output depends on its formatting),
  `Progress` (the only interface processing code talks to; `ConsoleProgress` for CLI), `Text.h`
  (UTF-8 ⇔ `std::filesystem::path`; **always** convert through `krt::toPath` / `krt::fromPath`).
- `libs/gui` (`krt_gui`) — `Screen` / `View` / `Host` (what tools use), `Gui.cpp` (all layout, focus, scrolling, text
  editing; no SDL), `App.cpp` (SDL window, events, `--snapshot` / `--step`), `UiLayer.cpp` (kzpocket). `ui/main.tsx`
  only draws the boxes C++ sends and returns pressed ids, so adding a tool needs no TSX. `FileList.h` / `InfoCache.h` =
  file list with background-read info, shared by the converters. After editing `ui/`, rebuild
  `data/krtools.pkb` with `external/kzpocket/tools/build_ui.sh` and commit it.
- `libs/web` (`krt_web`) — `krt::web::ToolApp` / `krt::web::JobRunner` for tools that still use appserve (`/api/app/info`,
  `/api/job`, `/api/job/cancel`, SSE `job` / `joblog`, fs module).
- `libs/sig` (`krt_sig`) — signatures (libtomcrypt / libtommath from vcpkg).
- `libs/xp3` (`krt_xp3`) — xp3 read / write (zlib from vcpkg).
- `libs/loop` (`krt_loop`) — `.sli` loop info; the parser is a port of the engine's `WaveLoopManager::ReadInformation` (keep it rejecting exactly what the engine rejects, incl. non-UTF-8 label names).
- `libs/audio` (`krt_audio`) — WAV / Ogg Vorbis / Ogg Opus decode + encode (libvorbis, opusfile, libopusenc), loudness (libebur128), per-frame levels.
- `libs/tlg` (`krt_tlg`) — TLG5 / TLG6 encode + decode, a standalone port of the engine's
  `SaveTLG5.cpp` / `SaveTLG6.cpp` / `LoadTLG.cpp` + the C reference parts of `tvpgl.c` (the engine code
  is too coupled to TJS / LayerBitmap to reference directly). **Encoder output must stay byte-identical
  to the engine's `Bitmap.save(..."tlg5"/"tlg6"/"tlg524"/"tlg624")`** (verified 114/114). Standalone
  test project: `libs/tlg/test` (`tlgtest selftest`, encode / decode CLI). Note: `Bitmap.setPixel` takes
  RGB only — set alpha with `setMaskPixel` when generating engine fixtures.
- `libs/image` (`krt_image`) — BMP (own) / PNG (libpng) / JPEG (libjpeg-turbo) / TLG / PSD (psdparse) /
  CLIP (clipparse) loading, saving, and the legacy krkrtpc preprocessing (`expandOpaqueColor` etc. follow
  `kirikiri2/src/tools/win32/krdevui/tpc/TPCMainUnit.cpp` exactly); `Layers.h` = per-layer extraction.
- `tools/loop/web/loop-core.js` (`LoopEngine`, used by `loop-worklet.js` for playback and by the WAV
  «loop render» export) — port of the engine's `WaveLoopManager::Decode` /
  `GetNearestEvent` / `EvalLabelExpression` (link order, conditions, 50 ms smooth crossfade, `:` label
  expressions, give-up after 10 consecutive jumps). Keep it behaving exactly like the engine. Can be
  exercised headlessly in Node by stubbing `AudioWorkletProcessor` / `registerProcessor` / `sampleRate`.
- `web/common` — shared UI of the browser tools (`krt.js`: init, job watching, folder / file picker; `krt.css`).
- `libs/release` (`krt_release`, **Windows only**, built under `if(WIN32)`) — the releaser: copies an engine exe and
  rewrites resources with `BeginUpdateResource`/`UpdateResource` (options: WINVER `TEXT/139` — absent in the exe when
  the engine's option area is empty, so it is added; SDL `BINARY/CONFIG.CF`, merged with the engine's defaults; values
  with non-ASCII are written as `name="\xNN..."` because the engine converts the line as a narrow string; icon groups;
  `RT_VERSION`), patches `-- TVPSystemSecurityOptions name(n):... --` digits in place, then copies or binds the xp3
  (16-byte aligned after the PE image) and signs last. Kind detection: `TEXT` resources present = WINVER, else
  `BINARY` = SDL. Design: krkrz_dev `src/core/doc/ReleaseEmbedding.md`.
- `tools/<name>/` — native: `main.cpp` (options, CLI path) + `<Name>Screen.cpp`, plus the processing both call when it
  does not belong in a library (`xp3/Xp3Tool`, `audio/Convert`, `image/Convert`); browser: `main.cpp` (options, CLI path,
  `IModule` with the tool's API) + `web/`.

## Build

```bash
cmake --preset windows            # linux / macos; needs VCPKG_ROOT
cmake --build --preset windows-rel
```

Windows: run from a VS 2022 Developer prompt (PowerShell: `Enter-VsDevShell` for
`C:\Program Files\Microsoft Visual Studio\2022\Professional`). MSVC runtime and vcpkg triplet are
static (`x64-windows-static`) so each tool ships as one exe.

`KRKRZ_BASE` (env) = folder containing `krkrz_dev`. Tools that reuse engine sources (xp3 / TLG / .sli …)
must reference them from there instead of copying them — same convention as krkrz_android / krkrz_linux.

## Compatibility rules (do not break)

- Formats must stay compatible with the Kirikiri2 tools **and** with the engine-side readers:
  - signatures: SHA256 + RSA-PSS, `.sig` text format, exe embedded signature at RELEASE_SIG mark + 16 + 4,
    hash excludes OPT_EMBED_AREA … xp3 start (or EOF). The engine verifier is
    `krkrz_dev/src/plugins/sigcheck/main.cpp`; any change in `libs/sig` must keep giving the same
    result as that plugin. Cross-check by running the engine with a startup script that calls
    `Window.checkSignature` (see "Testing").
  - keys: RSA PKCS#1 PEM (`rsa_export` **without** `PK_STD`), 64-column lines, CRLF.
  - xp3: must stay readable by the engine reader `krkrz_dev/src/core/common/base/XP3Archive.cpp`
    (header mark, I64 index pointer, index flag 0 raw / 1 zlib / 0x80 continue, `File` → `info` /
    `segm` (28-byte records) / `adlr` chunks, UTF-16LE names, bit31 = protected). We write the
    krkrrel «cushion» header. Cross-check by reading `<arc>.xp3>name` from a krkrz64 startup script
    (e.g. `Storages.getMD5HashString`) and by reading an xp3 made by the legacy `krkrrel.exe`.
  - audio: the engine always applies the Opus header gain (Q7.8) and plays Opus at 48 kHz (`.sli`
    positions are 48 kHz samples); Vorbis `replaygain_track_gain` / `album_gain` comments apply only
    with `-ogg_rg=track|album`. Cross-check by opening outputs with `WaveSoundBuffer.open` in krkrz64.
- Legacy test vectors: `kirikiri2/tests/sigcheck/` in the Kirikiri2 repo (an old private key and its `.sig`).

## Conventions

- Option values are passed as `--name=value` (`--name value` does not work).
- CLI exit codes: 0 = success, 1 = check found problems (broken etc.), 2 = error / could not process.
- Long work runs through `JobRunner::start` with a `Progress&`; handlers that may block use
  `Affinity::Any` or a job — never block the main-thread handler queue.
- UI strings, comments and docs are Japanese; source is UTF-8. Keep the style of existing files.
- **No project/client-identifying information** (titles, client names, private repo names, issue keys)
  anywhere in this repo, including commit messages. This repo is meant to be shared.

## Testing

- CLI: `python tests/baseline.py record / compare` runs every tool's CLI on generated fixtures and compares output, exit
  codes and written files against a recording made with the exes before your change. Use the same `--work` for both.
- Native GUI: `--snapshot=<bmp>` + `--step=…` (docs/gui.md) prints the screen state as JSON; then open the real window once.
- Browser GUI: start with `--browser=none --port=<N> --idle-timeout=0`, open the printed URL in a browser,
  drive it, then stop the process **by PID** (never by image name — other sessions may be running tools).
- Engine cross-check (signatures): copy `sigcheck.dll` next to a krkrz64 build, run it with a
  `startup.tjs` that calls `Window.checkSignature(file, publicKey, info)` and logs `onCheckSignatureDone`.
