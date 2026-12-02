// Add-contact dialog: acRead / acShow / acSubmit.
const ACKEY = 'ab'.repeat(32);   // not on the node, not in the directory (the fixture history uses it as a conversation id only)
// (in a browser the input event clears the error line; the stand-in DOM fires no events, so hint() does that)
const hint = (v) => { $('ackey').value = v; $('acerr').textContent = ''; acShow(); return $('achint').textContent; };
async function dirNodeWithLink(pred) {
  for (const e of dir.nodes.values()) {
    if (state.contacts.has(e.hex) || !pred(e)) continue;
    const r = await fetch(apiUrl('/api/directory', '&link=' + e.hex));
    if (r.ok) return { e, link: 'meshcore://' + (await r.text()).trim() };
  }
  return null;
}

T.test('hints for partial, bad, own, overlong and empty input', async () => {
  await T.waitFor(() => dir.nodes.size > 0, 10000, 'directory');
  openContactDialog(1);
  T.eq($('acgo').disabled, true, 'empty input: Add disabled');
  T.eq(acRead().kind, 'empty');
  T.eq(hint(ACKEY.slice(0, 20)), '20 of 64 characters. Nothing on the online map near here starts with that, so the whole key is needed.');
  T.eq(hint('zz'), 'A key is made of the characters 0-9 and a-f only.');
  T.eq(hint(ACKEY + 'ab'), 'That is 66 characters; a key has 64.');
  T.eq(hint('meshcore://1234'), 'That link does not hold a contact.');
  T.eq(hint(toHex(state.self.pubkey)), 'That is this node’s own key.');
  const c = Array.from(state.contacts.values())[0];
  T.eq(hint(c.hex), 'Already a contact: ' + cname(c) + '.');
  T.eq(hint(c.hex.slice(0, 10)).startsWith('Already a contact: '), true, 'prefix of a contact');
  T.eq(acRead().kind, 'part');
  T.eq(acRead().mine.some((x) => x.hex === c.hex), true);
});

T.test('a typed key with spaces is a manual entry: needs a name, then stored with no route', async () => {
  openContactDialog(1);
  $('ackey').value = ACKEY.match(/.{4}/g).join(' ');
  T.eq((acShow(), $('achint').textContent), 'Not on the online map near here, so give it a name and say what it is. The node cannot check a key typed by hand: a wrong character gives a contact that never answers.');
  T.eq($('acmanual').hidden, false, 'name/type fields shown');
  T.eq($('acgo').disabled, false, 'Add enabled');
  $('acname').value = '';
  await acSubmit();
  T.eq($('acerr').textContent, 'Give it a name.');
  $('acname').value = 'x'.repeat(32);
  await acSubmit();
  T.eq($('acerr').textContent, 'That name is too long.');
  $('acname').value = 'Test Friend'; $('actype').value = '3';
  await acSubmit();
  const c = state.contacts.get(ACKEY);
  T.ok(c, 'contact stored');
  T.eq([c.name, c.type, c.pathLen, c.lastAdvert, c.lat, c.lon], ['Test Friend', 3, 255, 0, 0, 0]);
  T.eq($('acdlg').open, false, 'dialog closed');
  T.eq(state.sel, 'c:' + ACKEY, 'conversation selected');
  T.eq(hint(ACKEY), 'Already a contact: Test Friend.');
});

T.test('a directory key, a unique directory prefix, and a contact link', async () => {
  await T.waitFor(() => dir.nodes.size > 0, 10000, 'directory');
  const a = await dirNodeWithLink((e) => e.type === 2 && e.name);
  T.ok(a, 'a directory repeater with a link that is not a contact');
  T.eq(hint(a.e.hex), 'On the online map as ' + a.e.name + ' (repeater). Its name and position will be used.');
  await acSubmit();
  const got = state.contacts.get(a.e.hex);
  T.ok(got, 'imported from the directory');
  T.eq([got.name, got.type], [a.e.name, 2]);
  T.ok(Math.abs(got.lat - a.e.lat) < 0.001 && Math.abs(got.lon - a.e.lon) < 0.001, 'position from the advert');

  // a prefix only one directory node (that is not a contact) starts with
  let pick = null;
  for (const e of dir.nodes.values()) {
    if (state.contacts.has(e.hex)) continue;
    const p = e.hex.slice(0, 6);
    if ((dir.byTag.get(p.slice(0, 2)) || []).filter((x) => x.hex.startsWith(p) && !state.contacts.has(x.hex)).length === 1 && !Array.from(state.contacts.keys()).some((k) => k.startsWith(p))) {
      const r = await fetch(apiUrl('/api/directory', '&link=' + e.hex)); if (r.ok) { pick = e; break; }
    }
  }
  T.ok(pick, 'a unique prefix');
  T.match(hint(pick.hex.slice(0, 6)), /^The online map has one match: .* \((chat|repeater|room server|sensor|node), [0-9a-f]{12}…\)\. Add adds that one\.$/);
  await acSubmit();
  T.ok(state.contacts.has(pick.hex), 'prefix import added the matching node');

  const b = await dirNodeWithLink((e) => e.name);
  T.eq(hint(b.link), 'A contact link: its name, kind and position come with it.');
  T.eq(acRead().kind, 'link');
  await acSubmit();
  T.eq($('acerr').textContent, '', 'no error');
  T.ok(state.contacts.has(b.e.hex), 'link imported');
  T.eq(hint(b.link), 'Already a contact: ' + cname(state.contacts.get(b.e.hex)) + '. Adding refreshes its details.');
});

// The node answers IMPORT_CONTACT with OK before it checks the signature (BaseChatMesh::importContact
// only queues the advert), so the page's "signature does not check out" message is never shown.
T.test('a tampered contact link for a new contact: not added, generic error', async () => {
  const b = await dirNodeWithLink((e) => e.name);
  const bad = b.link.slice(0, -6) + (b.link.slice(-6) === '000000' ? '111111' : '000000');
  hint(bad);
  T.eq(acRead().kind, 'link');
  await acSubmit();
  T.eq($('acerr').textContent, 'The node answered, but the contact is not in its list.');
  T.eq(state.contacts.has(b.e.hex), false, 'not added');
});

T.test('PINNED QUIRK: a tampered link for an existing contact reports no error', async () => {
  const c = Array.from(state.contacts.values()).find((x) => x.name === 'Test Friend');
  const b = await dirNodeWithLink((e) => e.name);
  hint(b.link); await acSubmit();
  T.ok(state.contacts.has(b.e.hex), 'link imported first');
  hint(b.link.slice(0, -6) + (b.link.slice(-6) === '000000' ? '111111' : '000000'));
  $('acerr').textContent = '';
  await acSubmit();
  T.eq($('acerr').textContent, '', 'the node refused it, but the dialog closes as if it worked');
});
