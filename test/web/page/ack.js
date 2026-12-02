// What the page does with the lines the node pushes (0xF2) for direct messages: delivery states,
// late confirmations, lines that are already in the history, and lines that arrive before it is read.
const ROUTE = [fromHex('33'), fromHex('44')];
let seqN = 7000000;   // far above anything in the fixture's history
const mk = (c, id, over) => ({ s: ++seqN, c: contactId(c), m: Object.assign({ id, d: 'o', t: 'x', ts: nowSecs(), ob: 1, attempt: 0, st: 'sending', flood: null, onRoute: null, floods: null, purged: null, ack: null, trip: null, late: null, err: null }, over) });
const local = (c, id, st) => { const m = { id, d: 'o', t: 'x', ts: nowSecs(), ob: 1, attempt: 0, st: st || 'sending', cid: contactId(c) }; conv(contactId(c)).msgs.push(m); return m; };

T.test('a line from the node updates the message with the same id; null clears what no longer applies', async () => {
  const c = await H.contact(H.key(0x21), 'ACK states', { path: ROUTE });
  const m = local(c, 'a1a1a1a1a1a1');
  H.push(mk(c, m.id, { st: 'sent', flood: false, onRoute: 1, ack: 305419896, purged: null, attempt: 0 }));
  T.eq([m.st, m.flood, m.onRoute, m.ack], ['sent', false, 1, 305419896]);
  T.eq(H.line(m), 'sent along the stored route, waiting for confirmation');
  H.push(mk(c, m.id, { st: 'sending', attempt: 1, flood: false, onRoute: 1, ack: 305419896 }));
  T.eq(H.line(m), 'sending… (try 2)');
  H.push(mk(c, m.id, { st: 'sent', attempt: 4, flood: true, onRoute: 4, floods: 1, purged: 1, ack: 9 }));
  T.eq(H.line(m), 'sent as a flood, waiting for confirmation (try 5, stored route removed)');
  H.push(mk(c, m.id, { st: 'ok', attempt: 4, flood: true, onRoute: 4, floods: 1, purged: 1, ack: 9, trip: 2500 }));
  T.eq(H.line(m), 'delivered in 2.5 s by flood, after the stored route failed and was removed');
  T.eq(conv(contactId(c)).msgs.filter((x) => x.id === m.id).length, 1, 'still one message');
});

T.test('a failed message: not delivered, the stored route note, or the node\'s reason', async () => {
  const c = await H.contact(H.key(0x22), 'ACK fail', { path: ROUTE });
  const m = local(c, 'b2b2b2b2b2b2');
  H.push(mk(c, m.id, { st: 'fail', attempt: 5, flood: true, onRoute: 4, floods: 2, purged: 1 }));
  T.eq(H.line(m), 'not delivered · the stored route got no confirmation and was removed');
  H.push(mk(c, m.id, { st: 'fail', err: 'Contact is not known to the node', purged: null }));
  T.eq(H.line(m), 'Contact is not known to the node');
  H.push(mk(c, m.id, { st: 'fail', err: 'Cancelled' }));
  T.eq(H.line(m), 'Cancelled');
  H.push(mk(c, m.id, { st: 'fail', err: null, purged: null }));
  T.eq(H.line(m), 'not delivered');
});

T.test('a late confirmation after failure turns it into delivered (late)', async () => {
  const c = await H.contact(H.key(0x23), 'ACK late', { path: ROUTE });
  const m = local(c, 'c3c3c3c3c3c3');
  H.push(mk(c, m.id, { st: 'fail', attempt: 2, flood: false, onRoute: 3 }));
  H.push(mk(c, m.id, { st: 'ok', attempt: 2, flood: false, onRoute: 3, late: 1, trip: 4000, err: null }));
  T.eq([m.st, m.late], ['ok', 1]);
  T.eq(H.line(m), 'delivered (confirmed late, by an earlier try)');
});

T.test('a line for a message this page does not have (sent from another device) is added', async () => {
  const c = await H.contact(H.key(0x24), 'ACK other device', { path: ROUTE });
  const before = conv(contactId(c)).msgs.length;
  H.push(mk(c, 'd4d4d4d4d4d4', { st: 'sent', t: 'from my phone', flood: true, floods: 1, ack: 5 }));
  const msgs = conv(contactId(c)).msgs;
  T.eq([msgs.length - before, msgs[msgs.length - 1].t, msgs[msgs.length - 1].cid], [1, 'from my phone', contactId(c)]);
});

T.test('lines the history already holds (s up to X-History-Seq) are not applied twice', async () => {
  const c = await H.contact(H.key(0x25), 'ACK old line', { path: ROUTE });
  const m = local(c, 'e5e5e5e5e5e5', 'sent');
  const old = mk(c, m.id, { st: 'ok', trip: 1 });
  old.s = histSeq;                  // not newer than what was read
  H.push(old);
  T.eq(m.st, 'sent', 'skipped');
  const fresh = mk(c, m.id, { st: 'ok', trip: 1 });
  fresh.s = histSeq + 1;
  H.push(fresh);
  T.eq(m.st, 'ok', 'a newer one is applied');
  T.eq(histSeq, fresh.s);
});

T.test('lines pushed before the history has been read wait for it: those it contains are dropped, newer ones applied', async () => {
  const c = await H.contact(H.key(0x26), 'ACK buffer', { path: ROUTE });
  const m = local(c, 'f6f6f6f6f6f6', 'sent');
  const seq = Number((await fetch(apiUrl('/api/history'))).headers.get('X-History-Seq'));
  histLoaded = false; histBuf = [];
  const inHistory = mk(c, 'f7f7f7f7f7f7', { st: 'sent', t: 'already read' });
  inHistory.s = seq;
  H.push(inHistory);                                         // would be in the history we are about to read
  const news = mk(c, m.id, { st: 'ok', trip: 77 });
  news.s = seq + 100000;
  H.push(news);
  T.eq([histBuf.length, m.st], [2, 'sent'], 'held, not applied yet');
  await loadHistory();
  T.eq(histLoaded, true);
  T.eq(histBuf.length, 0);
  const mm = conv(contactId(c)).msgs.find((x) => x.id === m.id);
  T.eq([mm.st, mm.trip], ['ok', 77], 'the newer line was applied after the history');
  T.eq(conv(contactId(c)).msgs.some((x) => x.id === 'f7f7f7f7f7f7'), false, 'the older one is not added from the buffer');
});

T.test('0xF2 frames with a broken body are ignored', async () => {
  onFrame(Uint8Array.from([0xF2, 0x7b, 0x22]));
  onFrame(Uint8Array.from([0xF2]));
  H.push({ nothing: 1 });
  T.eq(T.pageErrors.length, 0, JSON.stringify(T.pageErrors));
});

T.test('an incoming message pushed by the node counts as unread unless its conversation is open and visible', async () => {
  const c = await H.contact(H.key(0x27), 'ACK unread', { path: ROUTE });
  const id = contactId(c);
  state.sel = null;
  const before = conv(id).unread;
  H.push({ s: ++seqN, c: id, m: { id: '010101010101', d: 'i', t: 'hi', ts: nowSecs(), snr: 1, hops: 0 } });
  T.eq(conv(id).unread, before + 1);
  select(id);
  T.eq(conv(id).unread, 0, 'opening clears it');
  H.push({ s: ++seqN, c: id, m: { id: '020202020202', d: 'i', t: 'hi again', ts: nowSecs(), snr: 1, hops: 0 } });
  T.eq(conv(id).unread, 0, 'open and visible: not unread');
});

T.test('a command reply (cli) pushed by the node wakes the waiter', async () => {
  const c = await H.contact(H.key(0x28), 'ACK cli', { path: ROUTE, type: 2 });
  const w = waitPush('cli:' + c.hex, 3000);
  H.push({ s: ++seqN, c: contactId(c), m: { id: '030303030303', d: 'i', t: 'v1.2', ts: nowSecs(), cli: 1 } });
  T.eq(await w, 'v1.2');
});

T.test('a forgotten conversation pushed by the node disappears here too', async () => {
  const c = await H.contact(H.key(0x29), 'ACK del', { path: ROUTE });
  const m = local(c, '040404040404');
  H.push({ s: ++seqN, c: contactId(c), del: 1 });
  T.eq(state.convs[contactId(c)], undefined);
});
