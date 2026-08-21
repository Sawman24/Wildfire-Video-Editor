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
  - **Magnetic Snapping (<kbd>S</kbd> / <kbd>N</kbd>)**.
  - **Independent Track Editing & Selective Linking (<kbd>⌘L</kbd> / <kbd>⌘⇧L</kbd>)**: Edit video and audio tracks independently by default, or multi-select and link them together on demand.

### Multi-Format Video & Still Image Support
- **Video Formats**: MP4, MOV, MKV, AVI, WebM.
- **Image & Photo Formats**: PNG (with alpha transparency), JPEG/JPG, WEBP, BMP, TIFF, and GIF.
- **Media Pool Drag-and-Drop**: Drag any imported video, audio, or photo asset directly onto any timeline track at any timestamp.

### Real-Time OpenGL Multi-Layer Compositing
- **Hardware-Accelerated GLSL Rendering**: Instantaneous multi-track layer compositing with 60 FPS playback.
- **Alpha & Opacity Blending**: Smooth, real-time opacity fading (0% to 100%) for overlays, picture-in-picture, logos, and dissolved transitions.
- **2D Affine Transforms**: Position X/Y, Uniform Scale (10% to 400%), and Rotation ($-180^\circ$ to $+180^\circ$).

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

## Keyboard Shortcuts & Mouse Controls

### 1. Clip & Track Selection
| Shortcut / Action | Function | Description |
| :--- | :--- | :--- |
| <kbd>Click</kbd> on Clip | **Single Clip Select** | Selects an individual clip and updates the Inspector. |
| <kbd>Shift</kbd> + <kbd>Click</kbd> | **Multi-Track Multi-Select** | Selects multiple independent clips across any track simultaneously. |
| <kbd>Ctrl</kbd> / <kbd>⌘</kbd> + <kbd>Click</kbd> | **Toggle Multi-Select** | Adds or removes individual clips from the current multi-selection. |
| <kbd>Click</kbd> on Empty Track | **Deselect All** | Clears all active clip selections. |
| <kbd>⌘L</kbd> / <kbd>Ctrl+L</kbd> | **Link / Unlink Selected** | Groups selected video and audio clips together for synchronized movement. |
| <kbd>⌘⇧L</kbd> / <kbd>Ctrl+Shift+L</kbd> | **Toggle Linked Selection** | Toggles global linked selection mode on or off. |

### 2. Timeline Navigation & Scrolling
| Shortcut / Action | Function | Description |
| :--- | :--- | :--- |
| **Trackpad 2-Finger Swipe** | **Horizontal Scroll** | Smooth native horizontal side-to-side canvas scrolling. |
| **Mouse Wheel** | **Horizontal Scroll** | Rolls the timeline viewport side-to-side. |
| **Bottom Scrollbar** | **Scrollbar Drag** | Interactive handle to pan across long projects. |
| **Middle-Click + Drag** | **Pan Canvas (Hand Tool)** | Grab and drag anywhere on the timeline to scroll freely. |
| <kbd>Alt</kbd> / <kbd>Option</kbd> + **Left-Drag** | **Pan Canvas (Hand Tool)** | Alternative pan gesture for standard mice and trackpads. |
| <kbd>Ctrl</kbd> / <kbd>⌘</kbd> + **Mouse Wheel** | **Cursor-Anchored Zoom** | Precision zoom in/out centered directly under the mouse pointer. |
| <kbd>+</kbd> / <kbd>=</kbd> or <kbd>Ctrl++</kbd> | **Zoom In** | Expands timeline time resolution. |
| <kbd>-</kbd> or <kbd>Ctrl+-</kbd> | **Zoom Out** | Contracts timeline time resolution. |
| <kbd>Ctrl+0</kbd> / <kbd>⌘0</kbd> | **Fit to Window** | Resets zoom to display the full timeline project duration. |
| <kbd>Home</kbd> | **Jump to Start** | Moves playhead to 00:00:00:00. |
| <kbd>End</kbd> | **Jump to End** | Moves playhead to the end of the project duration. |
| <kbd>←</kbd> / <kbd>→</kbd> | **Step Frame** | Steps playhead 1 frame backward / forward. |

### 3. Editing & Trimming Tools
| Shortcut / Action | Function | Description |
| :--- | :--- | :--- |
| <kbd>V</kbd> | **Selection Tool** | Default cursor for moving clips and dragging trim handles. |
| <kbd>C</kbd> / <kbd>R</kbd> / <kbd>B</kbd> | **Razor (Cut) Tool** | Slices any clip under the mouse cursor with a single click. |
| <kbd>⌘B</kbd> / <kbd>Ctrl+B</kbd> | **Split at Playhead** | Cuts the active clip(s) directly at current playhead position. |
| <kbd>⌫</kbd> / <kbd>Delete</kbd> | **Delete Selected** | Removes selected clip(s) from the timeline. |
| <kbd>⌘C</kbd> / <kbd>Ctrl+C</kbd> | **Copy Clip** | Copies selected clip to clipboard. |
| <kbd>⌘V</kbd> / <kbd>Ctrl+V</kbd> | **Paste at Playhead** | Pastes clipboard clip at current playhead time. |
| <kbd>⌘D</kbd> / <kbd>Ctrl+D</kbd> | **Duplicate Clip** | Duplicates selected clip directly adjacent on the timeline. |
| <kbd>[</kbd> | **Snap to Previous (Left)** | Snaps selected clip(s) flush to the end of the closest track or clip to the left. |
| **Drag Left / Right Clip Edge** | **Trim Head / Tail** | Adjusts in-point or out-point handles without shifting media offset. |
| <kbd>S</kbd> / <kbd>N</kbd> | **Toggle Snapping** | Toggles magnetic snapping to clip edges, playhead, and markers. |

### 4. Media Pool & Drag-and-Drop
| Action | Function | Description |
| :--- | :--- | :--- |
| **Drag from Media Pool** | **Timeline Insert** | Drag any video, audio, or photo from the Media Pool list directly onto any track. |
| **Drag from OS Explorer / Finder** | **Direct Import & Insert** | Drop media files directly from your desktop onto the timeline canvas. |
| <kbd>W</kbd> | **Insert Active Media** | Inserts currently highlighted Media Pool asset at playhead. |
| **Double-Click Media Pool Item** | **Preview Media** | Loads asset into viewport monitor. |

### 5. Playback & In/Out Ranges
| Shortcut | Action |
| :--- | :--- |
| <kbd>Space</kbd> / <kbd>K</kbd> | Play / Pause Playback |
| <kbd>J</kbd> | Shuttle Rewind (Reverse Speed Step) |
| <kbd>L</kbd> | Shuttle Forward (Fast-Forward Speed Step) |
| <kbd>I</kbd> | Mark In Point at Playhead |
| <kbd>O</kbd> | Mark Out Point at Playhead |
| <kbd>Alt+X</kbd> / <kbd>Option+X</kbd> | Clear In/Out Range Points |
| <kbd>M</kbd> | Add Timeline Marker at Playhead |
| <kbd>F</kbd> / <kbd>F11</kbd> | Toggle Fullscreen Viewport |

### 6. Project & Application Management
| Shortcut | Action |
| :--- | :--- |
| <kbd>⌘Z</kbd> / <kbd>Ctrl+Z</kbd> | Undo Timeline Action |
| <kbd>⌘⇧Z</kbd> / <kbd>Ctrl+Y</kbd> | Redo Timeline Action |
| <kbd>⌘I</kbd> / <kbd>Ctrl+I</kbd> | Import Media Files... |
| <kbd>⌘E</kbd> / <kbd>Ctrl+E</kbd> | Open Export Video Dialog... |
| <kbd>⌘S</kbd> / <kbd>Ctrl+S</kbd> | Save Project |
| <kbd>⌘⇧S</kbd> / <kbd>Ctrl+Shift+S</kbd> | Save Project As... |
| <kbd>⌘O</kbd> / <kbd>Ctrl+O</kbd> | Open Project... |
| <kbd>⌘N</kbd> / <kbd>Ctrl+N</kbd> | Create New Project |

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
# Configure and compile
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel

# (Optional) Create standalone Windows Portable Bundle
python bundle_win.py
```

---

## License
MIT License. Developed by [Sawman24](https://github.com/Sawman24).
