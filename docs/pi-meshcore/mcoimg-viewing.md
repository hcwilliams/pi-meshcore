# MCOimg pictures in the web companion: viewing

MCOimg is the small pixel-picture format of the MCO Advanced project; MeshCore One also sends it. This document
describes how the companion daemon and its web page receive and show such pictures. Drawing and sending them is
described in [`mcoimg-sending.md`](mcoimg-sending.md); the web companion as a whole in [`WEB.md`](WEB.md) (section 7
is its summary of pictures), the radios in [`RADIOS.md`](RADIOS.md), and the fork in [`FORK.md`](FORK.md).

The division of work:

- the **service** files every received channel datagram of data type `0x0120` (MCO Advanced) as a history line in
  its channel, with the application data kept as hex. It does not decode pictures;
- the **page** decodes MCOimg v3 completely and the raster-layer subset of v4, and draws pictures in message bubbles,
  in place of the text, both for those data lines and for message texts that are exactly a picture text;
- what cannot be shown gets a plain-English placeholder; conversation previews say "Picture".

## 1. Forms read

| sender / where | form |
|---|---|
| MeshCore One, direct message | text `im3:<Base91(0x13 \| v3 body)>` |
| MeshCore One, channel, radio without channel data | group text `SenderName: im3:...` |
| MeshCore One, channel (normal) | GROUP_DATA datagram, data type `0x0120`, application data `nameLen(varuint) \| name \| 0x14 \| v4 body`; the v4 body is a mixed document with one RASTER_LAYER at (0,0) wrapping a v3 body |
| MCO Advanced | v3 as `0x13` envelopes and `im3:` texts; v4 documents as `0x14` envelopes and `im4:` texts (`im4:` is Base91 of the v4 body **without** the `0x14` byte) |

Not handled: v1/v2 (`im:`, data type `0xFFF0`); v4 vector figures, text figures, groups and repeats (shown as
"unsupported"); AEIC chunks (`0xAE1C`); pictures on the raw packet pages (packet log, flood watch); image packs and
identity hashes. The page raises no browser notifications and has no message search, so neither needs a picture
summary.

## 2. Reference material and credit

The format and the reference material belong to the MCO Advanced project (copyright zjs81, MIT licence). The files in
[`mcoimg-reference/`](mcoimg-reference/) are included unmodified under that licence
([`mcoimg-reference/LICENSE`](mcoimg-reference/LICENSE)) for documentation; nothing in this repository builds or runs
them.

- `spec_default.md`: the v3 format. Sections cited below by heading.
- `v4_spec.md`: the v4 format. Only "Canonical document", "Dimensions", "Coordinates and rendering", "Integer
  primitives", "Command stream" (opcode numbers), "Raster layers", "Transport tail and replies" and "Validation"
  matter here.
- `CHANNEL_APP_DATA.md`: the `0x0120` envelope and the receiver rules.
- `mcoimg_v3_codec.dart`: the reference Dart codec. Where the text leaves a point open, the page follows the Dart
  reader (section 4.3).
- `mcoimg_palette.dart`, `mcoimg_dynamic_palettes.dart`, `mcoimg_types.dart`: the palette tables, carried by the page
  as `MCOIMG_PALETTES` (16 profiles in wire order: 9 fixed of 2, 4, 8, 16, 32, 64, 8, 16, 32 colours; `global512`;
  7 dynamic of 8 to 512 entries, the last the identity).

## 3. Service

### 3.1 The frame

The node (`examples/companion_radio/MyMesh.cpp`, `onChannelDataRecv`) queues a received channel datagram as

```
[27][snr x4, int8][0][0][channel_idx][path_len][data_type lo][data_type hi][data_len][data ...]
```

with a `PUSH_CODE_MSG_WAITING` notice, like a channel text. `path_len` is the packet's packed path byte for a flood,
`0xFF` otherwise. The frame carries no path bytes and no timestamp; `NOTE_MESSAGE_PATH` records the side record (0xF0
path, 0xF6 antenna) for it exactly as for channel texts.

`RESP_CODE_CHANNEL_DATA_RECV` (27) is a message code for the sync in `WebIncoming` (after filing one it asks for the
next message at once, as after a text) and for `WebCompanionInterface::isMessageFrame`, so a frame outside the sync
window is filed by the service rather than forwarded raw to the page.

### 3.2 Filing (`WebIncoming::file`)

- Shorter than 9 bytes, or `data_len` larger than the bytes after it: not filed. Bytes after `data_len` are ignored.
- `data_type != 0x0120`: not filed and not remembered.
- Channel slot unknown or empty: dropped with a log line, as for channel texts.
- Everything else under `0x0120` is filed, whatever the subtype (MCOimg, MCMP, MCOtxt, unknown) and whether or not the
  envelope parses: the page decides what to show.
- Sender: the envelope (`CHANNEL_APP_DATA.md`, "The MCO Advanced envelope") is a `nameLen` LEB128 varuint of at most
  5 bytes in shortest form (a `0x00` byte after the first ends it as invalid), then `nameLen` bytes of name, then
  **at least one** more byte (subtype/revision). The name must be valid UTF-8. `from` is that name when it parsed and
  is non-empty, otherwise `"Unknown"`.
- Copies: a datagram has no clock, and repeats of one flood are already removed by the mesh's packet hash. The same
  application data (byte-identical) in the same channel within 300 s (inclusive, either direction) of a datagram
  already filed is a copy and is not filed. Only filed datagrams, and our own sent ones (`mcoimg-sending.md` 3.6), are
  remembered; a copy does not extend the window. `loadHistory` rebuilds this memory from history lines with `"dt":288`,
  so it survives a restart. Channel texts never match datagrams and vice versa. At most `KEEP_PER_CONV` (300) are kept
  per channel; `forgetConversation` forgets them.
- Path, hops, antenna: as for channel texts (`hops` = `path_len & 63`, or `null` for `0xFF`; `path`/`ps` from the 0xF0
  part of the side record; `rx`/`ysnr`/`yrssi` from the 0xF6 part; when `rx` is `"b"` the `snr` is the vertical
  antenna's).
- No route learning and no contact card from a datagram.

### 3.3 The history line

```json
{"c":"ch:8b3387e9c5cdea6ac9e5edbaa115cd72","m":{"id":"0f3a9b21c4d7","d":"i","t":"","ts":1764150000,"snr":-3,
 "hops":1,"from":"Ann","path":"1234","ps":2,"dt":288,"data":"03416e6e137a018d0042be01"}}
```

| field | value |
|---|---|
| `id` | a new 12-digit lower-case hex id |
| `d` | `"i"` |
| `t` | `""`, always present |
| `ts` | wall clock at filing, seconds |
| `snr` | frame SNR / 4 |
| `rx`, `ysnr`, `yrssi` | only when the side record says the Yagi heard it |
| `hops` | number or `null` |
| `from` | envelope name or `"Unknown"` |
| `path`, `ps` | only when the side record gives the path |
| `dt` | `288` (0x0120) |
| `data` | the whole application data (`data_len` bytes), lower-case hex; `""` when empty |

The line is numbered, appended and pushed (0xF2) to an open page like any other history line.

## 4. Page: decoder

Plain global functions and constants in the "MCOimg pictures" block of `src/helpers/linux/companion_page.inc`; no
modules, no network.

### 4.1 Public API

A *picture* is `{ kind: 'picture', width, height, profile, pixels, transparent }`. `profile` is the profile name
(`'master4'`, `'dynamicGlobal512'`, ...). `pixels` holds `width*height` palette references, row-major: for fixed
profiles the index in the profile, for dynamic profiles the **global512 index**, and `-1` for a cell where nothing is
drawn (only from v4 compositing). `transparent` is a reference or `null` (always `null` for v4). Other results are
`{ kind: 'unsupported' | 'damaged' | 'other', reason?, ... }`. No public function throws, whatever the input
(internal errors become `damaged`).

| name | in | out |
|---|---|---|
| `mcoimgDecodeV3(bytes)` | a bare v3 body (nonce first) | picture or `damaged` |
| `mcoimgDecodeV4(bytes)` | a v4 body (nonce first, optional tail) | picture (composited), `unsupported` or `damaged` |
| `mcoimgFromText(text)` | string | `null` if not a picture text (4.4), else a result plus `version` |
| `mcoimgFromAppData(bytes)` | `0x0120` application data | result plus `name`, `subtype`, `revision`; not an envelope: `{kind:'other', name:null, subtype:null, revision:null}` |
| `mcoimgRgba(pic)` | a picture | `Uint8ClampedArray` of `width*height*4`; `-1` cells and cells equal to `transparent` are `0,0,0,0` |
| `mcoimgBase91Decode(str)` | string | `Uint8Array`, or `null` if a character is outside the alphabet |
| `mcoimgSummary(m)` | a message | `'Picture'` (picture, unsupported, damaged), `'Data message'` (`other`), or `null` for a plain text |
| `MCOIMG_PALETTES` | | `{ profiles, fixed, global512, dynamicIndices }` |

`mcoimgFromAppData` dispatches on the subtype/revision byte: `0x13` decodes the body as v3, `0x14` as v4, any other
MCOimg revision is `unsupported`, any other subtype is `other`. Its envelope rules are the service's (3.2), with the
name decoded by `TextDecoder('utf-8', { fatal: true })`. (`CHANNEL_APP_DATA.md` routes an undecodable body of a known
MCOimg revision to the unknown-subtype placeholder; this page shows "damaged" instead.)

### 4.2 Base91

`spec_default.md`, "Text fallback": the 91-character alphabet, the 13/14-bit queue, and a final single character
emitted as `(queue | value << bitCount) & 0xFF`. `:` and `"` are in the alphabet; space, `'`, `-`, `\` and newline are
not. Vectors: `''` → [], `'A'` → [0], `'B'` → [1], `'"'` → [90], `'""'` → [88], `'fPNKd'` → "test",
`'~~~~'` → [252,159,255].

### 4.3 MCOimg v3

Grammar: `spec_default.md`, "Bit order and integer primitives", "v3 body layout", "Containers", "Region and bounds
geometry", "Local palettes", "Block algorithms", "Implicit white background", "Transparency", "Decoder validation
requirements". Fields are read least-significant bit first at the current bit position; only the end of the body is
byte-aligned. `bitLength(0) = 0` and a 0-bit field reads 0. `N` is the profile's size, `gb = bitLength(N-1)`.
Every violation below makes the result `damaged`.

| point | rule as implemented |
|---|---|
| `compactUint` | `0`+2 bits, `10`+4 (+4), `110`+8 (+20), `111` + bitVarUint, which **is** the value (any value) |
| `boundedCompactUint(max)` | `max <= 7`: `bitLength(max)` bits; else as compactUint but the escape is `276 + read(bitLength(max-276))`, invalid when `max < 276`; result > max invalid |
| `rangeCompactUint(max)` | `max < 0` invalid; `max <= 7`: `bitLength(max)` bits; else compactUint; > max invalid |
| bitVarUint | at most 5 bytes; no shortest-form check |
| header | byte after the nonce: `profile` bits 0-3, `scan` 4-5, `implicitWhite` 6, `transparent` 7; then dimensions; then the container byte (`container` bits 5-7, `context` bits 0-4); then, if bit 7, the transparent reference (`gb` bits) |
| dimensions | mode 0: square <= 64 (6 bits); mode 1: w != h (5+5); mode 2: w != h and not both <= 32 (6+6); mode 3: `0` square > 64 (8) or `1` w != h, not both <= 64 (8+8). Non-canonical forms are invalid |
| output references | fixed profiles as read; dynamic profiles mapped through `dynamicIndices` to global512, for pixels, backgrounds, palettes and the transparent colour alike |
| implicit white | reference 0 in every profile. In `block`/`compactBlock` only with a background-bearing algorithm; bounds, regions and solidRects use it as the background; solidBackground requires context 0 |
| containers | 0 `block`, 1 `compactBlock`, 2 `boundsBlock`, 3 `compactBoundsBlock`, 4 `regions`, 5 `compactRegionsStream`, 6 `solidBackground`, 7 `solidRects` |
| `block` / `compactBlock` | `block` with rawGlobal, rawLocal or biColorMask is invalid; `compactBlock` takes only those three; algorithm ids above 15 are invalid |
| top-level scan | must be h for compactBlock, regions, compactRegionsStream, solidBackground and solidRects, for compactBoundsBlock with rawGlobal/rawLocal/biColorMask, and for quadtree anywhere |
| background-bearing algorithms | compactSparse (3), biColorMask (4), varUintSparse (15) read their own background (unless implicit white) when not inherited. biColorMask: foreground (`gb` bits), then one bit per pixel in scan order (1 = foreground). Sparse: local palette, then segments; an own palette containing the background is invalid |
| compactSparse | count `bounded(n-1)+1`; per segment: gap `bounded(n-pos-1)`, colour (local index), length `bounded(n-pos-1)+1` |
| varUintSparse | count (bitVarUint) 1..n; per segment skip, colour, length (bitVarUint); skip past the block, start at or after the end, length 0 or past the end are invalid |
| boundsBlock / compactBoundsBlock | background (unless implicit white), geometry (8-bit fields / compact), then the block body with that background inherited; the image is the background with the block painted at its bounds |
| compact geometry | `x: bitLength(W-1)`, `y: bitLength(H-1)`, `wMinus1: bitLength(W-x-1)`, `hMinus1: bitLength(H-y-1)`; 8-bit geometry is x, y, w-1, h-1 in 8 bits each; anything outside the image is invalid |
| `regions` | `context+1` regions; background; per region 8-bit geometry, `algorithm:5`, `scan:2` unless rawGlobal/rawLocal/biColorMask; regions paint in order over the background, which sparse/mask bodies inherit |
| `compactRegionsStream` | `context+1` regions; background; `hasCommon`, `hasDelta`, `hasShared` (1 bit each); common header (`algo:5`, where 31 marks hybrid and is followed by the real `algo:5`; `scan:2` unless compact-header); shared palette; per region: compact geometry for region 0 and whenever `hasDelta` is 0, else zigzag `compactUint` deltas of x, y, w, h; for hybrid one `usesIndividualHeader` bit; an own header when there is no common one or the bit is set; then the body |
| shared palette | algorithms with a local palette omit theirs; rawGlobal, directBitplanes and directRowDelta are invalid in a shared-palette region; a sparse segment in the background colour is invalid; biColorMask's foreground is a local index of `bitLength(len-1)` bits and may not equal the background |
| `solidBackground` | implicit white: colour 0, context must be 0; otherwise colour = context + `(gb-5)` high bits (read after the transparent field) when `gb > 5`; >= N invalid |
| `solidRects` | background, local palette, 1 bit making `count = (context \| bit << 5) + 1`, then per rect compact geometry and a local index; painted in order |
| local palette, N <= 64 | `0` + `lengthMinus1:gb` + entries (`gb` each), or `1` + `descriptor:2` |
| local palette, N > 64 | `0`+6 (1-64), `10`+6 (65-128), `110`+8 (129-384), `1110`+7 (385-512), `1111` + `descriptor:2`; length > N invalid |
| descriptors | 0 bitmap: N bits, bit i = reference i. 1 sorted delta: length, first reference, then `compactUint(gap)` each, ref = prev+gap+1. 2 range runs: `rangeCompactUint(runs-1, N-1)+1` runs of `start:gb` + `compactUint(len-1)`, strictly increasing. 3 banked, dynamicGlobal512 only: selector 0 = `bankMask:8` and 64 bits per selected bank (a selected bank with no bit set is invalid); selector 1 = ordered: length, then `0` + `bank:3` + 6-bit offsets (at most 64), or `1` + `bankMask:8` (at least two banks) + per entry a bank index and a 6-bit offset, every selected bank used. Empty palettes and duplicates are invalid |
| descriptor length | N <= 64: `gb` bits + 1; else `0`+6, `10`+6 (+65), `11` + `bitLength(N-129)` (+129), the last invalid for N <= 128 |
| scans | 0 h (rows), 1 v (columns), 2 s (rows, odd rows reversed), 3 sv (columns, odd columns reversed); a block's sequence is placed through the traversal; the row length for rowRepeat, rowDelta and compactRowDelta is the block width for h/s and its height for v/sv |
| local indexes | every decoded index < palette length (also after bit-plane assembly) |
| quadtree | depth-first, children TL, TR, BL, BR; a leaf bit then a local index; `w == 1` splits top/bottom, `h == 1` left/right, first halves `w>>1`/`h>>1`; a split 1x1 is invalid |
| bitplanes / adaptiveBitplanes | planes from bit 0. bitplanes: `0` raw bits or `1` RLE (start bit, then alternating runs). adaptive: `0` raw, `10` RLE, `110` short RLE (runs 1, 2, 3 or the escape `rangeCompactUint(len-4, remaining-4)+4`), `111` + mode:2 (all zero, all one, ones listed, zeros listed) |
| directBitplanes / directRowDelta | only for grayscale (profile ids 6, 7, 8) and dynamic profiles; values are profile ids, mapped at output; residual coding only for direct grayscale |
| rowDelta | as written; with `allowShiftPredictors` 0 there are no predictor bits; a shifted predictor on the virtual first row is invalid; a repeat or repeat run of the virtual row gives rows of zeros |
| compactRowDelta | ops 0 and 6 on the virtual first row give zeros; for ops 2, 4, 5 all positions are read first, then the values; op 3 reads the positions, then **one** value (raw, or a residual against the prediction at the first position) written to every listed position; a value outside the palette is invalid |
| end of body | zero padding to the byte boundary and no further byte |
| transparency | metadata only: pixels keep their reference; `mcoimgRgba` gives alpha 0 where pixel == transparent |

Where the text was open, these rules follow the Dart reader (`_V3BitReader`, `_decodeBody`, `_decodeBlockBody`,
`_decodeBlockBodyWithSharedPalette`, `_readRowDeltaBody`, `_readCompactRowDeltaBody`, `_readLocalPalette*`,
`_validateTopLevelScan`). No upstream fixture reaches the following, so they rest on the Dart reader alone: the
compactUint escape; the scan rule for regions and the solid containers; the shared-palette rules; hybrid and
per-region headers in compactRegionsStream; solidBackground high bits; flat palettes of more than 64 entries; 1-wide
quadtree splits; the short-RLE escape; rowDelta ops other than raw rows, op 1 and extended op 2, and shift
predictors; compactRowDelta ops 1-6, residuals and the positions-then-values order.

### 4.4 Picture texts

A message text is a picture text when, after `trim()`, it starts with `im`, the part between `im` and the **first**
`:` is 1 or 2 ASCII digits with a value 0..15, and the rest is non-empty and entirely Base91. So `im2: on my way`,
`im3: x`, `im:...` (v1/v2), `im16:...` and `IM3:...` stay text. For a picture text:

- version 3: Base91-decode; empty, or first byte != `0x13`, is damaged; else decode the rest as v3;
- version 4: Base91-decode; that is the v4 body (no `0x14`); empty is damaged;
- any other version (0-2, 5-15): unsupported.

### 4.5 MCOimg v4, raster subset

`v4_spec.md`. Body = nonce (1 byte) + document (+ transport tail). Shorter than 2 bytes or longer than 64 KiB: damaged.

1. `mode:2`: 1 (mixed) continues; 0 (vector), 2 and 3 are **unsupported**.
2. `paletteProfile:4`, dimensions (as v3).
3. `hasBackgroundOverride:1`; if 1, `backgroundPresent:1`; if that is 1, a colour of `max(1, bitLength(N-1))` bits.
   Background: no override: profile white (0); present: that colour (dynamic: mapped to global512); absent:
   transparent (-1).
4. Commands, `op:4` each: 0 is END; 15 followed by `ext:4` = 14 is RASTER_LAYER. Every other opcode or extension is
   **unsupported** (decoding stops at the first).
5. RASTER_LAYER: origin x and y as stored codes of `max(1, bitLength(size + 2*margin - 1))` bits, with
   `margin = min(16, max(1, ceil(size/8)))` and value = code - margin; a code >= `size + 2*margin` is damaged. Then
   `v3HeaderHigh:4`, then `payloadLength` as v4 `bitCompactUint` (the `111` form is a byte-group varUint7 of at most
   5 bytes without a leading zero group and must hold a value > 275); `payloadLength < 2` is damaged; then that many
   bytes, read 8 bits each at the current position. `payloadLength` counts the v3 body without its nonce and without
   its header byte; the decoder rebuilds `[nonce, (v3HeaderHigh << 4) | paletteProfile, ...payload]` and decodes it
   with the strict v3 decoder (padding and trailing rules apply inside). Anything but a picture, or a layer profile
   different from the document's, is damaged.
6. After END: zero padding to the byte boundary; a mixed document with no layer is damaged.
7. Transport tail, if bytes remain: a flags byte; bits 2-7 set is **unsupported**; flags 0 is damaged (an encoder
   never writes an empty tail); bit 0: byte-varUint7 length (shortest form, at most 5 bytes, > 0) and a UTF-8 name;
   bit 1: 4 bytes; anything after the last field is damaged.
8. Compositing: start from the background; paint each layer in stream order at its origin, clipped to the canvas;
   a layer pixel equal to that layer's transparent colour is not painted. The result has `transparent: null` and
   `-1` for transparent cells.

### 4.6 Limits and robustness

- Every loop or allocation driven by a decoded number is checked first against what is left (pixels, rows, bits,
  bytes); arithmetic that can pass 2^31 uses multiplication, not shifts. Work is linear in input bits plus output
  pixels per layer.
- Bodies up to 64 KiB decode; larger ones are damaged.
- Any truncation of a v3 body, any truncation of a v4 picture other than a cut exactly before the tail, any trailing
  byte and any set padding bit is damaged.

## 5. Page: display

### 5.1 Which messages

`renderMsgs` builds the bubble body with `mcoimgBody(m) || msgText(m.t)` for incoming and outgoing messages
(contact cards are untouched). `mcoimgBody` uses `mcoimgOf(m)`:

- `m.dt === 288` with a string `data`: a data line. `data` that is not even-length hex is treated as
  `{kind:'other', subtype:null}`, otherwise it goes through `mcoimgFromAppData`;
- otherwise, a text starting with `im` (after white space) goes through `mcoimgFromText`; `null` means a plain text.

Results are cached in a `Map` of at most 100 entries keyed by the source string, never on the message object
(`msgLine` writes every field of a message back to the history on compaction). Everything else in the bubble stays:
the sender button, the route view on click, the meta line (`statusLine`), the antenna tag (`rxTag`), Reply, Retry,
Cancel.

### 5.2 Drawing

- A `canvas.pic` of `width x height` (one canvas pixel per picture pixel), labelled `'Picture W×H'` (U+00D7) as
  `title`, text content and `aria-label`, `role="img"`.
- Integer up-scaling in CSS: `scale = max(1, min(8, floor(192 / max(width, height))))`.
- `image-rendering: pixelated` (and `crisp-edges`), a light checkerboard behind transparent cells.
- Drawn synchronously when the bubble is built: `createImageData`, `data.set(mcoimgRgba(pic))`, `putImageData`.

### 5.3 Placeholders

Instead of the canvas, a `div.picnote` with exactly one of:

| result | text |
|---|---|
| unsupported (v4 vectors/text/groups, modes 0/2/3, unknown tail flags, MCOimg revision other than 3/4, `imN:` with N other than 3, 4) | `This picture is in a format this page cannot show yet.` |
| damaged | `This picture arrived damaged and cannot be shown.` |
| data line, subtype other than 1 (MCMP `0x2x`, MCOtxt `0x3x`, unknown) | `Received data this page cannot show (0x0120 MCO Advanced, subtype S version R).` (decimal) |
| data line that is not an envelope, or `data` not hex | `Received data this page cannot show (0x0120 MCO Advanced).` |

No sentinel strings, hex or raw `imN:` text are shown.

### 5.4 Previews, unread, history

- The conversation list preview uses `mcoimgSummary(last) || last.t`: `Ann: Picture`, `You: Picture`, `Picture`,
  `Ann: Data message`.
- A data line is `d:'i'` and counts as unread like a text.
- The page never writes `dt`/`data` lines itself; they pass through `loadHistory`, `applyHistoryPush` and compaction
  unchanged.

## 6. Tests

- `test/web/page/mcoimg.js` (page): the API and palettes; every upstream fixture
  (`test/web/fixture/mcoimg/v3-js-decoder-fixtures.json`, `v3-js-encoder-fixtures.json`, 39 + 6) decoded as a bare
  body, as an `im3:` text and inside a `0x0120` envelope; larger v3 bodies and 38 v4 raster cases; Base91; picture
  text recognition; envelope parsing; truncations, padding, trailing bytes, bit flips and random input; RGBA; the
  bubbles, placeholders and previews.
- `test/web/fixture/mcoimg/`: the upstream fixtures unchanged, `palettes.json`, and an independent reference reader
  (`mcoimg_ref.py`) written from the documents, which decodes every upstream fixture and checks the generated v4 and
  extra v3 fixtures.
- `test/test_web_incoming` (unit, `WebIncomingDatagram.*`): filing, sender names, malformed envelopes, other data
  types, short frames and unknown slots, the 300 s copy window (also across `loadHistory`), antenna fields, and the
  sync asking again at once after a datagram.

## 7. Status and limits

- Decoding is checked against the upstream project's published fixtures and against v4 cases generated here; the
  rules listed at the end of 4.3 are not reached by any upstream fixture and follow the Dart reader only.
- The MeshCore One forms in section 1 are taken from observed traffic, not from a MeshCore One specification.
- Only the raster subset of v4 is shown; documents with vectors, text, groups or repeats get the "cannot show yet"
  placeholder.
- An undecodable body of a known MCOimg revision is shown as "damaged", where `CHANNEL_APP_DATA.md` would show its
  generic "unknown subtype" placeholder.
- Pictures are not shown on the raw packet pages, and the service never decodes them.
