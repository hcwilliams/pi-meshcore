// Direct messages from the page's side: submit() hands the message to the node (POST /api/send),
// retry() and Cancel ask it (POST /api/retry, /api/cancel), and what it shows comes from the lines
// the node writes (0xF2). The tries themselves (route, RESET_PATH, floods, timings) are the service's
// and are tested in test/test_web_outbox and in the contract scenarios.
// The fake radio hears nothing here, so nothing is ever acknowledged.
const ROUTE = [fromHex('11'), fromHex('22')];
const sentBody = (e) => JSON.parse(e.body);

async function send(c, text) {
  select(contactId(c));
  $('text').value = text;
  submit();
  const msgs = conv(contactId(c)).msgs;
  return msgs[msgs.length - 1];
}

T.test('submit() hands a direct message to the node: POST /api/send, shown as sending, not filed by the page', async () => {
  const c = await H.contact(H.key(1), 'DM default', { path: ROUTE });
  const posts = H.posts();
  let m;
  try {
    m = await send(c, 'dm default');
    T.eq([m.d, m.t, m.st, m.ob, m.attempt], ['o', 'dm default', 'sending', 1, 0]);
    T.match(m.id, /^[0-9a-f]{12}$/, 'a 12 digit id chosen by the page');
    T.eq($('text').value, '', 'composer cleared');
    await H.until(() => m.st === 'sent', 10000, 'the first try went out');
    await flushOutbox();
  } finally { posts.restore(); }
  const mine = posts.filter((p) => p.path === '/api/send');
  T.eq(mine.length, 1, 'one hand-over');
  T.eq(sentBody(mine[0]), { id: m.id, c: contactId(c), t: 'dm default' });
  T.eq(posts.filter((p) => p.path === '/api/history' && String(p.body).includes(m.id)).length, 0, 'the page did not file the message: the node does');
  T.eq([m.flood, m.onRoute, m.attempt], [false, 1, 0], 'what the node wrote');
  T.eq(H.line(m), 'sent along the stored route, waiting for confirmation');
  const h = await H.history();
  T.eq([h[contactId(c)][m.id].st, h[contactId(c)][m.id].ob], ['sent', 1], 'the node wrote it to the history');
  await cancelMsg(m);   // do not leave it retrying into the other tests
});

T.test('the first line from the node replaces the page\'s guess of the time and state', async () => {
  const c = await H.contact(H.key(2), 'DM first line', { path: null });
  const real = fetch;
  let release;
  const held = new Promise((r) => { release = r; });
  fetch = async (u, o) => { if (o && o.method === 'POST' && u.startsWith('/api/send')) await held; return real(u, o); };
  let m;
  try {
    m = await send(c, 'first line');
    const guess = m.ts, was = histSeq;
    H.push({ s: histSeq + 1, c: contactId(c), m: { id: m.id, d: 'o', t: 'first line', ts: guess + 7, ob: 1, attempt: 0, st: 'sending', flood: null, onRoute: null, floods: null, purged: null, ack: null, trip: null, late: null, err: null } });
    T.eq([m.ts, m.st], [guess + 7, 'sending'], 'the node\'s time of the message');
    histSeq = was;   // the line was made up: the node's own lines carry on from where they were
  } finally { fetch = real; release(); }
  await cancelMsg(m);
});

T.test('a hand-over the node refuses is shown on the message and is not saved', async () => {
  const c = await H.contact(H.key(3), 'DM refused', { path: null });
  const posts = H.posts((e) => (e.path === '/api/send' ? { ok: false, status: 429, json: async () => ({}) } : null));
  let m;
  try {
    m = await send(c, 'refused');
    await H.until(() => m.st === 'fail', 3000);
    await flushOutbox();
  } finally { posts.restore(); }
  T.eq([m.st, m.err], ['fail', 'Not handed to the node: 429']);
  T.eq(H.line(m), 'Not handed to the node: 429');
  T.eq(posts.filter((p) => p.path === '/api/history').length, 0, 'nothing filed');
});

T.test('a hand-over that cannot reach the node at all', async () => {
  const c = await H.contact(H.key(4), 'DM offline', { path: null });
  const real = fetch;
  fetch = (u, o) => (o && o.method === 'POST' && u.startsWith('/api/send') ? Promise.reject(new Error('Failed to fetch')) : real(u, o));
  let m;
  try { m = await send(c, 'unreachable'); await H.until(() => m.st === 'fail', 3000); } finally { fetch = real; }
  T.eq([m.st, m.err], ['fail', 'Not handed to the node: Failed to fetch']);
});

T.test('a command to a repeater (a managed contact) still goes out from the page, as before', async () => {
  const c = await H.contact(H.key(5), 'DM repeater', { path: ROUTE, type: 2 });
  const log = H.spy();
  const posts = H.posts();
  let m;
  try {
    m = await send(c, 'ver');
    await H.until(() => m.st === 'chsent', 5000);
    await flushOutbox();
  } finally { log.restore(); posts.restore(); }
  T.eq([m.cli, m.ob], [1, undefined]);
  T.eq(log.filter((e) => e.code === CMD.SEND_TXT).map((e) => e.b[1]), [1], 'SEND_TXT of type 1 (a command), by the page');
  T.eq(posts.filter((p) => p.path === '/api/send').length, 0);
  T.eq(posts.filter((p) => p.path === '/api/history' && String(p.body).includes(m.id)).length > 0, true, 'filed by the page');
});

T.test('Retry: POST /api/retry with the message (c and t as well), shown as sending until the node says more', async () => {
  const c = await H.contact(H.key(6), 'DM retry', { path: null });
  select(contactId(c));
  const m = { id: H.key(6).slice(0, 12), d: 'o', t: 'try again', ts: nowSecs() - 100, attempt: 5, st: 'fail', ob: 1, err: 'x', purged: 1, cid: contactId(c) };
  conv(contactId(c)).msgs.push(m);
  const posts = H.posts((e) => (e.path === '/api/retry' ? { ok: true, status: 200, json: async () => ({ ok: true }) } : null));
  try { retry(m); await T.sleep(50); } finally { posts.restore(); }
  T.eq(posts.map((p) => [p.path, sentBody(p)]), [['/api/retry', { id: m.id, c: contactId(c), t: 'try again' }]]);
  T.eq([m.st, m.err], ['sending', undefined]);
});

T.test('Retry on a message from before the node delivered them: the node adopts it (ob from then on)', async () => {
  const c = await H.contact(H.key(7), 'DM adopt', { path: null });
  select(contactId(c));
  const m = { id: 'abcdefabcdef', d: 'o', t: 'old one', ts: nowSecs() - 100, attempt: 2, st: 'unknown', cid: contactId(c) };
  conv(contactId(c)).msgs.push(m);
  const posts = H.posts();
  try { retry(m); await H.until(() => m.st === 'sent', 10000, 'sent by the node'); } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/retry').map(sentBody), [{ id: 'abcdefabcdef', c: contactId(c), t: 'old one' }]);
  T.eq(m.ob, 1);
  const h = await H.history();
  T.eq([h[contactId(c)]['abcdefabcdef'].ob, h[contactId(c)]['abcdefabcdef'].ts > nowSecs() - 30], [1, true], 'in the history with a new time');
  await cancelMsg(m);
});

T.test('Retry on a message the node refuses to take shows that, locally', async () => {
  const c = await H.contact(H.key(8), 'DM retry 409', { path: null });
  select(contactId(c));
  const m = { id: '111111111111', d: 'o', t: 'nope', ts: nowSecs(), attempt: 0, st: 'fail', ob: 1, cid: contactId(c) };
  conv(contactId(c)).msgs.push(m);
  const posts = H.posts((e) => ({ ok: false, status: 409, json: async () => ({}) }));
  try { retry(m); await H.until(() => m.st === 'fail' && m.err, 3000); } finally { posts.restore(); }
  T.eq(m.err, 'Not handed to the node: 409');
});

T.test('Cancel: POST /api/cancel with the id; the node\'s line then turns it into a failure', async () => {
  const c = await H.contact(H.key(9), 'DM cancel', { path: ROUTE });
  const posts = H.posts();
  let m;
  try {
    m = await send(c, 'cancel me');
    await H.until(() => m.st === 'sent', 10000);
    await cancelMsg(m);
    await H.until(() => m.st === 'fail', 5000, 'the node\'s line');
  } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/cancel').map(sentBody), [{ id: m.id }]);
  T.eq([m.st, m.err], ['fail', 'Cancelled']);
  T.eq(H.line(m), 'Cancelled');
});

T.test('Retry shows for failed and unknown messages, Cancel only for messages the node is delivering', async () => {
  const c = await H.contact(H.key(10), 'DM buttons', { path: null });
  const id = contactId(c);
  const mk = (st, extra) => Object.assign({ id: newId(), d: 'o', t: st, ts: nowSecs(), attempt: 0, st, cid: id }, extra);
  const list = conv(id).msgs;
  list.length = 0;
  list.push(mk('fail', { ob: 1 }), mk('unknown'), mk('sending', { ob: 1 }), mk('sent', { ob: 1 }), mk('sent'), mk('ok', { ob: 1 }));
  select(id);
  // render once and read the buttons made for each message, in order
  const n0 = T.created.length;
  renderMsgs(true);
  const made = T.created.slice(n0).filter((e) => e.tagName === 'BUTTON' && ['Retry', 'Cancel'].includes(e.textContent)).map((e) => e.textContent);
  T.eq(made, ['Retry', 'Retry', 'Cancel', 'Cancel'], 'fail+ob: Retry; unknown: Retry; sending+ob: Cancel; sent+ob: Cancel; sent without ob and ok: none');
});
