// What the page takes from the node besides messages: the settings kept on the node, the page
// revision, and unread counts that come from the history's sequence numbers.

T.test('settings: the route-tries select is filled from the node (GET /api/prefs)', async () => {
  const real = fetch;
  fetch = async (u, o) => (u.startsWith('/api/prefs') && !(o && o.method) ? { ok: true, status: 200, json: async () => ({ route_tries: 5, set: true }) } : real(u, o));
  try { await loadPrefs(); } finally { fetch = real; }
  T.eq([state.routeTries, $('settries').value], [5, '5']);
  T.eq(localStorage.getItem('mcweb:routetries'), null);
});

T.test('settings: changing the select posts it to the node; a refusal puts it back and says so', async () => {
  state.routeTries = 4;
  $('settries').value = '3';
  const posts = H.posts((e) => ({ ok: true, status: 200, json: async () => ({}) }));
  try { await $('settries').onchange(); } finally { posts.restore(); }
  T.eq(posts.map((p) => [p.path, JSON.parse(p.body)]), [['/api/prefs', { route_tries: 3 }]]);
  T.eq(state.routeTries, 3);
  const bad = H.posts((e) => ({ ok: false, status: 400, json: async () => ({}) }));
  $('settries').value = '0';
  try { await $('settries').onchange(); } finally { bad.restore(); }
  T.eq([state.routeTries, $('settries').value], [3, '3']);
  T.match($('seterr').textContent, /did not take/);
  $('seterr').textContent = '';
});

T.test('settings: the real node keeps it (POST then GET /api/prefs), for every device', async () => {
  state.routeTries = 4;
  $('settries').value = '5';
  await $('settries').onchange();
  const r = await (await fetch(apiUrl('/api/prefs'))).json();
  T.eq(r, { route_tries: 5, set: true });
  $('settries').value = '4';
  await $('settries').onchange();
  T.eq(await (await fetch(apiUrl('/api/prefs'))).json(), { route_tries: 4, set: true });
});

T.test('settings: a value this browser kept before is handed to the node once, if the node has none', async () => {
  localStorage.setItem('mcweb:routetries', '3');
  const answers = [{ route_tries: 4, set: false }];
  const real = fetch;
  const posts = [];
  fetch = async (u, o) => {
    if (u.startsWith('/api/prefs') && !(o && o.method)) return { ok: true, status: 200, json: async () => answers[0] };
    if (u.startsWith('/api/prefs')) { posts.push(JSON.parse(o.body)); return { ok: true, status: 200, json: async () => ({}) }; }
    return real(u, o);
  };
  try { await loadPrefs(); } finally { fetch = real; }
  T.eq(posts, [{ route_tries: 3 }]);
  T.eq([state.routeTries, localStorage.getItem('mcweb:routetries')], [3, null], 'handed over, then forgotten here');
  // and not when the node has a value
  localStorage.setItem('mcweb:routetries', '5');
  const real2 = fetch, posts2 = [];
  fetch = async (u, o) => (u.startsWith('/api/prefs') ? (o && o.method ? (posts2.push(1), { ok: true, json: async () => ({}) }) : { ok: true, status: 200, json: async () => ({ route_tries: 4, set: true }) }) : real2(u, o));
  try { await loadPrefs(); } finally { fetch = real2; }
  T.eq([posts2.length, state.routeTries], [0, 4]);
  // restore the node's value for the tests after this one
  state.routeTries = 4;
});

T.test('the page reloads itself when the node asks for another page revision, at most once a minute', async () => {
  const real = fetch, realReload = location.reload;
  let reloads = 0;
  location.reload = () => { reloads++; };
  fetch = async (u, o) => (u.startsWith('/api/status') ? { ok: true, status: 200, json: async () => ({ radio: true, rev: PAGE_REV + 1 }) } : real(u, o));
  sessionStorage.removeItem('mcweb:reloaded');
  try {
    await pollStatus();
    T.eq(reloads, 1, 'reloaded');
    await pollStatus();
    T.eq(reloads, 1, 'not again within a minute');
    sessionStorage.setItem('mcweb:reloaded', String(Date.now() - 61000));
    await pollStatus();
    T.eq(reloads, 2, 'after a minute it may');
  } finally { fetch = real; location.reload = realReload; sessionStorage.removeItem('mcweb:reloaded'); }
});

T.test('the page does not reload when the revision matches, or the node does not give one', async () => {
  const real = fetch, realReload = location.reload;
  let reloads = 0;
  location.reload = () => { reloads++; };
  const answer = (body) => { fetch = async (u, o) => (u.startsWith('/api/status') ? { ok: true, status: 200, json: async () => body } : real(u, o)); };
  sessionStorage.removeItem('mcweb:reloaded');
  try {
    answer({ radio: true, rev: PAGE_REV }); await pollStatus();
    answer({ radio: true }); await pollStatus();
    T.eq(reloads, 0);
    const s = await (await real(apiUrl('/api/status'))).json();
    T.eq(s.rev, PAGE_REV, 'the real node and this page agree');
  } finally { fetch = real; location.reload = realReload; }
});

// ---- unread counts from the history's sequence numbers

async function post(lines) {
  const r = await fetch(apiUrl('/api/history'), { method: 'POST', body: lines.map((l) => JSON.stringify(l)).join('\n') + '\n' });
  return r.json();
}
const incoming = (id, n, text) => ({ c: id, m: { id: n.toString(16).padStart(12, '0'), d: 'i', t: text, ts: nowSecs() + n, hops: 0 } });

T.test('unread: messages filed after the last line this browser knew of count; none when it never knew one', async () => {
  const c = await H.contact(H.key(0x61), 'NODE unread', { path: null });
  const id = contactId(c);
  const key = storeKey() + ':seen';
  // another device files two messages
  const seq0 = Number((await fetch(apiUrl('/api/history'))).headers.get('X-History-Seq'));
  await post([incoming(id, 0x611, 'one'), incoming(id, 0x612, 'two')]);

  localStorage.setItem(key, String(seq0));
  localStorage.removeItem(storeKey() + ':unread');
  await loadHistory();
  T.eq(conv(id).unread, 2, 'two newer than seen');
  const seqNow = Number((await fetch(apiUrl('/api/history'))).headers.get('X-History-Seq'));
  T.eq(localStorage.getItem(key), String(seqNow), 'seen moves up to the history it has read');
  await loadHistory();
  T.eq(conv(id).unread, 2, 'still two on the next load: counted once, kept here until read');

  localStorage.removeItem(key);
  localStorage.removeItem(storeKey() + ':unread');
  await loadHistory();
  T.eq(conv(id).unread, 0, 'a browser with no record of what it saw counts nothing');
  T.ok(localStorage.getItem(key) !== null, 'and starts a record');
});

T.test('unread: a message the page files itself is not counted again after a reload', async () => {
  const c = await H.contact(H.key(0x62), 'NODE unread own', { path: null });
  const id = contactId(c);
  state.sel = null;
  await loadHistory();   // seen is current
  addMsg(id, { d: 'i', t: 'filed here', ts: nowSecs(), hops: 0 });
  T.eq(conv(id).unread, 1);
  await flushOutbox();
  await loadHistory();
  T.eq(conv(id).unread, 1, 'counted once');
});

T.test('unread: forgetting a conversation drops what was new in it', async () => {
  const c = await H.contact(H.key(0x63), 'NODE unread del', { path: null });
  const id = contactId(c);
  const key = storeKey() + ':seen';
  const seq0 = Number((await fetch(apiUrl('/api/history'))).headers.get('X-History-Seq'));
  await post([incoming(id, 0x631, 'gone soon'), { c: id, del: 1 }]);
  localStorage.setItem(key, String(seq0));
  await loadHistory();
  T.eq(state.convs[id], undefined);
});
