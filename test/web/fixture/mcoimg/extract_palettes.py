#!/usr/bin/env python3
"""Extract the normative MCOimg palette tables from the upstream Dart sources into palettes.json.

  python3 -I extract_palettes.py <mcoimg_palette.dart> <mcoimg_dynamic_palettes.dart> [out.json]

The Dart files are those of the upstream MCOimg reference implementation (MIT). This script only reads them as
text: it takes every `static const List<Color> NAME = [...]` and `static const List<int> NAME = [...]` literal,
with // comments removed, and writes

  fixed:   {mono, master4, master8, master16, master32, master64, grayscale8, grayscale16, grayscale32}: [[r,g,b], ...]
  global512: [[r,g,b] x 512]
  dynamicIndices: {dynamicGlobal8, ..., dynamicGlobal512}: [global512 index, ...]   (profile-local id -> global index)
  profiles: the 16 profile names in wire-id order (PaletteProfile.index)
  white / black: per profile, the palette reference of the white / black colour as a decoder outputs it (for a
                 dynamic profile that is a global512 index), as MCOImagePalette.whiteIndexFor / blackIndexFor give it

Every colour in the sources has alpha 255; the script refuses anything else. Counts are checked: fixed
2,4,8,16,32,64,8,16,32; global512 512; dynamic 8,16,32,64,128,256,512 (and 512 the identity).
"""
import json, re, sys

FIXED = {'mono': 2, 'master4': 4, 'master8': 8, 'master16': 16, 'master32': 32, 'master64': 64,
         'grayscale8': 8, 'grayscale16': 16, 'grayscale32': 32}
DYN = {'dynamicGlobal8': 8, 'dynamicGlobal16': 16, 'dynamicGlobal32': 32, 'dynamicGlobal64': 64,
       'dynamicGlobal128': 128, 'dynamicGlobal256': 256, 'dynamicGlobal512': 512}
PROFILES = ['mono', 'master4', 'master8', 'master16', 'master32', 'master64', 'grayscale16', 'grayscale32', 'grayscale8',
            'dynamicGlobal8', 'dynamicGlobal16', 'dynamicGlobal32', 'dynamicGlobal64', 'dynamicGlobal128',
            'dynamicGlobal256', 'dynamicGlobal512']


def strip_comments(src):
    return re.sub(r'//[^\n]*', '', src)


def lists(src, elem):
    out = {}
    for m in re.finditer(r'static const List<%s> (\w+) = \[(.*?)\];' % elem, src, re.S):
        out[m.group(1)] = m.group(2)
    return out


def colours(body):
    res = []
    for m in re.finditer(r'Color\(0x([0-9a-fA-F]{8})\)|Color\.fromARGB\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)', body):
        if m.group(1):
            v = int(m.group(1), 16)
            a, r, g, b = v >> 24, (v >> 16) & 255, (v >> 8) & 255, v & 255
        else:
            a, r, g, b = (int(m.group(i)) for i in range(2, 6))
        if a != 255:
            raise SystemExit('a colour with alpha %d' % a)
        res.append([r, g, b])
    # nothing else may be in the list
    rest = re.sub(r'Color\(0x[0-9a-fA-F]{8}\)|Color\.fromARGB\([^)]*\)|[\s,]', '', body)
    if rest:
        raise SystemExit('unexpected text in a colour list: %r' % rest[:80])
    return res


def ints(body):
    rest = re.sub(r'[\d\s,]', '', body)
    if rest:
        raise SystemExit('unexpected text in an index list: %r' % rest[:80])
    return [int(x) for x in re.findall(r'\d+', body)]


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    fixed_src = strip_comments(open(sys.argv[1], encoding='utf8').read())
    dyn_src = strip_comments(open(sys.argv[2], encoding='utf8').read())
    out_path = sys.argv[3] if len(sys.argv) > 3 else 'palettes.json'
    fl = lists(fixed_src, 'Color')
    fixed = {}
    for name, n in FIXED.items():
        fixed[name] = colours(fl[name])
        if len(fixed[name]) != n:
            raise SystemExit('%s has %d colours, want %d' % (name, len(fixed[name]), n))
    dl = lists(dyn_src, 'Color')
    g512 = colours(dl['global512'])
    if len(g512) != 512:
        raise SystemExit('global512 has %d colours' % len(g512))
    il = lists(dyn_src, 'int')
    dyn = {}
    for name, n in DYN.items():
        idx = ints(il[name + 'Indices'])
        if len(idx) != n:
            raise SystemExit('%s has %d entries, want %d' % (name, len(idx), n))
        if len(set(idx)) != n or min(idx) < 0 or max(idx) > 511:
            raise SystemExit('%s: duplicate or out-of-range entries' % name)
        dyn[name] = idx
    if dyn['dynamicGlobal512'] != list(range(512)):
        raise SystemExit('dynamicGlobal512 is not the identity')

    def find(profile, rgb):
        if profile in FIXED:
            return fixed[profile].index(rgb)
        for gi in dyn[profile]:
            if g512[gi] == rgb:
                return gi
        raise SystemExit('%s has no %r' % (profile, rgb))
    white = {p: find(p, [255, 255, 255]) for p in PROFILES}
    black = {p: find(p, [0, 0, 0]) for p in PROFILES}
    doc = {
        'source': 'HDDen MCO Advanced lib/helpers/mcoimg_palette.dart and mcoimg_dynamic_palettes.dart (MIT), extracted by extract_palettes.py',
        'profiles': PROFILES,
        'fixed': fixed,
        'global512': g512,
        'dynamicIndices': dyn,
        'white': white,
        'black': black,
    }
    with open(out_path, 'w') as f:
        json.dump(doc, f, separators=(',', ':'))
        f.write('\n')
    print('fixed', {k: len(v) for k, v in fixed.items()})
    print('global512', len(g512), 'dynamic', {k: len(v) for k, v in dyn.items()})
    print('white', white)
    print('black', black)


if __name__ == '__main__':
    main()
