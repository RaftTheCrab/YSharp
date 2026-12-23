# Platforms, library wrappers, and governance

---

## 1. `project.ysp` manifest format
```yaml
name: mygame
version: 0.1.0
entry: src/main.ys
targets: windows, android
use: window, gfx, audio, physics2d

c_includes: vendor/include
c_libs: vendor/lib

android:
  package: com.example.mygame
  min_sdk: 26
  target_sdk: 35
  keystore: release.jks
```

---

## 2. Build & packaging pipeline (`ysharp build`)

### Windows (`--target windows`)
1. `ysc` compiles Y# modules → `build/windows/out.c`.
2. Invokes MSVC (`cl /std:c17 /O2` for release, `/Od /Zi` for debug) linking `ys_runtime` + prebuilt official C libs (`SDL3.lib`, `box2d.lib`, `cimgui.lib`).
3. Copies runtime DLLs (`SDL3.dll`, etc.) and `assets/` into `build/windows/dist/`.
4. Optional `signtool` step if a certificate is configured.

### Android (`--target android`)
1. `ysc` compiles Y# modules → `build/android/out.c` (with SDL3 Android main glue).
2. Invokes Android NDK `aarch64-linux-android26-clang -std=c17 -shared` → `libmain.so`.
3. Packages `lib/arm64-v8a/libmain.so`, `libSDL3.so`, `assets/`, and generated `AndroidManifest.xml` using `aapt2`.
4. Aligns with `zipalign` and signs with `apksigner` using the maker's keystore.
5. `ysharp run --target android` pushes and launches via `adb install -r`.

---

## 3. Safe official library wrappers (`use: ...`)
Official libraries wrap C libraries internally using `unsafe`, exposing **100% safe Y# APIs** to user code:

| Library | Underlying C lib | Safe Y# API design |
| --- | --- | --- |
| `ysharp.window` | SDL3 | `Window.open(title, w, h)`, `Event` enum (`Quit`, `KeyDown(Key)`, `MouseMove(int x, int y)`), `window.poll_events()` |
| `ysharp.gfx` | SDL3 GPU API | `GpuDevice`, `Texture`, `Color`, `draw_rect`, `draw_sprite`, `draw_text`, `present()` — `Texture` freed automatically via scope/pool |
| `ysharp.ui` | Dear ImGui (`cimgui`) | `UiContext` scoped frame (`ui.begin_panel("Tools")`, `ui.button("Run")`, `ui.slider_float(mut speed, 0.0, 10.0)`) |
| `ysharp.audio` | miniaudio | `AudioEngine`, `Sound.load(path)`, `audio.play(sound)` — errors returned as `Sound ! AudioError` |
| `ysharp.physics2d` | Box2D | `PhysicsWorld`, `Handle<Body>` via internal `Pool` (`world.create_box(...)`, `world.step(dt)`, `world.get_pos(body_handle)`) |

---

## 4. Governance, versioning, and licensing
- **Versioning:** Semantic Versioning (`0.x.y` before 1.0). Breaking syntax or stdlib changes bump `0.x.0` with a migration note in `CHANGELOG.md`.
- **License:** Dual-licensed **MIT OR Apache-2.0** (standard for compilers and toolchains, friendly to both open-source and commercial games/apps; check each wrapped C library's license—SDL3, Box2D, Dear ImGui, and miniaudio are all zlib/MIT-compatible).
- **Name check (before public release):** Search GitHub, package registries, and trademark databases for "Y#" / "YSharp" conflicts and reserve the project repo/domain early.
