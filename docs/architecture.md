# Architecture

The project uses one source tree for GD 2.2081 / Geode 5 and GD 2.2091 / Geode 6. The build matrix selects the SDK and package manifest. The entry point registers keybinds; game hooks are separated by game class in `src/hooks/`; recording logic is organized by responsibility.

| File | Responsibility |
| --- | --- |
| `src/main.cpp` | Keybind registration. |
| `src/hooks/` | One file per hooked game class; delegates to recording and UI modules. |
| `src/StudioCommon.hpp` | SDK compatibility, settings, shared capture state and memory sampling. |
| `src/capture/CaptureSession.hpp` | Recording state machine, output paths, reports, matching video/audio, and merge orchestration. |
| `src/render/RenderTarget.hpp` | OpenGL framebuffers, native/offscreen capture, supersampling, PBO readback and temporal samples. |
| `src/audio/AudioTap.hpp` | FMOD PCM capture, bounded single-producer/single-consumer ring and mixer volume restoration. |
| `src/ui/StudioPopup.cpp` | In-game configuration UI, preset slots and capture actions. |
| `src/Core.hpp` | Portable configuration validation, FFmpeg argument construction, lifecycle policy and temporal accumulation. |
| `src/Process.cpp`, `Process.hpp` | Windows subprocess ownership, pipe backpressure, worker thread and encoder diagnostics. |
| `src/Wav.hpp` | Float stereo WAV writer. |
| `tests/` | Portable logic and Windows subprocess lifecycle tests. |

## Recording lifecycle

A video or audio pass is armed from the UI; the next level reset starts capture. Video uses a fixed scheduler step and reads the framebuffer after drawing. Manual pauses suspend video capture, and the same encoder remains open. Scene transitions are not necessarily level exits. Confirmed quits and reset requests end the pass. Audio uses the normal game clock and drains PCM from the mixer thread. Matching completed passes can be merged without re-encoding video.

## Review and maintenance

- Keep game and OpenGL operations on the game thread; the encoder worker only transfers bytes to FFmpeg.
- The FMOD DSP callback must not perform blocking disk I/O or touch Cocos nodes.
- Restore framebuffer bindings, viewport, mixer volumes and gameplay visibility on stop/error paths.
- Keep process buffers bounded and check disk/encoder diagnostics.
- The `SHOWCASE_GEODE6` build definition gates SDK-specific APIs.
- Do not change scheduler timing or macro playback behavior during formatting-only changes.
- Use `clang-format` 18 with the root `.clang-format` for C++ source and tests. The style uses Google-based formatting, four spaces, 120-column lines, and descriptive local names. Geode `$modify` blocks are formatted manually because clang-format 18 misidentifies their class syntax. Keep SDK and platform include ordering intact.
- Run both build targets and test in-game capture before publishing a release.

The refactor separates major subsystems without replacing the existing rendering engine. Some internal classes remain header-defined to minimize behavioral changes during the SDK port. Future changes can move those method bodies into separate translation units as needed.

## Building from source

Use Geode SDK v5.10.1 for GD 2.2081 or v6.1.0 for GD 2.2091 on Windows x64. Set the GEODE_SDK environment variable to the SDK directory. Set the matching `geode` and `gd.win` values in mod.json before configuring.

```powershell
cmake -S . -B build
cmake --build build --config Release
```

Portable logic tests (and subprocess tests on Windows):

```powershell
cmake -S . -B core-build -DSHOWCASE_CORE_ONLY=ON
cmake --build core-build --config Release
ctest --test-dir core-build -C Release --output-on-failure
```
