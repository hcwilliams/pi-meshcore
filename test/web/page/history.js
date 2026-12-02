// What the page writes to /api/history, and how it reads it back (format the refactor must keep or migrate).
const lines = async () => (await (await fetch(apiUrl('/api/history'))).text()).split('\n').filter(Boolean).map((l) => JSON.parse(l));

T.test('a message is stored as {c, m} without its timer; later lines with the same id replace it', async () => {
  const c = await H.contact(H.key(0x51), 'HIST one', { path: null });
  const m = { d: 'o', t: 'stored line', ts: nowSecs(), attempt: 0, st: 'sending', timer: 123 };
  addMsg(contactId(c), m);
  m.st = 'fail'; persist(m);
  await flushOutbox();
  const mine = (await lines()).filter((r) => r.m && r.m.id === m.id);
  T.eq(mine.length, 2, 'appended twice');
  T.eq(mine.every((r) => r.c === contactId(c) && !('timer' in r.m) && !('cid' in r.m)), true, 'no timer, no cid inside m');
  T.eq(mine.map((r) => r.m.st), ['sending', 'fail']);
  const h = await H.history();
  T.eq(h[contactId(c)][m.id].st, 'fail', 'read back: the last line wins');
});

T.test('favourite, forget and route records', async () => {
  const c = await H.contact(H.key(0x52), 'HIST two', { path: null });
  const id = contactId(c);
  addMsg(id, { d: 'i', t: 'to forget', ts: nowSecs() });
  toggleFav(id); toggleFav(id);
  saveRoute(c, { k: 'trace', hops: ['aa'] });
  forgetConv(id);
  await flushOutbox();
  const mine = (await lines()).filter((r) => r.c === id);
  T.eq(mine.map((r) => Object.keys(r).filter((k) => k !== 'c' && k !== 's').join('+')), ['m', 'fav', 'fav', 'rt', 'del']);
  T.eq(mine.every((r) => Number.isInteger(r.s)) && mine.every((r, i) => i === 0 || r.s > mine[i - 1].s), true, 'the node numbered every line, in order');
  T.eq([mine[1].fav, mine[2].fav, mine[3].rt.k, mine[4].del], [1, 0, 'trace', 1]);
  await loadHistory();
  T.eq(state.convs[id], undefined, 'forgotten after a reload');
});

T.test('a conversation keeps its newest 300 messages', async () => {
  const c = await H.contact(H.key(0x53), 'HIST many', { path: null });
  for (let i = 0; i < 310; i++) addMsg(contactId(c), { d: 'i', t: 'n' + i, ts: nowSecs() - 1000 + i });
  const msgs = conv(contactId(c)).msgs;
  T.eq([msgs.length, msgs[0].t, msgs[msgs.length - 1].t], [300, 'n10', 'n309']);
});

T.test('loadHistory compacts a log with many superseded lines (replace=1)', async () => {
  const c = await H.contact(H.key(0x54), 'HIST compact', { path: null });
  const m = { d: 'o', t: 'edited often', ts: nowSecs(), attempt: 0, st: 'fail' };
  addMsg(contactId(c), m);
  for (let i = 0; i < 1500; i++) { m.attempt = i; persist(m); }
  await flushOutbox();
  const before = (await lines()).length;
  const real = fetch, posts = [];
  fetch = (u, o) => { if (o && o.method === 'POST') posts.push(u.replace(/key=[^&]*&?/, '')); return real(u, o); };
  try { await loadHistory(); } finally { fetch = real; }
  const after = await lines();
  T.ok(before > 1500, 'grown to ' + before);
  T.eq(posts.map((p) => p.replace(/base=\d+/, 'base=N')), ['/api/history?replace=1&base=N'], 'one rewrite, for the history as it was read');
  T.eq(Number(/base=(\d+)/.exec(posts[0])[1]) > 1500, true, 'base is the sequence number the history had');
  T.ok(after.length < 600, 'rewritten to ' + after.length + ' lines');
  T.eq(after.filter((r) => r.m && r.m.id === m.id).map((r) => r.m.attempt), [1499], 'one line per message, the latest');
  T.ok(after.some((r) => r.c === 'c:' + 'ab'.repeat(32) && r.fav === 1), 'favourites kept');
});

T.test('a rewrite the node refuses because the history moved on is skipped, nothing is lost', async () => {
  const c = await H.contact(H.key(0x55), 'HIST 409', { path: null });
  const m = { d: 'o', t: 'edited a lot', ts: nowSecs(), attempt: 0, st: 'fail' };
  addMsg(contactId(c), m);
  for (let i = 0; i < 1500; i++) { m.attempt = i; persist(m); }
  await flushOutbox();
  const before = (await lines()).length;
  const real = fetch;
  // somebody else (another device, the node itself) writes between the page's read and its rewrite
  fetch = async (u, o) => {
    if (o && o.method === 'POST' && u.includes('replace=1')) {
      await real(apiUrl('/api/history'), { method: 'POST', body: JSON.stringify({ c: contactId(c), fav: 1 }) + '\n' });
    }
    return real(u, o);
  };
  try { await loadHistory(); } finally { fetch = real; }
  T.eq((await lines()).length, before + 1, 'the history was not rewritten (only the other line was added)');
});

T.test('loadHistory: a message the node delivers (ob) keeps its state, a message from before does not', async () => {
  const c = await H.contact(H.key(0x56), 'HIST ob', { path: null });
  const id = contactId(c);
  // one the node delivers: handed over, it writes its own lines
  const mine = newId();
  const r0 = await fetch(apiUrl('/api/send'), { method: 'POST', body: JSON.stringify({ id: mine, c: id, t: 'the node has this' }) });
  T.eq(r0.status, 200);
  await H.until(async () => (await (await fetch(apiUrl('/api/outbox'))).json()).items.some((i) => i.id === mine && i.st === 'sent'), 10000, 'sent by the node');
  // two the page used to track itself, with no ob
  const rows = [
    { c: id, m: { id: '5b5b5b5b5b5b', d: 'o', t: 'the page had this', ts: nowSecs(), st: 'sent' } },
    { c: id, m: { id: '5c5c5c5c5c5c', d: 'o', t: 'the page had this too', ts: nowSecs(), st: 'sending' } },
    { c: id, m: { id: '5a5a5a5a5a5a', d: 'o', t: 'claims to be the node\'s', ts: nowSecs(), st: 'sent', ob: 1 } },
  ];
  const r = await fetch(apiUrl('/api/history'), { method: 'POST', body: rows.map((x) => JSON.stringify(x)).join('\n') + '\n' });
  T.eq(r.status, 200);
  T.eq((await r.json()).skipped, 1, 'the node does not take a line that claims ob from the page');
  await loadHistory();
  const by = (x) => conv(id).msgs.find((m) => m.id === x);
  T.eq(by('5a5a5a5a5a5a'), undefined, 'ob lines come from the node only');
  T.eq([by('5b5b5b5b5b5b').st, by('5c5c5c5c5c5c').st], ['unknown', 'unknown'], 'from an earlier session of the page: delivery not confirmed');
  T.eq(by(mine).st, 'sent', 'the node is still delivering this one');
  await cancelMsg(by(mine));
  await H.until(() => by(mine).st === 'fail', 5000, 'cancelled');
});

T.test('channels: mute and group are kept on the node like pins; a muted channel stays out of the tab badge and the title; forgetting clears them', async () => {
  const extra = [{ idx: 30, name: '#grp one', secret: 'a1'.repeat(16) }, { idx: 31, name: '#grp two', secret: 'a2'.repeat(16) }];
  state.channels.push(...extra);
  const [a, b] = extra.map(chanId);
  const saveTab = state.tab, saveSel = state.sel;
  try {
    state.sel = null; state.tab = 'channels';
    const base = unreadIn('ch:');
    setGroup(a, '  Far   away '); setGroup(b, 'Far away'); setGroup(b, 'Far away');
    toggleMute(a); toggleFav(b);
    T.eq([state.groups.get(a), state.groups.get(b), state.mutes.has(a), state.mutes.has(b)], ['Far away', 'Far away', true, false], 'names are tidied; same name, same group');
    conv(a).unread = 3; conv(b).unread = 2;
    T.eq(unreadIn('ch:') - base, 2, 'the muted channel is left out of the tab count');
    updateTitle();
    const titled = Number((/^\((\d+)\)/.exec(document.title) || [0, 0])[1]);
    conv(a).unread = 30; updateTitle();
    T.eq(Number((/^\((\d+)\)/.exec(document.title) || [0, 0])[1]), titled, 'and out of the page title');
    renderList(); renderConvHead();   // must not throw with groups, a mute and a pin in place
    toggleGroupShut('Far away'); renderList(); toggleGroupShut('Far away');
    await flushOutbox();
    const mine = (await lines()).filter((r) => r.c === a || r.c === b).map((r) => [r.c === a ? 'a' : 'b', 'grp' in r ? 'grp=' + r.grp : 'mute' in r ? 'mute=' + r.mute : 'fav=' + r.fav]);
    T.eq(mine, [['a', 'grp=Far away'], ['b', 'grp=Far away'], ['a', 'mute=1'], ['b', 'fav=1']], 'one line each; setting the same group again files nothing');
    state.mutes = new Set(); state.groups = new Map();
    await loadHistory();
    T.eq([state.groups.get(a), state.groups.get(b), state.mutes.has(a), state.favs.has(b)], ['Far away', 'Far away', true, true], 'read back from the node');
    toggleMute(a); setGroup(b, '');
    await flushOutbox(); await loadHistory();
    T.eq([state.mutes.has(a), state.groups.has(b), state.groups.get(a)], [false, false, 'Far away'], 'unmute and ungroup are kept too');
    toggleMute(a); forgetConv(a); forgetConv(b);
    await flushOutbox(); await loadHistory();
    T.eq([state.mutes.has(a), state.groups.has(a), state.favs.has(b)], [false, false, false], 'forgetting a channel clears its mute, group and pin');
  } finally {
    state.channels.splice(state.channels.length - extra.length, extra.length);
    state.tab = saveTab; state.sel = saveSel;
  }
});
