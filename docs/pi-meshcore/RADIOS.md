# Linux platform and radio layer

How pi-meshcore runs MeshCore as two Linux daemons and how they reach their radios: the Linux
target, the SX1262-over-SPI driver, a USB KISS modem as the radio, one radio shared by two daemons,
and an optional second radio in the companion.

Related: [FORK.md](FORK.md) (origin and file-by-file changes), [WEB.md](WEB.md) (the companion's
web service), `variants/linux/README.md` (installation, SPI, udev, systemd, operation). Paths are
relative to the repository root.

## Overview

```
          LoRa (omni antenna)                              LoRa (directional antenna, optional)
                 |                                                      |
   SX1262 on SPI/GPIO  or  USB KISS modem                               |
   (LinuxSX1262Wrapper)    (KissModemRadio)                             |
                 |  LinuxRadioSwitch (radio_modem set or not)            |
                 v                                                      |
 meshcored   SharedRadioHub <-- Dispatcher / simple_repeater            |
 (repeater)      |                                                      |
                 | Unix SOCK_SEQPACKET socket (radio_share_path)        |
                 | hub -> client: 'P' params, 'R' rx (+loopback flag),  |
                 |                'S' state, 'D' tx done                |
                 | client -> hub: 'T' tx                                |
                 v                                                      v
 meshcored-  SharedRadioClient --main--> DualRadio <--yagi-- LinuxSX1262Wrapper
 companion                                  |                (yagi_* keys)
                                            v  one copy per transmission, with source
                              Dispatcher / companion_radio      and both radios' SNR/RSSI
                                            |
                                            v
                              web service (HTTP + WebSocket /ws, see WEB.md)

 meshcored also carries its text CLI on a PTY (console_path) for meshcore-cli.
```

`meshcored` is the `simple_repeater` firmware built for Linux (`linux_repeater`).
`meshcored-companion` is the `companion_radio` firmware built for Linux (`linux_companion`),
reached through a web service instead of BLE or USB serial. The repeater owns the radio hardware:
either an SX1262 on the Pi's SPI bus or a USB board running the upstream `examples/kiss_modem`
firmware. Its mesh talks to the radio through a `SharedRadioHub`, which, when `radio_share_path` is
set, serves the same radio to the companion over a Unix socket. Every packet the radio receives
goes to both nodes, every packet either node sends goes on air once, and each node is handed the
other's transmissions as if heard on air, so the repeater can repeat the companion like any
neighbour. The companion can add a second SX1262 of its own on a directional antenna;
`DualRadio` merges the two receive paths into one delivery per transmission and records which
antenna heard it. Radio settings (frequency, bandwidth, SF, CR, power) are set only on the
repeater; the companion and its second radio follow them.

## Origin of each part

The basic Linux target comes from upstream pull request #2025 (branch `pr-2025-linux` here),
which is not in the upstream base this fork builds on. That PR provides `boards/linux.json`,
`variants/linux/` (board, config loader, target, repeater build, systemd unit, udev rules, INI
templates), `src/helpers/radiolib/LinuxSX1262.h` and `LinuxSX1262Wrapper.h`, the PTY console
(`src/helpers/PtyConsole.*`, `src/helpers/LinuxConsole.h`, `test/test_console`), the
`ARDULINUX_PLATFORM` branches in the repeater and in the storage helpers, and
`-D MESHCORE_HOST_TEST` with `PtyConsole.cpp` in the `[env:native]` test environment.

This fork adds, on top of that PR:

| Part | Files |
|---|---|
| Companion build for Linux | `linux_companion` env, `ARDULINUX_PLATFORM` branches in `examples/companion_radio`, `companion.ini`, `meshcored-companion.service` |
| USB KISS modem host driver | `src/helpers/linux/KissModemRadio.*`, `variants/linux/LinuxRadioSwitch.h`, `radio_modem*` keys |
| Shared radio | `src/helpers/linux/SharedRadio.*`, hub wiring and `repeat.cohost` in `examples/simple_repeater` |
| Second radio and receive diversity | `src/helpers/linux/DualRadio.*`, `LinuxSX1262::init_custom()`, `yagi_*` keys, `Radio::getLastRxSource()`, `Packet::_rx_*` |
| Board changes | `MESHCORED_CONFIG`, `lora_enable_pins`, RAK6421 templates, `reboot()` exit code, `sleep()` behaviour, `realHardware` in modem mode |
| Optional diagnostics | `-D LINUX_RADIO_DIAG` prints (see Diagnostics) |
| Host tests | `test/test_shared_radio`, `test_dual_radio`, `test_kiss_radio` |

Checked with `git grep`: neither upstream `HEAD` nor `pr-2025-linux` contains `KissModemRadio`,
`SharedRadio`, `DualRadio`, `getLastRxSource`, `_rx_src`, `cohost`, `MESHCORED_CONFIG`,
`lora_enable_pins` or `SOCK_SEQPACKET`; upstream `HEAD` contains no `ARDULINUX`; the PR's README
states it has no `linux_companion` target. Upstream has the modem firmware
(`examples/kiss_modem`) and its protocol document, but no MeshCore radio class that drives it.

## 1. Linux target

**Platform.** `[linux_base]` uses the external ArduLinux platform (v0.2.3, board `linux`), which
supplies `main()`: it mounts a directory as the Arduino filesystem (`--fsdir`, default
`$XDG_DATA_HOME/<app name>/default`) and loops `loop()`, sleeping 100 ms after each call unless
the global `realHardware` is true (set when a GPIO line is bound). The companion build uses the app
name `meshcored-companion`, so the two daemons' default data directories (and identities) differ;
the units pass `--fsdir /var/lib/meshcore` and `/var/lib/meshcore-companion`.

**`LinuxBoard`** (`variants/linux/LinuxBoard.*`):

- Config file `/etc/meshcored/meshcored.ini` (repeater) or `/etc/meshcored/companion.ini`
  (companion); the environment variable `MESHCORED_CONFIG` overrides either.
- Repeater `begin()`: in modem mode it opens no SPI or GPIO and sets `realHardware` itself, since
  the 100 ms loop sleep would exceed the modem's 50 ms channel poll; otherwise it claims the LoRa
  lines (exiting if any claim fails) and drives `lora_enable_pins` HIGH.
- Companion `begin()`: sets `realHardware` without binding pins; its `loop()` ends with `delay(1)`.
- `reboot()` calls `exit(3)`. The units use `Restart=on-failure`, so a non-zero exit is restarted.
  `powerOff()` calls `exit(0)`, which leaves the service stopped.
- `sleep(secs)` sleeps 50 ms (10 ms when asked for 0) whatever is asked, so the repeater's power-saving
  branch (`board.sleep(30)`) cannot stall the daemon.

From the PR: the repeater's INI node and radio values are first-run defaults, overwritten by saved
prefs; its CLI runs on a pseudo-terminal (mode 0600) for `meshcore-cli -r -s <path>` while stdout
stays the log. Both units run as user `meshcore`; `/run/meshcored` (mode 0700) holds the console and
the radio socket, so the companion runs as the same user. The udev rules cover `spidev*` and
`gpiochip*` only; modem mode needs tty access (group `dialout`).

## 2. SX1262 on SPI (`src/helpers/radiolib/LinuxSX1262*.h`)

From the PR: a RadioLib `SX1262` brought up from `board.config` (retrying with TCXO 0.0 V if the
chip rejects the configured voltage). The fork adds `init_custom()`, the same bring-up from explicit
arguments for the companion's second radio, and the optional `RXDIAG` print.

## 3. USB KISS modem (`src/helpers/linux/KissModemRadio.*`)

Setting `radio_modem` makes the repeater's `radio_driver` (`LinuxRadioSwitch`) forward every call
to a `KissModemRadio` instead of the SPI wrapper; SPI and LoRa GPIOs are then never opened. The
modem runs the upstream `examples/kiss_modem` firmware unchanged (for a RAK3401, the upstream
`RAK_3401_kiss_modem` environment), driven per `docs/kiss_modem_protocol.md`, non-blocking from
`loop()`.

- **No transmission on the modem's defaults.** The link is ready only after the mesh has supplied
  radio parameters and power, the modem has acknowledged each with OK, and it has answered the
  signal-report request (older firmware's UnknownCmd is accepted). Unacknowledged configuration is
  resent after 3 s, at most 3 attempts, then the device is reopened. Until ready, `isReceiving()`
  is true, so the Dispatcher holds its packets.
- **Recovery.** Open uses `flock(LOCK_EX | LOCK_NB)` (a second process is refused) and retries with
  backoff 0.5 s doubling to 5 s. Hang-up, read/write errors, more than 8 KB of unsent output, or 5 s
  without any byte from the modem disconnect. Every 5 s the modem's radio settings and power are
  read back and re-applied if they differ (for example after a modem reset).
- **Channel state.** `IsChannelBusy` is polled every 50 ms. On connect the modem's CSMA is set to
  transmit as soon as the channel is clear (TXDELAY 0, persistence 255, slot 10 ms, full duplex
  off), since the Dispatcher already backs off on a busy channel.
- **Receive.** A data frame waits up to 100 ms for its `RxMeta` frame (SNR x4, RSSI); queue of 16.
- **Transmit.** One data frame, then wait for `TxDone`; deadline
  `1.5 x airtime(len) + 1.5 x airtime(255) + 1000 ms`. After a send ends without `TxDone` the modem
  may still hold the packet, so further sends are refused and the channel reported busy until
  `TxDone` arrives or the deadline passes.
- **Power.** Every value sent is clamped to `[-9, radio_modem_max_power]` (default 16) and each
  clamp is logged. The code's stated reason: the modem board's amplifier adds about 8 dB to the
  SX1262 setting.
- Identity keys and the RNG seed come from `/dev/urandom` in modem mode.

## 4. One radio, two daemons (`src/helpers/linux/SharedRadio.*`)

**Why the repeater owns the radio.** The repeater runs whether or not a companion does; with
`radio_share_path` empty the hub is a pass-through and `meshcored` is a plain repeater. The
companion can start, stop or restart without touching the hardware, and the radio's settings stay
under the repeater's CLI and prefs (the client's `setParams()` / `setTxPower()` do nothing).

**Socket.** `AF_UNIX`, `SOCK_SEQPACKET`, non-blocking, created mode 0660, backlog 1. One client; a
new connection replaces the current one. Messages are C structs sent as-is; `Params` carries
`PROTOCOL_VER` (1) and a client receiving a `Params` of the wrong size or version disconnects.

| Type | Direction | Content |
|---|---|---|
| `'P'` | hub to client | version, radio settings, host airtime estimate per length 0..255; on connect, on change, every 10 s |
| `'R'` | hub to client | packet with SNR, RSSI and a `loopback` byte |
| `'S'` | hub to client | busy flag and noise floor; on change and at least every 1 s (radio sampled every 25 ms) |
| `'D'` | hub to client | sequence number and ok flag for a client send |
| `'T'` | client to hub | sequence number and packet |

The repeater reports its prefs to the hub (`setReportedParams()`) before every `the_mesh.loop()`;
the companion mirrors the hub's settings into its in-memory prefs (not saved).

**How loopback makes each daemon hear the other.** A radio does not receive its own
transmissions, so:

- Host to client: when the repeater's send finishes and the radio reported it complete, the hub
  sends the packet to the client as `'R'` with `loopback = 1`. A send the Dispatcher abandoned on
  timeout is not passed on (test `ClientDoesNotHearAHostSendThatTimedOut`).
- Client to host: when a client send completes, the hub queues the packet (up to 8) and returns it
  from its next `recvRaw()` to the repeater's mesh.
- Loopback packets carry SNR 12.0 and RSSI -30.0.

The repeater therefore handles the companion's packets as received from a neighbour and repeats
its floods. `set repeat.cohost off` (persisted in `/cohost_repeat`; default on) stops that: the hub
keeps FNV-1a fingerprints of the type and payload of the last 16 packets handed over from the
client, and `allowPacketForward()` refuses a flood packet matching one younger than 30 s. Type and
payload do not change as a packet is relayed, so later copies still match.

**Transmit serialisation.** The hub queues up to 4 client packets (overflow is answered with a
failed `'D'`). A client packet starts only while the host is not sending; if the channel is busy it
waits up to 4 s (the Dispatcher's own CAD limit) and is then sent anyway. Its deadline is
`1.5 x airtime + 50 ms`. While it is on air the hub reports busy to the host's Dispatcher, refuses
host sends, returns no received packets and skips AGC resets. The client reports busy while the
hub says busy (host or client transmitting, or channel activity) and while disconnected.

**Failure handling.** Either daemon may start first; the client reconnects every 2 s. A hub message
that would block is dropped; a socket error drops the client and its queued packets.

## 5. Second radio in the companion (`src/helpers/linux/DualRadio.*`)

`DualRadio` is the companion's `radio_driver`: "main" is the `SharedRadioClient`, "yagi" an
optional SX1262 configured by `yagi_spidev` and the other `yagi_*` keys. With `yagi_spidev` empty the
companion opens no SPI or GPIO and `DualRadio` passes main through unchanged. If bring-up fails, the
reason is reported and the companion runs on main alone. Hardware-specific behaviour comes in
through `DualRadio::Hooks`, which lets the tests drive it with fake radios and a fake clock.

**Pairing two receptions of one packet.** Each `recvRaw()` reads both radios (Yagi first) into a
16-slot pool and returns at most one packet. Copies are matched by an FNV-1a fingerprint of the
whole raw packet and its length.

- A packet heard by one radio is held for the other's copy: 400 ms if the Yagi heard it first,
  60 ms if main did. The header records the measurement behind this: main's copy, which passes
  through the repeater daemon and the socket, followed the Yagi's by 1 to 329 ms (median 53). A
  matching copy merges the two and releases the packet at once as BOTH; otherwise it is released
  single-radio when the hold ends.
- A copy from the other radio arriving within 3 s after a single-radio release is dropped.
- At most 8 packets are held at once (a ninth releases the oldest early). A packet does not
  overtake an earlier, still-held packet first heard by the same radio.
- Packets the co-hosted repeater sent (main, loopback) are never held; the Yagi's on-air copy of
  them is dropped, whether it came first or within 5 s after. A copy of the companion's own Yagi transmission that the repeater's
  radio heard and passed back on main is dropped once, within 20 s.

Duplicates are removed here rather than left to the mesh's seen table because
`Dispatcher::checkRecv()` logs, counts and adds airtime for each packet before
`Mesh::onRecvPacket()` checks the table, and some packets (early direct-route ACKs, traces) are
acted on before that check.

**Reported figures.** For a BOTH packet the mesh gets the SNR/RSSI of the radio with the higher SNR
(main on a tie); otherwise those of the one radio. The only core changes for this layer carry the
rest: a virtual `mesh::Radio::getLastRxSource()` (default `return false`, overridden only by
`DualRadio`) from which `Dispatcher::checkRecv()` fills four `Packet::_rx_*` fields: source (0 main,
1 Yagi, 2 both), main SNR x4, Yagi SNR x4 and RSSI. The companion passes these with each message
and packet-log record, so the record describes the packet that carried it (see WEB.md).

**Choosing the transmit antenna.** The web page sets "Yagi mode". `startSendRaw()` reads it once
per send: the packet goes through the Yagi only if the mode is on and the Yagi is ready, meaning
attached and holding the hub's current settings (checked against the hub report at that moment);
otherwise through main. A send in progress is never moved, and a refused Yagi start is not retried
on main. While the Yagi transmits it is not read and its AGC is not reset.

**Yagi settings.** Its frequency, bandwidth, SF and CR are never set locally: the hub's reported
values are applied when first known and on every change, never during a Yagi transmission; a
refusal is retried after 5 s and keeps the Yagi out of transmit. When the hub report goes away the
Yagi is not used for transmit. Its power is fixed by `yagi_tx_power`.

**Channel busy.** True if either radio is receiving; main's busy also covers repeater transmissions
and hub absence.

## 6. Configuration keys

Defaults are the initialisers in `variants/linux/LinuxBoard.h`. `key = value` (the `=` is optional);
`#` and `;` end the value anywhere on the line; surrounding quotes are stripped; unknown keys are
ignored. Keys marked PR exist in PR #2025.

| Key | Default | Daemon | Effect |
|---|---|---|---|
| `spidev`, `lora_gpiochip` (PR) | `/dev/spidev0.0`, `gpiochip0` | repeater | SPI device and GPIO chip |
| `lora_irq_pin`, `lora_reset_pin`, `lora_nss_pin`, `lora_busy_pin`, `lora_rxen_pin`, `lora_txen_pin` (PR) | not connected | repeater | radio lines; leave NSS unset when the SPI driver owns chip select |
| `lora_enable_pins` | none | repeater | up to 4 lines driven HIGH 100 ms before the radio is probed |
| `lora_tcxo`, `current_limit`, `dio2_as_rf_switch`, `rx_boosted_gain` (PR) | 1.8, 140, 0, 1 | repeater | SX1262 setup |
| `lora_freq`, `lora_bw`, `lora_sf`, `lora_cr`, `lora_tx_power` (PR) | build macros (CR 5 if unset), 22 | both | repeater: first-run radio prefs; companion: the Yagi's settings until the hub reports |
| `advert_name`, `admin_password`, `lat`, `lon` (PR) | `Linux Repeater`, `password`, 0, 0 | repeater | first-run node prefs |
| `console_path` (PR) | empty (per-user default) | repeater | PTY symlink |
| `radio_modem` | empty | repeater | serial device of a KISS modem; when set, SPI and LoRa GPIOs are not used |
| `radio_modem_baud` | 115200 | repeater | termios speed (nominal for USB CDC) |
| `radio_modem_max_power` | 16 | repeater | upper bound for every power value sent to the modem |
| `radio_share_path` | repeater: empty (off); companion: `/run/meshcored/radio` | both | shared-radio socket |
| `yagi_spidev` | empty | companion | enables the second radio |
| `yagi_gpiochip`; `yagi_*_pin`, `yagi_enable_pins` | `lora_gpiochip`; not connected | companion | as the `lora_` equivalents; BUSY and IRQ required |
| `yagi_tcxo`, `yagi_dio2_as_rf_switch`, `yagi_rx_boost` | 1.8, 0, 1 | companion | SX1262 setup |
| `yagi_tx_power` | 22 | companion | dBm, clamped to -9..22 |
| `web_bind`, `web_port`, `web_password`, `web_route_tries`, `directory_url`, `directory_km`, `directory_center`, `observer_url` | see WEB.md; `directory_url` and `observer_url` default to `off` | companion | web service |

Templates: `meshcored.ini` (generic),
`.waveshare`, `.pow-sx1262` (from the PR), `.rak6421-slot1` and `.rak6421-slot2` (RAK6421 Pi HAT
with a RAK13300), and `companion.ini`.

## 7. Diagnostics

Compiled only with `-D LINUX_RADIO_DIAG`, which no shipped environment sets: `RXDIAG` (each SX1262
reception including CRC failures, with SNR, RSSI and frequency error), `RX2` (each `DualRadio`
reception and delivery) and `NOISE` (both noise floors every 30 s); the last two only with a Yagi
radio attached. `linux_repeater` is built with `MESH_DEBUG=1`.

## 8. Tests

Host tests (GoogleTest) in `[env:native]`; the fork adds `SharedRadio.cpp`, `DualRadio.cpp`,
`KissModemRadio.cpp` and the web helpers to its sources.

```sh
pio test -e native -f test_shared_radio -f test_dual_radio -f test_kiss_radio -f test_console
```

| Directory | Tests | Covers |
|---|---|---|
| `test/test_shared_radio` | 11 | real sockets: fan-out, loopback both ways (none for a timed-out host send), `cameFromClient()`, transmit waits, hub absence |
| `test/test_dual_radio` | 44 | fake radios and clock: pairing and hold times, figures, late copies, echo and own-repeater drops, order, overflow, antenna choice, Yagi settings |
| `test/test_kiss_radio` | 28 | a PTY as the modem: handshake, RxMeta, TxDone/TxBusy, power clamp, unplug and silence recovery, settings re-apply |
| `test/test_console` (PR) | 18 | `PtyConsole` |

## 9. Known limits

- The companion's Dispatcher times a send out at 1.5 x airtime from its start; the hub may hold a
  client packet up to 4 s for a clear channel, so the companion can log as failed a packet the hub
  then transmits (the late `'D'` is ignored). In modem mode the repeater's own Dispatcher has the
  same 1.5 x airtime limit while the modem may still transmit later; such a send is logged as
  failed and not looped back to the companion.
- Each daemon keeps its own duty-cycle budget, so together they can use more airtime than one node.
- One client per hub.
- The socket protocol sends raw structs: both daemons must come from the same build on the same
  machine (`PROTOCOL_VER` only catches a mismatched `Params`).
- Nothing coordinates the Yagi's transmissions with the shared radio's beyond each side's busy
  check.
- GPIO lines claimed before a failed Yagi bring-up are not released. SPI devices have no exclusive
  lock, so `spidev` and `yagi_spidev` must name different devices.
- `formatFileSystem()` returns false on Linux; the CLI `erase` cannot wipe storage.
- No BLE or USB-serial companion interface on Linux; the companion is reached through its web
  service.
