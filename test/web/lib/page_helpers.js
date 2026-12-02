// Loaded before every page test file, in the page's scope. Helpers only, no tests.
var H = {
  // put a contact on the node (and in state.contacts); path: array of tag byte arrays, or null for "no route"
  async contact(hex, name, opts) {
    opts = opts || {};
    const hops = opts.path || null, size = hops && hops.length ? hops[0].length : 1;
    const path = new Uint8Array(64);
    if (hops) hops.forEach((h, i) => path.set(h, i * size));
    const pl = hops ? (hops.length ? ((size - 1) << 6) | hops.length : 0) : 0xFF;
    const f = await cmd(new Writer().u8(CMD.ADD_CONTACT).bytes(fromHex(hex)).u8(opts.type || 1).u8(0).u8(pl).bytes(path).fixed(name, 32).u32(0).u32(0).u32(0).done());
    T.eq(f[0], RESP.OK, 'ADD_CONTACT ' + name);
    await refreshContacts();
    return state.contacts.get(hex);
  },
  // the node's own record of a contact (GET_CONTACT_BY_KEY), not the page's copy
  async nodeContact(hex) {
    const f = await cmd(new Uint8Array([30, ...fromHex(hex)]));
    if (f[0] !== RESP.CONTACT) return null;
    return parseContact(f);
  },
  route(c) { return c.pathLen === 0xFF ? null : toHex(c.path.slice(0, (c.pathLen & 63) * ((c.pathLen >> 6) + 1))); },
  // record every command frame the page sends; hook(frame) may return a reply to fake the node's answer
  spy(hook) {
    const real = cmd, log = [];
    cmd = function (bytes, opts) {
      const b = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
      const e = { code: b[0], b, at: Date.now() };
      log.push(e);
      const fake = hook ? hook(b, log) : undefined;
      if (fake) { e.reply = fake; return Promise.resolve(fake); }
      return real(bytes, opts).then((f) => { e.reply = f; return f; });
    };
    log.restore = () => { cmd = real; };
    return log;
  },
  msg(c, text) { return { d: 'o', t: text, ts: nowSecs(), attempt: 0, st: 'sending', cid: contactId(c) }; },
  sendTxt(log) { return log.filter((e) => e.code === CMD.SEND_TXT); },
  // command trail: S<attempt><f|d> for a SEND_TXT answered as flood or direct, R for RESET_PATH
  trail(log) {
    return log.filter((e) => e.code === CMD.SEND_TXT || e.code === CMD.RESET_PATH)
      .map((e) => (e.code === CMD.RESET_PATH ? 'R' : 'S' + e.b[2] + (e.reply && e.reply[0] === RESP.SENT ? (e.reply[1] === 1 ? 'f' : 'd') : '?'))).join(' ');
  },
  // the message's state line without its time of day
  line(m) { return statusLine(m).replace(/^[^·]*· /, ''); },
  async history() {
    await flushOutbox();
    const r = await fetch(apiUrl('/api/history'));
    const convs = {};
    for (const line of (await r.text()).split('\n')) {
      if (!line) continue;
      let rec; try { rec = JSON.parse(line); } catch (e) { continue; }
      if (!rec.m || typeof rec.m.id !== 'string') continue;
      const cv = convs[rec.c] || (convs[rec.c] = {});
      cv[rec.m.id] = Object.assign(cv[rec.m.id] || {}, rec.m);
    }
    return convs;
  },
  // record what the page POSTs (path without the key, query, body); hook(entry) may return a fake response to answer instead
  posts(hook) {
    const real = fetch, log = [];
    fetch = (u, o) => {
      if (o && o.method === 'POST') {
        const [path, query] = u.replace(/key=[^&]*&?/, '').split('?');
        const e = { path, query: query || '', body: o.body };
        log.push(e);
        const fake = hook && hook(e);
        if (fake) return Promise.resolve(fake);
      }
      return real(u, o);
    };
    log.restore = () => { fetch = real; };
    return log;
  },
  // a line from the node as the page receives it: the push frame 0xF2 and the history line
  push(rec) { onFrame(Uint8Array.from([0xF2, ...enc.encode(JSON.stringify(rec))])); },
  async until(fn, ms, what) { return T.waitFor(fn, ms || 30000, what); },
  key(n) { return (n.toString(16).padStart(2, '0') + 'e5').repeat(16); },
};
