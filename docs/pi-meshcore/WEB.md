# The companion web service and page

`meshcored-companion` (env `linux_companion` in `variants/linux/platformio.ini`) is the upstream companion firmware
(`examples/companion_radio`) built for Linux. It uses the radio of the repeater daemon on the same machine
(`LINUX_SHARED_RADIO_CLIENT`) and adds one companion interface, `WebCompanionInterface`: a small HTTP and WebSocket
server that serves a single-file web page and is itself a client of the node.

Related: [FORK.md](FORK.md) (the fork, file by file), [RADIOS.md](RADIOS.md) (the Linux target and its radios),
[`docs/companion_protocol.md`](../companion_protocol.md). Constants are quoted from the code; if they differ, the
code is right.

## 1. Overview

The node, not the browser, owns the outbox, the retries, the inbox and the history. The service talks to the
firmware in the upstream companion protocol, as a phone app would, and keeps the results on disk. A browser tab is
only a view: it can close, reopen or be opened on another device, and every device sees the same state.

```
 browser tab --HTTP /api/*---------------------------+
     '------WebSocket /ws (companion frames, as BLE)-+
                                                     v
          WebCompanionInterface (one loop, no threads)
   WebOutbox | WebChannelOutbox | WebIncoming | WebHistory --> web_history.jsonl
   (direct)  | (channel)        | (inbox)     | (sole writer)
        '-------------+---------------'   + the page's own commands
                      v
          WebArbiter: one command at a time
                      v
   companion MyMesh (upstream + small Linux additions) --> shared radio
```

**A direct message.** The page posts `{"id","c":"c:<key>","t"}` to `/api/send` and is answered once it is queued.
The service writes a history line (`"st":"sending"`), also pushed to an open page as frame `0xF2`, and sends
`CMD_SEND_TXT_MSG`. The node's `RESP_CODE_SENT` gives the ack code, flood or route, and a timeout estimate (line
`"sent"`). `SEND_CONFIRMED`, or an ACK in any received packet, makes it `"ok"` with the round trip. If the wait ends
first it is tried again along the stored route; after the configured number of silent tries the route is removed
(`CMD_RESET_PATH`) and it is flooded twice; then `"fail"`. Every step is a history line, page open or not.

**A channel message.** The page posts `{"id","c":"ch:<secret>","t"}`. Once the node's name is known, the service
computes the exact encrypted payload the node will produce and sends `CMD_SEND_CHANNEL_TXT_MSG`; when the node accepts
it the line says `"chsent"`. For 15 s every flood group-text packet with at least one hop is compared with that
payload byte for byte; each distinct last hop that matches is a repeater heard passing it on (`rep`). If none is
heard the same frame is sent again, up to three sendings, and the message ends `quiet`.

**Experimental.** Pictures drawn in this page (section 8) have not been confirmed to display in other apps, and the
drawing dialog has been tested only under Node with a stub DOM.

## 2. Configuration and files

INI keys (example `variants/linux/companion.ini`; defaults from `variants/linux/LinuxBoard.h`):

| key | default | meaning |
|---|---|---|
| `web_bind`, `web_port` | `0.0.0.0`, `8080` | IPv4 listen address (`127.0.0.1` behind a reverse proxy) and port |
| `web_password` | empty | if set, required as `?key=` on `/ws` and every `/api/*` request |
| `web_route_tries` | `4` | direct-message route tries, 0, 3, 4 or 5 (else 4); the page's Settings override it |
| `directory_url` | `off` | public node list fetched once a day (`off`/`none`: never) |
| `directory_km`, `directory_center` | `700`, empty | keep directory nodes this close to the node, or to `lat,lon` |
| `observer_url` | `off` | up to four analyzer base URLs asked which observers heard this node's packets |

With the defaults the daemon makes no outside connection; the example INI carries commented-out addresses. Section
9.2 says what is sent when the lookups are on.

Files live in the daemon's data directory (the VFS mount point, `setDataDir` in `main.cpp`), next to the node's
own. Without it nothing is kept and the storing POSTs answer `503`.

| file | content |
|---|---|
| `web_history.jsonl` | conversations, one JSON object per line, append-only (6.2) |
| `web_outbox.json`, `web_chan_outbox.json` | messages in flight, `{"v":1,"items":[...]}` |
| `web_prefs.json` | `route_tries` once set in the page; `yagi_mode` while on |
| `web_stats.txt`, `web_packets.bin` (+ `.old`, `.old2`..`.old31`) | statistics and the packet log (6.3) |
| `web_advert_routes.txt` | per node (up to 4000), the path of its latest advert |
| `web_directory.json`, `web_directory_links.txt`, `web_observers.json` | lookup results (only when enabled) |
| `web_inbox` | an earlier build's spool: imported into the history once, then deleted |

Outbox, prefs, stats and advert-route files are replaced atomically (temp file, `fsync`, `rename`); the history and
packet log are appended to.

## 3. API reference

When a password is set every `/api/*` request needs `?key=` (`401 bad key`). State-changing POSTs and the `/ws`
upgrade are refused `403 cross-origin` when an `Origin` header is present and its host differs from `Host`. A
request with a body is refused `401` before the body is read unless it is a POST with the right key. Any other
method, or a POST to a path not listed as POST, gets `405`; an unknown GET path `404`. Responses are
`Connection: close`, `no-store`, `nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`.

| request | response |
|---|---|
| `GET /`, `/index.html` | the page (no key needed); `/favicon.ico`: `204` |
| `GET /api/auth[?key=&why=]` | `{"required":bool,"ok":bool}`, `200` or `401`; with a right key `why` (why the page's session failed) is logged, cut to 160 printable characters |
| `GET /ws?rev=N&key=` | WebSocket upgrade; `400` not WebSocket, `403`, `401`. A wrong `rev` is only logged. |
| `GET /api/status` | `{"radio":bool,"rev":N,"yagi_configured","yagi_ok","yagi_mode","yagi_active"[,"yagi_error"]}` (Yagi: [RADIOS.md](RADIOS.md)) |
| `POST /api/send` | direct `{"id":"<12 hex>","c":"c:<64 hex>","t":".."}`, channel `{"id","c":"ch:<32 hex>","t"}`, picture `{"id","c":"ch:..","dt":288,"data":"<hex>"}`. `200 {"ok":true,"s":N}` (first history line), `200 {"ok":true,"dup":true}`, `400 bad message`, `404 unknown channel`, `429 outbox full` |
| `POST /api/retry` | as send; `c` and `t` (or `dt`, `data`) adopt a message the service no longer holds. Also `404 unknown message`, `409` (only a failed message can be retried) |
| `POST /api/cancel` | `{"id"}`: `200`, `404`, `409` (already finished) |
| `GET /api/outbox` | diagnostics: `{"items":[{id,cid,st,attempt,flood,on_route,floods,purged,ack,due_in_ms}],"ring":[..],"channels":[{id,cid,st,sends,relays,due_in_ms,payload}]}` |
| `GET /api/history` | the whole history file, header `X-History-Seq: N` |
| `POST /api/history` | page lines, at most 256 KiB: `{"ok":true,"skipped":N,"s":N}` |
| `POST /api/history?replace=1&base=N` | compaction, at most 16 MiB; `409 history changed` unless `base` is current |
| `GET`/`POST /api/prefs` | `{"route_tries":N,"set":bool}`; POST `{"route_tries":N}` (0, 3, 4 or 5) and/or `{"yagi_mode":bool}` |
| `GET /api/packets[?all=1&files=N]` | newest 3000 log records from memory; with `all=1`, 2 (default) to 32 files from disk, oldest first |
| `GET`/`POST /api/stats` | statistics text; POST resets |
| `GET /api/advroutes[?node=<key>]` | `{"routes":{"<key>":[time,path_len,"path hex"]}}` |
| `GET /api/directory[?link=<key>]` | directory, or `{"ts":0,"off":bool,"busy":bool,"nodes":[]}`; `link`: one node's signed advert or `404` |
| `POST /api/directory` | fetch now: `off`, `started` or `500 failed` |
| `GET /api/heard`, `/api/observers` | observer feedback (starts a lookup if due, 9.2); the observer list |
| `GET`/`POST /api/inbox` | legacy: empty, no-op |

`/api/send`, `/api/retry`, `/api/cancel` and `/api/prefs` bodies are at most 4096 bytes. Hex is lower case. `ch:`
selects the channel outbox. `/api/send` answers `429` once both outboxes together hold 50 active messages. Progress
reaches the page as history lines, not as replies.

**WebSocket.** One binary message is one companion frame, as over BLE. The page sends what a phone app would; its
start-up is `DEVICE_QUERY`, `APP_START` (app name `meshcore-web`), channels, contacts. Frames must be masked; text and
pong frames are ignored; a 64-bit length, a message over 4096 bytes, or 1 MiB unread by the browser closes the
connection; a message reaches the node only if at most 176 bytes. A page's `SYNC_NEXT_MESSAGE` is answered
`NO_MORE_MESSAGES` without reaching the node: received messages belong to the service.

| push | meaning |
|---|---|
| `0xF1` | `LOG_RX_DATA` of a packet handed over by the co-hosted repeater, not heard on air |
| `0xF2` | one history line as appended |
| `0xF3` | quick-resend outcome (10): passed/given up, sendings, payload type, first byte of the target's key |
| `0xF4` | an advert arrived: key, time, path length, path |
| `0xF5` | `LOG_RX_DATA` heard by the Yagi radio, with both radios' figures |

`0xF0` and `0xF6` mark the per-message side record inside the service and never reach the page. The service also
pushes `0x81` (`PATH_UPDATED`) when it changes a contact's route.

## 4. WebArbiter: two clients, one link

The protocol has no request ids. `WebArbiter` relies on the node reading at most one command per loop pass and
writing its replies in that pass: frames written between handing out a command and the interface's next `loop()`
are its replies. The exception, the contact stream after `GET_CONTACTS`, belongs to whoever asked; `APP_START` and
`GET_CONTACTS` (and what is queued behind them) wait while a stream runs. Page and service queues (32 and 64) are
served alternately; a page command older than 30 s is dropped; a stream silent for 120 s is ended. A new WebSocket
closes the old one (code 1001) and drops its queue. `WebNodeCache` sees each completed page command, so the
service's copy of name, channels and contacts follows the page's changes.

## 5. Outboxes

### 5.1 Direct: WebOutbox

Text 1 to 150 bytes, no NUL; 50 active at most. States `QUEUED`/`SENDING` (history `"sending"`), `SENT`, `OK`,
`FAIL`.

- One try starts per pass; at most 4 messages (`MAX_LIVE`) are live, the rest wait in order.
- The node's expected-ack table holds 8 codes (upstream `EXPECTED_ACK_TABLE_SIZE`). The outbox mirrors it,
  including codes from the page's own sends, and holds back a try that would push out a waiting message's code.
- Wait: the node's estimate + 1 s; a flood at least 20 s; at most 10 min.
- Route tries N (read at each try): along a stored route, after N silent tries the next first sends
  `CMD_RESET_PATH` (`purged`; the page gets `PATH_UPDATED`), then at most 2 floods. N = 0: 3 route tries, no flood.
  No stored route: up to 3 floods. At most 16 tries. Default N = 4 (tests `RouteTriesFourThenResetThenTwoFloods`,
  `RouteTriesThreeFiveAndZero`, `NoStoredRouteMeansThreeFloods`).
- An error reply fails it: "Contact is not known to the node" or "The node refused the message".
- Confirmation by `SEND_CONFIRMED`, or an ACK (type 3) or multipart ACK (type 10) in any received packet, also from
  the co-hosted repeater. All codes a message was given stay matched to it: a confirmation of an earlier try, or
  after failing, gives `"ok"` with `late: 1`. Finished codes stay matchable 10 min, newest 60.
- Cancel: `err: "Cancelled"`. Retry: a failed message restarts at attempt 0 with a new timestamp, at the back.

`web_outbox.json` is saved at most once a second. Waits use the monotonic clock; on load a remaining wait is
clamped to between zero and its length, a `QUEUED`/`SENDING` message is sent again, a finished one kept for its late
window. At start-up the history's verdicts win, and a service message the history leaves in flight that no outbox
holds is closed: `"sent"` becomes `"unknown"`, `"sending"` becomes `"fail"` ("Not sent: the node restarted").

### 5.2 Channel: WebChannelOutbox

`expectedPayload()` reproduces `BaseChatMesh::sendGroupMessage` / `Mesh::createGroupDatagram`: first byte of
SHA-256 of the 16-byte secret, then `encryptThenMAC` (secret zero-padded to 32) of "timestamp (4, LE), 0,
`name: text`", name cut to 31 bytes and `name: text` to 160. The same frame sent again gives the same packet.
`expectedDataPayload()` does this for a datagram ("type LE, length, data"; no timestamp).

| constant | value |
|---|---|
| `LISTEN_MS` | 15000 after each accepted sending |
| `MAX_SENDS` | 3 |
| `MAX_WATCHES` | 8 messages sending or listening; the rest wait |
| `MAX_ACTIVE`, `MAX_TEXT` | 50, 150 |
| `FAIL_KEEP_MS` | 600000: a failed message can be retried by id |

- A text waits until the node's name is known (`APP_START`, kept current when the page renames the node).
- Only flood packets of type 5 (text) or 6 (data) with at least one hop, not from the co-hosted repeater, are
  compared; a match adds the last path entry to `relays` once per repeater and writes a line.
- At the end of a listening period with no repeater heard and fewer than 3 sendings, the frame is resent; otherwise
  the message is over (`"chsent"`, `quiet: 1` if nobody was heard).
- Only a refused first sending fails it. A slot cleared before the first sending: "That channel is not on the
  node"; later, it ends quietly. Channels are found by secret, so a moved channel is followed. Cancel before the first
  sending fails it; after, it stops the resends.
- A picture (`dt` 288 = `0x0120`, at most 165 bytes) must be an MCO Advanced envelope of an MCOimg v3 body (name
  length as shortest-form LEB128, at most 5 bytes; valid UTF-8 name; `0x13`; at least 4 body bytes). It is sent
  with upstream `CMD_SEND_CHANNEL_DATA` (62) as a flood and watched as type 6. `WebIncoming` is told, so the copy
  heard back is not filed as received.

On load: listening resumes with what is left of the 15 s; queued or sending is sent again; failed is kept for the
rest of 10 min; done is dropped.

## 6. Received messages, history, logs

### 6.1 WebIncoming

`WebNodeCache` first reads `DEVICE_QUERY` (version 3), `APP_START`, every channel slot and the contacts (a failed
step retried after 5 s; restart after 180 s). Then `CMD_SYNC_NEXT_MESSAGE` runs on `MSG_WAITING`, after each message,
and every 30 s. `linux_companion` sets `OFFLINE_QUEUE_SIZE=256` (upstream 16).

- Frame codes 7, 8, 16, 17, 27 are filed. Contacts: conversation `c:<key>`, or `c:<12 hex>` for an unknown sender
  (plus a contact refresh, at most once a minute); room posts name the author; `txt_type` 1 gets `cli: 1`.
  Channels: `ch:<secret>`, split at the first `": "` into `from` and `t`; an unknown slot is dropped and logged.
  Datagrams: type `0x0120` only, as hex, `from` from the envelope ("Unknown" if none), `ts` the receipt time.
- Text is decoded like `TextDecoder` (BOM dropped, invalid sequences U+FFFD).
- Path and receiving antenna come from a side record `main.cpp` attaches when `MyMesh` queues the frame.
- Duplicates: same (timestamp, sender, text) in a conversation (last 300, rebuilt from the history at start-up);
  for datagrams, the same data in the same channel within 300 s.
- Route learning: a plain text from a known contact that arrived by flood, when the node has no route to it, stores
  the reversed path (zero hops if first-hand) with `CMD_ADD_UPDATE_CONTACT` and files a card (`d: "s"`). The
  outbox's route removal undoes a bad one.
- `dropCohostHop()`: on `PATH_UPDATED`, a route starting with the co-hosted repeater is stored without that hop.

### 6.2 The history file

Only the service writes `web_history.jsonl`: its own lines, and the page's via `POST /api/history`. Each line gets
`"s"`, one higher than the last, as first member. A page line is refused if it has `"s"`, if its message has
`"ob"`, or if its id is a service message's. A later line with the same id updates the earlier one
(`Object.assign` in the page). The page compacts the file when it has more than twice the lines it keeps plus 500;
the result starts with `{"s":N,"c":"","seq":1}`. Lines pushed while the page reads the history are held, and those up
to `X-History-Seq` skipped.

Lines: message `{"s":N,"c":"<conv>","m":{..}}`; `{"c":..,"del":1}` forgets a conversation; `fav`, `mute`, `grp`;
`{"c":..,"rt":{"k":..}}` (a login, trace or discovery result); `{"c":"v:route","sr":{..}}` (a saved route).

| field of `m` | meaning |
|---|---|
| `id`, `d`, `t`, `ts` | 12 hex; `o` sent, `i` received, `s` card; text (empty for a datagram); Unix seconds |
| `ob` | 1: owned and delivered by the service |
| `st` | direct `sending sent ok fail unknown`; channel and page-sent commands `sending chsent fail` |
| `attempt flood onRoute floods purged ack trip late err` | direct, sent. Fields that do not apply are `null`, clearing stale values. |
| `sends rep quiet` | channel, sent |
| `dt data` | picture: 288 and hex |
| `snr hops path ps from cli` | received (`snr` null for codes 7, 8; `hops` null for a direct-routed message) |
| `rx ysnr yrssi` | heard by the Yagi only (`y`) or both (`b`) |
| `title rows` | card |

The browser keeps only unread counts, a "seen up to" number and view preferences in `localStorage`.

### 6.3 Packet log and statistics

Every `LOG_RX_DATA` is logged, page or not: time (4 bytes, host order), flags (bit 0 co-hosted, bit 1 Yagi, bit 2
both radios), SNR x4, RSSI, length, packet, and with bit 2 the Yagi's SNR x4 and RSSI. The newest 3000 stay in
memory; the file is appended every 10 s or at 64 KiB, rotated at 4 MiB with 31 old files kept; a torn record is cut
at start-up. Statistics count on-air and co-hosted packets, per payload and route type, per hour for 14 days, and per
transmitter heard (last repeater of a flood, or the sender; up to 2000); format at `statsText()`, saved every 5 min.

## 7. The page

`src/helpers/linux/companion_page.inc`: one HTML file (about 400 KB) in a C++ raw string, no build step. Its only
external resources are Leaflet 1.9.4 and leaflet.heat 0.2.0 from `unpkg.com` (with SRI hashes) and tiles from
`tile.openstreetmap.org`, fetched by the browser on first use of a map (Map view, heat map, packet-log, route and
contact maps). Without them the maps say so and the rest works.

- Tabs Channels, Contacts, Mesh; conversations can be pinned, muted and grouped (stored as history lines).
- Conversations show delivery state, Retry, Cancel and a received message's route. Repeaters and sensors get a node
  bar (login, status, telemetry, drop route, trace, test); commands to them are sent by the page over the WebSocket
  (`sendCli`). Texts and pictures to people, rooms and channels go to `/api/send` (`handOver`).
- Views: Map, Packet log, Route builder, In direct range, Metrics.
- Settings include location sharing (never, about 10 km, about 1 km: rounding added in this fork's
  `MyMesh::createAdvertByPolicy()`), route tries, and the radio settings shared with the co-hosted repeater.
- `PAGE_REV` (page) and `WEB_PAGE_REV` (service), both 20, change together; the page polls `/api/status` every 5 s
  and reloads on a mismatch, at most once a minute.
- Close code 1001 shows "This node is now open in another window or device." with "Use it here"; other closes
  reconnect after 400 ms, then every 2 s.
- Lines the page writes (pins, saved routes, commands) are queued, retried every 5 s on failure, and sent with
  `sendBeacon` on `pagehide`. The page carries its own SHA-256: `crypto.subtle` needs a secure context.

## 8. MCOimg pictures

MCOimg is the pixel-picture format of MCO Advanced, also sent by MeshCore One. Its reference documents and Dart
palette tables are copied unchanged in [`mcoimg-reference/`](mcoimg-reference/) under the MIT licence, copyright
zjs81 ([LICENSE](mcoimg-reference/LICENSE)). This implementation:

- [mcoimg-viewing.md](mcoimg-viewing.md): the service files `0x0120` datagrams as hex; the page decodes v3 fully
  and v4 raster layers only, with a plain-English placeholder for the rest.
- [mcoimg-sending.md](mcoimg-sending.md): the v3 encoder and the drawing dialog (8 to 64 pixels square; palettes
  `mono`, `master4`, `master8`, `master16`; an image file reduced in the browser, nothing uploaded).

In a channel a picture is data type `0x0120`, envelope "name length, name, `0x13`, v3 body", at most 165 bytes,
watched and resent like a text (5.2). To a person or room it is the text `im3:` + Base91, at most 150 characters,
through the direct outbox. The dialog decodes its own output and offers Send only if it matches the drawing.
Display in other apps is unconfirmed (section 1).

## 9. Security and privacy

Intended for a trusted LAN.

### 9.1 Access

- Plain HTTP. Password, messages and channel secrets cross the network in clear; the example INI and
  `WebCompanionInterface.h` suggest a TLS reverse proxy with `web_bind = 127.0.0.1`.
- The password is in the query string of every API and WebSocket URL (visible to anything logging URLs) and in the
  browser's `localStorage` (`mcweb:key`); repeater login passwords too, if "Remember it in this browser" is ticked.
- `web_password` empty means no authentication; `main.cpp` warns at start-up. The example INI sets a placeholder
  password that must be changed.
- No rate limit on password attempts (the comparison does not exit early).
- The Origin check (`Origin` host equals `Host`) stops another site in the same browser from posting or opening the
  WebSocket. `Host` is not checked against a list (no DNS-rebinding defence; a password is one); GETs are not
  Origin-checked, and send no CORS headers.
- Anyone with the password reads the history, the channel secrets (conversation ids `ch:<secret>`; also in
  `/api/outbox`) and the packet log. On disk these are plain files under the directory's permissions.

### 9.2 Outside connections

The browser fetches the map library from unpkg and tiles from OpenStreetMap whenever it draws a map. The daemon
connects out only for these lookups, each in a `python3 -I` helper at `nice 10` with inherited descriptors closed,
with `User-Agent: meshcore-web-companion`:

- `directory_url`: one GET of that URL when the saved list is over 24 h old (checked every minute; after a failure,
  again in 1 h), or on `POST /api/directory`. Filtering by distance is done locally. Nothing about the node is sent
  beyond the request itself.
- `observer_url`: every packet this node transmits is remembered (newest 40) by its 8-byte analyzer hash (truncated
  SHA-256 of payload type and payload; a trace has one per hop count). A lookup starts only on `GET /api/heard`. The
  page requests it every 4 s after a login, trace, discovery, route-builder or in-range test opens an observer box,
  while that box was touched in the last 45 s or has packets under about 3 min old. A lookup covers packets from the
  last 180 s, each re-asked at most every 5 s (first 40 s) or 15 s, at most 8 non-trace packets and 120 hashes, and
  includes every kind of packet sent (adverts, channel and direct messages, acks, requests), not only the one
  watched. Each analyzer gets `GET /api/packets?limit=1` (also at most once a minute with nothing to ask),
  `GET /api/packets/<hash>` per hash, `?type=9&limit=30` for traces, and for requests and logins `?type=8&limit=25`,
  `?type=1&limit=25` and the matching replies' hashes. The analyzers learn which address asks about which packets,
  and when.
- Places (with `observer_url`, started by `/api/heard` at most once an hour; exits at once if `web_observers.json` is
  under 3 days old and from the same analyzers): `GET /api/observers` from each analyzer, then one Nominatim reverse
  lookup per observer with a published position, rounded to 0.01 degree, 1.1 s apart, at most 120 per run, reusing
  earlier answers. This node's position is not sent.

## 10. Known limits

- One page session at a time. IPv4 only. No keep-alive; at most 16 connections; idle HTTP closed after 10 s.
- Direct text 150 bytes; channel data 165 bytes; 50 active messages in both outboxes; 4 live direct messages; 8
  channel watches; the node's 8 expected-ack slots.
- A channel message counts as passed on when a repeater is heard relaying it; there is no end-to-end confirmation,
  and one relayed out of this radio's earshot shows `quiet`.
- Two different messages with the same text from the same sender in the same second are filed once.
- The history grows until a page compacts it. Large reads and all file I/O are synchronous in the single loop.

Firmware changes the service relies on are in `git diff HEAD -- examples/companion_radio` (summary in
[FORK.md](FORK.md)). One affects timing: `MyMesh` (Linux only) watches each packet it sends for its first repeater
(4 airtimes + 800 ms routed, 7 airtimes + 1000 ms for a zero-hop flood it started) and, if none is overheard and the
target has not answered, resends the identical packet, up to 5 or 4 sendings, 6 watches; the outcome is `0xF3`.

## 11. Differences from upstream

Checked in the upstream tree at `HEAD`:

- `git grep -i -e websocket -e "HTTP/1.1" HEAD -- src examples` finds nothing; the only upstream path containing
  "web" is the ESP32 OTA page `arch/esp32/AsyncElegantOTA/src/elegantWebpage.h`. Upstream has no web interface.
- Upstream `examples/companion_radio/MyMesh.cpp` sends each `CMD_SEND_TXT_MSG` once, with the attempt number the
  app gives; it does no retries or flood fallback and keeps no history. Received messages wait in a RAM queue of 16
  (`OFFLINE_QUEUE_SIZE`); when full, the oldest channel message is dropped, or with none queued the new message.

This fork adds: retries, route removal and floods on the node (5.1); a repeater-heard signal and resend for
channel messages (5.2); filing of received messages with no client connected, and route learning (6.1); one
on-disk history shared by all devices (6.2); a packet log and statistics (6.3); two clients on one companion link
(4).

## 12. Tests

The service logic has no sockets or clocks (`Port`, `WebNodePort`), so it builds in the `native` env with
GoogleTest:

```sh
pio test -e native -f test_web_outbox     # 54 WebOutbox, 7 WebHistory
pio test -e native -f test_web_channel    # 35 WebChannelOutbox
pio test -e native -f test_web_chandata   # 22, pictures as channel datagrams
pio test -e native -f test_web_incoming   # 64, node cache, filing, duplicates, routes, datagrams
pio test -e native -f test_web_arbiter    # 27 WebArbiter
```

The native AES is a mock, so the channel unit tests use a stand-in for the encrypted payload. The page tests (the
page's script under Node with a stub DOM), service tests, contract tests against a fake radio hub and mutation
checks are in `test/web/`: see [`test/web/README.md`](../../test/web/README.md).
