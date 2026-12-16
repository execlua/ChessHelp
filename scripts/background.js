const endpoint = 'http://127.0.0.1:43871/42dd077a63d84dda8af896952832fe0c';
let selectedTab;
let timer;
let polling = false;

let lastTitle;
let lastPacket;
let lastSent = 0;
let seenRefresh = 0;
let resetReader = false;

function resumePolling(tabId) {
  selectedTab = tabId;
  if (!timer) timer = setInterval(poll, 50);
  poll();
}

browser.runtime.onMessage.addListener((message, sender) => {
  if (message?.type !== 'chesslearn:resume' || !Number.isInteger(sender.tab?.id) ||
      sender.frameId !== 0 || timer) return;
  const tabId = sender.tab.id;
  return browser.storage.session.get('boardTab').then(({ boardTab }) => {
    if (!timer && boardTab === tabId) resumePolling(tabId);
  });
});

browser.action.setBadgeText({ text: '' }).catch(() => {});

function setTitle(title) {
  if (lastTitle === title) return;
  lastTitle = title;
  browser.action.setTitle({ title }).catch(() => {});
}

function geometry(snapshot) {
  if (!snapshot?.viewportOrigin || !snapshot.clip) return '';
  const { board, clip, viewportOrigin: origin, devicePixelRatio: scale } = snapshot;
  const pixels = rect => [origin.x + rect.x, origin.y + rect.y,
    origin.x + rect.x + rect.width, origin.y + rect.y + rect.height]
    .map(value => Math.round(value * scale));
  return [...pixels(board), ...pixels(clip), Number(snapshot.orientation === 'b')].join(' ');
}

async function poll() {
  if (polling) return;
  polling = true;
  const tab = selectedTab;
  try {
    const snapshot = await browser.tabs.sendMessage(tab, { type: 'chesslearn:board-snapshot', reset: resetReader },
      { frameId: 0 }).catch(() => null);
    if (selectedTab !== tab) return;
    if (snapshot) resetReader = false;
    const fen = snapshot?.fen;
    let payload = 'status ' + (snapshot?.status || 'Waiting for a readable Firefox board.');
    if (fen) {
      const sideToMove = fen.split(' ')[1];
      payload = sideToMove === snapshot.orientation ? 'fen ' + fen : 'status Opponent to move.';
    }
    const bounds = geometry(snapshot);
    const packet = payload + '|' + bounds;
    if (packet === lastPacket && performance.now() - lastSent < 400) return;
    const response = await fetch(endpoint, { headers: { 'X-Chess-Board': payload, 'X-Chess-Geometry': bounds },
      credentials: 'omit', cache: 'no-store', redirect: 'error', signal: AbortSignal.timeout(1800) });
    if (!response.ok) throw new Error(`Desktop returned HTTP ${response.status}`);
    const { refreshId = 0, autoplay = null } = await response.json();
    if (selectedTab !== tab) return;
    if (refreshId !== seenRefresh) {
      seenRefresh = refreshId;
      resetReader = true;
      lastPacket = undefined;
      return;
    }
    lastPacket = packet;
    lastSent = performance.now();
    const autoTag = autoplay?.enabled ? ` • Autoplay (${autoplay?.mode || 'delayed'})` : '';
    setTitle(`Board Link — connected to desktop${autoTag}`);
  } catch (error) {
    if (selectedTab !== tab) return;
    setTitle(`Desktop connection failed (${error.message}). Retrying.`);
  } finally {
    polling = false;
  }
}

browser.action.onClicked.addListener(async tab => {
  if (!Number.isInteger(tab.id)) return;
  try {
    const granted = await browser.permissions.request({ origins: ['http://127.0.0.1/*'] });
    if (!granted) {
      setTitle('Click Board Link and allow access to 127.0.0.1 to connect.');
      return;
    }
  } catch (error) {
    setTitle(`Firefox could not request desktop access (${error.message}).`);
    return;
  }
  await browser.storage.session.set({ boardTab: tab.id });
  lastPacket = undefined;
  resumePolling(tab.id);
});
