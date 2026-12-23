<div align="center">
  <img src="assets/kinetik_icon.png" width="96" alt="Kinetik Logo" />
  <h1>Kinetik</h1>
  <p><strong>Modern C++20 / Direct3D 11 / NVENC Non-Linear Video Editor</strong></p>
  <p>
    <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square" alt="C++20" />
    <img src="https://img.shields.io/badge/Renderer-Direct3D%2011-066CE7?style=flat-square" alt="Direct3D 11" />
    <img src="https://img.shields.io/badge/Export-NVENC%20Zero--Copy-76B900?style=flat-square" alt="NVENC Zero-Copy" />
    <img src="https://img.shields.io/badge/Platform-Windows%20x64-0078D6?style=flat-square" alt="Windows x64" />
    <img src="https://img.shields.io/badge/Release-v0.2--alpha-2EA44F?style=flat-square" alt="v0.2-alpha" />
    <img src="https://img.shields.io/badge/License-GPLv3-blue?style=flat-square" alt="License: GPLv3" />
  </p>
</div>

Kinetik is a standalone desktop NLE built from scratch in modern C++20 with zero-copy GPU decoding, GPU compositing, zero-copy hardware encoding, multi-track paged audio, and real-time audio time remapping.

---

## Workspace Preview

<p align="center">
  <img src="docs/screenshots/workspace.png" alt="Kinetik Workspace" width="100%" />
</p>

## Dialogs & Workflow

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/keyboard_shortcuts.png" alt="Keyboard Shortcuts Editor" width="100%" /><br/>
      <sub><b>Keyboard Shortcuts Editor</b> — Interactive QWERTY layout, presets, conflict resolution, and persistent JSON bindings (<code>Ctrl+Alt+K</code>)</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/export_dialog.png" alt="Export Media Dialog" width="100%" /><br/>
      <sub><b>Zero-Copy Hardware Export</b> — H.264 / H.265 (HEVC), speed presets, Win32 file browser, and live FPS / ETA telemetry (<code>Ctrl+M</code>)</sub>
    </td>
  </tr>
</table>

---

## What's New in 0.2 Alpha

- **Redesigned workspace:** new layout, SVG icons rendered at exact pixel size, Source Sans Pro interface font, and restyled Timeline, Project, Program, Source, Tools and Audio Meters panels. Panels now scale together when the window is resized.
- **Text clips:** font, size, alignment, stroke, shadow and background, composited on the GPU.
- **Preferences:** saved settings for general, appearance, audio, playback, timeline, auto save and memory.
- **Timeline editing:** move several selected clips at once, across tracks, with linked clips kept together.
- **Drop-frame timecode:** `HH;MM;SS;FF` for 29.97 and 59.94 fps.

Not available yet: the Pen, Rectangle, Object Mask, Generative and Caption Tracks buttons are placeholders, and several Source monitor buttons (Play, Overwrite, Add Marker, Export Frame) have no action.

## Key Features

| Area | Highlights |
| :--- | :--- |
| **GPU Video Pipeline** | Zero-copy D3D11VA hardware decode (NV12/P010), VRAM surface pooling, FIFO forward playback prefetch, D3D11 compositor (Transform, Crop, Basic Color Grading, 2-pass Gaussian Blur, Blend Modes, Shutter Motion Blur), and honest dropped-frame telemetry. |
| **Zero-Copy Export** | Direct `D3D11 -> NVENC` (`AV_PIX_FMT_D3D11`) encoding for H.264 and H.265/HEVC without CPU readback or `sws_scale`, lockstep A/V interleaving for low memory use on long exports, `Quality` / `Balanced` / `Fast` presets, and multithreaded `libx264` / `libx265` fallback. |
| **Multi-Track Audio** | Automatic multi-stream container probing (`A1`, `A2`, `A3`...), single-pass waveform generation across all audio streams, bounded LRU `PagedAudioCache` (~48 MB cap per stream), N-clip link groups (`V1 + A1 + A2 + A3...`), `Alt+Click` single-track selection, and stream badges. |
| **Audio DSP & Speed Ramps** | Real-time Audio Time Remapping (Varispeed and WSOLA pitch-preserving), linear-time Volume/Pan/Lowpass/Highpass keyframes, Constant Power fades, and live audio scrubbing. |
| **Editing UI** | Docked dark studio workspace with pure-black separators, Effect Controls with Bezier keyframe & velocity graphs, Source/Program/Trim monitors, dynamic zoom/scroll rail, editable Keyboard Shortcuts, standalone SVG icons, and `.kproj` JSON project persistence. |

---

## Architecture

```mermaid
flowchart LR
    subgraph Video["Zero-Copy GPU Video Pipeline"]
        M["Media File (MP4/MKV/MOV)"] --> D["D3D11VA HW Decode (NV12/P010)"]
        D --> Pool["VRAM Surface Pool & LRU"]
        Pool --> Comp["D3D11 GPU Compositor"]
        Comp --> SC["SwapChain (Program Monitor)"]
        Comp --> NV["D3D11 NVENC (H.264 / HEVC)"]
    end

    subgraph Audio["Multi-Track Paged Audio Pipeline"]
        M --> Demux["FFmpeg Multi-Stream Audio"]
        Demux --> Page["PagedAudioCache (4s LRU Pages)"]
        Demux --> Peaks["Single-Pass Waveform Peaks"]
        Page --> Mix["RenderMixedAudioBlock (Varispeed / WSOLA / Biquad)"]
        Mix --> Out["WASAPI Output & Lockstep AAC Muxer"]
    end
```

---

## Requirements (Windows)

- Windows 10/11 (x64)
- Visual Studio 2022 Build Tools / MSVC (C++20)
- CMake 3.24+
- NVIDIA GPU with NVENC recommended (automatic software fallback when unavailable)

## Quick Start

### Pre-Built Binary
Download `Kinetik-v0.2-alpha-win64.zip` from the [v0.2-alpha release](https://github.com/BeratGul/Kinetik/releases/tag/v0.2-alpha), extract it, and run `Kinetik.exe`. If Windows reports a missing `VCRUNTIME140.dll` or `MSVCP140.dll`, install the [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe).

### Build from Source

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Target All
.\build\kinetik_tests.exe
.\build\Kinetik.exe
```

Dependencies (Dear ImGui, `nlohmann/json`, FFmpeg dev/runtime binaries) are fetched into `third_party/` automatically by `scripts/setup_deps.ps1`.

---

## License

Kinetik is free software under the [GNU General Public License version 3](LICENSE). Bundled components and their licences are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Kinetik is an independent project and is not affiliated with or endorsed by Adobe.

---

## Verification Summary (v0.2-alpha)

- **Unit & Integration Suite (`kinetik_tests.exe`):** `23/23` passed (time math, Bezier graph range freeze, commands & undo/redo, overlap-safe clip lookup, DSP & linear-time filters, GPU blur/crop/blend, D3D11VA zero-copy decode, unlimited-length paged audio, playback FIFO scheduling, keyboard shortcuts persistence, multi-track audio linking/mixing, text clips, preferences persistence, and zero-copy NVENC export).
- **1080p60 Zero-Copy Export Benchmark (measured on v0.1-alpha):** `hevc_nvenc` Fast reached **`546.2 fps`** (`zc=YES`, post-warmup) and `h264_nvenc` Balanced completed with `zc=YES`.
