# MCOimg pictures in the web companion: drawing and sending

The web page has a Picture dialog by the composer: the user draws a small picture (or reduces an uploaded image to
one) and sends it. This document describes the encoder, the dialog and the service's path for channel datagrams.
Receiving and showing pictures, the format's reference material and its credit are in
[`mcoimg-viewing.md`](mcoimg-viewing.md); the web companion as a whole in [`WEB.md`](WEB.md), the radios in
[`RADIOS.md`](RADIOS.md), the fork in [`FORK.md`](FORK.md).

## 1. Overview

- **Channel**: a GROUP_DATA datagram, data type `0x0120`, whose application data is the MCO Advanced envelope
  `nameLen(varuint) | node name (UTF-8) | 0x13 | v3 body`. The page builds the bytes; the service sends them with
  `CMD_SEND_CHANNEL_DATA` and treats them as it treats a channel text (history line, listening for a repeater's copy,
  up to three sendings of the same packet, Cancel, Retry, survival across a restart).
- **Direct conversation** (a person, or a room server once logged in): the text `im3:<Base91(0x13 | v3 body)>`,
  handed to `/api/send` like any text, with the usual delivery, retries and history. A room server relays it to its
  members as text. Repeaters and sensors take commands only and get no Picture button.

The encoder (JavaScript, in the page) writes MCOimg **v3** only, and only wire constructs that an upstream fixture
exercises (4.3). Every body is read back by the page's own decoder before it can be sent.

Not supported: transparency (no transparent colour is written); v4 output (`0x14`/`im4:`); vector drawing; pictures
larger than one packet; regions, solidRects, quadtree, rowDelta and compactRowDelta in the encoder; dithering
(nearest colour only). No firmware, repeater or mesh-core change is involved: group data is forwarded like group
text.

## 2. Reference material

`mcoimg-reference/spec_default.md` ("Transport and envelope", "Text fallback", "Canonical payloads"),
`mcoimg-reference/CHANNEL_APP_DATA.md`, and `mcoimg-reference/mcoimg_v3_codec.dart` (the reference Dart codec, read as
data, never run), credited in [`mcoimg-viewing.md`](mcoimg-viewing.md) section 2.

## 3. Service

### 3.1 The node command

`examples/companion_radio/MyMesh.cpp`, `CMD_SEND_CHANNEL_DATA` (62):
`[62][channel_idx][path_len (0xFF = flood)][path...][data_type u16 LE][application data]`. The node answers
`RESP_CODE_OK` when `sendGroupData` queued the packet, else an error: `NOT_FOUND` for a bad slot, `ILLEGAL_ARG` for a
bad path length, data type 0 or more than `MAX_GROUP_DATA_LENGTH` = 184 - 16 - 3 = **165** bytes of application data,
`TABLE_FULL` when no packet was free.

`BaseChatMesh::sendGroupData` encrypts `[data_type lo][data_type hi][data_len][data]` into a `PAYLOAD_TYPE_GRP_DATA`
(6) packet whose payload is the channel hash byte plus `encryptThenMAC(secret, plain)`. **There is no timestamp**:
the same data in the same channel always makes the same packet. Consequences:

- a resend of the same command puts the same bytes on air, which receivers and repeaters treat as one packet;
- two separate sends of the same drawing would also be one packet, hence a fresh nonce per new send (4.5);
- the service can compute the payload in advance (`expectedDataPayload`, like `expectedPayload` for texts) and
  recognise a repeater's copy by its bytes.

`Mesh::sendFlood` calls `markSeen`, so while the node runs, a repeater's copy of our own packet is dropped before
`onChannelDataRecv`; after a restart, or once the seen table has forgotten it, it is not (3.6). The firmware does not
watch floods of group text or group data itself, so the service's resending is the only one.

### 3.2 `POST /api/send`, `/api/retry`, `/api/cancel`

```json
{"id":"0f3a9b21c4d7","c":"ch:8b3387e9c5cdea6ac9e5edbaa115cd72","dt":288,"data":"025069137a018d0042be01"}
```

A request to `/api/send` or `/api/retry` whose object has a `dt` that is not null is a datagram request:

1. `dt` not an integer, `data` not a string, `t` present and not `""`, or `c` not starting with `ch:`:
   `400 bad message`.
2. `/api/send` only: an id handed over before that the outboxes no longer hold: `200 {"ok":true,"dup":true}`; texts
   and pictures in flight at the limit: `429 outbox full`.
3. `/api/send` calls `WebChannelOutbox::addData(id, c, dt, data, &seq)`; `/api/retry` calls `retryData(...)` when the
   channel outbox knows the id, or the direct outbox does not and `c` is a channel. A datagram that would go to the
   direct outbox is `400`.
4. Results: `CH_OK` → `200 {"ok":true,"s":<seq of its first line>}`, `CH_DUP` → `200 {"ok":true,"dup":true}`,
   `CH_BAD` → `400 bad message`, `CH_NO_CHANNEL` → `404 unknown channel`, `CH_FULL` → `429 outbox full`,
   `CH_NOT_FOUND` → `404 unknown message`, `CH_CONFLICT` → `409 not in a state for that`.

`/api/cancel {"id"}` works for pictures as for texts. `/api/outbox` lists pictures under `channels`, with `payload`
the hex of the packet payload the service expects.

`addData` returns `CH_BAD`, writing nothing, unless (`checkData`):

- the id is 12 lower-case hex digits and `c` is `ch:` + 32 lower-case hex digits;
- `dt == 0x0120` (no other data type);
- `data` is lower-case hex of even length, 1..165 bytes;
- the bytes are an envelope: `nameLen` LEB128 of at most 5 bytes in shortest form; `nameLen` bytes of strict UTF-8
  (no overlong forms, surrogates, code points above U+10FFFF or truncated sequences; an empty name is accepted); the
  byte `0x13`; at least 4 more bytes (nonce, header, dimensions, container byte).

The service neither decodes the picture nor checks that the name is the node's. Then: an id the outbox holds (text or
picture) is `CH_DUP`; a channel not on the node is `CH_NO_CHANNEL`; `MAX_ACTIVE` (50) texts and pictures in flight is
`CH_FULL`.

`retryData`: an id the outbox holds is retried exactly like a text (`retry(id, "", "")`; `CH_CONFLICT` unless it
failed). Otherwise `c` and `data` both empty is `CH_NOT_FOUND`; else they are validated as for `addData`, and the
picture is adopted as failed and started again (a new line, `sending`, the current time).

### 3.3 `WebChannelOutbox`

```cpp
static const uint16_t DATA_TYPE_MCO = 0x0120;   // the only data type it sends
static const size_t   MAX_DATA      = 165;      // the node's limit for a channel datagram's application data
Status addData(const std::string& id, const std::string& cid, uint16_t data_type, const std::string& data_hex, uint32_t* first_seq);
Status retryData(const std::string& id, const std::string& cid, uint16_t data_type, const std::string& data_hex, uint32_t* first_seq);
// channel hash byte, then encryptThenMAC(secret zero-padded to 32, [dt lo, dt hi, len, data...])
static std::string expectedDataPayload(const uint8_t secret[16], uint16_t data_type, const std::string& data);

// OutMsg
uint16_t dt;        // 0: a text; 0x0120: a picture
std::string data;   // a picture's application data, raw bytes

// Port, with defaults
virtual std::string groupDataPayload(const uint8_t secret[16], uint16_t data_type, const std::string& data);
virtual void ownDatagram(const std::string& cid, const std::string& data_hex);   // a sending of ours was accepted
```

Behaviour, where it differs from a text:

- A picture does not wait for the node's name (the envelope carries the name the page put in), and its packet does not
  change when the node's name changes. Frame: `[62][slot][0xFF][dt lo][dt hi][data]`;
  `expected = groupDataPayload(secret, dt, data)`. The slot is looked up for every sending; a channel no longer on the
  node fails the first sending with `That channel is not on the node` and ends a later one quietly.
- On `OK`: `sends++`, listen 15 s, a history line, then `ownDatagram(cid, hex(data))` once per accepted sending. An
  error, an empty answer or a refused queue fails the first sending with `The node refused the message` and ends a
  later one quietly.
- `onRxPacket` accepts flood packets (route 0 or 1) of type 5 and 6 with at least one hop, not from loopback. A packet
  counts for a message only when its type matches (5 for a text, 6 for a picture) **and** its payload equals
  `expected`. Each last-hop repeater counts once.
- At most 3 sendings, 15 s apart, of the identical frame; once a repeater is heard there are no more; a failure is
  kept 10 minutes for Retry. Cancel, conversation removal, the 8 watches and `MAX_ACTIVE` are shared with texts.
- Retry of a failed picture sends **the same bytes** (same nonce): a failed picture never went out, so the packet is
  new to everyone.

### 3.4 History lines

A picture's line is a text's line with `"t":""` plus `"dt":288` and `"data":"<lower-case hex>"`, in every line of it:

```text
sending    {"c":"ch:8b33…cd72","m":{"id":"0f3a9b21c4d7","d":"o","t":"","ts":1764150000,"ob":1,"attempt":0,"st":"sending","sends":null,"rep":null,"quiet":null,"err":null,"dt":288,"data":"025069137a018d0042be01"}}
sent       {… "st":"chsent","sends":1,"rep":null,"quiet":null,"err":null,"dt":288,"data":"0250…be01"}}
heard 2    {… "st":"chsent","sends":1,"rep":2,"quiet":null,"err":null,"dt":288,"data":"0250…be01"}}
quiet      {… "st":"chsent","sends":3,"rep":null,"quiet":1,"err":null,"dt":288,"data":"0250…be01"}}
refused    {… "st":"fail","sends":null,"rep":null,"quiet":null,"err":"The node refused the message","dt":288,"data":"0250…be01"}}
cancelled  {… "st":"fail","sends":null,"rep":null,"quiet":null,"err":"Cancelled","dt":288,"data":"0250…be01"}}
```

The page's `statusLine` shows these as for texts: `sending…`, `sent`, `sent · heard 2 repeaters pass it on`,
`sent 3 times · no repeater was heard passing it on`, `not sent: the node refused the message`, `not sent: cancelled`.

Worked bytes (name "Pi", body `7a018d0042be01`, the upstream fixture rawGlobal, 4x2 master4):

```text
application data   02 50 69 13 7a 01 8d 00 42 be 01            (11 bytes: nameLen 2, "Pi", 0x13, body)
command, slot 0    3e 00 ff 20 01 02 50 69 13 7a 01 8d 00 42 be 01
plaintext          20 01 0b 02 50 69 13 7a 01 8d 00 42 be 01   (dt LE, length 11, data: one AES block)
packet payload     [hash][MAC 2][16 bytes of cipher text]     (19 bytes)
as a direct text   im3:g/5WjAL`NA
```

### 3.5 The outbox file

A picture item in the outbox file has `"t":""`, `"dt":288` and `"data":"<hex>"` besides the usual members. `load`
keeps it only if `data` passes `checkData` (else the item is dropped) and restores `expected`, the state and what
remains of the 15 s as for texts. Items without `dt` load as texts.

### 3.6 Our own picture heard back (`WebIncoming`)

```cpp
// A channel datagram this node sent (application data, lower-case hex) at ts_s: the same data heard back in that
// channel within 300 s (inclusive) counts as a copy and is not filed.
void noteOwnDatagram(const std::string& cid, const std::string& data_hex, uint32_t ts_s);
```

`WebCompanionInterface::ChanPort::ownDatagram` calls it with the wall clock. `loadHistory` also remembers outgoing
lines (`"d":"o"`) with `"dt":288` and a string `data`, at their `ts`, in the same per-channel memory as filed
datagrams. Without this, a repeater's copy of our picture arriving after a restart (when the node's seen table is
empty) would be filed as received from ourselves.

## 4. Page: the encoder

In the "MCOimg pictures" block of `src/helpers/linux/companion_page.inc`, next to the decoder.

### 4.1 Public API

| name | in | out |
|---|---|---|
| `mcoimgEncodeV3(img, opts)` | `img = {width, height, profile, pixels, transparent}` as the decoder's pictures (dynamic profiles: global512 indexes); `transparent` must be `null`/`undefined`. `opts = {nonce}`, an integer 0..255 (else 0) | `{body, size, container, algorithm, scan}` (names from `spec_default.md`; `algorithm` is `null` for solidBackground; `scan` is `'h'`, `'v'`, `'s'` or `'sv'`), or `null` for anything it cannot encode: not an object, a transparent colour, a size outside 1..256, a wrong pixel count, a pixel that is not a reference of the profile, an unknown profile, a body over 64 KiB. Never throws. `body[0]` is the nonce |
| `mcoimgBase91Encode(bytes)` | bytes | the queue algorithm of "Text fallback": the tail is one character when 7 or fewer bits remain and the queue is at most 90, else two |
| `mcoimgText(body)` | a v3 body | `'im3:' + mcoimgBase91Encode([0x13, ...body])` |
| `mcoimgEnvelope(name, body)` | name, body | LEB128 length of the UTF-8 name, the name, `0x13`, the body |
| `mcoimgCost(kind, body, name)` | `'ch'` or `'dm'`, body, node name | `{used, limit, fits}`. `'ch'`: `used = body.length`, `limit = 165 - varuintLen(nameBytes) - nameBytes - 1` (the formula of `CHANNEL_APP_DATA.md`). `'dm'`: `used = mcoimgText(body).length`, `limit = 150` |
| `mcoimgNonce(prev)` | the previous nonce, or nothing | a random integer 0..255 (`crypto.getRandomValues`, falling back to `Math.random`), never equal to `prev` |

The direct-message limit of 150 bytes is the page's `MAX_TEXT_BYTES` and the service's `WebOutbox::MAX_TEXT` (the
firmware's `MAX_TEXT_LEN` is 160). The `im3:` text is ASCII, so bytes equal characters.

### 4.2 Header, dimensions, padding

Header byte `profile | scan << 4 | implicitWhite << 6`; the transparent bit is never set. Dimensions take their
canonical mode (square <= 64: mode 0; non-square, both <= 32: mode 1; non-square, both <= 64: mode 2; otherwise mode
3). The dialog's sizes are squares <= 64 (mode 0). Zero padding to the byte boundary, nothing after it.

### 4.3 What the encoder writes

Only constructs an upstream fixture (`v3-js-decoder-fixtures.json`, `v3-js-encoder-fixtures.json`) exercises and the
Dart decoder accepts. For the integer primitives the prefix forms `0+2`, `10+4` and `110+8` are used; the escapes
(values of 276 or more) never are.

| construct | use | fixture |
|---|---|---|
| solidBackground | one colour, profiles of at most 32 colours (no high bits); white as implicit white, other colours in the context | `solidBackground`, `implicitWhiteSolid` |
| compactBlock rawGlobal | always available, scan h | `rawGlobal` |
| compactBlock rawLocal | profiles <= 64 colours, scan h | `rawLocal`, `paletteBitmap` |
| compactBlock biColorMask | at most two colours, background written, scan h | `biColorMask` |
| block compactRle | any scan; runs of at most 276 (longer runs split) | `compactRle`, `scanV`, `scanS`, `scanSV` |
| block varUintRle | any scan; runs of at most 127 (split) | `varUintRle` |
| block compactSparse | any scan; background written; segments of at most 276 (split); skipped when a gap or the count needs the escape | `compactSparse` |
| block varUintSparse | any scan; background written; every varuint one byte (<= 127), else skipped | `varUintSparse` |
| block lzPixels | any scan; greedy; literal runs <= 276, distance 1..276, length 3..278 | `lzPixels`, `mono-checker-normal` |
| block rowRepeat | any scan | `rowRepeat` |
| block bitplanes | any scan; each plane raw or RLE (RLE only without escapes) | `bitplanesRawAndRle` |
| block adaptiveBitplanes | any scan; each plane raw, RLE, constant, or the minority positions listed (no escapes) | `adaptiveBitplanesRaw`, `adaptiveLegacyRle`, `adaptiveConstantZero/One`, `adaptiveSparseOne/Zero` |
| compactBoundsBlock | around the bounding box of the pixels that are not the background; implicit white when the background is white, else the background written; inside: rawGlobal, rawLocal, biColorMask (when the box holds exactly one colour besides the background) with scan h, or any block algorithm above (sparse ones inherit the background) | `compactBoundsBlock`, `master8-transparent-normal`, `boundsBlock` |
| local palette | profiles <= 64 colours; flat (`0` + length + references, most used first) or bitmap descriptor (`1`, descriptor 0) | `rawLocal`, `paletteBitmap`, `master8-transparent-normal` |
| dimension modes 2 and 3 | only where the size requires them | not in any upstream fixture; the dialog never needs them |

Never written: a transparent colour; implicit white in block/compactBlock; regions, compactRegionsStream, solidRects,
boundsBlock (8-bit geometry), quadtree, rowDelta, compactRowDelta, directBitplanes, directRowDelta; the sorted-delta,
range-run and banked descriptors; local palettes in profiles of more than 64 colours (there only rawGlobal and
biColorMask are tried); any compactUint, rangeCompactUint or boundedCompactUint escape; a bitVarUint of more than one
byte; short-RLE planes.

### 4.4 The candidate set

Pixels are mapped to profile references (dynamic profiles: the position of the global512 value in
`dynamicIndices[profile]`). Colours are ordered by count, most used first, ties to the lower reference. The
backgrounds tried are the most used colour, plus white (0) if it occurs and is not already first. For profiles of at
most 64 colours each palette-using candidate is tried with a flat palette (frequency order) and a bitmap palette. For
pictures of more than 4096 pixels only scan h is tried.

Candidates, in this order:

1. solidBackground (one colour, profiles <= 32 colours).
2. compactBlock rawGlobal.
3. compactBlock rawLocal (profiles <= 64).
4. compactBlock biColorMask (at most two colours), each colour as the background.
5. Profiles <= 64, for each scan h, v, s, sv: block with compactRle, varUintRle, lzPixels, rowRepeat, bitplanes,
   adaptiveBitplanes; then compactSparse and varUintSparse for each background, with palettes that leave it out.
6. For each background whose bounding box is non-empty and smaller than the picture: compactBoundsBlock with
   rawGlobal, rawLocal (profiles <= 64), biColorMask (one other colour in the box), then (profiles <= 64) for each scan
   the algorithms of step 5, sparse ones with the inherited background.

Each candidate's size is counted without writing; a candidate that would need a construct outside 4.3 is dropped.
The smallest body in bytes wins, the earlier candidate on a tie; only the winner is written. LZ is parsed once per scan
and region: at each position the longest match (3..278, distance 1..276, overlapping allowed) wins, the nearer one on
a tie; with no match of 3 a literal is added (literal runs closed at 276).

### 4.5 Text, envelope, nonce, budget

- Text: `mcoimgText(body)`; body `7a018d0042be01` gives `im3:g/5WjAL`NA`.
- Envelope: `mcoimgEnvelope(state.self.name, body)`; name `Pi` gives `025069137a018d0042be01`. A name of 128 bytes or
  more takes two length bytes (`80 01` for 128).
- Budget: a channel takes 165 bytes minus the envelope overhead (161 bytes of body for the name "Pi"); a direct
  message takes an `im3:` text of at most 150 characters: 146 Base91 characters carry 949 to 1022 bits, so 117 to 126
  bytes of body depending on the bit patterns.
- Nonce: the page keeps `picNonce`, the nonce of the next picture. The body counted on the screen is encoded with it
  and is exactly the body sent; after a Send, `picNonce = mcoimgNonce(picNonce)`. The same drawing sent twice is two
  different packets; the service's resends and a Retry are the same packet.

### 4.6 Sizes

Bytes of body / characters of the `im3:` text, measured with the page's encoder (channel limit 161 for the name "Pi",
direct-message limit 150 characters):

| drawing | 8 | 16 | 24 | 32 | 48 | 64 |
|---|---|---|---|---|---|---|
| random noise, mono | 12/20 | 36/50 | 76/99 | 132/168 | 292/365 | 516/640 |
| random noise, master16 | 36/50 | 132/168 | 292/365 | 516/640 | 1156/1428 | 2052/2529 |
| ring outline with two eyes, mono | 12/20 | 24/35 | 52/69 | 71/93 | 126/160 | 182/229 |
| the same, master8 | 13/21 | 25/36 | 52/69 | 72/94 | 127/161 | 182/229 |

Other points: one colour at any size: 4 bytes; a 16x16 mono checkerboard: 7; 32x32 master4 horizontal stripes: 17;
a 64x64 mono X: 154. So line drawings fit a channel message up to 48x48 in any offered palette, and a direct message
up to about 32x32; busy pictures and reduced photos fit only at small sizes.

## 5. Page: the dialog

In the "MCOimg picture dialog" block of `companion_page.inc`.

### 5.1 Pure functions

Constants: `PIC_SIZES = [8, 16, 24, 32, 48, 64]`, `PIC_PROFILES = ['mono', 'master4', 'master8', 'master16']`,
`PIC_UNDO = 50`. A drawing state is `{size, profile, pixels: Uint8Array(size*size) of references (0 = white),
undo: [snapshots], stroking}`; a snapshot holds size, profile and a copy of the pixels.

| name | does |
|---|---|
| `picNew(size, profile)` | a white drawing; `null` unless size is in `PIC_SIZES` and profile in `PIC_PROFILES` |
| `picStroke(st, points, colour, cont)` | sets each `[x, y]` (out-of-range points ignored) to `colour`; returns the pixels changed; an invalid colour changes nothing. A call with `cont` falsy starts a stroke, `cont` true continues it; **one undo step per stroke**, pushed when it first changes a pixel. The eraser is a stroke in colour 0 |
| `picFill(st, x, y, colour)` | 4-connected flood fill with an explicit stack; returns the pixels changed; one undo step if anything changed |
| `picClear(st)` | all white; one undo step if anything changed |
| `picUndo(st)` | restores the last snapshot; `false` if none. At most `PIC_UNDO` steps are kept |
| `picSetSize(st, size)` | another offered size; keeps the top-left overlap, the rest white; one undo step |
| `picSetProfile(st, profile)` | another offered profile; every pixel becomes the nearest colour (squared RGB distance, ties to the lower index); one undo step |
| `picImage(st)` | `{width: size, height: size, profile, pixels: Array, transparent: null}` |
| `picScale(rgba, sw, sh, size)` | RGBA `sw x sh` to `size x size`, "contain": `s = min(size/sw, size/sh)`, `dw = max(1, min(size, round(sw*s)))`, `dh` likewise, placed at `floor((size-dw)/2)`, `floor((size-dh)/2)`, white around. Each target pixel averages the source pixels `floor(u*sw/dw) <= x < max(x0+1, floor((u+1)*sw/dw))` (rows likewise), each laid on white by its alpha first |
| `picQuantize(rgba, profile)` | references of the nearest colours, each pixel laid on white by its alpha |
| `picLoadRgba(st, rgba, sw, sh)` | `picQuantize(picScale(...))` replaces the pixels; one undo step; `false` for bad dimensions or buffer length |
| `picSendBody(id, cid, body, name)` | channel: `{id, c, dt: 288, data: hex(mcoimgEnvelope(name, body))}`; otherwise `{id, c, t: mcoimgText(body)}` |
| `picStatus(st, cid, name, nonce)` | encodes `picImage(st)` with that nonce and reads it back with `mcoimgDecodeV3`; if encoding fails or the read-back differs: `fits: false`, `why = 'This picture could not be prepared.'`. Otherwise `{body, used, limit, fits, text: '<used> of <limit> bytes', why}` from `mcoimgCost` (`'ch'` when `cid` starts with `ch:`) |

### 5.2 The dialog

The composer form has `<button id="picbtn">Picture</button>` (title "Draw a picture and send it") before Send. It
opens `<dialog id="picdlg">` ("Picture") with:

| id | element |
|---|---|
| `picsize` | select "Size": `8 × 8` to `64 × 64` |
| `picprof` | select "Colours": "2 (black and white)", "4 greys", "8 colours", "16 colours" |
| `picpal` | group "Colour": one button per palette colour, `aria-label` `#rrggbb`, `aria-pressed` on the current one |
| `picpen`, `piceraser`, `picfill` | tool buttons with `aria-pressed`; picking a colour while the eraser is active switches to the pen |
| `picclear`, `picundo` | Clear, Undo |
| `picgrid` | the drawing itself, a canvas (`tabindex="0"`, `role="img"`, `aria-label` "Drawing, N × N"), about 384 px wide |
| `picfile` | `<input type="file" accept="image/*">`, "Upload image" |
| `piccount` | "N of M bytes" |
| `picwhy` | the reason Send is off, or empty |
| `picsend` | Send; a `data-close` button closes |

Glue: pointer down/move/up on the grid map to cells and call `picStroke` (with the cells between successive pointer
positions filled in) or `picFill`; the arrow keys move a highlighted cell and Space or Enter apply the tool there; the
selects call `picSetSize` / `picSetProfile` (the current colour becomes its nearest match). An uploaded file is
decoded in the browser with `createImageBitmap`, drawn at most 1024 px on its long side into an offscreen canvas,
read with `getImageData` and passed to `picLoadRgba`; nothing is uploaded to the service. While drawing, the encoding
waits for a 150 ms pause. The first opening starts a 16x16 master8 drawing with the pen and the
palette's black; the drawing is kept between openings and after a Send.

### 5.3 Globals and flow

- `picState` (the drawing, initially `null`) and `picNonce` (the next picture's nonce).
- `openPicture()`: nothing unless a picture may go to the selected conversation; creates the drawing if needed,
  renders, `showModal()`.
- `picRender()` (synchronous): draws the grid; `s = picStatus(picState, state.sel, state.self.name, picNonce)`;
  `piccount` = `s.text`; `picwhy` = `Not connected to the node.` when offline, else an upload error if one is
  pending, else `s.why`; `picsend.disabled = !state.online || !s.fits`.
- `picSend()`: returns `false` without posting unless the conversation allows pictures, the page is online and the
  picture fits. Otherwise: `id = newId()`, the body from `picSendBody`, an outgoing line
  `{d:'o', t: body.t || '', ts, attempt: 0, st: 'sending', id, ob: 1}` plus `dt`/`data` for a channel, added to the
  conversation (the node writes the history line), `handOver('/api/send', body, m)` (errors as for texts), a new
  nonce, the dialog closed.
- `retry(m)`: a line with `dt === 288` and a string `data` retries as `{id, c, dt: 288, data}` (the same bytes); any
  other line, including a direct `im3:` text, as `{id, c, t}`. Cancel is `/api/cancel {id}` as for texts.
- Display needs nothing new: `renderMsgs` draws outgoing data lines and `im3:` texts as pictures with `statusLine`,
  Retry and Cancel, and the preview says `You: Picture` (`mcoimg-viewing.md` section 5).

### 5.4 Wording

| where | text |
|---|---|
| `piccount` | `<used> of <limit> bytes` |
| `picwhy`, too big | `Too big to send in one message: <used> bytes, at most <limit> fit. Try a smaller size or fewer colours.` |
| `picwhy`, offline | `Not connected to the node.` |
| `picwhy`, upload failed | `That file could not be read as a picture.` |
| `picwhy`, encoder failure | `This picture could not be prepared.` |

### 5.5 Where the Picture button shows

`renderComposerState()` sets `picbtn.hidden` when there is no target or the target is a repeater or sensor
(`isManaged`), and `picbtn.disabled = !state.online`, like Send. Where the composer itself is hidden, the button
goes with it. `submit()` is not used for pictures.

## 6. Tests

- `test/web/page/mcoimgsend.js` (page): the encoder on the upstream fixture pictures and several hundred synthetic
  ones (all dialog sizes and profiles, strips, every dimension mode, 256x256, all 16 profiles); Base91, text,
  envelope, budget, nonce; the drawing functions; Send, Retry and Cancel of picture lines.
- Interoperability: every body that test encodes is read back by the independent reference reader in
  `test/web/fixture/mcoimg/` (`mcoimg_ref.py`, through `check_encoded.py`), which also checks the `im3:` text and the
  envelope and rejects any construct outside 4.3.
- `test/test_web_chandata` (unit): validation, the command frame, states, `ownDatagram`, resends, repeater copies
  (type 6 only, exact bytes), texts and pictures together, refusals, Cancel, Retry with the same bytes, adoption, the
  outbox file across a restart, the payload layout.
- `test/test_web_incoming` (unit): `WebIncomingDatagram.OurOwnSentPictureInTheHistoryIsNotFiledWhenHeardBack`.

## 7. Status and limits

- Encoded pictures are checked by round-trip through the page's decoder and through an independent reference reader
  written from the format documents. Pictures drawn here have **not yet been confirmed to display in MeshCore One or
  other apps**.
- Channel pictures go out in the plain v3 envelope (`0x13`), whereas MeshCore One sends a v4 wrapper (`0x14`, one
  raster layer) on channels. The reference defines `0x13` under `0x0120` as the MCOimg v3 channel form
  (`spec_default.md`, "Official MeshCore channel binary route"; `CHANNEL_APP_DATA.md`, "Subtypes"; `v4_spec.md`, "MCO
  Advanced transport": "V3 and v4 share the official `group_data` app-data type"), and its receiver rules show the
  unsupported placeholder only for MCOimg revisions other than `0x03` and `0x04`. Those documents describe MCO
  Advanced; nothing in them states how MeshCore One handles a `0x13` channel datagram.
- `spec_default.md` says the packet nonce "is refreshed for every send so the same image does not produce an identical
  radio payload when resent". Here a new Send gets a new nonce, but the service's resends and Retry deliberately repeat
  the same bytes, so that receivers and repeaters see one packet.
- The drawing dialog's pointer, touch, keyboard and file-upload glue has only been tested with a stub DOM, not in a
  real browser on touch devices.
- Encoding time on a Raspberry Pi in Node: roughly 0.4 to 0.6 s for a 64x64 master16 noise picture (the worst case the
  dialog offers), about 2.5 s at 256x256.
- The encoder covers only part of the v3 format (4.3); bodies may be larger than what the reference encoder would
  produce for the same picture.
