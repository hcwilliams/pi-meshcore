#!/usr/bin/env python3
"""Reads back what the page's MCOimg encoder made, with the independent reference reader (mcoimg_ref.py), and checks
that it only uses wire constructs an upstream fixture proves (the MCOimg sending rules).

  python3 -I check_encoded.py encoded.json      # exit status = number of failed cases

encoded.json (written by page/mcoimgsend.js through the harness, see run_page.py):
  {"cases": [{"name", "width", "height", "profile", "pixels": [...], "bodyHex",
              "text" (optional: the im3: text made from it), "appHex" + "sender" (optional: the 0x0120 envelope)}]}

For each case: the body decodes to exactly the pixels (transparent None); the text and the envelope, when given, decode
to the same picture (and the envelope gives the sender's name); and the decoder took only allowed paths:
  - containers: compactBlock (rawGlobal, rawLocal, biColorMask), block (compactRle, compactSparse, rowRepeat, lzPixels,
    bitplanes, adaptiveBitplanes, varUintRle, varUintSparse), compactBoundsBlock (any of those), solidBackground;
  - no transparent colour; implicit white only with compactBoundsBlock or solidBackground;
  - local palettes only in profiles of at most 64 colours, flat or as a bitmap (descriptor 0);
  - no compactUint / rangeCompactUint / boundedCompactUint escape (a value of 276 or more), every bitVarUint one byte;
  - adaptive short-RLE runs of 1 to 3 only (no escape); solidBackground only where the colour fits the context (<= 5 bits).
Prints one line per case: "PASS <name>" or "FAIL <name>: <why>", then "checked N, failed F".
"""
import json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mcoimg_ref as R

ALLOWED = {
    0: {R.A[n] for n in ('compactRle', 'compactSparse', 'rowRepeat', 'lzPixels', 'bitplanes', 'adaptiveBitplanes', 'varUintRle', 'varUintSparse')},
    1: {R.A[n] for n in ('rawGlobal', 'rawLocal', 'biColorMask')},
}
ALLOWED[3] = ALLOWED[0] | ALLOWED[1]


class Trace:
    """Wraps the reference reader's primitives for the duration of one decode and records what was used."""

    def __init__(self):
        self.bad = []

    def __enter__(self):
        t = self
        self.saved = (R.Reader.compact_uint, R.Reader.bounded_compact, R.Reader.bit_varuint, R.V3.palette, R.V3.short_run)
        oc, ob, ov, op, osr = self.saved

        def compact_uint(r):
            v = oc(r)
            if v >= 276:
                t.bad.append('a compactUint escape (%d)' % v)
            return v

        def bounded_compact(r, m):
            v = ob(r, m)
            if v >= 276:
                t.bad.append('a boundedCompactUint escape (%d)' % v)
            return v

        def bit_varuint(r):
            p0 = r.pos
            v = ov(r)
            if r.pos - p0 != 8:
                t.bad.append('a bitVarUint of %d bytes' % ((r.pos - p0) // 8))
            return v

        def palette(d):
            p0, data = d.r.pos, d.r.d
            bit = lambda p: (data[p >> 3] >> (p & 7)) & 1
            if d.N > 64:
                t.bad.append('a local palette in a profile of %d colours' % d.N)
            elif bit(p0) and (bit(p0 + 1) | bit(p0 + 2) << 1) != 0:
                t.bad.append('palette descriptor %d' % (bit(p0 + 1) | bit(p0 + 2) << 1))
            return op(d)

        def short_run(d, rem):
            k = osr(d, rem)
            if k > 3:
                t.bad.append('a short-RLE escape (run %d)' % k)
            return k

        R.Reader.compact_uint, R.Reader.bounded_compact, R.Reader.bit_varuint, R.V3.palette, R.V3.short_run = \
            compact_uint, bounded_compact, bit_varuint, palette, short_run
        return self

    def __exit__(self, *a):
        R.Reader.compact_uint, R.Reader.bounded_compact, R.Reader.bit_varuint, R.V3.palette, R.V3.short_run = self.saved


def header_problems(body):
    """What the header and the container byte say, checked against the allowed set."""
    out = []
    if len(body) < 4:
        return ['shorter than 4 bytes']
    hdr = body[1]
    profile, scan, iw, tr = hdr & 15, (hdr >> 4) & 3, (hdr >> 6) & 1, hdr >> 7
    r = R.Reader(body, 16)
    try:
        R.read_dims(r)
        cc = r.read(8)
    except R.Bad as e:
        return ['header: %s' % e]
    cont, ctx = cc >> 5, cc & 31
    if tr:
        out.append('a transparent colour')
    if cont == 6:
        if R.bl(R.SIZES[profile] - 1) > 5:
            out.append('solidBackground in a profile whose colours need more than 5 bits')
    elif cont in ALLOWED:
        if ctx not in ALLOWED[cont]:
            out.append('%s with %s' % (R.CONTAINERS[cont], R.ALGOS[ctx] if ctx < 16 else ctx))
        if iw and cont != 3:
            out.append('implicit white in %s' % R.CONTAINERS[cont])
    else:
        out.append('container %s' % R.CONTAINERS[cont])
    return out


def check(case):
    want = {'width': case['width'], 'height': case['height'], 'profile': case['profile'], 'pixels': case['pixels'], 'transparent': None}
    body = bytes.fromhex(case['bodyHex'])
    probs = header_problems(body)
    with Trace() as t:
        kind, img = R.decode_v3(body)
    if kind != 'picture':
        return 'the reference reader says %s: %s' % (kind, img)
    if img != want:
        diff = [i for i, (a, b) in enumerate(zip(img['pixels'], want['pixels'])) if a != b][:5]
        return 'another picture: %dx%d %s, first differing pixels %s' % (img['width'], img['height'], img['profile'], diff)
    probs += sorted(set(t.bad))
    if 'text' in case:
        res = R.from_text(case['text'])
        if not res or res[0] != 'picture' or res[1] != want or res[2] != 3:
            return 'the im3: text does not read back as the picture: %r' % (res[:1] if res else None,)
    if 'appHex' in case:
        res = R.from_app_data(bytes.fromhex(case['appHex']))
        if res['kind'] != 'picture' or res.get('img') != want or (res['subtype'], res['revision']) != (1, 3):
            return 'the envelope does not read back as the picture: %s %s' % (res['kind'], res.get('reason', ''))
        if res['name'] != case.get('sender'):
            return 'the envelope names %r, not %r' % (res['name'], case.get('sender'))
    return '; '.join(probs) if probs else None


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    cases = json.load(open(sys.argv[1], encoding='utf8'))['cases']
    fails = 0
    for c in cases:
        try:
            why = check(c)
        except Exception as e:   # a broken case is a failure, never a crash of the whole check
            why = 'checker error: %r' % e
        if why:
            fails += 1
            print('FAIL %s: %s' % (c.get('name'), why))
        else:
            print('PASS %s' % c.get('name'))
    print('checked %d, failed %d' % (len(cases), fails))
    sys.exit(min(fails, 100))


if __name__ == '__main__':
    main()
