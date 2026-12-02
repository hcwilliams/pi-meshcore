"""Shared helpers for the web companion regression suite.

- Node: a throwaway meshcored-companion on 127.0.0.1, with its own copy of a fixture directory.
- WS / Session: a minimal WebSocket client speaking the companion binary protocol.
- http(): one raw HTTP request (Connection: close), optionally read slowly.
- frame builders and parsers for the commands the page uses.

Python standard library only. Every process started here is tracked and stopped by stop_all().
"""
import atexit, base64, hashlib, json, os, shutil, signal, socket, struct, subprocess, sys, tempfile, time, urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
SUITE = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(SUITE, '..', '..'))
BIN = os.environ.get('MC_BIN', os.path.join(REPO, '.pio/build/linux_companion/meshcored-companion'))
PAGE_INC = os.path.join(REPO, 'src/helpers/linux/companion_page.inc')
FIXTURE_NODE = os.path.join(SUITE, 'fixture', 'node')   # synthetic node data, written by fixture/make_fixture.py
if not os.path.isfile(os.path.join(FIXTURE_NODE, 'contacts3')):
    subprocess.run([sys.executable, os.path.join(SUITE, 'fixture', 'make_fixture.py'), FIXTURE_NODE], check=True)
PORTS = range(8090, 8100)

# companion protocol codes (examples/companion_radio/MyMesh.cpp)
CMD_APP_START, CMD_SEND_TXT_MSG, CMD_SEND_CHANNEL_TXT_MSG, CMD_GET_CONTACTS = 1, 2, 3, 4
CMD_SEND_SELF_ADVERT, CMD_ADD_UPDATE_CONTACT, CMD_SYNC_NEXT_MESSAGE, CMD_RESET_PATH = 7, 9, 10, 13
CMD_REMOVE_CONTACT, CMD_EXPORT_CONTACT, CMD_IMPORT_CONTACT, CMD_DEVICE_QUERY = 15, 17, 18, 22
CMD_GET_CONTACT_BY_KEY, CMD_GET_CHANNEL, CMD_SET_CHANNEL = 30, 31, 32
RESP_OK, RESP_ERR, RESP_CONTACTS_START, RESP_CONTACT, RESP_END_OF_CONTACTS, RESP_SELF_INFO, RESP_SENT = 0, 1, 2, 3, 4, 5, 6
RESP_CONTACT_MSG_RECV, RESP_CHANNEL_MSG_RECV, RESP_NO_MORE_MESSAGES, RESP_EXPORT_CONTACT = 7, 8, 10, 11
RESP_DEVICE_INFO, RESP_CONTACT_MSG_RECV_V3, RESP_CHANNEL_MSG_RECV_V3, RESP_CHANNEL_INFO = 13, 16, 17, 18
PUSH_SEND_CONFIRMED, PUSH_MSG_WAITING, PUSH_LOG_RX_DATA, PUSH_WEB_MSG_PATH, PUSH_WEB_LOG_RX_LOCAL = 0x82, 0x83, 0x88, 0xF0, 0xF1

_procs = []   # (Popen, what) started by this process


def stop_all():
    for p, _ in list(_procs):
        stop_proc(p)


def stop_proc(p):
    if p.poll() is None:
        p.terminate()
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait(5)
    for i, (q, _) in enumerate(_procs):
        if q is p:
            del _procs[i]
            break


def track(p, what):
    _procs.append((p, what))
    return p


atexit.register(stop_all)
for _sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
    signal.signal(_sig, lambda *a: (stop_all(), sys.exit(130)))


def port_free(port):
    s = socket.socket()
    try:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(('127.0.0.1', port))
        return True
    except OSError:
        return False
    finally:
        s.close()


def workdir(name):
    base = os.environ.get('WEBTEST_TMP') or tempfile.gettempdir()
    return tempfile.mkdtemp(prefix='webtest-' + name + '-', dir=base)


# ---------------------------------------------------------------- the node

class Node:
    def __init__(self, name, port, fixture=None, password='', hub_sock=None, extra_ini='', directory=False):
        assert port in PORTS, 'ports 8090-8099 only'
        self.name, self.port, self.fixture, self.password = name, port, fixture, password
        self.dir = workdir(name)
        self.fs = os.path.join(self.dir, 'fs')
        self.hub_sock = hub_sock or os.path.join(self.dir, 'no-radio.sock')
        self.extra_ini, self.directory = extra_ini, directory
        self.proc = None
        self.log = os.path.join(self.dir, 'node.log')

    def start(self, timeout=15):
        if not port_free(self.port):
            raise RuntimeError('port %d is in use' % self.port)
        if not os.path.isdir(self.fs):
            if self.fixture:
                shutil.copytree(self.fixture, self.fs)
            else:
                os.makedirs(self.fs)
        ini = os.path.join(self.dir, 'companion.ini')
        with open(ini, 'w') as f:
            f.write('radio_share_path = %s\nweb_bind = 127.0.0.1\nweb_port = %d\n' % (self.hub_sock, self.port))
            if self.password:
                f.write('web_password = %s\n' % self.password)
            if not self.directory:
                f.write('directory_url = off\n')
            if 'observer_url' not in self.extra_ini:
                f.write('observer_url = off\n')   # never ask the public analyzer from a test
            f.write(self.extra_ini)
        env = dict(os.environ, MESHCORED_CONFIG=ini)
        self.proc = track(subprocess.Popen([BIN, '--fsdir', self.fs], env=env, stdout=open(self.log, 'ab'),
                                           stderr=subprocess.STDOUT, cwd=self.dir), 'node ' + self.name)
        end = time.time() + timeout
        while time.time() < end:
            if self.proc.poll() is not None:
                raise RuntimeError('node %s exited: %s' % (self.name, open(self.log).read()[-2000:]))
            try:
                st, _, _ = http(self.port, 'GET', '/api/auth', timeout=1)
                if st in (200, 401):
                    return self
            except OSError:
                pass
            time.sleep(0.1)
        raise RuntimeError('node %s did not come up' % self.name)

    def stop(self):
        if self.proc:
            stop_proc(self.proc)
            self.proc = None

    def restart(self):
        self.stop()
        return self.start()

    def q(self, extra=''):
        return '?key=' + urllib.parse.quote(self.password) + extra

    def get(self, path, extra='', **kw):
        return http(self.port, 'GET', path + self.q(extra), **kw)

    def post(self, path, body=b'', extra='', **kw):
        return http(self.port, 'POST', path + self.q(extra), body=body, **kw)

    def ws(self, **kw):
        kw.setdefault('key', self.password)
        return WS(self.port, **kw)

    def session(self, **kw):
        return Session(self.ws(**kw))

    def logtext(self):
        try:
            return open(self.log, errors='replace').read()
        except OSError:
            return ''

    def cleanup(self):
        self.stop()
        if not os.environ.get('WEBTEST_KEEP'):
            shutil.rmtree(self.dir, ignore_errors=True)


# ---------------------------------------------------------------- HTTP

def http(port, method, target, body=None, headers=None, timeout=10, slow=False, rcvbuf=None):
    """One request; returns (status, {lower-case header: value}, body bytes)."""
    s = socket.socket()
    if rcvbuf:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
    s.settimeout(timeout)
    s.connect(('127.0.0.1', port))
    h = {'Host': '127.0.0.1:%d' % port}
    if body is not None:
        if isinstance(body, str):
            body = body.encode()
        h['Content-Length'] = str(len(body))
    h.update(headers or {})
    req = ('%s %s HTTP/1.1\r\n' % (method, target) + ''.join('%s: %s\r\n' % kv for kv in h.items()) + '\r\n').encode()
    s.sendall(req + (body or b''))
    buf = b''
    while True:
        if slow:
            time.sleep(slow)
        try:
            d = s.recv(8192 if slow else 65536)
        except socket.timeout:
            break
        if not d:
            break
        buf += d
    s.close()
    head, _, rest = buf.partition(b'\r\n\r\n')
    lines = head.decode('latin1').split('\r\n')
    status = int(lines[0].split()[1]) if lines and len(lines[0].split()) > 1 else 0
    hdrs = {}
    for ln in lines[1:]:
        k, _, v = ln.partition(':')
        hdrs[k.strip().lower()] = v.strip()
    return status, hdrs, rest


# ---------------------------------------------------------------- WebSocket

class WSClosed(Exception):
    pass


class WS:
    def __init__(self, port, key='', origin='same', path='/ws', timeout=5, extra_headers=None):
        self.port = port
        self.s = socket.create_connection(('127.0.0.1', port), timeout=timeout)
        k = base64.b64encode(os.urandom(16)).decode()
        host = '127.0.0.1:%d' % port
        hdr = {'Host': host, 'Upgrade': 'websocket', 'Connection': 'Upgrade', 'Sec-WebSocket-Key': k, 'Sec-WebSocket-Version': '13'}
        if origin == 'same':
            hdr['Origin'] = 'http://' + host
        elif origin:
            hdr['Origin'] = origin
        hdr.update(extra_headers or {})
        q = ('?key=' + urllib.parse.quote(key)) if key else ''
        self.s.sendall(('GET %s%s HTTP/1.1\r\n' % (path, q) + ''.join('%s: %s\r\n' % kv for kv in hdr.items()) + '\r\n').encode())
        buf = b''
        while b'\r\n\r\n' not in buf:
            d = self.s.recv(4096)
            if not d:
                break
            buf += d
        head, _, self.buf = buf.partition(b'\r\n\r\n')
        lines = head.decode('latin1').split('\r\n')
        self.status = int(lines[0].split()[1]) if lines and lines[0] else 0
        self.headers = {ln.split(':', 1)[0].strip().lower(): ln.split(':', 1)[1].strip() for ln in lines[1:] if ':' in ln}
        want = base64.b64encode(hashlib.sha1((k + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()).decode()
        self.accept_ok = self.headers.get('sec-websocket-accept') == want
        self.close_code = None
        self.closed = self.status != 101

    def send(self, payload, op=2, mask=True):
        payload = bytes(payload)
        n = len(payload)
        b0 = 0x80 | op
        if n < 126:
            h = bytes([b0, (0x80 if mask else 0) | n])
        else:
            h = bytes([b0, (0x80 if mask else 0) | 126]) + struct.pack('>H', n)
        if mask:
            m = os.urandom(4)
            self.s.sendall(h + m + bytes(b ^ m[i % 4] for i, b in enumerate(payload)))
        else:
            self.s.sendall(h + payload)

    def _fill(self, deadline):
        self.s.settimeout(max(0.01, deadline - time.time()))
        try:
            d = self.s.recv(65536)
        except socket.timeout:
            return False
        except OSError:
            d = b''
        if not d:
            self.closed = True
            raise WSClosed()
        self.buf += d
        return True

    def recv(self, timeout=5):
        """Next frame as (opcode, payload); None on timeout. Raises WSClosed at EOF."""
        deadline = time.time() + timeout
        while True:
            b = self.buf
            if len(b) >= 2:
                n, h = b[1] & 0x7f, 2
                if n == 126:
                    n = struct.unpack('>H', b[2:4])[0] if len(b) >= 4 else None
                    h = 4
                elif n == 127:
                    n = struct.unpack('>Q', b[2:10])[0] if len(b) >= 10 else None
                    h = 10
                if n is not None and len(b) >= h + n:
                    op, data = b[0] & 15, b[h:h + n]
                    self.buf = b[h + n:]
                    if op == 8:
                        self.close_code = struct.unpack('>H', data[:2])[0] if len(data) >= 2 else 1005
                    return op, data
            if time.time() >= deadline or not self._fill(deadline):
                return None

    def recv_frame(self, timeout=5):
        """Next binary frame payload; None on timeout; raises WSClosed on a close frame or EOF."""
        deadline = time.time() + timeout
        while True:
            r = self.recv(max(0, deadline - time.time()))
            if r is None:
                return None
            op, data = r
            if op == 8:
                raise WSClosed(self.close_code)
            if op == 2:
                return data

    def close(self, send_close=True):
        try:
            if send_close and not self.closed:
                self.send(b'', 8)
        except OSError:
            pass
        try:
            self.s.close()
        except OSError:
            pass
        self.closed = True


class Session:
    """Command/reply over one WebSocket. Push frames (code >= 0x80) are kept in self.pushes."""
    def __init__(self, ws):
        self.ws = ws
        self.pushes = []

    def reply(self, timeout=5, skip=()):
        deadline = time.time() + timeout
        while True:
            f = self.ws.recv_frame(max(0, deadline - time.time()))
            if f is None:
                raise TimeoutError('no reply')
            if f[0] >= 0x80:
                self.pushes.append(f)
                continue
            if f[0] in skip:
                continue
            return f

    def cmd(self, frame, timeout=5, skip=()):
        self.ws.send(bytes(frame))
        return self.reply(timeout, skip)

    def wait_push(self, code, timeout=5, pred=None):
        deadline = time.time() + timeout
        while True:
            for i, f in enumerate(self.pushes):
                if f[0] == code and (pred is None or pred(f)):
                    return self.pushes.pop(i)
            f = self.ws.recv_frame(max(0, deadline - time.time()))
            if f is None:
                return None
            self.pushes.append(f)

    def hello(self):
        """What the page does first: DEVICE_QUERY then APP_START. Returns (device_info, self_info)."""
        stale = (RESP_CONTACTS_START, RESP_CONTACT, RESP_END_OF_CONTACTS)
        d = self.cmd([CMD_DEVICE_QUERY, 3], skip=stale)
        s = self.cmd(app_start(), skip=stale)
        return d, parse_self_info(s) if s[0] == RESP_SELF_INFO else s

    def contacts(self, timeout=30):
        """GET_CONTACTS: returns (announced count, [contacts], end frame)."""
        self.ws.send(bytes([CMD_GET_CONTACTS]))
        start = self.reply(timeout)
        if start[0] != RESP_CONTACTS_START:
            return None, start, None
        count = struct.unpack('<I', start[1:5])[0]
        out = []
        while True:
            f = self.reply(timeout)
            if f[0] == RESP_CONTACT:
                out.append(parse_contact(f))
            else:
                return count, out, f

    def contact(self, key):
        f = self.cmd(bytes([CMD_GET_CONTACT_BY_KEY]) + key)
        return parse_contact(f) if f[0] == RESP_CONTACT else None

    def close(self):
        self.ws.close()


# ---------------------------------------------------------------- frames

def app_start(name='meshcore-web'):
    return bytes([CMD_APP_START, 0, 0, 0, 0, 0, 0, 0]) + name.encode()


def parse_self_info(f):
    o = {'code': f[0], 'adv_type': f[1], 'tx': f[2], 'max_tx': f[3], 'pubkey': f[4:36]}
    o['lat'], o['lon'] = struct.unpack('<ii', f[36:44])
    o['multi_acks'], o['loc_policy'], o['telemetry'], o['manual_add'] = f[44], f[45], f[46], f[47]
    o['freq'], o['bw'] = struct.unpack('<II', f[48:56])
    o['sf'], o['cr'] = f[56], f[57]
    o['name'] = f[58:].decode(errors='replace')
    return o


def parse_contact(f):
    c = {'key': bytes(f[1:33]), 'type': f[33], 'flags': f[34], 'path_len': f[35], 'path': bytes(f[36:100])}
    c['hex'] = c['key'].hex()
    c['name'] = f[100:132].split(b'\0')[0].decode(errors='replace')
    c['last_advert'], c['lat'], c['lon'], c['lastmod'] = struct.unpack('<IiiI', f[132:148])
    n = c['path_len']
    c['route'] = None if n == 0xFF else c['path'][:(n & 63) * ((n >> 6) + 1)].hex()
    return c


def add_contact_frame(key, name, ctype=1, path_len=0xFF, path=b'', flags=0, last_advert=0, lat=0, lon=0):
    p = bytes(path) + bytes(64 - len(path))
    nm = name.encode()[:31]
    nm += bytes(32 - len(nm))
    return bytes([CMD_ADD_UPDATE_CONTACT]) + key + bytes([ctype, flags, path_len]) + p + nm + struct.pack('<Iii', last_advert, lat, lon)


def send_txt_frame(key, text, ts=None, attempt=0, txt_type=0):
    ts = int(time.time()) if ts is None else ts
    return bytes([CMD_SEND_TXT_MSG, txt_type, attempt]) + struct.pack('<I', ts) + key[:6] + text.encode()


def send_chan_frame(idx, text, ts=None):
    ts = int(time.time()) if ts is None else ts
    return bytes([CMD_SEND_CHANNEL_TXT_MSG, 0, idx]) + struct.pack('<I', ts) + text.encode()


def send_chan_data_frame(idx, data_type, data, path=None):
    """CMD_SEND_CHANNEL_DATA (62): channel slot, path length (0xFF: flood) and path, data type (u16 LE), application data."""
    head = bytes([62, idx]) + (bytes([0xFF]) if path is None else bytes([len(path)]) + bytes(path))
    return head + struct.pack('<H', data_type) + bytes(data)


def parse_sent(f):
    assert f[0] == RESP_SENT, f
    flood = f[1] == 1
    ack, timeout = struct.unpack('<II', f[2:10])
    return {'flood': flood, 'ack': ack, 'ack_bytes': bytes(f[2:6]), 'timeout': timeout}


def parse_history(text):
    """web_history.jsonl -> {conv: {msg id: merged message}} plus other records, as the page reads it."""
    convs, other = {}, []
    for line in text.split('\n'):
        if not line:
            continue
        try:
            rec = json.loads(line)
        except ValueError:
            continue
        if isinstance(rec, dict) and isinstance(rec.get('m'), dict) and isinstance(rec.get('m', {}).get('id'), str):
            cv = convs.setdefault(rec['c'], {})
            cv.setdefault(rec['m']['id'], {}).update(rec['m'])
        else:
            other.append(rec)
    return convs, other


def packet_info(raw):
    """Raw LoRa packet -> dict(route, type, path_len, hops [bytes], payload)."""
    h = raw[0]
    route, ptype = h & 3, (h >> 2) & 15
    i = 1 + (4 if route in (0, 3) else 0)
    pl = raw[i]
    size, n = (pl >> 6) + 1, pl & 63
    i += 1
    hops = [bytes(raw[i + k * size:i + (k + 1) * size]) for k in range(n)]
    i += n * size
    return {'route': route, 'type': ptype, 'path_len': pl, 'size': size, 'hops': hops, 'payload': bytes(raw[i:]), 'flood': route in (0, 1)}


def add_hops(raw, tags):
    """The same packet as a repeater would pass it on: each tag appended to the path."""
    p = packet_info(raw)
    if not tags:
        return bytes(raw)
    size = len(tags[0])
    assert all(len(t) == size for t in tags)
    if p['hops'] and p['size'] != size:
        raise ValueError('tag size differs from the packet')
    hops = p['hops'] + list(tags)
    i = 1 + (4 if p['route'] in (0, 3) else 0)
    return bytes(raw[:i]) + bytes([((size - 1) << 6) | len(hops)]) + b''.join(hops) + p['payload']


def ack_packet(ack_bytes, hops=()):
    """A flood ACK (type 3) carrying a 4-byte ack code, optionally as relayed through hops."""
    raw = bytes([(3 << 2) | 1, 0]) + bytes(ack_bytes)
    return add_hops(raw, list(hops)) if hops else raw
