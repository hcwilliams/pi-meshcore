#!/usr/bin/env python3
"""Writes the synthetic fixture the web tests start their nodes from: a data directory of a companion node.

    python3 make_fixture.py [outdir]        (default: node/ next to this script)

Everything is invented and derived from a fixed seed, so two runs write identical files: a node identity (a key
pair made here, used nowhere else), about 130 contacts of every type with fictional names around latitude 0.5,
longitude 0.5 (open sea off the coast of West Africa), three channels (the public one with its well-known key, two
with random secrets), a small message history, a packet log of about 3500 records, the statistics counted from
that log, and a directory of 400 nodes of "the online map" with signed adverts for 80 of them.
Python 3.8+, standard library only; the Ed25519 arithmetic is the plain RFC 8032 reference code.

File formats are the node's own: examples/companion_radio/DataStore.cpp (contacts3, channels2, bl/, prefs.json),
src/helpers/IdentityStore.cpp (identity/_main.id), src/helpers/linux/WebCompanionInterface.cpp (web_packets.bin,
web_stats.txt, web_directory*.json/txt).

The tests pin names and tags from this data (page/map.js, page/routefind.js, test_service.py). The script checks the
properties they rely on and stops if one does not hold.
"""
import hashlib, json, math, os, random, shutil, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SEED = b'webtest-synthetic-fixture-1'
T_END = 1795800000            # the fixture's "now": the newest packet was heard at about this time
LAT0, LON0 = 0.5, 0.5          # the node's position
PUBLIC_SECRET = bytes.fromhex('8b3387e9c5cdea6ac9e5edbaa115cd72')   # the well-known Public channel
NODE_NAME = 'Test Base Node'

# ------------------------------------------------------------------ Ed25519 (RFC 8032, reference arithmetic)
_P = 2 ** 255 - 19
_L = 2 ** 252 + 27742317777372353535851937790883648493
_D = -121665 * pow(121666, _P - 2, _P) % _P
_I = pow(2, (_P - 1) // 4, _P)


def _add(a, b):
    A = (a[1] - a[0]) * (b[1] - b[0]) % _P
    B = (a[1] + a[0]) * (b[1] + b[0]) % _P
    C = 2 * a[3] * b[3] * _D % _P
    D = 2 * a[2] * b[2] % _P
    E, F, G, H = B - A, D - C, D + C, B + A
    return (E * F % _P, G * H % _P, F * G % _P, E * H % _P)


def _x(y):
    xx = (y * y - 1) * pow(_D * y * y + 1, _P - 2, _P) % _P
    x = pow(xx, (_P + 3) // 8, _P)
    if (x * x - xx) % _P:
        x = x * _I % _P
    return x if x % 2 == 0 else _P - x


_BY = 4 * pow(5, _P - 2, _P) % _P
_BX = _x(_BY)
_B = (_BX, _BY, 1, _BX * _BY % _P)
_TABLE = []


def _mul_base(s):
    if not _TABLE:
        p = _B
        for _ in range(256):
            _TABLE.append(p)
            p = _add(p, p)
    q = (0, 1, 1, 0)
    i = 0
    while s:
        if s & 1:
            q = _add(q, _TABLE[i])
        s >>= 1
        i += 1
    return q


def _enc(p):
    zi = pow(p[2], _P - 2, _P)
    x, y = p[0] * zi % _P, p[1] * zi % _P
    return (y | ((x & 1) << 255)).to_bytes(32, 'little')


def _h(*parts):
    return int.from_bytes(hashlib.sha512(b''.join(parts)).digest(), 'little')


def keypair(seed32):
    """-> (pub 32, prv 64): the prv layout MeshCore stores (clamped scalar, then the second half of the hash)."""
    h = bytearray(hashlib.sha512(seed32).digest())
    h[0] &= 248
    h[31] &= 63
    h[31] |= 64
    return _enc(_mul_base(int.from_bytes(h[:32], 'little'))), bytes(h)


def sign(msg, pub, prv):
    a = int.from_bytes(prv[:32], 'little')
    r = _h(prv[32:], msg) % _L
    R = _enc(_mul_base(r))
    k = _h(R, pub, msg) % _L
    return R + ((r + k * a) % _L).to_bytes(32, 'little')


# ------------------------------------------------------------------ helpers
def rng(label):
    return random.Random(int.from_bytes(hashlib.sha256(SEED + label.encode()).digest(), 'big'))


def seed_for(label, i):
    return hashlib.sha256(SEED + b'/key/' + label.encode() + b'/' + str(i).encode()).digest()


def fixed(s, n=32):
    b = s.encode('utf8')
    assert len(b) < n, s
    return b + b'\0' * (n - len(b))


def e6(v):
    return int(round(v * 1e6))


def advert_payload(pub, prv, ts, typ, lat, lon, name):
    app = bytes([typ | 0x10 | 0x80]) + struct.pack('<ii', e6(lat), e6(lon)) + name.encode('utf8')
    if prv is None:   # a node of the online map we hold no key for: the signature is not a real one
        sig = hashlib.sha512(pub + struct.pack('<I', ts)).digest()
    else:
        sig = sign(pub + struct.pack('<I', ts) + app, pub, prv)
    return pub + struct.pack('<I', ts) + sig + app


def packet(ptype, route, hops, payload):
    """hops: list of equal-length byte tags; route 1 = flood, 2 = direct."""
    size = len(hops[0]) if hops else 1
    return bytes([(ptype << 2) | route, ((size - 1) << 6) | len(hops)]) + b''.join(hops) + payload


def km(a, b):
    k = math.pi / 180
    x = (b[1] - a[1]) * k * math.cos((a[0] + b[0]) * k / 2)
    y = (b[0] - a[0]) * k
    return math.sqrt(x * x + y * y) * 6371


# ------------------------------------------------------------------ the data
class Node:
    pass


def build():
    me = (LAT0, LON0)
    self_pub, self_prv = keypair(seed_for('self', 0))
    cohost_pub, cohost_prv = keypair(seed_for('cohost', 0))

    # tags the tests use as "nothing known has this" (the stats file carries them as heard transmitters)
    banned1 = {0x36, 0x49}
    banned2 = {'44b7', '7e14', '922f', '9c8f', 'aff0'}
    banned4 = {'ca945435'}
    taken2 = set()
    taken2.add(cohost_pub[:2].hex())
    state = {'i': 0}

    def acceptable(pub):
        return (pub[0] not in banned1 and pub[:2].hex() not in banned2 and pub[:4].hex() not in banned4
                and pub[:2].hex() not in taken2)

    def next_key(pred=None):
        while True:
            state['i'] += 1
            pub, prv = keypair(seed_for('node', state['i']))
            if acceptable(pub) and (pred is None or pred(pub)):
                taken2.add(pub[:2].hex())
                return pub, prv

    R = rng('contacts')
    contacts = []   # dicts: name, type, pub, prv, lat, lon, flags, path, ...

    def add(name, typ, lat, lon, pred=None, flags=0):
        pub, prv = next_key(pred)
        c = dict(name=name, type=typ, pub=pub, prv=prv, lat=round(lat, 6), lon=round(lon, 6), flags=flags, path=b'', plen=0xFF)
        contacts.append(c)
        return c

    def around(r, lat_span=0.5, lon_span=0.5):
        return LAT0 + R.uniform(-lat_span, lat_span), LON0 + R.uniform(-lon_span, lon_span)

    def rep(n):
        return 'Test Repeater %02d' % n

    # the four repeaters the radio "hears directly" (their tags show up as last hops): distinct first bytes
    firm_bytes = set()

    def firm_pred(pub):
        if pub[0] in firm_bytes:
            return False
        return True

    by = {}
    placing = {1: (0.06, 0.04), 2: (-0.10, 0.08), 3: (0.15, -0.12), 4: (-0.20, -0.15)}
    for n in (1, 2, 3, 4):
        c = add(rep(n), 2, LAT0 + placing[n][0], LON0 + placing[n][1], firm_pred)
        firm_bytes.add(c['pub'][0])
        by[n] = c
    # a chain for the one-byte route test: 13 near 1, 12 near 13; their one-byte tags are shared by 30..32 further out
    r1 = (by[1]['lat'], by[1]['lon'])
    by[13] = add(rep(13), 2, r1[0] + 0.03, r1[1] + 0.02, lambda p: p[0] not in firm_bytes)
    by[12] = add(rep(12), 2, r1[0] + 0.06, r1[1] + 0.04, lambda p: p[0] not in firm_bytes and p[0] != by[13]['pub'][0])
    by[32] = add(rep(32), 2, LAT0 - 0.4, LON0 + 0.4, lambda p: p[0] == by[1]['pub'][0])
    by[31] = add(rep(31), 2, LAT0 + 0.4, LON0 + 0.4, lambda p: p[0] == by[13]['pub'][0])
    by[30] = add(rep(30), 2, LAT0 + 0.4, LON0 - 0.4, lambda p: p[0] == by[12]['pub'][0])
    for n in range(5, 37):
        if n in by:
            continue
        la, lo = around(R)
        by[n] = add(rep(n) + (' ✈️' if n == 5 else ''), 2, la, lo)
    cohost = dict(name='Test Base Repeater', type=2, pub=cohost_pub, prv=cohost_prv, lat=round(LAT0 + 0.0003, 6),
                  lon=round(LON0 + 0.0002, 6), flags=0, path=b'', plen=0xFF)
    contacts.append(cohost)
    for n in range(1, 25):
        la, lo = around(R, 0.4, 0.4)
        add('Test Chat %02d' % n, 1, la, lo, flags=1 if n % 7 == 0 else 0)
    for n in range(1, 25):
        la, lo = around(R, 0.4, 0.4)
        add('Test Room %02d' % n, 3, la, lo)
    for n in range(1, 25):
        la, lo = around(R, 0.4, 0.4)
        add('Test Sensor %02d' % n, 4, la, lo)
    for n in (3, 11, 19):    # a few contacts with no position
        c = [x for x in contacts if x['name'] == 'Test Chat %02d' % n][0]
        c['lat'] = c['lon'] = 0.0
    # a few stored routes (hash size 1 or 2, one to three hops)
    reps_all = [c for c in contacts if c['type'] == 2]
    for k, c in enumerate([x for x in contacts if x['type'] in (1, 3)][:14]):
        size = 1 + k % 2
        hops = R.sample([x for x in reps_all if x is not cohost], 1 + k % 3)
        c['path'] = b''.join(h['pub'][:size] for h in hops)
        c['plen'] = ((size - 1) << 6) | len(hops)
    R.shuffle(contacts)
    for c in contacts:
        c['advert_ts'] = T_END - R.randrange(2000, 300000)
        c['lastmod'] = c['advert_ts'] + R.randrange(1, 100)
    CLK = by[14]
    CLK_STAMPS = (T_END - 90000, T_END - 6000)
    CLK['advert_ts'] = CLK_STAMPS[1]

    # ---- the directory ("the online map")
    D = rng('directory')
    pool2 = set(taken2)
    dirn = []

    def dir_key(first=None, valid=False, allow=()):
        while True:
            if valid:
                state['i'] += 1
                pub, prv = keypair(seed_for('node', state['i']))
            else:
                pub, prv = bytes(D.getrandbits(8) for _ in range(32)), None
                if first:
                    pub = first + pub[len(first):]
            t2 = pub[:2].hex()
            if pub[0] in banned1 or pub[:4].hex() in banned4:
                continue
            if t2 not in allow and (t2 in pool2 or t2 in banned2):
                continue
            pool2.add(t2)
            return pub, prv

    def dir_add(name, typ, lat, lon, first=None, valid=False, allow=()):
        pub, prv = dir_key(first, valid, allow)
        e = dict(name=name, type=typ, pub=pub, prv=prv, lat=round(lat, 6), lon=round(lon, 6), ts=T_END - D.randrange(100, 4000000))
        dirn.append(e)
        return e

    r2 = (by[2]['lat'], by[2]['lon'])
    # the only repeater of the map with the tag aff0, 25 km from repeater 2 (the path of repeater 14's advert starts with that tag)
    Da = dir_add('Test Map Node 003 \U0001F4CE', 2, r2[0] + 0.2, r2[1] + 0.1, first=bytes.fromhex('aff0'), allow=('aff0',))
    D1 = dir_add('Test Map Node 001', 2, LAT0 + 0.3, LON0 - 0.2)
    D2 = dir_add('Test Map Node 002', 2, LAT0 - 0.25, LON0 - 0.3)
    # one-byte tags shared with the chain: three repeaters of the map each
    for n in (1, 12, 13):
        t = by[n]['pub'][0]
        for j in range(3):
            near = j == 0
            dir_add('Test Map Node %03d' % (len(dirn) + 1), 2, LAT0 + (D.uniform(-0.3, 0.3) if near else D.uniform(2.6, 4.5) * D.choice((-1, 1))),
                    LON0 + (D.uniform(-0.3, 0.3) if near else D.uniform(-4.5, 4.5)), first=bytes([t]))
    kinds = [2] * 76 + [1] * 14 + [3] * 7 + [4] * 3
    nvalid = 0
    while len(dirn) < 400:
        typ = D.choice(kinds)
        valid = nvalid < 80
        dir_add('Test Map Node %03d' % (len(dirn) + 1), typ, LAT0 + D.uniform(-5, 5), LON0 + D.uniform(-5, 5), valid=valid)
        nvalid += 1 if valid else 0
    D.shuffle(dirn)

    return dict(self_pub=self_pub, self_prv=self_prv, cohost=cohost, contacts=contacts, by=by, CLK=CLK,
                CLK_STAMPS=CLK_STAMPS, dirn=dirn, Da=Da, D1=D1, D2=D2, me=me)


def build_packets(w):
    P = rng('packets')
    by, contacts, dirn = w['by'], w['contacts'], w['dirn']
    cohost = w['cohost']
    firm = [by[n] for n in (1, 2, 3, 4)]
    rep_keys = [c['pub'] for c in contacts if c['type'] in (2, 3) and c is not cohost] + [e['pub'] for e in dirn if e['type'] in (2, 3)]
    senders = [c for c in contacts if c['type'] in (1, 2, 3, 4) and c is not cohost and c is not by[4] and c is not w['CLK']]
    recs = []   # (time, flags, snr4, rssi, raw, extra)

    def sig():
        return P.randrange(-52, 44), P.randrange(-121, -58)

    def hops_of(size, n, last=None):
        h = [P.choice(rep_keys)[:size] for _ in range(n)]
        if last is not None:
            h[-1] = last[:size]
        return h

    def body(kind, src):
        if kind == 'advert':
            ts = src['advert_ts'] - P.randrange(0, 20000) * (1 if P.random() < .5 else 0)
            return 4, advert_payload(src['pub'], src['prv'], ts, src['type'], src['lat'], src['lon'], src['name'])
        if kind == 'txt':
            return 2, bytes([P.randrange(256), src['pub'][0]]) + P.randbytes(2 + 16 * P.randrange(1, 4))
        if kind == 'grp':
            return 5, bytes([P.randrange(256)]) + P.randbytes(2 + 16 * P.randrange(1, 5))
        if kind == 'req':
            return 0, bytes([P.randrange(256), src['pub'][0]]) + P.randbytes(2 + 16)
        return 3, P.randbytes(4)

    def flood(t, last=None, size=None, nmax=4, kind=None):
        src = P.choice(senders)
        kind = kind or P.choices(['advert', 'txt', 'grp', 'req', 'ack'], [40, 20, 25, 5, 10])[0]
        size = size or P.choices([1, 2, 3], [5, 4, 1])[0]
        ptype, payload = body(kind, src)
        snr, rssi = sig()
        recs.append((t, 0, snr, rssi, packet(ptype, 1, hops_of(size, P.randrange(1, nmax + 1), last), payload), None))

    t0 = T_END - 150000

    def when():
        return P.randrange(t0, T_END - 200)

    # heard directly from the four repeaters, with tags of 1, 2 and 3 bytes
    for c in firm:
        for size, n in ((1, 120), (2, 150), (3, 40)):
            for _ in range(n):
                flood(when(), last=c['pub'][:size], size=size)
    # the fourth also advertises itself, heard first-hand
    for k in range(6):
        snr, rssi = sig()
        recs.append((when(), 0, snr, rssi, packet(4, 1, [], advert_payload(by[4]['pub'], by[4]['prv'], by[4]['advert_ts'], 2, by[4]['lat'], by[4]['lon'], by[4]['name'])), None))
    # first-hand direct messages: by the first byte of the sender's key
    for src_byte, n in ((by[1]['pub'][0], 3), (0x49, 20)):
        for _ in range(n):
            snr, rssi = sig()
            recs.append((when(), 0, snr, rssi, packet(2, 1, [], bytes([P.randrange(256), src_byte]) + P.randbytes(18)), None))
    # transmitters nothing known matches, and one-byte tags of repeaters that were not heard directly
    for tag in ('36', '44b7', '7e14', '922f', '9c8f', 'ca945435'):
        flood(when(), last=bytes.fromhex(tag), size=len(tag) // 2)
    for _ in range(1500):
        k = P.choice(rep_keys)
        if k[0] in [c['pub'][0] for c in firm]:
            continue
        flood(when(), last=k[:1], size=1)
    # direct-route packets, traces, channel packets heard first-hand, packets that cannot be read
    for _ in range(300):
        snr, rssi = sig()
        ptype, payload = body(P.choice(['txt', 'ack', 'req']), P.choice(senders))
        recs.append((when(), 0, snr, rssi, packet(ptype, 2, hops_of(1, P.randrange(1, 4)), payload), None))
    for _ in range(100):
        snr, rssi = sig()
        n = P.randrange(2, 5)
        hops = hops_of(1, n)
        raw = bytes([(9 << 2) | 2, n]) + bytes(P.randrange(256) for _ in range(n)) + P.randbytes(8) + b'\0' + b''.join(hops)
        recs.append((when(), 0, snr, rssi, raw, None))
    for _ in range(12):
        snr, rssi = sig()
        recs.append((when(), 0, snr, rssi, packet(5, 1, [], bytes([P.randrange(256)]) + P.randbytes(18)), None))
    for _ in range(6):
        snr, rssi = sig()
        recs.append((when(), 0, snr, rssi, bytes([(4 << 2) | 1, 0x45]) + P.randbytes(3), None))

    # one node's adverts: an older one heard once, the newest heard twice by different routes
    CLK, (s_old, s_new) = w['CLK'], w['CLK_STAMPS']

    def clk(ts, hops, at, snr, rssi):
        recs.append((at, 0, snr, rssi, packet(4, 1, hops, advert_payload(CLK['pub'], CLK['prv'], ts, 2, CLK['lat'], CLK['lon'], CLK['name'])), None))
    tag = lambda n: by[n]['pub'][:2]
    aff0 = bytes.fromhex('aff0')
    clk(s_old, [tag(11), tag(2)], s_old + 12, -22, -104)
    clk(s_new, [aff0, tag(7), tag(9), tag(2), tag(1)], s_new + 11, -13, -112)
    clk(s_new, [tag(10), tag(3), tag(1)], s_new + 52, -29, -107)

    # every other contact's advert, a few times, always through at least one repeater
    for c in senders:
        for _ in range(P.randrange(1, 4)):
            snr, rssi = sig()
            size = P.choice((1, 2))
            recs.append((when(), 0, snr, rssi, packet(4, 1, hops_of(size, P.randrange(1, 4), last=P.choice(firm)['pub']), advert_payload(c['pub'], c['prv'], c['advert_ts'], c['type'], c['lat'], c['lon'], c['name'])), None))

    # heard by the co-hosted repeater only: its own adverts, and copies of what the radio heard
    air = list(recs)
    for k in range(4):
        recs.append((T_END - 140000 + k * 30000, 1, 0, 0, packet(4, 2 if k % 2 == 0 else 1, [], advert_payload(cohost['pub'], cohost['prv'], T_END - 140000 + k * 30000, 2, cohost['lat'], cohost['lon'], cohost['name'])), None))
    for _ in range(80):
        t, f, snr, rssi, raw, _x = P.choice(air)
        recs.append((t + 1, 1, 0, 0, raw, None))
    recs.sort(key=lambda r: r[0])
    # the log is capped like the node caps it, and kept the way it writes it
    out = bytearray()
    for t, f, snr, rssi, raw, extra in recs:
        out += struct.pack('<IBbbB', t, f, snr, rssi, len(raw)) + raw
    return recs, bytes(out)


def stats_text(recs, cohost_hex):
    """What the node counts from those records (statsNote in WebCompanionInterface.cpp), in its file format."""
    air = loop = first = byts = snr_sum = rssi_sum = 0
    types, routes, hours, heard = {}, {}, {}, {}
    for t, f, snr, rssi, raw, _x in recs:
        h = hours.setdefault(t // 3600, [0, 0])
        if f & 1:
            loop += 1
            h[1] += 1
            continue
        air += 1
        h[0] += 1
        route, ptype = raw[0] & 3, (raw[0] >> 2) & 15
        i = 1 + (4 if route in (0, 3) else 0)
        parsed = i < len(raw)
        hops = size = 0
        path = payload = b''
        if parsed:
            hops, size = raw[i] & 63, (raw[i] >> 6) + 1
            i += 1
            parsed = i + hops * size <= len(raw)
            if parsed:
                path, payload = raw[i:i + hops * size], raw[i + hops * size:]
        types[ptype] = types.get(ptype, 0) + 1
        routes[route] = routes.get(route, 0) + 1
        snr_sum += snr
        rssi_sum += rssi
        byts += len(raw)
        if not parsed:
            key = 'bad'
        elif ptype == 9:
            key = 'trace'
        elif route > 1:
            key = 'direct'
        elif hops:
            key = 'hop:' + path[(hops - 1) * size:].hex()
        else:
            first += 1
            if ptype == 4 and len(payload) >= 32:
                key = 'key:' + payload[:32].hex()
            elif ptype in (0, 1, 2, 8) and len(payload) >= 2:
                key = 'src:' + payload[1:2].hex()
            else:
                key = 'unknown'
        n = heard.setdefault(key, [0, 0, 0, 0])
        n[0] += 1
        n[1] += snr
        n[2] += rssi
        n[3] = max(n[3], t)
    lines = ['V 1', 'S %d %d %d %d %d %d %d' % (recs[0][0], air, loop, first, byts, snr_sum, rssi_sum), 'C ' + cohost_hex]
    lines += ['Y %d %d' % kv for kv in sorted(types.items())]
    lines += ['R %d %d' % kv for kv in sorted(routes.items())]
    lines += ['H %d %d %d' % (h, v[0], v[1]) for h, v in sorted(hours.items())]
    lines += ['N %s %d %d %d %d' % ((k,) + tuple(v)) for k, v in sorted(heard.items())]
    return '\n'.join(lines) + '\n', heard


def check(w, heard):
    """The properties the tests rely on."""
    by, contacts, dirn = w['by'], w['contacts'], w['dirn']
    me = w['me']
    pool = [c for c in contacts if c['type'] in (2, 3) and c is not w['cohost']] + [e for e in dirn if e['type'] in (2, 3)]
    pos = lambda c: (c['lat'], c['lon'])
    # the heard transmitters of 2+ bytes that are not the four repeaters match nothing in range
    firm_keys = {by[n]['pub'].hex() for n in (1, 2, 3, 4)}
    for k in heard:
        kind, _, hexv = k.partition(':')
        if kind == 'hop' and len(hexv) >= 4:
            cand = [c for c in pool if c['pub'].hex().startswith(hexv) and km(pos(c), me) <= 250]
            assert len(cand) <= 1, k
            if cand:
                assert cand[0]['pub'].hex() in firm_keys, 'hop %s would place a node that is not one of the four' % k
        if kind == 'key':
            assert hexv in firm_keys
    assert len(firm_keys) == 4 and len({by[n]['pub'][0] for n in (1, 2, 3, 4)}) == 4
    # one-byte tags of the chain: shared by a contact and map nodes, the designated contact the nearest to the next hop
    for a, b, twin in ((1, None, 32), (13, 1, 31), (12, 13, 30)):
        t = by[a]['pub'][0]
        same = [c for c in contacts if c['type'] in (2, 3) and c['pub'][0] == t and c is not w['cohost']]
        assert len(same) >= 2 and len([e for e in dirn if e['type'] == 2 and e['pub'][0] == t]) >= 3
        nxt = me if b is None else pos(by[b])
        d = sorted((km(pos(c), nxt), c['name']) for c in same)
        assert d[0][1] == by[a]['name'] and d[1][0] - d[0][0] > 20, (a, d)
    # no two repeaters of the contacts and the map share 2 bytes of their keys
    tags = [e['pub'][:2].hex() for e in dirn + contacts if e['type'] in (2, 3) and e is not w['cohost']]
    dup = {t for t in tags if tags.count(t) > 1}
    assert not dup, dup
    # the directory reaches both near and far
    me_d = [km(pos(e), me) for e in dirn if e['type'] == 2]
    assert min(me_d) < 100 and max(me_d) > 300
    assert km(pos(w['Da']), pos(by[2])) < 150
    assert [e['name'] for e in dirn if e['pub'][:2].hex() == 'aff0'] == [w['Da']['name']]


def write(out):
    w = build()
    cohost = w['cohost']
    contacts, dirn, by = w['contacts'], w['dirn'], w['by']
    recs, pk = build_packets(w)
    stats, heard = stats_text(recs, cohost['pub'].hex())
    check(w, heard)

    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, 'identity'))
    os.makedirs(os.path.join(out, 'bl'))

    open(os.path.join(out, 'identity', '_main.id'), 'wb').write(w['self_pub'] + w['self_prv'])

    cb = bytearray()
    for c in contacts:
        cb += c['pub'] + fixed(c['name']) + bytes([c['type'], c['flags'], 0]) + struct.pack('<I', 0)
        cb += bytes([c['plen']]) + struct.pack('<I', c['advert_ts']) + (c['path'] + bytes(64))[:64]
        cb += struct.pack('<Iii', c['lastmod'], e6(c['lat']), e6(c['lon']))
        blob = packet(4, 1, [], b'')[:1] + bytes([0x40]) + advert_payload(c['pub'], c['prv'], c['advert_ts'], c['type'], c['lat'], c['lon'], c['name'])
        open(os.path.join(out, 'bl', c['pub'][:8].hex().upper()), 'wb').write(blob)
    open(os.path.join(out, 'contacts3'), 'wb').write(bytes(cb))

    C = rng('channels')
    chans = [('Public', PUBLIC_SECRET), ('Test Channel A', C.randbytes(16)), ('#test-hashtag', C.randbytes(16))]
    open(os.path.join(out, 'channels2'), 'wb').write(b''.join(bytes(4) + fixed(n) + (s + bytes(32))[:32] for n, s in chans))

    open(os.path.join(out, 'prefs.json'), 'w').write(
        '{name:"%s",lat:%.6f,lon:%.6f,radio:{freq:910.5250,bw:62.5000,sf:7,cr:5,cad:0,int_thr:0,rxgain:0,fem_rxgain:1,fem_txgain:0,'
        'tx:22,af:1.0000,rxdelay:0,f_txdelay:0.5000,d_txdelay:0.2000,agc_int:0,hash_mode:2,multi_ack:0},gps:{en:0,int:0,adv_loc:2},'
        'repeat:{disable:1},comp:{auto_max:0,defs_nm:"",defs_key:"%s",pin:0,buzz_q:0,vibe_q:0,auto_add:0,man_add:0,tel_base:0,'
        'tel_loc:0,tel_env:0,tz_offset:0},custom:{}}' % (NODE_NAME, LAT0, LON0, rng('prefs').randbytes(16).hex()))

    open(os.path.join(out, 'web_packets.bin'), 'wb').write(pk)
    open(os.path.join(out, 'web_stats.txt'), 'w').write(stats)

    hist = [
        {"c": "c:" + "ab" * 32, "m": {"id": "f1", "d": "o", "t": "fixture out", "ts": 1795750000, "st": "sent", "attempt": 0}},
        {"c": "c:" + "ab" * 32, "m": {"id": "f2", "d": "i", "t": "fixture in", "ts": 1795750100, "hops": 2}},
        {"c": "c:" + "ab" * 32, "m": {"id": "f1", "t": "fixture out (edited)"}},
        {"c": "c:" + "cd" * 32, "m": {"id": "g1", "d": "i", "t": "forgotten", "ts": 1795750200}},
        {"c": "c:" + "cd" * 32, "del": 1},
        {"c": "c:" + "ab" * 32, "fav": 1},
    ]
    open(os.path.join(out, 'web_history.jsonl'), 'w').write(''.join(json.dumps(h, separators=(',', ':')) + '\n' for h in hist))

    nodes, links = [], []
    for e in dirn:
        nodes.append([e['pub'].hex(), e['type'], e['name'], e['lat'], e['lon'], e['ts']])
        if e['prv'] is not None:
            hops = [rng('l' + e['pub'].hex()).randbytes(2) for _ in range(2)]
            raw = packet(4, 1, hops, advert_payload(e['pub'], e['prv'], e['ts'], e['type'], e['lat'], e['lon'], e['name']))
            links.append(e['pub'].hex() + ' ' + raw.hex())
    doc = {'ts': T_END - 3000, 'src': 'https://map.example.invalid/api/v1/nodes', 'center': [LAT0, LON0], 'km': 700.0,
           'total': 5000, 'nodes': nodes}
    open(os.path.join(out, 'web_directory.json'), 'w', encoding='utf8').write(json.dumps(doc, separators=(',', ':'), ensure_ascii=False))
    open(os.path.join(out, 'web_directory_links.txt'), 'w').write(''.join(l + '\n' for l in links))
    return w


def main():
    out = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(HERE, 'node')
    w = write(out)
    print('fixture written to %s: %d contacts, %d directory nodes' % (out, len(w['contacts']), len(w['dirn'])))


if __name__ == '__main__':
    main()
