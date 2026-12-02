// MCOimg pictures in the page: the decoder (v3 complete, v4 raster layers
// only), Base91, the 0x0120 envelope, the RGBA a picture is drawn with, and where pictures show: channel data lines
// (dt 288), picture texts in direct and channel messages, incoming and outgoing, placeholders, previews, unread, the
// antenna tag. The expected data comes from fixture/mcoimg/: the upstream fixtures (unchanged), palettes.json (taken
// mechanically from the Dart tables), and the v4 / extra v3 cases built by make_v4_fixtures.py and checked there
// against an independent reader (mcoimg_ref.py).
const MF = (n) => JSON.parse(T.fixture('mcoimg/' + n));
const PAL = MF('palettes.json');
const V3UP = MF('v3-js-decoder-fixtures.json').fixtures, V3ENC = MF('v3-js-encoder-fixtures.json').fixtures, V3X = MF('v3-extra-fixtures.json').fixtures;
const V3ALL = V3UP.concat(V3ENC, V3X);
const V4 = MF('v4-raster-fixtures.json').fixtures;
const PADDING = MF('v3-padding.json').padding;
const b64 = (s) => Uint8Array.from(Buffer.from(s, 'base64'));
const unhex = (h) => Uint8Array.from(Buffer.from(h, 'hex'));
const hexOf = (b) => Buffer.from(b).toString('hex');
const cat = (...parts) => { const a = []; for (const p of parts) a.push(...p); return Uint8Array.from(a); };
const utf8 = (s) => Uint8Array.from(Buffer.from(s, 'utf8'));
const PUBLIC_FNS = ['mcoimgDecodeV3', 'mcoimgDecodeV4', 'mcoimgFromText', 'mcoimgFromAppData', 'mcoimgRgba', 'mcoimgBase91Decode', 'mcoimgSummary'];
const have = () => { for (const n of PUBLIC_FNS) T.ok(eval('typeof ' + n) === 'function', n + ' is not a function of the page (the picture feature is not there)'); };
const ARR = (x) => (x == null ? x : Array.from(x));
// the parts of a result the tests compare
const picOf = (r) => (r && r.kind === 'picture' ? { kind: r.kind, width: r.width, height: r.height, profile: r.profile, pixels: ARR(r.pixels), transparent: r.transparent } : { kind: r && r.kind });
const want3 = (f) => ({ kind: 'picture', width: f.width, height: f.height, profile: f.paletteProfile, pixels: f.pixels, transparent: f.transparentColor == null ? null : f.transparentColor });
const want4 = (f) => (f.kind === 'picture' ? { kind: 'picture', width: f.width, height: f.height, profile: f.profile, pixels: f.pixels, transparent: null } : { kind: f.kind });
// a 0x0120 envelope: varuint name length, name, subtype/revision byte, body
const varuint = (n) => { const out = []; do { let b = n & 0x7F; n = Math.floor(n / 128); if (n) b |= 0x80; out.push(b); } while (n); return out; };
const envelope = (name, sv, body) => { const nb = utf8(name); return cat(varuint(nb.length), nb, [sv], body); };

// Base91 per spec_default.md "Text fallback" (a test-side encoder, to build texts)
const B91A = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!#$%&()*+,./:;<=>?@[]^_`{|}~"';
function b91(bytes) {
  let q = 0, nb = 0, out = '';
  for (const byte of bytes) {
    q |= byte << nb; nb += 8;
    if (nb > 13) {
      let v = q & 8191;
      if (v > 88) { q >>= 13; nb -= 13; } else { v = q & 16383; q >>= 14; nb -= 14; }
      out += B91A[v % 91] + B91A[Math.floor(v / 91)];
    }
  }
  if (nb) { out += B91A[q % 91]; if (nb > 7 || q > 90) out += B91A[Math.floor(q / 91)]; }
  return out;
}
// LSB-first bit writer, for hand-made bodies
function bits() {
  const a = [];
  const w = { put(v, n) { for (let k = 0; k < n; k++) a.push(Math.floor(v / 2 ** k) % 2); return w; }, bytes() { const b = new Uint8Array(Math.ceil(a.length / 8)); a.forEach((x, i) => { b[i >> 3] |= x << (i & 7); }); return b; } };
  return w;
}
// the colour a palette reference stands for (dynamic profiles: the references are global512 indexes)
const rgbOf = (profile, ref) => (PAL.fixed[profile] ? PAL.fixed[profile][ref] : PAL.global512[ref]);
function expectRgba(p) {
  const out = [];
  for (const v of p.pixels) {
    if (v === -1 || (p.transparent != null && v === p.transparent)) out.push(0, 0, 0, 0);
    else out.push(...rgbOf(p.profile, v), 255);
  }
  return out;
}
const timed = (fn) => { const t = Date.now(); const v = fn(); return [v, Date.now() - t]; };

const TEXT = {
  unsupported: 'This picture is in a format this page cannot show yet.',
  damaged: 'This picture arrived damaged and cannot be shown.',
  other: (s, r) => 'Received data this page cannot show (0x0120 MCO Advanced, subtype ' + s + ' version ' + r + ').',
  otherBare: 'Received data this page cannot show (0x0120 MCO Advanced).',
};

// ---------------------------------------------------------------- API and palettes

T.test('mcoimg: the public functions and the palette tables are there', async () => {
  have();
  T.ok(typeof MCOIMG_PALETTES === 'object' && MCOIMG_PALETTES, 'MCOIMG_PALETTES');
});

T.test('mcoimg: the palette tables are exactly the Dart ones (9 fixed profiles, Dynamic Global 512, the dynamic index tables)', async () => {
  T.ok(eval('typeof MCOIMG_PALETTES') === 'object', 'MCOIMG_PALETTES is not there (the picture feature is not there)');
  const P = MCOIMG_PALETTES;
  T.eq(Array.from(P.profiles), PAL.profiles, 'profile names in wire order');
  const rows = (t) => Array.from(t, (c) => Array.from(c));
  for (const name of Object.keys(PAL.fixed)) T.eq(rows(P.fixed[name]), PAL.fixed[name], name);
  T.eq(Object.keys(P.fixed).sort(), Object.keys(PAL.fixed).sort(), 'exactly the nine fixed profiles');
  T.eq(Object.values(PAL.fixed).map((t) => t.length), [2, 4, 8, 16, 32, 64, 8, 16, 32]);
  T.eq(rows(P.global512), PAL.global512, 'global512');
  T.eq(P.global512.length, 512);
  for (const name of Object.keys(PAL.dynamicIndices)) T.eq(Array.from(P.dynamicIndices[name]), PAL.dynamicIndices[name], name);
  T.eq(Object.keys(P.dynamicIndices).sort(), Object.keys(PAL.dynamicIndices).sort());
  T.eq(Object.values(PAL.dynamicIndices).map((t) => t.length), [8, 16, 32, 64, 128, 256, 512]);
});

// ---------------------------------------------------------------- v3: the upstream fixtures, three ways in

T.test('mcoimg: every upstream v3 fixture (39 decoder + 6 encoder) and the 5 extra bodies decode exactly from the body', async () => {
  have();
  T.eq(V3UP.length + V3ENC.length, 45);
  for (const f of V3ALL) T.eq(picOf(mcoimgDecodeV3(b64(f.bodyBase64))), want3(f), f.name + ' (' + f.container + ' ' + f.algorithm + ')');
});

T.test('mcoimg: ... from the im3: text, and from a 0x0120 envelope holding the app payload (0x13 | body)', async () => {
  have();
  for (const f of V3ALL) {
    const t = mcoimgFromText(f.text);
    T.ok(t, f.name + ': the text is a picture text');
    T.eq(picOf(t), want3(f), f.name + ' text');
    T.eq(t.version, 3, f.name + ' version');
    const app = b64(f.appPayloadBase64);
    T.eq(app[0], 0x13);
    const a = mcoimgFromAppData(cat([3], utf8('Bob'), app));
    T.eq([a.name, a.subtype, a.revision], ['Bob', 1, 3], f.name + ' envelope');
    T.eq(picOf(a), want3(f), f.name + ' app data');
  }
});

T.test('mcoimg: Base91 decoding: the upstream texts give the upstream app payloads; edge cases; foreign characters refused', async () => {
  have();
  for (const f of V3ALL) T.eq(ARR(mcoimgBase91Decode(f.text.slice(4))), ARR(b64(f.appPayloadBase64)), f.name);
  const cases = [['', []], ['A', [0]], ['AA', [0]], ['B', [1]], ['BA', [1]], ['"', [90]], ['""', [88]], ['fPNKd', [116, 101, 115, 116]], ['~~~~', [252, 159, 255]],
    ['>OwJh>Io0Tv!8PE', Array.from(utf8('Hello World!'))]];
  for (const [s, b] of cases) T.eq(ARR(mcoimgBase91Decode(s)), b, JSON.stringify(s));
  for (const s of ['abc def', 'abc\'', 'ab-c', 'a\\b', 'é', 'ab\n']) T.eq(mcoimgBase91Decode(s), null, JSON.stringify(s));
  // every byte value, both ways round (the encoder is the test's own, per the spec)
  const all = Uint8Array.from({ length: 256 }, (_, i) => i);
  T.eq(ARR(mcoimgBase91Decode(b91(all))), ARR(all));
  let seed = 7;
  for (let n = 0; n < 60; n++) {
    const b = Uint8Array.from({ length: n * 3 + 1 }, () => (seed = (seed * 1103515245 + 12345) >>> 0) >>> 24);
    T.eq(ARR(mcoimgBase91Decode(b91(b))), ARR(b), 'random ' + n);
  }
});

// ---------------------------------------------------------------- text recognition

T.test('mcoimg: which texts are picture texts: im<1-2 digits, 0..15>:<Base91>, trimmed; prose stays text', async () => {
  have();
  const f = V3UP[0], body = f.text.slice(4);
  for (const s of ['im2: on my way', 'im3: ' + body, 'im3:', 'im:' + body, 'im123:' + body, 'im16:' + body, 'IM3:' + body, 'Im3:' + body, 'hello im3:' + body,
    'im3:' + body + ' and more', 'im3 :' + body, 'im-3:' + body, 'im3' + body, 'image: ' + body, 'im3:' + body + '\'', '']) {
    T.eq(mcoimgFromText(s), null, JSON.stringify(s) + ' is not a picture text');
  }
  T.eq(picOf(mcoimgFromText('  ' + f.text + ' \n')), want3(f), 'surrounding white space is trimmed');
  T.eq(picOf(mcoimgFromText('im03:' + body)), want3(f), 'two digits');
  for (const [s, v] of [['im2:abc', 2], ['im5:AAAA', 5], ['im0:A', 0], ['im15:Hello', 15], ['im1:' + body, 1]]) {
    const r = mcoimgFromText(s);
    T.eq([r && r.kind, r && r.version], ['unsupported', v], s);
  }
  T.eq(mcoimgFromText('im3:' + b91([0x14, 1, 2, 3])).kind, 'damaged', 'an im3: payload must start with 0x13');
  T.eq(mcoimgFromText('im3:' + b91([0x13])).kind, 'damaged', 'no body');
  T.eq(mcoimgFromText('im3:' + b91([0x13, 0x7a])).kind, 'damaged', 'a body of one byte');
  T.eq(mcoimgFromText('im3:' + b91(cat([0x13], b64(f.bodyBase64), [0]))).kind, 'damaged', 'a trailing byte');
  T.eq(mcoimgFromText('im4:A').kind, 'damaged', 'im4: of one byte (a nonce and nothing else)');
});

// ---------------------------------------------------------------- the 0x0120 envelope

T.test('mcoimg: the 0x0120 envelope: sender names (empty, UTF-8, long), subtypes and revisions', async () => {
  have();
  const f = V3UP[0], body = b64(f.bodyBase64);
  let a = mcoimgFromAppData(cat([0, 0x13], body));
  T.eq([a.kind, a.name, a.subtype, a.revision], ['picture', '', 1, 3], 'an empty name');
  a = mcoimgFromAppData(envelope('Zoë 🙂 Ж', 0x13, body));
  T.eq([a.kind, a.name], ['picture', 'Zoë 🙂 Ж'], 'multi-byte UTF-8');
  const long = 'n'.repeat(130);
  a = mcoimgFromAppData(envelope(long, 0x13, body));
  T.eq([a.kind, a.name], ['picture', long], 'a name of 130 bytes (two-byte length)');
  T.eq(Array.from(envelope(long, 0x13, body).slice(0, 2)), [0x82, 0x01]);
  for (const [sv, kind, s, r] of [[0x20, 'other', 2, 0], [0x31, 'other', 3, 1], [0x55, 'other', 5, 5], [0xF0, 'other', 15, 0], [0x15, 'unsupported', 1, 5], [0x10, 'unsupported', 1, 0], [0x1F, 'unsupported', 1, 15]]) {
    a = mcoimgFromAppData(envelope('Al', sv, [1, 2, 3, 4]));
    T.eq([a.kind, a.name, a.subtype, a.revision], [kind, 'Al', s, r], 'subtype byte 0x' + sv.toString(16));
  }
  a = mcoimgFromAppData(envelope('Al', 0x13, []));
  T.eq([a.kind, a.subtype, a.revision], ['damaged', 1, 3], 'v3 with no body');
  a = mcoimgFromAppData(envelope('Al', 0x13, [1, 2, 3]));
  T.eq(a.kind, 'damaged', 'v3 body that does not decode');
  a = mcoimgFromAppData(envelope('Al', 0x31, []));
  T.eq([a.kind, a.subtype, a.revision], ['other', 3, 1], 'a subtype byte with nothing after it is still an envelope');
});

T.test('mcoimg: what is not an envelope keeps only the namespace: bad varuint, name past the end, no subtype byte, invalid UTF-8', async () => {
  have();
  const bare = (b, why) => { const a = mcoimgFromAppData(Uint8Array.from(b)); T.eq([a.kind, a.name, a.subtype, a.revision], ['other', null, null, null], why); };
  bare([], 'nothing at all');
  bare([0x80], 'a varuint cut short');
  bare([0x80, 0x80, 0x80, 0x80, 0x80, 0x01, 0x13], 'a varuint of six bytes');
  bare([0x83, 0x00, 0x41, 0x42, 0x43, 0x13, 0x00], 'a varuint with a leading zero group (non-canonical)');
  bare([5, 0x41, 0x42, 0x13], 'a name longer than the data');
  bare([3, 0x41, 0x42, 0x43], 'a name that reaches the end: no subtype byte');
  bare([2, 0xC3, 0x28, 0x13, 0x7a, 0x01], 'a name that is not UTF-8');
  T.eq(mcoimgFromAppData(new Uint8Array(0)).kind, 'other');
});

// ---------------------------------------------------------------- v4 raster layers

T.test('mcoimg: v4 raster documents: every case of v4-raster-fixtures.json from the body, the im4: text and the envelope', async () => {
  have();
  T.ok(V4.length >= 30, V4.length + ' cases');
  for (const f of V4) {
    T.eq(picOf(mcoimgDecodeV4(unhex(f.bodyHex))), want4(f), f.name + ': ' + f.note);
    const t = mcoimgFromText(f.text);
    T.ok(t, f.name + ': im4: text recognised');
    T.eq([picOf(t), t.version], [want4(f), 4], f.name + ' text');
    const a = mcoimgFromAppData(unhex(f.appDataHex));
    T.eq([picOf(a), a.name, a.subtype, a.revision], [want4(f), 'Ann', 1, 4], f.name + ' envelope');
  }
  const kinds = V4.reduce((m, f) => ((m[f.kind] = (m[f.kind] || 0) + 1), m), {});
  T.ok(kinds.picture >= 15 && kinds.unsupported >= 7 && kinds.damaged >= 12, JSON.stringify(kinds));
});

// ---------------------------------------------------------------- robustness

T.test('mcoimg: every truncation of every v3 body is damaged, never an exception, quickly', async () => {
  have();
  let worst = 0, n = 0;
  for (const f of V3ALL) {
    const body = b64(f.bodyBase64);
    for (let k = 0; k < body.length; k++) {
      let r, ms;
      try { [r, ms] = timed(() => mcoimgDecodeV3(body.slice(0, k))); } catch (e) { throw new Error(f.name + ' cut to ' + k + ' threw ' + e); }
      T.eq(r && r.kind, 'damaged', f.name + ' cut to ' + k + ' bytes');
      worst = Math.max(worst, ms); n++;
      const t = mcoimgFromText('im3:' + b91(cat([0x13], body.slice(0, k))));
      T.eq(t && t.kind, 'damaged', f.name + ' text cut to ' + k);
    }
  }
  T.ok(worst < 250, 'slowest of ' + n + ' took ' + worst + ' ms');
});

T.test('mcoimg: every truncation of a v4 picture body is damaged (except where the cut leaves a whole document without its tail)', async () => {
  have();
  for (const f of V4.filter((x) => x.kind === 'picture')) {
    const body = unhex(f.bodyHex), tail = /^wrap-tail/.test(f.name);
    for (let k = 0; k < body.length; k++) {
      let r;
      try { r = mcoimgDecodeV4(body.slice(0, k)); } catch (e) { throw new Error(f.name + ' cut to ' + k + ' threw ' + e); }
      if (!tail) T.eq(r && r.kind, 'damaged', f.name + ' cut to ' + k);
      else T.ok(r && ['damaged', 'picture'].includes(r.kind), f.name + ' cut to ' + k + ': ' + (r && r.kind));
    }
  }
});

T.test('mcoimg: trailing bytes and set padding bits are damaged', async () => {
  have();
  let checked = 0;
  for (const f of V3ALL) {
    const body = b64(f.bodyBase64);
    for (const extra of [[0], [0xFF]]) T.eq(mcoimgDecodeV3(cat(body, extra)).kind, 'damaged', f.name + ' + ' + extra);
    const pad = PADDING[f.name];
    T.ok(pad !== undefined, f.name + ' has a padding count');
    for (let i = 0; i < pad; i++) {
      const b = body.slice();
      b[b.length - 1] |= 0x80 >> i;
      T.eq(mcoimgDecodeV3(b).kind, 'damaged', f.name + ': padding bit ' + (7 - i) + ' set');
      checked++;
    }
  }
  T.ok(checked > 100, checked + ' padding bits');
});

T.test('mcoimg: single-bit flips of a few bodies give damaged or a well-formed picture, never an exception, quickly', async () => {
  have();
  const names = ['rawGlobal', 'compactRegionsSharedDelta', 'paletteOrderedMultiBank', 'directRowDelta', 'master16-regions-high', 'grayscale16-gradient-high', 'quadtree', 'lzPixels', 'rects200x80-master64'];
  let worst = 0, flips = 0;
  const seen = { picture: 0, damaged: 0 };
  for (const name of names) {
    const f = V3ALL.find((x) => x.name === name);
    const body = b64(f.bodyBase64);
    for (let i = 8; i < body.length * 8; i++) {
      const b = body.slice();
      b[i >> 3] ^= 1 << (i & 7);
      let r, ms;
      try { [r, ms] = timed(() => mcoimgDecodeV3(b)); } catch (e) { throw new Error(name + ' bit ' + i + ' threw ' + e); }
      worst = Math.max(worst, ms); flips++;
      T.ok(r && (r.kind === 'picture' || r.kind === 'damaged'), name + ' bit ' + i + ': ' + (r && r.kind));
      seen[r.kind]++;
      if (r.kind === 'picture') {
        const px = ARR(r.pixels), dyn = PAL.dynamicIndices[r.profile];
        T.ok(PAL.profiles.includes(r.profile), 'profile ' + r.profile);
        T.ok(r.width >= 1 && r.width <= 256 && r.height >= 1 && r.height <= 256 && px.length === r.width * r.height, name + ' bit ' + i + ': size');
        const okRef = (v) => (dyn ? dyn.includes(v) : Number.isInteger(v) && v >= 0 && v < PAL.fixed[r.profile].length);
        T.ok(px.every(okRef), name + ' bit ' + i + ': a pixel outside the profile');
        T.ok(r.transparent === null || okRef(r.transparent), name + ' bit ' + i + ': transparent');
      }
    }
  }
  T.ok(seen.picture > 0 && seen.damaged > 0, JSON.stringify(seen));
  T.ok(worst < 250, 'slowest of ' + flips + ' took ' + worst + ' ms');
});

T.test('mcoimg: random bytes, hostile lengths and a full 256x256 picture: bounded, no exception', async () => {
  have();
  let seed = 12345;
  const rnd = () => (seed = (seed * 1103515245 + 12345) >>> 0) >>> 24;
  const t0 = Date.now();
  for (let i = 0; i < 400; i++) {
    const b = Uint8Array.from({ length: 1 + (i % 70) }, rnd);
    for (const fn of [() => mcoimgDecodeV3(b), () => mcoimgDecodeV4(b), () => mcoimgFromAppData(b), () => mcoimgFromText('im3:' + b91(cat([0x13], b))), () => mcoimgFromText('im4:' + b91(b))]) {
      let r;
      try { r = fn(); } catch (e) { throw new Error('random input ' + i + ' threw ' + e); }
      T.ok(r && ['picture', 'damaged', 'unsupported', 'other'].includes(r.kind), 'a result for random input ' + i);
    }
  }
  T.ok(Date.now() - t0 < 20000, 'random inputs took ' + (Date.now() - t0) + ' ms');
  // 256x256 master4, varUintRle with a run of 2^34 pixels: refused without a long loop
  const huge = bits().put(0, 8).put(0x01, 8).put(3, 2).put(0, 1).put(255, 8).put(14, 8).put(0, 1).put(0, 2).put(0, 2).put(0xFF, 8).put(0xFF, 8).put(0xFF, 8).put(0xFF, 8).put(0x0F, 8).bytes();
  let [r, ms] = timed(() => mcoimgDecodeV3(huge));
  T.eq(r.kind, 'damaged', 'a run longer than the image');
  T.ok(ms < 250, ms + ' ms');
  // a six-byte bitVarUint
  const six = bits().put(0, 8).put(0x01, 8).put(0, 2).put(3, 6).put(14, 8).put(0, 1).put(0, 2).put(0, 2).put(0x81, 8).put(0x80, 8).put(0x80, 8).put(0x80, 8).put(0x80, 8).put(0x00, 8).bytes();
  T.eq(mcoimgDecodeV3(six).kind, 'damaged', 'bitVarUint of six bytes');
  // a legitimate 256x256 mono checkerboard, compactBlock + rawGlobal: 8 KB
  const w = bits().put(0x42, 8).put(0x00, 8).put(3, 2).put(0, 1).put(255, 8).put(0x20, 8);
  for (let y = 0; y < 256; y++) for (let x = 0; x < 256; x++) w.put((x + y) & 1, 1);
  [r, ms] = timed(() => mcoimgDecodeV3(w.bytes()));
  T.eq([r.kind, r.width, r.height, r.profile, r.transparent], ['picture', 256, 256, 'mono', null]);
  const px = ARR(r.pixels);
  T.eq([px.length, px[0], px[1], px[256], px[257], px[65535]], [65536, 0, 1, 1, 0, 0]);
  T.ok(ms < 1000, '256x256 took ' + ms + ' ms');
  // the same written with dimension mode 3 but square and small (non-canonical): damaged
  T.eq(mcoimgDecodeV3(bits().put(0, 8).put(0x01, 8).put(3, 2).put(0, 1).put(9, 8).put(0x86, 8).bytes()).kind, 'damaged', 'extended square of 10');
});

// ---------------------------------------------------------------- RGBA

T.test('mcoimg: RGBA: palette colours, alpha 255, transparent pixels (0,0,0,0), dynamic profiles through global512', async () => {
  have();
  for (const f of V3ALL) {
    const p = mcoimgDecodeV3(b64(f.bodyBase64));
    const rgba = mcoimgRgba(p);
    T.eq(rgba.length, f.width * f.height * 4, f.name);
    T.eq(ARR(rgba), expectRgba({ profile: f.paletteProfile, pixels: f.pixels, transparent: f.transparentColor }), f.name);
  }
  for (const f of V4.filter((x) => x.kind === 'picture')) T.eq(ARR(mcoimgRgba(mcoimgDecodeV4(unhex(f.bodyHex)))), expectRgba({ profile: f.profile, pixels: f.pixels, transparent: null }), f.name);
  // spot checks that do not go through the helper above
  const dyn = mcoimgDecodeV3(b64(V3ENC.find((x) => x.name === 'dynamic-global8-high').bodyBase64));
  const i63 = ARR(dyn.pixels).indexOf(63);
  T.ok(i63 >= 0, 'global index 63 (black) is used');
  T.eq(ARR(mcoimgRgba(dyn).slice(i63 * 4, i63 * 4 + 4)), [0, 0, 0, 255]);
  const tf = V3ENC.find((x) => x.name === 'master8-transparent-normal'), tr = mcoimgDecodeV3(b64(tf.bodyBase64)), trgba = ARR(mcoimgRgba(tr));
  T.eq(tr.transparent, 0);
  const clear = tf.pixels.map((v, i) => (v === 0 ? i : -1)).filter((i) => i >= 0);
  T.ok(clear.length > 0 && clear.length < tf.pixels.length, 'some pixels are the transparent colour');
  T.eq(trgba.filter((v, i) => i % 4 === 3 && v === 0).length, clear.length, 'alpha 0 exactly where the pixel is the transparent colour');
  T.eq(clear.every((i) => trgba[i * 4] === 0 && trgba[i * 4 + 1] === 0 && trgba[i * 4 + 2] === 0), true, 'and those are (0,0,0,0)');
});

// ---------------------------------------------------------------- display

let pseq = 9300000;
const pline = (cid, over) => ({ s: ++pseq, c: cid, m: Object.assign({ id: newId(), d: 'i', t: 'hello', ts: nowSecs(), snr: -3, hops: 1, path: '55', ps: 1 }, over) });
const dataLine = (cid, appData, over) => pline(cid, Object.assign({ t: '', from: 'Ann', dt: 288, data: hexOf(appData) }, over));
const publicId = () => chanId(state.channels.find((x) => x.name === 'Public'));
const v3fx = (name) => V3ALL.find((x) => x.name === name);
// every canvas the page creates gets a 2-d context that records what is drawn on it
function recordCanvases() {
  const real = document.createElement, drawn = [];
  document.createElement = (tag) => {
    const e = real(tag);
    if (String(tag).toLowerCase() === 'canvas') {
      const ctx = {
        imageSmoothingEnabled: true,
        createImageData: (w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(w * h * 4) }),
        putImageData: (img, x, y) => drawn.push({ canvas: e, img, x, y }),
      };
      e.getContext = () => ctx;
    }
    return e;
  };
  drawn.restore = () => { document.createElement = real; };
  return drawn;
}
const walk = (n, fn) => { if (!n || (typeof n !== 'object' && typeof n !== 'function')) return; fn(n); for (const k of n.__kids || []) walk(k, fn); };
const findAll = (n, pred) => { const out = []; walk(n, (x) => { if (pred(x)) out.push(x); }); return out; };
const isCanvas = (x) => x.tagName === 'CANVAS';
const cls = (re) => (x) => typeof x.className === 'string' && re.test(x.className);
// the bubbles of a conversation as rendered: element, texts, canvases, notes, tag
function bubblesOf(cid) {
  state.sel = cid;
  renderMsgs(true);
  const out = [];
  for (const b of $('msgs').__kids || []) {
    if (!b || typeof b.className !== 'string' || !/\bmsg\b/.test(b.className)) continue;
    out.push({ el: b, text: T.texts(b).join('|'), canvases: findAll(b, isCanvas), notes: findAll(b, cls(/\bpicnote\b/)), tag: findAll(b, cls(/\brxtag\b/))[0] || null });
  }
  return out;
}
const lastBubble = (cid) => { const bs = bubblesOf(cid); state.sel = null; return bs[bs.length - 1]; };
const preview = (id, name) => { const it = listItem(id, name || 'x', 'sub'); const l = findAll(it, cls(/\blast\b/))[0]; return l ? l.textContent : null; };
function scaleOf(w, h) { return Math.max(1, Math.min(8, Math.floor(192 / Math.max(w, h)))); }
function checkCanvas(b, f, drawn, what) {
  T.eq(b.canvases.length, 1, what + ': one canvas');
  const c = b.canvases[0];
  const label = 'Picture ' + f.width + '×' + f.height;
  T.eq([c.width, c.height, c.title, c.textContent], [f.width, f.height, label, label], what + ': canvas size and label');
  T.match(c.className, /\bpic\b/, what + ': class');
  const s = scaleOf(f.width, f.height);
  T.eq([c.style.width, c.style.height], [f.width * s + 'px', f.height * s + 'px'], what + ': integer up-scaling, at most 192 px');
  const d = drawn.filter((x) => x.canvas === c);
  T.eq(d.length, 1, what + ': drawn once, when the bubble is built');
  T.eq([d[0].x, d[0].y, d[0].img.width, d[0].img.height], [0, 0, f.width, f.height]);
  T.eq(Array.from(d[0].img.data), expectRgba(f.pixels ? { profile: f.paletteProfile || f.profile, pixels: f.pixels, transparent: f.transparentColor == null ? null : f.transparentColor } : f), what + ': the pixels drawn');
  T.ok(!/im[34]:/.test(b.text), what + ': no raw picture text shown: ' + b.text.slice(0, 80));
}

T.test('mcoimg: a channel data line (dt 288) pushed by the node shows the picture with its sender, hops, SNR; unread; preview "Ann: Picture"', async () => {
  have();
  const cid = publicId(), f = v3fx('master16-regions-high');
  const drawn = recordCanvases();
  try {
    state.sel = null;
    const before = conv(cid).unread || 0;
    const line = dataLine(cid, envelope('Ann', 0x13, b64(f.bodyBase64)));
    H.push(line);
    const m = conv(cid).msgs.find((x) => x.id === line.m.id);
    T.ok(m, 'filed in the conversation');
    T.eq([m.dt, m.data, m.from, m.t], [288, line.m.data, 'Ann', '']);
    T.eq(conv(cid).unread, before + 1, 'counts as unread like a text');
    T.eq(H.line(m), '1 hop · SNR -3', 'the meta line');
    T.eq(preview(cid, 'Public'), 'Ann: Picture');
    T.eq(mcoimgSummary(m), 'Picture');
    const b = lastBubble(cid);
    checkCanvas(b, f, drawn, 'channel data');
    T.match(b.text, /(^|\|)Ann(\||$)/, 'the sender is shown');
    T.match(b.text, /1 hop · SNR -3/);
    T.eq(b.el.title, 'Show how this message reached you', 'the bubble still opens the route');
    T.ok(!/[0-9a-f]{20}/.test(b.text), 'no hex shown');
  } finally { drawn.restore(); }
});

T.test('mcoimg: a v4 channel datagram as MeshCore One sends it (one layer, transparent background) is drawn with transparent pixels', async () => {
  have();
  const cid = publicId(), f = V4.find((x) => x.name === 'wrap-transparent-8x8');
  const drawn = recordCanvases();
  try {
    H.push(dataLine(cid, unhex(f.appDataHex), { from: 'Ann' }));
    const b = lastBubble(cid);
    checkCanvas(b, f, drawn, 'v4 wrap');
    const d = drawn.find((x) => x.canvas === b.canvases[0]);
    T.ok(Array.from(d.img.data).some((v, i) => i % 4 === 3 && v === 0), 'some pixels transparent');
  } finally { drawn.restore(); }
});

T.test('mcoimg: a direct message whose text is an im3: picture is drawn; the preview says Picture', async () => {
  have();
  const c = await H.contact(H.key(0x61), 'PIC dm', { path: [fromHex('33')] });
  const cid = contactId(c), f = v3fx('paletteOrderedMultiBank');
  const drawn = recordCanvases();
  try {
    H.push(pline(cid, { t: f.text, hops: null, path: undefined, ps: undefined }));
    const b = lastBubble(cid);
    checkCanvas(b, f, drawn, 'direct im3:');
    T.match(b.text, /direct route · SNR -3/);
    T.eq(preview(cid, 'PIC dm'), 'Picture');
  } finally { drawn.restore(); }
});

T.test('mcoimg: a channel text "Name: im3:..." (filed as from + text) is drawn, the sender kept', async () => {
  have();
  const cid = publicId(), f = v3fx('dynamic-global8-high');
  const drawn = recordCanvases();
  try {
    H.push(pline(cid, { from: 'Carol', t: f.text }));
    const b = lastBubble(cid);
    checkCanvas(b, f, drawn, 'channel im3:');
    T.match(b.text, /(^|\|)Carol(\||$)/);
    T.eq(preview(cid, 'Public'), 'Carol: Picture');
  } finally { drawn.restore(); }
});

T.test('mcoimg: an outgoing picture text is drawn in the outgoing bubble with its state line; "You: Picture"', async () => {
  have();
  const c = await H.contact(H.key(0x62), 'PIC out', { path: [fromHex('33')] });
  const cid = contactId(c), f = v3fx('scanSV');
  const drawn = recordCanvases();
  try {
    addMsg(cid, { d: 'o', t: f.text, ts: nowSecs(), attempt: 0, st: 'unknown' }, true);
    const b = lastBubble(cid);
    T.match(b.el.className, /\bout\b/);
    checkCanvas(b, f, drawn, 'outgoing');
    T.match(b.text, /sent, delivery not confirmed/);
    T.eq(preview(cid, 'PIC out'), 'You: Picture');
    // and an outgoing im4: text
    const g = V4.find((x) => x.name === 'layers-offset-clipped');
    addMsg(cid, { d: 'o', t: g.text, ts: nowSecs(), attempt: 0, st: 'unknown' }, true);
    checkCanvas(lastBubble(cid), g, drawn, 'outgoing im4:');
  } finally { drawn.restore(); }
});

T.test('mcoimg: prose that only looks like a picture text stays text ("im2: on my way")', async () => {
  have();
  const cid = publicId();
  for (const t of ['im2: on my way', 'im3: see you', 'im: here', 'im3:']) {
    H.push(pline(cid, { from: 'Dan', t }));
    const b = lastBubble(cid);
    T.eq([b.canvases.length, b.notes.length], [0, 0], t);
    T.ok(b.text.includes(t), t + ' shown as it is: ' + b.text);
    T.eq(preview(cid, 'Public'), 'Dan: ' + t);
    T.eq(mcoimgSummary(conv(cid).msgs[conv(cid).msgs.length - 1]), null);
  }
});

T.test('mcoimg: placeholders: a format this page cannot show, a damaged picture, other 0x0120 data; their previews', async () => {
  have();
  const cid = publicId();
  const cases = [
    [dataLine(cid, unhex(V4.find((x) => x.name === 'vector-dot').appDataHex)), TEXT.unsupported, 'Ann: Picture', 'a v4 drawing with vectors'],
    [dataLine(cid, envelope('Ann', 0x15, [1, 2, 3])), TEXT.unsupported, 'Ann: Picture', 'MCOimg revision 5'],
    [pline(cid, { from: 'Ann', t: 'im7:Hello' }), TEXT.unsupported, 'Ann: Picture', 'im7: text'],
    [pline(cid, { from: 'Ann', t: 'im4:' + V4.find((x) => x.name === 'mode-2').text.slice(4) }), TEXT.unsupported, 'Ann: Picture', 'im4: in mode 2'],
    [dataLine(cid, envelope('Ann', 0x13, [1, 2, 3])), TEXT.damaged, 'Ann: Picture', 'a v3 body that does not decode'],
    [pline(cid, { from: 'Ann', t: 'im3:' + b91([0x13, 0x7a, 0x01]) }), TEXT.damaged, 'Ann: Picture', 'a damaged im3: text'],
    [dataLine(cid, unhex(V4.find((x) => x.name === 'truncated').appDataHex)), TEXT.damaged, 'Ann: Picture', 'a truncated v4 document'],
    [dataLine(cid, envelope('Ann', 0x20, [9, 9, 9])), TEXT.other(2, 0), 'Ann: Data message', 'MCMP'],
    [dataLine(cid, envelope('Ann', 0x31, [9, 9, 9])), TEXT.other(3, 1), 'Ann: Data message', 'MCOtxt'],
    [dataLine(cid, envelope('Ann', 0x72, [])), TEXT.other(7, 2), 'Ann: Data message', 'an unassigned subtype'],
    [dataLine(cid, Uint8Array.from([0x80]), { from: 'Unknown' }), TEXT.otherBare, 'Unknown: Data message', 'not an envelope'],
    [pline(cid, { from: 'Unknown', t: '', dt: 288, data: 'zz' }), TEXT.otherBare, 'Unknown: Data message', 'data that is not hex'],
  ];
  for (const [line, note, prev, what] of cases) {
    H.push(line);
    const b = lastBubble(cid);
    T.eq(b.canvases.length, 0, what + ': no canvas');
    T.eq(b.notes.map((n) => n.textContent), [note], what);
    T.ok(!/im\d+:|mcoapp|mcoimg-|sentinel/i.test(b.text), what + ': no raw or sentinel text: ' + b.text);
    T.match(b.text, new RegExp('(^|\\|)' + line.m.from + '(\\||$)'), what + ': the sender');
    T.match(b.text, /1 hop · SNR -3/, what + ': hops and SNR');
    T.eq(preview(cid, 'Public'), prev, what + ': preview');
  }
});

T.test('mcoimg: the antenna tag works on picture bubbles as on text ones', async () => {
  have();
  const cid = publicId(), f = v3fx('rawGlobal');
  const drawn = recordCanvases();
  try {
    H.push(dataLine(cid, envelope('Ann', 0x13, b64(f.bodyBase64)), { rx: 'y', ysnr: 6.5, yrssi: -99, snr: 6.5 }));
    let b = lastBubble(cid);
    T.eq(b.canvases.length, 1);
    T.match(b.text, /Yagi only/);
    T.ok(b.tag, 'the tag element');
    T.match(b.tag.title, /Heard only by the Yagi: turn Yagi mode on before replying/);
    H.push(pline(cid, { from: 'Ann', t: f.text, rx: 'b', ysnr: 9.75, yrssi: -75, snr: -3 }));
    b = lastBubble(cid);
    T.eq(b.canvases.length, 1);
    T.match(b.text, /Yagi \+ vertical/);
    T.match(b.tag.title, /vertical SNR -3 dB, Yagi SNR \+9\.75 dB/);
    H.push(dataLine(cid, envelope('Ann', 0x13, b64(f.bodyBase64))));
    b = lastBubble(cid);
    T.eq([b.tag, /Yagi/.test(b.text)], [null, false], 'no tag for the vertical antenna alone');
  } finally { drawn.restore(); }
});

T.test('mcoimg: showing a picture adds nothing to the message: its history line is unchanged (no cached pixels in it)', async () => {
  have();
  const cid = publicId(), f = v3fx('boundsBlock');
  const drawn = recordCanvases();
  try {
    const line = dataLine(cid, envelope('Ann', 0x13, b64(f.bodyBase64)));
    H.push(line);
    const m = conv(cid).msgs.find((x) => x.id === line.m.id);
    bubblesOf(cid); bubblesOf(cid); state.sel = null;
    T.eq(JSON.parse(msgLine(m)), { c: cid, m: line.m }, 'msgLine gives back what the node wrote');
    T.eq(drawn.filter((x) => x.canvas.title === 'Picture 4×4').length >= 2, true, 'drawn on each render');
  } finally { drawn.restore(); }
});

T.test('mcoimg: data lines in the history read at start-up are shown as pictures and count as unread like texts', async () => {
  have();
  const cid = publicId(), f = v3fx('solidRects');
  const r = await fetch(apiUrl('/api/history'));
  const seq = Number(r.headers.get('X-History-Seq'));
  try { localStorage.setItem(seenKey(), String(seq)); } catch (e) { }
  const real = fetch;
  const extra = [JSON.stringify({ s: seq + 1, c: cid, m: { id: 'e1e1e1e1e1e1', d: 'i', t: '', ts: nowSecs(), snr: 1, hops: 0, from: 'Ann', dt: 288, data: hexOf(envelope('Ann', 0x13, b64(f.bodyBase64))) } }),
    JSON.stringify({ s: seq + 2, c: cid, m: { id: 'e2e2e2e2e2e2', d: 'i', t: 'plain words', ts: nowSecs(), snr: 1, hops: 0, from: 'Bo' } })].join('\n') + '\n';
  fetch = async (u, o) => {
    if (u.startsWith('/api/history') && !(o && o.method === 'POST')) {
      const h = await real(u, o);
      return new Response((await h.text()) + extra, { status: 200, headers: { 'X-History-Seq': String(seq + 2) } });
    }
    return real(u, o);
  };
  const drawn = recordCanvases();
  try {
    const unreadBefore = JSON.parse(localStorage.getItem(storeKey() + ':unread') || '{}')[cid] || 0;
    state.convs = {};
    await loadHistory();
    T.eq(conv(cid).unread, unreadBefore + 2, 'both lines are news');
    const bs = bubblesOf(cid); state.sel = null;
    const pic = bs.find((b) => b.canvases.length), txt = bs[bs.length - 1];
    T.ok(pic, 'the picture bubble');
    checkCanvas(pic, f, drawn, 'from the history');
    T.eq([txt.canvases.length, txt.notes.length, /plain words/.test(txt.text)], [0, 0, true], 'the text line after it is a plain text bubble');
    T.eq(preview(cid, 'Public'), 'Bo: plain words');
  } finally { fetch = real; drawn.restore(); }
});

// ---------------------------------------------------------------- regressions: text is as it was

T.test('mcoimg: ordinary text bubbles, mentions and previews are unchanged', async () => {
  const cid = publicId();
  H.push(pline(cid, { from: 'Eve', t: 'hello @[' + (state.self && state.self.name) + '] how are you' }));
  const bs = bubblesOf(cid); state.sel = null;
  const b = bs[bs.length - 1];
  T.eq(findAll(b.el, isCanvas).length, 0, 'no canvas');
  T.eq(findAll(b.el, cls(/\bpicnote\b/)).length, 0, 'no placeholder');
  T.ok(findAll(b.el, cls(/\bat\b/)).length === 1, 'the mention is still a mention');
  T.match(b.text, /hello /);
  T.eq(preview(cid, 'Public'), 'Eve: hello @[' + (state.self && state.self.name) + '] how are you');
  const c = await H.contact(H.key(0x63), 'PIC plain', { path: [fromHex('33')] });
  addMsg(contactId(c), { d: 'o', t: 'just words', ts: nowSecs(), attempt: 0, st: 'unknown' }, true);
  T.eq(preview(contactId(c), 'PIC plain'), 'You: just words');
  const card = conv(contactId(c));
  card.msgs.push({ id: newId(), d: 's', title: 'A card', rows: [], ts: nowSecs(), cid: contactId(c) });
  T.eq(preview(contactId(c), 'PIC plain'), 'A card', 'a card previews its title');
});
