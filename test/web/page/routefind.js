// The route builder's one search box (rvSuggest / rvSugPick) and where an observer's report puts a
// packet on its way (obsStage, obsRender), against the synthetic fixture (fixture/make_fixture.py).
const rep1 = () => Array.from(state.contacts.values()).find((c) => c.name === 'Test Repeater 01');
const T1 = () => rep1().hex.slice(0, 4);   // the tag of 'Test Repeater 01'
T.test('route builder search: names, key prefixes, a bare tag, and what Enter adds', async () => {
  await T.waitFor(() => dir.nodes.size > 0 && state.contacts.size > 0, 10000, 'contacts and directory');
  selectView('v:route');
  rv = { id: '', name: '', hops: [], size: 2 };
  renderRv();
  const inp = $('rvfind'), type = (v) => { inp.value = v; rvSugAt = 0; rvSuggest(); return rvSug; };
  const rep = Array.from(state.contacts.values()).find((c) => c.name === 'Test Repeater 01');
  T.ok(type('').length > 0 && !$('rvsug').hidden, 'an empty box offers the candidates');
  const k3 = rep.hex.slice(0, 6);
  T.eq(type('REPEATER 01')[0].name, 'Test Repeater 01', 'part of a name, any case');
  T.eq(type(k3)[0].name, 'Test Repeater 01', 'the start of a key');
  T.eq(rvSug[rvSug.length - 1].name, 'The tag ' + k3 + ', as typed', 'one repeater fits: the bare tag comes last');
  T.eq(type(T1().slice(0, 2) + ' ' + T1().slice(2)).some((g) => g.name === 'Test Repeater 01'), true, 'spaces in hex are ignored');
  T.eq(type('qqqq zz').length, 0);
  T.ok(T.texts($('rvsug')).join('').includes('Nothing known here matches'), 'says so when nothing fits');
  const free = ['e0e0e0', 'e1e1e1', 'e2e2e2', 'e3e3e3'].find((t) => !Array.from(state.contacts.values()).concat(Array.from(dir.nodes.values())).some((e) => forwards(e) && e.hex.startsWith(t)));
  T.eq(type(free).map((g) => g.name), ['The tag ' + free + ', as typed'], 'a tag nothing knows can still be added');
  type('repeater 01');
  rvSugPick(0);
  T.eq([rv.hops.length, toHex(rv.hops[0].key), inp.value, $('rvsug').hidden], [1, rep.hex, '', true], 'adds the contact with its whole key and clears the box');
  T.eq(type('repeater 01').some((g) => g.name === 'Test Repeater 01'), false, 'a block already in the route is not offered again');
  type(free);
  rvSugPick(0);
  T.eq([rv.hops.length, toHex(rv.hops[1].key)], [2, free], 'the bare tag');
  const far = Array.from(dir.nodes.values()).find((e) => forwards(e) && !state.contacts.has(e.hex) && e.name && e.name.length > 5);
  T.ok(type(far.name.toLowerCase()).some((g) => g.tag === far.hex.slice(0, 6) && g.note.includes('online map')), 'a search reaches the whole online map');
  rv = { id: '', name: '', hops: [], size: 2 };
  renderRv();
});

T.test('observer reports: how far a reported copy had got', async () => {
  const st = (x, v, path) => { const s = obsStage(x, v, path); return [s.k, s.text]; };
  const N = T1();
  T.eq(st({ ty: 9, rt: 2, tags: [N, 'e9e9', N] }, 0, []), [0, 'straight from this node']);
  T.eq(st({ ty: 9, rt: 2, tags: [N, 'e9e9', N] }, 2, []), [2, 'from e9e9, hop 2 of 3'], 'a trace: by which of its hashes was reported');
  T.eq(st({ ty: 7, rt: 2, tags: [N, 'e9e9'] }, 0, ['e9e9']), [1, 'from Test Repeater 01, hop 1 of 2'], 'a routed packet: by how much of its path is left');
  T.eq(st({ ty: 7, rt: 2, tags: [N, 'e9e9'] }, 0, [N, 'e9e9']), [0, 'straight from this node']);
  T.eq(st({ ty: 5, rt: 1, tags: [] }, 0, [N, 'e9e9']), [2, 'from e9e9, 2 hops out'], 'a flood: by the path it gathered');
  obs.watches.set('rvobs', { t0: Date.now() - 1000, types: [9], touched: 0, tx: new Map([[1, { q: 1, at: Date.now(), t: 1000, age: 20000, ty: 9, rt: 2, n: 1, got: 15000, tags: [N, 'e9e9', N],
    obs: [[0, [['Near', 'BAF', '', 3, -90, [], 1002]]], [2, [['Far', 'NYC', 'ab'.repeat(32), -7.5, -118, [], 1006]]]] }], [2, { q: 2, at: Date.now(), t: 1100, age: 5000, ty: 9, rt: 2, n: 1, got: 4000, tags: [N], obs: [] }]]) });
  obs.info = { on: true, err: '', lag: 6, srcs: ['https://analyzer.example'], at: Date.now() };
  const me = state.self, far = 'ab'.repeat(32);
  obs.places = new Map([[far, ['Far', 'NYC', me.lat - 2, me.lon - 2, 'Town of Farville', 'NY']]]);
  obsRender('rvobs');
  let text = T.texts($('rvobs')).join('');
  T.ok(text.includes('Farville, NY · ') && text.includes(' km away — Far (from e9e9, hop 2 of 3, SNR -7.5 dB, 6 s after sending)'), text);
  T.ok(text.includes('Region BAF, position not published — Near (straight from this node, SNR +3 dB, 2 s after sending)'), text);
  T.ok(text.indexOf('Farville') < text.indexOf('Region BAF'), 'the farthest place is listed first');
  T.ok(text.includes('2 reports from 2 places'), text);
  T.ok(text.includes('No report yet, 4 s after sending') && text.includes('Asking again for another'), 'a packet with no report is still being asked about');
  T.ok(text.includes('its newest report is 6 s old'), 'says how fresh the analyzer is');
  T.ok(!text.includes('reply'), 'a trace is not a request: no word about replies');
  const w = obs.watches.get('rvobs');
  w.tx = new Map([[3, { q: 3, at: Date.now(), t: 2000, age: 30000, ty: 7, rt: 1, n: 1, got: 20000, tags: [], ask: true, obs: [[0, [['Far', 'NYC', far, 2, -100, [N, 'e9e9'], 2010], ['Far', 'NYC', far, 5, -90, [N, 'e9e9', 'e0e0e0'], 2011]]]],
    rep: [[8, 1, 2014, [['Far', 'NYC', far, 9, -80, ['e1e1e1'], 2014]]]] }], [4, { q: 4, at: Date.now(), t: 2100, age: 200000, ty: 7, rt: 1, n: 1, got: 170000, tags: [], ask: true, obs: [], rep: [] }]]);
  obsRender('rvobs');
  text = T.texts($('rvobs')).join('');
  T.ok(text.includes('Far (from e9e9, 2 hops out, SNR +2 dB, 10 s after sending, 2 copies)'), 'one line for an observer, its first copy: ' + text);
  T.ok(text.includes('It was answered: a reply was seen 14 s after sending, coming back as a flood') && text.includes('Far (from e1e1e1, 1 hop from the sender, SNR +9 dB, 14 s after sending)'), text);
  T.ok(text.includes('No reply to it was seen by any observer'), 'a login nothing answered');
  obs.info.srcs = ['https://analyzer.example', 'https://two.example'];   // two analyzers: both are named, and a report links to the one it came from
  w.tx = new Map([[5, { q: 5, at: Date.now(), t: 3000, age: 30000, ty: 5, rt: 1, n: 1, got: 20000, tags: [], obs: [[0, [['Far', 'NYC', far, 2, -100, [N], 3004, 0], ['Alb', 'ALB', 'cd'.repeat(32), 1, -100, [N, 'e9e9'], 3005, 1]]]] }]]);
  obsRender('rvobs');
  text = T.texts($('rvobs')).join('');
  T.ok(text.includes('From analyzer.example and two.example: the newest report among them is 6 s old'), text);
  const links = []; (function walk(n) { if (typeof n.href === 'string') links.push(n.href); for (const k of n.__kids || []) if (k && (typeof k === 'object' || typeof k === 'function')) walk(k); })($('rvobs'));
  T.ok(links.includes('https://analyzer.example/#/observers/' + far.toUpperCase()) && links.includes('https://two.example/#/observers/' + 'CD'.repeat(32)), 'links: ' + links.join(' '));
  obsEnd('rvobs');
  T.eq([$('rvobs').hidden, obs.watches.size], [true, 0]);
});

T.test('route builder Check: asks a repeater its name along the blocks, with the same blocks reversed as the way back', async () => {
  const reps = Array.from(state.contacts.values()).filter((c) => c.type === 2).slice(0, 3);
  T.eq(reps.length, 3, 'three repeaters in the fixture');
  selectView('v:route');
  rv = { id: '', name: 'check test', hops: reps.map((c) => ({ key: c.key, c, name: '', tr: null, lg: null, ak: null })), size: 2 };
  renderRv();
  const size = rvSize();
  const realCmd = cmd, sent = [];
  let answer = true;
  cmd = async (frame, ...rest) => {
    if (frame[0] !== CMD.ANON_REQ) return realCmd(frame, ...rest);
    sent.push(Array.from(frame));
    const out = new Uint8Array(10); out[0] = RESP.SENT; out[1] = 0; out.set([0x44, 0x33, 0x22, 0x11], 2); out.set([0x10, 0x27, 0, 0], 6);
    if (answer) setTimeout(() => {
      const text = new TextEncoder().encode('Far Hill\nW1XYZ, call the club'), d = new Uint8Array(4 + text.length);
      new DataView(d.buffer).setUint32(0, nowSecs() + 90, true); d.set(text, 4);
      notify('bin:' + 0x11223344, d);
    }, 30);
    return out;
  };
  try {
    T.eq(await rvAsk(2), true, 'answered');
    const f = sent[0];
    T.eq(f[0], 57);
    T.eq(toHex(Uint8Array.from(f.slice(1, 33))), reps[2].hex, 'addressed to the third block');
    T.eq(f[33], 2, 'the name and owner request');
    T.eq(f[34], ((size - 1) << 6) | 2, 'two hops back, at the route’s tag size');
    T.eq(toHex(Uint8Array.from(f.slice(35))), reps[1].hex.slice(0, size * 2) + reps[0].hex.slice(0, size * 2), 'the blocks before it, nearest to it first');
    const c = state.contacts.get(reps[2].hex);
    T.eq(toHex(c.path.slice(0, size * 2)), reps[0].hex.slice(0, size * 2) + reps[1].hex.slice(0, size * 2), 'the way out is stored on the node first');
    const ak = rv.hops[2].ak;
    T.eq([ak.n, ak.ok, ak.last.name, ak.last.owner], [1, 1, 'Far Hill', 'W1XYZ, call the club']);
    T.ok(Math.abs(ak.last.skew - 90) <= 2, 'clock difference');
    T.match(rvAskLine(rv.hops[2]), /^Check: answered 1 of 1 · last try .*: there and back along these blocks in \d+\.\d s · it calls itself “Far Hill” · owner note: W1XYZ, call the club, its clock is 1?\d\d? s ahead$/);
    T.match(T.texts($('rvblocks')).join(' | '), /Check: answered 1 of 1/);
    // the first block: nothing in between, so no way back to give
    T.eq(await rvAsk(0), true);
    T.eq(sent[1].slice(33), [2, 0], 'no hops back');
    // a tag alone cannot be asked
    rv.hops.push({ key: fromHex('abcd'), c: null, name: '', tr: null, lg: null, ak: null });
    T.eq(await rvAsk(3), false);
    T.eq(sent.length, 2, 'nothing sent for a bare tag');
    rv.hops.pop();
    // no answer, and the node reports that nobody passed the request on: asked twice, each wait cut short
    answer = false;
    const before = sent.length, t0 = Date.now();
    const hopFail = setInterval(() => notify('hop:7:' + reps[2].key[0], { ok: false, sends: 5 }), 200);
    try { T.eq(await rvAsk(2), false, 'no answer'); } finally { clearInterval(hopFail); }
    T.eq(sent.length - before, 2, 'two requests');
    T.ok(Date.now() - t0 < 9000, 'both waits ended soon after the first hop gave up, not after the full time: ' + (Date.now() - t0) + ' ms');
    T.eq([rv.hops[2].ak.n, rv.hops[2].ak.ok, rv.hops[2].ak.last.tries], [2, 1, 2]);
    T.match(rvAskLine(rv.hops[2]), /^Check: answered 1 of 2 · last try .* got no answer$/);
  } finally { cmd = realCmd; }
});
