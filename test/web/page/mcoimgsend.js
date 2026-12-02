// Making and sending MCOimg pictures from the page: the v3 encoder (every
// upstream fixture and a corpus of drawings read back exactly, sizes, canonical form, determinism, time), Base91
// encoding, the im3: text, the 0x0120 envelope and the budget, the drawing state (pen, eraser, fill, clear, undo, size
// and palette changes), scaling and quantising an uploaded image, and the composer: the Picture button, Send in a
// channel (POST /api/send with dt 288 and the envelope as hex) and in a direct conversation (the im3: text), refusal
// over budget, a refused hand-over, outgoing picture lines with their states, Retry and Cancel.
// The last test writes every body the encoder made to $WEBTEST_OUT/mcoimg-encoded.json; run_page.py then reads them
// back with the independent reader (fixture/mcoimg/check_encoded.py, on top of mcoimg_ref.py).
const SF = (n) => JSON.parse(T.fixture('mcoimg/' + n));
const SPAL = SF('palettes.json');
const SFIX = SF('v3-js-decoder-fixtures.json').fixtures.concat(SF('v3-js-encoder-fixtures.json').fixtures, SF('v3-extra-fixtures.json').fixtures);
const sB64 = (s) => Uint8Array.from(Buffer.from(s, 'base64'));
const sHex = (b) => Buffer.from(b).toString('hex');
const sUnhex = (h) => Uint8Array.from(Buffer.from(h, 'hex'));
const sUtf8 = (s) => Uint8Array.from(Buffer.from(s, 'utf8'));
const sArr = (x) => (x == null ? x : Array.from(x));
const ENC_FNS = ['mcoimgEncodeV3', 'mcoimgBase91Encode', 'mcoimgText', 'mcoimgEnvelope', 'mcoimgCost', 'mcoimgNonce'];
const UI_FNS = ['picNew', 'picStroke', 'picFill', 'picClear', 'picUndo', 'picSetSize', 'picSetProfile', 'picImage', 'picScale', 'picQuantize', 'picLoadRgba',
  'picSendBody', 'picStatus', 'openPicture', 'picRender', 'picSend'];
const UI_IDS = ['picbtn', 'picdlg', 'picsize', 'picprof', 'picpal', 'picpen', 'piceraser', 'picfill', 'picclear', 'picundo', 'picgrid', 'picfile', 'piccount', 'picwhy', 'picsend'];
const haveEnc = () => { for (const n of ENC_FNS) T.ok(eval('typeof ' + n) === 'function', n + ' is not a function of the page (the picture encoder is not there)'); };
const haveUi = () => {
  haveEnc();
  for (const n of UI_FNS) T.ok(eval('typeof ' + n) === 'function', n + ' is not a function of the page (the picture dialog is not there)');
  for (const id of UI_IDS) T.ok($(id), 'no element #' + id + ' in the page (the picture dialog is not there)');
};
const INTEROP = [];   // what the encoder made, for the independent reader (the last test writes it)
const keep = (name, img, body, extra) => INTEROP.push(Object.assign({ name, width: img.width, height: img.height, profile: img.profile, pixels: Array.from(img.pixels), bodyHex: sHex(body) }, extra || {}));
const same = (r, img) => r && r.kind === 'picture' && r.width === img.width && r.height === img.height && r.profile === img.profile && r.transparent === null && sArr(r.pixels).join() === Array.from(img.pixels).join();
const roundTrip = (img, what) => {
  const r = mcoimgEncodeV3(img, { nonce: 0x5a });
  T.ok(r && r.body instanceof Uint8Array, what + ': mcoimgEncodeV3 gave ' + JSON.stringify(r && Object.keys(r)));
  T.eq(r.size, r.body.length, what + ': size is the body length');
  T.eq(r.body[0], 0x5a, what + ': the nonce is the first byte');
  const d = mcoimgDecodeV3(r.body);
  T.ok(same(d, img), what + ': decodes to ' + (d.kind === 'picture' ? 'another picture' : d.kind + ' (' + d.reason + ')') + ' via ' + r.container + '/' + r.algorithm + '/' + r.scan);
  return r;
};
// mulberry32: a seeded generator (an LCG's low bits are far too regular for 'noise')
const seeded = (seed) => () => { seed = (seed + 0x6D2B79F5) >>> 0; let t = seed; t = Math.imul(t ^ (t >>> 15), t | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
const sizeOf = (p) => (SPAL.fixed[p] ? SPAL.fixed[p].length : SPAL.dynamicIndices[p].length);
const picture = (w, h, profile, fn) => { const px = []; for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) px.push(fn(x, y)); return { width: w, height: h, profile, pixels: px, transparent: null }; };
// the size of compactBlock rawGlobal for this picture: nonce, header, dimensions, container byte, one reference per pixel
function rawGlobalSize(img) {
  const W = img.width, H = img.height;
  const dims = W === H && W <= 64 ? 8 : W !== H && W <= 32 && H <= 32 ? 12 : W !== H && W <= 64 && H <= 64 ? 14 : W === H ? 11 : 19;
  return Math.ceil((8 + 8 + dims + 8 + Math.ceil(Math.log2(sizeOf(img.profile))) * W * H) / 8);
}
// drawings of the kind people make, in a profile with K colours
const PATTERNS = {
  white: () => 0,
  solid: (x, y, s, K) => K - 1,
  checker: (x, y, s, K, B) => ((x + y) & 1 ? B : 0),
  dots: (x, y, s, K) => ((x * 7 + y * 13) % 23 === 0 ? 1 + ((x + y) % (K - 1)) : 0),
  hstripes: (x, y, s, K) => (y >> 1) % K,
  vstripes: (x, y, s, K) => (x >> 1) % K,
  icon: (x, y, s, K, B) => {   // a smiley: outline, eyes, mouth, a filled face
    const c = (s - 1) / 2, r = Math.hypot(x - c, y - c), R = s / 2;
    if (r > R - 0.01) return 0;
    if (r > R - Math.max(1, s / 12)) return B;
    if (Math.abs(y - Math.round(s * 0.35)) <= s / 32 && (Math.abs(x - Math.round(s * 0.33)) <= s / 32 || Math.abs(x - Math.round(s * 0.66)) <= s / 32)) return B;
    if (Math.abs(y - Math.round(s * 0.68)) <= s / 40 && x > s * 0.3 && x < s * 0.7) return B;
    return K > 2 ? K - 1 : 0;
  },
  noise: null,   // seeded below
  frame: (x, y, s, K, B) => (x === 0 || y === 0 || x === s - 1 || y === s - 1 ? B : x > s / 4 && x < s * 3 / 4 && y > s / 4 && y < s * 3 / 4 ? (K > 2 ? 3 % K : 1) : 0),
  diagonal: (x, y, s, K, B) => (x === y || x + y === s - 1 ? B : 0),
  blocks: (x, y, s, K) => ((x < s / 2 ? 0 : 1) + (y < s / 2 ? 0 : 2)) % K,
};
function drawing(name, s, profile) {
  const K = sizeOf(profile), B = SPAL.black[profile];
  if (name === 'noise') { const rnd = seeded(s * 131 + K); return picture(s, s, profile, () => Math.floor(rnd() * K)); }
  return picture(s, s, profile, (x, y) => PATTERNS[name](x, y, s, K, B));
}
const UI_SIZES = [8, 16, 24, 32, 48, 64], UI_PROFILES = ['mono', 'master4', 'master8', 'master16'];
// the header and container byte of a body (nonce, header, dimensions, container byte)
function headOf(body) {
  let p = 16;
  const rd = (n) => { let v = 0; for (let k = 0; k < n; k++, p++) v |= ((body[p >> 3] >> (p & 7)) & 1) << k; return v; };
  const mode = rd(2);
  if (mode === 0) rd(6); else if (mode === 1) rd(10); else if (mode === 2) rd(12); else if (rd(1)) rd(16); else rd(8);
  const cc = rd(8), h = body[1];
  return { profile: h & 15, scan: (h >> 4) & 3, iw: (h >> 6) & 1, tr: h >> 7, cont: cc >> 5, ctx: cc & 31 };
}
// container -> the algorithms the encoder may use there (spec 4.4)
const ALLOWED = { 0: [2, 3, 5, 6, 8, 9, 14, 15], 1: [0, 1, 4], 3: [0, 1, 2, 3, 4, 5, 6, 8, 9, 14, 15] };
function canonical(body, what) {
  const h = headOf(body);
  T.eq(h.tr, 0, what + ': no transparent colour');
  if (h.cont === 6) { T.eq(h.scan, 0, what + ': solidBackground has scan h'); return h; }
  T.ok(ALLOWED[h.cont] && ALLOWED[h.cont].includes(h.ctx), what + ': container ' + h.cont + ' with algorithm ' + h.ctx + ' is not in the allowed set');
  if (h.cont === 1 || (h.cont === 3 && [0, 1, 4].includes(h.ctx))) T.eq(h.scan, 0, what + ': a compact-header algorithm has scan h');
  if (h.iw) T.eq(h.cont, 3, what + ': implicit white only with compactBoundsBlock (or solidBackground)');
  return h;
}
// Base91 per spec_default.md "Text fallback" (the test's own encoder, written from the specification)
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
const varuintLen = (n) => (n < 128 ? 1 : n < 16384 ? 2 : 3);
const nearestIn = (profile, rgb) => { const pal = SPAL.fixed[profile]; let best = 0, bd = Infinity; pal.forEach((c, i) => { const d = (c[0] - rgb[0]) ** 2 + (c[1] - rgb[1]) ** 2 + (c[2] - rgb[2]) ** 2; if (d < bd) { bd = d; best = i; } }); return best; };
const TOO_BIG = (used, limit) => 'Too big to send in one message: ' + used + ' bytes, at most ' + limit + ' fit. Try a smaller size or fewer colours.';
const okPost = () => ({ ok: true, status: 200, json: async () => ({ ok: true, s: 1 }) });
const pub = () => state.channels.find((x) => x.name === 'Public');

// ================================================================ the encoder

T.test('mcoimgsend: the encoder, the dialog functions, constants and elements are there', async () => {
  haveUi();
  T.eq(Array.from(PIC_SIZES), UI_SIZES, 'PIC_SIZES');
  T.eq(Array.from(PIC_PROFILES), UI_PROFILES, 'PIC_PROFILES');
  T.eq(PIC_UNDO, 50, 'PIC_UNDO');
});

T.test('encoder: every upstream fixture and extra body, decoded and encoded again, reads back as the same picture and is never larger than rawGlobal', async () => {
  haveEnc();
  T.eq(SFIX.length, 50);
  for (const f of SFIX) {
    const d = mcoimgDecodeV3(sB64(f.bodyBase64));
    const img = { width: d.width, height: d.height, profile: d.profile, pixels: Array.from(d.pixels), transparent: null };   // a transparent colour is dropped: we never write one
    const r = roundTrip(img, f.name);
    T.ok(r.size <= rawGlobalSize(img), f.name + ': ' + r.size + ' bytes, more than rawGlobal (' + rawGlobalSize(img) + ')');
    for (const k of ['container', 'algorithm', 'scan']) T.ok(k in r, f.name + ': the result names its ' + k);
    canonical(r.body, f.name);
    keep('fixture ' + f.name, img, r.body, { text: mcoimgText(r.body), appHex: sHex(mcoimgEnvelope('Zoë 🙂', r.body)), sender: 'Zoë 🙂' });
  }
}, { timeout: 120000 });

T.test('encoder: drawings at every offered size and palette (white, solid, checker, dots, stripes both ways, icon, noise, frame, diagonal, blocks) read back exactly, never larger than rawGlobal', async () => {
  haveEnc();
  for (const s of UI_SIZES) for (const p of UI_PROFILES) for (const name of Object.keys(PATTERNS)) {
    const img = drawing(name, s, p), what = name + ' ' + s + 'x' + s + ' ' + p;
    const r = roundTrip(img, what);
    T.ok(r.size <= rawGlobalSize(img), what + ': larger than rawGlobal');
    canonical(r.body, what);
    keep(what, img, r.body);
  }
}, { timeout: 300000 });

T.test('encoder: odd shapes and other profiles: 1x1, 1xN, Nx1, rectangles of every dimension mode, 256x256, the other fixed profiles and dynamic ones (global512 indexes)', async () => {
  haveEnc();
  const rnd = seeded(99);
  const shapes = [[1, 1], [1, 2], [2, 1], [1, 7], [7, 1], [1, 33], [33, 1], [1, 64], [64, 1], [1, 65], [65, 1], [1, 200], [200, 1], [1, 256], [256, 1], [2, 3], [31, 32], [33, 20],
    [64, 63], [65, 65], [33, 65], [100, 40], [256, 256]];
  for (const [w, h] of shapes) for (const p of ['mono', 'master8']) {
    const K = sizeOf(p);
    for (const kind of ['noise', 'blocks', 'solid']) {
      if (w * h > 10000 && kind === 'noise') continue;   // (the time test covers a noisy 256x256)
      const img = picture(w, h, p, kind === 'noise' ? () => Math.floor(rnd() * K) : kind === 'solid' ? () => K - 1 : (x, y) => ((x * 4 < w ? 0 : 1) + (y * 4 < h ? 0 : 2)) % K);
      const what = kind + ' ' + w + 'x' + h + ' ' + p, r = roundTrip(img, what);
      T.ok(r.size <= rawGlobalSize(img), what + ': larger than rawGlobal');
      canonical(r.body, what);
      keep(what, img, r.body);
    }
  }
  for (const p of SPAL.profiles) {
    const dyn = !SPAL.fixed[p], K = sizeOf(p), ref = (i) => (dyn ? SPAL.dynamicIndices[p][i] : i);
    for (const kind of ['noise', 'blocks', 'solid', 'two']) {
      const img = picture(12, 12, p, kind === 'noise' ? () => ref(Math.floor(rnd() * K)) : kind === 'solid' ? () => ref(K - 1) : kind === 'two' ? (x, y) => ref((x * y) % 5 ? 0 : K - 1)
        : (x, y) => ref(((x < 6 ? 0 : 1) + (y < 6 ? 0 : 2)) % K));
      const what = kind + ' 12x12 ' + p, r = roundTrip(img, what);
      T.ok(r.size <= rawGlobalSize(img), what + ': larger than rawGlobal');
      canonical(r.body, what);
      keep(what, img, r.body);
    }
  }
}, { timeout: 300000 });

T.test('encoder: sizes that matter: a single colour is 4 bytes; small drawings stay small and fit one message', async () => {
  haveEnc();
  for (const s of UI_SIZES) for (const p of UI_PROFILES) for (const c of [0, 1, sizeOf(p) - 1]) {
    const img = picture(s, s, p, () => c), r = mcoimgEncodeV3(img, { nonce: 3 });
    T.eq(r.size, 4, 'one colour (' + c + ') ' + s + 'x' + s + ' ' + p + ': nonce, header, dimensions, container byte');
    T.eq(r.container, 'solidBackground');
  }
  // upper bounds, about 1.3 times what a prototype of this candidate set reached (spec 4.6)
  const cases = [
    ['icon', 16, 'mono', 45], ['icon', 16, 'master8', 64], ['icon', 16, 'master16', 64], ['icon', 32, 'master8', 150], ['icon', 48, 'master4', 120],
    ['checker', 16, 'mono', 12], ['checker', 64, 'mono', 28], ['hstripes', 32, 'master4', 26], ['vstripes', 32, 'master4', 26],
    ['dots', 32, 'mono', 42], ['diagonal', 64, 'mono', 200], ['frame', 48, 'master8', 52], ['blocks', 64, 'master16', 62],
  ];
  for (const [name, s, p, most] of cases) {
    const img = drawing(name, s, p), r = mcoimgEncodeV3(img, { nonce: 3 });
    T.ok(r.size <= most, name + ' ' + s + 'x' + s + ' ' + p + ': ' + r.size + ' bytes, expected at most ' + most + ' (' + r.container + '/' + r.algorithm + '/' + r.scan + ')');
  }
  for (const [name, s, p] of [['icon', 16, 'mono'], ['icon', 16, 'master8'], ['icon', 32, 'master8'], ['icon', 48, 'master4'], ['frame', 48, 'master8'], ['blocks', 64, 'master16']]) {
    const r = mcoimgEncodeV3(drawing(name, s, p), { nonce: 3 });
    T.ok(mcoimgCost('ch', r.body, 'Pi').fits, name + ' ' + s + 'x' + s + ' ' + p + ' fits a channel message (' + r.size + ' bytes)');
  }
  for (const [name, s, p] of [['icon', 16, 'mono'], ['icon', 16, 'master8'], ['checker', 64, 'mono'], ['frame', 48, 'master8'], ['blocks', 64, 'master16']]) {
    const r = mcoimgEncodeV3(drawing(name, s, p), { nonce: 3 });
    T.ok(mcoimgCost('dm', r.body).fits, name + ' ' + s + 'x' + s + ' ' + p + ' fits a direct message (' + mcoimgText(r.body).length + ' characters)');
  }
  // a flat drawing with two shapes on white: the bounds container earns its keep
  const shapes = picture(48, 48, 'master8', (x, y) => (x > 10 && x < 20 && y > 10 && y < 30 ? 3 : x > 25 && x < 40 && y > 5 && y < 15 ? 6 : 0));
  T.ok(mcoimgEncodeV3(shapes, { nonce: 3 }).size <= 36, 'two rectangles on white, 48x48');
  // noise does not compress: still never more than rawGlobal
  const noise = drawing('noise', 64, 'master16');
  T.ok(mcoimgEncodeV3(noise, {}).size <= rawGlobalSize(noise));
});

T.test('encoder: deterministic; the nonce is the first byte and changes nothing else; no nonce given is 0', async () => {
  haveEnc();
  for (const [name, s, p] of [['icon', 16, 'master8'], ['noise', 24, 'master4'], ['dots', 48, 'mono'], ['white', 8, 'mono']]) {
    const img = drawing(name, s, p);
    const a = mcoimgEncodeV3(img, { nonce: 1 }), b = mcoimgEncodeV3(img, { nonce: 1 }), c = mcoimgEncodeV3(img, { nonce: 200 }), d = mcoimgEncodeV3(img);
    T.eq(sHex(a.body), sHex(b.body), name + ': the same input, the same bytes');
    T.eq([c.body[0], sHex(c.body.subarray(1))], [200, sHex(a.body.subarray(1))], name + ': another nonce, only the first byte differs');
    T.eq([d.body[0], sHex(d.body.subarray(1))], [0, sHex(a.body.subarray(1))], name + ': no nonce given');
    T.eq([a.container, a.algorithm, a.scan], [c.container, c.algorithm, c.scan]);
    T.eq(sArr(img.pixels).join(), sArr(drawing(name, s, p).pixels).join(), name + ': the input is left as it was');
  }
  // typed arrays are fine as pixels
  const img = drawing('icon', 16, 'master8');
  T.eq(sHex(mcoimgEncodeV3(Object.assign({}, img, { pixels: Uint8Array.from(img.pixels) }), { nonce: 1 }).body), sHex(mcoimgEncodeV3(img, { nonce: 1 }).body), 'Uint8Array pixels');
});

T.test('encoder: what it cannot encode gives null, never an exception', async () => {
  haveEnc();
  const ok = picture(4, 4, 'master4', (x, y) => (x + y) % 4);
  const bad = [
    ['null', null], ['undefined', undefined], ['a number', 7], ['a transparent colour', Object.assign({}, ok, { transparent: 0 })],
    ['width 0', Object.assign({}, ok, { width: 0, pixels: [] })], ['width 257', picture(257, 1, 'mono', () => 0)], ['height 257', picture(1, 257, 'mono', () => 0)],
    ['not an integer width', Object.assign({}, ok, { width: 4.5 })], ['too few pixels', Object.assign({}, ok, { pixels: ok.pixels.slice(1) })],
    ['too many pixels', Object.assign({}, ok, { pixels: ok.pixels.concat([0]) })], ['a pixel outside the profile', Object.assign({}, ok, { pixels: [4].concat(ok.pixels.slice(1)) })],
    ['a negative pixel', Object.assign({}, ok, { pixels: [-1].concat(ok.pixels.slice(1)) })], ['a fractional pixel', Object.assign({}, ok, { pixels: [0.5].concat(ok.pixels.slice(1)) })],
    ['an unknown profile', Object.assign({}, ok, { profile: 'master5' })], ['no pixels', Object.assign({}, ok, { pixels: null })],
    ['a dynamic pixel that is not in the profile', picture(2, 2, 'dynamicGlobal8', () => 1)],
  ];
  for (const [what, img] of bad) {
    let r;
    try { r = mcoimgEncodeV3(img, { nonce: 1 }); } catch (e) { T.ok(false, what + ': threw ' + e); }
    T.eq(r, null, what);
  }
  T.ok(mcoimgEncodeV3(picture(2, 2, 'dynamicGlobal8', () => 83), {}), 'a dynamic pixel that is in the profile (global512 index 83)');
});

T.test('encoder: time: 64x64 in under 400 ms each (noise and a drawing, after one warm-up), 256x256 noise in under 3 s', async () => {
  haveEnc();
  const pics = [drawing('noise', 64, 'master16'), drawing('icon', 64, 'master16'), drawing('dots', 64, 'master8'), drawing('noise', 64, 'mono')];
  mcoimgEncodeV3(pics[0], { nonce: 1 });
  for (const img of pics) for (let k = 0; k < 3; k++) {
    const t = Date.now(), r = mcoimgEncodeV3(img, { nonce: k }), ms = Date.now() - t;
    T.ok(r, 'encoded');
    T.ok(ms < 400, '64x64 ' + img.profile + ' took ' + ms + ' ms');
  }
  const rnd = seeded(5), big = picture(256, 256, 'master16', () => Math.floor(rnd() * 16));
  const t = Date.now(), r = mcoimgEncodeV3(big, { nonce: 1 }), ms = Date.now() - t;
  T.ok(ms < 3000, '256x256 took ' + ms + ' ms');
  T.ok(same(mcoimgDecodeV3(r.body), big), '256x256 reads back');
  keep('noise 256x256 master16', big, r.body);
}, { timeout: 120000 });

// ================================================================ Base91, the text, the envelope, the budget

T.test('Base91 encoding: the specification\'s queue and tail rule; the page\'s decoder inverts it for every length and byte', async () => {
  haveEnc();
  const vectors = [[[], ''], [Array.from(sUtf8('test')), 'fPNKd'], [Array.from(sUtf8('Hello World!')), '>OwJh>Io0Tv!8PE'], [[0], 'AA'], [[90], '"A'], [[255], '/C']];
  for (const [b, s] of vectors) T.eq(mcoimgBase91Encode(Uint8Array.from(b)), s, JSON.stringify(b));
  const rnd = seeded(17);
  let single = 0;
  for (let n = 0; n <= 200; n++) {
    const b = Uint8Array.from({ length: n }, () => Math.floor(rnd() * 256));
    const s = mcoimgBase91Encode(b);
    if (s.length % 2) single++;
    T.eq(s, b91(b), 'length ' + n + ': as the specification writes it');
    T.eq(sArr(mcoimgBase91Decode(s)), Array.from(b), 'length ' + n + ': read back');
  }
  const all = Uint8Array.from({ length: 256 }, (_, i) => i);
  T.eq(sArr(mcoimgBase91Decode(mcoimgBase91Encode(all))), Array.from(all));
  // the tail: one character when the last bits fit (7 or fewer bits holding at most 90), two otherwise: both happened above
  T.ok(single > 0 && single < 200, 'texts ending in a single character: ' + single + ' of 201');
});

T.test('the text form: im3: and Base91 of 0x13 and the body; read by mcoimgFromText as the same picture; printable ASCII, no spaces', async () => {
  haveEnc();
  for (const [name, s, p] of [['icon', 16, 'mono'], ['dots', 32, 'master8'], ['white', 64, 'master16']]) {
    const img = drawing(name, s, p), r = mcoimgEncodeV3(img, { nonce: 77 }), t = mcoimgText(r.body);
    T.eq(t, 'im3:' + b91(Uint8Array.from([0x13, ...r.body])), name);
    T.match(t, /^im3:[A-Za-z0-9!#$%&()*+,./:;<=>?@[\]^_`{|}~"]+$/, name + ': only the Base91 alphabet after im3:');
    const back = mcoimgFromText(t);
    T.ok(same(back, img) && back.version === 3, name + ': mcoimgFromText reads it back');
    keep('text ' + name, img, r.body, { text: t });
  }
});

T.test('the envelope: name length (varuint), the UTF-8 name, 0x13, the body; multi-byte names; the channel budget is 165 bytes less the envelope', async () => {
  haveEnc();
  const img = drawing('icon', 16, 'master8'), r = mcoimgEncodeV3(img, { nonce: 9 });
  for (const name of ['', 'Pi', 'Zoë', '🙂 node', 'x'.repeat(31), 'n'.repeat(127), 'n'.repeat(128), 'ü'.repeat(70)]) {
    const nb = sUtf8(name), env = mcoimgEnvelope(name, r.body);
    T.ok(env instanceof Uint8Array, 'a Uint8Array');
    const vl = varuintLen(nb.length);
    T.eq(env.length, vl + nb.length + 1 + r.body.length, JSON.stringify(name) + ': length');
    T.eq(sHex(env.subarray(vl, vl + nb.length)), sHex(nb), 'the name, UTF-8');
    T.eq([env[vl + nb.length], sHex(env.subarray(vl + nb.length + 1))], [0x13, sHex(r.body)], 'then 0x13 and the body');
    const a = mcoimgFromAppData(env);
    T.ok(same(a, img) && a.name === name && a.subtype === 1 && a.revision === 3, JSON.stringify(name) + ': read back by mcoimgFromAppData');
    const c = mcoimgCost('ch', r.body, name);
    T.eq([c.used, c.limit, c.fits], [r.body.length, 165 - vl - nb.length - 1, r.body.length <= 165 - vl - nb.length - 1], JSON.stringify(name) + ': the budget');
  }
  T.eq(sArr(mcoimgEnvelope('n'.repeat(128), [1]).subarray(0, 2)), [0x80, 0x01], 'a 128-byte name takes two length bytes');
  keep('envelope', img, r.body, { appHex: sHex(mcoimgEnvelope('Zoë', r.body)), sender: 'Zoë' });
  // exactly at the limit, and one byte over
  const cc = (c) => [c.used, c.limit, c.fits];
  T.eq(cc(mcoimgCost('ch', new Uint8Array(161), 'Pi')), [161, 161, true]);
  T.eq(cc(mcoimgCost('ch', new Uint8Array(162), 'Pi')), [162, 161, false]);
  // a direct message: the im3: text, at most 150 bytes (characters: it is ASCII)
  T.eq(cc(mcoimgCost('dm', r.body)), [mcoimgText(r.body).length, 150, mcoimgText(r.body).length <= 150]);
  let n = 100; while (mcoimgText(new Uint8Array(n)).length <= 150) n++;
  T.eq(mcoimgCost('dm', new Uint8Array(n)).fits, false, 'the first body length whose text is over 150');
  T.eq(mcoimgCost('dm', new Uint8Array(n - 1)).fits, true);
});

T.test('nonce: mcoimgNonce(previous) is a byte and never the previous one', async () => {
  haveEnc();
  const seen = new Set();
  for (let prev = 0; prev < 256; prev++) for (let k = 0; k < 4; k++) {
    const v = mcoimgNonce(prev);
    T.ok(Number.isInteger(v) && v >= 0 && v <= 255 && v !== prev, 'after ' + prev + ': ' + v);
    seen.add(v);
  }
  T.ok(seen.size > 100, 'random: ' + seen.size + ' different values in 1024');
  const v = mcoimgNonce();
  T.ok(Number.isInteger(v) && v >= 0 && v <= 255, 'no previous one');
});

// ================================================================ the drawing

T.test('drawing: a new picture is white; pen strokes, the eraser; one undo step per stroke that changed something', async () => {
  haveUi();
  T.eq(picNew(10, 'mono'), null, 'not an offered size');
  T.eq(picNew(16, 'master64'), null, 'not an offered palette');
  const st = picNew(16, 'master8');
  T.eq([st.size, st.profile, st.pixels.length, Array.from(st.pixels).every((v) => v === 0), st.undo.length], [16, 'master8', 256, true, 0]);
  T.eq(picStroke(st, [[1, 1], [2, 1], [2, 1], [99, 1], [-1, 0], [3, 16]], 3), 2, 'two pixels changed; repeats and points outside ignored');
  T.eq([st.pixels[17], st.pixels[18], st.undo.length], [3, 3, 1]);
  T.eq(picStroke(st, [[3, 1]], 3, true), 1, 'the same stroke goes on');
  T.eq(st.undo.length, 1, 'still one step');
  T.eq(picStroke(st, [[1, 1]], 3), 0, 'a stroke that changes nothing');
  T.eq(st.undo.length, 1, 'adds no step');
  T.eq(picStroke(st, [[1, 1]], 8), 0, 'a colour outside the palette');
  T.eq(picStroke(st, [[1, 1], [2, 1]], 0), 2, 'the eraser is a stroke in white');
  T.eq([st.pixels[17], st.pixels[18], st.pixels[19], st.undo.length], [0, 0, 3, 2]);
  // a stroke that only starts changing pixels after some calls is still one step, and undo takes all of it back
  T.eq(picStroke(st, [[3, 1]], 3), 0, 'starts on a pixel of that colour already');
  T.eq(picStroke(st, [[9, 9]], 4, true) + picStroke(st, [[10, 9]], 4, true), 2);
  T.eq(st.undo.length, 3);
  T.ok(picUndo(st));
  T.eq([st.pixels[9 * 16 + 9], st.pixels[9 * 16 + 10], st.pixels[19]], [0, 0, 3], 'the whole stroke undone, and only it');
  T.ok(picUndo(st));
  T.eq([st.pixels[17], st.pixels[18]], [3, 3], 'the eraser undone');
  T.ok(picUndo(st));
  T.ok(Array.from(st.pixels).every((v) => v === 0), 'back to white');
  T.eq(picUndo(st), false, 'nothing left to undo');
  const im = picImage(st);
  T.eq([im.width, im.height, im.profile, Array.from(im.pixels).join(), im.transparent], [16, 16, 'master8', Array.from(st.pixels).join(), null], 'picImage');
  T.ok(st.pixels instanceof Uint8Array, 'the pixels are a Uint8Array');
});

T.test('drawing: fill is 4-connected, replaces exactly its region, one undo step; a 64x64 maze fills quickly', async () => {
  haveUi();
  const st = picNew(8, 'master4');
  // a closed box of colour 3 with a gap on a diagonal only (4-connected fill does not leak through it)
  for (let i = 1; i <= 5; i++) picStroke(st, [[i, 1], [i, 5], [1, i], [5, i]], 3, i > 1);
  st.pixels[5 * 8 + 5] = 0; st.pixels[4 * 8 + 5] = 3; st.pixels[5 * 8 + 4] = 3;   // the corner opened diagonally
  const before = st.undo.length;
  T.eq(picFill(st, 3, 3, 2), 9, 'the 3x3 inside');
  T.eq(st.undo.length, before + 1);
  T.eq(st.pixels[3 * 8 + 3], 2);
  T.eq(st.pixels[0], 0, 'outside untouched');
  T.eq(picFill(st, 3, 3, 2), 0, 'the same colour: nothing');
  T.eq(st.undo.length, before + 1, 'no step for nothing');
  T.eq(picFill(st, 8, 0, 1), 0, 'outside the picture');
  T.ok(picUndo(st));
  T.eq(st.pixels[3 * 8 + 3], 0);
  // a 64x64 maze: walls every other column with alternating gaps, one long winding region
  const big = picNew(64, 'mono');
  for (let x = 1; x < 64; x += 2) for (let y = 0; y < 64; y++) if (!((x % 4 === 1 && y === 63) || (x % 4 === 3 && y === 0))) big.pixels[y * 64 + x] = 1;
  let want = 0; for (const v of big.pixels) if (!v) want++;
  const t = Date.now();
  T.eq(picFill(big, 0, 0, 1), want, 'the whole winding region');
  T.ok(Date.now() - t < 200, 'quickly');
  T.ok(Array.from(big.pixels).every((v) => v === 1));
  const all = picNew(64, 'mono');
  T.eq(picFill(all, 63, 63, 1), 4096, 'a whole 64x64 picture');
});

T.test('drawing: clear, undo depth 50, size change keeps the top-left, palette change maps every colour to the nearest', async () => {
  haveUi();
  const st = picNew(16, 'master4');
  T.eq(picClear(st), 0, 'clearing a white picture changes nothing');
  T.eq(st.undo.length, 0);
  for (let i = 0; i < 60; i++) picStroke(st, [[i % 16, Math.floor(i / 16)]], 1 + (i % 3));
  T.eq(st.undo.length, 50, 'at most 50 steps kept');
  const after10 = picNew(16, 'master4');
  for (let i = 0; i < 10; i++) picStroke(after10, [[i % 16, Math.floor(i / 16)]], 1 + (i % 3));
  let n = 0; while (picUndo(st)) n++;
  T.eq(n, 50);
  T.eq(Array.from(st.pixels).join(), Array.from(after10.pixels).join(), 'the oldest ten strokes cannot be undone');
  T.eq(picClear(st), 10, 'clear');
  T.ok(Array.from(st.pixels).every((v) => v === 0));
  T.ok(picUndo(st));
  T.eq(Array.from(st.pixels).join(), Array.from(after10.pixels).join(), 'clear undone');
  // size
  picStroke(st, [[15, 15], [7, 7]], 3);
  T.eq(picSetSize(st, 16), false, 'the same size');
  T.eq(picSetSize(st, 12), false, 'not an offered size');
  T.ok(picSetSize(st, 8));
  T.eq([st.size, st.pixels.length, st.pixels[7 * 8 + 7], st.pixels[0]], [8, 64, 3, after10.pixels[0]], 'the top-left 8x8 kept');
  T.ok(picSetSize(st, 24));
  T.eq([st.size, st.pixels[7 * 24 + 7], st.pixels[15 * 24 + 15]], [24, 3, 0], 'grown with white (what was cut is gone)');
  T.ok(picUndo(st)); T.eq(st.size, 8);
  T.ok(picUndo(st)); T.eq([st.size, st.pixels[15 * 16 + 15]], [16, 3], 'undo brings the cut part back');
  // palette
  const m8 = picNew(8, 'master8');
  for (let c = 0; c < 8; c++) picStroke(m8, [[c, 0]], c);
  T.eq(picSetProfile(m8, 'master8'), false);
  T.eq(picSetProfile(m8, 'master32'), false, 'not an offered palette');
  T.ok(picSetProfile(m8, 'mono'));
  T.eq(m8.profile, 'mono');
  T.eq(Array.from(m8.pixels.slice(0, 8)), SPAL.fixed.master8.map((c) => nearestIn('mono', c)), 'each colour to the nearest in RGB');
  T.eq(Array.from(m8.pixels.slice(0, 8)), [0, 0, 1, 1, 0, 1, 0, 1]);
  T.ok(picUndo(m8));
  T.eq([m8.profile, Array.from(m8.pixels.slice(0, 8))], ['master8', [0, 1, 2, 3, 4, 5, 6, 7]]);
});

// ================================================================ an uploaded image

T.test('upload: scaling (contain, centred, white around; box average; alpha on white) of hand-made RGBA buffers', async () => {
  haveUi();
  const px = (o, i) => Array.from(o.subarray(i * 4, i * 4 + 4));
  // 2x2 to 8: each source pixel becomes a 4x4 block
  const src = Uint8ClampedArray.from([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 10, 20, 30, 255]);
  let o = picScale(src, 2, 2, 8);
  T.eq(o.length, 256);
  T.eq([px(o, 0), px(o, 3), px(o, 4), px(o, 7), px(o, 32), px(o, 63)], [[255, 0, 0, 255], [255, 0, 0, 255], [0, 255, 0, 255], [0, 255, 0, 255], [0, 0, 255, 255], [10, 20, 30, 255]]);
  // 4x2 to 8: 8x4 in the middle, white rows above and below
  o = picScale(Uint8ClampedArray.from(Array(8).fill([0, 0, 0, 255]).flat()), 4, 2, 8);
  T.eq([px(o, 0), px(o, 15), px(o, 16), px(o, 47), px(o, 48), px(o, 63)], [[255, 255, 255, 255], [255, 255, 255, 255], [0, 0, 0, 255], [0, 0, 0, 255], [255, 255, 255, 255], [255, 255, 255, 255]]);
  // 3x1 to 8: 8x3 at rows 2-4; columns 0-2, 3-5, 6-7 take source pixels 0, 1, 2
  o = picScale(Uint8ClampedArray.from([1, 1, 1, 255, 2, 2, 2, 255, 3, 3, 3, 255]), 3, 1, 8);
  const row = (y) => [...Array(8).keys()].map((x) => o[(y * 8 + x) * 4]);
  T.eq([row(1), row(2), row(3), row(4), row(5)], [Array(8).fill(255), [1, 1, 1, 2, 2, 2, 3, 3], [1, 1, 1, 2, 2, 2, 3, 3], [1, 1, 1, 2, 2, 2, 3, 3], Array(8).fill(255)]);
  // 8x8 to 2: the average of each 4x4 block, rounded (8 black and 8 white: 127.5 -> 128)
  const half = []; for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) half.push(...((x < 4 && y < 4) ? ((x + y) & 1 ? [0, 0, 0] : [255, 255, 255]) : x >= 4 && y < 4 ? [200, 100, 50] : [0, 0, 0]), 255);
  o = picScale(Uint8ClampedArray.from(half), 8, 8, 2);
  T.eq([px(o, 0), px(o, 1), px(o, 2), px(o, 3)], [[128, 128, 128, 255], [200, 100, 50, 255], [0, 0, 0, 255], [0, 0, 0, 255]]);
  // transparency is laid on white: transparent black is white, half-transparent black is grey
  o = picScale(Uint8ClampedArray.from([0, 0, 0, 0, 0, 0, 0, 128, 255, 0, 0, 51, 0, 0, 0, 255]), 2, 2, 2);
  T.eq([px(o, 0), px(o, 1), px(o, 2), px(o, 3)], [[255, 255, 255, 255], [127, 127, 127, 255], [255, 204, 204, 255], [0, 0, 0, 255]]);
  // a very wide image keeps one row, in the middle
  o = picScale(Uint8ClampedArray.from(Array(100).fill([0, 0, 0, 255]).flat()), 100, 1, 8);
  T.eq([row(2), row(3), row(4)], [Array(8).fill(255), Array(8).fill(0), Array(8).fill(255)], 'row 3 of 8');
});

T.test('upload: quantising to the palette by the nearest RGB colour (ties to the lower index, alpha on white); picLoadRgba is one undo step', async () => {
  haveUi();
  const q = (profile, pixels) => Array.from(picQuantize(Uint8ClampedArray.from(pixels.flat()), profile));
  T.eq(q('master4', [[200, 200, 200, 255], [139, 139, 139, 255], [40, 40, 40, 255], [0, 0, 0, 0], [255, 255, 255, 255]]), [1, 1, 3, 0, 0], 'master4; 139 is as near 192 as 86: the lower index');
  T.eq(q('mono', [[128, 128, 128, 255], [127, 127, 127, 255], [0, 0, 0, 255]]), [0, 1, 1]);
  T.eq(q('master8', [[250, 30, 10, 255], [70, 190, 5, 255], [60, 100, 250, 255], [120, 5, 250, 255], [240, 210, 5, 255]]), [3, 5, 6, 7, 4]);
  const rnd = seeded(3), rand = Array.from({ length: 200 }, () => [Math.floor(rnd() * 256), Math.floor(rnd() * 256), Math.floor(rnd() * 256), 255]);
  for (const p of UI_PROFILES) T.eq(q(p, rand), rand.map((c) => nearestIn(p, c)), p + ': 200 random colours');
  const st = picNew(8, 'master8');
  picStroke(st, [[0, 0]], 2);
  const red = Uint8ClampedArray.from(Array(16).fill([254, 36, 0, 255]).flat());
  T.ok(picLoadRgba(st, red, 4, 4));
  T.ok(Array.from(st.pixels).every((v) => v === 3), 'scaled to 8x8 and turned into the palette\'s red');
  T.eq([st.size, st.profile], [8, 'master8'], 'size and palette stay');
  T.ok(picUndo(st));
  T.eq([st.pixels[0], st.pixels[1]], [2, 0], 'one undo step brings the drawing back');
  // still editable afterwards
  T.eq(picStroke(st, [[1, 1]], 5), 1);
});

T.test('budget: picStatus gives the line "N of M bytes" and, over the limit, the reason in plain English', async () => {
  haveUi();
  const small = picNew(16, 'mono');
  picStroke(small, [[3, 3], [4, 4]], 1);
  const r = mcoimgEncodeV3(picImage(small), { nonce: 21 });
  let s = picStatus(small, 'ch:' + '11'.repeat(16), 'Pi', 21);
  T.eq([sHex(s.body), s.used, s.limit, s.fits, s.text, s.why], [sHex(r.body), r.size, 161, true, r.size + ' of 161 bytes', '']);
  s = picStatus(small, 'c:' + 'ab'.repeat(32), 'Pi', 21);
  T.eq([s.used, s.limit, s.fits, s.text, s.why], [mcoimgText(r.body).length, 150, true, mcoimgText(r.body).length + ' of 150 bytes', ''], 'a direct message counts the im3: text');
  const big = picNew(64, 'master16'), rnd = seeded(8);
  for (let i = 0; i < big.pixels.length; i++) big.pixels[i] = Math.floor(rnd() * 16);
  const rb = mcoimgEncodeV3(picImage(big), { nonce: 4 });
  s = picStatus(big, 'ch:' + '11'.repeat(16), 'Zoë', 4);
  T.eq([s.used, s.limit, s.fits, s.text, s.why], [rb.size, 159, false, rb.size + ' of 159 bytes', TOO_BIG(rb.size, 159)]);
  s = picStatus(big, 'c:' + 'ab'.repeat(32), 'Zoë', 4);
  T.eq([s.used, s.fits, s.why], [mcoimgText(rb.body).length, false, TOO_BIG(mcoimgText(rb.body).length, 150)]);
});

// ================================================================ the composer

T.test('the Picture button: shown for channels, people and room servers, hidden for repeaters and sensors (commands only), disabled while not connected', async () => {
  haveUi();
  const kinds = [[1, 'Pic person', false], [3, 'Pic room', false], [2, 'Pic repeater', true], [4, 'Pic sensor', true]];
  for (const [type, name, hidden] of kinds) {
    const c = await H.contact(H.key(0x60 + type), name, { path: null, type });
    select(contactId(c));
    T.eq($('picbtn').hidden, hidden, name);
  }
  select(chanId(pub()));
  T.eq([$('picbtn').hidden, $('picbtn').disabled], [false, false], 'a channel');
  state.online = false;
  try { renderComposerState(); T.eq($('picbtn').disabled, true, 'not connected'); } finally { state.online = true; renderComposerState(); }
  T.eq($('picbtn').disabled, false);
});

T.test('Send in a channel: POST /api/send {id, c, dt: 288, data} with the envelope (the node\'s name, 0x13, the body counted); shown at once as an outgoing picture; dialog closed; a new nonce', async () => {
  haveUi();
  const ch = pub();
  select(chanId(ch));
  picState = picNew(16, 'master8');
  picStroke(picState, [[2, 2], [3, 3], [4, 4], [12, 2]], 3);
  picFill(picState, 0, 15, 6);
  openPicture();
  T.eq($('picdlg').open, true, 'the dialog is open');
  const n0 = picNonce, img = picImage(picState);
  picRender();
  const counted = picStatus(picState, chanId(ch), state.self.name, n0);
  T.eq([$('piccount').textContent, $('picwhy').textContent, $('picsend').disabled], [counted.text, '', false]);
  const posts = H.posts((e) => (e.path === '/api/send' ? okPost() : null));
  let sent;
  try { sent = picSend(); await T.sleep(50); await flushOutbox(); } finally { posts.restore(); }
  T.eq(sent, true);
  const mine = posts.filter((p) => p.path === '/api/send');
  T.eq(mine.length, 1, 'one hand-over');
  const body = JSON.parse(mine[0].body);
  T.eq(Object.keys(body).sort(), ['c', 'data', 'dt', 'id']);
  T.match(body.id, /^[0-9a-f]{12}$/);
  T.eq([body.c, body.dt], [chanId(ch), 288]);
  T.match(body.data, /^([0-9a-f]{2})+$/, 'lower-case hex');
  const app = sUnhex(body.data), a = mcoimgFromAppData(app);
  T.ok(same(a, img), 'the envelope holds the drawing');
  T.eq([a.name, a.subtype, a.revision], [state.self.name, 1, 3], 'sent under the node\'s name');
  const nl = sUtf8(state.self.name).length;
  T.eq(sHex(app.subarray(varuintLen(nl) + nl + 1)), sHex(counted.body), 'the very body that was counted (with its nonce)');
  T.eq(app[varuintLen(nl) + nl + 1], n0);
  T.ok(picNonce !== n0 && Number.isInteger(picNonce), 'a new nonce for the next picture');
  const m = conv(chanId(ch)).msgs.slice(-1)[0];
  T.eq([m.id, m.d, m.t, m.dt, m.data, m.st, m.ob], [body.id, 'o', '', 288, body.data, 'sending', 1], 'the outgoing line');
  T.eq(posts.filter((p) => p.path === '/api/history' && String(p.body).includes(body.id)).length, 0, 'not filed by the page: the node does');
  T.eq($('picdlg').open, false, 'the dialog closed');
  T.eq(mcoimgSummary(m), 'Picture', 'the list says Picture');
  const n1 = T.created.length;
  renderMsgs(true);
  const cv = T.created.slice(n1).filter((e) => e.tagName === 'CANVAS' && e.className === 'pic');
  T.ok(cv.length >= 1 && cv.slice(-1)[0].title === 'Picture 16×16', 'drawn as a picture bubble');
  keep('sent in a channel', img, counted.body, { appHex: body.data, sender: state.self.name });
  // the same drawing sent again goes with another nonce: other bytes on air
  const posts2 = H.posts((e) => (e.path === '/api/send' ? okPost() : null));
  try { openPicture(); picSend(); await T.sleep(50); } finally { posts2.restore(); }
  const again = JSON.parse(posts2.filter((p) => p.path === '/api/send')[0].body);
  T.ok(again.data !== body.data && again.id !== body.id, 'a new send: new id, new nonce');
});

T.test('Send in a direct conversation: POST /api/send {id, c, t} with the im3: text; the text is the outgoing line', async () => {
  haveUi();
  const c = await H.contact(H.key(0x71), 'Pic friend', { path: null, type: 1 });
  select(contactId(c));
  picState = picNew(16, 'mono');
  picStroke(picState, [[1, 1], [14, 14], [1, 14], [14, 1]], 1);
  openPicture();
  const n0 = picNonce, img = picImage(picState), counted = picStatus(picState, contactId(c), state.self.name, n0);
  const posts = H.posts((e) => (e.path === '/api/send' ? okPost() : null));
  try { T.eq(picSend(), true); await T.sleep(50); } finally { posts.restore(); }
  const mine = posts.filter((p) => p.path === '/api/send');
  T.eq(mine.length, 1);
  const body = JSON.parse(mine[0].body);
  T.eq(Object.keys(body).sort(), ['c', 'id', 't']);
  T.eq([body.c, body.t], [contactId(c), mcoimgText(counted.body)]);
  T.ok(body.t.length <= 150, 'within the text limit');
  T.ok(same(mcoimgFromText(body.t), img), 'the text is the drawing');
  const m = conv(contactId(c)).msgs.slice(-1)[0];
  T.eq([m.id, m.d, m.t, m.st, m.ob, 'dt' in m], [body.id, 'o', body.t, 'sending', 1, false]);
  T.eq(mcoimgSummary(m), 'Picture');
  keep('sent directly', img, counted.body, { text: body.t });
});

T.test('over the budget: Send disabled with the reason, picSend() refuses and posts nothing (channel and direct)', async () => {
  haveUi();
  const big = picNew(64, 'master16'), rnd = seeded(12);
  for (let i = 0; i < big.pixels.length; i++) big.pixels[i] = Math.floor(rnd() * 16);
  const c = await H.contact(H.key(0x72), 'Pic big', { path: null, type: 1 });
  for (const cid of [chanId(pub()), contactId(c)]) {
    select(cid);
    picState = big;
    openPicture();
    picRender();
    const s = picStatus(big, cid, state.self.name, picNonce);
    T.eq(s.fits, false);
    T.eq([$('piccount').textContent, $('picwhy').textContent, $('picsend').disabled], [s.text, TOO_BIG(s.used, s.limit), true], cid.slice(0, 3));
    const before = conv(cid).msgs.length, posts = H.posts((e) => (e.path === '/api/send' ? okPost() : null));
    try { T.eq(picSend(), false); await T.sleep(50); } finally { posts.restore(); }
    T.eq(posts.filter((p) => p.path === '/api/send').length, 0, 'nothing posted');
    T.eq(conv(cid).msgs.length, before, 'no line added');
    T.eq($('picwhy').textContent, TOO_BIG(s.used, s.limit));
    $('picdlg').close();
  }
  // not connected: no Send either
  select(chanId(pub()));
  picState = picNew(8, 'mono');
  state.online = false;
  try {
    picRender();
    T.eq([$('picsend').disabled, $('picwhy').textContent], [true, 'Not connected to the node.']);
    T.eq(picSend(), false);
  } finally { state.online = true; }
});

T.test('a hand-over that is refused (404, 429) or cannot reach the node is shown on the picture as for a text, and not saved', async () => {
  haveUi();
  const ch = pub();
  select(chanId(ch));
  for (const status of [404, 429]) {
    picState = picNew(8, 'mono');
    picStroke(picState, [[status % 8, 1]], 1);
    const posts = H.posts((e) => (e.path === '/api/send' ? { ok: false, status, json: async () => ({}) } : null));
    let m;
    try {
      openPicture(); picSend();
      m = conv(chanId(ch)).msgs.slice(-1)[0];
      await H.until(() => m.st === 'fail', 3000);
      await flushOutbox();
    } finally { posts.restore(); }
    T.eq([m.err, H.line(m)], ['Not handed to the node: ' + status, 'not sent: not handed to the node: ' + status]);
    T.eq(posts.filter((p) => p.path === '/api/history').length, 0, 'not saved');
  }
  const real = fetch;
  fetch = (u, o) => (o && o.method === 'POST' && u.startsWith('/api/send') ? Promise.reject(new TypeError('Failed to fetch')) : real(u, o));
  let m;
  try {
    picState = picNew(8, 'mono'); picStroke(picState, [[7, 7]], 1);
    openPicture(); picSend();
    m = conv(chanId(ch)).msgs.slice(-1)[0];
    await H.until(() => m.st === 'fail', 3000);
  } finally { fetch = real; }
  T.eq(m.err, 'Not handed to the node: Failed to fetch');
});

T.test('outgoing picture lines from the node: a picture bubble with sent / heard N repeaters / sent 3 times, no repeater / not sent; Cancel and Retry as for channel texts', async () => {
  haveUi();
  const ch = pub();
  select(chanId(ch));
  const img = drawing('icon', 16, 'master8'), body = mcoimgEncodeV3(img, { nonce: 5 }).body, data = sHex(mcoimgEnvelope(state.self.name, body));
  const was = histSeq;
  let seq = 9100000;
  const line = (id, over) => ({ s: ++seq, c: chanId(ch), m: Object.assign({ id, d: 'o', t: '', dt: 288, data, ts: nowSecs(), ob: 1, attempt: 0, st: 'chsent', sends: 1, rep: null, quiet: null, err: null }, over) });
  const list = conv(chanId(ch)).msgs;
  list.length = 0;
  const m = { id: 'f1f1f1f1f1f1', d: 'o', t: '', dt: 288, data, ts: nowSecs(), attempt: 0, st: 'sending', ob: 1, cid: chanId(ch) };
  list.push(m);
  try {
    H.push(line(m.id, { st: 'sending', sends: null }));
    T.eq(H.line(m), 'sending…');
    H.push(line(m.id, {}));
    T.eq(H.line(m), 'sent');
    H.push(line(m.id, { rep: 2 }));
    T.eq(H.line(m), 'sent · heard 2 repeaters pass it on');
    H.push(line(m.id, { sends: 3, quiet: 1 }));
    T.eq(H.line(m), 'sent 3 times · no repeater was heard passing it on');
    H.push(line(m.id, { st: 'fail', sends: null, err: 'The node refused the message' }));
    T.eq(H.line(m), 'not sent: the node refused the message');
    T.eq([list.length, m.dt, m.data], [1, 288, data], 'still one line, still the picture');
  } finally { histSeq = was; }
  const mk = (over) => Object.assign({ id: newId(), d: 'o', t: '', dt: 288, data, ts: nowSecs(), attempt: 0, ob: 1, cid: chanId(ch) }, over);
  list.length = 0;
  list.push(mk({ st: 'sending' }), mk({ st: 'chsent', sends: 1 }), mk({ st: 'chsent', sends: 1, rep: 1 }), mk({ st: 'chsent', sends: 3, quiet: 1 }), mk({ st: 'fail', err: 'x' }));
  const n0 = T.created.length;
  renderMsgs(true);
  const made = T.created.slice(n0);
  T.eq(made.filter((e) => e.tagName === 'BUTTON' && ['Retry', 'Cancel'].includes(e.textContent)).map((e) => e.textContent), ['Cancel', 'Cancel', 'Retry']);
  const pics = made.filter((e) => e.tagName === 'CANVAS' && e.className === 'pic');
  T.eq(pics.length, 5, 'every line is drawn as a picture');
  T.eq(pics[0].title, 'Picture 16×16');
});

T.test('Retry on a failed picture: POST /api/retry {id, c, dt, data} with the same bytes (a direct picture: {id, c, t}); Cancel: POST /api/cancel {id}', async () => {
  haveUi();
  const ch = pub();
  select(chanId(ch));
  const body = mcoimgEncodeV3(drawing('dots', 16, 'mono'), { nonce: 44 }).body, data = sHex(mcoimgEnvelope(state.self.name, body));
  const m = { id: 'a7a7a7a7a7a7', d: 'o', t: '', dt: 288, data, ts: nowSecs(), attempt: 0, st: 'fail', err: 'The node refused the message', ob: 1, cid: chanId(ch) };
  conv(chanId(ch)).msgs.push(m);
  let posts = H.posts((e) => (e.path === '/api/retry' || e.path === '/api/cancel' ? okPost() : null));
  try { retry(m); await T.sleep(50); } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/retry').map((p) => JSON.parse(p.body)), [{ id: m.id, c: chanId(ch), dt: 288, data }], 'the same id and bytes');
  T.eq([m.st, m.err], ['sending', undefined]);
  m.st = 'chsent'; m.sends = 1;
  posts = H.posts((e) => (e.path === '/api/cancel' ? okPost() : null));
  try { await cancelMsg(m); } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/cancel').map((p) => JSON.parse(p.body)), [{ id: m.id }]);
  // a direct picture is a text: its Retry is a text's
  const c = await H.contact(H.key(0x73), 'Pic retry', { path: null, type: 1 });
  select(contactId(c));
  const t = mcoimgText(body), dm = { id: 'b7b7b7b7b7b7', d: 'o', t, ts: nowSecs(), attempt: 0, st: 'fail', err: 'x', ob: 1, cid: contactId(c) };
  conv(contactId(c)).msgs.push(dm);
  posts = H.posts((e) => (e.path === '/api/retry' ? okPost() : null));
  try { retry(dm); await T.sleep(50); } finally { posts.restore(); }
  T.eq(posts.filter((p) => p.path === '/api/retry').map((p) => JSON.parse(p.body)), [{ id: dm.id, c: contactId(c), t }]);
});

// ================================================================ hand the bodies to the independent reader

T.test('interop: the bodies made above are written for the independent reader (run_page.py checks them with fixture/mcoimg/check_encoded.py)', async () => {
  haveEnc();
  T.ok(INTEROP.length > 300, 'only ' + INTEROP.length + ' encoded pictures collected (a test above failed early)');
  const p = T.out('mcoimg-encoded.json', JSON.stringify({ cases: INTEROP }));
  T.ok(p || !process.env.WEBTEST_OUT, 'written');
});
