# 🔥 Wildfire Video Editor

A high-performance, professional, native **Non-Linear Video Editor (NLE)** built from the ground up in **C++20**, **Qt 6**, **direct FFmpeg C APIs**, and **OpenGL/GLSL**. 

Designed for speed, zero playback latency, and a clean, modern editing workflow without web/Electron overhead or gimmicky AI bloat.

---

## ✨ Features & Architecture

### 🎬 Non-Linear Timeline & Precision Editing
- **Multi-Track Layering**: Unlimited Video (`V1`, `V2`, ...) and Audio (`A1`, `A2`, ...) layer tracks.
- **Track Controls**: Individual Track Mute (`M`), Solo (`S`), and Lock (`L`).
- **Essential Tools**:
  - **Selection Tool (<kbd>V</kbd>)**: Select, drag, and trim clip boundaries.
  - **Razor Tool (<kbd>C</kbd>)**: Precision cutting directly on the timeline canvas.
  - **Split at Playhead (<kbd>⌘B</kbd> / <kbd>Ctrl+B</kbd>)**.
  - **Copy (<kbd>⌘C</kbd>) / Paste (<kbd>⌘V</kbd>) / Duplicate (<kbd>⌘D</kbd>) / Delete (<kbd>⌫</kbd>)**.
  - **Mark In (<kbd>I</kbd>) & Mark Out (<kbd>O</kbd>)** range selector.
  - **Timeline Markers (<kbd>M</kbd>)**.
  - **Magnetic Snapping (<kbd>N</kbd>)**.
  - **Selective / On-Demand Linked Editing (<kbd>⌘L</kbd> / <kbd>⌘⇧L</kbd>)**: Edit video and audio tracks completely independently by default, or multi-select/link them together when needed.

### 🔄 Undo / Redo Command History (<kbd>⌘Z</kbd> / <kbd>⌘⇧Z</kbd>)
- Native `QUndoStack` state snapshots for zero-latency undoing and redoing of all cuts, trims, moves, property tweaks, track additions, and deletions.

### 🎞️ Transitions & Audio Crossfades
- **Fade In / Fade Out**: Duration controls (0.0s – 3.0s) with multiple transition types:
  - *Cross Dissolve*
  - *Dip to Black*
  - *Dip to White*
- **Visual Indicators**: Real-time dog-ear corner badges on timeline clips.
- **Real-Time Rendering**: Evaluated in GPU fragment shaders and baked during export.

### 📈 Motion & Keyframing Presets
- 1-click cinematic camera motion presets in the Clip Inspector:
  - **Zoom In**: Smooth dynamic camera push-in (`1.0x` $\rightarrow$ `1.35x`).
  - **Zoom Out**: Smooth camera pull-back (`1.35x` $\rightarrow$ `1.0x`).
  - **Pan Left → Right**: Horizontal tracking shot.
  - **Ken Burns**: Combined slow diagonal pan & zoom.
  - **Custom Timestamp Keyframing**: Smooth S-curve Bézier ease interpolation for position, scale, rotation, and opacity.

### ⏩ Per-Clip Speed Retiming & Reverse Playback
- **Speed Presets**: `0.25x Slow`, `0.5x Slow`, `1.0x Normal`, `2.0x Fast`, `4.0x Fast`.
- **Custom Speed Slider**: Smooth retiming with automatic clip timeline resizing.
- **Reverse Playback**: Reverses video & audio playback direction.

### 🎚️ Real-Time 48kHz Audio Engine & Dual Stereo VU Meters
- **Direct FFmpeg Audio Stream Decoding**: Decodes compressed audio streams and resamples to 48,000 Hz 32-bit Float Stereo PCM using `libswresample`.
- **Low-Latency System Output**: Powered by `QAudioSink`.
- **Ballistic RMS Stereo VU Meters**: True output decibel levels with peak hold indicators.
- **Clip Audio Controls**: Gain volume ($\pm 12\text{ dB}$) and stereo Pan ($-1.0$ to $+1.0$).

### 🎨 Real-Time Inspector & Primary Color Grading
- **2D Affine Transforms**: Position X/Y, Uniform Scale (10% to 400%), Rotation ($-180^\circ$ to $+180^\circ$), and Opacity (0% to 100%).
- **Primary Color Grading**:
  - Exposure ($\pm 1.0\text{ EV}$)
  - Contrast ($0.0$ to $2.0$)
  - Rec.709 Luma-Preserving Saturation ($0.0$ to $2.0$)
  - Color Temperature (Cool/Warm)
  - Color Tint (Green/Magenta)

### 📱 Multi-Format & Mobile Export Engine
- **Hardware-Accelerated Encoding**: MP4 (H.264), MOV (Apple ProRes), MKV (HEVC/H.265), and WebM (VP9).
- **Audio Stream Encoding**: High-fidelity AAC / Opus audio muxing.
- **Form Factors & Aspect Ratio Presets**:
  - **9:16 Vertical HD**: `1080 × 1920` (TikTok, Instagram Reels, YouTube Shorts)
  - **9:16 Mobile Lite**: `720 × 1280`
  - **9:16 4K Vertical UHD**: `2160 × 3840`
  - **1:1 Square**: `1080 × 1080` (Instagram / Social Posts)
  - **4:5 Portrait**: `1080 × 1350` (Instagram Feed)
  - **16:9 Widescreen**: `1920 × 1080` Full HD, `3840 × 2160` 4K UHD, `1280 × 720` HD
  - **21:9 UltraWide**: `2560 × 1080` Cinema
  - **4:3 Classic**: `1440 × 1080`

### 💾 Project Persistence
- Save and load projects via lightweight `.wildfire` JSON project files.

---

## ⌨️ Keyboard Shortcuts Reference

| Shortcut | Action |
| :--- | :--- |
| <kbd>Space</kbd> | Play / Pause Playback |
| <kbd>←</kbd> / <kbd>→</kbd> | Step 1 Frame Backward / Forward |
| <kbd>Home</kbd> / <kbd>End</kbd> | Jump to Timeline Start / End |
| <kbd>V</kbd> | Selection Tool |
| <kbd>C</kbd> | Razor (Cut) Tool |
| <kbd>⌘B</kbd> / <kbd>Ctrl+B</kbd> | Split Clip at Playhead |
| <kbd>⌫</kbd> / <kbd>Delete</kbd> | Delete Selected Clip |
| <kbd>⌘C</kbd> / <kbd>Ctrl+C</kbd> | Copy Selected Clip |
| <kbd>⌘V</kbd> / <kbd>Ctrl+V</kbd> | Paste Clip at Playhead |
| <kbd>⌘D</kbd> / <kbd>Ctrl+D</kbd> | Duplicate Selected Clip |
| <kbd>⌘Z</kbd> / <kbd>Ctrl+Z</kbd> | Undo |
| <kbd>⌘⇧Z</kbd> / <kbd>Ctrl+Y</kbd> | Redo |
| <kbd>⌘L</kbd> / <kbd>Ctrl+L</kbd> | Link / Unlink Selected Clips |
| <kbd>⌘⇧L</kbd> / <kbd>Ctrl+Shift+L</kbd> | Toggle Linked Selection |
| <kbd>N</kbd> | Toggle Magnetic Snapping |
| <kbd>I</kbd> | Mark In Point |
| <kbd>O</kbd> | Mark Out Point |
| <kbd>Alt+X</kbd> | Clear In/Out Points |
| <kbd>M</kbd> | Add Timeline Marker |
| <kbd>W</kbd> | Insert Media Pool Item at Playhead |
| <kbd>⌘I</kbd> / <kbd>Ctrl+I</kbd> | Import Media |
| <kbd>⌘E</kbd> / <kbd>Ctrl+E</kbd> | Export Video |
| <kbd>⌘S</kbd> / <kbd>Ctrl+S</kbd> | Save Project |
| <kbd>⌘⇧S</kbd> | Save Project As |
| <kbd>⌘O</kbd> / <kbd>Ctrl+O</kbd> | Open Project |
| <kbd>⌘N</kbd> / <kbd>Ctrl+N</kbd> | New Project |

---

## 🛠️ Building from Source

### Prerequisites
- **C++20 Compiler** (Clang 15+, GCC 12+, MSVC 2022+)
- **CMake 3.22+**
- **Qt 6** (`Core`, `Gui`, `Widgets`, `OpenGL`, `OpenGLWidgets`, `Multimedia`)
- **FFmpeg 6+ / 7+** (`libavformat`, `libavcodec`, `libavutil`, `libswscale`, `libswresample`)

### macOS Build Instructions

```bash
# 1. Install dependencies via Homebrew
brew install qt@6 ffmpeg cmake

# 2. Configure and build
cmake -B build -S . \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="/opt/homebrew/opt/qt;/opt/homebrew/opt/ffmpeg"

cmake --build build --config Release --parallel

# 3. (Optional) Bundle into standalone distributable macOS App
python3 bundle_mac.py
```

### Linux Build Instructions

```bash
# Ubuntu / Debian
sudo apt-get install build-essential cmake qt6-base-dev qt6-multimedia-dev libavformat-dev libavcodec-dev libswscale-dev libswresample-dev libavutil-dev

cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

---

## 📜 License
MIT License. Created by [Sawman24](https://github.com/Sawman24).
