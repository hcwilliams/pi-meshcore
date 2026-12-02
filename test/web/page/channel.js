// Channel messages from the page's side: submit() hands them to the node (POST /api/send, like a direct
// message), the node sends them, listens for a repeater passing them on and sends them again, and the page
// shows the lines it writes (0xF2). The watching and the resending (one watch per message, found by the exact
// bytes of its packet) are the service's: see test/test_web_channel and the contract scenarios.
// The fake radio hears nothing here, so no repeater is ever heard.
let seqN = 9000000;
const pub = () => state.channels.find((x) => x.name === 'Public');
const sentBody = (e) => JSON.parse(e.body);
const chanLine = (ch, id, over) => ({ s: ++seqN, c: chanId(ch), m: Object.assign({ id, d: 'o', t: 'x', ts: nowSecs(), ob: 1, attempt: 0, st: 'chsent', sends: 1, rep: null, quiet: null, err: null }, over) });
const localChan = (ch, id, over) => { const m = Object.assign({ id, d: 'o', t: 'x', ts: nowSecs(), ob: 1, attempt: 0, st: 'sending', cid: chanId(ch) }, over); conv(chanId(ch)).msgs.push(m); return m; };

async function sendTo(id, text) {
  select(id);
  $('text').value = text;
  submit();
  const msgs = conv(id).msgs;
  return msgs[msgs.length - 1];
}

T.test('submit() on a channel hands the message to the node: POST /api/send with the channel as target, not filed by the page, no command sent', async () => {
  const ch = pub(), log = H.spy(), posts = H.posts();
  let m;
  try {
    m = await sendTo(chanId(ch), 'chan handed over');
    T.eq([m.d, m.t, m.st, m.ob, m.attempt], ['o', 'chan handed over', 'sending', 1, 0]);
    T.match(m.id, /^[0-9a-f]{12}$/, 'a 12 digit id chosen by the page');
    T.eq($('text').value, '', 'composer cleared');
    await H.until(() => m.st === 'chsent' && m.sends === 1, 10000, 'the node sent it and says so');
    await flushOutbox();
  } finally { log.restore(); posts.restore(); }
  const mine = posts.filter((p) => p.path === '/api/send');
  T.eq(mine.length, 1, 'one hand-over');
  T.eq(sentBody(mine[0]), { id: m.id, c: chanId(ch), t: 'chan handed over' });
  T.eq(posts.filter((p) => p.path === '/api/history' && String(p.body).includes(m.id)).length, 0, 'the page did not file the message: the node does');
  T.eq(log.filter((e) => e.code === CMD.SEND_CHAN_TXT).length, 0, 'the page sends no channel command itself');
  T.eq(H.line(m), 'sent');
  const h = await H.history();
  T.eq([h[chanId(ch)][m.id].st, h[chanId(ch)][m.id].ob, h[chanId(ch)][m.id].sends], ['chsent', 1, 1], 'the node wrote it to the history');
  await cancelMsg(m);   // listening stops: nothing is sent again into the other tests
  await H.until(() => !m.err || m.st === 'chsent', 3000);
});

T.test('two channel messages one after the other: two hand-overs, each followed by its own lines', async () => {
  const ch = pub(), posts = H.posts();
  let a, b;
  try {
    a = await sendTo(chanId(ch), 'first of two');
    b = await sendTo(chanId(ch), 'second of two');
    await H.until(() => a.sends === 1 && b.sends === 1, 10000, 'both sent');
  } finally { posts.restore(); }
  T.ok(a.id !== b.id);
  T.eq(posts.filter((p) => p.path === '/api/send').map((p) => sentBody(p).t), ['first of two', 'second of two']);
  T.eq([a.st, b.st, a.rep, b.rep], ['chsent', 'chsent', undefined, undefined]);
  await cancelMsg(a); await cancelMsg(b);
});

T.test('the lines the node writes are what the page shows: sent, heard repeaters, quiet, refused', async () => {
  const ch = pub();
  const was = histSeq;   // the lines below are made up: the node's own lines carry on from where they were
  const m = localChan(ch, 'c1c1c1c1c1c1');
  H.push(chanLine(ch, m.id, { st: 'chsent', sends: 1 }));
  T.eq(H.line(m), 'sent');
  H.push(chanLine(ch, m.id, { st: 'chsent', sends: 1, rep: 1 }));
  T.eq(H.line(m), 'sent · heard 1 repeater pass it on');
  H.push(chanLine(ch, m.id, { st: 'chsent', sends: 1, rep: 2 }));
  T.eq(H.line(m), 'sent · heard 2 repeaters pass it on');
  H.push(chanLine(ch, m.id, { st: 'sending', sends: 1, rep: null, quiet: null }));
  T.eq(H.line(m), 'sending…');
  H.push(chanLine(ch, m.id, { st: 'chsent', sends: 3, rep: null, quiet: 1 }));
  T.eq(H.line(m), 'sent 3 times · no repeater was heard passing it on');
  H.push(chanLine(ch, m.id, { st: 'chsent', sends: 3, rep: 1, quiet: null }));
  T.eq(H.line(m), 'sent 3 times · heard 1 repeater pass it on', 'null clears quiet');
  H.push(chanLine(ch, m.id, { st: 'fail', sends: null, rep: null, quiet: null, err: 'The node refused the message' }));
  T.eq(H.line(m), 'not sent: the node refused the message');
  T.eq(conv(chanId(ch)).msgs.filter((x) => x.id === m.id).length, 1, 'still one message');
  histSeq = was;
});

T.test('a hand-over the node refuses (unknown channel, queue full) is shown on the message and is not saved', async () => {
  const ch = pub();
  for (const status of [404, 429]) {
    const posts = H.posts((e) => (e.path === '/api/send' ? { ok: false, status, json: async () => ({}) } : null));
    let m;
    try {
      m = await sendTo(chanId(ch), 'refused ' + status);
      await H.until(() => m.st === 'fail', 3000);
      await flushOutbox();
    } finally { posts.restore(); }
    T.eq(m.err, 'Not handed to the node: ' + status);
    T.eq(H.line(m), 'not sent: not handed to the node: ' + status);
    T.eq(posts.filter((p) => p.path === '/api/history').length, 0, 'not saved');
  }
});

T.test('Retry on a failed channel message: POST /api/retry with id, channel and text; the old verdict is cleared here until the node writes its lines', async () => {
  const ch = pub();
  select(chanId(ch));
  const m = localChan(ch, 'd1d1d1d1d1d1', { st: 'fail', err: 'The node refused the message', t: 'try the channel again' });
  const posts = H.posts((e) => (e.path === '/api/retry' ? { ok: true, status: 200, json: async () => ({ ok: true }) } : null));
  try { retry(m); await T.sleep(50); } finally { posts.restore(); }
  T.eq(posts.map((p) => [p.path, sentBody(p)]), [['/api/retry', { id: m.id, c: chanId(ch), t: 'try the channel again' }]]);
  T.eq([m.st, m.err], ['sending', undefined]);
});

T.test('Retry on a channel message from before the node sent them: adopted by the node (ob from then on), sent, listened for', async () => {
  const ch = pub();
  select(chanId(ch));
  const m = { id: 'e1e1e1e1e1e1', d: 'o', t: 'old channel message', ts: nowSecs() - 100, attempt: 0, st: 'unknown', cid: chanId(ch) };
  conv(chanId(ch)).msgs.push(m);
  const posts = H.posts();
  try { retry(m); await H.until(() => m.st === 'chsent' && m.sends === 1, 10000, 'sent by the node'); } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/retry').map(sentBody), [{ id: 'e1e1e1e1e1e1', c: chanId(ch), t: 'old channel message' }]);
  T.eq(m.ob, 1);
  await cancelMsg(m);
});

T.test('Cancel shows for a channel message the node is still listening for, not once it has a verdict', async () => {
  const ch = pub();
  select(chanId(ch));
  const list = conv(chanId(ch)).msgs;
  list.length = 0;
  const mk = (over) => Object.assign({ id: newId(), d: 'o', t: 'b', ts: nowSecs(), attempt: 0, ob: 1, cid: chanId(ch) }, over);
  list.push(mk({ st: 'sending' }), mk({ st: 'chsent', sends: 1 }), mk({ st: 'chsent', sends: 1, rep: 1 }), mk({ st: 'chsent', sends: 3, quiet: 1 }), mk({ st: 'fail', err: 'x' }), mk({ st: 'chsent', sends: 1, ob: undefined }));
  const n0 = T.created.length;
  renderMsgs(true);
  const made = T.created.slice(n0).filter((e) => e.tagName === 'BUTTON' && ['Retry', 'Cancel'].includes(e.textContent)).map((e) => e.textContent);
  T.eq(made, ['Cancel', 'Cancel', 'Retry'], 'sending: Cancel; sent, nothing heard yet: Cancel; heard, quiet: none; failed: Retry; from before the node: none');
});

T.test('a command to a repeater is still sent by the page, not handed to the node', async () => {
  const c = await H.contact(H.key(0x41), 'CH repeater', { path: null, type: 2 });
  const posts = H.posts(), log = H.spy();
  try {
    select(contactId(c));
    $('text').value = 'ver';
    submit();
    await H.until(() => log.some((e) => e.code === CMD.SEND_TXT), 5000, 'the command');
    await flushOutbox();
  } finally { posts.restore(); log.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/send').length, 0);
  const e = log.find((x) => x.code === CMD.SEND_TXT);
  T.eq(e.b[1], 1, 'txt_type 1: a command');
});
