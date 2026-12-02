// Received messages, from the page's side. The service fetches them from the node, files them (with their
// path), drops duplicates and learns routes (see test/test_web_incoming and the contract scenarios); the page
// only shows what it is told: history lines pushed as 0xF2, or read with the history. It no longer asks the
// node for messages, files nothing and does no route learning of its own.
let seqN = 8000000;   // far above anything in the fixture's history
const ROUTE = [fromHex('33'), fromHex('44')];
const inLine = (c, over) => ({ s: ++seqN, c: typeof c === 'string' ? c : contactId(c), m: Object.assign({ id: newId(), d: 'i', t: 'hello', ts: nowSecs(), snr: 2, hops: 2, path: '6079aabb', ps: 2 }, over) });
const incoming = (id) => conv(id).msgs.filter((x) => x.d === 'i');

T.test('the page does none of the message handling any more: no sync, no inbox, no route learning, no channel watch', async () => {
  for (const name of ['syncMessages', 'importInbox', 'onMessageFrame', 'learnRouteFrom', 'sendChannel', 'chanSee', 'chanWatch', 'nextPath', 'contactByPrefix', 'sendDirect']) {
    T.eq(eval('typeof ' + name), 'undefined', name + ' is gone from the page');
  }
  T.eq(T.fetchLog.filter((f) => f.path === '/api/inbox').length, 0, 'the inbox is not fetched');
});

T.test('MSG_WAITING and a path record from an older node are ignored: the page asks for nothing', async () => {
  const log = H.spy();
  try {
    onFrame(new Uint8Array([0x83]));
    onFrame(new Uint8Array([0xF0, 0x41, 0x11, 0x22]));
    await T.sleep(300);
  } finally { log.restore(); }
  T.eq(log.length, 0, 'no command sent: ' + JSON.stringify(log.map((e) => e.code)));
  T.eq(T.pageErrors.length, 0);
});

T.test('an incoming line pushed by the node is shown with its hops, path and SNR, and the page does not save it', async () => {
  const c = await H.contact(H.key(0x31), 'IN shown', { path: ROUTE });
  const posts = H.posts();
  let m;
  try {
    state.sel = null;
    const before = conv(contactId(c)).unread || 0;
    const line = inLine(c, { t: 'hello there' });
    H.push(line);
    const got = incoming(contactId(c));
    T.eq(got.length, 1);
    m = got[0];
    T.eq([m.t, m.ts, m.hops, m.path, m.ps, m.snr, m.cid], ['hello there', line.m.ts, 2, '6079aabb', 2, 2, contactId(c)]);
    T.eq(H.line(m), '2 hops · SNR 2');
    T.eq(conv(contactId(c)).unread, before + 1, 'unread');
    await flushOutbox();
  } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/history').length, 0, 'the page filed nothing: the node did');
});

T.test('how a message reached us: direct route, heard first-hand, hops', async () => {
  const c = await H.contact(H.key(0x32), 'IN via', { path: ROUTE });
  H.push(inLine(c, { id: 'a0a0a0a0a0a0', hops: null, path: undefined, ps: undefined, ts: nowSecs() - 3 }));
  H.push(inLine(c, { id: 'a1a1a1a1a1a1', hops: 0, path: undefined, ps: undefined, ts: nowSecs() - 2 }));
  H.push(inLine(c, { id: 'a2a2a2a2a2a2', hops: 1, path: '55', ps: 1, ts: nowSecs() - 1, snr: -3.5 }));
  const m = incoming(contactId(c));
  T.eq(m.map((x) => H.line(x)), ['direct route · SNR 2', 'heard directly · SNR 2', '1 hop · SNR -3.5']);
});

T.test('a line for a sender the node could not name creates its conversation under the key prefix', async () => {
  H.push(inLine('c:feedfacecafe', { t: 'who am i', hops: null, path: undefined, ps: undefined }));
  T.eq(incoming('c:feedfacecafe').map((m) => m.t), ['who am i']);
});

T.test('a line with the same id replaces the message; the page does not judge duplicates by their text (the node does)', async () => {
  const c = await H.contact(H.key(0x33), 'IN ids', { path: ROUTE });
  const ts = nowSecs() - 50;
  H.push(inLine(c, { id: 'b1b1b1b1b1b1', t: 'same', ts }));
  H.push(inLine(c, { id: 'b1b1b1b1b1b1', t: 'same, edited', ts }));
  H.push(inLine(c, { id: 'b2b2b2b2b2b2', t: 'same, edited', ts }));
  T.eq(incoming(contactId(c)).map((m) => m.t), ['same, edited', 'same, edited']);
});

T.test('a channel message line: sender, text and hops shown; the unread count of the channel goes up', async () => {
  const ch = state.channels.find((x) => x.name === 'Public');
  state.sel = null;
  const before = conv(chanId(ch)).unread || 0, n0 = conv(chanId(ch)).msgs.length;
  H.push(inLine(chanId(ch), { from: 'Alice', t: 'hi all', hops: 1, path: '6079', ps: 1, snr: -3 }));
  const m = conv(chanId(ch)).msgs[n0];
  T.eq([m.from, m.t, m.hops, m.path, m.snr], ['Alice', 'hi all', 1, '6079', -3]);
  T.eq(H.line(m), '1 hop · SNR -3');
  T.eq(conv(chanId(ch)).unread, before + 1);
});

T.test('the route card the node writes after learning a route is shown, and a path update makes the page read its contacts again', async () => {
  const c = await H.contact(H.key(0x34), 'IN learned', { path: null });
  H.push({ s: ++seqN, c: contactId(c), m: { id: 'c0c0c0c0c0c0', d: 's', title: 'Route learned from this message', rows: [['', 'Messages to IN learned now go through Rep (11), the way this one came in reverse.']], ts: nowSecs() } });
  const card = conv(contactId(c)).msgs.filter((x) => x.d === 's');
  T.eq(card.length, 1);
  T.eq([card[0].title, card[0].rows[0][1]], ['Route learned from this message', 'Messages to IN learned now go through Rep (11), the way this one came in reverse.']);
  // the node tells the page that a route changed with PATH_UPDATED (0x81); the page then reads its contacts again
  const log = H.spy();
  try {
    onFrame(Uint8Array.from([0x81, ...fromHex(c.hex)]));
    await H.until(() => log.some((e) => e.code === CMD.GET_CONTACTS), 5000, 'the page asks for its contacts');
  } finally { log.restore(); }
});

T.test('a command reply filed by the node wakes the page that waits for it, and is marked', async () => {
  const c = await H.contact(H.key(0x35), 'IN cli', { path: ROUTE, type: 2 });
  const w = waitPush('cli:' + c.hex, 3000);
  H.push(inLine(c, { t: 'v1.2.3', cli: 1, hops: 0, path: undefined, ps: undefined }));
  T.eq(await w, 'v1.2.3');
  T.eq(incoming(contactId(c))[0].cli, 1);
});

T.test('messages the node filed while this page was closed are unread when it opens: counted from the history, per conversation', async () => {
  const c = await H.contact(H.key(0x36), 'IN while away', { path: ROUTE });
  const id = contactId(c);
  const r = await fetch(apiUrl('/api/history'));
  const seq = Number(r.headers.get('X-History-Seq'));
  // the node files two messages (it writes them with the next numbers); the page reads the history later
  try { localStorage.setItem(seenKey(), String(seq)); } catch (e) { }
  const real = fetch;
  const lines = [1, 2].map((i) => JSON.stringify({ s: seq + i, c: id, m: { id: 'd' + i + 'd' + i + 'd' + i + 'd' + i + 'd' + i, d: 'i', t: 'away ' + i, ts: nowSecs(), snr: 1, hops: 0 } })).join('\n') + '\n';
  fetch = async (u, o) => {
    if (u.startsWith('/api/history') && !(o && o.method === 'POST')) {
      const h = await real(u, o);
      const body = (await h.text()) + lines;
      return new Response(body, { status: 200, headers: { 'X-History-Seq': String(seq + 2) } });
    }
    return real(u, o);
  };
  try { state.convs = {}; await loadHistory(); } finally { fetch = real; }
  T.eq(conv(id).msgs.filter((m) => m.d === 'i').map((m) => m.t), ['away 1', 'away 2']);
  T.eq(conv(id).unread, 2, 'both are news to this browser');
});
