# Web companion tests

Regression tests for the web service of `meshcored-companion` (the Linux companion daemon) and for the page it
serves. They pin down what the service and the page do, so a change to either can be checked against them. All
message handling (delivery and resending of direct and channel messages, filing of received ones, duplicate
suppression, route learning) is done by the service; the page hands messages over and displays what the service writes.

Everything runs against throwaway nodes started from a synthetic data directory (`fixture/`): no real node, radio,
key, contact or message is involved. The radio is a fake hub (`lib/fakehub.py`) that stands in for the shared radio.

Suites:

- `test_service.py`: the service at protocol level (raw HTTP and WebSocket clients).
- `run_page.py` with `page/*.js`: the page's script run in Node.js with a DOM stand-in, one node per file.
- `contract/test_contract.py`: delivery scenarios between two real nodes, driven either through the service alone
  (`--adapter service`) or through the real page (`--adapter page`).
- `mutants.py`: breaks copies of the page script and of the service logic and checks the tests notice.

## Prerequisites

- Python 3 (standard library only) and Node.js 20 or later (`--experimental-websocket`).
- A built companion binary: `pio run -e linux_companion`, which makes `.pio/build/linux_companion/meshcored-companion`
  (set `MC_BIN` to use another binary). `run.sh` builds it when it is missing or older than its sources.
- For the unit tests of the service's own logic: PlatformIO's `native` environment (see below).

## Running

```
test/web/run.sh              # service + page + contract + contract-service, about 9 minutes
test/web/run.sh --slow       # also: the start-up stress loop (+ a minute or two)
test/web/run.sh --mutants    # also: prove the tests catch deliberate breaks (+6 min)
test/web/run.sh --only page dm      # one suite, tests whose name/file contains "dm"
```

One PASS/FAIL line per test, a SUMMARY per suite, a TOTAL line; exit status is non-zero if
anything failed. `run.sh` builds `linux_companion` first if the binary is missing or older than
its sources. Each suite can also be run alone (`python3 test_service.py [filter]`,
`python3 run_page.py [filter]`, `python3 contract/test_contract.py [filter]`, `python3 mutants.py`).
`WEBTEST_KEEP=1` keeps the nodes' temp dirs, `VERBOSE=1` makes the harness log fetches and frames.

The unit tests of the service's own logic are separate: `pio test -e native -f test_web_outbox -f test_web_arbiter -f test_web_channel -f test_web_incoming -f test_web_chandata`
(`test_web_chandata`: pictures sent as channel datagrams).

Everything runs on 127.0.0.1 ports 8090-8099 (`run.sh` refuses to start if one is taken) from copies of the
fixture in a temp dir under `/tmp/webtest.*` (removed afterwards). Every process started is tracked by PID and
stopped. Nothing touches an installed node, `/var/lib` or `/etc`, and nothing is sent on a real radio: the nodes
talk to the fake hub only. Ports used: 8090 and 8091 (service, plain and with a password), 8092 (page tests),
8093-8094 (service, nodes with a radio), 8099 (service, extra short-lived nodes), 8095-8096 (contract, page adapter), 8097-8098 (contract, service adapter).

## Files

| file | what it covers |
|---|---|
| `run.sh` | the entry point |
| `test_service.py` | **Service, protocol level** (raw HTTP and WebSocket clients). `/` and `/index.html` (byte-equal to the `.inc` string, security headers), 204/404/405; `/api/auth` (+ `why` journal line, sanitised, 160 chars); `/api/status` (radio false/true); `/api/stats` (unchanged round trip of the saved file, line format, POST reset keeps the co-host); `/api/packets` (newest 3000, `all=1` with the rotated file, torn record cut at start-up); `/api/directory` (file, `link=` lookup, 404s, POST when off); `/api/history` (append adds newline, `replace=1`, 256 KiB append limit exact, 16 MiB limit refused from the header, cross-origin 403); slow-reader integrity of a 6 MB history, the packet log and the page; `/api/inbox` (always empty now, POST from an old page accepted); password instance (every API, the page public, `+`/`%`-encoding, wrong key never logs `why`); WebSocket handshake (accept key, 400, origin rules), single session (old one gets close 1001), framing (ping, text ignored, fragments, close echo, unmasked/oversize drop); `DEVICE_QUERY`, `APP_START`, `SYNC_NEXT`; `GET_CONTACTS` (count = frames, end carries newest lastmod, `since`, a second GET_CONTACTS while one runs is held and answered after the first ends); `GET_CHANNEL` (40 slots, Public key, ERR beyond); `ADD_CONTACT`/update/`RESET_PATH`/`REMOVE_CONTACT`/`IMPORT_CONTACT` effects via `GET_CONTACTS`; no-radio send pool (16 SENT then ERR 3); the command arbiter (a session dropped mid contact download, reconnect < 300 ms: strict start-up with no leftover frames; 20 reloads at random points; a start-up sent back to back answered in order; a session dropping with held commands queued; a message arriving mid-stream is filed by the service and the page's SYNC_NEXT mid-stream gets NO_MORE in its turn; messages arriving while a page connects); with the fake hub: a send goes on air and an injected ACK confirms it once; received packets are pushed as 0x88/0xF1, logged and counted; a received message filed by the service with no page open (SNR, hops, path, route learned, a copy not filed again) and as a 0xF2 history line with a page open; the old `web_inbox` imported once at start-up (paths, duplicates, torn end, removed, not twice); a received channel datagram (0x0120) filed as a picture line; a picture sent to a channel (`/api/send` with `dt` 288): input checks and answers, GROUP_DATA on air with the payload the service worked out, filed by the other node, a repeater's copy counted and no resend, across a restart still listened for and our own copy not filed as received. `--slow`: 25 start-ups with the previous session dropped at random points. |
| `run_page.py` + `page/*.js` | **Page logic**: the page's real `<script>` in Node (`lib/harness.js`), one fresh fixture node + fake hub (hears nothing) per file. |
| `page/startup.js` | reaches Connected, status sequence, what it loads, endpoint order, directory, no missing element ids, no uncaught errors |
| `page/addcontact.js` | `acRead`/`acShow`/`acSubmit`: every hint, manual key (name rules, stored with no route), directory key, unique prefix, contact link, tampered links |
| `page/dm.js` | direct messages from the page's side: `submit()` posts `/api/send` (ob, not filed by the page), refused or unreachable hand-over, commands to repeaters still sent by the page, Retry (c and t sent, adoption of a page-era message, refusal), Cancel, which buttons show |
| `page/ack.js` | the lines the node pushes (0xF2): states and their texts, null clears stale fields, late confirmation, lines from another device, lines the history already holds, buffering until the history is read, bad frames, unread/cli/del from pushes |
| `page/node.js` | settings kept on the node (`loadPrefs`, post on change, migration of the browser's old value), page revision reload (at most once a minute), unread from history sequence numbers |
| `page/incoming.js` | what the page does with received messages: nothing but show them. The message handling functions are gone, MSG_WAITING / a path record are ignored (no command sent), a pushed incoming line is shown with hops, path, SNR and not saved by the page, direct / first-hand / hop texts, an unknown sender's prefix conversation, replace by id (no duplicate judgement), channel lines and unread, a route card and PATH_UPDATED, command replies wake their waiter, unread from the history's sequence numbers |
| `page/channel.js` | channel messages from the page's side: `submit()` posts `/api/send` with `ch:<secret>` (not filed by the page, no channel command), two in a row, the node's lines drive 'sent', 'heard N repeaters', 'sent 3 times · no repeater…', refusal; refused hand-over (404, 429) not saved; Retry and adoption of a page-era message; Cancel only while the node still listens; commands to repeaters still sent by the page |
| `page/mcoimgsend.js` | making and sending pictures : the v3 encoder against every upstream fixture and ~460 synthetic drawings (every offered size and palette, odd shapes up to 256x256, all profiles), sizes, canonical form, determinism, refusals, time; Base91 encoding, the `im3:` text, the 0x0120 envelope and the budget, the nonce; drawing state (pen, eraser, fill, clear, undo, size and palette changes), scaling and quantising an upload; the Picture button, Send in a channel (`dt` 288 + envelope hex) and directly (`im3:` text), over budget, refused hand-over, picture lines with their states, Retry (same bytes) and Cancel. Afterwards `run_page.py` reads every encoded body back with the independent reader (`fixture/mcoimg/check_encoded.py`: same pixels, only fixture-proved constructs) and reports it as one more line |
| `page/drop.js` | Drop route in the node bar and the login dialog, labels, refused reset |
| `page/session.js` | takeover banner (no retry), start-up within 300 ms of a session that left mid contact download, a failed start-up reports why and retries |
| `page/map.js` | `firmlyHeard`/`resolveHeard` (only certain nodes placed, reach limit), `resolveRoute` with directory entries, `openRoute` text, `showAdvertRoute` |
| `page/history.js` | the history line format, fav/del/rt records, 300 per conversation, compaction on load |
| `page/mcoimg.js` | MCOimg pictures : the v3 decoder against every upstream fixture (body, text, envelope), the palette tables, Base91, the 0x0120 envelope, v4 raster layers, robustness (truncations, padding, bit flips, random and hostile input), RGBA; channel data lines (dt 288), picture texts in direct/channel, incoming/outgoing messages, placeholders, previews, unread, the antenna tag; text bubbles unchanged |
| `contract/test_contract.py` + `contract/adapters.py` | **Behavioural contract** (see below) |
| `mutants.py` | breaks a copy of the page script 14 ways, and copies of `WebOutbox.cpp`, `WebHistory.cpp`, `WebChannelOutbox.cpp`, `WebIncoming.cpp` and `WebArbiter.cpp` 39 ways (compiled with their unit tests by g++), and checks each is caught |
| `lib/mc.py` | node control, raw HTTP/WebSocket client, frame builders/parsers |
| `lib/fakehub.py` | fake shared-radio hub |
| `lib/harness.js` | runs the page script with a DOM stand-in (`--tests` or `--serve`) |
| `lib/page_helpers.js` | `H.*` helpers for page tests (contacts, command spy, fake message delivery) |
| `fixture/make_fixture.py`, `fixture/node/` | the synthetic node data and the script that writes it (see "Fixture") |
| `fixture/mcoimg/` | MCOimg test data: the upstream v3 fixtures (unchanged), `palettes.json` (from the Dart tables by `extract_palettes.py`), `v4-raster-fixtures.json`, `v3-extra-fixtures.json` and `v3-padding.json` (made by `make_v4_fixtures.py`), and `mcoimg_ref.py`, an independent reference reader that checks them (`python3 -I mcoimg_ref.py`, `python3 -I make_v4_fixtures.py`; it follows the Dart reader also where no fixture reaches); `check_encoded.py` judges what the page's encoder writes (run by `run_page.py` after `page/mcoimgsend.js`) |

## The fake radio hub

`lib/fakehub.py` speaks the `SharedRadio` protocol (`src/helpers/linux/SharedRadio.h`,
`PROTOCOL_VER` 1) on a Unix `SOCK_SEQPACKET` socket per companion: on connect it sends `Params`
(1040 bytes: radio settings plus an airtime table, here 5 + len/8 ms) and `State`; each `T seq packet`
from a companion is logged and answered at once with `D seq 1`, then handed to the hub's routing
policy, which decides who hears it, when, and with which extra path hops (`mc.add_hops`). `inject()`
delivers any packet as heard on air (`R` + rssi/snr; `loopback=True` makes it look like the co-hosted
repeater's own). It works with one companion and with two: the contract scenarios attach nodes A and
B and they exchange real encrypted messages, acks and path returns end to end. No product change was
needed.

## The contract layer

The service does all the delivery: direct messages (phase 2), channel messages and received messages (phase 3).
`--adapter service` (run.sh: suite `contract-service`, on ports 8097/8098, beside the other suites) hands messages over
with `POST /api/send` with no page open at all and reads the history; `--adapter page` (suite `contract`, 8095/8096)
does it through the real page, which only hands over and displays. Both run the same scenarios, in real time (the
service has no time-scale switch). The scenarios only the service adapter can run (`needs='service'`): handed over
and the page gone at once (direct and channel); a restart in the middle of a wait or of a channel listen; an
acknowledgement after the message was given up; a `web_inbox` left by the earlier build. Both run the channel picture
scenario (`needs='picture'`, MCOimg as GROUP_DATA 0x0120: sent once, a relay counted, B files it from A); only the
service adapter also compares the payload the service worked out with the node's real packet.

`contract/test_contract.py` states the delivery behaviours as scenarios between two real nodes:
what A transmits (hub log: packet type, route type, path length, byte equality), what B receives,
A's stored route afterwards, and the normalised delivery record (`delivered`/`failed`/`sent`, late,
route dropped, sends, relays, quiet; incoming text/sender/hops/path). The scenarios talk only to an
adapter (`contract/adapters.py`):

```
start() / stop()               attach / detach the client on node A
send_direct(hex, text) -> conv   send_channel(name, text) -> conv   send_channel_picture(name) -> (conv, data hex)
channel_secret(name) -> 32 hex
set_route_tries(n)             contact_route(hex) -> None | '' | 'tag hex'
outgoing(conv, text) -> dict   incoming(conv) -> [dict]
```

`PageAdapter` implements it by driving the real page (harness `--serve`: select, type, `submit()`); `ServiceAdapter`
posts `/api/send` and reads the history, the route (`GET_CONTACT_BY_KEY`), `/api/outbox` and the channel secret over a
plain WebSocket session. Both are registered in `ADAPTERS`; run `contract/test_contract.py --adapter page|service`.
The route-tries setting is the node's own (`POST /api/prefs`).

## Fixture

`fixture/node/` is the data directory of a node, made up entirely by `fixture/make_fixture.py` from a fixed seed
(`python3 fixture/make_fixture.py [outdir]` rewrites it identically; `lib/mc.py` runs it if the directory is missing).
The files are in the node's own formats:

| file | content |
|---|---|
| `identity/_main.id` | a key pair made by the script, used nowhere else |
| `prefs.json` | node name "Test Base Node" at latitude 0.5, longitude 0.5 (open sea, not a place), radio settings |
| `contacts3`, `bl/` | 109 contacts: 36 repeaters ("Test Repeater 01" ...), 24 chat, 24 room servers, 24 sensors, and the co-hosted repeater "Test Base Repeater"; positions scattered within about 0.5 degrees of the node; the signed adverts in `bl/` |
| `channels2` | the public channel (its well-known key) and two channels with random secrets |
| `web_history.jsonl` | a few invented history lines |
| `web_packets.bin` | about 3,500 packet records over 42 hours (adverts, messages, acknowledgements, traces, packets that cannot be read), in the order and format the node writes |
| `web_stats.txt` | the statistics the node would have counted from that packet log |
| `web_directory.json`, `web_directory_links.txt` | 400 "online map" nodes ("Test Map Node 001" ...) around the node and signed adverts for 80 of them |

The data is shaped for the tests that need it: the radio hears four repeaters (01-04) directly; repeaters 12 and 13
sit next to repeater 01 and share their one-byte tags with other repeaters; repeater 14's advert is in the packet log
twice, by different routes; "Test Map Node 003" is the only map repeater with the tag `aff0`; no two repeaters share
their first two key bytes. The generator checks these properties. `page/map.js`, `page/routefind.js`,
`page/startup.js` and `test_service.py` pin names and counts from it; change the generator and those pins together.

## Known gaps

- The DOM is a stand-in: no layout, CSS or events. Tests call page functions directly and read the
  text the page set; what a user sees is not checked, and some pinned texts depend on that.
- Page timers of 1 s or more run scaled in page tests; the lengths asked for are pinned for direct
  messages and channel sends only (`T.delays`). Login, status, telemetry, trace, discover and
  neighbour waits (`LATE_MS`, `waitLong`) are not covered, nor are those flows at all, nor the route
  builder, near-me, settings, radio box, themes, notifications, `sendBeacon` on page hide.
- Maps (Leaflet from the internet) and the directory download (python helper, internet) are not run.
- Not exercised in the service: packet-file rotation at 4 MB, the 1 MB WebSocket
  back-log disconnect, the 10 s HTTP idle timeout, the 16-connection limit, the directory helper.
- The fake hub has no airtime, channel busy, collisions or co-hosted repeater (so no repeats of A's
  own packets unless a scenario injects them).
- Times shown by the page are matched with patterns, not exact strings (the harness runs with TZ=UTC).
- Fixture-specific pins (names and tags in `map.js` and `routefind.js`, the node name, the 400 directory nodes, more
  than 3000 packet records) must be updated together with `fixture/make_fixture.py`.
