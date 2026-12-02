// The optional Yagi radio: the always-visible mode button (hidden when no Yagi radio is configured), the status
// fields it reads, and the "heard on the Yagi" marks in the packet views.

// answer GET /api/status with this body; everything else goes to the real node
function fakeStatus(body) {
  const real = fetch;
  fetch = async (u, o) => (u.startsWith('/api/status') ? { ok: true, status: 200, json: async () => body } : real(u, o));
  return () => { fetch = real; };
}
const YBASE = { radio: true, rev: PAGE_REV, yagi_configured: true, yagi_ok: true, yagi_mode: false, yagi_active: false };

T.test('yagi: against the real node (no Yagi radio) the button is hidden and every field is false', async () => {
  await pollStatus();
  T.eq(state.yagi, { configured: false, ok: false, mode: false, active: false, error: '' });
  T.eq($('yagibtn').hidden, true, 'no control when no Yagi radio is configured');
});

T.test('yagi: the real node keeps the mode even with no Yagi radio, and the page still shows nothing', async () => {
  const w = await fetch(apiUrl('/api/prefs'), { method: 'POST', body: JSON.stringify({ yagi_mode: true }) });
  T.eq(w.status, 200);
  await pollStatus();
  T.eq([state.yagi.mode, state.yagi.configured, state.yagi.active], [true, false, false], 'set, but ineffective');
  T.eq($('yagibtn').hidden, true, 'a mode with no radio behind it shows no indicator');
  await fetch(apiUrl('/api/prefs'), { method: 'POST', body: JSON.stringify({ yagi_mode: false }) });
  await pollStatus();
  T.eq(state.yagi.mode, false);
});

T.test('yagi: configured and off: a plain "Yagi: off" button', async () => {
  const restore = fakeStatus(YBASE);
  try { await pollStatus(); } finally { restore(); }
  T.eq($('yagibtn').hidden, false);
  T.eq([$('yagibtn').textContent, $('yagibtn').className], ['Yagi: off', '']);
  T.match($('yagibtn').title, /off: messages go through the shared radio/);
});

T.test('yagi: on and in use: "YAGI ON" in the warning style, saying every message goes out the directional antenna', async () => {
  const restore = fakeStatus(Object.assign({}, YBASE, { yagi_mode: true, yagi_active: true }));
  try { await pollStatus(); } finally { restore(); }
  T.eq($('yagibtn').hidden, false);
  T.eq([$('yagibtn').textContent, $('yagibtn').className], ['YAGI ON', 'on']);
  T.match($('yagibtn').title, /every message this node sends goes out through the directional antenna/);
  T.match(planText({ typical: 5000, hops: 1, how: 'x', flood: true, wait: 20000 }), /by the Yagi antenna/, 'the wait line for a message in flight says so too');
});

T.test('yagi: on but the radio cannot send yet: the button says NOT READY in the alarm style', async () => {
  const restore = fakeStatus(Object.assign({}, YBASE, { yagi_mode: true, yagi_active: false }));
  try { await pollStatus(); } finally { restore(); }
  T.eq([$('yagibtn').textContent, $('yagibtn').className], ['YAGI ON: NOT READY', 'on bad']);
  T.match($('yagibtn').title, /through the shared radio/);
  T.ok(!/by the Yagi antenna/.test(planText({ typical: 5000, hops: 1, how: 'x', flood: false, wait: 20000 })), 'nothing is said to go by the Yagi while it does not');
});

T.test('yagi: configured but the radio did not start: shown, with the reason', async () => {
  const restore = fakeStatus(Object.assign({}, YBASE, { yagi_ok: false, yagi_mode: true, yagi_error: 'cannot open /dev/spidev1.0: Device or resource busy' }));
  try { await pollStatus(); } finally { restore(); }
  T.eq($('yagibtn').hidden, false);
  T.match($('yagibtn').title, /did not start: cannot open \/dev\/spidev1.0/);
  T.eq($('yagibtn').className, 'on bad');
});

T.test('yagi: a status without the fields (an older node) leaves the button as it was', async () => {
  const restore = fakeStatus({ radio: true, rev: PAGE_REV });
  const before = JSON.stringify(state.yagi);
  try { await pollStatus(); } finally { restore(); }
  T.eq(JSON.stringify(state.yagi), before);
});

T.test('yagi: clicking posts the opposite mode to /api/prefs; a refusal changes nothing', async () => {
  let restore = fakeStatus(YBASE);
  try { await pollStatus(); } finally { restore(); }
  const posts = H.posts((e) => ({ ok: true, status: 200, json: async () => ({}), text: async () => '' }));
  restore = fakeStatus(Object.assign({}, YBASE, { yagi_mode: true, yagi_active: true }));
  try { await $('yagibtn').onclick(); } finally { restore(); posts.restore(); }
  T.eq(posts.map((p) => [p.path, JSON.parse(p.body)]), [['/api/prefs', { yagi_mode: true }]]);
  T.eq(state.yagi.mode, true);
  const bad = H.posts((e) => ({ ok: false, status: 401, json: async () => ({}) }));
  try { await $('yagibtn').onclick(); } finally { bad.restore(); }
  T.eq(state.yagi.mode, true, 'the refused click (to turn it off) changed nothing');
  T.match($('bannertext').textContent, /did not take the Yagi setting/);
  hideBanner();
});

// one packet-log record as the node writes it: time, flags, snr x4, rssi, length, packet, [yagi snr x4, yagi rssi when bit 2]
const pkRec = (raw, flags, snr4, rssi, ysnr4, yrssi) => {
  const extra = (flags & 4) ? 2 : 0, b = new Uint8Array(8 + raw.length + extra);
  new DataView(b.buffer).setUint32(0, 1700000000, true); b[4] = flags; b[5] = snr4 & 255; b[6] = rssi & 255; b[7] = raw.length; b.set(raw, 8);
  if (extra) { b[8 + raw.length] = ysnr4 & 255; b[9 + raw.length] = yrssi & 255; }
  return b;
};
async function readRecords(...recs) {
  const body = new Uint8Array(recs.reduce((n, r) => n + r.length, 0));
  let at = 0;
  for (const r of recs) { body.set(r, at); at += r.length; }
  const real = fetch;
  fetch = async (u, o) => (u.startsWith('/api/packets') ? { ok: true, status: 200, arrayBuffer: async () => body.buffer } : real(u, o));
  try { return await readPacketLog(false); } finally { fetch = real; }
}

T.test('yagi: packet log records: bit 0 = not on air, bit 1 = heard on the Yagi, bit 2 = on both; old records read as before', async () => {
  const raw = state.log.find((e) => e.p).raw;
  // old-format records (flags 0, 1, 2), then new ones: Yagi only, both (with the Yagi's figures after the packet), and a plain one after it
  const list = await readRecords(pkRec(raw, 0, 20, -90), pkRec(raw, 1, 48, -30), pkRec(raw, 2, -10, -110), pkRec(raw, 6, -12, -101, 39, -75), pkRec(raw, 0, 8, -80));
  T.eq(list.length, 5, 'the two extra bytes of a both-record are not taken for the next record');
  T.eq(list.map((e) => [e.loop, e.yagi, e.rx, e.snr, e.rssi]), [[false, false, '', 5, -90], [true, false, '', 12, -30], [false, true, 'y', -2.5, -110], [false, true, 'b', -3, -101], [false, false, '', 2, -80]]);
  T.eq([list[2].ysnr, list[2].yrssi], [-2.5, -110], 'a Yagi-only record: its figures are the Yagi\'s');
  T.eq([list[3].ysnr, list[3].yrssi], [9.75, -75], 'a both-record: the second pair is the Yagi\'s, the first the vertical antenna\'s');
  T.eq(list.map((e) => e.t), list.map(() => 1700000000000));
  // a both-record cut short is dropped, not misread
  const cut = pkRec(raw, 6, -12, -101, 39, -75);
  T.eq((await readRecords(pkRec(raw, 0, 1, -1), cut.slice(0, cut.length - 1))).length, 1);
});

T.test('yagi: a live packet from the Yagi (push 0xF5) is logged as heard on it, and counted; 0xF3 is the hop report again', async () => {
  const raw = state.log.find((e) => e.p).raw;
  const mk = (src, snr, rssi, ysnr, yrssi) => { const f = new Uint8Array(6 + raw.length); f[0] = PUSH.LOG_RX_SRC; f[1] = snr; f[2] = rssi & 255; f[3] = src; f[4] = ysnr; f[5] = yrssi & 255; f.set(raw, 6); return f; };
  const n = state.rxCount, len = state.log.length;
  onPush(mk(1, 22, -101, 22, -101));
  T.eq(state.log.length, len + 1);
  let e = state.log[state.log.length - 1];
  T.eq([e.loop, e.yagi, e.rx, e.snr, e.rssi, e.ysnr, e.yrssi], [false, true, 'y', 5.5, -101, 5.5, -101]);
  T.eq(e.raw, raw);
  onPush(mk(2, -12, -99, 39, -70));
  e = state.log[state.log.length - 1];
  T.eq([e.yagi, e.rx, e.snr, e.rssi, e.ysnr, e.yrssi], [true, 'b', -3, -99, 9.75, -70]);
  T.eq(state.rxCount, n + 2);
  const plain = new Uint8Array(raw.length + 3); plain[0] = PUSH.LOG_RX; plain[1] = 22; plain[2] = (-101) & 255; plain.set(raw, 3);
  onPush(plain);
  e = state.log[state.log.length - 1];
  T.eq([e.yagi, e.rx], [false, ''], 'a packet from the vertical antenna is not marked');
  const logN = state.log.length;
  onPush(new Uint8Array([0xF3, 1, 2, 4, 0x77]));   // the node stopped watching a packet of ours for its first hop
  T.eq(state.log.length, logN, 'a hop report is no packet');
});

T.test('yagi: the packet log row tags where it was heard: Yagi only (tinted row), Yagi + vertical with both SNRs, nothing for vertical only', async () => {
  const raw = state.log.find((e) => e.p).raw;
  const mk = (rx) => ({ loop: false, yagi: !!rx, rx, t: Date.now(), snr: -3, rssi: -101, ysnr: rx === 'y' ? -3 : 9.75, yrssi: rx === 'y' ? -101 : -75, raw, p: parsePacket(raw) });
  const texts = (e) => T.texts(logRow(e)).join('|');
  const y = texts(mk('y')), b = texts(mk('b')), v = texts(mk(''));
  T.match(y, /Yagi only/); T.ok(!/Yagi \+ vertical/.test(y));
  T.match(b, /Yagi \+ vertical/); T.ok(!/Yagi only/.test(b));
  T.ok(!/Yagi/.test(v), 'no tag on a plain reception: ' + v);
  T.ok(!/ Y(\||$)/.test(y + b + v), 'the old " Y" suffix is gone');
  T.match(b, /V -3 \/ Y \+9\.75/, 'both antennas\' SNRs');
  T.match(b, /V -101 \/ Y -75/, 'and RSSIs');
  T.ok(/\|-3\|/.test(y) && !/V -3/.test(y), 'Yagi only: the one figure');
  const tagOf = (e) => { let found = null; const walk = (n) => { if (!n || (typeof n !== 'object' && typeof n !== 'function')) return; if (typeof n.className === 'string' && /\brxtag\b/.test(n.className)) found = n; for (const k of n.__kids || []) walk(k); }; walk(logRow(e)); return found; };
  T.match(tagOf(mk('y')).title, /Heard only by the Yagi: turn Yagi mode on before replying/);
  T.match(tagOf(mk('y')).className, /\by\b/);
  T.match(tagOf(mk('b')).title, /vertical SNR -3 dB, Yagi SNR \+9\.75 dB/);
  T.eq(tagOf(mk('')), null);
  T.eq(tagOf({ loop: true, yagi: false, rx: '', t: Date.now(), snr: 1, rssi: -1, raw, p: parsePacket(raw) }), null);
  const trClass = (e) => { let cls = null; const walk = (n) => { if (!n || (typeof n !== 'object' && typeof n !== 'function') || cls) return; if (typeof n.className === 'string' && /\bpkt\b/.test(n.className)) cls = n.className; for (const k of n.__kids || []) walk(k); }; walk(logRow(e)); return cls; };
  T.match(trClass(mk('y')), /\byonly\b/);
  T.ok(!/yonly/.test(trClass(mk('b'))) && !/yonly/.test(trClass(mk(''))), 'only Yagi-only rows are tinted');
});

T.test('yagi: the text search finds "yagi" (both kinds) and "yagi only" (only the Yagi-only ones)', async () => {
  const raw = state.log.find((e) => e.p).raw;
  const mk = (rx) => ({ loop: false, yagi: !!rx, rx, t: Date.now(), snr: -3, rssi: -101, ysnr: 9.75, yrssi: -75, raw, p: parsePacket(raw) });
  const y = mk('y'), b = mk('b'), v = mk('');
  const found = (e, q) => q.split(' ').every((w) => logText(e).includes(w));
  T.ok(found(y, 'yagi') && found(b, 'yagi') && !found(v, 'yagi'));
  T.ok(found(y, 'yagi only') && !found(b, 'yagi only') && !found(v, 'yagi only'));
  T.ok(found(b, 'yagi + vertical') && !found(y, 'yagi + vertical'));
});

T.test('yagi: the other packet views say it too: flood-watch copies and the advert route', async () => {
  T.eq(rxSnrText({ snr: -2.5, rx: '' }), 'SNR -2.5 dB');
  T.eq(rxSnrText({ snr: -2.5, rx: 'y' }), 'SNR -2.5 dB (Yagi only)');
  T.eq(rxSnrText({ snr: -3, rx: 'b', ysnr: 9.75 }), 'SNR V -3 / Y +9.75 dB (Yagi + vertical)');
  T.eq(rxNote({ rx: '' }), '');
  T.match(rxNote({ rx: 'y' }), /Yagi only/);
  T.match(rxNote({ rx: 'b', ysnr: 9.75, yrssi: -75 }), /both antennas.*SNR \+9\.75 dB, RSSI -75/);
});

// ---- messages

let rxSeq = 9100000;
const rxLine = (cid, over) => ({ s: ++rxSeq, c: cid, m: Object.assign({ id: newId(), d: 'i', t: 'hi', ts: nowSecs(), snr: 2, hops: 1, path: '55', ps: 1 }, over) });
function bubbles(cid) {   // the incoming bubbles of a conversation as rendered, each as its texts, plus its tag element
  state.sel = cid;
  renderMsgs(true);
  const out = [];
  const walk = (n, into) => { if (!n || (typeof n !== 'object' && typeof n !== 'function')) return; if (typeof n.className === 'string' && /\brxtag\b/.test(n.className)) into.tag = n; for (const k of n.__kids || []) walk(k, into); };
  for (const b of $('msgs').__kids || []) {
    if (!b || typeof b.className !== 'string' || !/\bmsg\b/.test(b.className)) continue;
    const info = { text: T.texts(b).join('|'), tag: null };
    walk(b, info);
    out.push(info);
  }
  return out;
}

T.test('yagi: message bubbles (direct and channel) carry the antenna tag in the meta line: Yagi only, Yagi + vertical, nothing otherwise', async () => {
  const c = await H.contact(H.key(0x51), 'YG dm', { path: [fromHex('33')] });
  for (const cid of [contactId(c), 'ch:' + 'ab'.repeat(16)]) {
    H.push(rxLine(cid, { t: 'plain one' }));
    H.push(rxLine(cid, { t: 'yagi one', rx: 'y', ysnr: 6.5, yrssi: -99, snr: 6.5 }));
    H.push(rxLine(cid, { t: 'both one', rx: 'b', ysnr: 9.75, yrssi: -75, snr: -3 }));
    const bs = bubbles(cid).filter((x) => /plain one|yagi one|both one/.test(x.text));
    T.eq(bs.length, 3, cid);
    T.ok(!/Yagi/.test(bs[0].text) && bs[0].tag === null, 'vertical only (no rx): no tag: ' + bs[0].text);
    T.match(bs[1].text, /Yagi only/); T.ok(!/Yagi \+ vertical/.test(bs[1].text));
    T.match(bs[1].tag.title, /Heard only by the Yagi: turn Yagi mode on before replying/);
    T.match(bs[1].tag.className, /\by\b/);
    T.match(bs[2].text, /Yagi \+ vertical/); T.ok(!/Yagi only/.test(bs[2].text));
    T.match(bs[2].tag.title, /vertical SNR -3 dB, Yagi SNR \+9\.75 dB/);
    T.ok(!/\by\b/.test(bs[2].tag.className), 'the subtle one is not highlighted');
    T.match(bs[2].text, /SNR -3/, 'the line still gives the vertical antenna\'s SNR');
  }
  state.sel = null;
});

T.test('yagi: the message\'s info dialog lists both antennas\' figures', async () => {
  const dlgRows = (m) => { openRoute(m); return T.texts($('rtinfo')).join('|'); };
  const base = { id: 'x1', d: 'i', t: 't', ts: nowSecs(), cid: 'c:feedfacecafe', hops: 1, path: '55', ps: 1 };
  const plain = dlgRows(Object.assign({}, base, { snr: 2 }));
  T.ok(!/Antenna|Yagi/.test(plain), 'nothing for vertical only: ' + plain);
  const y = dlgRows(Object.assign({}, base, { snr: 6.5, rx: 'y', ysnr: 6.5, yrssi: -99 }));
  T.match(y, /Heard only by the Yagi \(SNR \+6\.5 dB, RSSI -99 dBm\): turn Yagi mode on before replying/);
  const b = dlgRows(Object.assign({}, base, { snr: -3, rx: 'b', ysnr: 9.75, yrssi: -75 }));
  T.match(b, /vertical SNR -3 dB, Yagi SNR \+9\.75 dB/);
  try { $('rtdlg').close(); } catch (e) { }
});
