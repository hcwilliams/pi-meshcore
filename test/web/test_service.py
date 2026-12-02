#!/usr/bin/env python3
"""Service, protocol level: HTTP endpoints, WebSocket session rules, companion command round trips.

Nodes (all throwaway, 127.0.0.1):
  N  8090  fixture copy, no password, no radio
  P  8091  empty data dir, password set by this test
  R  8093  empty data dir, fake radio hub (single node: ACK injection, packet log, statistics)
  S  8094  a second node on the same hub (a real message from S to R, which the service files itself)
  (the inbox import test starts a node of its own on 8099)
"""
import json, os, re, shutil, struct, sys, tempfile, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lib'))
import mc, fakehub
from runner import test, eq, ok, wait_for, run, Fail

PW = 'te st&+pw/ü'
ORIGIN = lambda port: {'Origin': 'http://127.0.0.1:%d' % port}


class Ctx:
    pass


def setup():
    c = Ctx()
    # N: fixture, plus a rotated packet file and a torn record at the end of the current one
    c.N = mc.Node('svc', 8090, fixture=mc.FIXTURE_NODE)
    shutil.copytree(mc.FIXTURE_NODE, c.N.fs)
    # records of the Yagi era: heard only by the Yagi (flag 2), and by both radios (flags 6: two more bytes after the packet)
    with open(os.path.join(c.N.fs, 'web_packets.bin'), 'ab') as f:
        raw = bytes([(4 << 2) | 1, 0]) + bytes([7]) * 40
        f.write(struct.pack('<IBbbB', 1799999990, 2, 36, -80, len(raw)) + raw)
        f.write(struct.pack('<IBbbB', 1799999991, 6, -12, -101, len(raw)) + raw + struct.pack('<bb', 39, -75))
        f.write(struct.pack('<IBbbB', 1799999992, 0, 8, -90, len(raw)) + raw)
    c.pk_fixture = open(os.path.join(c.N.fs, 'web_packets.bin'), 'rb').read()
    c.old_records = b''
    for i in range(3):
        raw = bytes([(4 << 2) | 1, 0]) + bytes([i]) * 40
        c.old_records += struct.pack('<IBbbB', 1700000000 + i, 0, 8, -90, len(raw)) + raw
    open(os.path.join(c.N.fs, 'web_packets.old'), 'wb').write(c.old_records)
    with open(os.path.join(c.N.fs, 'web_packets.bin'), 'ab') as f:
        f.write(struct.pack('<IBbbB', 1800000000, 0, 0, 0, 200) + b'\x11' * 20)   # torn: says 200 bytes, has 20
    c.N.start()
    c.P = mc.Node('pw', 8091, password=PW).start()
    c.hub = fakehub.FakeHub()
    c.sockdir = tempfile.mkdtemp(prefix='h', dir=os.environ.get('WEBTEST_TMP') or None)
    c.R = mc.Node('radio', 8093, hub_sock=c.hub.add_port('R', os.path.join(c.sockdir, 'r.sock'))).start()
    c.S = mc.Node('peer', 8094, hub_sock=c.hub.add_port('S', os.path.join(c.sockdir, 's.sock'))).start()
    ok(c.hub.wait_connected('R') and c.hub.wait_connected('S'), 'both nodes on the fake hub')
    return c


def teardown(c):
    if not c:
        return
    for n in ('N', 'P', 'R', 'S'):
        if hasattr(c, n):
            getattr(c, n).cleanup()
    if hasattr(c, 'hub'):
        c.hub.close()
        shutil.rmtree(c.sockdir, ignore_errors=True)


def page_html():
    inc = open(mc.PAGE_INC, encoding='utf8').read()
    return re.search(r'R"MCWEB\((.*)\)MCWEB"', inc, re.S).group(1).encode()


SEC_HEADERS = {'cache-control': 'no-store', 'x-content-type-options': 'nosniff', 'x-frame-options': 'DENY',
               'referrer-policy': 'no-referrer', 'connection': 'close'}

# ---------------------------------------------------------------- HTTP


@test('GET / and /index.html serve the embedded page with security headers')
def _(c):
    want = page_html()
    for path in ('/', '/index.html'):
        st, h, body = mc.http(c.N.port, 'GET', path)
        eq(st, 200, path)
        eq(h['content-type'], 'text/html; charset=utf-8')
        eq(int(h['content-length']), len(body))
        ok(body == want, 'body is the R"MCWEB(...)" string of companion_page.inc (%d vs %d bytes)' % (len(body), len(want)))
        for k, v in SEC_HEADERS.items():
            eq(h.get(k), v, k)


@test('other paths and methods: 204 favicon, 404, 405')
def _(c):
    eq(mc.http(c.N.port, 'GET', '/favicon.ico')[:1], (204,))
    st, h, b = mc.http(c.N.port, 'GET', '/nope')
    eq((st, b), (404, b'not found\n'))
    eq(mc.http(c.N.port, 'PUT', '/', body=b'')[0], 405)
    eq(mc.http(c.N.port, 'DELETE', '/api/history')[0], 405)
    eq(mc.http(c.N.port, 'GET', '/api/history', body=b'abc')[:3:2], (401, b'bad key\n'), 'a GET with a body')


@test('/api/auth without a password; ?why= is written to the journal, sanitised')
def _(c):
    st, h, b = c.N.get('/api/auth')
    eq((st, h['content-type'], b), (200, 'application/json', b'{"required":false,"ok":true}\n'))
    c.N.get('/api/auth', '&why=' + 'loading%20x%20failed%0A%C3%BC' + 'y' * 200)
    time.sleep(0.2)
    line = [l for l in c.N.logtext().splitlines() if 'gave up its session' in l][-1]
    eq(line, 'web: the page from 127.0.0.1 gave up its session: loading x failed???' + 'y' * 141, 'cut to 160 characters')


@test('/api/status: radio false without a hub, true with one')
def _(c):
    no_yagi = b',"yagi_configured":false,"yagi_ok":false,"yagi_mode":false,"yagi_active":false}\n'
    eq(c.N.get('/api/status')[::2], (200, b'{"radio":false,"rev":20' + no_yagi), 'rev: the page revision the service expects; no Yagi radio, so all four yagi fields are false')
    eq(c.R.get('/api/status')[2], b'{"radio":true,"rev":20' + no_yagi)


@test('/api/stats: the saved statistics come back unchanged, in the documented line format')
def _(c):
    st, h, b = c.N.get('/api/stats')
    eq((st, h['content-type']), (200, 'text/plain; charset=utf-8'))
    eq(b, open(os.path.join(mc.FIXTURE_NODE, 'web_stats.txt'), 'rb').read(), 'same as the fixture file')
    fmt = re.compile(r'^(V 1|S( \d+){4}( -?\d+){3}|C [0-9a-f]{64}|Y \d+ \d+|R \d \d+|H \d+ \d+ \d+|N \S+ \d+ -?\d+ -?\d+ \d+)$')
    lines = b.decode().splitlines()
    eq(lines[0], 'V 1')
    for l in lines:
        ok(fmt.match(l), 'line format: %r' % l)


@test('/api/packets: newest 3000 records; all=1 adds the rotated file; a torn record was cut off at start-up')
def _(c):
    good = c.pk_fixture
    eq(os.path.getsize(os.path.join(c.N.fs, 'web_packets.bin')), len(good), 'file truncated back to its last whole record')
    recs, i = [], 0
    while i + 8 <= len(good):
        n = good[i + 7] + (2 if good[i + 4] & 4 else 0)   # a record heard on both radios has the Yagi's snr and rssi after the packet
        recs.append(good[i:i + 8 + n])
        i += 8 + n
    eq(i, len(good), 'the records tile the file')
    ok(any(r[4] == 6 for r in recs[-5:]) and any(r[4] == 2 for r in recs[-5:]), 'the fixture ends with a Yagi-only and a both record')
    st, h, b = c.N.get('/api/packets')
    eq((st, h['content-type']), (200, 'application/octet-stream'))
    eq(b, b''.join(recs[-3000:]), 'the newest 3000 records')
    eq(c.N.get('/api/packets', '&all=1')[2], c.old_records + good, 'all=1: web_packets.old then web_packets.bin')
    eq(c.N.get('/api/packets', '&all=1&files=1')[2], c.old_records + good, 'files is at least 2')


@test('/api/directory: the file, one signed advert by key, 404s, POST when turned off')
def _(c):
    st, h, b = c.N.get('/api/directory')
    eq((st, h['content-type']), (200, 'application/json; charset=utf-8'))
    eq(b, open(os.path.join(mc.FIXTURE_NODE, 'web_directory.json'), 'rb').read())
    line = open(os.path.join(mc.FIXTURE_NODE, 'web_directory_links.txt')).readline().split()
    st, h, b = c.N.get('/api/directory', '&link=' + line[0].upper())
    eq((st, b.decode()), (200, line[1]), 'key matched case-insensitively')
    eq(c.N.get('/api/directory', '&link=' + 'ab' * 32)[::2], (404, b'not in the directory\n'))
    eq(c.N.get('/api/directory', '&link=abcd')[0], 404)
    eq(c.N.post('/api/directory', headers=ORIGIN(c.N.port))[::2], (200, b'off\n'))
    eq(c.N.post('/api/directory', headers={'Origin': 'http://evil.example'})[0], 403)
    eq(c.P.get('/api/directory')[2], b'{"ts":0,"off":true,"busy":false,"nodes":[]}\n', 'no file, turned off')


@test('/api/history: GET, lines are numbered, replace=1 needs the current base, cross-origin refused')
def _(c):
    n = c.R
    seq = lambda: int(n.get('/api/history')[1]['x-history-seq'])
    eq(n.get('/api/history')[::2], (200, b''), 'no history yet')
    eq(seq(), 0, 'X-History-Seq of an empty history')
    eq(n.post('/api/history', b'{"a":1}', headers=ORIGIN(n.port))[::2], (200, b'{"ok":true,"skipped":0,"s":1}\n'))
    eq(n.post('/api/history', b'{"b":2}\n{"c":3}\n')[0], 200, 'no Origin header is fine')
    eq(n.get('/api/history')[2], b'{"s":1,"a":1}\n{"s":2,"b":2}\n{"s":3,"c":3}\n', 'each line numbered, a newline added')
    eq(seq(), 3)
    eq(n.post('/api/history', b'x', headers={'Origin': 'http://evil.example'})[::2], (403, b'cross-origin\n'))
    eq(n.post('/api/history', b'x', headers={'Origin': 'http://127.0.0.1:1'})[0], 403, 'other port')
    eq(n.post('/api/history', b'not json\n{"d":4}\n[1]\n')[::2], (200, b'{"ok":true,"skipped":2,"s":4}\n'), 'what is not a JSON object is skipped')
    eq(seq(), 4)
    # the page's compaction: only valid against the history it read
    eq(n.post('/api/history', b'{"r":1}', extra='&replace=1')[0], 409, 'no base')
    eq(n.post('/api/history', b'{"r":1}', extra='&replace=1&base=3')[0], 409, 'a stale base')
    eq(len(n.get('/api/history')[2].splitlines()), 4, 'a refused rewrite changed nothing')
    eq(n.post('/api/history', b'{"r":1}', extra='&replace=1&base=4')[::2], (200, b'{"ok":true,"skipped":0}\n'))
    eq(n.get('/api/history')[2], b'{"s":4,"c":"","seq":1}\n{"r":1}\n', 'the first line keeps the counter')
    eq(seq(), 4)
    eq(n.post('/api/history', b'{"e":5}')[0], 200)
    eq(n.get('/api/history')[2], b'{"s":4,"c":"","seq":1}\n{"r":1}\n{"s":5,"e":5}\n', 'numbering goes on after a rewrite')
    eq(n.post('/api/history', b'', extra='&replace=1&base=5')[0], 200)
    eq(n.get('/api/history')[2], b'{"s":5,"c":"","seq":1}\n', 'replace with nothing leaves the marker')
    eq(n.post('/api/history', b'', extra='&replace=1&base=5')[0], 200)


@test('/api/history limits: append 256 KiB ok, one byte more 413; replace up to 16 MiB; beyond 413 at once')
def _(c):
    n = c.R
    def pad(total):   # valid JSON lines of 8000 bytes (the service reads strings up to 64 KiB), together exactly this many bytes
        line = lambda n: b'{"pad":"' + b'a' * (n - 11) + b'"}\n'
        out = line(8000) * (total // 8000)
        return out + (line(total % 8000) if total % 8000 else b'')
    seq = lambda: int(n.get('/api/history')[1]['x-history-seq'])
    eq(n.post('/api/history', b'', extra='&replace=1&base=%d' % seq())[0], 200)
    before = n.get('/api/history')[2]
    s0 = seq()
    eq(n.post('/api/history', pad(256 * 1024))[0], 200, 'exactly 256 KiB')
    after = n.get('/api/history')[2]
    lines = 256 * 1024 // 8000 + 1
    eq(seq() - s0, lines, 'every line was stored and numbered')
    eq(len(after) - len(before), 256 * 1024 + sum(len('"s":%d,' % k) for k in range(s0 + 1, s0 + lines + 1)), 'with its number')
    eq(n.post('/api/history', pad(256 * 1024 + 1))[::2], (413, b'too large\n'))
    eq(n.get('/api/history')[2], after, 'the refused append left nothing')
    big = (b'{"pad":"' + b'z' * 1000 + b'"}\n') * 6000
    eq(n.post('/api/history', big, extra='&replace=1&base=%d' % seq())[0], 200, 'a 6 MB rewrite')
    eq(n.get('/api/history')[2], b'{"s":%d,"c":"","seq":1}\n' % seq() + big)
    # a body over 16 MiB is refused from the header alone, before any of it is sent
    st, h, b = mc.http(n.port, 'POST', '/api/history?replace=1', headers={'Content-Length': str(16 * 1024 * 1024 + 1)}, timeout=5)
    eq((st, b), (413, b'too large\n'))


@test('large replies reach a slow reader intact (history 6 MB, packets, page)')
def _(c):
    n = c.R
    big = n.get('/api/history')[2]
    ok(len(big) > 5000000, 'set up by the previous test')
    for i in range(3):
        st, h, b = mc.http(n.port, 'GET', '/api/history', rcvbuf=8192, slow=0.002, timeout=30)
        eq(int(h['content-length']), len(big), 'content-length')
        ok(b == big, 'round %d: got %d of %d bytes' % (i, len(b), len(big)))
    st, h, b = mc.http(c.N.port, 'GET', '/api/packets?all=1', rcvbuf=8192, slow=0.002, timeout=30)
    eq(b, c.old_records + c.pk_fixture, 'packets all=1')
    st, h, b = mc.http(c.N.port, 'GET', '/', rcvbuf=4096, slow=0.005, timeout=30)
    ok(b == page_html(), 'page')
    eq(n.post('/api/history', b'', extra='&replace=1&base=%d' % int(n.get('/api/history')[1]['x-history-seq']))[0], 200)


@test('/api/inbox: always empty now (the service files messages itself), POST from an old page is accepted, the origin rule stays')
def _(c):
    n = c.N
    eq(n.get('/api/inbox')[:3:2], (200, b''))
    eq(n.get('/api/inbox')[1]['content-type'], 'application/octet-stream')
    eq(n.post('/api/inbox', extra='&drop=0')[::2], (200, b'ok\n'))
    eq(n.post('/api/inbox', extra='&drop=999')[::2], (200, b'ok\n'))
    eq(n.post('/api/inbox', extra='&drop=999', headers={'Origin': 'http://x'})[0], 403)
    ok(not os.path.exists(os.path.join(n.fs, 'web_inbox')), 'no spool is ever made')


@test('password: every API needs ?key=, the page itself does not')
def _(c):
    p = c.P
    eq(mc.http(p.port, 'GET', '/api/auth')[::2], (401, b'{"required":true,"ok":false}\n'))
    eq(mc.http(p.port, 'GET', '/api/auth?key=wrong')[0], 401)
    eq(p.get('/api/auth')[::2], (200, b'{"required":true,"ok":true}\n'), 'percent-encoded key with space, &, +, /, ü')
    eq(mc.http(p.port, 'GET', '/api/auth?key=te+st%26%2Bpw%2F%C3%BC')[0], 200, '+ decodes to a space')
    for path in ('/api/status', '/api/stats', '/api/packets', '/api/history', '/api/inbox', '/api/directory'):
        eq(mc.http(p.port, 'GET', path + '?key=nope')[::2], (401, b'bad key\n'), path)
        eq(p.get(path)[0], 200, path + ' with the key')
    for path in ('/api/history', '/api/inbox', '/api/stats', '/api/directory'):
        eq(mc.http(p.port, 'POST', path, body=b'x')[0], 401, 'POST ' + path)
    eq(mc.http(p.port, 'GET', '/')[0], 200)
    mc.http(p.port, 'GET', '/api/auth?key=wrong&why=secretwhy')
    time.sleep(0.2)
    ok('secretwhy' not in p.logtext(), 'why is only logged for a page that knows the key')
    eq(p.ws(key='').status, 401)
    eq(p.ws(key='wrong').status, 401)
    w = p.ws()
    eq(w.status, 101)
    w.close()


# ---------------------------------------------------------------- WebSocket


@test('WebSocket handshake: accept key, 400 without upgrade or key, origin must match host')
def _(c):
    port = c.N.port
    w = mc.WS(port)
    eq((w.status, w.accept_ok, w.headers.get('upgrade')), (101, True, 'websocket'))
    w.close()
    eq(mc.http(port, 'GET', '/ws')[::2], (400, b'WebSocket only\n'))
    st = mc.http(port, 'GET', '/ws', headers={'Upgrade': 'websocket', 'Connection': 'Upgrade'})[0]
    eq(st, 400, 'no Sec-WebSocket-Key')
    eq(mc.WS(port, origin='http://evil.example').status, 403)
    eq(mc.WS(port, origin='http://127.0.0.1:%d' % (port + 1)).status, 403)
    eq(mc.WS(port, origin='http://localhost:%d' % port).status, 403, 'a different name for the same host')
    for o in (None, 'HTTP://127.0.0.1:%d' % port):
        w = mc.WS(port, origin=o)
        eq(w.status, 101, 'origin %r' % o)
        w.close()


@test('single session: a new WebSocket retires the old one with close code 1001')
def _(c):
    a = c.N.session()
    a.hello()
    b = c.N.session()
    try:
        a.reply(3)
        raise Fail('old session still answered')
    except mc.WSClosed as e:
        eq(e.args[0], 1001, 'close code')
    try:
        a.ws.recv(2)
        raise Fail('old socket not closed')
    except mc.WSClosed:
        pass
    d, s = b.hello()
    eq((d[0], s['code']), (mc.RESP_DEVICE_INFO, mc.RESP_SELF_INFO), 'the new session works')
    ok('taking over the session of the page from 127.0.0.1' in c.N.logtext(), 'journal says so')
    b.close()


@test('WebSocket framing: ping, text ignored, fragments joined, close echoed, unmasked or oversize frames drop the link')
def _(c):
    w = c.N.ws()
    w.send(b'hi', op=9)
    eq(w.recv(3), (10, b'hi'), 'pong')
    w.send(b'\x16\x03', op=1)                       # text: ignored
    eq(w.recv(0.5), None)
    w.s.sendall(bytes([0x02, 0x81, 0, 0, 0, 0, 0x16]))   # binary, not FIN, mask 0
    w.s.sendall(bytes([0x80, 0x81, 0, 0, 0, 0, 0x03]))   # continuation, FIN
    f = w.recv_frame(3)
    eq(f[0], mc.RESP_DEVICE_INFO, 'fragmented DEVICE_QUERY answered')
    w.send(b'', op=8)
    eq(w.recv(3)[0], 8, 'close echoed')
    w.close(send_close=False)
    w = c.N.ws()
    w.send(bytes([0x16, 0x03]), mask=False)
    try:
        w.recv(3)
        raise Fail('unmasked frame accepted')
    except mc.WSClosed:
        pass
    w = c.N.ws()
    w.send(b'\x16' * 5000)
    try:
        w.recv(3)
        raise Fail('oversize frame accepted')
    except mc.WSClosed:
        pass


# ---------------------------------------------------------------- commands


@test('DEVICE_QUERY and APP_START: what the page reads at start-up')
def _(c):
    s = c.N.session()
    d = s.cmd([mc.CMD_DEVICE_QUERY, 3])
    eq((d[0], d[1], d[2], d[3], len(d)), (13, 14, 255, 40, 82), 'code, fw ver 14, max contacts byte, 40 channels, length')
    eq(d[8:20].split(b'\0')[0], b'15 Oct 2026')
    eq(d[60:80].split(b'\0')[0], b'v1.18.0')
    si = mc.parse_self_info(s.cmd(mc.app_start()))
    eq((si['code'], si['adv_type'], si['name'], si['lat'], si['lon']), (5, 1, 'Test Base Node', 500000, 500000))
    eq((si['freq'], si['bw'], si['sf'], si['cr']), (910525, 62500, 7, 5))
    eq(s.cmd([mc.CMD_SYNC_NEXT_MESSAGE]), bytes([mc.RESP_NO_MORE_MESSAGES]), 'nothing queued')
    s.close()


@test('GET_CONTACTS: start with the count, that many contacts, end with the newest lastmod; since filter; busy')
def _(c):
    s = c.N.session()
    s.hello()
    n, lst, end = s.contacts()
    ok(n > 100, 'fixture contacts: %d' % n)
    eq(len(lst), n, 'contacts streamed = count announced')
    eq(len(set(x['hex'] for x in lst)), n, 'no duplicates')
    newest = max(x['lastmod'] for x in lst)
    eq(end, bytes([mc.RESP_END_OF_CONTACTS]) + struct.pack('<I', newest))
    ok(any(x['name'] == 'Test Repeater 01' and x['type'] == 2 for x in lst), 'Test Repeater 01 is a repeater contact')
    s.ws.send(bytes([mc.CMD_GET_CONTACTS]) + struct.pack('<I', newest))
    eq(s.reply()[:5], bytes([2]) + struct.pack('<I', n), 'since: start still carries the total')
    eq(s.reply(), bytes([4]) + b'\0\0\0\0', 'since newest: nothing newer, end with 0')
    s.ws.send(bytes([mc.CMD_GET_CONTACTS]))
    eq(s.reply()[0], 2)
    # A second download asked for while one runs is held by the arbiter until the first has ended, then
    # answered with a download of its own (it used to be refused with ERR bad state).
    s.ws.send(bytes([mc.CMD_GET_CONTACTS]))
    seen = 0
    while True:
        f = s.reply()
        if f[0] == mc.RESP_CONTACT:
            seen += 1
            continue
        break
    eq(f[0], mc.RESP_END_OF_CONTACTS, 'the first download ends first')
    eq(seen, n, 'the first download is complete')
    start = s.reply()
    eq(start[:5], bytes([mc.RESP_CONTACTS_START]) + struct.pack('<I', n), 'then the second one starts')
    got = 0
    while True:
        f = s.reply()
        if f[0] != mc.RESP_CONTACT:
            break
        got += 1
    eq((f[0], got), (mc.RESP_END_OF_CONTACTS, n), 'and is complete')
    s.close()


@test('GET_CHANNEL: every slot answers, Public in slot 0, beyond the last slot ERR')
def _(c):
    s = c.N.session()
    s.hello()
    names = []
    for i in range(40):
        f = s.cmd([mc.CMD_GET_CHANNEL, i])
        eq((f[0], f[1], len(f)), (mc.RESP_CHANNEL_INFO, i, 50), 'slot %d' % i)
        names.append(f[2:34].split(b'\0')[0].decode())
    eq(names[0], 'Public')
    eq(s.cmd([mc.CMD_GET_CHANNEL, 0])[34:50].hex(), '8b3387e9c5cdea6ac9e5edbaa115cd72', 'the well-known Public key')
    eq(s.cmd([mc.CMD_GET_CHANNEL, 40]), bytes([1, 2]))
    s.close()


@test('ADD_CONTACT, update, RESET_PATH, REMOVE_CONTACT: effects seen in GET_CONTACTS')
def _(c):
    s = c.N.session()
    s.hello()
    key = bytes.fromhex('5e' * 32)
    count0 = s.contacts()[0]
    eq(s.cmd(mc.add_contact_frame(key, 'Svc One', ctype=2, path_len=0x42, path=bytes.fromhex('aabbccdd'), lat=1000000, lon=-2000000)), bytes([0]))
    n, lst, _ = s.contacts()
    eq(n, count0 + 1)
    x = [y for y in lst if y['key'] == key][0]
    eq((x['name'], x['type'], x['path_len'], x['route'], x['lat'], x['lon']), ('Svc One', 2, 0x42, 'aabbccdd', 1000000, -2000000))
    ok(abs(x['lastmod'] - time.time()) < 5, 'lastmod is now')
    eq(s.cmd(mc.add_contact_frame(key, 'Svc Two', ctype=2, path_len=1, path=b'\x77')), bytes([0]), 'update')
    x = s.contact(key)
    eq((x['name'], x['route']), ('Svc Two', '77'))
    eq(s.contacts()[0], count0 + 1, 'updated, not added')
    eq(s.cmd(bytes([mc.CMD_RESET_PATH]) + key), bytes([0]))
    eq((s.contact(key)['path_len'], s.contact(key)['route']), (0xFF, None))
    eq(s.cmd(bytes([mc.CMD_RESET_PATH]) + b'\x01' * 32), bytes([1, 2]), 'unknown: ERR not found')
    eq(s.cmd(bytes([mc.CMD_REMOVE_CONTACT]) + key), bytes([0]))
    eq(s.contact(key), None)
    eq(s.contacts()[0], count0)
    eq(s.cmd(bytes([mc.CMD_REMOVE_CONTACT]) + key), bytes([1, 2]), 'remove again')
    s.close()


@test('IMPORT_CONTACT: a signed advert from the directory becomes a contact; a tampered one is OK-ed but never added')
def _(c):
    s = c.N.session()
    s.hello()
    have = set(x['hex'] for x in s.contacts()[1])
    pick = None
    for line in open(os.path.join(mc.FIXTURE_NODE, 'web_directory_links.txt')):
        k, adv = line.split()
        if k not in have:
            pick = (k, bytes.fromhex(adv))
            break
    k, raw = pick
    p = mc.packet_info(raw)
    frame = bytes([mc.CMD_IMPORT_CONTACT, (raw[0] & 0xFC) | 1, raw[1 if raw[0] & 3 in (1, 2) else 5] & 0xC0]) + p['payload']   # as the page sends it
    tampered = frame[:40] + bytes([frame[40] ^ 1]) + frame[41:]   # inside the signed timestamp/signature area
    eq(s.cmd(tampered), bytes([0]), 'tampered: OK (checked later)')
    time.sleep(0.6)
    eq(s.contact(bytes.fromhex(k)), None, 'tampered advert not added')
    eq(s.cmd(frame), bytes([0]))
    x = wait_for(lambda: s.contact(bytes.fromhex(k)), 3, 'imported contact')
    ok(x['name'] != '', 'name from the advert')
    eq(s.cmd(bytes([mc.CMD_IMPORT_CONTACT]) + b'\x11' * 10), bytes([1, 1]), 'too short: unsupported command')
    s.close()


@test('advert routes: the path of a flooded advert is recorded, pushed as 0xF4 and served by /api/advroutes; a copy from the co-host is not')
def _(c):
    s = c.R.session()
    s.hello()
    have = set(x['hex'] for x in s.contacts()[1])
    picks = []
    for line in open(os.path.join(mc.FIXTURE_NODE, 'web_directory_links.txt')):
        k, adv = line.split()
        if k not in have:
            picks.append((k, mc.packet_info(bytes.fromhex(adv))['payload']))
        if len(picks) == 3:
            break
    (k, pay), (k2, pay2), (k3, pay3) = picks
    s.pushes.clear()
    path = bytes.fromhex('aff02f2b6079')
    c.hub.inject('R', bytes([(4 << 2) | 1, 0x43]) + path + pay, snr=-3, rssi=-110)   # flood, 3 hops of 2 bytes
    f = s.wait_push(0xF4, 3)
    ok(f, 'pushed as 0xF4')
    eq((f[1:33].hex(), f[37], f[38:]), (k, 0x43, path), 'key, path length, path as the advert carried it')
    ok(abs(struct.unpack('<I', f[33:37])[0] - time.time()) < 5, 'time heard')
    j = json.loads(c.R.get('/api/advroutes')[2])
    eq(j['routes'][k][1:], [0x43, path.hex()])
    one = json.loads(c.R.get('/api/advroutes', '&node=' + k)[2])
    eq(list(one['routes'].keys()), [k], 'one node asked for')
    # heard first-hand: an empty path
    c.hub.inject('R', bytes([(4 << 2) | 2, 0]) + pay2, snr=5, rssi=-80)
    f = s.wait_push(0xF4, 3)
    ok(f and f[1:33].hex() == k2 and f[37] == 0 and len(f) == 38, 'zero-hop advert: no repeaters')
    # the co-hosted repeater's copy says nothing about how the advert reached this radio
    s.pushes.clear()
    c.hub.inject('R', bytes([(4 << 2) | 1, 0x41]) + bytes.fromhex('6079') + pay3, loopback=True)
    eq(s.wait_push(0xF4, 1.5), None, 'no record from a loopback copy')
    ok(k3 not in json.loads(c.R.get('/api/advroutes')[2])['routes'])
    s.close()


@test('SEND_TXT_MSG without a radio: SENT (flood) until the packet pool is full, then ERR table full')
def _(c):
    s = c.N.session()
    s.hello()
    key = bytes.fromhex('5f' * 32)
    eq(s.cmd(mc.add_contact_frame(key, 'Pool')), bytes([0]))
    eq(s.cmd(mc.send_txt_frame(b'\x01' * 6, 'x')), bytes([1, 2]), 'unknown recipient')
    res = []
    for i in range(20):
        f = s.cmd(mc.send_txt_frame(key, 'pool %d' % i))
        res.append(f[0])
        if f[0] == mc.RESP_SENT:
            sent = mc.parse_sent(f)
            eq(sent['flood'], True, 'no route: flood')
    eq(res, [6] * 16 + [1] * 4, 'replies')
    eq(s.cmd(bytes([mc.CMD_REMOVE_CONTACT]) + key), bytes([0]))
    s.close()


@test('a session left mid contact download: the next session within 300 ms starts up and sees none of the old stream')
def _(c):
    # Strict: no leftover contact frames are skipped. The arbiter drains and discards the old stream, answers
    # the new session's DEVICE_QUERY in its own window, and holds its APP_START and GET_CONTACTS until the
    # old stream has ended.
    for attempt in range(5):
        a = c.N.session()
        a.hello()
        a.ws.send(bytes([mc.CMD_GET_CONTACTS]))
        eq(a.reply()[0], mc.RESP_CONTACTS_START)
        eq(a.reply()[0], mc.RESP_CONTACT)
        a.close()
        t = time.time()
        b = c.N.session()
        ok(time.time() - t < 0.3, 'reconnected in %.0f ms' % ((time.time() - t) * 1000))
        eq(b.cmd([mc.CMD_DEVICE_QUERY, 3])[0], mc.RESP_DEVICE_INFO, 'first reply is DEVICE_INFO, not a leftover contact frame')
        eq(b.cmd(mc.app_start())[0], mc.RESP_SELF_INFO, 'then SELF_INFO')
        n, lst, end = b.contacts()
        eq((n, len(lst), end[0]), (n, n, mc.RESP_END_OF_CONTACTS), 'full download after APP_START')
        b.close()
        time.sleep(0.3)
    ok('unexpected frame' not in open(c.N.log, errors='replace').read(), 'no "unexpected frame" line in the journal')


@test('stress: 25 page-like start-ups, each previous session dropped at a random point', slow=True)
def _(c):
    import random
    rnd = random.Random(7)
    bad = []
    for i in range(25):
        a = c.N.session()
        try:
            a.hello()
            a.ws.send(bytes([mc.CMD_GET_CONTACTS]))
            for _ in range(rnd.randint(0, 60)):
                a.reply(3)
        except Exception as e:
            bad.append((i, 'first', repr(e)))
        a.ws.close(send_close=rnd.random() < 0.5)
        time.sleep(rnd.random() * 0.4)
        b = c.N.session()
        try:
            d, si = b.hello()
            st, _, hist = c.N.get('/api/history')
            n, lst, end = b.contacts()
            if d[0] != mc.RESP_DEVICE_INFO or si['code'] != mc.RESP_SELF_INFO or st != 200 or n != len(lst) or end[0] != 4:
                bad.append((i, d[:2].hex(), st, n, len(lst)))
        except Exception as e:
            bad.append((i, 'second', repr(e)))
        b.close()
    eq(bad, [], 'failed start-ups')


# ---------------------------------------------------------------- with the fake radio


@test('fake radio: a sent message goes on air; an injected ACK confirms it once (a relayed copy is ignored)')
def _(c):
    s = c.R.session()
    s.hello()
    key = bytes.fromhex('6a' * 32)
    eq(s.cmd(mc.add_contact_frame(key, 'Far away')), bytes([0]))
    t0 = time.time()
    sent = mc.parse_sent(s.cmd(mc.send_txt_frame(key, 'ack me')))
    tx = c.hub.wait_tx('R', ptype=2, since=t0, timeout=5)
    eq(len(tx), 1, 'one text packet on air')
    p = tx[0]['p']
    eq((p['route'], p['path_len'], p['payload'][0]), (1, 0, 0x6a), 'a flood, addressed to the contact hash')
    c.hub.inject('R', mc.ack_packet(sent['ack_bytes']))
    conf = s.wait_push(mc.PUSH_SEND_CONFIRMED, 5)
    ok(conf, 'SEND_CONFIRMED pushed')
    eq(conf[1:5], sent['ack_bytes'], 'same ack code')
    c.hub.inject('R', mc.ack_packet(sent['ack_bytes'], hops=[b'\x99']))
    eq(s.wait_push(mc.PUSH_SEND_CONFIRMED, 1.5), None, 'a relayed copy of the same ACK is not confirmed again')
    c.hub.inject('R', mc.ack_packet(b'\x01\x02\x03\x04'))
    eq(s.wait_push(mc.PUSH_SEND_CONFIRMED, 1.0), None, 'an ACK nobody waits for')
    s.close()


@test('fake radio: received packets are pushed (0x88 air, 0xF1 co-host), logged, and counted')
def _(c):
    s = c.R.session()
    s.hello()
    st0 = c.R.get('/api/stats')[2].decode()
    s0 = [int(x) for x in st0.splitlines()[1].split()[1:]]
    s.pushes.clear()
    air = bytes([(5 << 2) | 1, 0x41, 0x12, 0x34, 0x11, 0x22, 0x33, 0x44, 0x55])   # channel text heard via repeater 1234
    c.hub.inject('R', air, snr=6.5, rssi=-77)
    f = s.wait_push(mc.PUSH_LOG_RX_DATA, 3)
    ok(f, 'LOG_RX_DATA')
    eq((f[1], struct.unpack('b', f[2:3])[0], f[3:]), (26, -77, air), 'SNR x4, RSSI, the packet')
    key = bytes.fromhex('7b' * 32)
    advert = bytes([(4 << 2) | 2, 0]) + key + bytes(70)   # zero-hop advert, as the co-hosted repeater sends it
    c.hub.inject('R', advert, loopback=True)
    f = s.wait_push(mc.PUSH_WEB_LOG_RX_LOCAL, 3)
    ok(f and f[3:] == advert, 'from the co-host: pushed as 0xF1')
    time.sleep(0.2)
    recs = c.R.get('/api/packets')[2]
    tail = recs[-(8 + len(advert)):]
    eq((tail[4], tail[7], tail[8:]), (1, len(advert), advert), 'packet log record, loopback flag set')
    st = c.R.get('/api/stats')[2].decode().splitlines()
    s1 = [int(x) for x in st[1].split()[1:]]
    eq((s1[1] - s0[1], s1[2] - s0[2]), (1, 1), 'one on air, one from the co-host')
    ok('C ' + key.hex() in st, 'the co-host is identified by its zero-hop advert')
    ok(any(l.startswith('N hop:1234 1 ') for l in st), 'heard via repeater tag 1234')
    s.close()


@test('POST /api/stats resets the counts but keeps the co-host')
def _(c):
    before = c.R.get('/api/stats')[2].decode()
    eq(c.R.post('/api/stats', b'reset')[0], 200)
    after = c.R.get('/api/stats')[2].decode().splitlines()
    since = int(after[1].split()[1])
    ok(abs(since - time.time()) < 5, 'since = now')
    eq(after[1].split()[2:], ['0'] * 6)
    eq([l for l in after if l.startswith('C ')], [l for l in before.splitlines() if l.startswith('C ')])
    eq([l for l in after if l[0] in 'NYRH'], [], 'no counts left')


def incoming_lines(node, text):
    """History lines of received messages (d == 'i') with this text."""
    return [l for l in hist(node) if l and l.get('m', {}).get('d') == 'i' and l['m'].get('t') == text]


def via(*tags):
    """A hub route: every flood packet goes on through these repeaters (tags appended), others as they are."""
    return lambda hub, src, raw: [(dst, mc.add_hops(raw, list(tags)) if mc.packet_info(raw)['flood'] else raw, 0) for dst in hub.ports if dst != src]


@test('incoming: a message that arrives with no page open is filed by the service, with SNR, hops and path; the route is learned; nothing is spooled')
def _(c):
    r = c.R.session()
    _, ri = r.hello()
    s = c.S.session()
    _, si = s.hello()
    eq(r.cmd(mc.add_contact_frame(si['pubkey'], 'Peer')), bytes([0]))
    eq(s.cmd(mc.add_contact_frame(ri['pubkey'], 'Radio')), bytes([0]))
    r.close()   # R now has no page: its service fetches messages itself
    time.sleep(0.3)
    route = via(b'\xab\xcd')
    c.hub.route = lambda src, raw: route(c.hub, src, raw)
    try:
        ts = int(time.time())
        sent = mc.parse_sent(s.cmd(mc.send_txt_frame(ri['pubkey'], 'while you were out', ts=ts)))
        eq(sent['flood'], True)
        ok(s.wait_push(mc.PUSH_SEND_CONFIRMED, 8), 'R acknowledged although no page was open')
        lines = wait_for(lambda: incoming_lines(c.R, 'while you were out'), 8, 'the message in the history')
    finally:
        c.hub.route = c.hub.broadcast
    eq(len(lines), 1)
    l = lines[0]
    m = l['m']
    eq(l['c'], 'c:' + si['pubkey'].hex(), 'filed under the sender')
    ok(isinstance(l['s'], int) and l['s'] > 0, 'numbered by the service')
    eq((m['d'], m['t'], m['ts'], m['hops'], m['path'], m['ps']), ('i', 'while you were out', ts, 1, 'abcd', 2), 'one 2-byte hop, recorded')
    ok(isinstance(m['snr'], (int, float)) and re.fullmatch(r'[0-9a-f]{12}', m['id']), 'SNR, and an id of 12 hex digits: %r' % m)
    # the sender had no stored route: the one the message came along is stored, in reverse, and a card says so
    card = wait_for(lambda: [x for x in hist(c.R) if x and x.get('c') == l['c'] and x.get('m', {}).get('d') == 's'], 8, 'the Route learned card')
    eq(card[0]['m']['title'], 'Route learned from this message')
    ok('abcd' in card[0]['m']['rows'][0][1], card[0]['m']['rows'][0][1])
    r = c.R.session()
    r.hello()
    eq(r.contact(si['pubkey'])['route'], 'abcd', 'route learned while no page was open')
    eq(c.R.get('/api/inbox')[2], b'', 'nothing is spooled')
    ok(not os.path.exists(os.path.join(c.R.fs, 'web_inbox')))
    # the same message again (the sender trying again): not filed twice
    c.hub.route = lambda src, raw: route(c.hub, src, raw)
    try:
        s.cmd(mc.send_txt_frame(ri['pubkey'], 'while you were out', ts=ts, attempt=1))
        time.sleep(2)
    finally:
        c.hub.route = c.hub.broadcast
    eq(len(incoming_lines(c.R, 'while you were out')), 1, 'a copy is not filed again')
    r.close()
    s.close()


@test('incoming with a page open: it comes as a history line (0xF2) with its path, the page is not asked to sync, SYNC_NEXT from a page is answered with nothing more')
def _(c):
    r = c.R.session()
    _, ri = r.hello()
    time.sleep(0.2)
    route = via(b'\x12\x34', b'\x56\x78')
    c.hub.route = lambda src, raw: route(c.hub, src, raw)
    s = None
    try:
        s = c.S.session()
        s.hello()
        si_key = [x for x in r.contacts()[1] if x['name'] == 'Peer'][0]['key']
        # the last test taught S a route to R through the fake repeater abcd, which does not exist: flood again
        eq(s.cmd(bytes([mc.CMD_RESET_PATH]) + ri['pubkey']), bytes([0]))
        ok(s.cmd(mc.send_txt_frame(ri['pubkey'], 'live one'))[0] == mc.RESP_SENT, 'sent')
        f = r.wait_push(0xF2, 8, lambda f: b'live one' in f)
        ok(f is not None, 'a history line pushed to the page')
        rec = json.loads(f[1:])
        eq((rec['c'], rec['m']['t'], rec['m']['hops'], rec['m']['path'], rec['m']['ps'], rec['m']['d']), ('c:' + si_key.hex(), 'live one', 2, '12345678', 2, 'i'))
        ok(isinstance(rec['s'], int), 'with its number')
        eq(r.cmd([mc.CMD_SYNC_NEXT_MESSAGE]), bytes([mc.RESP_NO_MORE_MESSAGES]), 'a page that asks is told there is nothing')
        ok(r.wait_push(mc.PUSH_WEB_MSG_PATH, 0.5) is None, 'no path record is sent to the page any more')
        eq(c.R.get('/api/inbox')[2], b'', 'nothing spooled')
        eq(len(incoming_lines(c.R, 'live one')), 1, 'in the history once')
    finally:
        c.hub.route = c.hub.broadcast
        r.close()
        if s:
            s.close()


PUBLIC_SECRET = '8b3387e9c5cdea6ac9e5edbaa115cd72'   # the Public channel every node starts with (slot 0)
V3_BODY = bytes.fromhex('7a018d0042be01')                # MCOimg v3 body, upstream fixture "rawGlobal" (4x2 master4)


def mco_envelope(name, sv, body):
    """The MCO Advanced envelope (data type 0x0120): name length (varuint), name, subtype/revision byte, body."""
    nb = name.encode()
    assert len(nb) < 128
    return bytes([len(nb)]) + nb + bytes([sv]) + body


def data_lines(node, data):
    """History lines of received channel datagrams with this application data."""
    return [l for l in hist(node) if l and l.get('m', {}).get('dt') == 288 and l['m'].get('data') == data.hex()]


@test('incoming channel datagram (GROUP_DATA, data type 0x0120): filed in the channel with dt 288, the data as hex, the envelope\'s sender, hops and path; pushed (0xF2) to a page; other data types are not filed; with no page open too')
def _(c):
    r = c.R.session()
    r.hello()
    s = c.S.session()
    s.hello()
    time.sleep(0.2)
    route = via(b'\x12\x34')
    c.hub.route = lambda src, raw: route(c.hub, src, raw)
    try:
        app = mco_envelope('Ann', 0x13, V3_BODY)
        t0 = int(time.time())
        eq(s.cmd(mc.send_chan_data_frame(0, 0x0120, app)), bytes([0]), 'S sends the picture as a channel datagram (flood)')
        heard = r.wait_push(mc.PUSH_LOG_RX_DATA, 5, lambda f: mc.packet_info(f[3:])['type'] == 6)
        ok(heard is not None and mc.packet_info(heard[3:])['hops'] == [b'\x12\x34'], 'R heard the GROUP_DATA packet, through the fake repeater 1234')
        f = r.wait_push(0xF2, 8, lambda f: b'"dt":288' in f)
        ok(f is not None, 'a history line pushed to the open page')
        rec = json.loads(f[1:])
        m = rec['m']
        eq((rec['c'], m['d'], m['t'], m['from'], m['dt'], m['data']), ('ch:' + PUBLIC_SECRET, 'i', '', 'Ann', 288, app.hex()), 'filed in Public, from the envelope')
        eq((m['hops'], m['path'], m['ps']), (1, '1234', 2), 'one 2-byte hop, recorded as for a channel text')
        ok(isinstance(m['snr'], (int, float)) and re.fullmatch(r'[0-9a-f]{12}', m['id']) and isinstance(rec['s'], int), 'SNR, id, sequence number: %r' % rec)
        ok(t0 - 2 <= m['ts'] <= time.time() + 2, 'ts is the time it was filed: %r' % m['ts'])
        eq(len(data_lines(c.R, app)), 1, 'in the history once')
        # a data type that is not MCO Advanced's is not filed
        other = mco_envelope('Ann', 0x13, bytes([0x7b]) + V3_BODY[1:])
        eq(s.cmd(mc.send_chan_data_frame(0, 0xFF00, other)), bytes([0]), 'a development-range datagram')
        ok(r.wait_push(0xF2, 2, lambda f: b'"dt"' in f) is None, 'no line for data type 0xFF00')
        eq([l for l in hist(c.R) if l and other.hex() in json.dumps(l)], [], 'nothing of it in the history')
        # with no page open, the service fetches and files it all the same
        r.close()
        r = None
        time.sleep(0.3)
        app2 = mco_envelope('', 0x14, bytes.fromhex('5a4523784f50340208f90600'))   # v4 body: fixture wrap-rawGlobal-4x2, as MeshCore One sends a picture
        eq(s.cmd(mc.send_chan_data_frame(0, 0x0120, app2)), bytes([0]))
        lines = wait_for(lambda: data_lines(c.R, app2), 8, 'the second datagram in the history')
        eq((lines[0]['c'], lines[0]['m']['from'], lines[0]['m']['hops']), ('ch:' + PUBLIC_SECRET, 'Unknown', 1), 'an empty sender name is filed as Unknown')
        eq(c.R.get('/api/inbox')[2], b'', 'nothing spooled')
    finally:
        c.hub.route = c.hub.broadcast
        if r:
            r.close()
        s.close()


@test('inbox of the earlier build: imported into the history when the service starts, once, with paths, duplicates dropped; the file is removed')
def _(c):
    n = mc.Node('inbox', 8099)
    os.makedirs(n.fs)
    pub = bytes.fromhex('aa' * 6)
    def msg(code_v3, prefix, path_len, ts, text, txt_type=0):
        return bytes([16, 8, 0, 0]) + prefix + bytes([path_len, txt_type]) + struct.pack('<I', ts) + text
    def chan(idx, path_len, ts, text):
        return bytes([17, 0xF4, 0, 0, idx, path_len, 0]) + struct.pack('<I', ts) + text
    recs = [bytes([0xF0, 0x42, 0x60, 0x79, 0xaa, 0xbb]), msg(True, pub, 0x42, 1700000100, b'from the spool'),
            chan(0, 0xFF, 1700000101, b'Alice: channel from the spool'),
            msg(True, pub, 0x42, 1700000100, b'from the spool'),                      # a copy of the first
            chan(0, 0xFF, 1700000102, b'Bob: already in the history'),
            bytes([0xF0, 0x01, 0x55]), msg(True, bytes.fromhex('bb' * 6), 0x01, 1700000103, b'second sender')]
    blob = b''.join(struct.pack('<H', len(x)) + x for x in recs)
    open(os.path.join(n.fs, 'web_inbox'), 'wb').write(blob + b'\x20\x00torn')   # a torn record at the end
    secret = '8b3387e9c5cdea6ac9e5edbaa115cd72'   # the Public channel every node starts with
    # the history that the node had before: one of the channel messages is in it already
    open(os.path.join(n.fs, 'web_history.jsonl'), 'w').write(
        json.dumps({'c': 'ch:' + secret, 'm': {'id': 'f1f1f1f1f1f1', 'd': 'i', 'from': 'Bob', 't': 'already in the history', 'ts': 1700000102, 'snr': -3, 'hops': None}},
                   separators=(',', ':')) + '\n')   # as the page writes it (JSON.stringify): no spaces
    n.start()
    try:
        lines = wait_for(lambda: [l for l in hist(n) if l and l.get('m', {}).get('d') == 'i' and l['m'].get('id') != 'f1f1f1f1f1f1'], 10, 'the spool in the history')
        time.sleep(1)
        lines = [l for l in hist(n) if l and l.get('m', {}).get('d') == 'i']
        eq(sorted(l['m']['t'] for l in lines), sorted(['from the spool', 'channel from the spool', 'already in the history', 'second sender']),
           'each message once, the one already in the history not again')
        by = {l['m']['t']: l for l in lines}
        eq((by['from the spool']['c'], by['from the spool']['m']['path'], by['from the spool']['m']['ps'], by['from the spool']['m']['hops']), ('c:' + 'aa' * 6, '6079aabb', 2, 2), 'its path record applied to it')
        eq((by['channel from the spool']['c'], by['channel from the spool']['m']['from'], by['channel from the spool']['m']['hops']), ('ch:' + secret, 'Alice', None))
        eq((by['second sender']['m']['path'], by['second sender']['m']['ps']), ('55', 1), 'the second record belongs to the second message')
        ok(not os.path.exists(os.path.join(n.fs, 'web_inbox')), 'the file is removed')
        ok('from the inbox of the earlier version were filed' in n.logtext(), 'said in the journal')
        n.restart()
        time.sleep(1.5)
        eq(len([l for l in hist(n) if l and l.get('m', {}).get('d') == 'i']), 4, 'nothing imported twice')
    finally:
        n.cleanup()


# ---------------------------------------------------------------- the command arbiter

def strict_start(sess):
    """The page's start-up with nothing skipped: any frame that is not the reply asked for is a failure."""
    eq(sess.cmd([mc.CMD_DEVICE_QUERY, 3])[0], mc.RESP_DEVICE_INFO, 'DEVICE_QUERY reply')
    f = sess.cmd(mc.app_start())
    eq(f[0], mc.RESP_SELF_INFO, 'APP_START reply')
    return mc.parse_self_info(f)


def journal(node):
    return open(node.log, errors='replace').read()


def is_message_frame(f):
    return f[0] in (mc.RESP_CONTACT_MSG_RECV, mc.RESP_CHANNEL_MSG_RECV, 16, 17)


@test('arbiter: reload while the contact list is loading, 20 times: every start-up is clean')
def _(c):
    import random
    rnd = random.Random(11)
    first = None
    for i in range(20):
        a = c.N.session()
        strict_start(a) if first is None else a.hello()
        a.ws.send(bytes([mc.CMD_GET_CONTACTS]))
        eq(a.reply()[0], mc.RESP_CONTACTS_START)
        for _ in range(rnd.randint(0, 80)):
            a.reply(3)
        a.ws.close(send_close=rnd.random() < 0.5)
        time.sleep(rnd.random() * 0.05)   # often shorter than the rest of the stream takes
        b = c.N.session()
        strict_start(b)   # no leftover contact frame, no ERR
        n, lst, end = b.contacts()
        eq((len(lst), end[0]), (n, mc.RESP_END_OF_CONTACTS), 'reload %d: full list' % i)
        first = first or n
        eq(n, first, 'same count every time')
        b.close()
    ok('unexpected frame' not in journal(c.N), 'no "unexpected frame" line in the journal')


@test('arbiter: a start-up sent back to back (as the page does) is answered in order, with the list streaming alongside')
def _(c):
    s = c.N.session()
    cmds = [bytes([mc.CMD_DEVICE_QUERY, 3]), mc.app_start(), bytes([mc.CMD_GET_CONTACTS]),
            bytes([mc.CMD_GET_CHANNEL, 0]), bytes([mc.CMD_GET_CHANNEL, 1]), bytes([mc.CMD_GET_CHANNEL, 40]),
            bytes([mc.CMD_SYNC_NEXT_MESSAGE])]
    for f in cmds:
        s.ws.send(f)
    others, contacts, announced = [], 0, None
    while True:
        f = s.reply()
        if f[0] == mc.RESP_CONTACT:
            contacts += 1
            continue
        others.append(f)
        if f[0] == mc.RESP_CONTACTS_START:
            announced = struct.unpack('<I', f[1:5])[0]
        if f[0] == mc.RESP_END_OF_CONTACTS:
            break
    codes = [f[0] for f in others]
    # the channel and sync replies may land anywhere in the stream, but in the order they were asked for
    eq(codes[:3], [mc.RESP_DEVICE_INFO, mc.RESP_SELF_INFO, mc.RESP_CONTACTS_START])
    eq([x for x in codes[3:] if x != mc.RESP_END_OF_CONTACTS],
       [mc.RESP_CHANNEL_INFO, mc.RESP_CHANNEL_INFO, mc.RESP_ERR, mc.RESP_NO_MORE_MESSAGES], 'replies in command order')
    eq([f[1] for f in others if f[0] == mc.RESP_CHANNEL_INFO], [0, 1])
    eq(contacts, announced, 'every contact arrived')
    s.close()


@test('arbiter: a session that drops with commands queued (some held behind its contact stream): the next one is answered correctly')
def _(c):
    for i in range(8):
        a = c.N.session()
        burst = [bytes([mc.CMD_DEVICE_QUERY, 3]), mc.app_start(), bytes([mc.CMD_GET_CONTACTS]),
                 bytes([mc.CMD_APP_START]) + bytes(7), bytes([mc.CMD_GET_CONTACTS]), bytes([mc.CMD_GET_CHANNEL, 2]),
                 bytes([mc.CMD_DEVICE_QUERY, 3]), bytes([mc.CMD_SYNC_NEXT_MESSAGE])]
        for f in burst:
            a.ws.send(f)
        for _ in range(i):   # read a few replies, or none
            a.reply(3)
        a.ws.close(send_close=i % 2 == 0)
        b = c.N.session()
        strict_start(b)
        n, lst, end = b.contacts()
        eq((len(lst), end[0]), (n, mc.RESP_END_OF_CONTACTS), 'round %d: full list' % i)
        eq(b.cmd([mc.CMD_GET_CHANNEL, 0])[:2], bytes([mc.RESP_CHANNEL_INFO, 0]), 'a plain command after the list')
        b.close()
    ok('unexpected frame' not in journal(c.N), 'no "unexpected frame" line in the journal')


def peers(c):
    """Sessions on R and S that know each other."""
    r = c.R.session()
    ri = strict_start(r)
    s = c.S.session()
    si = strict_start(s)
    eq(r.cmd(mc.add_contact_frame(si['pubkey'], 'Peer')), bytes([0]))
    eq(s.cmd(mc.add_contact_frame(ri['pubkey'], 'Radio')), bytes([0]))
    eq(s.cmd(bytes([mc.CMD_RESET_PATH]) + ri['pubkey']), bytes([0]), 'S floods to R')
    return r, s, ri, si


@test('arbiter: a message arrives while the page is in the middle of its contact list; the service files it, the page is told there is nothing when it asks mid-stream')
def _(c):
    r, s, ri, si = peers(c)
    for i in range(200):   # enough that the stream takes a good many loop passes
        key = bytes([0x30, i]) + b'\x07' * 30
        eq(r.cmd(mc.add_contact_frame(key, 'Bulk %d' % i)), bytes([0]))
    r.pushes.clear()
    ok(s.cmd(mc.send_txt_frame(ri['pubkey'], 'mid stream'))[0] == mc.RESP_SENT, 'sent')
    ok(r.wait_push(mc.PUSH_MSG_WAITING, 8), 'MSG_WAITING')
    r.ws.send(bytes([mc.CMD_GET_CONTACTS]))
    frames = [r.reply(10) for _ in range(21)]   # the start and twenty contacts
    r.ws.send(bytes([mc.CMD_SYNC_NEXT_MESSAGE]))
    while True:
        f = r.reply(10)
        frames.append(f)
        if f[0] == mc.RESP_END_OF_CONTACTS:
            break
    eq(frames[0][0], mc.RESP_CONTACTS_START)
    announced = struct.unpack('<I', frames[0][1:5])[0]
    eq([i for i, f in enumerate(frames) if is_message_frame(f)], [], 'no message frame reaches the page')
    nm = [i for i, f in enumerate(frames) if f[0] == mc.RESP_NO_MORE_MESSAGES]
    eq(len(nm), 1, 'its SYNC_NEXT is answered with NO_MORE_MESSAGES, in its turn')
    eq([f[0] for f in frames].count(mc.RESP_CONTACT), announced, 'the list is intact')
    ok(nm[0] > 21, 'the reply really came in the middle of the list (after %d of %d contact frames)' % (nm[0] - 1, announced))
    lines = wait_for(lambda: incoming_lines(c.R, 'mid stream'), 8, 'the service filed the message')
    eq(len(lines), 1)
    for i in range(200):
        r.cmd(bytes([mc.CMD_REMOVE_CONTACT]) + bytes([0x30, i]) + b'\x07' * 30)
    r.close()
    s.close()
    ok('unexpected frame' not in journal(c.R), 'no "unexpected frame" line in the journal')


@test('arbiter: messages arrive while a page connects: the page gets only its own replies, every message is in the history exactly once')
def _(c):
    r, s, ri, si = peers(c)
    r.close()          # R has no page now: its service takes over
    time.sleep(0.3)
    want = ['bg %d' % i for i in range(6)]
    for t in want:
        ok(s.cmd(mc.send_txt_frame(ri['pubkey'], t))[0] == mc.RESP_SENT, 'sent ' + t)
    r = c.R.session()
    strict_start(r)    # a sync reply that leaked into this window would show up here
    for t in want:
        wait_for(lambda: incoming_lines(c.R, t), 10, 'filed: ' + t)
    time.sleep(0.5)
    eq([len(incoming_lines(c.R, t)) for t in want], [1] * 6, 'each once')
    r.close()
    s.close()
    ok('unexpected frame' not in journal(c.R), 'no "unexpected frame" line in the journal')


# ---------------------------------------------------------------- direct-message outbox, history writer, settings

def post_json(node, path, obj, **kw):
    st, h, b = node.post(path, json.dumps(obj) if not isinstance(obj, (bytes, str)) else obj, **kw)
    try:
        return st, json.loads(b)
    except ValueError:
        return st, b


def outbox_items(node):
    return json.loads(node.get('/api/outbox')[2])


def hist(node):
    """Every line of the history as parsed JSON (broken ones as None)."""
    out = []
    for l in node.get('/api/history')[2].decode().splitlines():
        try:
            out.append(json.loads(l))
        except ValueError:
            out.append(None)
    return out


def msg_lines(node, msg_id):
    return [r for r in hist(node) if r and r.get('m', {}).get('id') == msg_id]


def new_contact(node, key_byte, name, **kw):
    s = node.session()
    s.hello()
    key = bytes([key_byte]) * 32
    eq(s.cmd(mc.add_contact_frame(key, name, **kw)), bytes([0]), 'ADD_CONTACT ' + name)
    s.close()
    return key


@test('outbox: /api/send checks its input; a duplicate id is not sent twice; the same origin and key rules as the history')
def _(c):
    n = c.R
    key = new_contact(n, 0x71, 'Out one')
    cid = 'c:' + key.hex()
    good = {'id': 'a1a1a1a1a100', 'c': cid, 't': 'hello'}
    for bad, why in [({**good, 'id': 'A1A1A1A1A100'}, 'upper case id'), ({**good, 'id': 'a1a1'}, 'short id'), ({**good, 'c': 'ch:' + 'ab' * 15}, 'a channel with a short secret'),
                     ({**good, 'c': 'c:' + 'ab' * 31}, 'short key'), ({**good, 't': ''}, 'empty text'), ({**good, 't': 'x' * 151}, 'text over 150 bytes'),
                     ({**good, 't': 'é' * 76}, '152 bytes of two-byte characters'), ({'id': good['id']}, 'no target'), ('not json', 'not JSON'), ('[1]', 'not an object')]:
        eq(post_json(n, '/api/send', bad)[0], 400, why)
    eq(post_json(n, '/api/send', {**good, 'c': 'ch:' + 'ab' * 16})[0], 404, 'a channel the node does not have')
    eq(outbox_items(n)['items'], [], 'nothing was taken')
    t0 = time.time()
    st, r = post_json(n, '/api/send', good)
    eq(st, 200)
    ok(r['ok'] and isinstance(r['s'], int) and r['s'] > 0, 'answer carries the number of its first line: %r' % r)
    eq(post_json(n, '/api/send', {**good, 't': 'other text'}), (200, {'ok': True, 'dup': True}), 'same id: not sent again')
    tx = c.hub.wait_tx('R', ptype=2, since=t0, timeout=5)
    time.sleep(1)
    eq(len(c.hub.tx('R', 2, t0)), 1, 'one packet on air')
    eq(len(msg_lines(n, good['id'])) >= 1, True)
    eq(post_json(n, '/api/send', {**good, 'id': 'a1a1a1a1a101', 't': 'é' * 75})[0], 200, '150 bytes of two-byte characters')
    eq(n.post('/api/send', json.dumps(good), headers={'Origin': 'http://evil.example'})[::2], (403, b'cross-origin\n'))
    eq(mc.http(c.P.port, 'POST', '/api/send?key=wrong', body=json.dumps(good))[::2], (401, b'bad key\n'))
    eq(mc.http(c.P.port, 'GET', '/api/outbox?key=wrong')[::2], (401, b'bad key\n'))
    eq(mc.http(c.P.port, 'POST', '/api/prefs?key=wrong', body=b'{"route_tries":3}')[::2], (401, b'bad key\n'))
    eq(post_json(c.P, '/api/send', {'id': 'a1a1a1a1a1ff', 'c': cid, 't': 'with the password'})[0], 200, 'the right key')
    eq(post_json(n, '/api/send', b'x' * 5000)[0], 400, 'a body that is not a message')
    for it in outbox_items(n)['items']:
        post_json(n, '/api/cancel', {'id': it['id']})


@test('outbox: with no page open a message is sent, and the ACK that comes back is recorded: numbered history lines, X-History-Seq, 0xF2')
def _(c):
    n = c.R
    key = new_contact(n, 0x72, 'Out two')
    cid = 'c:' + key.hex()
    page = n.session()   # a page that listens for what the node pushes, then goes away
    page.hello()
    seq0 = int(n.get('/api/history')[1]['x-history-seq'])
    t0 = time.time()
    st, r = post_json(n, '/api/send', {'id': 'b2b2b2b2b200', 'c': cid, 't': 'ack me later'})
    eq(st, 200)
    first = r['s']
    ok(first > seq0, 'numbered after what was there')
    tx = c.hub.wait_tx('R', ptype=2, since=t0, timeout=5)
    ok(tx, 'on air')
    code = None
    for _ in range(50):
        it = [i for i in outbox_items(n)['items'] if i['id'] == 'b2b2b2b2b200']
        if it and it[0]['st'] == 'sent':
            code = it[0]['ack']
            break
        time.sleep(0.1)
    ok(code, 'state sent with its ack code')
    eq(outbox_items(n)['ring'][-1], code, 'the node\'s table, mirrored')
    page.close()   # no page from here on
    time.sleep(0.3)
    c.hub.inject('R', mc.ack_packet(struct.pack('<I', code)))
    wait_for(lambda: [r for r in msg_lines(n, 'b2b2b2b2b200') if r['m']['st'] == 'ok'], 5, 'the confirmation recorded with no page open')
    lines = msg_lines(n, 'b2b2b2b2b200')
    eq([l['m']['st'] for l in lines], ['sending', 'sent', 'ok'])
    eq([l['s'] for l in lines], sorted(l['s'] for l in lines), 'in order')
    eq(lines[0]['s'], first)
    last = lines[-1]['m']
    eq((last['ob'], last['d'], last['t'], last['ack'], last['flood'], last['err'], last['late']), (1, 'o', 'ack me later', code, True, None, None))
    ok(isinstance(last['trip'], int) and last['trip'] >= 0, 'trip time %r' % last['trip'])
    eq(int(n.get('/api/history')[1]['x-history-seq']), max(r['s'] for r in hist(n) if r and 's' in r), 'X-History-Seq is the newest line')
    eq([i for i in outbox_items(n)['items'] if i['id'] == 'b2b2b2b2b200'][0]['st'], 'ok')
    # an old page's own send also uses a place in the node's table: the ring has it
    s = n.session()
    s.hello()
    sent = mc.parse_sent(s.cmd(mc.send_txt_frame(key, 'from an old page')))
    eq(outbox_items(n)['ring'][-1], struct.unpack('<I', sent['ack_bytes'])[0], 'seen in the window of a page command')
    s.close()


@test('outbox: lines pushed to the page (0xF2) are the lines appended, page lines are not echoed, and a route reset is announced (0x81)')
def _(c):
    n = c.R
    post_json(n, '/api/prefs', {'route_tries': 3})
    key = new_contact(n, 0x73, 'Out three', path_len=1, path=b'\x99')
    cid = 'c:' + key.hex()
    page = n.session()
    page.hello()
    n.post('/api/history', json.dumps({'c': cid, 'fav': 1}) + '\n')   # filed by "another device": not echoed
    eq(post_json(n, '/api/send', {'id': 'c3c3c3c3c300', 'c': cid, 't': 'three tries'})[0], 200)
    reset = page.wait_push(0x81, 40)
    ok(reset, 'the page is told the route changed')
    eq(bytes(reset[1:]), key, 'for this contact')
    post_json(n, '/api/cancel', {'id': 'c3c3c3c3c300'})
    ok(page.wait_push(0xF2, 5, pred=lambda f: b'Cancelled' in bytes(f)), 'the line of the cancellation')
    pushes = [f for f in page.pushes if f[0] == 0xF2]
    got = [json.loads(bytes(f[1:])) for f in pushes]
    eq([g['m']['st'] for g in got][:2], ['sending', 'sent'], 'every step, as it happens')
    ok(not any('fav' in g for g in got), 'a line the page filed itself is not echoed')
    on_disk = {r['s']: r for r in hist(n) if r and 's' in r}
    for g in got:
        eq(on_disk[g['s']], g, 'a pushed line is exactly the line in the file')
    items = [i for i in outbox_items(n)['items'] if i['id'] == 'c3c3c3c3c300'][0]
    eq((items['purged'], items['on_route']), (True, 3))
    page.close()
    post_json(n, '/api/prefs', {'route_tries': 4})


@test('outbox: cancel and retry; a message the node does not know of can be taken over; a deleted conversation drops its messages')
def _(c):
    n = c.R
    key = new_contact(n, 0x74, 'Out four')
    cid = 'c:' + key.hex()
    eq(post_json(n, '/api/cancel', {'id': 'd4d4d4d4d400'})[0], 404, 'unknown')
    eq(post_json(n, '/api/retry', {'id': 'd4d4d4d4d400'})[0], 404, 'unknown, nothing to adopt')
    eq(post_json(n, '/api/send', {'id': 'd4d4d4d4d400', 'c': cid, 't': 'cancel me'})[0], 200)
    eq(post_json(n, '/api/retry', {'id': 'd4d4d4d4d400'})[0], 409, 'still going')
    eq(post_json(n, '/api/cancel', {'id': 'd4d4d4d4d400'})[0], 200)
    wait_for(lambda: [r for r in msg_lines(n, 'd4d4d4d4d400') if r['m']['err'] == 'Cancelled'], 3, 'the cancelled line')
    last = msg_lines(n, 'd4d4d4d4d400')[-1]['m']
    eq((last['st'], last['err']), ('fail', 'Cancelled'))
    eq(post_json(n, '/api/cancel', {'id': 'd4d4d4d4d400'})[0], 409, 'already over')
    ts0 = last['ts']
    time.sleep(1.1)
    eq(post_json(n, '/api/retry', {'id': 'd4d4d4d4d400'})[0], 200)
    lines = msg_lines(n, 'd4d4d4d4d400')
    nxt = lines[[i for i, l in enumerate(lines) if l['m']['err'] == 'Cancelled'][-1] + 1]['m']
    eq((nxt['st'], nxt['attempt'], nxt['err'], nxt['purged'], nxt['flood'], nxt['ack']), ('sending', 0, None, None, None, None), 'the line of the retry')
    ok(nxt['ts'] > ts0, 'a new time')
    # one the page tracked before the node did (no ob in the history): adopted with its id
    eq(post_json(n, '/api/retry', {'id': 'e5e5e5e5e500', 'c': cid, 't': 'from the old days'})[0], 200)
    adopted = msg_lines(n, 'e5e5e5e5e500')
    ok(adopted and adopted[0]['m']['ob'] == 1, 'now the node\'s: %r' % adopted[:1])
    eq(post_json(n, '/api/retry', {'id': 'e5e5e5e5e501', 'c': 'c:zz', 't': 'x'})[0], 400)
    # the page forgets the conversation: nothing more is written for its messages
    n.post('/api/history', json.dumps({'c': cid, 'del': 1}) + '\n')
    ok(not [i for i in outbox_items(n)['items'] if i['cid'] == cid], 'dropped from the outbox')
    k = len(hist(n))
    time.sleep(1)
    eq(len(hist(n)), k, 'and nothing written for them')


@test('outbox: the page cannot overwrite what the node owns; a stale compaction is refused')
def _(c):
    n = c.R
    key = new_contact(n, 0x75, 'Out five')
    cid = 'c:' + key.hex()
    post_json(n, '/api/send', {'id': 'f6f6f6f6f600', 'c': cid, 't': 'mine'})
    post_json(n, '/api/cancel', {'id': 'f6f6f6f6f600'})
    before = msg_lines(n, 'f6f6f6f6f600')
    st, r = post_json(n, '/api/history', '\n'.join(json.dumps(x) for x in [
        {'c': cid, 'm': {'id': 'f6f6f6f6f600', 'st': 'ok'}},                      # its id
        {'c': cid, 'm': {'id': 'f6f6f6f6f601', 'st': 'ok', 'ob': 1, 'd': 'o'}},   # claims to be the node's
        {'c': cid, 'm': {'id': 'f6f6f6f6f602', 'st': 'fail', 'd': 'o', 't': 'the page\'s own'}}]) + '\n')
    eq((st, r['skipped']), (200, 2))
    eq(msg_lines(n, 'f6f6f6f6f600'), before, 'unchanged')
    eq(len(msg_lines(n, 'f6f6f6f6f602')), 1)
    # a compaction the page made from the history it read, still current: the node's messages are in it
    # (the page writes it without the numbers: it holds the messages, not the file)
    body = '\n'.join(json.dumps({k: v for k, v in r.items() if k != 's'}) for r in hist(n) if r and 'm' in r).encode() + b'\n'
    seq = int(n.get('/api/history')[1]['x-history-seq'])
    eq(n.post('/api/history', body, extra='&replace=1&base=%d' % (seq - 1))[0], 409)
    eq(n.post('/api/history', body, extra='&replace=1&base=%d' % seq)[0], 200)
    ok(msg_lines(n, 'f6f6f6f6f600'), 'still there after the rewrite')
    st, r = post_json(n, '/api/history', json.dumps({'c': cid, 'm': {'id': 'f6f6f6f6f600', 'st': 'ok'}}) + '\n')
    eq(r['skipped'], 1, 'and still protected: the ids come from the file at start-up and from the rewrite')


@test('prefs: the route-tries setting, its default from the config, kept in web_prefs.json across a restart')
def _(c):
    n = mc.Node('prefs', 8099, extra_ini='web_route_tries = 5\n')
    try:
        n.start()
        eq(n.get('/api/prefs')[::2], (200, b'{"route_tries":5,"set":false}\n'), 'the config key is the default')
        for bad in (b'{"route_tries":2}', b'{"route_tries":"3"}', b'{"route_tries":-1}', b'{}', b'nope', b'{"route_tries":4.5}', b'{"route_tries":null}'):
            eq(n.post('/api/prefs', bad)[0], 400, bad)
        eq(n.get('/api/prefs')[2], b'{"route_tries":5,"set":false}\n', 'refused values change nothing')
        eq(n.post('/api/prefs', b'{"route_tries":3}')[0], 200)
        eq(n.get('/api/prefs')[2], b'{"route_tries":3,"set":true}\n')
        eq(json.load(open(os.path.join(n.fs, 'web_prefs.json'))), {'route_tries': 3}, 'in the data directory, not prefs.json')
        eq(n.post('/api/prefs', b'{"route_tries":0}', headers={'Origin': 'http://evil.example'})[0], 403)
        n.restart()
        eq(n.get('/api/prefs')[2], b'{"route_tries":3,"set":true}\n', 'kept; it wins over the config key')
        eq(n.post('/api/prefs', b'{"route_tries":0}')[0], 200)
        eq(n.get('/api/prefs')[2], b'{"route_tries":0,"set":true}\n', '0 is a value')
    finally:
        n.cleanup()
    m = mc.Node('prefs2', 8099, extra_ini='web_route_tries = 7\n')   # not one of the allowed values: 4
    try:
        m.start()
        eq(m.get('/api/prefs')[2], b'{"route_tries":4,"set":false}\n')
    finally:
        m.cleanup()


@test('yagi: with no Yagi radio configured the status says so; the mode is a setting that is kept but does nothing')
def _(c):
    n = mc.Node('yagi1', 8099)
    try:
        n.start()
        st = lambda: json.loads(n.get('/api/status')[2])
        s0 = st()
        eq([s0[k] for k in ('yagi_configured', 'yagi_ok', 'yagi_mode', 'yagi_active')], [False] * 4)
        ok('yagi_error' not in s0, 'no error text when nothing is configured')
        eq(n.post('/api/prefs', b'{"yagi_mode":true}')[::2], (200, b'{"yagi_mode":true}\n'))
        s1 = st()
        eq([s1[k] for k in ('yagi_configured', 'yagi_ok', 'yagi_mode', 'yagi_active')], [False, False, True, False], 'on, but there is nothing to act on')
        eq(json.load(open(os.path.join(n.fs, 'web_prefs.json'))), {'yagi_mode': True}, 'kept in the data directory')
        eq(n.get('/api/prefs')[2], b'{"route_tries":4,"set":false}\n', 'GET /api/prefs is what it was')
        eq(n.post('/api/prefs', b'{"route_tries":3}')[::2], (200, b'{"route_tries":3}\n'), 'a page that only knows route_tries gets the old answer')
        eq(json.load(open(os.path.join(n.fs, 'web_prefs.json'))), {'route_tries': 3, 'yagi_mode': True}, 'and does not undo the Yagi setting')
        eq(n.post('/api/prefs', b'{"route_tries":4,"yagi_mode":true}')[::2], (200, b'{"route_tries":4,"yagi_mode":true}\n'), 'both at once')
        for bad in (b'{"yagi_mode":"yes"}', b'{"yagi_mode":1}', b'{"yagi_mode":null}', b'{"yagi_mode":true,"route_tries":2}'):
            eq(n.post('/api/prefs', bad)[0], 400, bad)
        eq(st()['yagi_mode'], True, 'refused values change nothing')
        eq(mc.http(c.P.port, 'POST', '/api/prefs?key=wrong', body=b'{"yagi_mode":true}')[::2], (401, b'bad key\n'), 'the same key rule as every other setting (the instance with a password)')
        eq(json.loads(c.P.get('/api/status')[2])['yagi_mode'], False, 'and it changed nothing there')
        eq(n.post('/api/prefs', b'{"yagi_mode":false}', headers={'Origin': 'http://evil.example'})[0], 403, 'and the same origin rule')
        eq(st()['yagi_mode'], True)
        n.restart()
        eq(st()['yagi_mode'], True, 'kept across a restart')
        eq(n.post('/api/prefs', b'{"yagi_mode":false}')[0], 200)
        eq(st()['yagi_mode'], False)
        eq(json.load(open(os.path.join(n.fs, 'web_prefs.json'))), {'route_tries': 4}, 'off is the default: not written')
        n.restart()
        eq(st()['yagi_mode'], False)
    finally:
        n.cleanup()


@test('yagi: a Yagi radio that cannot start is reported, and the node runs on without it')
def _(c):
    n = mc.Node('yagi2', 8099, extra_ini='yagi_spidev = /nonexistent/spidev9.9\nyagi_nss_pin = 8\nyagi_irq_pin = 17\nyagi_busy_pin = 4\nyagi_reset_pin = 25\nyagi_tx_power = 30\n')
    try:
        n.start()
        s = json.loads(n.get('/api/status')[2])
        eq([s['yagi_configured'], s['yagi_ok'], s['yagi_mode'], s['yagi_active']], [True, False, False, False])
        ok(isinstance(s.get('yagi_error'), str) and len(s['yagi_error']) > 5, 'says why: %r' % s.get('yagi_error'))
        eq(n.post('/api/prefs', b'{"yagi_mode":true}')[0], 200)
        s = json.loads(n.get('/api/status')[2])
        eq([s['yagi_configured'], s['yagi_ok'], s['yagi_mode'], s['yagi_active']], [True, False, True, False], 'mode on, radio down: still not active')
        eq(s['radio'], False, 'and the rest of the service is up (no hub in this test)')
        ok('Yagi radio: NOT available' in n.logtext(), 'logged')
    finally:
        n.cleanup()


@test('start-up: messages the history leaves in flight are closed unless the outbox still has them')
def _(c):
    key = bytes([0x76]) * 32
    cid = 'c:' + key.hex()
    fx = tempfile.mkdtemp(prefix='fx', dir=os.environ.get('WEBTEST_TMP') or None)
    try:
        def line(s, mid, st, **extra):
            m = {'id': mid, 'd': 'o', 't': 'x ' + mid, 'ts': 1700000000, 'ob': 1, 'st': st}
            m.update(extra)
            return json.dumps({'s': s, 'c': cid, 'm': m})
        rows = [line(1, 'a0a0a0a0a000', 'sending'), line(2, 'a0a0a0a0a001', 'sent'), line(3, 'a0a0a0a0a002', 'sent'), line(4, 'a0a0a0a0a003', 'sent'),
                line(5, 'a0a0a0a0a003', 'ok'), json.dumps({'s': 6, 'c': cid, 'm': {'id': 'a0a0a0a0a004', 'd': 'o', 't': 'the page\'s', 'st': 'sent'}}),
                json.dumps({'c': cid, 'm': {'id': 'a0a0a0a0a005', 'd': 'o', 't': 'old', 'st': 'sent', 'ts': 1}})]
        open(os.path.join(fx, 'web_history.jsonl'), 'w').write('\n'.join(rows) + '\n')
        # the outbox still has the third one (in its wait) and, because its file lagged, a fourth the history says is over
        def item(mid, st, **kw):
            d = {'id': mid, 'cid': cid, 'kind': 'dm', 't': 'x ' + mid, 'ts': 1700000000, 'attempt': 0, 'st': st, 'flood': 0, 'on_route': 1, 'floods': 0,
                 'purged': False, 'late': False, 'cancelled': False, 'err': '', 'ack': 0, 'acks': [], 'trip': 0, 'allowed': 4, 'due': int(time.time() * 1000) + 600000, 'final': 0}
            d.update(kw)
            return d
        open(os.path.join(fx, 'web_outbox.json'), 'w').write(json.dumps({'v': 1, 'items': [item('a0a0a0a0a002', 'sent', wait=600000, ack=77), item('a0a0a0a0a003', 'sent', wait=600000, ack=78)]}))
        n = mc.Node('cons', 8099)
        shutil.copytree(fx, n.fs)
        try:
            n.start()
            lines = hist(n)
            closing = [r for r in lines if r and r.get('s', 0) > 6]
            eq([(r['m']['id'], r['m']['st'], r['m']['err']) for r in closing],
               [('a0a0a0a0a000', 'fail', 'Not sent: the node restarted'), ('a0a0a0a0a001', 'unknown', None)], 'what was in flight and is not in the outbox')
            eq([r['s'] for r in closing], [7, 8], 'numbered on from the history')
            eq(int(n.get('/api/history')[1]['x-history-seq']), 8)
            items = {i['id']: i for i in outbox_items(n)['items']}
            eq((items['a0a0a0a0a002']['st'], items['a0a0a0a0a002']['ack']), ('sent', 77), 'carried over, still waiting')
            eq(items['a0a0a0a0a003']['st'], 'ok', 'the history said it was delivered: the outbox agrees')
            n.restart()
            eq(len(hist(n)), len(lines), 'nothing is closed twice')
        finally:
            n.cleanup()
    finally:
        shutil.rmtree(fx, ignore_errors=True)


@test('an older page (a WebSocket that gives no revision) is named in the journal; one that does is not')
def _(c):
    n = c.N
    mc.Session(n.ws()).close()
    k = n.logtext().count('is an older one, and needs reloading')
    ok(k >= 1, 'logged')
    mc.Session(n.ws(path='/ws?rev=20')).close()
    eq(n.logtext().count('is an older one, and needs reloading'), k, 'a page that says rev=20 is current')
    mc.Session(n.ws(path='/ws?rev=19')).close()
    eq(n.logtext().count('is an older one, and needs reloading'), k + 1, 'the picture-viewing page (19) is not current')
    k += 1
    mc.Session(n.ws(path='/ws?rev=2')).close()
    eq(n.logtext().count('is an older one, and needs reloading'), k + 1, 'the revision before is not current')


@test('/api/heard: off by default here; own packets are looked up at the analyzer by hash, a trace by the hash of each hop it passed')
def _(c):
    import hashlib, threading, http.server
    d = json.loads(c.N.get('/api/heard')[2])
    eq((d['on'], d['tx'], d['lag']), (False, [], -1), 'turned off: nothing is remembered or asked')
    known, asked = {}, []

    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            asked.append((self.path, self.headers.get('User-Agent')))
            alt = self.path.startswith('/alt/')   # the second analyzer: the same observer again, and one of its own
            if alt:
                self.path = self.path[4:]
            iso = lambda t: time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime(t))
            body, st = None, 200
            if self.path == '/api/packets?limit=1':
                body = {'packets': [{'first_seen': iso(time.time() - 7)}]}
            elif self.path == '/api/packets?type=9&limit=30':
                body = {'packets': [{'hash': h} for h in known if known[h] == 'trace'] + [{'hash': 'ffffffffffffffff'}]}
            elif self.path.startswith('/api/packets/') and self.path[13:] in known:
                body = {'packet': {'observations': [
                    {'observer_name': 'Test\x01 Obs', 'observer_iata': 'NYC', 'observer_id': 'AB' * 32, 'snr': -4.84, 'rssi': -110, 'path_json': '["6079","zz"]', 'timestamp': iso(time.time())},
                    'junk'] + ([{'observer_name': 'Alt Obs', 'observer_iata': 'ALB', 'observer_id': 'CD' * 32, 'snr': 3, 'rssi': -90, 'path_json': '["6079"]', 'timestamp': iso(time.time())}] if alt else [])}}
            else:
                body, st = {'error': 'Not found'}, 404
            data = json.dumps(body).encode()
            self.send_response(st)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H)   # any free port: 8090-8099 are the nodes'
    base = 'http://127.0.0.1:%d' % srv.server_address[1]
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    n = mc.Node('obs', 8099, hub_sock=c.hub.add_port('O', os.path.join(c.sockdir, 'o.sock')), extra_ini='observer_url = %s/, %s/alt/\n' % (base, base))
    try:
        n.start()
        ok(c.hub.wait_connected('O'), 'on the fake hub')
        key = new_contact(n, 0x72, 'Heard one')
        t0 = time.time()
        eq(post_json(n, '/api/send', {'id': 'b2b2b2b2b200', 'c': 'c:' + key.hex(), 't': 'hello'})[0], 200)
        p = c.hub.wait_tx('O', ptype=2, since=t0, timeout=5)[0]['p']
        h_msg = hashlib.sha256(bytes([2]) + p['payload']).hexdigest()[:16]
        s = n.session()
        s.hello()
        s.cmd(bytes([36]) + struct.pack('<II', 0x1234, 0) + bytes([0, 0xaa, 0xbb]))
        s.close()
        p = c.hub.wait_tx('O', ptype=9, since=t0, timeout=5)[0]['p']
        h_tr = [hashlib.sha256(bytes([9, k, 0]) + p['payload']).hexdigest()[:16] for k in range(3)]
        known[h_msg] = 'msg'
        known[h_tr[1]] = 'trace'

        def heard():
            d = json.loads(n.get('/api/heard')[2])
            tx = {x['ty']: x for x in d['tx']}
            return (d, tx) if 2 in tx and 9 in tx and tx[2]['obs'] and tx[9]['obs'] else None
        d, tx = wait_for(heard, 20, 'both packets reported')
        ok(d['on'] and d['err'] == '' and 6 <= d['lag'] <= 9, 'how old the analyzer\'s newest packet is: %r' % d['lag'])
        eq(d['src'], base + ' ' + base + '/alt', 'both analyzers, the trailing slashes dropped')
        m, t = tx[2], tx[9]
        eq((m['rt'], m['n'], m['tags'], len(m['obs'])), (1, 1, [], 1))
        v, rows = m['obs'][0]
        eq(v, 0)
        eq(rows[0][:6], ['Test  Obs', 'NYC', 'ab' * 32, -4.8, -110, ['6079']], 'cleaned: control characters, key case, rounding, bad path tags')
        ok(abs(rows[0][6] - m['t']) < 30, 'unix time of the report')
        eq(sorted((r[0], r[7]) for r in rows), [('Alt Obs', 1), ('Test  Obs', 0)], 'junk rows dropped; an observer both analyzers list is counted once; each row says which analyzer it came from')
        eq((t['tags'], t['sz'], [o[0] for o in t['obs']]), (['aa', 'bb'], 1, [1]), 'the trace was reported after its first hop')
        ok(m['got'] >= 0 and 0 <= m['age'] < 60000)
        paths = [a[0] for a in asked]
        ok('/api/packets/' + h_msg in paths and '/api/packets/' + h_tr[1] in paths and '/api/packets?type=9&limit=30' in paths, 'asked: %r' % paths[:8])
        ok(not any(pth.startswith('/api/packets/') and pth[13:] in (h_tr[0], h_tr[2], 'ffffffffffffffff') for pth in paths), 'trace hashes the list does not hold are not fetched')
        eq(set(a[1] for a in asked), {'meshcore-web-companion'})
        ok(all(re.fullmatch(r'(/alt)?(/api/packets(\?limit=1|\?type=9&limit=30|/[0-9a-f]{16})|/api/observers)', pth) for pth in paths), 'nothing but hashes is sent, and the list of observers is asked for (404 here, so no town is looked up)')
    finally:
        n.cleanup()
        srv.shutdown()
        srv.server_close()


@test('quick resend of a flood: sent again, unchanged, until a repeater is heard passing it on (four sendings at most)')
def _(c):
    n = c.R
    key = new_contact(n, 0x7a, 'Flood one')
    t0 = time.time()
    eq(post_json(n, '/api/send', {'id': 'd7d7d7d7d700', 'c': 'c:' + key.hex(), 't': 'anyone?'})[0], 200)
    first = c.hub.wait_tx('R', ptype=2, since=t0, timeout=5, pred=lambda e: e['p']['payload'][:1] == b'\x7a')[0]
    eq((first['p']['route'], first['p']['path_len']), (1, 0), 'a flood')
    same = lambda e: e['raw'] == first['raw']
    got = c.hub.wait_tx('R', ptype=2, since=t0, timeout=18, count=4, pred=same)
    eq(len(got), 4, 'nobody passed it on: four sendings of the same packet')
    gaps = [b['t'] - a['t'] for a, b in zip(got, got[1:])]
    ok(all(1.0 < g < 6 for g in gaps), 'a few seconds apart: %r' % gaps)
    time.sleep(max(gaps) + 1.5)
    eq(len([e for e in c.hub.tx('R', 2, t0) if same(e)]), 4, 'and no fifth')
    ok('no repeater was heard passing a flood on after 4 sendings' in n.logtext(), 'logged')
    # heard on its way: the same packet with one repeater on its path
    key2 = new_contact(n, 0x7b, 'Flood two')
    t1 = time.time()
    eq(post_json(n, '/api/send', {'id': 'd8d8d8d8d800', 'c': 'c:' + key2.hex(), 't': 'anyone there?'})[0], 200)
    one = c.hub.wait_tx('R', ptype=2, since=t1, timeout=5, pred=lambda e: e['p']['payload'][:1] == b'\x7b')[0]
    raw = one['raw']
    eq(raw[1], 0, 'no path yet')
    c.hub.inject('R', raw[:1] + bytes([1, 0x99]) + raw[2:], delay=0.3)
    time.sleep(max(gaps) * 2 + 1)
    eq(len([e for e in c.hub.tx('R', 2, t1) if e['raw'] == raw]), 1, 'a repeater was heard passing it on: not sent again')



# ---------------------------------------------------------------- sending pictures

def picture_app(name, nonce, body=V3_BODY):
    """An MCOimg v3 picture as a channel's application data: the envelope with this sender name and a fresh nonce."""
    return mco_envelope(name, 0x13, bytes([nonce]) + body[1:])


@test('picture to a channel (POST /api/send with dt 288): input checked; sent as GROUP_DATA with the payload the service worked out; filed as a picture by the other node; a repeater\'s copy is counted and stops the resending; our own copy is not filed as received')
def _(c):
    n = c.R
    r = n.session()
    _, ri = r.hello()
    name = ri['name']
    cid = 'ch:' + PUBLIC_SECRET
    app = picture_app(name, 0x31)
    good = {'id': 'e1e1e1e1e100', 'c': cid, 'dt': 288, 'data': app.hex()}
    bad = [({**good, 'data': app.hex().upper()}, 'upper-case hex'), ({**good, 'dt': 0xFF00}, 'another data type'), ({**good, 'dt': '288'}, 'dt as a string'),
           ({k: v for k, v in good.items() if k != 'data'}, 'no data'), ({**good, 'data': ''}, 'empty data'), ({**good, 'data': app.hex()[:-1]}, 'odd hex'),
           ({**good, 'data': mco_envelope(name, 0x14, bytes.fromhex('5a4523784f50340208f90600')).hex()}, 'an MCOimg v4 envelope'),
           ({**good, 'data': mco_envelope(name, 0x13, V3_BODY + bytes(166 - 2 - len(name.encode()) - len(V3_BODY))).hex()}, '166 bytes'),
           ({**good, 'data': (bytes([2, 0xc3, 0x28, 0x13]) + V3_BODY).hex()}, 'a sender name that is not UTF-8'),
           ({**good, 'c': 'c:' + 'ab' * 32}, 'a direct conversation'), ({**good, 't': 'and a text'}, 'a text as well')]
    for body, why in bad:
        eq(post_json(n, '/api/send', body)[0], 400, why)
    eq(n.post('/api/send', json.dumps({**good, 'c': 'ch:' + 'ab' * 16}))[::2], (404, b'unknown channel\n'), 'a channel the node does not have')
    eq([i for i in outbox_items(n).get('channels', []) if i['id'] == good['id']], [], 'nothing was taken')
    ok(post_json(n, '/api/send', {**good, 'id': 'e1e1e1e1e1ff', 'data': mco_envelope(name, 0x13, V3_BODY + bytes(165 - 2 - len(name.encode()) - len(V3_BODY))).hex()})[0] == 200, '165 bytes are fine')
    post_json(n, '/api/cancel', {'id': 'e1e1e1e1e1ff'})
    time.sleep(0.5)
    t0 = time.time()
    st, res = post_json(n, '/api/send', good)
    eq(st, 200)
    ok(res['ok'] and isinstance(res.get('s'), int), 'answered with the number of its first line: %r' % res)
    eq(post_json(n, '/api/send', {**good, 'data': picture_app(name, 0x32).hex()}), (200, {'ok': True, 'dup': True}), 'the same id: not sent again')
    tx = c.hub.wait_tx('R', ptype=6, since=t0, timeout=8, pred=lambda e: True)
    ok(tx, 'a GROUP_DATA packet on air')
    pkt = tx[0]
    eq((pkt['p']['route'], pkt['p']['path_len']), (1, 0), 'a flood, no path yet')
    items = wait_for(lambda: [i for i in outbox_items(n).get('channels', []) if i['id'] == good['id'] and i['sends'] == 1], 8, 'the outbox says it went out once')
    eq(items[0]['payload'], pkt['p']['payload'].hex(), 'the payload the service worked out is the one the node made (channel hash, MAC, cipher text)')
    lines = msg_lines(n, good['id'])
    m = lines[-1]['m']
    eq((lines[-1]['c'], m['d'], m['t'], m['dt'], m['data'], m['st'], m['sends'], m['ob']), (cid, 'o', '', 288, app.hex(), 'chsent', 1, 1), 'the outgoing line')
    # the other node receives it and files it as a picture (phase 1)
    got = wait_for(lambda: data_lines(c.S, app), 8, 'the picture in the other node\'s history')
    eq((got[0]['c'], got[0]['m']['d'], got[0]['m']['from'], got[0]['m']['dt']), (cid, 'i', name, 288))
    # a repeater passes it on: R hears the copy
    c.hub.inject('R', mc.add_hops(pkt['raw'], [b'\x99']), delay=0.2)
    f = r.wait_push(0xF2, 5, lambda f: good['id'].encode() in f and b'"rep":1' in f)
    ok(f is not None, 'a line with one repeater heard, pushed to the open page')
    rec = json.loads(f[1:])['m']
    eq((rec['st'], rec['rep'], rec['sends'], rec['dt'], rec['data']), ('chsent', 1, 1, 288, app.hex()))
    time.sleep(16)
    eq(len([e for e in c.hub.tx('R', 6, t0) if e['raw'] == pkt['raw']]), 1, 'heard: not sent again')
    eq([l for l in data_lines(c.R, app) if l['m']['d'] == 'i'], [], 'the repeater\'s copy of our own picture is not filed as received')
    eq(msg_lines(n, good['id'])[-1]['m']['rep'], 1)
    r.close()


@test('picture to a channel across a restart: still listened for; a repeater\'s copy heard just after the restart is counted (no resend) and, though the node no longer knows the packet, not filed as received')
def _(c):
    n = c.R
    r = n.session()
    _, ri = r.hello()
    r.close()
    name = ri['name']
    cid = 'ch:' + PUBLIC_SECRET
    app = picture_app(name, 0x41)
    old = c.hub.route
    c.hub.route = c.hub.drop_all   # nobody hears it, so it would be resent
    try:
        t0 = time.time()
        eq(post_json(n, '/api/send', {'id': 'e2e2e2e2e200', 'c': cid, 'dt': 288, 'data': app.hex()})[0], 200)
        pkt = c.hub.wait_tx('R', ptype=6, since=t0, timeout=8)
        ok(pkt, 'on air')
        wait_for(lambda: [i for i in outbox_items(n).get('channels', []) if i['id'] == 'e2e2e2e2e200' and i['sends'] == 1], 8, 'the first sending is done')
        time.sleep(1.5)   # the outbox file is written at most once a second
        n.restart()
        ok(c.hub.wait_connected('R', 15), 'R is back on the hub')
        items = [i for i in outbox_items(n).get('channels', []) if i['id'] == 'e2e2e2e2e200']
        eq([(i['st'], i['sends']) for i in items], [('listen', 1)], 'still listening, with what remained of the 15 s')
        # a repeater's copy, before the outbox sends it again: the restarted node has no record of the packet and hands the
        # datagram up like any other; the service must know it for its own
        c.hub.inject('R', mc.add_hops(pkt[0]['raw'], [b'\x77']), delay=0.2)
        line = wait_for(lambda: [l for l in msg_lines(n, 'e2e2e2e2e200') if l['m'].get('rep') == 1], 8, 'the repeater counted')
        eq((line[-1]['m']['st'], line[-1]['m']['sends'], line[-1]['m']['dt'], line[-1]['m']['data']), ('chsent', 1, 288, app.hex()))
        time.sleep(16)
        eq(len(c.hub.tx('R', 6, t0)), 1, 'heard: not sent again after the restart')
        eq([l for l in data_lines(n, app) if l['m']['d'] == 'i'], [], 'our own picture, heard back after the restart, is not filed as received')
    finally:
        c.hub.route = old


if __name__ == '__main__':
    sys.exit(run('service', setup, teardown))
