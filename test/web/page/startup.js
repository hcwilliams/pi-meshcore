// Page start-up against the fixture node: reaches "Connected", loads what it should, uses only ids that exist.
T.test('start-up reaches Connected', async () => {
  T.ok(T.ready, 'state.online never became true');
  T.eq(state.statusText, 'Connected', 'status text');
  const texts = T.statuses.map((s) => s[1]);
  T.eq(texts.slice(0, 3), ['Connecting…', 'Loading…', 'Connected'], 'status sequence');
  T.eq(T.statuses[T.statuses.length - 1][0], 'ok', 'status kind');
  T.ok(T.readyAt < 15, 'ready after ' + T.readyAt + ' s');
});

T.test('start-up loaded device, self, contacts, channels, history, packet log', async () => {
  T.ok(state.device && state.device.maxChannels === 40, 'maxChannels 40, got ' + (state.device && state.device.maxChannels));
  T.eq(state.self.name, 'Test Base Node', 'self name from prefs.json');
  T.eq(state.self.pubkey.length, 32, 'pubkey length');
  T.eq(state.contacts.size, Number(process.env.EXPECT_CONTACTS), 'contacts loaded = GET_CONTACTS count');
  T.eq(state.channels.length, 40, 'one entry per channel slot');
  T.ok(state.channels.some((c) => c.name === 'Public'), 'Public channel present');
  T.ok(state.log.length > 1000 && state.log.length <= 3000, 'packet log first look holds ' + state.log.length);
  T.ok(state.convs['c:' + 'ab'.repeat(32)] && state.convs['c:' + 'ab'.repeat(32)].msgs.length === 2, 'fixture history conversation loaded with its 2 messages');
  const m = state.convs['c:' + 'ab'.repeat(32)].msgs.find((x) => x.d === 'o');
  T.eq(m.st, 'unknown', 'a message left "sent" by an earlier session is shown as unknown');
  T.eq(m.t, 'fixture out (edited)', 'a later history line with the same id replaces the earlier one');
});

T.test('start-up fetched the endpoints in order', async () => {
  const seq = T.fetchLog.map((f) => f.method + ' ' + f.path + ' ' + f.status);
  const want = ['GET /api/auth 200', 'GET /api/history 200', 'GET /api/stats 200', 'GET /api/packets 200'];
  let at = -1;
  for (const w of want) { const i = seq.indexOf(w, at + 1); T.ok(i > at, 'expected ' + w + ' after position ' + at + ' in ' + JSON.stringify(seq)); at = i; }
  T.ok(seq.includes('GET /api/directory 200'), 'directory requested');
});

T.test('directory loaded from the node', async () => {
  await T.waitFor(() => dir.nodes.size > 0, 10000, 'directory');
  T.ok(dir.nodes.size === 400, 'directory nodes ' + dir.nodes.size);
});

T.test('no element id used that the HTML lacks', async () => {
  // exercise the main views once so their renderers run
  for (const v of ['v:log', 'v:stats', 'v:map']) { try { selectView(v); } catch (e) { } await T.sleep(300); }
  const c = Array.from(state.contacts.values()).find((x) => x.type === 2);
  try { select(contactId(c)); openDetails(contactId(c)); openLogin(c); openTrace(c); openContactDialog(1); openChannelDialog(); } catch (e) { }
  await T.sleep(500);
  T.eq(Array.from(T.missing), [], 'missing element ids');
});

T.test('no uncaught page errors during start-up and views', async () => {
  T.eq(T.pageErrors, [], 'uncaught errors / unhandled rejections');
});
