<img src="logo.png" width="96" align="right" alt="Showcase Studio logo">

# Showcase Studio

[English](README.md) · [Русский](README.ru.md)

**A mod for recording Geometry Dash showcases in high quality.**

Record levels at your chosen resolution and frame rate, even if your PC cannot maintain that FPS in real time. Use your existing macro or replay to record video and audio, then combine them into one file.

[Download](https://github.com/Leenati/Showcase-Studio/releases/latest) · [Report an issue](https://github.com/Leenati/Showcase-Studio/issues)

## Features

- Custom resolution and frame rate, including 4K and up to 240 FPS.
- Motion blur, SSAA and lossless recording.
- NVIDIA hardware encoding and software encoding.
- Pause/resume, Alt+Tab support and recording statistics.
- Separate audio recording and automatic merging.
- Quick presets and three custom preset slots.

## Installation

| Geometry Dash | Geode | Platform |
| --- | --- | --- |
| 2.2091 | 6.1.0 | Windows x64 |
| 2.2081 | 5.10.1 | Windows x64 |

1. Download the `.geode` file for your game version from [Releases](https://github.com/Leenati/Showcase-Studio/releases).
2. Place it in `geode/mods` and restart the game.
3. [Download FFmpeg](https://ffmpeg.org/download.html#build-windows). Put `ffmpeg.exe` next to `GeometryDash.exe`, add it to PATH, or specify its path under **Tools → Advanced / paths**.

NVENC requires a compatible NVIDIA GPU. Software H.264 and FFV1 are available without NVENC.

## How to record

Open a level and press **F8**, or select [Showcase Studio in the pause menu](docs/screenshots/pause.png).

1. Choose a video preset and encoder. For a first recording, try 1080p60 with motion blur off.
2. Select **Record video**, then restart the level with your macro ready. Complete the level.
3. Select **Record audio** (or enable **Auto audio** beforehand). Restart the same level with the same macro at normal speed, without pausing.
4. With **Auto merge** enabled, matching completed recordings are combined automatically. Otherwise, select **Merge last** in Tools.

Use the same Tail setting for both passes and keep the game open until they finish. Press F9 to stop recording. Esc pauses video recording; audio needs uninterrupted playback.

Find your recordings with **Tools → Open folder**.

## Interface

### Video

Resolution, frame rate, encoder and image quality.

![Video settings](docs/screenshots/video.png)

### Capture

Audio, motion blur, recording progress and other capture options.

![Capture settings](docs/screenshots/capture.png)

### Tools

Saved presets, recording history, merging and [advanced settings](docs/screenshots/advanced.png).

![Tools](docs/screenshots/tools.png)

## Rendering options

| Setting | Description |
| --- | --- |
| Offscreen | Render at the selected resolution; supports SSAA 1x, 1.5x and 2x. |
| Shader safe | Capture the native game image and scale it to the selected resolution. Useful for shader-heavy levels; no SSAA or Hide preview. |
| PBO | Triple-buffered GPU readback for better performance. Disabled during multi-sample motion blur. |
| Hide preview | Skip drawing the live level image in Offscreen mode to reduce GPU work. |
| Motion blur | 2x–16x temporal samples with adjustable shutter. Experimental; check macro sync. |
| CQ / CRF | Lower values generally mean higher quality. Bitrate 0 uses quality-based encoding. |

| Encoder | Best for |
| --- | --- |
| H.264 NVENC | Speed and playback compatibility |
| HEVC NVENC / 10-bit | Efficient hardware encoding |
| Software H.264 | CPU encoding without NVENC |
| FFV1 | Lossless MKV recording; large files |

Output supports even dimensions from 640–7680 × 360–4320 and 30–240 FPS, subject to encoder and hardware limits. Video and audio are recorded separately and merged without re-encoding the video.

## Troubleshooting

If shaders look wrong, try Shader safe. If frames are corrupted, disable PBO and Hide preview. If audio is out of sync, adjust **Audio offset (ms)** and use Merge last.

For recording or encoder errors, attach `capture-report.txt` and the relevant FFmpeg logs from the recording folder to your [issue](https://github.com/Leenati/Showcase-Studio/issues). Remove private paths before sharing.

## Building from source

See [architecture and build notes](docs/architecture.md).

## License

[MIT](LICENSE) · Copyright © 2026 Leenati.
