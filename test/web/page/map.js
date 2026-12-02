// Who-heard-what attribution (firmlyHeard / resolveHeard), route naming (resolveRoute, openRoute) and
// showAdvertRoute, against the synthetic fixture (contacts, packet log, statistics, directory; fixture/make_fixture.py).
// Repeaters are found by name; their tags are the first bytes of their keys. Repeaters 01-04 are the ones the radio hears
// directly, 12 and 13 sit next to 01 and share their one-byte tags with further repeaters, 14 is the one whose advert
// is in the packet log twice. 'Test Map Node 001'-'004' are in the directory only; 003 is the only repeater with the tag aff0.
const rep = (n) => Array.from(state.contacts.values()).find((c) => c.name === 'Test Repeater ' + String(n).padStart(2, '0') || c.name.startsWith('Test Repeater ' + String(n).padStart(2, '0') + ' '));
const tag = (n, bytes) => rep(n).hex.slice(0, bytes * 2);
const mapNode = (n) => Array.from(dir.nodes.values()).find((e) => e.name.startsWith('Test Map Node ' + String(n).padStart(3, '0')));
const FIRM = ['Test Repeater 01', 'Test Repeater 02', 'Test Repeater 03', 'Test Repeater 04'];

T.test('firmlyHeard: only nodes heard with certainty', async () => {
  await T.waitFor(() => dir.nodes.size > 0, 10000, 'directory');
  const st = await loadStats(), firm = firmlyHeard(st);
  T.eq(Array.from(firm.values()).map((c) => c.name).sort(), FIRM);
  T.ok(!firm.has(st.cohost), 'the co-hosted repeater is never placed');
});

T.test('resolveHeard: placed rows, probable 1-byte tags, unresolvable tags', async () => {
  const st = await loadStats(), firm = firmlyHeard(st);
  const r = (key) => resolveHeard({ key, n: 1 }, st, firm);
  const placed = new Set();
  for (const h of st.heard) { const x = resolveHeard(h, st, firm); if (x && x.c && hasPos(x.c)) placed.add(x.c.name); }
  T.eq(Array.from(placed).sort(), FIRM, 'nodes drawn on the heat map');
  T.eq([r('hop:' + tag(1, 2)).name, r('hop:' + tag(1, 2)).as], ['Test Repeater 01', 'A repeater passing packets on']);
  T.eq([r('hop:' + tag(1, 1)).name, r('hop:' + tag(1, 1)).as], ['Probably Test Repeater 01', 'A repeater passing packets on (tag ' + tag(1, 1) + ')']);
  T.eq(r('hop:36').name, 'Repeater tagged 36 (too short to say which node)');
  T.eq(r('hop:44b7').name, 'Repeater tagged 44b7 (no single known repeater in range fits)');
  T.eq([r('src:' + tag(1, 1)).name, r('src:' + tag(1, 1)).as], ['Probably Test Repeater 01', 'Itself, first-hand (tag ' + tag(1, 1) + ')']);
  T.eq(r('src:49').name, 'Sender tagged 49 (too short to say which node)');
  const k = r('key:' + rep(4).hex);
  T.eq([k.name, k.as], ['Test Repeater 04', 'Itself, first-hand']);
  T.eq(r('key:' + st.cohost), null, 'the co-host is left out');
  T.eq([r('direct').name, r('direct').loose], ['Direct-route packets', true]);
  T.eq(r('trace').name, 'Trace packets');
  T.eq(r('unknown').name, 'Channel and other traffic');
  T.eq(r('bad').name, 'Unreadable packets');
});

T.test('firmlyHeard: a unique 2-byte tag counts only within reach', async () => {
  const st0 = await loadStats(), me = state.self;
  const pool = Array.from(state.contacts.values()).filter(forwards).concat(Array.from(dir.nodes.values()).filter((e) => forwards(e) && !state.contacts.has(e.hex)));
  const unique = (e) => pool.filter((x) => x.hex.startsWith(e.hex.slice(0, 4))).length === 1;
  const far = pool.find((e) => hasPos(e) && kmBetween(e, me) > REACH_MAX_KM + 20 && unique(e) && e.hex !== st0.cohost);
  const near = pool.find((e) => hasPos(e) && kmBetween(e, me) < 100 && unique(e) && e.hex !== st0.cohost);
  T.ok(far && near, 'fixture has a far and a near uniquely tagged repeater');
  const st = Object.assign({}, st0, { heard: [{ key: 'hop:' + far.hex.slice(0, 4), n: 5 }, { key: 'hop:' + near.hex.slice(0, 4), n: 5 }, { key: 'hop:' + near.hex.slice(0, 2), n: 5 }] });
  const firm = firmlyHeard(st);
  T.eq(Array.from(firm.keys()), [near.hex], 'only the near one is certain');
  T.eq(resolveHeard(st.heard[2], st, firm).name.startsWith('Probably '), true, 'its 1-byte tag then resolves as probable');
  T.eq(resolveHeard(st.heard[0], st, firm).c, undefined, 'the far one is not placed');
});

T.test('resolveRoute: contacts, directory entries and guesses', async () => {
  const show = (path, ps) => resolveRoute({ path, ps }).map((h) => [h.hex, h.count, h.c ? cname(h.c) : null, !!h.guess, h.dir]);
  const t5 = tag(5, 2), t7 = tag(7, 2), t2 = tag(2, 2), t1 = tag(1, 2), m1 = mapNode(1).hex.slice(0, 4);
  T.eq(show(t5 + m1 + t7 + t2 + t1, 2), [[t5, 1, 'Test Repeater 05 \u2708\ufe0f', false, false], [m1, 1, 'Test Map Node 001', false, true], [t7, 1, 'Test Repeater 07', false, false], [t2, 1, 'Test Repeater 02', false, false], [t1, 1, 'Test Repeater 01', false, false]]);
  const m2 = mapNode(2).hex.slice(0, 4), t8 = tag(8, 2), t9 = tag(9, 2), t10 = tag(10, 2), t11 = tag(11, 2);
  T.eq(show(m2 + t8 + t9 + t10 + t11 + t1, 2), [[m2, 1, 'Test Map Node 002', false, true], [t8, 1, 'Test Repeater 08', false, false], [t9, 1, 'Test Repeater 09', false, false], [t10, 1, 'Test Repeater 10', false, false], [t11, 1, 'Test Repeater 11', false, false], [t1, 1, 'Test Repeater 01', false, false]]);
  // one-byte tags: each is shared with a second contact and three map nodes; the guess is the contact nearest to the next hop
  const b12 = tag(12, 1), b13 = tag(13, 1), b1 = tag(1, 1);
  T.eq(show(b12 + b13 + b1, 1), [[b12, 6, 'Test Repeater 12', true, false], [b13, 7, 'Test Repeater 13', true, false], [b1, 5, 'Test Repeater 01', true, false]]);
  T.eq(show(tag(1, 3), 3), [[tag(1, 3), 1, 'Test Repeater 01', false, false]]);
  T.eq(show('', 1), []);
});

T.test('openRoute: the Route row names hops, marks directory and guessed ones', async () => {
  let rows = null;
  const real = infoRows;
  infoRows = (d, r) => { rows = r; return real(d, r); };
  const t5 = tag(5, 2), t7 = tag(7, 2), t2 = tag(2, 2), t1 = tag(1, 2), m1 = mapNode(1).hex.slice(0, 4);
  try {
    openRoute({ cid: 'ch:x', from: 'nobody-here', ts: 1795707187, snr: 4, hops: 5, path: t5 + m1 + t7 + t2 + t1, ps: 2 });
    await T.sleep(50);
    const route = rows.find((r) => r[0] === 'Route');
    T.eq(route[1], 'Sender \u2192 Test Repeater 05 \u2708\ufe0f (' + t5 + ') \u2192 Test Map Node 001 (' + m1 + ', from the online map) \u2192 Test Repeater 07 (' + t7 + ') \u2192 Test Repeater 02 (' + t2 + ') \u2192 Test Repeater 01 (' + t1 + ') \u2192 this node');
    T.eq(rows.find((r) => r[0] === 'Contact')[1], 'Not recorded: this node has not heard an advert from anyone with this name');
    const b12 = tag(12, 1), b13 = tag(13, 1), b1 = tag(1, 1);
    openRoute({ cid: 'ch:x', from: 'x', ts: 1, hops: 3, path: b12 + b13 + b1, ps: 1 });
    await T.sleep(50);
    T.eq(rows.find((r) => r[0] === 'Route')[1], 'Sender \u2192 probably Test Repeater 12 (' + b12 + ') \u2192 probably Test Repeater 13 (' + b13 + ') \u2192 probably Test Repeater 01 (' + b1 + ') \u2192 this node');
    T.match($('rtnote').textContent, /"Probably" marks a hop tag shared by several repeaters; the one nearest the next hop was picked\./);
  } finally { infoRows = real; }
});

async function advertLines(c) {
  const made = [], real = el;
  el = (tag, cls, text) => { const x = real(tag, cls, text); if (text) made.push(tag + ': ' + text); return x; };
  try { await showAdvertRoute(c); } finally { el = real; }
  return made;
}
T.test('showAdvertRoute: every copy of the latest advert, from sender to this node', async () => {
  const c = rep(14);
  T.ok(c, 'fixture contact Test Repeater 14');
  const all = await advertLines(c);
  // the node's own record of the advert comes first (it fills it from the packet log when it starts), as a route outwards
  T.eq(all[0], 'h3: Route from its latest advert');
  const at = all.indexOf('h3: Every copy of that advert in the packet log');
  T.ok(at > 1, 'the copies from the packet log follow it');
  T.eq(all.slice(1, at).filter((x) => x.startsWith('li: '))[0], 'li: This node', 'the recorded route starts at this node');
  const m = all.slice(at - 1);
  T.eq(m[1], 'h3: Every copy of that advert in the packet log');
  T.match(m[2], new RegExp('^p: Advert sent .* by the node’s own clock, heard here 2 times, by different routes\\. Each list runs from the node to this radio\\. 1 earlier advert is also in the log \\(search the packet log for ' + c.hex.slice(0, 12) + '\\)\\.$'));
  const heads = m.filter((x) => x.startsWith('p: ') && / hops?, \d-byte tags · SNR /.test(x));
  T.eq(heads.length, 2, 'one heading per copy');
  T.match(heads[0], / · 5 hops, 2-byte tags · SNR -3\.25 dB, RSSI -112 dBm$/);
  const lis = m.filter((x) => x.startsWith('li: '));
  T.eq(lis[0], 'li: Test Repeater 14 (sent it)');
  T.eq(lis.filter((x) => x === 'li: This node').length, 2, 'each list ends at this node');
  T.eq(lis.filter((x) => x.endsWith(' · the one this radio heard')).length, 2, 'the last hop of each copy is marked');
  T.eq(lis[1], 'li: probably Test Map Node 003 📎 (aff0, from the online map)');
});

T.test('details of a node: the route its latest advert took is shown without being asked', async () => {
  const c = rep(14);
  openDetails(contactId(c));
  T.ok(!Array.from($('detactions').__kids || []).some((b) => /advert route/i.test(T.texts(b).join(' '))), 'no button to ask for it');
  await T.sleep(300);
  T.ok(!$('detroute').hidden, 'the route box is open');
  const txt = T.texts($('detroute')).join(' | ');
  T.match(txt, /Every copy of that advert in the packet log/);
  T.match(txt, /Test Repeater 14 \(sent it\)/);
  T.match(txt, /This node/);
  // another node opened while the first is still being read: only the second one's answer is kept
  const other = Array.from(state.contacts.values()).find((x) => x.hex !== c.hex && x.type === 2);
  const slow = showAdvertRoute(c), fast = showAdvertRoute(other);
  await slow; await fast;
  T.ok(!/Test Repeater 14 \(sent it\)/.test(T.texts($('detroute')).join(' | ')), 'the earlier node’s route is not left in the box');
  try { $('detdlg').close(); } catch (e) { }
});

T.test('showAdvertRoute: a contact never heard', async () => {
  const key = 'cd'.repeat(32);
  const f = await cmd(new Writer().u8(CMD.ADD_CONTACT).bytes(fromHex(key)).u8(1).u8(0).u8(0xFF).bytes(new Uint8Array(64)).fixed('Nobody', 32).u32(0).u32(0).u32(0).done());
  T.eq(f[0], RESP.OK);
  await refreshContacts();
  const m = await advertLines(state.contacts.get(key));
  T.match(m[m.length - 1], /^p: No advert from this node is in the packet log, which goes back to .*\. It was added by key and has not been heard\.$/);
});

T.test('advert route recorded by the node: shown as a route to the repeater, on its panel and in its details', async () => {
  const c = rep(14);
  const keep = state.advRoutes.get(c.hex), sel = state.sel, len = c.pathLen;
  const realCmd = cmd, sent = [];
  try {
    // as pushed by the node when the advert arrives: key, time, path length (3 hops of 2 bytes), path as the advert carried it
    const t = Math.floor(Date.now() / 1000) - 120;
    const f = new Uint8Array(38 + 6); f[0] = 0xF4; f.set(c.key, 1); new DataView(f.buffer).setUint32(33, t, true); f[37] = 0x43; f.set(fromHex('aff0' + tag(2, 2) + tag(1, 2)), 38);
    onPush(f);
    const a = advRouteOf(c);
    T.eq(a.hops.map(toHex), [tag(1, 2), tag(2, 2), 'aff0'], 'turned round: from this node outwards');
    T.eq(a.size, 2);
    c.pathLen = 0xFF;   // no stored route
    routeSig = '';
    renderRoutePanel(c);
    T.match($('routenote').textContent, new RegExp('^Route from its latest advert, heard 2 min(utes)? ago: this node → Test Repeater 01 \\(' + tag(1, 2) + '\\) → Test Repeater 02 \\(' + tag(2, 2) + '\\) → .*aff0.* → Test Repeater 14\\. It is the way the advert came, turned round, and has not been tried; nothing is stored yet, so the next message still floods\\.'));
    T.ok(!$('routeuse').hidden, 'the advert route can be stored');
    cmd = async (frame, ...rest) => { if (frame[0] === CMD.ADD_CONTACT) { sent.push(frame); return new Uint8Array([RESP.OK]); } return realCmd(frame, ...rest); };
    await $('routeuse').onclick();
    T.eq(sent.length, 1, 'one contact update');
    T.eq(sent[0][1 + 32 + 2], 0x43, 'three hops of two bytes');
    T.eq(toHex(sent[0].slice(36, 42)), tag(1, 2) + tag(2, 2) + 'aff0', 'nearest repeater first');
    // in the details dialog it is there at once, before the packet log is read
    const m = await advertLines(c);
    T.eq(m[0], 'h3: Route from its latest advert');
    T.match(m[1], /, through 3 repeaters\. Turned round, the way it came is a route to this node:$/);
    T.eq(m.slice(2, 7), ['li: This node', 'li: Test Repeater 01 (' + tag(1, 2) + ')', 'li: Test Repeater 02 (' + tag(2, 2) + ')', m[5], 'li: Test Repeater 14']);
    // a stored route that matches: nothing to offer
    c.pathLen = 0x43; c.path = new Uint8Array(64); c.path.set(fromHex(tag(1, 2) + tag(2, 2) + 'aff0'));
    routeSig = '';
    renderRoutePanel(c);
    T.ok($('routeuse').hidden, 'no button when the stored route is the same');
    T.match(T.texts($('routeinfo')).join(' | '), /Latest advert, heard .* ago: it came the same way as the stored route/);
    // heard first-hand
    const g = f.slice(0, 38); g[37] = 0;
    onPush(g);
    T.eq(advRouteOf(c).hops.length, 0);
    T.eq(advRouteText(c, advRouteOf(c)), 'heard first-hand, with no repeater in between');
  } finally {
    cmd = realCmd; c.pathLen = len;
    if (keep) state.advRoutes.set(c.hex, keep); else state.advRoutes.delete(c.hex);
    state.sel = sel; routeSig = '';
  }
});
