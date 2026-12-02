#!/usr/bin/env python3
"""Behavioural contract for message delivery, black box.

Two real companion nodes (A under test, B the far end) share a fake radio hub. Delivery is asked of
an adapter attached to A (the web page, or plain HTTP with no page at all). What counts is observable:
what A transmits (hub log), what ends up in A's history (via the adapter's HistoryView), the route A's
node stores, and what B receives.

  test_contract.py [--adapter page|service] [name-filter ...]

Everything is done by the service in real time (a flood try waits 20 s, a channel message listens 15 s per
sending); the page adapter only hands over and reads. The service adapter also runs the scenarios only a
page-less client can (needs='service').
"""
import os, shutil, struct, sys, tempfile, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'lib'))
sys.path.insert(0, HERE)
import mc, fakehub, adapters
from runner import test, eq, ok, wait_for, run, Fail

ADAPTER = 'page'
if '--adapter' in sys.argv:
    i = sys.argv.index('--adapter'); ADAPTER = sys.argv[i + 1]; del sys.argv[i:i + 2]
TXT, ACK, GRP_TXT, GRP_DATA, PATH = 2, 3, 5, 6, 8
# two nodes on these ports: the service run uses its own pair so both can run at the same time
PORT_A, PORT_B = (8097, 8098) if ADAPTER == 'service' else (8095, 8096)


def page_time(real_secs):
    """How long to wait for something that takes real_secs (the service has no time-scale switch)."""
    return real_secs + 2



def tries(tx):
    """Sendings grouped into tries: a routed try whose first repeater is not heard passing it on is sent
    again unchanged by the node (the quick resend), so identical packets in a row are one try."""
    out = []
    for e in tx:
        if out and out[-1][0] == e['raw']:
            out[-1][2] += 1
        else:
            out.append([e['raw'], (e['p']['route'], e['p']['path_len']), 1])
    return [(k, n) for _, k, n in out]


DIRECT = [(2, 1)]


def kinds(tx):
    """The tries, without how often each was sent."""
    return [k for k, _ in tries(tx)]


class Peer:
    """Node B, driven over its own WebSocket (it has no page)."""
    def __init__(self, node):
        self.node = node
        self.s = node.session()
        _, self.info = self.s.hello()
        self.key = self.info['pubkey']

    def add(self, key, name, path_len=0xFF, path=b''):
        eq(self.s.cmd(mc.add_contact_frame(key, name, path_len=path_len, path=path)), bytes([0]), 'B: ADD_CONTACT')

    def dm(self, key, text, ts=None, attempt=0):
        f = self.s.cmd(mc.send_txt_frame(key, text, ts=ts, attempt=attempt))
        return mc.parse_sent(f)

    def chan(self, idx, text):
        eq(self.s.cmd(mc.send_chan_frame(idx, text)), bytes([0]), 'B: channel send')

    def messages(self):
        """What B has received. B is a node like A: its own service fetches its messages and files them into its
        history, so this reads B's history (after a short settle: the message may have been acknowledged a moment
        before B's service got to filing it)."""
        def read():
            out = []
            convs = mc.parse_history(self.node.get('/api/history')[2].decode())[0]
            for cid, msgs in convs.items():
                for m in msgs.values():
                    if m.get('d') != 'i':
                        continue
                    if cid.startswith('c:'):
                        out.append({'kind': 'dm', 'from': bytes.fromhex(cid[2:14]), 'ts': m['ts'], 'text': m['t']})
                    elif cid.startswith('ch:'):
                        out.append({'kind': 'chan', 'ts': m['ts'], 'text': (m['from'] + ': ' if m.get('from') else '') + m['t']})
            return sorted(out, key=lambda x: x['ts'])
        time.sleep(0.8)
        last = read()
        for _ in range(3):
            time.sleep(0.5)
            now = read()
            if now == last:
                break
            last = now
        return last

    def close(self):
        self.s.close()


class World:
    def __init__(self):
        self.hub = fakehub.FakeHub()
        self.sockdir = tempfile.mkdtemp(prefix='h', dir=os.environ.get('WEBTEST_TMP') or None)
        self.A = mc.Node('A', PORT_A, hub_sock=self.hub.add_port('A', os.path.join(self.sockdir, 'a.sock'))).start()
        self.B = mc.Node('B', PORT_B, hub_sock=self.hub.add_port('B', os.path.join(self.sockdir, 'b.sock'))).start()
        ok(self.hub.wait_connected('A') and self.hub.wait_connected('B'), 'both nodes on the hub')
        s = self.A.session()
        _, ai = s.hello()
        self.a_key = ai['pubkey']
        self.a_name = ai['name']
        self.peer = Peer(self.B)
        self.b_key, self.b_hex, self.b_name = self.peer.key, self.peer.key.hex(), self.peer.info['name']
        self.peer.add(self.a_key, 'Ay')
        eq(s.cmd(mc.add_contact_frame(self.b_key, 'Bee')), bytes([0]), 'A: ADD_CONTACT B')
        self._a_setup = s
        self.client = None

    def a_cmd(self, frame):
        return self._a_setup.cmd(frame)

    def attach(self, route_tries=None):
        self._a_setup.close()
        time.sleep(0.2)
        self.client = adapters.ADAPTERS[ADAPTER](self.A)
        self.client.set_route_tries(route_tries)
        self.client.start()
        return self.client

    def a_tx(self, ptype=None, since=0):
        return self.hub.tx('A', ptype, since)

    def close(self):
        if self.client:
            self.client.stop()
        try:
            self.peer.close()
        except Exception:
            pass
        self.A.cleanup()
        self.B.cleanup()
        self.hub.close()
        shutil.rmtree(self.sockdir, ignore_errors=True)


def scenario(name, slow=False, needs='dm'):
    def deco(fn):
        if needs not in adapters.ADAPTERS[ADAPTER].SUPPORTS:
            return fn   # not something this adapter does (yet): not run
        def wrapped():
            w = World()
            try:
                fn(w)
            finally:
                w.close()
        return test(name, slow)(wrapped)
    return deco


def relay(tags):
    """Every flood packet reaches the other node through these repeaters (tags appended); direct ones as they are."""
    def route(hub, src, raw):
        p = mc.packet_info(raw)
        pkt = mc.add_hops(raw, tags) if p['flood'] else raw
        return [(dst, pkt, 0) for dst in hub.ports if dst != src]
    return route


def until_final(cl, conv, text, timeout=60):
    return wait_for(lambda: (lambda o: o if o and o['state'] in ('delivered', 'failed') else None)(cl.outgoing(conv, text)), timeout, 'final state of %r' % text, step=0.3)


# ---------------------------------------------------------------- direct messages

@scenario('DM, no stored route: one flood, B gets it, acknowledged, A learns the route back')
def _(w):
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'hello B')
    out = until_final(cl, conv, 'hello B', page_time(30))
    eq((out['state'], out['late'], out['route_dropped']), ('delivered', False, False))
    tx = w.a_tx(TXT, t0)
    eq([(e['p']['route'], e['p']['path_len']) for e in tx], [(1, 0)], 'one flood text packet from A')
    got = w.peer.messages()
    eq([(m['kind'], m['text'], m['from']) for m in got], [('dm', 'hello B', w.a_key[:6])], 'B received it once')
    eq(cl.contact_route(w.b_hex), '', 'A now reaches B directly (0 hops), learned from the returned path')


@scenario('DM along a broken stored route (default setting): 4 direct tries, route dropped, flood delivers')
def _(w):
    eq(w.a_cmd(mc.add_contact_frame(w.b_key, 'Bee', path_len=1, path=b'\x99')), bytes([0]))
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'via a dead repeater')
    out = until_final(cl, conv, 'via a dead repeater', page_time(120))
    eq((out['state'], out['route_dropped']), ('delivered', True))
    eq(kinds(w.a_tx(TXT, t0)), DIRECT * 4 + [(1, 0)], '4 direct tries via 99 (each sent again until the next try, 99 never being heard), then a flood')
    eq([m['text'] for m in w.peer.messages()], ['via a dead repeater'], 'B got the flood only')
    eq(cl.contact_route(w.b_hex), '', 'fresh route learned from the reply')


@scenario('DM along a broken stored route, fallback off (0): 3 direct tries, failed, route kept')
def _(w):
    eq(w.a_cmd(mc.add_contact_frame(w.b_key, 'Bee', path_len=1, path=b'\x99')), bytes([0]))
    cl = w.attach(route_tries=0)
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'no fallback')
    out = until_final(cl, conv, 'no fallback', page_time(120))
    eq((out['state'], out['route_dropped']), ('failed', False))
    eq(kinds(w.a_tx(TXT, t0)), DIRECT * 3)
    eq(cl.contact_route(w.b_hex), '99', 'route kept')


@scenario('DM to a peer that never answers, stored route: 4 direct + 2 floods, failed, route removed')
def _(w):
    eq(w.a_cmd(mc.add_contact_frame(w.b_key, 'Bee', path_len=1, path=b'\x99')), bytes([0]))
    w.hub.route = w.hub.drop_all
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'into the void')
    out = until_final(cl, conv, 'into the void', page_time(150))
    eq((out['state'], out['route_dropped']), ('failed', True))
    eq(kinds(w.a_tx(TXT, t0)), DIRECT * 4 + [(1, 0)] * 2)
    ok(all(2 <= n <= 5 for k, n in tries(w.a_tx(TXT, t0)) if k == (2, 1)) and [n for k, n in tries(w.a_tx(TXT, t0)) if k == (1, 0)] == [4, 4], 'each try sent again, unchanged: a routed one until the next try, a flood four times: %r' % tries(w.a_tx(TXT, t0)))
    eq(cl.contact_route(w.b_hex), None, 'route removed')


@scenario('DM to a peer that never answers, no route: 3 floods, failed')
def _(w):
    w.hub.route = w.hub.drop_all
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'nobody home')
    out = until_final(cl, conv, 'nobody home', page_time(150))
    eq(out['state'], 'failed')
    eq(tries(w.a_tx(TXT, t0)), [((1, 0), 4)] * 3, 'three tries, each sent four times as nobody passes it on')


@scenario("late acknowledgement: B's answer to try 1 arrives after try 2 went out -> delivered (late), no try 3")
def _(w):
    held = []
    tries = []
    def route(src, raw):
        p = mc.packet_info(raw)
        if src == 'A':
            if p['type'] == TXT:
                if raw not in tries: tries.append(raw)   # a try is sent several times while nobody is heard passing it on
                if len(tries) == 2 and held:
                    w.hub.inject('A', held[0], delay=0.2)   # release B's first answer only now
            return [('B', raw, 0)]
        if p['type'] in (ACK, PATH):   # B's answers: hold the first, lose the rest
            held.append(raw)
            return []
        return [('A', raw, 0)]
    w.hub.route = route
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'slow answer')
    out = until_final(cl, conv, 'slow answer', page_time(120))
    time.sleep(page_time(25))
    eq((out['state'], out['late']), ('delivered', True))
    eq(kinds(w.a_tx(TXT, t0)), [(1, 0)] * 2, 'two tries, nothing after the late confirmation')


# ---- what only the service can do: no page is open

@scenario('no page: handed over, the page connection is dropped at once, the message is still retried to completion', needs='service')
def _(w):
    eq(w.a_cmd(mc.add_contact_frame(w.b_key, 'Bee', path_len=0, path=b'')), bytes([0]))   # B is believed to be in direct range
    seen = []
    def route(src, raw):
        p = mc.packet_info(raw)
        if src == 'A' and p['type'] == TXT:
            seen.append(raw)
            if len(seen) == 1:
                return []   # the first try is lost: B never hears it
        return [(dst, raw, 0) for dst in w.hub.ports if dst != src]
    w.hub.route = route
    page = w.A.session()   # a page that connects, hands the message over and is gone before anything happens
    page.hello()
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'sent from a closing tab')
    page.close()
    out = until_final(cl, conv, 'sent from a closing tab', 60)
    eq(out['state'], 'delivered')
    tx = w.a_tx(TXT, t0)
    eq([(e['p']['route'], e['p']['path_len']) for e in tx], [(2, 0), (2, 0)], 'the second try went out with nobody watching')
    eq([m['text'] for m in w.peer.messages()], ['sent from a closing tab'], 'B got it once')
    msgs = [m for m in w.A.get('/api/history')[2].decode().splitlines() if 'sent from a closing tab' in m]
    ok(len(msgs) >= 3, 'the service wrote sending, sent, sending, sent, ok to the history: %d lines' % len(msgs))
    ok(all(l.startswith('{"s":') for l in msgs), 'numbered by the service')


@scenario('no page: the service restarts in the middle of a wait and carries on from where it was', needs='service')
def _(w):
    drops, lost = [], []
    def route(src, raw):
        p = mc.packet_info(raw)
        if src == 'A' and p['type'] == TXT and (not drops or raw == lost[0]):
            drops.append(time.time())
            lost.append(raw)
            return []   # the first flood is lost, however often it is sent
        return [(dst, raw, 0) for dst in w.hub.ports if dst != src]
    w.hub.route = route
    time.sleep(6)   # the node saves its contact list a few seconds after it changed
    cl = w.attach()
    conv = cl.send_direct(w.b_hex, 'across a restart')
    wait_for(lambda: [i for i in cl.outbox()['items'] if i['st'] == 'sent'], 10, 'the first try is out')
    wait_for(lambda: drops, 5, 'the first flood on air')
    sent_at = drops[0]
    time.sleep(3)
    w.A.restart()
    ok(w.hub.wait_connected('A', 15), 'node A is back on the hub')
    items = cl.outbox()['items']
    eq([(i['st'], i['attempt']) for i in items], [('sent', 0)], 'the message is still in its wait, as before')
    left = items[0]['due_in_ms'] / 1000
    ok(0 < left < 20, 'with what remained of the wait (%.1f s)' % left)
    out = until_final(cl, conv, 'across a restart', 60)
    eq(out['state'], 'delivered')
    tx = w.a_tx(TXT, sent_at - 1)
    eq(kinds(tx), [(1, 0)] * 2, 'two floods: the one that was lost (sent again while nobody passed it on) and the one after the restart')
    second = next(e for e in tx if e['raw'] != tx[0]['raw'])
    gap = second['t'] - tx[0]['t'] if 't' in tx[0] else None
    if gap is not None:
        ok(18 < gap < 30, 'the second try came after the rest of the 20 s wait (%.1f s)' % gap)
    eq(len(w.peer.messages()), 1, 'B got it once')
    hist = w.A.get('/api/history')[2].decode()
    ok('node restarted' not in hist, 'not closed as lost: the outbox file carried it over')


@scenario('no page: an acknowledgement that comes after the message was given up turns it into delivered (late), recorded in the history', needs='service')
def _(w):
    eq(w.a_cmd(mc.add_contact_frame(w.b_key, 'Bee', path_len=0, path=b'')), bytes([0]))   # B is believed to be in direct range
    tries = []
    def route(src, raw):
        p = mc.packet_info(raw)
        if src == 'A' and p['type'] == TXT:
            tries.append(raw)
            return []   # nothing gets through
        return [(dst, raw, 0) for dst in w.hub.ports if dst != src]
    w.hub.route = route
    cl = w.attach(route_tries=0)
    t0 = time.time()
    conv = cl.send_direct(w.b_hex, 'answered too late')
    out = until_final(cl, conv, 'answered too late', 60)
    eq((out['state'], out['late']), ('failed', False))
    eq(len(tries), 3, 'three tries along the route, as the setting says')
    w.hub.inject('B', tries[-1])   # B hears the last try now, long after A gave up; its answer goes back to A
    out = wait_for(lambda: (lambda o: o if o and o['state'] == 'delivered' else None)(cl.outgoing(conv, 'answered too late')), 20, 'delivered late', step=0.3)
    eq(out['late'], True, 'marked late: it was not the answer to a try that was still waiting')
    hist = w.A.get('/api/history')[2].decode()
    last = [l for l in hist.splitlines() if 'answered too late' in l][-1]
    ok('"st":"ok"' in last, 'the last line says ok: %s' % last)
    eq(len([e for e in w.a_tx(TXT, t0)]), 3, 'and nothing was sent again')


@scenario('incoming DM through two repeaters, sent twice by B: filed once, route to B learned in reverse', needs='incoming')
def _(w):
    w.hub.route = lambda src, raw: relay([b'\x11', b'\x22'])(w.hub, src, raw)
    cl = w.attach()
    ts = int(time.time())
    w.peer.dm(w.a_key, 'twice over', ts=ts, attempt=0)
    time.sleep(1.5)
    w.peer.dm(w.a_key, 'twice over', ts=ts, attempt=1)   # B retrying: same time and text
    conv = adapters.HistoryView.conv_contact(w.b_hex)
    got = wait_for(lambda: cl.incoming(conv), 10, 'incoming message')
    time.sleep(2)
    got = cl.incoming(conv)
    eq([(m['text'], m['ts'], m['hops'], m['path']) for m in got], [('twice over', ts, 2, '1122')], 'one entry, with its path')
    eq(cl.contact_route(w.b_hex), '2211', 'route to B = the path reversed')


@scenario('incoming DM while a route is stored: filed, route left alone', needs='incoming')
def _(w):
    eq(w.a_cmd(mc.add_contact_frame(w.b_key, 'Bee', path_len=1, path=b'\x77')), bytes([0]))
    w.hub.route = lambda src, raw: relay([b'\x11'])(w.hub, src, raw)
    cl = w.attach()
    w.peer.dm(w.a_key, 'keep your route')
    conv = adapters.HistoryView.conv_contact(w.b_hex)
    wait_for(lambda: cl.incoming(conv), 10, 'incoming message')
    time.sleep(1.5)
    eq(cl.contact_route(w.b_hex), '77')


@scenario('incoming DM with no client attached: filed in the history at once with its path, a copy is not filed again, the route is learned, nothing is spooled', needs='incoming')
def _(w):
    w.hub.route = lambda src, raw: relay([b'\x44'])(w.hub, src, raw)
    w._a_setup.close()
    time.sleep(0.3)
    cl = adapters.ADAPTERS[ADAPTER](w.A)   # only to read the history: nothing is attached to A
    ts = int(time.time())
    w.peer.dm(w.a_key, 'while you were away', ts=ts, attempt=0)
    conv = adapters.HistoryView.conv_contact(w.b_hex)
    got = wait_for(lambda: cl.incoming(conv), 10, 'filed into the history with nobody there')
    eq([(m['text'], m['ts'], m['hops'], m['path']) for m in got], [('while you were away', ts, 1, '44')])
    time.sleep(1.5)
    w.peer.dm(w.a_key, 'while you were away', ts=ts, attempt=1)   # B retrying: the same message
    time.sleep(2.5)
    eq(len(cl.incoming(conv)), 1, 'a copy is not filed again')
    s = w.A.session()
    s.hello()
    eq(s.contact(w.b_key)['route'], '44', 'route to B learned from a message that came while no client was there')
    s.close()
    eq(w.A.get('/api/inbox')[2], b'', 'nothing spooled')
    ok(not os.path.exists(os.path.join(w.A.fs, 'web_inbox')))


@scenario('incoming DM, one of several that arrive together: each filed once, in the right conversation', needs='incoming')
def _(w):
    w.hub.route = lambda src, raw: relay([b'\x45'])(w.hub, src, raw)
    cl = w.attach()
    t0 = int(time.time())
    for i in range(5):
        w.peer.dm(w.a_key, 'burst %d' % i, ts=t0 + i)
    conv = adapters.HistoryView.conv_contact(w.b_hex)
    got = wait_for(lambda: (lambda g: g if len(g) >= 5 else None)(cl.incoming(conv)), 15, 'five messages')
    time.sleep(1.5)
    eq(sorted(m['text'] for m in cl.incoming(conv)), ['burst %d' % i for i in range(5)])


@scenario('a web_inbox left by the earlier build is imported when the service starts, with its path, and removed; the route is learned from it', needs='service')
def _(w):
    time.sleep(6)   # the node saves its contact list a few seconds after it changed
    w._a_setup.close()
    time.sleep(0.3)
    w.A.stop()
    frame = bytes([16, 8, 0, 0]) + w.b_key[:6] + bytes([0x01, 0]) + struct.pack('<I', 1700000500) + b'left in the spool'
    recs = [bytes([0xF0, 0x01, 0x66]), frame]
    open(os.path.join(w.A.fs, 'web_inbox'), 'wb').write(b''.join(struct.pack('<H', len(x)) + x for x in recs))
    w.A.start()
    ok(w.hub.wait_connected('A', 15), 'node A is back on the hub')
    cl = adapters.ADAPTERS[ADAPTER](w.A)
    conv = adapters.HistoryView.conv_contact(w.b_hex)
    got = wait_for(lambda: cl.incoming(conv), 15, 'the spool in the history')
    eq([(m['text'], m['ts'], m['hops'], m['path']) for m in got], [('left in the spool', 1700000500, 1, '66')])
    ok(not os.path.exists(os.path.join(w.A.fs, 'web_inbox')), 'the file is removed')
    s = w.A.session()
    s.hello()
    eq(s.contact(w.b_key)['route'], '66', 'route learned from it')
    s.close()
    w.A.restart()
    ok(w.hub.wait_connected('A', 15), 'node A is back on the hub again')
    time.sleep(2)
    eq(len(cl.incoming(conv)), 1, 'not imported twice')


# ---------------------------------------------------------------- channels

@scenario('channel message nobody relays: sent 3 times, identical on air, marked quiet', needs='channel')
def _(w):
    w.hub.route = w.hub.drop_all
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_channel('Public', 'anyone there?')
    out = wait_for(lambda: (lambda o: o if o and o['quiet'] else None)(cl.outgoing(conv, 'anyone there?')), page_time(60), 'marked quiet', step=0.3)
    time.sleep(page_time(16))
    eq((out['state'], out['sends'], out['relays'], out['quiet']), ('sent', 3, 0, True))
    tx = w.a_tx(GRP_TXT, t0)
    eq(len(tx), 3, 'no fourth sending')
    eq(len(set(e['raw'] for e in tx)), 1, 'byte for byte the same packet')


@scenario('channel message a repeater passes on: sent once, one relay counted, B receives it', needs='channel')
def _(w):
    def route(src, raw):
        p = mc.packet_info(raw)
        out = [(dst, mc.add_hops(raw, [b'\x5a']) if p['flood'] else raw, 0) for dst in w.hub.ports if dst != src]
        if src == 'A' and p['type'] == GRP_TXT:
            out.append(('A', mc.add_hops(raw, [b'\x5a']), 0.3))   # A overhears the repeater's copy
        return out
    w.hub.route = route
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_channel('Public', 'relay me')
    time.sleep(page_time(16))
    out = cl.outgoing(conv, 'relay me')
    eq((out['state'], out['sends'], out['relays'], out['quiet']), ('sent', 1, 1, False))
    eq(len(w.a_tx(GRP_TXT, t0)), 1)
    eq([(m['kind'], m['text']) for m in w.peer.messages()], [('chan', w.a_name + ': relay me')])


@scenario('channel message: only a copy that is the very same packet counts (not the co-hosted repeater, not another message)', needs='channel')
def _(w):
    seen = []
    def route(src, raw):
        p = mc.packet_info(raw)
        if src == 'A' and p['type'] == GRP_TXT:
            seen.append(raw)
            # the repeater on A's machine passes everything on at once: that must not count
            w.hub.inject('A', mc.add_hops(raw, [b'\x5a']), loopback=True, delay=0.2)
            # a copy of a different channel message, with the same hash byte
            other = bytearray(raw)
            other[-1] ^= 0xFF
            w.hub.inject('A', mc.add_hops(bytes(other), [b'\x6b']), delay=0.3)
        return []
    w.hub.route = route
    cl = w.attach()
    conv = cl.send_channel('Public', 'only mine counts')
    out = wait_for(lambda: (lambda o: o if o and o['quiet'] else None)(cl.outgoing(conv, 'only mine counts')), page_time(60), 'marked quiet', step=0.3)
    eq((out['sends'], out['relays']), (3, 0), 'neither the local copy nor the other packet was taken for a relay')
    eq(len(seen), 3)


@scenario('two channel messages sent a couple of seconds apart: each is tracked by its own packet (the first is resent and quiet, the second is relayed once)', needs='channel')
def _(w):
    firsts = []
    def route(src, raw):
        p = mc.packet_info(raw)
        out = [(dst, raw, 0) for dst in w.hub.ports if dst != src]
        if src == 'A' and p['type'] == GRP_TXT:
            if not firsts:
                firsts.append(p['payload'])
            elif p['payload'] != firsts[0]:
                out.append(('A', mc.add_hops(raw, [b'\x5a']), 0.3))   # only the second message is passed on
        return out
    w.hub.route = route
    cl = w.attach()
    t0 = time.time()
    c1 = cl.send_channel('Public', 'first of two')
    time.sleep(2)
    c2 = cl.send_channel('Public', 'second of two')
    first = wait_for(lambda: (lambda o: o if o and o['quiet'] else None)(cl.outgoing(c1, 'first of two')), page_time(80), 'the first marked quiet', step=0.3)
    second = cl.outgoing(c2, 'second of two')
    eq((first['state'], first['sends'], first['relays'], first['quiet']), ('sent', 3, 0, True), 'the first: three sendings, nobody heard')
    eq((second['state'], second['sends'], second['relays'], second['quiet']), ('sent', 1, 1, False), 'the second: sent once, one repeater heard (the page had one watch for both)')
    tx = w.a_tx(GRP_TXT, t0)
    eq(len(tx), 4, '3 + 1 packets on air')
    eq(len(set(e['raw'] for e in tx)), 2, 'two different packets')


@scenario('channel picture (MCOimg, GROUP_DATA 0x0120) a repeater passes on: sent once, one relay counted, the packet is the one the service worked out, B files it as the same picture from A', needs='picture')
def _(w):
    def route(src, raw):
        p = mc.packet_info(raw)
        out = [(dst, mc.add_hops(raw, [b'\x5a']) if p['flood'] else raw, 0) for dst in w.hub.ports if dst != src]
        if src == 'A' and p['type'] == GRP_DATA:
            out.append(('A', mc.add_hops(raw, [b'\x5a']), 0.3))   # A overhears the repeater's copy
        return out
    w.hub.route = route
    cl = w.attach()
    t0 = time.time()
    conv, data = cl.send_channel_picture('Public')
    first = w.hub.wait_tx('A', ptype=GRP_DATA, since=t0, timeout=10)
    ok(first, 'a GROUP_DATA packet on air')
    if hasattr(cl, 'outbox'):
        item = wait_for(lambda: [i for i in cl.outbox().get('channels', []) if i['payload']], 10, 'the picture in the outbox')[0]
        eq(item['payload'], first[0]['p']['payload'].hex(), 'the payload the service worked out is the one the node made')
    time.sleep(page_time(16))
    out = cl.history.outgoing_data(conv, data)
    eq((out['state'], out['sends'], out['relays'], out['quiet'], out['text']), ('sent', 1, 1, False, ''))
    eq(len(w.a_tx(GRP_DATA, t0)), 1, 'sent once')
    b_hist = adapters.HistoryView(w.B)
    got = [m for m in b_hist.incoming(conv) if m['dt'] == 288]
    eq([(m['from'], m['data'], m['hops'], m['path']) for m in got], [(w.a_name, data, 1, '5a')], 'B filed it once, from A, the same bytes')
    eq([m for m in cl.incoming(conv) if m['dt'] == 288 and m['data'] == data], [], 'A did not file its own picture as received')


@scenario('incoming channel message: filed under the channel with its sender name and path', needs='incoming')
def _(w):
    w.hub.route = lambda src, raw: relay([b'\x66'])(w.hub, src, raw)
    cl = w.attach()
    w.peer.chan(0, 'hello channel')
    secret = cl.channel_secret('Public')
    conv = adapters.HistoryView.conv_channel(secret)
    got = wait_for(lambda: [m for m in cl.incoming(conv) if m['text'] == 'hello channel'], 10, 'channel message')
    eq([(m['from'], m['text'], m['hops'], m['path']) for m in got], [(w.b_name, 'hello channel', 1, '66')])


@scenario('no page: a channel message is handed over, the page connection is dropped at once, it is sent three times with nobody watching, and the packet is the one the service worked out', needs='service')
def _(w):
    w.hub.route = w.hub.drop_all
    page = w.A.session()   # a page that connects, hands the message over and is gone before anything happens
    page.hello()
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_channel('Public', 'resent with nobody there')
    page.close()
    item = wait_for(lambda: [i for i in cl.outbox().get('channels', []) if i['payload']], 10, 'the message in the outbox')[0]
    first = w.hub.wait_tx('A', ptype=GRP_TXT, since=t0, timeout=10)
    ok(first, 'on air')
    eq(item['payload'], first[0]['p']['payload'].hex(), 'the payload the service worked out is the one the node made (same channel hash, MAC and cipher text)')
    out = wait_for(lambda: (lambda o: o if o and o['quiet'] else None)(cl.outgoing(conv, 'resent with nobody there')), 80, 'marked quiet', step=0.3)
    eq((out['state'], out['sends'], out['relays']), ('sent', 3, 0))
    tx = w.a_tx(GRP_TXT, t0)
    eq(len(tx), 3, 'sent three times')
    eq(len(set(e['raw'] for e in tx)), 1, 'the same packet each time')
    gaps = [tx[i + 1]['t'] - tx[i]['t'] for i in range(2)] if all('t' in e for e in tx) else []
    for g in gaps:
        ok(14 < g < 18, 'about 15 s between sendings (%.1f s)' % g)
    eq(cl.outbox().get('channels'), [], 'nothing left in the outbox')


@scenario('no page: the service restarts while a channel message is being listened for: it carries on and does not send more than three times', needs='service')
def _(w):
    w.hub.route = w.hub.drop_all
    time.sleep(6)   # the node saves its contact list a few seconds after it changed
    cl = w.attach()
    t0 = time.time()
    conv = cl.send_channel('Public', 'across a restart')
    w.hub.wait_tx('A', ptype=GRP_TXT, since=t0, timeout=10)
    wait_for(lambda: [i for i in cl.outbox().get('channels', []) if i['sends'] == 1], 10, 'the first sending is done')
    time.sleep(2)
    w.A.restart()
    ok(w.hub.wait_connected('A', 15), 'node A is back on the hub')
    items = cl.outbox().get('channels', [])
    eq([(i['st'], i['sends']) for i in items], [('listen', 1)], 'still listening, with what remained of the 15 s')
    out = wait_for(lambda: (lambda o: o if o and o['quiet'] else None)(cl.outgoing(conv, 'across a restart')), 60, 'marked quiet', step=0.3)
    eq((out['sends'], out['relays']), (3, 0))
    eq(len(w.a_tx(GRP_TXT, t0)), 3, 'three sendings in all, across the restart')
    eq(len(set(e['raw'] for e in w.a_tx(GRP_TXT, t0))), 1, 'the same packet')


if __name__ == '__main__':
    sys.exit(run('contract[%s]' % ADAPTER))
