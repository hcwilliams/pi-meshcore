// "Drop route" buttons: the node bar (nbdrop) and the login dialog (lgdrop).
T.test('node bar: Drop route removes the stored route on the node', async () => {
  const c = await H.contact(H.key(0x41), 'DROP bar', { type: 2, path: [fromHex('aa'), fromHex('bb'), fromHex('cc')] });
  select(contactId(c));
  T.eq([$('nbdrop').textContent, $('nbdrop').disabled], ['Drop route', false]);
  const log = H.spy();
  try { await $('nbdrop').onclick(); } finally { log.restore(); }
  T.eq(log.filter((e) => e.code === CMD.RESET_PATH).map((e) => toHex(e.b.slice(1))), [c.hex], 'one RESET_PATH for this contact');
  T.eq((await H.nodeContact(c.hex)).pathLen, 0xFF, 'node has no route');
  T.eq(state.contacts.get(c.hex).pathLen, 0xFF, 'page refreshed its copy');
  T.eq([$('nbdrop').textContent, $('nbdrop').disabled], ['No stored route', true]);
  const card = conv(contactId(c)).msgs.filter((m) => m.d === 's').pop();
  T.eq([card.title, card.rows[0][1]], ['Stored route removed', 'The next login, request or message to this node is sent as a flood.']);
});

T.test('login dialog: shows the hop count, drops the route, then says floods', async () => {
  const c = await H.contact(H.key(0x42), 'DROP login', { type: 2, path: [fromHex('aa'), fromHex('bb')] });
  openLogin(c);
  T.eq([$('lgdrop').textContent, $('lgdrop').disabled], ['Drop route (2 hops)', false]);
  await $('lgdrop').onclick();
  T.eq((await H.nodeContact(c.hex)).pathLen, 0xFF);
  T.eq([$('lgdrop').textContent, $('lgdrop').disabled, $('lgerr').textContent, $('lgerr').className],
    ['No stored route: floods', true, 'Stored route removed. Log in now sends the request as a flood.', 'hint']);
});

T.test('login dialog: a zero-hop route reads "direct, 0"; no route: disabled', async () => {
  const z = await H.contact(H.key(0x43), 'DROP zero', { type: 2, path: [] });
  openLogin(z);
  T.eq($('lgdrop').textContent, 'Drop route (direct, 0 hops)');
  const n = await H.contact(H.key(0x44), 'DROP none', { type: 2, path: null });
  openLogin(n);
  T.eq([$('lgdrop').textContent, $('lgdrop').disabled], ['No stored route: floods', true]);
  select(contactId(n));
  T.eq([$('nbdrop').textContent, $('nbdrop').disabled], ['No stored route', true]);
});

T.test('node refuses: the card says the route was not removed', async () => {
  const c = await H.contact(H.key(0x45), 'DROP refused', { type: 2, path: [fromHex('aa')] });
  select(contactId(c));
  const log = H.spy((b) => (b[0] === CMD.RESET_PATH ? new Uint8Array([RESP.ERR, 2]) : undefined));
  try { await $('nbdrop').onclick(); } finally { log.restore(); }
  const card = conv(contactId(c)).msgs.filter((m) => m.d === 's').pop();
  T.eq([card.title, card.rows[0][1]], ['Route not removed', 'The node did not remove the route.']);
  T.eq(H.route(await H.nodeContact(c.hex)), 'aa');
});
