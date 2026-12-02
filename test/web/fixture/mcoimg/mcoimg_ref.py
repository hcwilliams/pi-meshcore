#!/usr/bin/env python3
"""An independent reference reader for MCOimg, written from the upstream MCOimg v3 specification,
v4_spec.md (the raster-layer subset only) and CHANNEL_APP_DATA.md. It exists to check the test fixtures and to settle
what the specification leaves open (the viewing notes say which rule each fixture proves).
It is test tooling, not product code: the page has its own decoder in JavaScript.

  python3 -I mcoimg_ref.py            # decode every upstream fixture and compare (exit status = failures)

API (all pure functions; a decode never raises out of the public entry points):
  decode_v3(body) -> ('picture', img) | ('damaged', reason)
        img = {width, height, profile (name), pixels (list of palette refs; dynamic profiles: global512 indexes),
               transparent (ref or None)}
  decode_v4(body) -> ('picture', img) | ('unsupported', reason) | ('damaged', reason)
        img as above, composited; a pixel no layer covers on a transparent background is -1; transparent is None
  from_text(text) -> None (not a picture text) | (kind, img_or_reason, version)
  from_app_data(data) -> dict(kind, name, subtype, revision, img|reason)
  base91_decode(s) -> bytes | None
"""
import json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
PAL = json.load(open(os.path.join(HERE, 'palettes.json')))
PROFILES = PAL['profiles']
SIZES = [2, 4, 8, 16, 32, 64, 16, 32, 8, 8, 16, 32, 64, 128, 256, 512]
DYNAMIC = set(range(9, 16))
GRAY = {6, 7, 8}
ALGOS = ['rawGlobal', 'rawLocal', 'compactRle', 'compactSparse', 'biColorMask', 'rowRepeat', 'lzPixels', 'quadtree',
         'bitplanes', 'adaptiveBitplanes', 'directBitplanes', 'compactRowDelta', 'directRowDelta', 'rowDelta',
         'varUintRle', 'varUintSparse']
A = {n: i for i, n in enumerate(ALGOS)}
COMPACT_HEADER = {A['rawGlobal'], A['rawLocal'], A['biColorMask']}
BG_ALGOS = {A['compactSparse'], A['varUintSparse'], A['biColorMask']}
NO_SHARED = {A['rawGlobal'], A['directBitplanes'], A['directRowDelta']}
CONTAINERS = ['block', 'compactBlock', 'boundsBlock', 'compactBoundsBlock', 'regions', 'compactRegionsStream',
              'solidBackground', 'solidRects']
B91 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&()*+,./:;<=>?@[]^_`{|}~"'
B91_INDEX = {c: i for i, c in enumerate(B91)}


class Bad(Exception):
    """damaged"""


class Unsupported(Exception):
    pass


def bl(n):
    return n.bit_length() if n > 0 else 0


class Reader:
    def __init__(self, data, start_bit=0):
        self.d = data
        self.pos = start_bit
        self.end = len(data) * 8

    def bit(self):
        if self.pos >= self.end:
            raise Bad('truncated')
        b = (self.d[self.pos >> 3] >> (self.pos & 7)) & 1
        self.pos += 1
        return b

    def read(self, n):
        v = 0
        for k in range(n):
            v |= self.bit() << k
        return v

    def finish(self):
        """zero padding to the byte boundary and nothing after it"""
        while self.pos & 7:
            if self.bit():
                raise Bad('non-zero padding')
        if self.pos != self.end:
            raise Bad('trailing bytes')

    def pad_to_byte(self):
        while self.pos & 7:
            if self.bit():
                raise Bad('non-zero padding')
        return self.pos >> 3

    # ---- v3 integer primitives
    def bit_varuint(self):
        v = 0
        for i in range(5):
            b = self.read(8)
            v |= (b & 0x7F) << (7 * i)
            if not b & 0x80:
                return v
        raise Bad('bitVarUint longer than 5 bytes')

    def compact_uint(self):
        if not self.bit():
            return self.read(2)
        if not self.bit():
            return 4 + self.read(4)
        if not self.bit():
            return 20 + self.read(8)
        # The bitVarUint is the value itself, and any value is accepted here (the Dart reader, _V3BitReader.readCompactUint,
        # has no 'at least 276' rule; its writer only uses the escape from 276 up). Not covered by any upstream fixture.
        return self.bit_varuint()

    def range_compact(self, max_value):
        if max_value < 0:
            raise Bad('no room')
        if max_value <= 7:
            v = self.read(bl(max_value))
        else:
            v = self.compact_uint()
        if v > max_value:
            raise Bad('value above its maximum')
        return v

    def bounded_compact(self, max_value):
        if max_value < 0:
            raise Bad('no room')
        if max_value <= 7:
            v = self.read(bl(max_value))
        elif not self.bit():
            v = self.read(2)
        elif not self.bit():
            v = 4 + self.read(4)
        elif not self.bit():
            v = 20 + self.read(8)
        else:
            if max_value < 276:
                raise Bad('escape with a small maximum')
            v = 276 + self.read(bl(max_value - 276))
        if v > max_value:
            raise Bad('value above its maximum')
        return v

    # ---- v4 primitives (canonical forms enforced)
    def v4_varuint7(self):
        v = 0
        for i in range(5):
            b = self.read(8)
            if i > 0 and b == 0:
                raise Bad('leading zero group')
            v |= (b & 0x7F) << (7 * i)
            if not b & 0x80:
                return v
        raise Bad('varUint7 longer than 5 bytes')

    def v4_compact(self):
        if not self.bit():
            return self.read(2)
        if not self.bit():
            return 4 + self.read(4)
        if not self.bit():
            return 20 + self.read(8)
        v = self.v4_varuint7()
        if v <= 275:
            raise Bad('non-canonical bitCompactUint')
        return v


def read_dims(r):
    mode = r.read(2)
    if mode == 0:
        w = r.read(6) + 1
        return w, w
    if mode == 1:
        w, h = r.read(5) + 1, r.read(5) + 1
        if w == h:
            raise Bad('non-canonical dimensions')
        return w, h
    if mode == 2:
        w, h = r.read(6) + 1, r.read(6) + 1
        if w == h or (w <= 32 and h <= 32):
            raise Bad('non-canonical dimensions')
        return w, h
    general = r.bit()
    w = r.read(8) + 1
    if not general:
        if w <= 64:
            raise Bad('non-canonical dimensions')
        return w, w
    h = r.read(8) + 1
    if w == h or (w <= 64 and h <= 64):
        raise Bad('non-canonical dimensions')
    return w, h


# ================================================================ v3

class V3:
    def __init__(self, r, profile, width, height):
        self.r = r
        self.p = profile
        self.N = SIZES[profile]
        self.gb = bl(self.N - 1)
        self.W, self.H = width, height
        self.dyn = profile in DYNAMIC
        self.idx = PAL['dynamicIndices'][PROFILES[profile]] if self.dyn else None

    def out(self, ref):
        """profile-local reference -> what a decoder outputs"""
        return self.idx[ref] if self.dyn else ref

    def ref(self):
        v = self.r.read(self.gb)
        if v >= self.N:
            raise Bad('colour outside the profile')
        return v

    def white(self):
        return 0   # the profile white is local reference 0 in every profile (palettes.json "white"; dynamic idx[0] == 0)

    # ---- local palettes (returns profile-local references)
    def desc_length(self):
        if self.N <= 64:
            return self.r.read(self.gb) + 1
        if not self.r.bit():
            return self.r.read(6) + 1
        if not self.r.bit():
            return self.r.read(6) + 65
        if self.N <= 128:
            raise Bad('length escape for a small profile')
        n = self.r.read(bl(self.N - 129)) + 129
        if n > self.N:
            raise Bad('palette longer than the profile')
        return n

    def palette(self):
        r, N, gb = self.r, self.N, self.gb
        desc = None
        if N <= 64:
            if not r.bit():
                n = r.read(gb) + 1
                pal = [self.ref() for _ in range(n)]
                return self.check_pal(pal)
            desc = r.read(2)
        else:
            if not r.bit():
                n = r.read(6) + 1
            elif not r.bit():
                n = r.read(6) + 65
            elif not r.bit():
                n = r.read(8) + 129
            elif not r.bit():
                n = r.read(7) + 385
            else:
                desc = r.read(2)
            if desc is None:
                if n > N:
                    raise Bad('palette longer than the profile')
                return self.check_pal([self.ref() for _ in range(n)])
        if desc == 0:   # bitmap
            pal = [i for i in range(N) if r.bit()]
        elif desc == 1:   # sorted delta
            n = self.desc_length()
            pal = [self.ref()]
            for _ in range(n - 1):
                v = pal[-1] + r.compact_uint() + 1
                if v >= N:
                    raise Bad('colour outside the profile')
                pal.append(v)
        elif desc == 2:   # range runs
            runs = r.range_compact(N - 1) + 1
            pal = []
            for _ in range(runs):
                start = r.read(gb)
                length = r.compact_uint() + 1
                if start + length > N:
                    raise Bad('run outside the profile')
                if pal and start <= pal[-1]:
                    raise Bad('runs out of order')
                pal.extend(range(start, start + length))
        else:   # banked
            if PROFILES[self.p] != 'dynamicGlobal512':
                raise Bad('banked descriptor outside dynamicGlobal512')
            if not r.bit():   # bank bitmaps
                mask = r.read(8)
                pal = []
                for bank in range(8):
                    if mask >> bank & 1:
                        before = len(pal)
                        pal.extend(bank * 64 + i for i in range(64) if r.bit())
                        if len(pal) == before:
                            raise Bad('a selected bank with no colour')   # Dart: 'Bank bitmap palette contains an empty bank'
            else:   # ordered banked 8x64
                n = self.desc_length()
                if not r.bit():
                    if n > 64:
                        raise Bad('one bank holds 64')
                    bank = r.read(3)
                    pal = [bank * 64 + r.read(6) for _ in range(n)]
                else:
                    mask = r.read(8)
                    banks = [b for b in range(8) if mask >> b & 1]
                    if len(banks) < 2:
                        raise Bad('multiple banks need two')
                    if n > len(banks) * 64:
                        raise Bad('palette longer than its banks')
                    bits = bl(len(banks) - 1)
                    pal, used = [], set()
                    for _ in range(n):
                        bi = r.read(bits)
                        if bi >= len(banks):
                            raise Bad('bank index')
                        used.add(bi)
                        pal.append(banks[bi] * 64 + r.read(6))
                    if len(used) != len(banks):
                        raise Bad('a selected bank is unused')
        return self.check_pal(pal)

    def check_pal(self, pal):
        if not pal:
            raise Bad('empty palette')
        if len(set(pal)) != len(pal):
            raise Bad('duplicate palette colour')
        return pal

    # ---- scans
    @staticmethod
    def order(w, h, scan):
        if scan == 0:
            return [(x, y) for y in range(h) for x in range(w)]
        if scan == 1:
            return [(x, y) for x in range(w) for y in range(h)]
        if scan == 2:
            return [(x if y % 2 == 0 else w - 1 - x, y) for y in range(h) for x in range(w)]
        return [(x, y if x % 2 == 0 else h - 1 - y) for x in range(w) for y in range(h)]

    @staticmethod
    def row_len(w, h, scan):
        return w if scan in (0, 2) else h

    # ---- blocks: returns row-major values (output refs) of a w x h block
    def block(self, algo, w, h, scan, bg=None, own_bg=False, implicit_white=False, shared=None):
        """bg: inherited background (local ref) or None; own_bg: a full-image block that writes its own background"""
        r = self.r
        if algo > 15:
            raise Bad('unknown algorithm')
        if algo in BG_ALGOS and own_bg:
            bg = self.white() if implicit_white else self.ref()
        n = w * h
        if algo in (A['directBitplanes'], A['directRowDelta']) and not (self.p in GRAY or self.dyn):
            raise Bad('direct algorithm for a profile that is not grayscale or dynamic')
        if algo == A['quadtree'] and scan != 0:
            raise Bad('quadtree with a scan that is not h')

        def pal():
            return shared if shared is not None else self.palette()

        if algo == A['rawGlobal']:
            seq = [self.ref() for _ in range(n)]
            return self.place(seq, w, h, scan)
        if shared is not None and algo in NO_SHARED:
            raise Bad('an algorithm without a local palette in a shared-palette region')   # Dart: 'cannot use a shared region palette'
        if algo == A['biColorMask']:
            fg = shared[self.local(len(shared))] if shared is not None else self.ref()
            if shared is not None and fg == bg:
                raise Bad('shared biColorMask foreground equals the background')
            seq = [fg if r.bit() else bg for _ in range(n)]
            return self.place(seq, w, h, scan)
        if algo in (A['compactSparse'], A['varUintSparse']):
            p = pal()
            if shared is None and bg in p:
                raise Bad('the background in a sparse palette')
            lb = bl(len(p) - 1)
            seq = [bg] * n
            pos = 0
            if algo == A['compactSparse']:
                count = r.bounded_compact(n - 1) + 1
                for _ in range(count):
                    if pos >= n:
                        raise Bad('sparse segment beyond the block')
                    pos += r.bounded_compact(n - pos - 1)
                    c = self.lidx(p, lb)
                    if shared is not None and c == bg:
                        raise Bad('shared sparse segment with the background colour')
                    length = r.bounded_compact(n - pos - 1) + 1
                    seq[pos:pos + length] = [c] * length
                    pos += length
            else:
                count = r.bit_varuint()
                if count < 1 or count > n:
                    raise Bad('varUintSparse segment count')   # Dart: segmentCount <= 0 is invalid
                for _ in range(count):
                    skip = r.bit_varuint()
                    if skip > n - pos:
                        raise Bad('sparse skip beyond the block')
                    pos += skip
                    if pos >= n:
                        raise Bad('sparse segment beyond the block')
                    c = self.lidx(p, lb)
                    if shared is not None and c == bg:
                        raise Bad('shared sparse segment with the background colour')
                    length = r.bit_varuint()
                    if length < 1 or pos + length > n:
                        raise Bad('sparse segment beyond the block')
                    seq[pos:pos + length] = [c] * length
                    pos += length
            return self.place(seq, w, h, scan)
        if algo == A['quadtree']:
            p = pal()
            lb = bl(len(p) - 1)
            out = [None] * n

            def node(x, y, ww, hh):
                if r.bit():
                    c = self.lidx(p, lb)
                    for yy in range(y, y + hh):
                        for xx in range(x, x + ww):
                            out[yy * w + xx] = c
                    return
                if ww == 1 and hh == 1:
                    raise Bad('split of a single pixel')
                if ww == 1:
                    t = hh // 2
                    node(x, y, 1, t)
                    node(x, y + t, 1, hh - t)
                elif hh == 1:
                    lw = ww // 2
                    node(x, y, lw, 1)
                    node(x + lw, y, ww - lw, 1)
                else:
                    lw, t = ww // 2, hh // 2
                    node(x, y, lw, t)
                    node(x + lw, y, ww - lw, t)
                    node(x, y + t, lw, hh - t)
                    node(x + lw, y + t, ww - lw, hh - t)
            node(0, 0, w, h)
            return [self.out(v) for v in out]
        if algo == A['directBitplanes']:
            vals = self.adaptive_planes(n, self.gb)
            for v in vals:
                if v >= self.N:
                    raise Bad('colour outside the profile')
            return self.place(vals, w, h, scan)
        if algo == A['directRowDelta']:
            vals = self.compact_row_delta(w, h, scan, self.gb, self.N, self.p in GRAY)
            return self.place(vals, w, h, scan)
        # the remaining algorithms all start with a local palette
        p = pal()
        lb = bl(len(p) - 1)
        if algo == A['rawLocal']:
            seq = [self.lidx(p, lb) for _ in range(n)]
        elif algo in (A['compactRle'], A['varUintRle']):
            seq = []
            while len(seq) < n:
                c = self.lidx(p, lb)
                if algo == A['compactRle']:
                    run = r.bounded_compact(n - len(seq) - 1) + 1
                else:
                    run = r.bit_varuint()
                    if run < 1 or run > n - len(seq):
                        raise Bad('run beyond the block')
                seq.extend([c] * run)
        elif algo == A['lzPixels']:
            seq = []
            while len(seq) < n:
                if not r.bit():
                    k = r.range_compact(n - len(seq) - 1) + 1
                    seq.extend(self.lidx(p, lb) for _ in range(k))
                else:
                    dist = r.range_compact(len(seq) - 1) + 1
                    k = r.range_compact(n - len(seq) - 3) + 3
                    for _ in range(k):
                        seq.append(seq[-dist])
        elif algo == A['bitplanes']:
            idx = [0] * n
            for plane in range(lb):
                if not r.bit():
                    bits = [r.bit() for _ in range(n)]
                else:
                    bits = self.rle_bits(n, lambda rem: r.range_compact(rem - 1) + 1)
                for i in range(n):
                    idx[i] |= bits[i] << plane
            seq = [self.lcheck(p, v) for v in idx]
        elif algo == A['adaptiveBitplanes']:
            seq = [self.lcheck(p, v) for v in self.adaptive_planes(n, lb)]
        elif algo == A['rowRepeat']:
            L = self.row_len(w, h, scan)
            rows = n // L
            seq = [self.lidx(p, lb) for _ in range(L)]
            for _ in range(rows - 1):
                if r.bit():
                    seq.extend(seq[-L:])
                else:
                    seq.extend(self.lidx(p, lb) for _ in range(L))
        elif algo == A['rowDelta']:
            seq = [self.lcheck(p, v) for v in self.row_delta(w, h, scan, lb)]
        elif algo == A['compactRowDelta']:
            seq = [self.lcheck(p, v) for v in self.compact_row_delta(w, h, scan, lb, len(p), False)]
        else:
            raise Bad('unknown algorithm')
        return self.place_local(seq, p, w, h, scan)

    def local(self, n):
        v = self.r.read(bl(n - 1))
        if v >= n:
            raise Bad('local index outside the palette')
        return v

    def lidx(self, p, lb):
        v = self.r.read(lb)
        if v >= len(p):
            raise Bad('local index outside the palette')
        return p[v]

    def lcheck(self, p, v):
        if v >= len(p):
            raise Bad('local index outside the palette')
        return p[v]

    def place(self, seq, w, h, scan):
        out = [None] * (w * h)
        for (x, y), v in zip(self.order(w, h, scan), seq):
            out[y * w + x] = self.out(v)
        return out

    def place_local(self, seq, p, w, h, scan):
        return self.place(seq, w, h, scan)

    def rle_bits(self, n, run_fn):
        r = self.r
        b = r.bit()
        bits = []
        while len(bits) < n:
            k = run_fn(n - len(bits))
            if k < 1 or k > n - len(bits):
                raise Bad('run beyond the block')
            bits.extend([b] * k)
            b ^= 1
        return bits

    def short_run(self, rem):
        r = self.r
        if not r.bit():
            k = 1
        elif not r.bit():
            k = 2
        elif not r.bit():
            k = 3
        else:
            k = r.range_compact(rem - 4) + 4
        if k > rem:
            raise Bad('run beyond the block')
        return k

    def sparse_positions(self, n):
        r = self.r
        count = r.range_compact(n - 1) + 1
        prev, pos = -1, []
        for i in range(count):
            remaining = count - i - 1
            gap = r.range_compact(n - prev - remaining - 2)
            prev = prev + gap + 1
            pos.append(prev)
        return pos

    def adaptive_planes(self, n, nbits):
        r = self.r
        vals = [0] * n
        for plane in range(nbits):
            if not r.bit():
                bits = [r.bit() for _ in range(n)]
            elif not r.bit():
                bits = self.rle_bits(n, lambda rem: r.range_compact(rem - 1) + 1)
            elif not r.bit():
                bits = self.rle_bits(n, self.short_run)
            else:
                a, b = r.bit(), r.bit()
                if (a, b) == (0, 0):
                    bits = [0] * n
                elif (a, b) == (1, 0):
                    bits = [1] * n
                else:
                    fill = 0 if (a, b) == (0, 1) else 1
                    bits = [fill] * n
                    for q in self.sparse_positions(n):
                        bits[q] = 1 - fill
            for i in range(n):
                vals[i] |= bits[i] << plane
        return vals

    def predictor(self):
        r = self.r
        if not r.bit():
            return 0
        return 1 if not r.bit() else 2

    @staticmethod
    def predict(prev, pred):
        L = len(prev)
        if pred == 0:
            return list(prev)
        if pred == 1:
            return [prev[(x - 1) % L] for x in range(L)]
        return [prev[(x + 1) % L] for x in range(L)]

    def row_delta(self, w, h, scan, vb):
        r = self.r
        L = self.row_len(w, h, scan)
        R = (w * h) // L
        virtual, shift = r.bit(), r.bit()
        rows = []
        if not virtual:
            rows.append([r.read(vb) for _ in range(L)])
        xb = bl(L - 1)
        while len(rows) < R:
            prev = rows[-1] if rows else [0] * L
            first_virtual = not rows

            def pred():
                if not shift:
                    return 0
                pr = self.predictor()
                if pr and first_virtual:
                    raise Bad('shifted predictor on the virtual row')
                return pr
            op = r.read(2)
            if op == 0:
                rows.append([r.read(vb) for _ in range(L)])
            elif op == 1:
                rows.append(list(prev))
            elif op == 2:
                row = self.predict(prev, pred())
                count = r.read(bl(L))
                if count > L:
                    raise Bad('change count')
                last = -1
                for _ in range(count):
                    x = r.read(xb)
                    if x <= last or x >= L:
                        raise Bad('change positions')
                    last = x
                    row[x] = r.read(vb)
                rows.append(row)
            else:
                ext = r.read(2)
                if ext in (0, 2):
                    row = self.predict(prev, pred())
                    mask = [r.bit() for _ in range(L)]
                    if not any(mask):
                        raise Bad('empty mask')
                    if ext == 0:
                        for x in range(L):
                            if mask[x]:
                                row[x] = r.read(vb)
                    else:
                        v = r.read(vb)
                        for x in range(L):
                            if mask[x]:
                                row[x] = v
                    rows.append(row)
                elif ext == 1:
                    row = self.predict(prev, pred())
                    segs = r.read(xb) + 1
                    end = 0
                    for _ in range(segs):
                        s = r.read(xb)
                        k = r.read(xb) + 1
                        if s < end or s + k > L:
                            raise Bad('segments')
                        for x in range(s, s + k):
                            row[x] = r.read(vb)
                        end = s + k
                    rows.append(row)
                else:
                    k = r.range_compact(R - len(rows) - 2) + 2
                    rows.extend([list(prev) for _ in range(k)])   # on the virtual row: rows of zeros (Dart allows it)
        return [v for row in rows for v in row]

    def compact_row_delta(self, w, h, scan, vb, nvals, gray_direct):
        r = self.r
        L = self.row_len(w, h, scan)
        R = (w * h) // L
        virtual = r.bit()
        rows = []
        if not virtual:
            rows.append([r.read(vb) for _ in range(L)])
        while len(rows) < R:
            prev = rows[-1] if rows else [0] * L
            first_virtual = not rows
            op = r.read(3)
            if op == 0:
                rows.append(list(prev))   # on the virtual row: a row of zeros (Dart allows it)
                continue
            if op == 1:
                rows.append([r.read(vb) for _ in range(L)])
                continue
            if op == 6:
                k = r.range_compact(R - len(rows) - 2) + 2
                rows.extend([list(prev) for _ in range(k)])
                continue
            pr = self.predictor()
            if pr and first_virtual:
                raise Bad('shifted predictor on the virtual row')
            row = self.predict(prev, pr)
            if op == 7:
                rows.append(row)
                continue
            resid = r.bit() if gray_direct else 0

            def value(x):
                if not resid:
                    v = r.read(vb)
                    if v >= nvals:
                        raise Bad('value outside the palette')
                    return v
                code = r.compact_uint() + 1
                delta = (code + 1) // 2 if code & 1 else -(code // 2)
                v = row[x] + delta
                if v < 0 or v >= nvals:
                    raise Bad('residual outside the profile')
                return v

            def gap_positions():
                count = r.range_compact(L - 1) + 1
                prevx, out = -1, []
                for i in range(count):
                    remaining = count - i - 1
                    gap = r.range_compact(L - prevx - remaining - 2)
                    prevx = prevx + 1 + gap
                    out.append(prevx)
                return out
            if op == 2:
                xs = gap_positions()
                vals = [value(x) for x in xs]
                for x, v in zip(xs, vals):
                    row[x] = v
            elif op == 3:
                xs = gap_positions()
                v = value(xs[0])   # ONE value (or residual against the prediction at the first position) for them all
                for x in xs:
                    row[x] = v
            elif op == 4:
                count = r.range_compact(L - 1) + 1
                end, xs = 0, []
                for i in range(count):
                    remaining = count - i - 1
                    s = end + r.range_compact(L - end - remaining - 1)
                    k = r.range_compact(L - s - remaining - 1) + 1
                    xs.extend(range(s, s + k))
                    end = s + k
                vals = [value(x) for x in xs]
                for x, v in zip(xs, vals):
                    row[x] = v
            else:   # 5 trimmed mask
                s = r.range_compact(L - 1)
                span = r.range_compact(L - s - 1) + 1
                xs = [s + i for i in range(span) if r.bit()]
                if not xs:
                    raise Bad('empty mask')
                vals = [value(x) for x in xs]
                for x, v in zip(xs, vals):
                    row[x] = v
            rows.append(row)
        if len(rows) != R:
            raise Bad('too many rows')
        out = [v for row in rows for v in row]
        for v in out:
            if v >= nvals:
                raise Bad('value outside the palette')
        return out

    # ---- geometry
    def geom8(self):
        r = self.r
        x, y, w, h = r.read(8), r.read(8), r.read(8) + 1, r.read(8) + 1
        if x + w > self.W or y + h > self.H:
            raise Bad('rectangle outside the image')
        return x, y, w, h

    def geomc(self):
        r = self.r
        x = r.read(bl(self.W - 1))
        y = r.read(bl(self.H - 1))
        if x >= self.W or y >= self.H:
            raise Bad('rectangle outside the image')
        w = r.read(bl(self.W - x - 1)) + 1
        h = r.read(bl(self.H - y - 1)) + 1
        if x + w > self.W or y + h > self.H:
            raise Bad('rectangle outside the image')
        return x, y, w, h

    def signed(self):
        e = self.r.compact_uint()
        return (e + 1) // 2 * -1 if e & 1 else e // 2

    def paint(self, img, x, y, w, h, vals):
        for yy in range(h):
            for xx in range(w):
                img[(y + yy) * self.W + x + xx] = vals[yy * w + xx]


def _decode_v3(body, info=None):
    if len(body) < 2:
        raise Bad('too short')
    r = Reader(body, 8)   # the nonce is ignored
    header = r.read(8)
    profile, scan, iw, transp = header & 15, (header >> 4) & 3, (header >> 6) & 1, header >> 7
    W, H = read_dims(r)
    cc = r.read(8)
    container, ctx = cc >> 5, cc & 31
    d = V3(r, profile, W, H)
    if container >= 4 and scan != 0:
        raise Bad('%s needs the horizontal scan' % CONTAINERS[container])   # Dart: _validateTopLevelScan
    transparent = d.out(d.ref()) if transp else None
    img = None
    if container in (0, 1):
        algo = ctx
        if algo > 15:
            raise Bad('unknown algorithm')
        if container == 0 and algo in COMPACT_HEADER:
            raise Bad('a compact-header algorithm in a block')
        if container == 1 and (algo not in COMPACT_HEADER or scan != 0):
            raise Bad('compactBlock with another algorithm or scan')
        if iw and algo not in BG_ALGOS:
            raise Bad('implicit white without a background')
        img = d.block(algo, W, H, scan, own_bg=True, implicit_white=bool(iw))
    elif container in (2, 3):
        algo = ctx
        if algo > 15:
            raise Bad('unknown algorithm')
        bg = d.white() if iw else d.ref()
        x, y, w, h = d.geom8() if container == 2 else d.geomc()
        bscan = scan
        if container == 3 and algo in COMPACT_HEADER:
            if scan != 0:
                raise Bad('compact-header algorithm with a scan that is not h')
        vals = d.block(algo, w, h, bscan, bg=bg)
        img = [d.out(bg)] * (W * H)
        d.paint(img, x, y, w, h, vals)
    elif container in (4, 5):
        count = ctx + 1
        bg = d.white() if iw else d.ref()
        img = [d.out(bg)] * (W * H)
        if container == 4:
            for _ in range(count):
                x, y, w, h = d.geom8()
                algo = r.read(5)
                if algo > 15:
                    raise Bad('unknown algorithm')
                rscan = 0 if algo in COMPACT_HEADER else r.read(2)
                d.paint(img, x, y, w, h, d.block(algo, w, h, rscan, bg=bg))
        else:
            common, delta, shared_flag = r.bit(), r.bit(), r.bit()
            hybrid = False
            calgo = cscan = None
            if common:
                calgo = r.read(5)
                if calgo == 31:
                    hybrid = True
                    calgo = r.read(5)
                if calgo > 15:
                    raise Bad('unknown algorithm')
                cscan = 0 if calgo in COMPACT_HEADER else r.read(2)
            shared = d.palette() if shared_flag else None
            prev = None
            for i in range(count):
                if delta and prev is not None:
                    x, y = prev[0] + d.signed(), prev[1] + d.signed()
                    w, h = prev[2] + d.signed(), prev[3] + d.signed()
                    if x < 0 or y < 0 or w < 1 or h < 1 or x + w > W or y + h > H:
                        raise Bad('rectangle outside the image')
                else:
                    x, y, w, h = d.geomc()
                prev = (x, y, w, h)
                if common and (not hybrid or not r.bit()):
                    algo, rscan = calgo, cscan
                else:
                    algo = r.read(5)
                    if algo > 15:
                        raise Bad('unknown algorithm')
                    rscan = 0 if algo in COMPACT_HEADER else r.read(2)
                sp = shared   # rawGlobal, directBitplanes, directRowDelta are damaged with a shared palette (block())
                d.paint(img, x, y, w, h, d.block(algo, w, h, rscan, bg=bg, shared=sp))
    elif container == 6:
        if iw:
            if ctx:
                raise Bad('context bits with implicit white')
            colour = d.white()
        else:
            colour = ctx
            if d.gb > 5:
                colour |= r.read(d.gb - 5) << 5
            if colour >= d.N:
                raise Bad('colour outside the profile')
        img = [d.out(colour)] * (W * H)
    else:
        bg = d.white() if iw else d.ref()
        pal = d.palette()
        count = (ctx | (r.bit() << 5)) + 1
        img = [d.out(bg)] * (W * H)
        lb = bl(len(pal) - 1)
        for _ in range(count):
            x, y, w, h = d.geomc()
            c = d.out(d.lidx(pal, lb))
            d.paint(img, x, y, w, h, [c] * (w * h))
    if info is not None:
        info['bits'] = r.pos   # where the image data ends: the rest of the last byte is padding
    r.finish()
    return {'width': W, 'height': H, 'profile': PROFILES[profile], 'pixels': img, 'transparent': transparent}


def v3_padding_bits(body):
    """how many padding bits a valid v3 body ends with"""
    info = {}
    _decode_v3(bytes(body), info)
    return len(body) * 8 - info['bits']


def decode_v3(body):
    try:
        return 'picture', _decode_v3(bytes(body))
    except Bad as e:
        return 'damaged', str(e)
    except (IndexError, ValueError, RecursionError) as e:   # a reader bug: treat as damage, but say so
        return 'damaged', 'internal: %r' % e


# ================================================================ v4 (raster layers only)

def margin(size):
    return min(16, max(1, -(-size // 8)))


def coord_bits(size):
    return max(1, bl(size + 2 * margin(size) - 1))


def _decode_v4(body):
    if len(body) < 2:
        raise Bad('too short')
    r = Reader(body, 8)
    mode = r.read(2)
    if mode != 1:
        raise Unsupported('mode %d' % mode)
    profile = r.read(4)
    W, H = read_dims(r)
    N = SIZES[profile]
    pbits = max(1, bl(N - 1))
    dyn = profile in DYNAMIC
    out = (lambda v: PAL['dynamicIndices'][PROFILES[profile]][v]) if dyn else (lambda v: v)
    if r.bit():
        if r.bit():
            v = r.read(pbits)
            if v >= N:
                raise Bad('colour outside the profile')
            bg = out(v)
        else:
            bg = -1
    else:
        bg = 0   # the profile white
    img = [bg] * (W * H)
    layers = 0
    while True:
        op = r.read(4)
        if op == 0:
            break
        if op != 15:
            raise Unsupported('vector opcode %d' % op)
        ext = r.read(4)
        if ext == 15:
            raise Unsupported('second escape %d' % r.read(4))
        if ext != 14:
            raise Unsupported('extended opcode %d' % ext)
        xs, ys = r.read(coord_bits(W)), r.read(coord_bits(H))
        if xs >= W + 2 * margin(W) or ys >= H + 2 * margin(H):
            raise Bad('spare coordinate code')
        ox, oy = xs - margin(W), ys - margin(H)
        high = r.read(4)
        n = r.v4_compact()
        if n < 2:
            raise Bad('raster payload shorter than 2 bytes')
        if r.pos + 8 * n > r.end:
            raise Bad('truncated')
        payload = bytes(r.read(8) for _ in range(n))
        kind, lay = decode_v3(bytes([0, (high << 4) | profile]) + payload)
        if kind != 'picture':
            raise Bad('raster layer: ' + lay)
        if lay['profile'] != PROFILES[profile]:
            raise Bad('layer profile differs')
        layers += 1
        lw, lh, t = lay['width'], lay['height'], lay['transparent']
        for yy in range(lh):
            for xx in range(lw):
                X, Y = ox + xx, oy + yy
                if 0 <= X < W and 0 <= Y < H:
                    v = lay['pixels'][yy * lw + xx]
                    if t is None or v != t:
                        img[Y * W + X] = v
    if not layers:
        raise Bad('mixed document without a raster layer')
    at = r.pad_to_byte()
    tail = body[at:]
    if tail:
        flags = tail[0]
        if flags & 0xFC:
            raise Unsupported('transport tail flags %#x' % flags)
        if not flags:
            raise Bad('empty transport tail')
        i = 1
        if flags & 1:
            v, k = 0, 0
            while True:
                if i >= len(tail) or k >= 5:
                    raise Bad('target name length')
                b = tail[i]
                i += 1
                if k > 0 and b == 0:
                    raise Bad('non-canonical target name length')
                v |= (b & 0x7F) << (7 * k)
                k += 1
                if not b & 0x80:
                    break
            if v == 0 or i + v > len(tail):
                raise Bad('target name')
            try:
                tail[i:i + v].decode('utf8')
            except UnicodeDecodeError:
                raise Bad('target name is not UTF-8')
            i += v
        if flags & 2:
            if i + 4 > len(tail):
                raise Bad('reply timestamp')
            i += 4
        if i != len(tail):
            raise Bad('bytes after the transport tail')
    return {'width': W, 'height': H, 'profile': PROFILES[profile], 'pixels': img, 'transparent': None}


def decode_v4(body):
    try:
        return 'picture', _decode_v4(bytes(body))
    except Unsupported as e:
        return 'unsupported', str(e)
    except Bad as e:
        return 'damaged', str(e)


# ================================================================ text and envelopes

def base91_decode(s):
    out = bytearray()
    v, q, nb = -1, 0, 0
    for ch in s:
        if ch not in B91_INDEX:
            return None
        c = B91_INDEX[ch]
        if v < 0:
            v = c
        else:
            v += c * 91
            q |= v << nb
            nb += 13 if (v & 8191) > 88 else 14
            while nb > 7:
                out.append(q & 0xFF)
                q >>= 8
                nb -= 8
            v = -1
    if v >= 0:
        out.append((q | (v << nb)) & 0xFF)
    return bytes(out)


def text_version(text):
    t = text.strip()
    if not t.startswith('im') or ':' not in t:
        return None
    colon = t.index(':')
    digits, rest = t[2:colon], t[colon + 1:]
    if not (1 <= len(digits) <= 2) or not all('0' <= ch <= '9' for ch in digits):
        return None
    if not rest or any(ch not in B91_INDEX for ch in rest):
        return None
    v = int(digits)
    return v if v <= 15 else None


def from_text(text):
    v = text_version(text)
    if v is None:
        return None
    if v not in (3, 4):
        return ('unsupported', 'version %d' % v, v)
    data = base91_decode(text.strip()[text.strip().index(':') + 1:])
    if not data:
        return ('damaged', 'empty', v)
    if v == 3:
        if data[0] != 0x13:
            return ('damaged', 'not a v3 payload', v)
        k, x = decode_v3(data[1:])
        return (k, x, v)
    k, x = decode_v4(data)
    return (k, x, v)


def from_app_data(data):
    data = bytes(data)
    res = {'kind': 'other', 'name': None, 'subtype': None, 'revision': None}
    n, i = 0, 0
    for k in range(5):
        if i >= len(data):
            return res
        b = data[i]
        i += 1
        n |= (b & 0x7F) << (7 * k)
        if not b & 0x80:
            if k > 0 and (b & 0x7F) == 0:
                return res
            break
    else:
        return res
    if i + n >= len(data):   # the name and at least the subtype byte
        return res
    try:
        name = data[i:i + n].decode('utf8')
    except UnicodeDecodeError:
        return res
    sv = data[i + n]
    body = data[i + n + 1:]
    res.update(name=name, subtype=sv >> 4, revision=sv & 15)
    if sv >> 4 != 1:
        return res
    if sv & 15 == 3:
        k, x = decode_v3(body)
    elif sv & 15 == 4:
        k, x = decode_v4(body)
    else:
        k, x = 'unsupported', 'revision %d' % (sv & 15)
    res['kind'] = k
    res['img' if k == 'picture' else 'reason'] = x
    return res


# ================================================================ self-check against the upstream fixtures

def main():
    import base64
    fails = 0
    for fname in ('v3-js-decoder-fixtures.json', 'v3-js-encoder-fixtures.json'):
        for f in json.load(open(os.path.join(HERE, fname)))['fixtures']:
            want = {'width': f['width'], 'height': f['height'], 'profile': f['paletteProfile'], 'pixels': f['pixels'],
                    'transparent': f.get('transparentColor')}
            body = base64.b64decode(f['bodyBase64'])
            app = base64.b64decode(f['appPayloadBase64'])
            got = [decode_v3(body), ('picture', None) if app[0] != 0x13 else decode_v3(app[1:]), from_text(f['text'])[:2]]
            for form, (k, img) in zip(('body', 'app', 'text'), got):
                if k != 'picture' or img != want:
                    fails += 1
                    print('FAIL %s %s (%s %s): %s' % (fname[:10], f['name'], f.get('container'), f.get('algorithm'), img if k != 'picture' else 'different image'))
                    if k == 'picture':
                        print('   got ', img['pixels'], img['transparent'])
                        print('   want', want['pixels'], want['transparent'])
                    break
    print('fixtures checked, %d failures' % fails)
    sys.exit(fails)


if __name__ == '__main__':
    main()
