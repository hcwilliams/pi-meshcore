"""Adapters between the black-box delivery scenarios and whatever implements message delivery.

Delivery of direct messages (tries, ack matching, route fallback), the resending of channel messages,
filing of received messages and route learning are all done by the service (WebOutbox, WebChannelOutbox,
WebIncoming). ServiceAdapter hands messages to it over HTTP with no page open at all; PageAdapter does
it through the real page, which only hands over and displays. Each adapter lists what it can do in SUPPORTS.

The scenarios only use:
  start() / stop()                     a client is attached to node A / no client at all
  send_direct(contact_hex, text)       ask for a direct message to be delivered
  send_channel(channel_name, text)     ask for a channel message to be sent
  send_channel_picture(channel_name)   ask for a small MCOimg picture to be sent in a channel -> (conv, application data hex)
  channel_secret(channel_name)         the channel's secret as 32 hex digits (its conversation is ch:<that>)
  set_route_tries(n)                   the "tries along a stored route" setting (None = default)
  contact_route(contact_hex)           node A's stored route to a contact: None = none (flood), '' = direct, else tag hex
  outgoing(...) / incoming(...)        the delivery record, normalised (see HistoryView)
and observe the air through the fake hub.
"""
import json, os, subprocess, sys, threading, time, queue
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import mc


class HistoryView:
    """Reads /api/history and normalises the page's record format.

    Outgoing message -> {'text', 'state': 'delivered'|'failed'|'sent'|'pending', 'late': bool,
                         'route_dropped': bool, 'sends': int|None, 'relays': int, 'quiet': bool}
    Incoming message -> {'text', 'from', 'ts', 'hops', 'path'}
    A server-side implementation may store history differently: replace this class, keep the dicts.
    """
    STATES = {'ok': 'delivered', 'fail': 'failed', 'chsent': 'sent', 'sent': 'pending', 'sending': 'pending', 'unknown': 'unknown'}

    def __init__(self, node):
        self.node = node

    def convs(self):
        return mc.parse_history(self.node.get('/api/history')[2].decode())[0]

    @staticmethod
    def conv_contact(hex_key):
        return 'c:' + hex_key

    @staticmethod
    def conv_channel(secret_hex):
        return 'ch:' + secret_hex

    def outgoing(self, conv, text):
        msgs = [m for m in self.convs().get(conv, {}).values() if m.get('d') == 'o' and m.get('t') == text]
        if not msgs:
            return None
        m = msgs[-1]
        return {'text': m['t'], 'state': self.STATES.get(m.get('st'), m.get('st')), 'late': bool(m.get('late')),
                'route_dropped': bool(m.get('purged')), 'sends': m.get('sends'), 'relays': m.get('rep') or 0, 'quiet': bool(m.get('quiet'))}

    def outgoing_data(self, conv, data_hex):
        """An outgoing channel datagram (a picture), found by its application data; the same dict as outgoing()."""
        msgs = [m for m in self.convs().get(conv, {}).values() if m.get('d') == 'o' and m.get('dt') == 288 and m.get('data') == data_hex]
        if not msgs:
            return None
        m = msgs[-1]
        return {'text': m.get('t'), 'state': self.STATES.get(m.get('st'), m.get('st')), 'late': bool(m.get('late')),
                'route_dropped': bool(m.get('purged')), 'sends': m.get('sends'), 'relays': m.get('rep') or 0, 'quiet': bool(m.get('quiet'))}

    def incoming(self, conv):
        return [{'text': m.get('t'), 'from': m.get('from', ''), 'ts': m.get('ts'), 'hops': m.get('hops'), 'path': m.get('path'), 'dt': m.get('dt'), 'data': m.get('data')}
                for m in self.convs().get(conv, {}).values() if m.get('d') == 'i']


class PageAdapter:
    """Drives the real page script through lib/harness.js --serve, as a user would: select, type, submit."""
    SUPPORTS = {'dm', 'channel', 'incoming', 'picture'}
    REAL_TIME = True   # what the page hands over is carried out by the service, in real time

    def __init__(self, node, time_scale=None):
        # page timers of 1 s and more run this much faster (1 = real time; WEBTEST_TIME_SCALE overrides)
        if time_scale is None:
            time_scale = float(os.environ.get('WEBTEST_TIME_SCALE', '0.05'))
        self.node, self.time_scale = node, time_scale
        self.proc = None
        self.history = HistoryView(node)
        self._replies = queue.Queue()
        self._n = 0

    # ---- life cycle
    def start(self, timeout=30):
        cmd = ['node', '--experimental-websocket', '--no-warnings', os.path.join(mc.SUITE, 'lib', 'harness.js'),
               '--port', str(self.node.port), '--serve']
        if self.node.password:
            cmd += ['--key', self.node.password]
        if os.environ.get('WEBTEST_PAGE_SCRIPT'):
            cmd += ['--script', os.environ['WEBTEST_PAGE_SCRIPT']]
        self.proc = mc.track(subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                              text=True, bufsize=1, env=dict(os.environ, TZ='UTC')), 'page adapter')
        threading.Thread(target=self._read, daemon=True).start()
        ready = self._wait('ready', timeout)
        if not ready.get('ok'):
            raise RuntimeError('page did not come online: %r' % ready)
        if self.time_scale != 1:
            self.js('T.fast(%r)' % self.time_scale)
        return self

    def stop(self):
        if self.proc:
            try:
                self.js('await flushOutbox(); return true', timeout=10)   # what the page still owes the history
            except Exception:
                pass
            mc.stop_proc(self.proc)
            self.proc = None
            time.sleep(0.3)

    def _read(self):
        for line in self.proc.stdout:
            if line.startswith('@@ '):
                try:
                    self._replies.put(json.loads(line[3:]))
                except ValueError:
                    pass

    def _wait(self, rid, timeout):
        end = time.time() + timeout
        stash = []
        try:
            while True:
                r = self._replies.get(timeout=max(0.01, end - time.time()))
                if r.get('id') == rid:
                    return r
                stash.append(r)
        except queue.Empty:
            raise TimeoutError('no answer from the page for %s' % rid)
        finally:
            for r in stash:
                self._replies.put(r)

    def js(self, body, timeout=20):
        self._n += 1
        rid = 'r%d' % self._n
        self.proc.stdin.write(json.dumps({'id': rid, 'js': body}) + '\n')
        self.proc.stdin.flush()
        r = self._wait(rid, timeout)
        if not r.get('ok'):
            raise RuntimeError('page: ' + r.get('err', '?'))
        return r.get('v')

    # ---- what the scenarios ask for
    def set_route_tries(self, n):
        # kept on the node since phase 2 (POST /api/prefs), the same for every device; None = its default, 4
        st, _, body = self.node.post('/api/prefs', json.dumps({'route_tries': 4 if n is None else n}))
        if st != 200:
            raise RuntimeError('prefs refused: %s %r' % (st, body))

    def send_direct(self, contact_hex, text):
        return self.js("""
          await refreshContacts();
          const id = 'c:' + %r;
          if (!state.contacts.has(id.slice(2))) throw new Error('no such contact on the page');
          select(id); $('text').value = %r; submit();
          return id;""" % (contact_hex, text))

    def send_channel(self, channel_name, text):
        return self.js("""
          const ch = state.channels.find((x) => x.name === %r);
          if (!ch) throw new Error('no such channel');
          select(chanId(ch)); $('text').value = %r; submit();
          return chanId(ch);""" % (channel_name, text))

    def send_channel_picture(self, channel_name):
        # as a user would: open the dialog, draw (a 16x16 mono picture with a diagonal and a box), Send
        return tuple(self.js("""
          const ch = state.channels.find((x) => x.name === %r);
          if (!ch) throw new Error('no such channel');
          select(chanId(ch));
          picState = picNew(16, 'mono');
          picStroke(picState, [...Array(16).keys()].map((i) => [i, i]), 1);
          picStroke(picState, [[3, 10], [4, 10], [5, 10], [3, 11], [5, 11], [3, 12], [4, 12], [5, 12]], 1);
          openPicture();
          if (!picSend()) throw new Error('the page refused to send the picture: ' + $('picwhy').textContent);
          const m = conv(chanId(ch)).msgs.slice(-1)[0];
          return [chanId(ch), m.data];""" % channel_name))

    def channel_secret(self, channel_name):
        return self.js("return state.channels.find((x) => x.name === %r).secret" % channel_name)

    def contact_route(self, contact_hex):
        v = self.js("""
          const f = await cmd(new Uint8Array([30, ...fromHex(%r)]));
          if (f[0] !== RESP.CONTACT) return 'missing';
          const c = parseContact(f);
          return c.pathLen === 0xFF ? null : toHex(c.path.slice(0, (c.pathLen & 63) * ((c.pathLen >> 6) + 1)));""" % contact_hex)
        if v == 'missing':
            raise KeyError(contact_hex)
        return v

    def outgoing(self, conv, text):
        self.js('await flushOutbox(); return true')
        return self.history.outgoing(conv, text)

    def incoming(self, conv):
        if self.proc:
            self.js('await flushOutbox(); return true')
        return self.history.incoming(conv)


class ServiceAdapter:
    """Hands direct messages to the node's service (POST /api/send) and reads its history. No page is
    open: whatever happens next is the service's own doing. Real time only: the service has no
    time-scale switch (a flood try waits 20 s)."""
    SUPPORTS = {'dm', 'service', 'channel', 'incoming', 'picture'}
    REAL_TIME = True

    def __init__(self, node, time_scale=None):
        self.node = node
        self.history = HistoryView(node)
        self._n = 0

    def start(self):
        return self

    def stop(self):
        pass

    def set_route_tries(self, n):
        # the node's own setting, shared by every device (POST /api/prefs); None = its default, 4
        st, _, body = self.node.post('/api/prefs', json.dumps({'route_tries': 4 if n is None else n}))
        if st != 200:
            raise RuntimeError('prefs refused: %s %r' % (st, body))

    def new_id(self):
        self._n += 1
        return os.urandom(6).hex()

    def hand_over_conv(self, conv, text, msg_id=None):
        msg_id = msg_id or self.new_id()
        st, _, body = self.node.post('/api/send', json.dumps({'id': msg_id, 'c': conv, 't': text}))
        if st != 200:
            raise RuntimeError('/api/send refused: %s %r' % (st, body))
        return msg_id

    def hand_over(self, contact_hex, text, msg_id=None):
        return self.hand_over_conv('c:' + contact_hex, text, msg_id)

    def send_direct(self, contact_hex, text):
        self.hand_over(contact_hex, text)
        return HistoryView.conv_contact(contact_hex)

    def channel_secret(self, channel_name):
        s = self.node.session()
        try:
            s.hello()
            for i in range(40):
                f = s.cmd([mc.CMD_GET_CHANNEL, i])
                if f[0] == mc.RESP_CHANNEL_INFO and f[2:34].split(b'\0')[0].decode() == channel_name:
                    return f[34:50].hex()
        finally:
            s.close()
        raise KeyError(channel_name)

    def send_channel(self, channel_name, text):
        secret = self.channel_secret(channel_name)
        self.hand_over_conv('ch:' + secret, text)
        return HistoryView.conv_channel(secret)

    def send_channel_picture(self, channel_name):
        # what a page sends: the envelope with the node's name, 0x13 and an MCOimg v3 body (upstream fixture rawGlobal, 4x2) with a fresh nonce
        secret = self.channel_secret(channel_name)
        s = self.node.session()
        try:
            _, info = s.hello()
        finally:
            s.close()
        name = info['name'].encode()
        data = (bytes([len(name)]) + name + b'\x13' + os.urandom(1) + bytes.fromhex('018d0042be01')).hex()
        st, _, body = self.node.post('/api/send', json.dumps({'id': self.new_id(), 'c': 'ch:' + secret, 'dt': 288, 'data': data}))
        if st != 200:
            raise RuntimeError('/api/send refused the picture: %s %r' % (st, body))
        return HistoryView.conv_channel(secret), data

    def outbox(self):
        return json.loads(self.node.get('/api/outbox')[2])

    def contact_route(self, contact_hex):
        s = self.node.session()
        try:
            c = s.contact(bytes.fromhex(contact_hex))
        finally:
            s.close()
        if c is None:
            raise KeyError(contact_hex)
        return c['route']

    def outgoing(self, conv, text):
        return self.history.outgoing(conv, text)

    def incoming(self, conv):
        return self.history.incoming(conv)


ADAPTERS = {'page': PageAdapter, 'service': ServiceAdapter}
