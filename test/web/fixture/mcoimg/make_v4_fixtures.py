#!/usr/bin/env python3
"""Builds v4-raster-fixtures.json: MCOimg v4 "mixed" documents made of RASTER_LAYER commands, written bit by bit
from v4_spec.md ("Canonical document", "Dimensions", "Integer primitives", "Raster layers", "Transport tail") with a
writer of its own, plus the negative cases the page must classify. A few extra v3 bodies (larger sizes) come from a
minimal v3 writer here (spec_default.md "Minimal compatible encoder", solidBackground, solidRects).

  python3 -I make_v4_fixtures.py        # writes v4-raster-fixtures.json, v3-extra-fixtures.json and v3-padding.json, then checks them

Every expected picture is composited here from the source images (not from a decoder) and then compared with what
mcoimg_ref.py reads back from the bytes (two independent paths); the expected kind of each negative case is checked
the same way. Fixture fields:
  name, note, kind ('picture' | 'unsupported' | 'damaged'), bodyHex (v4 body: nonce + document [+ tail]),
  text ('im4:' + Base91(body)), appDataHex (0x0120 application data: varuint name length, "Ann", 0x14, body),
  and for pictures width, height, profile, pixels (row-major palette refs; -1 = transparent, nothing drawn)
"""
import base64, json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mcoimg_ref as ref   # only to check what was written

PROFILES = ref.PROFILES
SIZES = ref.SIZES
B91 = ref.B91


def bl(n):
    return n.bit_length() if n > 0 else 0


class W:
    def __init__(self):
        self.bits = []

    def put(self, v, n):
        for k in range(n):
            self.bits.append((v >> k) & 1)
        return self

    def bytes(self):
        b = bytearray((len(self.bits) + 7) // 8)
        for i, bit in enumerate(self.bits):
            b[i >> 3] |= bit << (i & 7)
        return bytes(b)

    def varuint7(self, v):   # whole bytes at the current bit position, shortest form
        while True:
            b = v & 0x7F
            v >>= 7
            self.put(b | (0x80 if v else 0), 8)
            if not v:
                return self

    def compact(self, v):    # v4 bitCompactUint
        if v < 4:
            return self.put(0, 1).put(v, 2)
        if v < 20:
            return self.put(1, 1).put(0, 1).put(v - 4, 4)
        if v < 276:
            return self.put(1, 1).put(1, 1).put(0, 1).put(v - 20, 8)
        return self.put(7, 3).varuint7(v)


def dims(w, width, height):
    if width == height and width <= 64:
        w.put(0, 2).put(width - 1, 6)
    elif max(width, height) <= 32:
        w.put(1, 2).put(width - 1, 5).put(height - 1, 5)
    elif max(width, height) <= 64:
        w.put(2, 2).put(width - 1, 6).put(height - 1, 6)
    else:
        w.put(3, 2).put(0 if width == height else 1, 1).put(width - 1, 8)
        if width != height:
            w.put(height - 1, 8)


def b91(data):
    out, q, nb = [], 0, 0
    for byte in data:
        q |= byte << nb
        nb += 8
        if nb > 13:
            v = q & 8191
            if v > 88:
                q >>= 13
                nb -= 13
            else:
                v = q & 16383
                q >>= 14
                nb -= 14
            out.append(B91[v % 91])
            out.append(B91[v // 91])
    if nb:
        out.append(B91[q % 91])
        if nb > 7 or q > 90:
            out.append(B91[q // 91])
    return ''.join(out)


def margin(size):
    return min(16, max(1, -(-size // 8)))


def cbits(size):
    return max(1, bl(size + 2 * margin(size) - 1))


# ---------------------------------------------------------------- v3 sources

def v3_header(nonce, profile, width, height, container, ctx, scan=0, iw=0, transparent=None):
    w = W().put(nonce, 8).put((0x80 if transparent is not None else 0) | (iw << 6) | (scan << 4) | profile, 8)
    dims(w, width, height)
    w.put((container << 5) | ctx, 8)
    if transparent is not None:
        w.put(transparent, bl(SIZES[profile] - 1))
    return w


def v3_raw_global(profile, width, height, pixels, nonce=0x21, transparent=None):
    """compactBlock + rawGlobal (fixed profiles only here: refs are the pixels)"""
    w = v3_header(nonce, profile, width, height, 1, 0, transparent=transparent)
    for p in pixels:
        w.put(p, bl(SIZES[profile] - 1))
    return w.bytes()


def v3_solid(profile, width, height, colour, nonce=0x22):
    gb = bl(SIZES[profile] - 1)
    w = v3_header(nonce, profile, width, height, 6, colour & 31)
    if gb > 5:
        w.put(colour >> 5, gb - 5)
    return w.bytes()


def v3_solid_rects(profile, width, height, bg, rects, nonce=0x23):
    """solidRects: rects = [(x, y, w, h, colour)], flat local palette in first-use order"""
    gb = bl(SIZES[profile] - 1)
    pal = []
    for r in rects:
        if r[4] not in pal:
            pal.append(r[4])
    w = v3_header(nonce, profile, width, height, 7, (len(rects) - 1) & 31)
    w.put(bg, gb)
    w.put(0, 1).put(len(pal) - 1, gb)   # flat palette (profiles of up to 64 colours)
    for c in pal:
        w.put(c, gb)
    w.put((len(rects) - 1) >> 5, 1)
    lb = bl(len(pal) - 1)
    for (x, y, rw, rh, c) in rects:
        w.put(x, bl(width - 1)).put(y, bl(height - 1)).put(rw - 1, bl(width - x - 1)).put(rh - 1, bl(height - y - 1))
        w.put(pal.index(c), lb)
    img = [bg] * (width * height)
    for (x, y, rw, rh, c) in rects:
        for yy in range(y, y + rh):
            for xx in range(x, x + rw):
                img[yy * width + xx] = c
    return w.bytes(), img


def v3_image_of(body, width, height, profile, pixels, transparent=None):
    return {'body': body, 'width': width, 'height': height, 'profile': profile, 'pixels': pixels, 'transparent': transparent}


# ---------------------------------------------------------------- v4 writer

def layer_bits(w, doc_w, doc_h, ox, oy, v3body, length=None):
    w.put(15, 4).put(14, 4)
    w.put(ox + margin(doc_w), cbits(doc_w)).put(oy + margin(doc_h), cbits(doc_h))
    w.put(v3body[1] >> 4, 4)
    payload = v3body[2:]
    w.compact(len(payload) if length is None else length)
    for b in payload:
        w.put(b, 8)


def v4_doc(width, height, profile, layers, bg='white', nonce=0x5A, mode=1, before_end=None, tail=b'', pad=0):
    """layers: [(ox, oy, v3body)]; bg: 'white' | 'transparent' | colour ref"""
    w = W().put(mode, 2).put(profile, 4)
    dims(w, width, height)
    if bg == 'white':
        w.put(0, 1)
    elif bg == 'transparent':
        w.put(1, 1).put(0, 1)
    else:
        w.put(1, 1).put(1, 1).put(bg, max(1, bl(SIZES[profile] - 1)))
    for (ox, oy, body) in layers:
        layer_bits(w, width, height, ox, oy, body)
    if before_end:
        before_end(w)
    w.put(0, 4)   # END
    doc = w.bytes()
    if pad:
        used = len(w.bits) % 8
        if used == 0:
            raise SystemExit('no padding bits to spoil')
        doc = doc[:-1] + bytes([doc[-1] | (1 << used)])
    return bytes([nonce]) + doc + tail


def composite(width, height, profile, layers, bg='white'):
    base = 0 if bg == 'white' else -1 if bg == 'transparent' else bg
    if bg not in ('white', 'transparent') and profile in ref.DYNAMIC:
        base = ref.PAL['dynamicIndices'][PROFILES[profile]][bg]
    img = [base] * (width * height)
    for (ox, oy, src) in layers:
        for y in range(src['height']):
            for x in range(src['width']):
                X, Y = ox + x, oy + y
                v = src['pixels'][y * src['width'] + x]
                if 0 <= X < width and 0 <= Y < height and (src['transparent'] is None or v != src['transparent']):
                    img[Y * width + X] = v
    return img


def main():
    up = {f['name']: f for f in json.load(open(os.path.join(HERE, 'v3-js-decoder-fixtures.json')))['fixtures']}
    up.update({f['name']: f for f in json.load(open(os.path.join(HERE, 'v3-js-encoder-fixtures.json')))['fixtures']})

    def src(name):
        f = up[name]
        return v3_image_of(base64.b64decode(f['bodyBase64']), f['width'], f['height'], PROFILES.index(f['paletteProfile']),
                           f['pixels'], f.get('transparentColor'))

    # extra v3 sources for the larger dimension modes
    extra = []
    s40x10_px = [((x // 5) + (y // 2)) % 8 for y in range(10) for x in range(40)]
    s40x10 = v3_image_of(v3_raw_global(2, 40, 10, s40x10_px), 40, 10, 2, s40x10_px)
    s100_body, s100_px = v3_solid_rects(3, 100, 100, 0, [(10, 10, 30, 20, 4), (50, 40, 50, 60, 9), (0, 99, 100, 1, 2)])
    s100 = v3_image_of(s100_body, 100, 100, 3, s100_px)
    s200x80_body, s200x80_px = v3_solid_rects(5, 200, 80, 7, [(0, 0, 200, 10, 20), (190, 70, 10, 10, 63)])
    s200x80 = v3_image_of(s200x80_body, 200, 80, 5, s200x80_px)
    s64_body = v3_solid(5, 64, 64, 45)
    s64 = v3_image_of(s64_body, 64, 64, 5, [45] * 4096)
    s3x3_px = [1, 2, 3, 4, 5, 6, 7, 0, 1]
    s3x3 = v3_image_of(v3_raw_global(2, 3, 3, s3x3_px, transparent=7), 3, 3, 2, s3x3_px, 7)
    s2x2_px = [6, 6, 6, 6]
    s2x2 = v3_image_of(v3_raw_global(2, 2, 2, s2x2_px), 2, 2, 2, s2x2_px)
    for name, s in (('raw40x10-master8', s40x10), ('rects100x100-master16', s100), ('rects200x80-master64', s200x80),
                    ('solid64x64-master64', s64), ('raw3x3-master8-transparent7', s3x3)):
        extra.append({'name': name, 'bodyBase64': base64.b64encode(s['body']).decode(),
                      'appPayloadBase64': base64.b64encode(b'\x13' + s['body']).decode(), 'text': 'im3:' + b91(b'\x13' + s['body']),
                      'width': s['width'], 'height': s['height'], 'paletteProfile': PROFILES[s['profile']],
                      'pixels': s['pixels'], 'transparentColor': s['transparent']})

    out = []

    def add(name, note, body, kind, img=None):
        rec = {'name': name, 'note': note, 'kind': kind, 'bodyHex': body.hex(), 'text': 'im4:' + b91(body),
               'appDataHex': (bytes([3]) + b'Ann' + b'\x14' + body).hex()}
        if img:
            rec.update(img)
        out.append(rec)

    def wrap(name, note, s, nonce=0x5A, tail=b''):
        """as MeshCore One sends a v3 picture on a channel: one layer at (0,0), the v3 size, transparent background if
        the image has a transparent colour"""
        bg = 'transparent' if s['transparent'] is not None else 'white'
        body = v4_doc(s['width'], s['height'], s['profile'], [(0, 0, s['body'])], bg=bg, nonce=nonce, tail=tail)
        add(name, note, body, 'picture', {'width': s['width'], 'height': s['height'], 'profile': PROFILES[s['profile']],
                                         'pixels': composite(s['width'], s['height'], s['profile'], [(0, 0, s)], bg)})

    wrap('wrap-rawGlobal-4x2', 'dimension mode 1 (non-square up to 32), master4', src('rawGlobal'))
    wrap('wrap-quadtree-2x2', 'dimension mode 0 (square up to 64)', src('quadtree'))
    wrap('wrap-regions-16x12-master16', 'mode 1, a compactRegionsStream body from the encoder fixtures', src('master16-regions-high'))
    wrap('wrap-dynamic8-10x8', 'dynamic profile: pixels are global512 indexes', src('dynamic-global8-high'))
    wrap('wrap-raw40x10', 'dimension mode 2 (non-square up to 64), 150-byte payload (110+8 form of the length)', s40x10)
    wrap('wrap-solid64x64', 'mode 0 at its largest (64x64), master64 solidBackground with the high colour bits', s64)
    wrap('wrap-rects100x100', 'dimension mode 3 extended square', s100)
    wrap('wrap-rects200x80', 'dimension mode 3 extended rectangle', s200x80)
    wrap('wrap-transparent-8x8', 'v3 with transparent colour 0: transparent background, those pixels are -1', src('master8-transparent-normal'))
    wrap('wrap-transparent-solid', 'every pixel is the transparent colour: all -1', src('transparentSolid'))
    wrap('wrap-tail-target', 'transport tail: flags 1, target name "Bob"', src('rawGlobal'), tail=b'\x01\x03Bob')
    wrap('wrap-tail-both', 'transport tail: flags 3, target name "Zoë" (UTF-8) and a reply timestamp', src('rawGlobal'),
         tail=b'\x03\x04' + 'Zoë'.encode() + (1764150000).to_bytes(4, 'little'))
    wrap('wrap-tail-timestamp', 'transport tail: flags 2, a reply timestamp only', src('quadtree'), tail=b'\x02' + (1).to_bytes(4, 'little'))

    # two layers, an offset origin, clipping, background override colours
    lay = [(0, 0, s2x2), (1, 1, s3x3), (6, -1, s3x3), (-1, 6, s3x3)]
    body = v4_doc(8, 8, 2, [(x, y, s['body']) for x, y, s in lay], bg=5)
    add('layers-offset-clipped', 'master8 8x8, background colour 5; a 2x2 layer at (0,0), then a 3x3 layer with transparent colour 7 at (1,1), '
        '(6,-1) and (-1,6) (the overscan margin of an 8-cell axis is 1): clipped at the edges, colour-7 pixels leave what is below',
        body, 'picture', {'width': 8, 'height': 8, 'profile': 'master8', 'pixels': composite(8, 8, 2, lay, 5)})
    lay = [(2, 1, s3x3)]
    body = v4_doc(6, 5, 2, [(2, 1, s3x3['body'])], bg='transparent')
    add('layer-on-transparent', 'master8 6x5 transparent background; one 3x3 layer at (2,1): uncovered cells and colour 7 are -1',
        body, 'picture', {'width': 6, 'height': 5, 'profile': 'master8', 'pixels': composite(6, 5, 2, lay, 'transparent')})
    lay = [(0, 0, s2x2)]
    body = v4_doc(4, 3, 2, [(0, 0, s2x2['body'])])
    add('layer-smaller-white', 'master8 4x3, no background override (profile white); a 2x2 layer at the origin',
        body, 'picture', {'width': 4, 'height': 3, 'profile': 'master8', 'pixels': composite(4, 3, 2, lay)})
    dyn = src('dynamic-global8-high')
    lay = [(0, 0, dyn)]
    body = v4_doc(12, 9, 9, [(0, 0, dyn['body'])], bg=4)
    add('dynamic-bg-override', 'dynamicGlobal8 12x9 with background colour id 4 (mapped to its global512 index); a 10x8 layer',
        body, 'picture', {'width': 12, 'height': 9, 'profile': 'dynamicGlobal8', 'pixels': composite(12, 9, 9, lay, 4)})

    # ---- negative cases
    rg = src('rawGlobal')
    one = [(0, 0, rg['body'])]

    def neg(name, note, body, kind):
        add(name, note, body, kind)

    neg('vector-dot', 'a DOT (opcode 4) after the layer: vector content', v4_doc(4, 2, 1, one, before_end=lambda w: w.put(4, 4).put(3, cbits(4)).put(2, cbits(2))), 'unsupported')
    neg('vector-mode-dot', 'mode 0 (vector): one DOT', bytes([1]) + (lambda w: (dims(w, 4, 4), w.put(0, 1).put(4, 4).put(2, cbits(4)).put(2, cbits(4)).put(0, 4), w.bytes())[2])(W().put(0, 2).put(2, 4)), 'unsupported')
    neg('vector-mode-empty', 'mode 0 (vector) with nothing but END', bytes([1]) + (lambda w: (dims(w, 4, 4), w.put(0, 1).put(0, 4), w.bytes())[2])(W().put(0, 2).put(2, 4)), 'unsupported')
    neg('text-figure', 'a TEXT command (15, 15, 0) after the layer', v4_doc(4, 2, 1, one, before_end=lambda w: w.put(15, 4).put(15, 4).put(0, 4)), 'unsupported')
    neg('group-command', 'a GROUP command (15, 13) after the layer', v4_doc(4, 2, 1, one, before_end=lambda w: w.put(15, 4).put(13, 4)), 'unsupported')
    neg('mode-2', 'mode 2 (reserved raster mode)', v4_doc(4, 2, 1, one, mode=2), 'unsupported')
    neg('mode-3', 'mode 3 (reserved)', v4_doc(4, 2, 1, one, mode=3), 'unsupported')
    neg('tail-unknown-flag', 'transport tail flag bit 2 (reserved)', v4_doc(4, 2, 1, one, tail=b'\x04'), 'unsupported')
    neg('nonzero-padding', 'a set bit in the padding after END', v4_doc(4, 2, 1, one, pad=1), 'damaged')
    neg('mixed-without-layer', 'mode 1 with no raster layer', v4_doc(4, 2, 1, []), 'damaged')
    short = W().put(1, 2).put(1, 4)
    dims(short, 4, 2)
    short.put(0, 1)
    short.put(15, 4).put(14, 4).put(margin(4), cbits(4)).put(margin(2), cbits(2)).put(rg['body'][1] >> 4, 4).compact(1).put(rg['body'][2], 8).put(0, 4)
    neg('payload-length-1', 'a raster payload of one byte', bytes([7]) + short.bytes(), 'damaged')
    neg('profile-mismatch', 'a master4 v3 body inside a master8 document: read as master8, it does not decode', v4_doc(4, 2, 2, one), 'damaged')
    full = v4_doc(4, 2, 1, one)
    neg('truncated', 'the last byte missing', full[:-1], 'damaged')
    neg('nonce-only', 'a body of one byte (the nonce)', full[:1], 'damaged')
    neg('tail-zero-flags', 'a transport tail with no field (flags 0)', v4_doc(4, 2, 1, one, tail=b'\x00'), 'damaged')
    neg('tail-extra-bytes', 'bytes after the last tail field', v4_doc(4, 2, 1, one, tail=b'\x02\x01\x02\x03\x04\x05'), 'damaged')
    neg('tail-empty-name', 'a target name of length 0', v4_doc(4, 2, 1, one, tail=b'\x01\x00'), 'damaged')
    bad_dims = W().put(1, 2).put(1, 4).put(1, 2).put(3, 5).put(3, 5)   # mode 1 with 4x4: mode 0 is shorter
    bad_dims.put(0, 1)
    layer_bits(bad_dims, 4, 4, 0, 0, rg['body'])
    bad_dims.put(0, 4)
    neg('noncanonical-dims', 'a 4x4 document written with dimension mode 1', bytes([9]) + bad_dims.bytes(), 'damaged')
    spare = W().put(1, 2).put(1, 4)
    dims(spare, 4, 2)
    spare.put(0, 1).put(15, 4).put(14, 4).put(6, cbits(4)).put(1, cbits(2))   # 4 + 2*1 = 6 codes: 6 is a spare code
    spare.put(rg['body'][1] >> 4, 4).compact(len(rg['body']) - 2)
    for b in rg['body'][2:]:
        spare.put(b, 8)
    spare.put(0, 4)
    neg('spare-coordinate', 'an origin x code of 6 for a width of 4 (valid codes 0..5)', bytes([9]) + spare.bytes(), 'damaged')
    nc = W().put(1, 2).put(1, 4)
    dims(nc, 4, 2)
    nc.put(0, 1).put(15, 4).put(14, 4).put(margin(4), cbits(4)).put(margin(2), cbits(2)).put(rg['body'][1] >> 4, 4)
    nc.put(7, 3).varuint7(len(rg['body']) - 2)   # the escape form for a small number
    for b in rg['body'][2:]:
        nc.put(b, 8)
    nc.put(0, 4)
    neg('noncanonical-length', 'payloadLength written in the 111 + varuint form although it is small', bytes([9]) + nc.bytes(), 'damaged')
    spoilt = bytearray(rg['body'])
    spoilt[-1] |= 0x80   # a set padding bit inside the v3 payload
    neg('layer-damaged', 'the embedded v3 body has a set padding bit', v4_doc(4, 2, 1, [(0, 0, bytes(spoilt))]), 'damaged')

    # ---- check every case against the reader (independent of how the expectations were made)
    fails = 0
    for rec in out:
        body = bytes.fromhex(rec['bodyHex'])
        kind, img = ref.decode_v4(body)
        t = ref.from_text(rec['text'])
        a = ref.from_app_data(bytes.fromhex(rec['appDataHex']))
        ok = kind == rec['kind'] and t[0] == kind and a['kind'] == kind and a['name'] == 'Ann' and (a['subtype'], a['revision']) == (1, 4)
        if ok and kind == 'picture':
            want = {k: rec[k] for k in ('width', 'height', 'profile', 'pixels')}
            ok = {k: img[k] for k in want} == want and img['transparent'] is None and t[1] == img and a['img'] == img
        if not ok:
            fails += 1
            print('FAIL', rec['name'], kind, img if kind != 'picture' else '', t[0], a['kind'])
    for e in extra:
        kind, img = ref.decode_v3(base64.b64decode(e['bodyBase64']))
        if kind != 'picture' or img['pixels'] != e['pixels'] or img['width'] != e['width'] or img['transparent'] != e['transparentColor']:
            fails += 1
            print('FAIL extra', e['name'], img)
    with open(os.path.join(HERE, 'v4-raster-fixtures.json'), 'w') as f:
        json.dump({'schema': 1, 'generator': 'make_v4_fixtures.py', 'fixtures': out}, f, indent=1)
        f.write('\n')
    padding = {}
    for fname in ('v3-js-decoder-fixtures.json', 'v3-js-encoder-fixtures.json'):
        for f in json.load(open(os.path.join(HERE, fname)))['fixtures']:
            padding[f['name']] = ref.v3_padding_bits(base64.b64decode(f['bodyBase64']))
    for e in extra:
        padding[e['name']] = ref.v3_padding_bits(base64.b64decode(e['bodyBase64']))
    with open(os.path.join(HERE, 'v3-padding.json'), 'w') as f:
        json.dump({'note': 'number of zero padding bits at the end of each v3 fixture body (setting any of them must give damaged)', 'padding': padding}, f, indent=0)
        f.write('\n')
    with open(os.path.join(HERE, 'v3-extra-fixtures.json'), 'w') as f:
        json.dump({'schema': 1, 'generator': 'make_v4_fixtures.py (minimal v3 writer)', 'fixtures': extra}, f)
        f.write('\n')
    print('%d v4 cases (%d pictures), %d extra v3 bodies, %d failures' % (len(out), sum(r['kind'] == 'picture' for r in out), len(extra), fails))
    sys.exit(fails)


if __name__ == '__main__':
    main()
