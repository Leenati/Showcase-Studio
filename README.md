# Showcase Studio

[English](README.md) · [Русский](README.ru.md)

**A high-quality offline showcase recorder for Geometry Dash.**

Showcase Studio is a Geode mod that renders gameplay to video at a fixed simulation step, captures the soundtrack and sound effects in a separate pass, and combines matching recordings with FFmpeg. Use your existing replay or macro playback tool (for example, Mega Hack). Showcase Studio is a recorder, not a replay bot.

[Releases](https://github.com/Leenati/Showcase-Studio/releases) · [Report an issue](https://github.com/Leenati/Showcase-Studio/issues)

## Requirements

- Windows x64, Geometry Dash **2.2081**, Geode **5.10.1**.
- FFmpeg with the encoder you intend to use. NVIDIA hardware and compatible drivers are required for NVENC; software H.264 and FFV1 are available without NVENC.
- Enough disk space for the output, particularly for lossless video.
- An external macro/replay tool for repeatable video and audio passes.

## Installation

1. Download the `.geode` file from the [latest stable release](https://github.com/Leenati/Showcase-Studio/releases).
2. Install it through Geode, or place it in the game's `geode/mods` directory and restart the game.
3. Download a Windows FFmpeg build from the [official FFmpeg download page](https://ffmpeg.org/download.html#build-windows). Extract it and place `ffmpeg.exe` next to `GeometryDash.exe`, add its directory to PATH, or specify the full executable path in **Tools → Advanced / paths**.
4. Open a level, then press **F8** or open **Showcase Studio** in the pause menu. Keybinds can be changed through Geode.

## Quick start

### Video pass

1. Open the **Video** tab and choose a quick preset or set your own resolution, FPS, and encoder. For a first recording, use **1080p60**, H.264 NVENC if supported, **Offscreen**, SSAA 1x, and motion blur off.
2. Select **Arm video**. Prepare your macro and restart the level from the beginning. Recording starts on the reset.
3. Complete the level using the macro. The configured end tail is captured automatically. You can pause with Esc and resume video capture; F9 stops the session and retains the partial file.
4. With **Continue video capture when unfocused** enabled, Alt+Tab does not automatically end the video pass. Minimized-window capture is not guaranteed.

### Audio pass

1. Keep the same level, macro, and tail setting. Disable speedhack and use normal gameplay speed.
2. Choose **Arm audio** (or enable **Auto arm audio** before the video pass) and restart the same level from the beginning.
3. Complete the level again without pausing. The mod records stereo FMOD mixer audio into a WAV file.
4. With **Auto merge** enabled, matching completed passes are combined without re-encoding the video. Otherwise use **Tools → Merge last**; adjust **Manual merge audio offset** in advanced settings if necessary. A positive offset delays audio.

Keep Geometry Dash open between passes. Recovery of a previous session after restarting the game is not supported. An interrupted or mismatched pass is not automatically merged.

## Interface

The three tabs separate output settings, capture behavior, and utilities.

| Tab | What it controls |
| --- | --- |
| Video | Resolution, FPS, CQ/CRF or bitrate, encoder, capture mode, SSAA, NVENC preset, readback |
| Capture | HUD, audio graphics, auto merge, progress, end tail, motion blur, shutter, audio levels |
| Tools | Three user preset slots, history, merge last, output folder, keybinds, advanced settings |

<!-- Screenshots: add docs/screenshots/video.png, capture.png, tools.png and recording.png after the final UI is verified. -->

## Rendering settings

| Option | Details |
| --- | --- |
| Offscreen | Real rendering at the configured output resolution; supports SSAA 1x, 1.5x and 2x. |
| Shader safe | Captures the native game framebuffer and scales to the output resolution. SSAA and skip preview are inactive. |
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

## Files and troubleshooting

Use **Tools → Open folder** to locate the output directory. Each capture has its own level-named subfolder. Original video and audio files are retained after merging.

- `video.mp4` or `video.mkv` — video pass.
- `audio.wav` — audio pass (retries may have numbered names).
- `encoder-check.log` — encoder preflight, if enabled.
- `video.log` — FFmpeg output.
- `capture-report.txt` — stop reason, frame counts, encoder status and sampled memory diagnostics.
- `merge.log` — merging diagnostics, when merging is attempted.

If you see distorted shaders, try Shader safe, or use Sync readback if PBO causes issues. If encoding fails, inspect the encoder-check and video logs. If a capture ends early, check the capture report and attach the relevant logs to an issue. Do not share personal paths or other private information unnecessarily.

## Building from source

Use the Geode SDK v5.10.1 for GD 2.2081 on Windows x64. Set `GEODE_SDK` to the SDK directory.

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
