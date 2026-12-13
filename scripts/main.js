/**
 * Chesshelp Pro v3.0 - Premium Chess Analysis Extension
 * Features:
 * - Stockfish 19 Lite WASM (NNUE) engine with fallback
 * - OS-aware keybinds:
 *   • Hide GUI only: Ctrl+Shift+0 (Windows/Linux) / Control+Command+0 (macOS)
 * - Multi-signal turn detection (only suggests on player's turn)
 * - Green board highlights with live on-board +score badge
 * - Full 6-field FEN generation with castling rights & mate score support
 */

var helperRunning = false;
var panelOnlyHidden = false;
var keybindsListenerRegistered = false;
var globalDepth = 11;
var engine = null;
var getPlays = null;
var latestScoreText = '+0.0';
var cachedStockfishJs = null;
var cachedStockfishWasm = null;
var requestReanalysis = null;

const STARTING_FEN_PLACEMENT = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR';

// Design tokens - Premium Tournament Theme
const STYLES = `
  /* Import fonts */
  @import url('https://fonts.googleapis.com/css2?family=JetBrains+Mono:wght@400;600;700&family=Inter:wght@400;500;600;700&display=swap');

  /* CSS Variables */
  :root {
    --cc-bg-primary: rgba(18, 18, 24, 0.95);
    --cc-bg-secondary: rgba(30, 30, 40, 0.9);
    --cc-bg-glass: rgba(255, 255, 255, 0.03);
    --cc-accent: #d4a84b;
    --cc-accent-hover: #e6bc5f;
    --cc-accent-glow: rgba(212, 168, 75, 0.4);
    --cc-text-primary: #f0f0f5;
    --cc-text-secondary: #9a9aaa;
    --cc-text-muted: #666677;
    --cc-border: rgba(255, 255, 255, 0.08);
    --cc-success: #22c55e;
    --cc-success-bright: #4ade80;
    --cc-danger: #f87171;
    --cc-eval-white: #e8e8e8;
    --cc-eval-black: #2a2a35;
  }

  /* Main Panel Container */
  .cc-panel {
    position: fixed;
    top: 80px;
    right: 20px;
    width: 320px;
    background: var(--cc-bg-primary);
    border: 1px solid var(--cc-border);
    border-radius: 16px;
    padding: 0;
    font-family: 'Inter', -apple-system, BlinkMacSystemFont, sans-serif;
    z-index: 999999;
    box-shadow:
      0 25px 50px -12px rgba(0, 0, 0, 0.5),
      0 0 0 1px rgba(255, 255, 255, 0.05) inset;
    backdrop-filter: blur(20px);
    -webkit-backdrop-filter: blur(20px);
    overflow: hidden;
    transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
  }

  .cc-panel.cc-hidden {
    display: none !important;
    visibility: hidden !important;
    opacity: 0 !important;
    pointer-events: none !important;
  }

  .cc-panel:hover {
    box-shadow:
      0 25px 50px -12px rgba(0, 0, 0, 0.6),
      0 0 0 1px rgba(255, 255, 255, 0.08) inset,
      0 0 40px rgba(212, 168, 75, 0.1);
  }

  /* Panel Header */
  .cc-header {
    background: linear-gradient(135deg, var(--cc-bg-secondary) 0%, var(--cc-bg-glass) 100%);
    padding: 12px 16px;
    border-bottom: 1px solid var(--cc-border);
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    cursor: move;
    touch-action: none;
  }

  .cc-logo {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }

  .cc-logo-icon {
    width: 24px;
    height: 24px;
    background: linear-gradient(135deg, var(--cc-accent) 0%, #b8942f 100%);
    border-radius: 5px;
    display: flex;
    align-items: center;
    justify-content: center;
    font-size: 14px;
    box-shadow: 0 2px 8px var(--cc-accent-glow);
  }

  .cc-logo-text {
    font-size: 14px;
    font-weight: 700;
    color: var(--cc-text-primary);
    letter-spacing: -0.3px;
    white-space: nowrap;
  }

  .cc-logo-text span {
    color: var(--cc-accent);
  }

  .cc-status-badge {
    display: flex;
    align-items: center;
    gap: 5px;
    font-size: 10px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.3px;
    padding: 3px 8px;
    border-radius: 20px;
    background: var(--cc-bg-glass);
    border: 1px solid var(--cc-border);
    transition: all 0.3s ease;
  }

  .cc-status-badge .dot {
    width: 5px;
    height: 5px;
    border-radius: 50%;
    background: var(--cc-text-muted);
    transition: all 0.3s ease;
  }

  .cc-status-badge.active {
    background: rgba(74, 222, 128, 0.15);
    border-color: rgba(74, 222, 128, 0.4);
  }

  .cc-status-badge.active .dot {
    background: var(--cc-success-bright);
    box-shadow: 0 0 8px var(--cc-success-bright);
    animation: pulse 2s infinite;
  }

  .cc-status-badge.active #cc-status-text {
    color: var(--cc-success-bright);
  }

  @keyframes pulse {
    0%, 100% { opacity: 1; transform: scale(1); }
    50% { opacity: 0.7; transform: scale(1.2); }
  }

  /* Player Color Indicator */
  .cc-header-right {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }

  .cc-player-indicator {
    display: flex;
    align-items: center;
    gap: 3px;
    padding: 3px 6px;
    background: var(--cc-bg-glass);
    border: 1px solid var(--cc-border);
    border-radius: 5px;
    font-size: 10px;
  }

  .cc-player-indicator .cc-piece {
    font-size: 12px;
    line-height: 1;
  }

  .cc-player-indicator .cc-color-text {
    color: var(--cc-text-primary);
    font-weight: 600;
  }

  .cc-player-indicator.white {
    border-color: rgba(255, 255, 255, 0.2);
  }

  .cc-player-indicator.white .cc-piece {
    color: #ffffff;
    text-shadow: 0 0 4px rgba(255, 255, 255, 0.5);
  }

  .cc-player-indicator.black {
    border-color: rgba(100, 100, 100, 0.3);
  }

  .cc-player-indicator.black .cc-piece {
    color: #1a1a1a;
    background: #333;
    border-radius: 2px;
    padding: 0 2px;
  }

  /* Panel Body */
  .cc-body {
    padding: 20px;
  }

  /* Toggle Button */
  .cc-toggle-wrapper {
    margin-bottom: 20px;
  }

  .cc-toggle {
    width: 100%;
    padding: 14px 24px;
    border: none;
    border-radius: 10px;
    font-family: 'Inter', sans-serif;
    font-size: 14px;
    font-weight: 600;
    cursor: pointer;
    transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 8px;
    position: relative;
    overflow: hidden;
  }

  .cc-toggle::before {
    content: '';
    position: absolute;
    top: 0;
    left: -100%;
    width: 100%;
    height: 100%;
    background: linear-gradient(90deg, transparent, rgba(255,255,255,0.2), transparent);
    transition: left 0.5s ease;
  }

  .cc-toggle:hover::before {
    left: 100%;
  }

  .cc-toggle.start {
    background: linear-gradient(135deg, var(--cc-accent) 0%, #b8942f 100%);
    color: #1a1a1a;
    box-shadow: 0 4px 15px var(--cc-accent-glow);
  }

  .cc-toggle.start:hover {
    background: linear-gradient(135deg, var(--cc-accent-hover) 0%, var(--cc-accent) 100%);
    transform: translateY(-1px);
    box-shadow: 0 6px 20px var(--cc-accent-glow);
  }

  .cc-toggle.start:active {
    transform: translateY(0);
  }

  .cc-toggle.stop {
    background: linear-gradient(135deg, #dc2626 0%, #b91c1c 100%);
    color: white;
    box-shadow: 0 4px 15px rgba(220, 38, 38, 0.3);
  }

  .cc-toggle.stop:hover {
    background: linear-gradient(135deg, #ef4444 0%, #dc2626 100%);
    transform: translateY(-1px);
  }

  .cc-toggle:disabled {
    opacity: 0.6;
    cursor: not-allowed;
    transform: none !important;
  }

  /* Depth Control */
  .cc-depth-control {
    margin-bottom: 20px;
  }

  .cc-control-label {
    display: flex;
    align-items: center;
    justify-content: space-between;
    margin-bottom: 10px;
  }

  .cc-control-label span {
    font-size: 12px;
    font-weight: 500;
    color: var(--cc-text-secondary);
    text-transform: uppercase;
    letter-spacing: 0.5px;
  }

  .cc-depth-value {
    font-family: 'JetBrains Mono', monospace;
    font-size: 14px;
    font-weight: 600;
    color: var(--cc-accent);
    background: rgba(212, 168, 75, 0.1);
    padding: 2px 10px;
    border-radius: 6px;
  }

  .cc-slider-container {
    position: relative;
    height: 6px;
    background: var(--cc-bg-secondary);
    border-radius: 3px;
    overflow: visible;
  }

  .cc-slider-fill {
    position: absolute;
    top: 0;
    left: 0;
    height: 100%;
    background: linear-gradient(90deg, var(--cc-accent) 0%, var(--cc-accent-hover) 100%);
    border-radius: 3px;
    transition: width 0.1s ease;
  }

  .cc-slider {
    position: absolute;
    top: 50%;
    left: 0;
    transform: translateY(-50%);
    width: 100%;
    height: 24px;
    -webkit-appearance: none;
    appearance: none;
    background: transparent;
    cursor: pointer;
  }

  .cc-slider::-webkit-slider-thumb {
    -webkit-appearance: none;
    width: 18px;
    height: 18px;
    background: linear-gradient(135deg, #fff 0%, #e0e0e0 100%);
    border-radius: 50%;
    cursor: pointer;
    box-shadow: 0 2px 8px rgba(0, 0, 0, 0.3), 0 0 0 2px var(--cc-accent);
    transition: all 0.2s ease;
  }

  .cc-slider::-webkit-slider-thumb:hover {
    transform: scale(1.1);
    box-shadow: 0 2px 12px rgba(0, 0, 0, 0.4), 0 0 0 3px var(--cc-accent);
  }

  .cc-slider::-moz-range-thumb {
    width: 18px;
    height: 18px;
    background: linear-gradient(135deg, #fff 0%, #e0e0e0 100%);
    border-radius: 50%;
    cursor: pointer;
    border: none;
    box-shadow: 0 2px 8px rgba(0, 0, 0, 0.3), 0 0 0 2px var(--cc-accent);
  }

  .cc-depth-hints {
    display: flex;
    justify-content: space-between;
    margin-top: 8px;
    font-size: 10px;
    color: var(--cc-text-muted);
  }

  /* Best Move Display */
  .cc-move-display {
    background: var(--cc-bg-secondary);
    border-radius: 12px;
    padding: 16px;
    border: 1px solid var(--cc-border);
    transition: all 0.3s ease;
  }

  .cc-move-header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    margin-bottom: 12px;
  }

  .cc-move-header-left {
    display: flex;
    align-items: center;
    gap: 8px;
  }

  .cc-move-header svg {
    width: 16px;
    height: 16px;
    color: var(--cc-success-bright);
  }

  .cc-move-header span {
    font-size: 11px;
    font-weight: 600;
    color: var(--cc-text-secondary);
    text-transform: uppercase;
    letter-spacing: 0.5px;
  }

  .cc-turn-pill {
    font-family: 'JetBrains Mono', monospace;
    font-size: 10px;
    font-weight: 600;
    padding: 2px 6px;
    border-radius: 4px;
    background: rgba(255, 255, 255, 0.05);
    color: var(--cc-text-secondary);
    text-transform: none !important;
  }

  .cc-turn-pill.my-turn {
    background: rgba(34, 197, 94, 0.15);
    color: var(--cc-success-bright);
    border: 1px solid rgba(34, 197, 94, 0.3);
  }

  .cc-best-move {
    font-family: 'JetBrains Mono', monospace;
    font-size: 22px;
    font-weight: 600;
    color: var(--cc-text-primary);
    text-align: center;
    padding: 12px;
    background: var(--cc-bg-glass);
    border-radius: 8px;
    letter-spacing: 1.5px;
    min-height: 54px;
    display: flex;
    align-items: center;
    justify-content: center;
    transition: all 0.3s ease;
  }

  .cc-best-move.calculating {
    color: var(--cc-text-muted);
    font-size: 16px;
    animation: shimmer 1.5s infinite;
  }

  @keyframes shimmer {
    0% { opacity: 0.5; }
    50% { opacity: 1; }
    100% { opacity: 0.5; }
  }

  .cc-best-move.ready {
    color: var(--cc-success-bright);
    text-shadow: 0 0 20px rgba(34, 197, 94, 0.4);
  }

  /* Eval Bar */
  .cc-eval-container {
    margin-top: 16px;
  }

  .cc-eval-bar {
    height: 22px;
    background: var(--cc-eval-black);
    border-radius: 11px;
    overflow: hidden;
    position: relative;
  }

  .cc-eval-fill {
    position: absolute;
    top: 0;
    left: 0;
    height: 100%;
    background: linear-gradient(90deg, var(--cc-eval-white) 0%, #c0c0c0 100%);
    transition: width 0.5s cubic-bezier(0.4, 0, 0.2, 1);
    border-radius: 11px;
  }

  .cc-eval-value {
    position: absolute;
    right: 8px;
    top: 50%;
    transform: translateY(-50%);
    font-family: 'JetBrains Mono', monospace;
    font-size: 11px;
    font-weight: 600;
    color: var(--cc-text-primary);
    text-shadow: 0 1px 2px rgba(0, 0, 0, 0.5);
  }

  /* Move Arrow Indicator */
  .cc-arrow-indicator {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 8px;
    margin-top: 12px;
    padding: 8px;
    background: rgba(34, 197, 94, 0.06);
    border-radius: 8px;
    border: 1px dashed rgba(34, 197, 94, 0.3);
  }

  .cc-arrow-indicator span {
    font-family: 'JetBrains Mono', monospace;
    font-size: 12px;
    color: var(--cc-success-bright);
  }

  /* Footer */
  .cc-footer {
    padding: 10px 16px;
    background: var(--cc-bg-glass);
    border-top: 1px solid var(--cc-border);
    display: flex;
    flex-direction: column;
    gap: 8px;
  }

  .cc-footer-top {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 6px;
  }

  .cc-footer span {
    font-size: 10px;
    color: var(--cc-text-muted);
  }

  .cc-footer span strong {
    color: var(--cc-accent);
    font-weight: 600;
  }

  .cc-os-badge {
    font-family: 'Inter', sans-serif;
    font-size: 9px !important;
    font-weight: 600;
    padding: 2px 6px;
    border-radius: 4px;
    background: rgba(212, 168, 75, 0.12);
    border: 1px solid rgba(212, 168, 75, 0.3);
    color: var(--cc-accent) !important;
    letter-spacing: 0.3px;
    white-space: nowrap;
  }

  .cc-keybinds-bar {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
    padding-top: 6px;
    border-top: 1px solid rgba(255, 255, 255, 0.04);
  }

  .cc-keybind-item {
    display: flex;
    align-items: center;
    gap: 5px;
  }

  .cc-keybind-label {
    font-size: 10px;
    color: var(--cc-text-muted);
    white-space: nowrap;
  }

  .cc-hotkey-hint {
    font-family: 'JetBrains Mono', monospace;
    font-size: 9px;
    padding: 2px 5px;
    border-radius: 4px;
    background: rgba(255, 255, 255, 0.05);
    border: 1px solid var(--cc-border);
    color: var(--cc-text-secondary);
    white-space: nowrap;
  }

  /* Highlight Squares - Green Theme + On-Board Score */
  .help-highlight {
    position: absolute;
    border-radius: 4px;
    pointer-events: none;
    z-index: 100;
    transition: all 0.25s cubic-bezier(0.4, 0, 0.2, 1) !important;
  }

  .help-highlight.from-square {
    background: radial-gradient(circle, rgba(34, 197, 94, 0.45) 0%, rgba(34, 197, 94, 0.18) 70%, transparent 100%) !important;
    box-shadow: inset 0 0 0 3px #22c55e, 0 0 14px rgba(34, 197, 94, 0.45) !important;
    animation: highlightPulse 2s infinite;
  }

  .help-highlight.to-square {
    background: radial-gradient(circle, rgba(34, 197, 94, 0.55) 0%, rgba(34, 197, 94, 0.25) 70%, transparent 100%) !important;
    box-shadow: inset 0 0 0 3px #22c55e, 0 0 18px rgba(34, 197, 94, 0.65) !important;
    animation: highlightPulse 2s infinite 0.5s;
    display: flex;
    align-items: flex-start;
    justify-content: flex-end;
  }

  .cc-board-score {
    font-family: 'JetBrains Mono', monospace;
    font-size: 11px;
    font-weight: 700;
    color: #4ade80;
    background: rgba(10, 16, 12, 0.92);
    border: 1px solid rgba(34, 197, 94, 0.8);
    border-radius: 5px;
    padding: 1px 5px;
    margin: 2px;
    line-height: 1.25;
    white-space: nowrap;
    box-shadow: 0 2px 6px rgba(0, 0, 0, 0.65);
    pointer-events: none;
    z-index: 102;
    letter-spacing: -0.3px;
  }

  @keyframes highlightPulse {
    0%, 100% {
      opacity: 1;
      transform: scale(1);
    }
    50% {
      opacity: 0.82;
      transform: scale(1.02);
    }
  }

  /* Responsive */
  @media (max-width: 768px) {
    .cc-panel {
      width: calc(100% - 40px);
      right: 20px;
      left: 20px;
      top: auto;
      bottom: 20px;
    }
  }
`;

// Create and inject styles
function injectStyles() {
  if (document.getElementById('cc-styles')) return;
  const styleEl = document.createElement('style');
  styleEl.id = 'cc-styles';
  styleEl.textContent = STYLES;
  document.head.appendChild(styleEl);
}

/**
 * Parse the current <wc-chess-board> DOM into an 8x8 matrix and FEN placement string.
 * Returns { fenPlacement, matrix, isValid }
 * matrix[0] is rank 8, matrix[7] is rank 1; col 0 is file 'a', col 7 is file 'h'.
 */
function readBoardState() {
  const board = document.querySelector('wc-chess-board');
  if (!board) {
    return { fenPlacement: '', matrix: null, isValid: false };
  }

  const matrix = Array.from({ length: 8 }, () => Array(8).fill(null));
  const pieceEls = board.querySelectorAll('.piece');

  let hasWhiteKing = false;
  let hasBlackKing = false;

  for (const el of pieceEls) {
    // Ignore ghost/dragging clones if duplicated
    const classes = Array.from(el.classList);
    let pieceCode = null;
    let file = null;
    let rank = null;

    for (const c of classes) {
      if (c.length === 2 && (c[0] === 'w' || c[0] === 'b') && 'prnbqkPRNBQK'.includes(c[1])) {
        pieceCode = c[0] === 'b' ? c[1].toLowerCase() : c[1].toUpperCase();
      } else if (c.startsWith('square-')) {
        const sq = c.slice(7);
        if (sq.length === 2) {
          const fChar = sq[0];
          const rChar = sq[1];
          if (fChar >= '1' && fChar <= '8') {
            file = parseInt(fChar, 10);
          } else if (fChar >= 'a' && fChar <= 'h') {
            file = fChar.charCodeAt(0) - 96;
          }
          if (rChar >= '1' && rChar <= '8') {
            rank = parseInt(rChar, 10);
          }
        }
      }
    }

    if (pieceCode && file && rank) {
      const rowIdx = 8 - rank;
      const colIdx = file - 1;
      // If two pieces momentarily share a square during capture animation, mark invalid for this tick
      if (matrix[rowIdx][colIdx] !== null) {
        return { fenPlacement: '', matrix: null, isValid: false };
      }
      matrix[rowIdx][colIdx] = pieceCode;
      if (pieceCode === 'K') hasWhiteKing = true;
      if (pieceCode === 'k') hasBlackKing = true;
    }
  }

  if (!hasWhiteKing || !hasBlackKing) {
    return { fenPlacement: '', matrix: null, isValid: false };
  }

  const ranks = [];
  for (let r = 0; r < 8; r++) {
    let rankStr = '';
    let empty = 0;
    for (let c = 0; c < 8; c++) {
      const p = matrix[r][c];
      if (p) {
        if (empty > 0) {
          rankStr += empty;
          empty = 0;
        }
        rankStr += p;
      } else {
        empty++;
      }
    }
    if (empty > 0) rankStr += empty;
    ranks.push(rankStr);
  }

  return {
    fenPlacement: ranks.join('/'),
    matrix,
    isValid: true
  };
}

/**
 * Infer castling rights from current matrix so Stockfish gets a valid 6-field FEN.
 */
function inferCastlingRights(matrix) {
  if (!matrix) return '-';
  let rights = '';
  // White king on e1 (row 7, col 4)
  if (matrix[7][4] === 'K') {
    if (matrix[7][7] === 'R') rights += 'K';
    if (matrix[7][0] === 'R') rights += 'Q';
  }
  // Black king on e8 (row 0, col 4)
  if (matrix[0][4] === 'k') {
    if (matrix[0][7] === 'r') rights += 'k';
    if (matrix[0][0] === 'r') rights += 'q';
  }
  return rights || '-';
}

/**
 * Build full 6-field FEN string for Stockfish.
 */
function buildFullFen(fenPlacement, sideToMove, matrix) {
  const castling = inferCastlingRights(matrix);
  return `${fenPlacement} ${sideToMove} ${castling} - 0 1`;
}

/**
 * Detect whether the user is playing as White ('w') or Black ('b').
 */
function detectPlayerColor(chessboard) {
  if (!chessboard) return 'w';
  let isPlayerBlack = false;

  if (chessboard.classList.contains('flipped')) {
    isPlayerBlack = true;
  }

  const dataColor = chessboard.getAttribute('data-color');
  if (dataColor === 'black') isPlayerBlack = true;
  else if (dataColor === 'white') isPlayerBlack = false;

  const orientation = chessboard.getAttribute('orientation');
  if (orientation === 'black') isPlayerBlack = true;
  else if (orientation === 'white') isPlayerBlack = false;

  const classList = Array.from(chessboard.classList);
  if (classList.some(c => c.includes('is-white'))) isPlayerBlack = false;
  else if (classList.some(c => c.includes('is-black'))) isPlayerBlack = true;

  return isPlayerBlack ? 'b' : 'w';
}

/**
 * Determine which side ('w' or 'b') is to move using multiple reliable signals:
 * 1. Starting board position -> always 'w'
 * 2. Board matrix diff (which color's piece just arrived on a new square)
 * 3. Chess.com native last-move highlight squares (<div class="highlight square-XY">)
 * 4. Chess.com active clock (.clock-player-turn)
 * 5. Chess.com move list ply count ([data-ply])
 */
function detectSideToMove(fenPlacement, prevMatrix, currentMatrix, playerColor, fallbackTurn) {
  // 1. Starting position is always White's turn
  if (fenPlacement === STARTING_FEN_PLACEMENT) {
    return 'w';
  }

  // 2. If we have a previous matrix, check which color's piece moved onto a new square
  if (prevMatrix && currentMatrix) {
    let whiteArrived = 0;
    let blackArrived = 0;
    for (let r = 0; r < 8; r++) {
      for (let c = 0; c < 8; c++) {
        const prevPiece = prevMatrix[r][c];
        const currPiece = currentMatrix[r][c];
        const prevColor = prevPiece ? (prevPiece === prevPiece.toUpperCase() ? 'w' : 'b') : null;
        const currColor = currPiece ? (currPiece === currPiece.toUpperCase() ? 'w' : 'b') : null;
        if (currColor === 'w' && prevColor !== 'w') whiteArrived++;
        if (currColor === 'b' && prevColor !== 'b') blackArrived++;
      }
    }
    if (whiteArrived > 0 && blackArrived === 0) return 'b'; // White just moved -> Black to move
    if (blackArrived > 0 && whiteArrived === 0) return 'w'; // Black just moved -> White to move
  }

  // 3. Check Chess.com's native last-move highlight squares on <wc-chess-board>
  const board = document.querySelector('wc-chess-board');
  if (board && currentMatrix) {
    const nativeHighlights = board.querySelectorAll('.highlight:not(.help-highlight)');
    if (nativeHighlights.length >= 2) {
      let highlightedWhitePieces = 0;
      let highlightedBlackPieces = 0;
      let highlightedEmptySquares = 0;

      for (const hl of nativeHighlights) {
        const sqClass = Array.from(hl.classList).find(c => c.startsWith('square-'));
        if (!sqClass) continue;
        const sq = sqClass.slice(7);
        if (sq.length !== 2) continue;
        const file = sq[0] >= '1' && sq[0] <= '8' ? parseInt(sq[0], 10) : sq[0].charCodeAt(0) - 96;
        const rank = parseInt(sq[1], 10);
        if (file >= 1 && file <= 8 && rank >= 1 && rank <= 8) {
          const piece = currentMatrix[8 - rank][file - 1];
          if (!piece) {
            highlightedEmptySquares++;
          } else if (piece === piece.toUpperCase()) {
            highlightedWhitePieces++;
          } else {
            highlightedBlackPieces++;
          }
        }
      }

      // A completed move leaves at least one empty origin square and one occupied destination square
      if (highlightedEmptySquares >= 1) {
        if (highlightedWhitePieces > 0 && highlightedBlackPieces === 0) return 'b';
        if (highlightedBlackPieces > 0 && highlightedWhitePieces === 0) return 'w';
      }
    }
  }

  // 4. Check Chess.com clocks (.clock-player-turn)
  const activeClock = document.querySelector('.clock-player-turn');
  if (activeClock) {
    if (activeClock.classList.contains('clock-white') || activeClock.getAttribute('data-turn') === 'white') {
      return 'w';
    }
    if (activeClock.classList.contains('clock-black') || activeClock.getAttribute('data-turn') === 'black') {
      return 'b';
    }
    if (
      activeClock.classList.contains('clock-bottom') ||
      activeClock.closest('.board-layout-bottom')
    ) {
      return playerColor;
    }
    if (
      activeClock.classList.contains('clock-top') ||
      activeClock.closest('.board-layout-top')
    ) {
      return playerColor === 'w' ? 'b' : 'w';
    }
  }

  // 5. Check Chess.com move list [data-ply]
  const plyNodes = document.querySelectorAll('[data-ply]');
  if (plyNodes.length > 0) {
    let activePly = 0;
    for (const node of plyNodes) {
      const ply = parseInt(node.getAttribute('data-ply'), 10);
      if (!isNaN(ply) && ply > activePly) {
        activePly = ply;
      }
    }
    if (activePly > 0) {
      return activePly % 2 === 1 ? 'b' : 'w';
    }
  }

  return fallbackTurn || playerColor || 'w';
}

/**
 * Detect current operating system and return OS-appropriate keybind labels & descriptions.
 */
function detectOSInfo() {
  const uaPlatform =
    (navigator.userAgentData && navigator.userAgentData.platform) ||
    navigator.platform ||
    '';
  const ua = navigator.userAgent || '';
  const combined = `${uaPlatform} ${ua}`;

  if (/mac|iphone|ipod|ipad/i.test(combined)) {
    return {
      os: 'mac',
      osLabel: 'macOS',
      hideGuiKey: '⌃⌘0',
      hideGuiTitle: 'Control+Command+0: Hide GUI only (keep board highlights & engine active)'
    };
  }

  if (/linux/i.test(combined) && !/android/i.test(combined)) {
    return {
      os: 'linux',
      osLabel: 'Linux',
      hideGuiKey: 'Ctrl+Shift+0',
      hideGuiTitle: 'Ctrl+Shift+0: Hide GUI only (keep board highlights & engine active)'
    };
  }

  return {
    os: 'windows',
    osLabel: 'Windows',
    hideGuiKey: 'Ctrl+Shift+0',
    hideGuiTitle: 'Ctrl+Shift+0: Hide GUI only (keep board highlights & engine active)'
  };
}

// Create panel HTML
function createPanelHTML() {
  const osInfo = detectOSInfo();
  return `
    <div class="cc-header">
      <div class="cc-logo">
        <div class="cc-logo-icon">♞</div>
        <div class="cc-logo-text">Chess<span>help</span> Pro</div>
      </div>
      <div class="cc-header-right">
        <div class="cc-player-indicator" id="cc-player-indicator" title="Your color">
          <span class="cc-piece">♔</span>
          <span class="cc-color-text">White</span>
        </div>
        <div class="cc-status-badge" id="cc-status">
          <span class="dot"></span>
          <span id="cc-status-text">Ready</span>
        </div>
      </div>
    </div>

    <div class="cc-body">
      <div class="cc-toggle-wrapper">
        <button class="cc-toggle start" id="cc-toggle-btn">
          <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5">
            <polygon points="5 3 19 12 5 21 5 3"></polygon>
          </svg>
          <span id="cc-toggle-text">Start Analysis</span>
        </button>
      </div>

      <div class="cc-depth-control">
        <div class="cc-control-label">
          <span>Analysis Depth</span>
          <div class="cc-depth-value" id="cc-depth-display">${globalDepth}</div>
        </div>
        <div class="cc-slider-container">
          <div class="cc-slider-fill" id="cc-slider-fill" style="width: ${(globalDepth / 30) * 100}%"></div>
          <input type="range" class="cc-slider" id="cc-depth-slider" min="1" max="30" value="${globalDepth}">
        </div>
        <div class="cc-depth-hints">
          <span>Fast</span>
          <span>Deep</span>
        </div>
      </div>

      <div class="cc-move-display">
        <div class="cc-move-header">
          <div class="cc-move-header-left">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
              <path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"></path>
              <polyline points="14 2 14 8 20 8"></polyline>
              <line x1="16" y1="13" x2="8" y2="13"></line>
              <line x1="16" y1="17" x2="8" y2="17"></line>
            </svg>
            <span>Best Move</span>
          </div>
          <span class="cc-turn-pill" id="cc-turn-pill">Idle</span>
        </div>
        <div class="cc-best-move calculating" id="cc-best-move">
          Waiting...
        </div>

        <div class="cc-eval-container">
          <div class="cc-eval-bar">
            <div class="cc-eval-fill" id="cc-eval-fill" style="width: 50%"></div>
            <span class="cc-eval-value" id="cc-eval-value">+0.0</span>
          </div>
        </div>

        <div class="cc-arrow-indicator" id="cc-arrow-indicator" style="display: none;">
          <span id="cc-from-square">-</span>
          <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <line x1="5" y1="12" x2="19" y2="12"></line>
            <polyline points="12 5 19 12 12 19"></polyline>
          </svg>
          <span id="cc-to-square">-</span>
        </div>
      </div>
    </div>

    <div class="cc-footer">
      <div class="cc-footer-top">
        <span>Powered by <strong id="cc-engine-label">Stockfish 19 • Depth ${globalDepth}</strong></span>
        <span class="cc-os-badge" id="cc-os-badge" title="Detected Operating System">${osInfo.osLabel}</span>
      </div>
      <div class="cc-keybinds-bar">
        <div class="cc-keybind-item" title="${osInfo.hideGuiTitle}">
          <span class="cc-keybind-label">Hide GUI</span>
          <kbd class="cc-hotkey-hint" id="cc-hotkey-gui">${osInfo.hideGuiKey}</kbd>
        </div>
      </div>
    </div>
  `;
}

function updatePlayerIndicatorUI(isPlayerBlack) {
  const playerIndicator = document.getElementById('cc-player-indicator');
  const colorText = playerIndicator?.querySelector('.cc-color-text');
  const pieceIcon = playerIndicator?.querySelector('.cc-piece');

  if (playerIndicator && colorText && pieceIcon) {
    playerIndicator.classList.remove('white', 'black');
    if (isPlayerBlack) {
      playerIndicator.classList.add('black');
      pieceIcon.textContent = '♚';
      colorText.textContent = 'Black';
    } else {
      playerIndicator.classList.add('white');
      pieceIcon.textContent = '♔';
      colorText.textContent = 'White';
    }
  }
}

function updateTurnPillUI(sideToMove, playerColor) {
  const turnPill = document.getElementById('cc-turn-pill');
  if (!turnPill) return;
  if (!helperRunning) {
    turnPill.textContent = 'Idle';
    turnPill.classList.remove('my-turn');
    return;
  }
  const isMyTurn = sideToMove === playerColor;
  turnPill.textContent = isMyTurn ? 'Your Turn' : 'Opponent Turn';
  turnPill.classList.toggle('my-turn', isMyTurn);
}

// Update UI state
function updateUIState(isRunning) {
  const btn = document.getElementById('cc-toggle-btn');
  const status = document.getElementById('cc-status');
  const statusText = document.getElementById('cc-status-text');
  const bestMove = document.getElementById('cc-best-move');
  const arrowIndicator = document.getElementById('cc-arrow-indicator');

  if (!btn || !status || !statusText || !bestMove) return;

  if (isRunning) {
    btn.classList.remove('start');
    btn.classList.add('stop');
    btn.innerHTML = `
      <svg width="16" height="16" viewBox="0 0 24 24" fill="currentColor">
        <rect x="6" y="4" width="4" height="16"></rect>
        <rect x="14" y="4" width="4" height="16"></rect>
      </svg>
      <span id="cc-toggle-text">Stop Analysis</span>
    `;
    status.classList.add('active');
    statusText.textContent = 'Active';
    bestMove.classList.remove('ready');
    bestMove.classList.add('calculating');
    bestMove.textContent = 'Calculating...';
  } else {
    btn.classList.remove('stop');
    btn.classList.add('start');
    btn.innerHTML = `
      <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.5">
        <polygon points="5 3 19 12 5 21 5 3"></polygon>
      </svg>
      <span id="cc-toggle-text">Start Analysis</span>
    `;
    status.classList.remove('active');
    statusText.textContent = 'Ready';
    bestMove.classList.remove('calculating', 'ready');
    bestMove.textContent = 'Waiting...';
    if (arrowIndicator) arrowIndicator.style.display = 'none';
    updateTurnPillUI(null, null);
  }
}

// Clear all highlights
let overlayPort = null;
let overlayUnavailable = false;

function updateNativeOverlay(move) {
  if (!overlayPort && move && !overlayUnavailable &&
      typeof browser !== 'undefined' && /Windows/i.test(navigator.userAgent)) {
    const port = browser.runtime.connect({ name: 'chess-overlay' });
    overlayPort = port;
    port.onMessage.addListener((message) => {
      if (message.error) console.warn('[Chesshelp] Overlay:', message.error);
    });
    port.onDisconnect.addListener(() => {
      if (overlayPort !== port) return;
      overlayPort = null;
      overlayUnavailable = true;
      if (port.error) console.warn('[Chesshelp] Overlay:', port.error.message);
    });
  }
  overlayPort?.postMessage(move);
}

function clearHighlights() {
  updateNativeOverlay(helperRunning ? '?' : '');
  document.querySelectorAll('.help-highlight').forEach((element) => {
    element.remove();
  });
}

// Apply green highlights + on-board score badge
function applyHighlights(from, to, boardFlipped = false, scoreText = latestScoreText) {
  clearHighlights();

  const chessboard = document.querySelector('wc-chess-board');
  if (!chessboard) return;

  let fromX = from[0];
  let fromY = from[1];
  let toX = to[0];
  let toY = to[1];

  if (boardFlipped) {
    fromX = 9 - fromX;
    fromY = 9 - fromY;
    toX = 9 - toX;
    toY = 9 - toY;
  }

  const fromLeft = (fromX - 1) * 12.5;
  const fromTop = (8 - fromY) * 12.5;
  const toLeft = (toX - 1) * 12.5;
  const toTop = (8 - toY) * 12.5;

  const fromHighlight = document.createElement('div');
  fromHighlight.className = 'highlight help-highlight from-square';
  fromHighlight.style.cssText = `left: ${fromLeft}%; top: ${fromTop}%; width: 12.5%; height: 12.5%; opacity: 0;`;

  const toHighlight = document.createElement('div');
  toHighlight.className = 'highlight help-highlight to-square';
  toHighlight.style.cssText = `left: ${toLeft}%; top: ${toTop}%; width: 12.5%; height: 12.5%; opacity: 0;`;

  const scoreBadge = document.createElement('span');
  scoreBadge.className = 'cc-board-score';
  scoreBadge.id = 'cc-board-score';
  scoreBadge.textContent = scoreText || '+0.0';
  if (scoreText !== null) toHighlight.appendChild(scoreBadge);

  chessboard.appendChild(fromHighlight);
  chessboard.appendChild(toHighlight);

  requestAnimationFrame(() => {
    fromHighlight.style.opacity = '1';
    toHighlight.style.opacity = '1';
  });

  // Update arrow indicator in panel
  const arrowIndicator = document.getElementById('cc-arrow-indicator');
  const fromSquare = document.getElementById('cc-from-square');
  const toSquare = document.getElementById('cc-to-square');

  if (arrowIndicator && fromSquare && toSquare) {
    const files = ['a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'];
    fromSquare.textContent = files[from[0] - 1] + from[1];
    toSquare.textContent = files[to[0] - 1] + to[1];
    arrowIndicator.style.display = 'flex';
  }
}

/**
 * Update evaluation bar (White's perspective) and on-board score text (Player's perspective).
 */
function updateEvaluation(uciInfoLine, sideToMove, playerColor) {
  const evalFill = document.getElementById('cc-eval-fill');
  const evalValue = document.getElementById('cc-eval-value');

  const mateMatch = uciInfoLine.match(/score mate (-?\d+)/);
  const cpMatch = uciInfoLine.match(/score cp (-?\d+)/);

  if (!mateMatch && !cpMatch) return;

  if (mateMatch) {
    const mateIn = parseInt(mateMatch[1], 10);
    // Score from sideToMove's perspective:
    const playerMate = sideToMove === playerColor ? mateIn : -mateIn;
    const whiteMate = sideToMove === 'w' ? mateIn : -mateIn;

    latestScoreText = playerMate >= 0 ? `+M${Math.abs(playerMate)}` : `-M${Math.abs(playerMate)}`;

    if (evalFill && evalValue) {
      evalFill.style.width = whiteMate > 0 ? '100%' : '0%';
      evalValue.textContent = whiteMate >= 0 ? `+M${Math.abs(whiteMate)}` : `-M${Math.abs(whiteMate)}`;
    }
  } else if (cpMatch) {
    const cpScore = parseInt(cpMatch[1], 10) / 100;
    const playerEval = sideToMove === playerColor ? cpScore : -cpScore;
    const whiteEval = sideToMove === 'w' ? cpScore : -cpScore;

    latestScoreText = playerEval >= 0 ? `+${playerEval.toFixed(1)}` : playerEval.toFixed(1);

    if (evalFill && evalValue) {
      const normalizedScore = Math.max(-10, Math.min(10, whiteEval));
      const whitePercent = 50 + (normalizedScore / 10) * 50;
      evalFill.style.width = `${whitePercent}%`;
      evalValue.textContent = whiteEval >= 0 ? `+${whiteEval.toFixed(1)}` : whiteEval.toFixed(1);
    }
  }

  const onBoardBadge = document.getElementById('cc-board-score');
  if (onBoardBadge) {
    onBoardBadge.textContent = latestScoreText;
  }
}

/**
 * Load Stockfish 19 Lite WASM worker from extension bundle, with automatic fallback
 * to Chess.com's built-in Stockfish worker.
 */
async function createStockfishWorker() {
  if (typeof browser !== 'undefined' && browser.runtime?.getURL) {
    const port = browser.runtime.connect({ name: 'stockfish' });
    const session = {
      onmessage: null,
      postMessage: (command) => port.postMessage(command),
      terminate: () => port.disconnect()
    };
    await new Promise((resolve, reject) => {
      port.onMessage.addListener((data) => {
        if (data === 'uciok') resolve();
        session.onmessage?.({ data });
      });
      port.onDisconnect.addListener(() => {
        reject(new Error('Stockfish disconnected'));
        if (engine === session) {
          stopAnalysis();
          updateUIState(false);
        }
      });
      port.postMessage('uci');
    });
    return session;
  }
  const runtimeAPI =
    typeof browser !== 'undefined' && browser.runtime
      ? browser.runtime
      : typeof chrome !== 'undefined' && chrome.runtime
      ? chrome.runtime
      : null;

  if (runtimeAPI && typeof runtimeAPI.getURL === 'function') {
    try {
      if (!cachedStockfishJs || !cachedStockfishWasm) {
        const jsUrl = runtimeAPI.getURL('scripts/stockfish.js');
        const wasmUrl = runtimeAPI.getURL('scripts/stockfish.wasm');
        const [jsText, wasmBuffer] = await Promise.all([
          fetch(jsUrl).then((r) => {
            if (!r.ok) throw new Error(`Failed to load stockfish.js: ${r.status}`);
            return r.text();
          }),
          fetch(wasmUrl).then((r) => {
            if (!r.ok) throw new Error(`Failed to load stockfish.wasm: ${r.status}`);
            return r.arrayBuffer();
          })
        ]);
        cachedStockfishJs = jsText;
        cachedStockfishWasm = wasmBuffer;
      }

      const bootstrap =
        'self.__WASM_BINARY_PROMISE__ = new Promise(function(resolve){ self.__resolveWasmBinary = resolve; });\n';
      const blob = new Blob([bootstrap, cachedStockfishJs], { type: 'application/javascript' });
      const blobUrl = URL.createObjectURL(blob);
      const worker = new Worker(blobUrl);
      const wasmCopy = cachedStockfishWasm.slice(0);
      worker.postMessage({ __wasmBinary: wasmCopy }, [wasmCopy]);
      worker.postMessage('uci');
      return worker;
    } catch (err) {
      console.warn('[Chesshelp] Bundled Stockfish 19 WASM failed, falling back to site worker:', err);
    }
  }

  return new Worker('/bundles/app/js/vendor/jschessengine/stockfish.asm.1abfa10c.js');
}

// Main analysis function
async function startAnalysis() {
  const chessboard = document.querySelector('wc-chess-board');
  if (!chessboard) {
    alert('Chess board not found. Make sure you are on chess.com');
    return { status: false, error: 'Chess board not found' };
  }

  let playerColor = detectPlayerColor(chessboard);
  let isPlayerBlack = playerColor === 'b';
  updatePlayerIndicatorUI(isPlayerBlack);

  const initialBoard = readBoardState();
  let currentFenPlacement = initialBoard.isValid ? initialBoard.fenPlacement : STARTING_FEN_PLACEMENT;
  let currentMatrix = initialBoard.matrix;
  let currentSideToMove = detectSideToMove(currentFenPlacement, null, currentMatrix, playerColor, playerColor);

  try {
    engine = await createStockfishWorker();
  } catch (err) {
    console.error('[Chesshelp] Failed to initialize Stockfish engine:', err);
    return { status: false, error: 'Failed to initialize Stockfish engine' };
  }

  helperRunning = true;
  updateUIState(true);
  updateTurnPillUI(currentSideToMove, playerColor);

  engine.onmessage = function (event) {
    const data = typeof event.data === 'string' ? event.data : '';
    if (!data || !helperRunning) return;

    if (data.startsWith('info') && data.includes('score')) {
      updateEvaluation(data, currentSideToMove, playerColor);
    } else if (data.startsWith('bestmove')) {
      // Only display move suggestions when it is the player's turn
      if (currentSideToMove !== playerColor) {
        clearHighlights();
        return;
      }

      const bestMove = data.split(' ')[1];
      if (!bestMove || bestMove === '(none)') return;

      const bestMoveDisplay = document.getElementById('cc-best-move');
      if (bestMoveDisplay) {
        bestMoveDisplay.textContent = formatMoveForDisplay(bestMove);
        bestMoveDisplay.classList.remove('calculating');
        bestMoveDisplay.classList.add('ready');
      }

      const charMap = { a: 1, b: 2, c: 3, d: 4, e: 5, f: 6, g: 7, h: 8 };
      const from = [charMap[bestMove[0]], parseInt(bestMove[1], 10)];
      const to = [charMap[bestMove[2]], parseInt(bestMove[3], 10)];
      if (from[0] && from[1] && to[0] && to[1]) {
        applyHighlights(from, to, isPlayerBlack, latestScoreText);
        updateNativeOverlay(bestMove);
      }
    }
  };

  function triggerTurnAction() {
    updateTurnPillUI(currentSideToMove, playerColor);
    const bestMoveDisplay = document.getElementById('cc-best-move');
    const arrowIndicator = document.getElementById('cc-arrow-indicator');

    if (currentSideToMove !== playerColor) {
      // Opponent's turn: stop engine calculation and clear board highlights
      if (engine) engine.postMessage('stop');
      clearHighlights();
      if (arrowIndicator) arrowIndicator.style.display = 'none';
      if (bestMoveDisplay) {
        bestMoveDisplay.textContent = "Opponent's turn...";
        bestMoveDisplay.classList.add('calculating');
        bestMoveDisplay.classList.remove('ready');
      }
      return;
    }

    // Player's turn: request Stockfish analysis
    if (bestMoveDisplay) {
      bestMoveDisplay.textContent = 'Calculating...';
      bestMoveDisplay.classList.add('calculating');
      bestMoveDisplay.classList.remove('ready');
    }
    if (arrowIndicator) arrowIndicator.style.display = 'none';
    clearHighlights();

    const fullFen = buildFullFen(currentFenPlacement, currentSideToMove, currentMatrix);
    engine.postMessage('stop');
    engine.postMessage(`position fen ${fullFen}`);
    engine.postMessage(`go depth ${globalDepth}`);
  }

  requestReanalysis = triggerTurnAction;
  triggerTurnAction();

  if (getPlays) {
    clearInterval(getPlays);
  }

  getPlays = setInterval(() => {
    if (!helperRunning) return;

    const boardEl = document.querySelector('wc-chess-board');
    if (!boardEl) return;

    // Re-check player orientation in case board flipped or new game started
    const detectedColor = detectPlayerColor(boardEl);
    if (detectedColor !== playerColor) {
      playerColor = detectedColor;
      isPlayerBlack = playerColor === 'b';
      updatePlayerIndicatorUI(isPlayerBlack);
      currentSideToMove = detectSideToMove(currentFenPlacement, null, currentMatrix, playerColor, currentSideToMove);
      triggerTurnAction();
      return;
    }

    const nextBoard = readBoardState();
    if (!nextBoard.isValid) return;

    if (nextBoard.fenPlacement !== currentFenPlacement) {
      const toggledFallback = currentSideToMove === 'w' ? 'b' : 'w';
      const nextTurn = detectSideToMove(
        nextBoard.fenPlacement,
        currentMatrix,
        nextBoard.matrix,
        playerColor,
        toggledFallback
      );

      currentFenPlacement = nextBoard.fenPlacement;
      currentMatrix = nextBoard.matrix;
      currentSideToMove = nextTurn;

      triggerTurnAction();
    } else {
      // Even if pieces haven't moved, verify turn via native highlights/clocks if starting sync was ambiguous
      const verifiedTurn = detectSideToMove(
        currentFenPlacement,
        null,
        currentMatrix,
        playerColor,
        currentSideToMove
      );
      if (verifiedTurn !== currentSideToMove) {
        currentSideToMove = verifiedTurn;
        triggerTurnAction();
      }
    }
  }, 150);

  return { status: true };
}

// Format move for display (e.g., "e2e4" -> "e2 → e4", "e7e8q" -> "e7 → e8=Q")
function formatMoveForDisplay(move) {
  if (move && move.length >= 4) {
    const promo = move.length >= 5 ? `=${move[4].toUpperCase()}` : '';
    return `${move.substring(0, 2)} → ${move.substring(2, 4)}${promo}`;
  }
  return move;
}

// Stop analysis
function stopAnalysis() {
  helperRunning = false;
  requestReanalysis = null;

  if (getPlays) {
    clearInterval(getPlays);
    getPlays = null;
  }
  if (engine) {
    try {
      engine.postMessage('stop');
      engine.terminate();
    } catch {}
    engine = null;
  }
  clearHighlights();
  const port = overlayPort;
  overlayPort = null;
  overlayUnavailable = false;
  port?.disconnect();
  updateTurnPillUI(null, null);
}

function togglePanelOnly() {
  const panel = document.getElementById('cc-panel');
  if (!panel) return;
  panelOnlyHidden = !panelOnlyHidden;
  panel.classList.toggle('cc-hidden', panelOnlyHidden);
}

function setupPanelDrag(panel) {
  const header = panel.querySelector('.cc-header');
  if (!header) return;

  let drag = null;

  header.addEventListener('pointerdown', (event) => {
    if (event.button !== 0) return;
    event.preventDefault();
    const rect = panel.getBoundingClientRect();
    drag = {
      startX: event.clientX,
      startY: event.clientY,
      startLeft: rect.left,
      startTop: rect.top,
      transition: panel.style.transition
    };
    panel.style.transition = 'none';
    panel.style.left = `${rect.left}px`;
    panel.style.top = `${rect.top}px`;
    panel.style.right = 'auto';
    panel.style.bottom = 'auto';
    header.setPointerCapture?.(event.pointerId);
  });

  header.addEventListener('pointermove', (event) => {
    if (!drag) return;
    const nextLeft = Math.max(
      0,
      Math.min(window.innerWidth - panel.offsetWidth, drag.startLeft + event.clientX - drag.startX)
    );
    const nextTop = Math.max(
      0,
      Math.min(window.innerHeight - panel.offsetHeight, drag.startTop + event.clientY - drag.startY)
    );
    panel.style.left = `${nextLeft}px`;
    panel.style.top = `${nextTop}px`;
  });

  const stopDrag = (event) => {
    if (!drag) return;
    panel.style.transition = drag.transition;
    drag = null;
    try {
      header.releasePointerCapture?.(event.pointerId);
    } catch {}
  };

  header.addEventListener('pointerup', stopDrag);
  header.addEventListener('pointercancel', stopDrag);
}

// Initialize the extension
function initialize() {
  injectStyles();

  const existingPanel = document.getElementById('cc-panel');
  if (existingPanel) {
    existingPanel.remove();
  }

  const panel = document.createElement('div');
  panel.id = 'cc-panel';
  panel.className = 'cc-panel';
  panel.innerHTML = createPanelHTML();

  const mainBody = document.querySelector('.board-layout-main');
  if (mainBody) {
    mainBody.prepend(panel);
  } else {
    document.body.appendChild(panel);
  }
  setupPanelDrag(panel);

  const toggleBtn = document.getElementById('cc-toggle-btn');
  const depthSlider = document.getElementById('cc-depth-slider');
  const depthDisplay = document.getElementById('cc-depth-display');
  const sliderFill = document.getElementById('cc-slider-fill');
  const engineLabel = document.getElementById('cc-engine-label');

  toggleBtn.addEventListener('click', async () => {
    if (helperRunning) {
      stopAnalysis();
      updateUIState(false);
    } else {
      toggleBtn.disabled = true;
      toggleBtn.innerHTML = `
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" class="spin">
          <circle cx="12" cy="12" r="10" stroke-dasharray="32" stroke-dashoffset="32">
            <animate attributeName="stroke-dashoffset" dur="1s" values="32;0" repeatCount="indefinite"/>
          </circle>
        </svg>
        <span>Starting...</span>
      `;

      const result = await startAnalysis();
      if (!result.status) {
        updateUIState(false);
        alert(result.error);
      }
      toggleBtn.disabled = false;
    }
  });

  depthSlider.addEventListener('input', (e) => {
    globalDepth = parseInt(e.target.value, 10);
    depthDisplay.textContent = globalDepth;
    sliderFill.style.width = `${(globalDepth / 30) * 100}%`;
    if (engineLabel) {
      engineLabel.textContent = `Stockfish 19 • Depth ${globalDepth}`;
    }
  });

  depthSlider.addEventListener('change', () => {
    if (helperRunning && typeof requestReanalysis === 'function') {
      requestReanalysis();
    }
  });

  // Register keybinds once:
  // 1) Ctrl+Shift+0 (Windows/Linux) / Control+Command+0 (⌃⌘0, macOS):
  //    Hide/show only the GUI panel, keeping engine & board highlights active
  // 2) Ctrl+Alt+0 (Windows/Linux) / Command+Option+0 (⌘⌥0, macOS):
  //    Fully hide GUI & board highlights and disable/pause engine
  //
  // Note on Windows:
  // - Windows reserves Ctrl+Shift+0 at the OS level ("Switch Keyboard Layout" in HKCU:\Keyboard Layout\Toggle),
  //   which swallows the `keydown` event for Digit0 but still delivers `keyup` for Digit0.
  // - On Numpad0 with NumLock ON, Windows strips `shiftKey` and translates Shift+Numpad0 to `Insert` (keyCode 45).
  // Tracking modifier chords across both `keydown` and `keyup` handles all of these cases reliably.
  if (!keybindsListenerRegistered) {
    keybindsListenerRegistered = true;

    let ctrlDown = false;
    let shiftDown = false;
    let altDown = false;
    let metaDown = false;
    let lastCtrlShiftTime = 0;
    let lastCtrlMetaTime = 0;
    let lastTriggerTime = 0;

    function isZeroKey(event) {
      return (
        event.code === 'Digit0' ||
        event.code === 'Numpad0' ||
        event.key === '0' ||
        event.key === ')' ||
        event.key === 'º' ||
        (event.code === 'Numpad0' && event.key === 'Insert') ||
        event.keyCode === 48 ||
        event.keyCode === 96 ||
        (event.keyCode === 45 && event.code === 'Numpad0')
      );
    }

    function recordModifierChords(event, now) {
      const c = event.ctrlKey || ctrlDown;
      const s = event.shiftKey || shiftDown;
      const a = event.altKey || altDown;
      const m = event.metaKey || metaDown;

      if (c && s && !a && !m) lastCtrlShiftTime = now;
      if (c && m && !a && !s) lastCtrlMetaTime = now;
    }

    function handleKeyEvent(event) {
      if (event.repeat) return;
      const now = Date.now();
      const code = event.code || '';
      const key = event.key || '';

      if (event.type === 'keydown') {
        if (key === 'Control' || code.startsWith('Control')) ctrlDown = true;
        if (key === 'Shift' || code.startsWith('Shift')) shiftDown = true;
        if (key === 'Alt' || code.startsWith('Alt')) altDown = true;
        if (key === 'Meta' || code.startsWith('Meta') || code.startsWith('OS')) metaDown = true;
        recordModifierChords(event, now);
      } else if (event.type === 'keyup') {
        recordModifierChords(event, now);
        if (key === 'Control' || code.startsWith('Control')) ctrlDown = false;
        if (key === 'Shift' || code.startsWith('Shift')) shiftDown = false;
        if (key === 'Alt' || code.startsWith('Alt')) altDown = false;
        if (key === 'Meta' || code.startsWith('Meta') || code.startsWith('OS')) metaDown = false;
      }

      if (!isZeroKey(event)) return;

      // Prevent double-triggering if both keydown and keyup fire for the same press
      if (now - lastTriggerTime < 250) return;

      // 1) Hide GUI only: Ctrl + Shift + 0 (Windows/Linux) or Control + Command + 0 (macOS)
      const directCtrlShift = event.ctrlKey && event.shiftKey && !event.altKey && !event.metaKey;
      const directCtrlMeta = event.ctrlKey && event.metaKey && !event.altKey && !event.shiftKey;
      const numpadCtrlShift =
        code === 'Numpad0' &&
        event.ctrlKey &&
        !event.altKey &&
        !event.metaKey &&
        now - lastCtrlShiftTime < 600;
      const keyupCtrlShift =
        event.type === 'keyup' &&
        !event.altKey &&
        !event.metaKey &&
        now - lastCtrlShiftTime < 800 &&
        (event.ctrlKey || event.shiftKey || now - lastCtrlShiftTime < 350);
      const keyupCtrlMeta =
        event.type === 'keyup' &&
        !event.altKey &&
        !event.shiftKey &&
        now - lastCtrlMetaTime < 800 &&
        (event.ctrlKey || event.metaKey || now - lastCtrlMetaTime < 350);

      if (directCtrlShift || directCtrlMeta || numpadCtrlShift || keyupCtrlShift || keyupCtrlMeta) {
        lastTriggerTime = now;
        lastCtrlShiftTime = 0;
        lastCtrlMetaTime = 0;
        event.preventDefault();
        event.stopPropagation();
        togglePanelOnly();
      }
    }

    window.addEventListener('keydown', handleKeyEvent, true);
    window.addEventListener('keyup', handleKeyEvent, true);
    window.addEventListener('blur', () => {
      ctrlDown = false;
      shiftDown = false;
      altDown = false;
      metaDown = false;
    });
  }

  // Add spin animation style
  if (!document.getElementById('cc-spin-style')) {
    const spinStyle = document.createElement('style');
    spinStyle.id = 'cc-spin-style';
    spinStyle.textContent = `
      @keyframes spin {
        from { transform: rotate(0deg); }
        to { transform: rotate(360deg); }
      }
      .spin { animation: spin 1s linear infinite; }
    `;
    document.head.appendChild(spinStyle);
  }
}

// Wait for page to be ready
if (window.chrome?.webview && document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', initialize);
} else if (window.chrome?.webview) {
  initialize();
}
