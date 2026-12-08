# Showcase Studio

[English](README.md) · [Русский](README.ru.md)

**Showcase Studio is a mod for recording Geometry Dash showcases.**

Record levels in high quality, even if your PC cannot run the game at your desired frame rate in real time. Choose your resolution, frame rate and video quality directly in the game.

The mod works with existing macros and replays, such as those from Mega Hack. Video and audio are recorded separately and can be automatically combined into one file.

### Features

- Record in 1080p, 1440p, 4K and other resolutions.
- Choose frame rates up to 240 FPS.
- Motion blur, SSAA and lossless recording.
- Pause and resume video capture, or switch windows with Alt+Tab.
- In-game settings, quick presets and custom preset slots.

[Releases](https://github.com/Leenati/Showcase-Studio/releases) · [Report an issue](https://github.com/Leenati/Showcase-Studio/issues)

## Requirements

- Windows x64.
- Geometry Dash **2.2081** with Geode **5.10.1**, or **2.2091** with Geode **6.1.0**.
- FFmpeg with the encoder you intend to use. NVIDIA hardware and compatible drivers are required for NVENC; software H.264 and FFV1 are available without NVENC.
- Enough disk space for the output, particularly for lossless video.
- A macro or replay tool so you can play the same level twice in the same way.

## Installation

> If you used a test build with the ID `showcase.studio`, remove the old mod before installing `leenati.showcase-studio`. Settings and history do not migrate automatically. Old recordings remain in the previous mod data folder; back them up before clearing old data.

1. Download the `.geode` file for your game version from the [latest stable release](https://github.com/Leenati/Showcase-Studio/releases). Choose the file with `gd2.2081` or `gd2.2091` in its name.
2. Install it through Geode, or place it in the game's `geode/mods` directory and restart the game.
3. Download a Windows FFmpeg build from the [official FFmpeg download page](https://ffmpeg.org/download.html#build-windows). Extract it and place `ffmpeg.exe` next to `GeometryDash.exe`, add its directory to PATH, or specify the full executable path in **Tools → Advanced / paths**.
4. Open a level, then press **F8** or open **Showcase Studio** in the pause menu. Keybinds can be changed through Geode.

## How to record a showcase

### Record video

1. Open the **Video** tab and choose a quick preset or set your own resolution, FPS, and encoder. For a first recording, use **1080p60**, H.264 NVENC if supported, **Offscreen**, SSAA 1x, and motion blur off.
2. Select **Record video**. Prepare your macro and restart the level from the beginning. Recording starts on the reset.
3. Complete the level using the macro. After completing the level, the mod records a few extra seconds according to the Tail setting. You can pause with Esc and resume video capture; F9 stops the session and retains the partial file.
4. With **Keep recording when unfocused** enabled, Alt+Tab does not automatically end the video pass. Minimized-window capture is not guaranteed.

### Record audio

1. Use the same level, macro and Tail setting. Turn off speedhack — audio needs to be recorded at normal gameplay speed.
2. Choose **Record audio** (or enable **Auto audio** before the video pass) and restart the same level from the beginning.
3. Complete the level again without pausing. The mod records stereo FMOD mixer audio into a WAV file.
4. With **Auto merge** enabled, matching completed passes are combined without re-encoding the video. Otherwise use **Tools → Merge last**; adjust **Audio offset (ms)** in advanced settings if necessary. A positive offset delays audio.

Keep the game open until you've recorded both video and audio. The mod cannot restore the previous session after a game restart. An interrupted or mismatched pass is not automatically merged.

## Interface

The three tabs separate output settings, capture behavior, and utilities.

| Tab | What it controls |
| --- | --- |
| Video | Resolution, FPS, CQ/CRF or bitrate, encoder, capture mode, SSAA, NVENC preset, readback |
| Capture | HUD, audio graphics, auto merge, progress, end tail, motion blur, shutter, audio levels |
| Tools | Three user preset slots, history, merge last, output folder, keybinds, advanced settings |

### Recording menu

![Video tab — video quality settings](docs/screenshots/video.png)

![Capture tab — capture and audio settings](docs/screenshots/capture.png)

![Tools tab — presets and utilities](docs/screenshots/tools.png)

Open the menu with F8 or the [button in the pause menu](docs/screenshots/pause.png). More options are available in [Geode settings](docs/screenshots/advanced.png).

### Mod compatibility

Version 0.5.0 was tested by the maintainer on GD 2.2091 / Geode 6.1.0 with Mega Hack 9.2.3, Click Between Frames 1.5.2, Jukebox 3.9.1 and other enabled mods. This is a test of one configuration, not a guarantee of compatibility with each mod or all its settings. If capture fails, try disabling other mods and recording again.

## Rendering settings

**Hide preview:** Offscreen mode can draw the level twice (once for the screen, once for video). This option skips the live level draw to improve performance. The macro keeps running, and video quality is unchanged. Disable it if shaders or other mods have issues. No effect in Shader safe mode.

| Option | Details |
| --- | --- |
| Offscreen | Real rendering at the configured output resolution; supports SSAA 1x, 1.5x and 2x. |
| Shader safe | Captures the native game framebuffer and scales to the output resolution. SSAA and hide preview are inactive. |
| Sync readback | Synchronous framebuffer readback, the compatibility option. |
| PBO readback | Asynchronous triple buffering; automatically disabled during active multi-sample motion blur. |
| Motion blur | 2x, 4x, 8x or 16x temporal samples with configurable shutter. Experimental; verify macro synchronization. |
| FPS | 30–240; output resolution must use even dimensions, within 640–7680 × 360–4320. Actual limits depend on GPU and encoder. |
| CQ / CRF | Lower values generally mean higher quality. Bitrate 0 uses quality-based encoding; a positive bitrate selects bitrate mode for lossy codecs. |

### Encoders

| Encoder | Recommended use |
| --- | --- |
| H.264 NVENC | Fast hardware encoding with broad playback compatibility. |
| HEVC NVENC | Efficient hardware encoding. |
| HEVC NVENC 10-bit | 10-bit encoded output (source framebuffer is RGBA8). |
| Software H.264 | CPU encoding when NVENC is unavailable. |
| FFV1 lossless | Lossless RGB video in MKV; large files and higher CPU/disk load. |

Lossy video uses MP4; FFV1 uses MKV. Audio is recorded separately as float stereo WAV; the merged file uses AAC for MP4 or FLAC for MKV.

## Where to find recordings and how to fix issues

Use **Tools → Open folder** to locate the output directory. Each capture has its own level-named subfolder. Original video and audio files are retained after merging.

- `video.mp4` or `video.mkv` — video pass.
- `audio.wav` — audio pass (retries may have numbered names).
- `encoder-check.log` — encoder preflight, if enabled.
- `video.log` — FFmpeg output.
- `capture-report.txt` — stop reason, frame counts, encoder status and sampled memory diagnostics.
- `merge.log` — merging diagnostics, when merging is attempted.

If you see distorted shaders, try Shader safe, or use Sync readback if PBO causes issues. If encoding fails, inspect the encoder-check and video logs. If a capture ends early, check the capture report and attach the relevant logs to an issue. Do not share personal paths or other private information unnecessarily.

## Building from source

Use Geode SDK v5.10.1 (GD 2.2081) or v6.1.0 (GD 2.2091) on Windows x64. Set `GEODE_SDK` to the SDK directory. For the second target, set `geode` to `6.1.0` and `gd.win` to `2.2091` in `mod.json` before building. GitHub Actions prepares the manifest automatically.

```powershell
cmake -S . -B build
cmake --build build --config Release
```

Portable core tests (and Windows subprocess lifecycle tests on Windows):

```powershell
cmake -S . -B core-build -DSHOWCASE_CORE_ONLY=ON
cmake --build core-build --config Release
ctest --test-dir core-build -C Release --output-on-failure
```

`main` tracks stable releases; `develop` is the development branch. Stable versions are published as Git tags and GitHub Releases. This is an independent project and is not affiliated with Geometry Dash, Geode or Mega Hack.
