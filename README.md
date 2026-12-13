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
  <a href="#-stealth">Stealth</a> •
  <a href="#-features">Features</a> •
  <a href="#-installation">Installation</a> •
  <a href="#%EF%B8%8F-desktop-app">Desktop App</a> •
  <a href="#-how-it-works">How It Works</a> •
  <a href="#-configuration">Configuration</a> •
  <a href="#-project-structure">Project Structure</a>
</p>

</div>

---

## Larping

This project is built with stealth as a core design goal. Masked as IDA Pro.

The native desktop app uses **`SetWindowDisplayAffinity`** to make all of its windows — the control form, the board square markers, and the guide line — **completely invisible to screen capture, screen share, and recording software**. They will not appear in OBS, Discord screen share, Zoom, Google Meet, or any other capture source. Only you can see them on your physical monitor. 

The Desktop App has Keybinds to hide GUI or Larp infront of Someone.

**Desktop app keybinds:**


| Shortcut      | Effect                                                                                    |
| ------------- | ----------------------------------------------------------------------------------------- |
| `Ctrl+Alt+F7` | Hide the form but keep a small guide line on the board — for larping in front of someone |
| `Ctrl+Alt+F8` | Hide everything — form, markers, guide line all gone                                     |
| `Ctrl+Alt+F9` | Reload board position if the sync gets stuck                                              |

---

## Features

- Stockfish 19 Lite WASM with NNUE neural network evaluation
- Multi-signal turn detection (only suggests moves on your turn)
- Configurable search depth (1–30, default 11)
- Green board highlights with live on-board score badge
- Evaluation bar (White's perspective) and player-relative score
- Native desktop app with capture-excluded overlay (Windows)
- OS-aware keybinds for Windows, Linux, and macOS
- Full 6-field FEN generation with castling rights and mate detection

---

## Installation

### Extension

1. Open `about:debugging#/runtime/this-firefox`.
2. Click **Load Temporary Add-on** and select `manifest.json`.
3. Pin the Extension on Toolbar for better Accessibility

---

## Desktop App

The native desktop app runs Stockfish outside the browser with capture-excluded board markers over the Firefox window.

Build from source with MSVC (`desktop.cpp`) or use the pre-built executable. Place it in `native/` alongside the `engine/` folder.

<details>
<summary><b>Building from source</b></summary>

Requires Visual Studio with C++ build tools:

```powershell
# From the native/ directory
$vcvars = "C:\Program Files\Microsoft Visual Studio\...\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "call `"$vcvars`" && cl /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE desktop.cpp /link /SUBSYSTEM:WINDOWS /OUT:idamcpserver.exe user32.lib gdi32.lib ws2_32.lib"
```

</details>

<details>
<summary><b>How the desktop link works</b></summary>

1. The Firefox extension (`background.js`) polls `board-snapshot.js` for the current board FEN.
2. The FEN is sent to the desktop app over HTTP (localhost port 43871).
3. The desktop app runs native Stockfish and returns the best move.
4. Capture-excluded Win32 markers are drawn over the board squares in the Firefox window.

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
ChessLearn/
├── manifest.json
├── icons.png
├── scripts/
│   ├── main.js              # UI panel + WASM Stockfish analysis
│   ├── background.js        # Firefox board-link to desktop app
│   ├── chess-rules.js       # chess.js move validation library
│   ├── board-snapshot.js    # FEN tracking with full game state
│   ├── stockfish.wasm       # Stockfish WASM binary
│   ├── stockfish.js         # Stockfish JS bootstrap
│   └── chess-rules.LICENSE
├── native/
│   ├── desktop.cpp          # Desktop app source (Win32 + native Stockfish)
│   ├── main.cpp             # Overlay app source (native messaging)
│   └── engine/stockfish/    # Stockfish native binary + GPL license
└── README.md
```

---

## License

- Stockfish — GNU General Public License v3
- chess.js — BSD (see `scripts/chess-rules.LICENSE`)
- Extension code — MIT
