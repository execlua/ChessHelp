<div align="center">

<img src="icons.png" width="115" height="115" alt="ChessHelp Pro" />

# ChessHelp Pro

### Real-time chess cheat for chess.com — Stockfish 19 WASM (NNUE)

**Hidden via SetWindowDisplayAffinity Made for larping chess**

[![Platform](https://img.shields.io/badge/Platform-Windows_•_macOS_•_Linux-0078D4.svg?style=flat-square&logo=googlechrome&logoColor=white)](README.md)
[![Engine](https://img.shields.io/badge/Engine-Stockfish_19_NNUE-2ea44f.svg?style=flat-square&logo=chess.com&logoColor=white)](README.md)
[![Stealth](https://img.shields.io/badge/Hiding-SetWindowDisplayAffinity-8A2BE2.svg?style=flat-square&logo=windows&logoColor=white)](README.md)
[![License](https://img.shields.io/badge/License-MIT_+_GPLv3-informational.svg?style=flat-square)](scripts/chess-rules.LICENSE)

<p align="center">
  <a href="#larping">Larping</a> •
  <a href="#features">Features</a> •
  <a href="#autoplay">Autoplay</a> •
  <a href="#installation">Installation</a> •
  <a href="#desktop-app">Desktop App</a> •
  <a href="#how-it-works">How It Works</a> •
  <a href="#configuration">Configuration</a> •
  <a href="#project-structure">Project Structure</a>
</p>

</div>

---

## Larping

This project is built with stealth as a core design goal. Masked as IDA Pro.

The native desktop app uses **`SetWindowDisplayAffinity`** (`WDA_EXCLUDEFROMCAPTURE`) paired with `WS_EX_LAYERED` across all of its windows — the main control form, dropdown popup lists (`ComboLBox`), the board square markers, and the guide line — making them **completely invisible (transparent, with no black box) to screen capture, screen share, and recording software**. They will not appear in OBS, Discord screen share, Zoom, Google Meet, or screenshots. Only you can see them on your physical monitor. 

The Desktop App has Keybinds to hide GUI or Larp infront of Someone.

**Desktop app keybinds:**


| Shortcut      | Effect                                                                                    |
| ------------- | ----------------------------------------------------------------------------------------- |
| `Ctrl+Alt+F7` | Hide the form but keep a small guide line on the board — for larping in front of someone |
| `Ctrl+Alt+F8` | Hide everything — form, markers, guide line all gone                                     |
| `Ctrl+Alt+F9` | Reload board position if the sync gets stuck                                              |

---

## Features

- Native desktop app with dark tournament-gold stealth UI and capture-excluded overlays (Windows)
- **Autoplay** with **Delayed** and **Randomized** timing modes, presets, and OS-level **Win32 Click** / **Win32 Drag** input (including pawn promotion selection)
- Multi-signal turn detection (only suggests/plays moves on your turn)
- Configurable search depth (1–30, default 11)
- Green board highlights over the Firefox window with a live best-move display
- Stockfish 19 Lite WASM (`scripts/stockfish.js` / `stockfish.wasm`) + native Stockfish x86-64 engine
- Full 6-field FEN generation with castling rights and mate detection

---

## Autoplay

Controlled directly from the desktop app (`Autoplay: OFF` / `Autoplay: ON`) alongside the `Start Analysis` / `Stop Analysis` button:

- **Input Methods**:
  - `Win32 Click (OS)` — sends real OS mouse clicks (`SendInput`) on the source square, destination square, and promotion piece when Firefox is focused.
  - `Win32 Drag (OS)` — performs a multi-step eased OS mouse drag from origin to destination square (plus promotion click when needed).
- **Timing Modes**:
  - `Delayed` — waits a configurable fixed delay in milliseconds (`Delay (ms)`, default `800`) before placing the best move.
  - `Randomized` — waits a random duration between `Min (ms)` and `Max (ms)` (default `450`–`1600`) and adds randomized sub-square cursor offsets and drag pacing.
- **Presets**:
  - `Natural (800 / 450-1600)`
  - `Fast (250 / 150-450)`
  - `Careful (1600 / 900-2800)`
  - `Custom` (automatically selected when editing `Delay`, `Min`, or `Max` inputs directly)

---

## Installation

### Extension

1. Open `about:debugging#/runtime/this-firefox`.
2. Click **Load Temporary Add-on** and select `manifest.json`.
3. Pin the Extension on Toolbar for better Accessibility

---

## Desktop App

The native desktop app runs Stockfish outside the browser with a modern dark capture-excluded GUI, board markers over the Firefox window, and optional OS-level Autoplay.

Build from source with MinGW `g++` or MSVC (`desktop.cpp`), or use the pre-built `native/idamcpserver.exe` alongside the `native/engine/` folder.

<details>
<summary><b>Building from source</b></summary>

**MinGW `g++` (MSYS2 / MinGW-w64):**

```powershell
# From the repository root
g++ -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -municode native/desktop.cpp -o native/idamcpserver.exe -mwindows -lws2_32 -lgdi32 -luser32 -ldwmapi -static-libgcc -static-libstdc++
```

**MSVC (`cl.exe`, Visual Studio C++ build tools):**

```powershell
# From the native/ directory
$vcvars = "C:\Program Files\Microsoft Visual Studio\...\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "call `"$vcvars`" && cl /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE desktop.cpp /link /SUBSYSTEM:WINDOWS /OUT:idamcpserver.exe user32.lib gdi32.lib ws2_32.lib dwmapi.lib"
```

</details>

<details>
<summary><b>How the desktop link works</b></summary>

1. Click the toolbar icon in Firefox and grant `127.0.0.1` permission.
2. The Firefox extension (`background.js`) polls `board-snapshot.js` for the current board FEN and viewport-scaled screen coordinates.
3. The FEN and geometry are sent to the desktop app over HTTP (`127.0.0.1:43871`).
4. The desktop app runs native Stockfish, draws capture-excluded markers over the Firefox window, and (if Autoplay is enabled) places moves using the configured method and delay.

</details>

---

## How It Works

**Browser mode** — content scripts read the chess.com board DOM, track game state with chess.js, and run Stockfish WASM in a Web Worker. Best moves appear as green highlights on the board with a score badge.

**Desktop mode** — the background script polls the content script for FEN and sends it to the desktop app over HTTP. The desktop app runs native Stockfish and draws capture-excluded markers over the Firefox window.

Turn detection uses multiple signals: Chess.com move highlights, active clock element, move-list ply count, and board matrix diffing between frames.

---

## Configuration

**Depth** — adjust via the slider in the panel (1–30), or change the default:

```javascript
var globalDepth = 11;
```

**Styling** — CSS variables in the `STYLES` constant in `main.js`:


| Variable          | Default                  | Purpose                             |
| ----------------- | ------------------------ | ----------------------------------- |
| `--cc-accent`     | `#d4a84b`                | Gold accent color                   |
| `--cc-success`    | `#22c55e`                | Green for best moves and highlights |
| `--cc-bg-primary` | `rgba(18, 18, 24, 0.95)` | Panel background                    |
| `--cc-eval-white` | `#e8e8e8`                | Eval bar white side                 |
| `--cc-eval-black` | `#2a2a35`                | Eval bar black side                 |

---

## Project Structure

```
ChessHelp/
├── manifest.json
├── icons.png
├── scripts/
│   ├── main.js              # Board/color DOM readers + gated panel/WASM utilities
│   ├── background.js        # Firefox board-link relay to desktop app
│   ├── chess-rules.js       # chess.js move validation library
│   ├── board-snapshot.js    # FEN tracking with full game state & coordinates
│   ├── stockfish.wasm       # Stockfish WASM binary
│   ├── stockfish.js         # Stockfish JS bootstrap
│   └── chess-rules.LICENSE
├── native/
│   ├── desktop.cpp          # Desktop app source (stealth Win32 GUI, Stockfish, Autoplay)
│   ├── idamcpserver.exe     # Pre-built Windows desktop executable
│   ├── main.cpp             # Legacy native-messaging overlay source
│   └── engine/stockfish/    # Stockfish native binary + GPL license
└── README.md
```

---

## License

- Stockfish — GNU General Public License v3
- chess.js — BSD (see `scripts/chess-rules.LICENSE`)
- Extension code — MIT
