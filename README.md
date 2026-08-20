# Wildfire Video Editor

A high-performance, native **Non-Linear Video Editing Workstation (NLE)** engineered in **C++20**, **Qt 6**, **direct FFmpeg C APIs**, and **OpenGL/GLSL**.

Designed for speed, zero-latency playback, and precision timeline workflows on macOS, Windows, and Linux.

---

## Key Features

### Timeline & Non-Linear Editing
- **Multi-Track Layering**: Unlimited Video (`V1`, `V2`, ...) and Audio (`A1`, `A2`, ...) tracks.
- **Track State Controls**: Individual Track Mute (`M`), Solo (`S`), and Lock (`L`).
- **Precision Edit Tools**:
  - **Selection Tool (<kbd>V</kbd>)**: Select, reposition, and trim clip head/tail handles.
  - **Razor Tool (<kbd>C</kbd>)**: Interactive sample-accurate cuts directly on the canvas.
  - **Split at Playhead (<kbd>⌘B</kbd> / <kbd>Ctrl+B</kbd>)**.
  - **Standard Editing Operations**: Copy (<kbd>⌘C</kbd>), Paste (<kbd>⌘V</kbd>), Duplicate (<kbd>⌘D</kbd>), and Delete (<kbd>⌫</kbd>).
  - **In / Out Point Range Marking (<kbd>I</kbd>, <kbd>O</kbd>, <kbd>Alt+X</kbd>)**.
  - **Timeline Markers (<kbd>M</kbd>)**.
  - **Magnetic Snapping (<kbd>N</kbd>)**.
  - **Independent Track Editing & Selective Linking (<kbd>⌘L</kbd> / <kbd>⌘⇧L</kbd>)**: Edit video and audio tracks independently by default, or multi-select and link them together on demand.

### History & Command Management
- **Full Undo / Redo Stack (<kbd>⌘Z</kbd> / <kbd>⌘⇧Z</kbd>)**: Native `QUndoStack` state snapshot architecture for instantaneous undo and redo across all timeline manipulations.

### Transitions & Crossfades
- **Fade In / Fade Out**: Duration controls (0.0s – 3.0s) with multiple transition curves:
  - *Cross Dissolve*
  - *Dip to Black*
  - *Dip to White*
- **Visual Canvas Feedback**: Dynamic corner dog-ear badges rendered directly on timeline clips.
- **Hardware Acceleration**: Evaluated in real-time GLSL fragment shaders and baked during export.

### Motion & Keyframe Animation
- **One-Click Motion Presets**:
  - **Zoom In**: Smooth camera push-in (`1.0x` $\rightarrow$ `1.35x`).
  - **Zoom Out**: Smooth camera pull-back (`1.35x` $\rightarrow$ `1.0x`).
  - **Pan Left → Right**: Smooth horizontal tracking motion.
  - **Ken Burns**: Combined diagonal pan and zoom.
  - **Custom Timestamp Keyframing**: S-curve Bézier ease interpolation for position, scale, rotation, and opacity.

### Speed Retiming & Direction
- **Speed Presets**: `0.25x Slow`, `0.5x Slow`, `1.0x Normal`, `2.0x Fast`, `4.0x Fast`.
- **Continuous Retiming**: Dynamic slider adjustments with automatic clip duration recalculation on the timeline canvas.
- **Reverse Playback**: Bidirectional playback for video and audio.

### 48 kHz Audio Engine & Stereo VU Monitoring
- **Direct FFmpeg Stream Decoding**: Real-time packet decoding and 48,000 Hz 32-bit Float Stereo PCM resampling via `libswresample`.
- **Low-Latency System Output**: Hardware speaker playback via `QAudioSink`.
- **Ballistic RMS Stereo VU Meters**: True output decibel levels with peak hold indicators.
- **Per-Clip Audio Adjustments**: Master gain volume ($\pm 12\text{ dB}$) and stereo Pan ($-1.0$ to $+1.0$).

### Real-Time Inspector & Primary Color Grading
- **2D Affine Transforms**: Position X/Y, Uniform Scale (10% to 400%), Rotation ($-180^\circ$ to $+180^\circ$), and Opacity (0% to 100%).
- **Primary Color Grading Controls**:
  - Exposure ($\pm 1.0\text{ EV}$)
  - Contrast ($0.0$ to $2.0$)
  - Rec.709 Luma-Preserving Saturation ($0.0$ to $2.0$)
  - Color Temperature (Cool/Warm)
  - Color Tint (Green/Magenta)

### Multi-Format & Mobile Export Pipeline
- **Supported Codecs & Containers**: MP4 (H.264), MOV (Apple ProRes), MKV (HEVC/H.265), and WebM (VP9) with AAC / Opus audio muxing.
- **Aspect Ratio & Resolution Presets**:
  - **Vertical / Mobile (9:16)**: `1080 × 1920` (TikTok, Reels, Shorts), `720 × 1280` (Lite), `2160 × 3840` (4K)
  - **Square (1:1)**: `1080 × 1080` (Social Posts)
  - **Portrait (4:5)**: `1080 × 1350` (Social Feeds)
  - **Widescreen (16:9)**: `1920 × 1080` (Full HD), `3840 × 2160` (4K UHD), `1280 × 720` (HD)
  - **Cinematic (21:9)**: `2560 × 1080` (UltraWide)
  - **Classic (4:3)**: `1440 × 1080`

### Project Persistence
- Save and load complete project states via structured `.wildfire` JSON project files.

---

## Keyboard Shortcuts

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
| <kbd>⌘⇧L</kbd> / <kbd>Ctrl+Shift+L</kbd> | Toggle Linked Selection Mode |
| <kbd>N</kbd> | Toggle Magnetic Snapping |
| <kbd>I</kbd> | Mark In Point |
| <kbd>O</kbd> | Mark Out Point |
| <kbd>Alt+X</kbd> | Clear In/Out Points |
| <kbd>M</kbd> | Add Timeline Marker |
| <kbd>W</kbd> | Insert Media Pool Clip at Playhead |
| <kbd>⌘I</kbd> / <kbd>Ctrl+I</kbd> | Import Media Files |
| <kbd>⌘E</kbd> / <kbd>Ctrl+E</kbd> | Export Video |
| <kbd>⌘S</kbd> / <kbd>Ctrl+S</kbd> | Save Project |
| <kbd>⌘⇧S</kbd> / <kbd>Ctrl+Shift+S</kbd> | Save Project As |
| <kbd>⌘O</kbd> / <kbd>Ctrl+O</kbd> | Open Project |
| <kbd>⌘N</kbd> / <kbd>Ctrl+N</kbd> | New Project |

---

## Building from Source

### Prerequisites
- **C++20 Compiler**: Clang 15+, GCC 12+, or MSVC 2022+
- **CMake**: Version 3.22 or higher
- **Qt 6**: `Core`, `Gui`, `Widgets`, `OpenGL`, `OpenGLWidgets`, `Multimedia`
- **FFmpeg**: `libavformat`, `libavcodec`, `libswscale`, `libswresample`, `libavutil`

### macOS
```bash
# Install dependencies via Homebrew
brew install qt@6 ffmpeg cmake

# Configure and compile
cmake -B build -S . \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="/opt/homebrew/opt/qt;/opt/homebrew/opt/ffmpeg"

cmake --build build --config Release --parallel

# (Optional) Create standalone macOS App Bundle
python3 bundle_mac.py
```

### Linux (Ubuntu / Debian)
```bash
# Install development packages
sudo apt-get update
sudo apt-get install -y build-essential cmake pkg-config \
  qt6-base-dev qt6-multimedia-dev libgl1-mesa-dev \
  libavformat-dev libavcodec-dev libswscale-dev libswresample-dev libavutil-dev

# Configure and compile
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

### Windows (MSVC)
```powershell
# Install FFmpeg via vcpkg
vcpkg install ffmpeg[avcodec,avformat,swscale,swresample,avutil]:x64-windows

# Configure and compile
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="C:/vcpkg/scripts/buildsystems/vcpkg.cmake"
cmake --build build --config Release --parallel
```

---

## License
MIT License. Developed by [Sawman24](https://github.com/Sawman24).
