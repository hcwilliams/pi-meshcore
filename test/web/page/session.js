// Session handling: takeover by another window (close 1001), and start-up right after a session that
// vanished in the middle of a contact download (the node keeps streaming that download for a while).
function rawSession() {
  return new Promise((resolve, reject) => {
    const s = new WebSocket('ws://' + location.host + '/ws');
    s.binaryType = 'arraybuffer';
    const frames = [];
    s.onmessage = (ev) => { frames.push(new Uint8Array(ev.data)); if (s.want && s.want(frames[frames.length - 1])) { const w = s.wantDone; s.want = null; w(); } };
    s.onopen = () => resolve(s);
    s.onerror = reject;
    s.frames = frames;
    s.until = (pred) => new Promise((done) => { s.want = pred; s.wantDone = done; });
  });
}

T.test('another window takes the session: this page shows Disconnected and a banner, no retry', async () => {
  const before = T.statuses.length;
  const raw = await rawSession();
  await H.until(() => !state.online, 5000, 'page offline');
  await T.sleep(1500);
  T.eq(T.statuses.slice(before).map((s) => s.join(' ')), ['bad Disconnected'], 'one status change, no reconnect');
  T.eq($('banner').className !== '', true, 'banner shown');
  raw.close();
});

T.test('start-up right after a session that left mid contact download (within 300 ms)', async () => {
  const raw = await rawSession();
  await H.until(() => !state.online, 5000, 'page offline');
  raw.send(new Writer().u8(CMD.APP_START).bytes([0, 0, 0, 0, 0, 0, 0]).str('stale').done());
  await raw.until((f) => f[0] === RESP.SELF_INFO);
  raw.send(new Uint8Array([CMD.GET_CONTACTS]));
  await raw.until((f) => f[0] === RESP.CONTACT);   // the download is under way
  raw.close();
  const left = Date.now();
  // count what the new session receives before the node answers its first command
  let stale = 0, seenInfo = false;
  const realOnFrame = onFrame;
  onFrame = (f) => { if (!seenInfo) { if (f[0] === RESP.DEVICE_INFO) seenInfo = true; else if (f[0] === RESP.CONTACT || f[0] === RESP.END_CONTACTS) stale++; } return realOnFrame(f); };
  const before = T.statuses.length;
  try {
    connect();
    const gap = Date.now() - left;
    T.ok(gap < 300, 'reconnected after ' + gap + ' ms');
    await H.until(() => state.online, 20000, 'online again');
  } finally { onFrame = realOnFrame; }
  T.eq(stale, 0, 'the node discards the contact stream of a session that is gone: nothing stale reaches the new one (the page still skips such frames, harmlessly)');
  T.eq(T.statuses.slice(before).map((s) => s[1]), ['Connecting…', 'Loading…', 'Connected']);
  T.eq(state.contacts.size, Number(process.env.EXPECT_CONTACTS), 'full contact list');
  T.ok(state.channels.some((c) => c.name === 'Public'), 'channels loaded');
});

T.test('a page whose start-up fails reports why to the node and retries', async () => {
  // make the history unreadable for one start-up: the page closes, says why on /api/auth, and tries again
  const real = fetch, asked = [];
  let failOnce = true;
  fetch = async (u, o) => {
    if (u.startsWith('/api/auth')) asked.push(decodeURIComponent((u.match(/why=([^&]*)/) || [, ''])[1]));
    if (u.startsWith('/api/history') && !(o && o.method) && failOnce) { failOnce = false; return new Response('x', { status: 500 }); }
    return real(u, o);
  };
  const before = T.statuses.length;
  try {
    const raw = await rawSession();
    await H.until(() => !state.online, 5000);
    raw.close();
    await T.sleep(100);
    connect();
    await H.until(() => state.online, 20000, 'online after a retry');
  } finally { fetch = real; }
  const seq = T.statuses.slice(before).map((s) => s[1]);
  T.ok(seq.some((t) => t === 'Disconnected (loading the message history failed: history unavailable), retrying…'), 'says what failed: ' + JSON.stringify(seq));
  T.eq(seq[seq.length - 1], 'Connected');
  T.ok(asked.includes('loading the message history failed: history unavailable'), 'told the node: ' + JSON.stringify(asked));
});
