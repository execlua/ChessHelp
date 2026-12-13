// Firefox supplies board data in CSS pixels. A native consumer must map it
// to its window coordinates using the Firefox window's monitor and DPI.
if (typeof browser !== 'undefined') {
  let game = null;
  let placement = '';
  let candidate = '';
  let candidateSince = 0;
  let previousBoard = null;
  let unknownPosition = '';
  let hypotheses = [];
  let conflictSince = null;
  let lastRequest = 0;
  const wakeRelay = () => browser.runtime.sendMessage({ type: 'chesslearn:resume' }).catch(() => {});
  wakeRelay();
  setInterval(() => {
    if (lastRequest && Date.now() - lastRequest > 1200) wakeRelay();
  }, 1000);

  function clockTurn(orientation) {
    const clock = document.querySelector('.clock-player-turn');
    if (clock?.matches('.clock-white,[data-turn="white"]')) return 'w';
    if (clock?.matches('.clock-black,[data-turn="black"]')) return 'b';
    if (clock?.matches('.clock-bottom')) return orientation;
    if (clock?.matches('.clock-top')) return orientation === 'w' ? 'b' : 'w';
    return null;
  }

  function readTurn(board, orientation, position) {
    const clock = clockTurn(orientation);
    if (clock) return clock;
    const plies = [...document.querySelectorAll('[data-ply]')].map(el => Number(el.dataset.ply));
    const ply = Math.max(0, ...plies.filter(Number.isInteger));
    if (ply > 0) return ply % 2 ? 'b' : 'w';
    const marked = [...board.querySelectorAll('.highlight:not(.help-highlight)')];
    if (marked.length !== 2) return null;
    const pieces = [];
    for (const el of marked) {
      const square = /\bsquare-([1-8])([1-8])\b/.exec(el.className);
      if (!square) return null;
      const piece = position.matrix[8 - Number(square[2])][Number(square[1]) - 1];
      if (piece) pieces.push(piece);
    }
    return pieces.length === 1 ? (pieces[0] === pieces[0].toUpperCase() ? 'b' : 'w') : null;
  }

  function advance(tracked, position) {
    for (const move of tracked.moves({ verbose: true })) {
      const target = position.matrix[8 - Number(move.to[1])][move.to.charCodeAt(0) - 97];
      const piece = move.promotion || move.piece;
      if (target !== (move.color === 'w' ? piece.toUpperCase() : piece)) continue;
      tracked.move(move);
      if (tracked.fen().split(' ')[0] === position.fenPlacement) return true;
      tracked.undo();
    }
    return false;
  }

  function synchronize(board, position, orientation) {
    const next = position.fenPlacement;
    const explicit = board.getAttribute('fen') || board.getAttribute('data-fen');
    if (explicit?.split(' ')[0] === next && explicit.split(' ').length === 6) {
      const authoritative = new Chess();
      if (authoritative.load(explicit)) {
        game = authoritative;
        placement = next;
        return game.fen();
      }
    }
    if (next === placement && game) {
      candidate = '';
      const live = clockTurn(orientation);
      if (live && live !== game.turn()) {
        if (conflictSince === null) conflictSince = performance.now();
        if (performance.now() - conflictSince < 350) return null;
        const fields = game.fen().split(' ');
        fields[1] = live;
        fields[3] = '-';
        game.load(fields.join(' '));
      }
      conflictSince = null;
      return game.fen();
    }
    conflictSince = null;
    if (next !== candidate) {
      candidate = next;
      candidateSince = performance.now();
    }
    if (next === STARTING_FEN_PLACEMENT) {
      game = new Chess();
    } else {
      const possibilities = unknownPosition && unknownPosition !== next
        ? hypotheses : game ? [game] : [];
      const matched = possibilities.find(tracked => advance(tracked, position));
      if (matched) {
        game = matched;
        placement = next;
        candidate = '';
        return game.fen();
      }
      // Allow animation and delayed clock/move-list updates to settle on attach or resync.
      if (performance.now() - candidateSince < 450) return null;
      const turn = readTurn(board, orientation, position);
      if (!turn) {
        if (unknownPosition !== next) {
          unknownPosition = next;
          hypotheses = ['w', 'b'].map(side => {
            const tracked = new Chess();
            return tracked.load(next + ' ' + side + ' - - 0 1') ? tracked : null;
          }).filter(Boolean);
        }
        return null;
      }
      const recovered = new Chess();
      if (!recovered.load(next + ' ' + turn + ' - - 0 1')) return null;
      game = recovered;
    }
    placement = next;
    candidate = '';
    return game.fen();
  }

  browser.runtime.onMessage.addListener((message, sender) => {
    if (sender.id !== undefined && sender.id !== browser.runtime.id) {
      return undefined;
    }
    if (message?.type !== 'chesslearn:board-snapshot') return undefined;
    lastRequest = Date.now();

    const board = document.querySelector('wc-chess-board');
    if (board !== previousBoard) {
      previousBoard = board;
      game = null;
      unknownPosition = '';
      hypotheses = [];
      placement = candidate = '';
      conflictSince = null;
    }
    if (!board) return Promise.resolve({ status: 'Firefox found the tab but no chess board.' });

    const rect = board.getBoundingClientRect();
    const left = Math.max(0, rect.left);
    const top = Math.max(0, rect.top);
    const right = Math.min(window.innerWidth, rect.right);
    const bottom = Math.min(window.innerHeight, rect.bottom);
    const hasVisibleBounds = document.visibilityState === 'visible' &&
      right > left && bottom > top && Number.isFinite(window.mozInnerScreenX) &&
      Number.isFinite(window.mozInnerScreenY);

    const position = readBoardState();
    if (!position.isValid) return Promise.resolve({ status: 'Board found. Waiting for a readable position.' });
    const orientation = detectPlayerColor(board);
    if (message.reset) {
      if (unknownPosition === position.fenPlacement) {
        const confirmed = hypotheses.find(tracked => tracked.turn() === orientation);
        if (confirmed) {
          game = confirmed;
          placement = unknownPosition;
        }
      }
      candidate = '';
      conflictSince = null;
      // Re-read the current board, retaining known history when the pieces still match.
      if (placement !== position.fenPlacement) {
        game = null;
        placement = '';
      }
    }
    const fen = synchronize(board, position, orientation);
    if (!fen) return Promise.resolve({ status: unknownPosition === position.fenPlacement
      ? 'Turn unknown. Play a move, or press Ctrl+Alt+F9 on your turn.'
      : 'Synchronizing the position...' });
    unknownPosition = '';
    hypotheses = [];

    return Promise.resolve({
      fen,
      orientation,
      viewportOrigin: hasVisibleBounds ? { x: window.mozInnerScreenX, y: window.mozInnerScreenY } : null,
      devicePixelRatio: window.devicePixelRatio,
      board: { x: rect.left, y: rect.top, width: rect.width, height: rect.height },
      clip: hasVisibleBounds ? { x: left, y: top, width: right - left, height: bottom - top } : null
    });
  });
}
