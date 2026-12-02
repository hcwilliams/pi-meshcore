# pi-meshcore: how this fork relates to upstream MeshCore

Where the fork came from, which upstream files it changes and why, what it adds, and what to watch
when moving to a newer upstream. The radio layer is described in [RADIOS.md](RADIOS.md), the
companion web service and page in [WEB.md](WEB.md).

## 1. Provenance

| | |
|---|---|
| Upstream | https://github.com/meshcore-dev/MeshCore, history kept up to `75b04ef0` "Fix USB serial issue on Xiao ESP32-S3 Wio (#1416) (#3726)" (2026-11-14) |
| Linux target | Upstream pull request #2025 "Add native Linux/Ardulinux repeater target" (open, not merged upstream). Its 16 commits, up to `da0e6925` "variants/linux: local CLI console over a PTY (#25)", are merged on top of `75b04ef0`. |
| Fork | The fork's own commits follow that merge. |
| Licence | MIT, as upstream (`license.txt`). `docs/pi-meshcore/mcoimg-reference/` has its own MIT `LICENSE`. |

Useful views:

- `git diff 75b04ef0 HEAD -- <file>`: everything the fork and the PR change in a file;
- `git diff da0e6925 HEAD -- variants/linux src/helpers/radiolib`: what the fork changes in the
  PR's Linux files;
- `git log 75b04ef0..da0e6925`: the PR's commits.

## 2. Upstream files the fork modifies

"Scope" is the set of builds a change can affect (see section 4).

| File | Origin | Scope | Change |
|---|---|---|---|
| `platformio.ini` | PR + fork | Linux; host tests | PR: `[linux_base]`, and `-D MESHCORE_HOST_TEST` and `PtyConsole.cpp` in `[env:native]`. Fork: `-<helpers/wifi/>` in `[linux_base]` (upstream moved `SerialWifiInterface` there); the `src/helpers/linux/*.cpp` sources under test and ArduinoJson in `[env:native]`. |
| `src/Dispatcher.h`, `.cpp` | fork | all | New `Radio::getLastRxSource()` virtual (default `false`); `checkRecv()` records which antenna(s) heard a packet; `obtainNewPacket()` clears `_rx_src`. |
| `src/Packet.h`, `.cpp` | fork | all | Four bytes in `mesh::Packet` (`_rx_src`, `_rx_main_snr`, `_rx_yagi_snr`, `_rx_yagi_rssi`), zeroed by the constructor. |
| `src/helpers/ClientACL.cpp`, `CommonCLI.cpp`, `IdentityStore.h/.cpp`, `RegionMap.cpp` | PR | Linux | `ARDULINUX_PLATFORM` added to the RP2040 file-open / `FILESYSTEM` branches. |
| `src/helpers/TxtDataHelpers.cpp` | PR | Linux | `_ftoa()` uses `sprintf("%" PRId32)` instead of `ltoa()`. |
| `examples/simple_repeater/MyMesh.h` | PR | Linux | Includes `ArduLinuxFS.h`. |
| `examples/simple_repeater/MyMesh.cpp` | PR + fork | Linux | PR: file-open branches, first-run defaults from `meshcored.ini`, `formatFileSystem()` returns `false`. Fork: `allowPacketForward()` can refuse to re-flood the co-hosted companion's packets; `get/set repeat.cohost`. |
| `examples/simple_repeater/main.cpp` | PR + fork | Linux; `console` pointer and `delay(1)` on all targets | PR: CLI on a PTY (`LinuxConsole`), read through a `console` stream pointer that is `&Serial` elsewhere; ArduLinux filesystem; `delay(1)` in `loop()` when not sleeping (not `#if`-guarded). Fork: mesh built on a `SharedRadioHub`, which listens on `radio_share_path` and is told the radio settings each loop; `repeat.cohost` kept in `/cohost_repeat`. |
| `examples/companion_radio/DataStore.cpp` | fork | Linux | Linux file-open branches, `identity_store.begin()`, `formatFileSystem()` returns `false`. |
| `examples/companion_radio/MyMesh.h`, `.cpp` | fork | Linux; web build; all | Linux: quick resend of the node's own packets when no repeater is heard passing them on (`logTx()`, `HopWatch`). Web build: hooks reporting message paths, own transmissions, hop results and advert paths. All targets: `createAdvertByPolicy()` rounds the advertised position for location-policy values 2 (0.01 degree) and 3 (0.1 degree); the `DEVICE_INFO` max-contacts byte is clamped to 255 (the Linux companion uses `MAX_CONTACTS=2000`). |
| `examples/companion_radio/main.cpp` | fork | Linux; web build; flag-gated nRF52 | Linux: `DataStore` on `ArduLinuxFS`, `delay(1)`. Shared-radio client: mirrors the repeater's radio settings into prefs. Web build: `WebCompanionInterface` and the `webNote*()` hooks. With `BOOT_STAGE_TRACE` (nRF52): a boot/loop stage trace with a watchdog; with `FORMAT_FS_ON_BOOT`: a format-and-halt image. Without those flags the markers compile to nothing. |
| `variants/rak4631/platformio.ini`, `target.h` | fork | new envs only | RAK WisMesh Pocket V3 envs (`RAK_WisMesh_Pocket_V3_companion_radio_ble`, `_trace`, `_format_fs`); `SH1106Display.h` when `RAK_WISMESH_POCKET_V3` is defined. |
| `README.md` | fork | none | Fork section above the upstream README. |
| `CNAME`, `.github/` | fork | none | Removed: upstream's docs domain, funding file and CI workflows. |

No other upstream file is modified. The mesh core (`src/Mesh.*`), the KISS modem firmware
(`examples/kiss_modem/`) and the companion protocol are unchanged.

## 3. Files the fork adds

From PR #2025, unchanged by the fork: `boards/linux.json`, `src/helpers/LinuxConsole.h`,
`src/helpers/PtyConsole.*`, `test/test_console/`, `variants/linux/99-meshcore.rules`.

From PR #2025, changed by the fork:

| Path | Fork change |
|---|---|
| `src/helpers/radiolib/LinuxSX1262.h` | `init_custom()`: bring up a second SX1262 from explicit settings (the companion's directional-antenna radio). |
| `src/helpers/radiolib/LinuxSX1262Wrapper.h` | `recvRaw()` override that prints an `RXDIAG` line per reception, only with `-D LINUX_RADIO_DIAG`. |
| `variants/linux/LinuxBoard.h/.cpp` | Keys `lora_enable_pins`, `radio_share_path`, `radio_modem*`, `web_*`, `directory_*`, `observer_url`, `yagi_*`. The companion reads `/etc/meshcored/companion.ini` and opens no SPI or GPIO unless `yagi_spidev` is set; in modem mode the repeater opens neither and sets `realHardware` itself. `reboot()` exits with status 3 (the units restart on failure only); `sleep()` yields 10-50 ms instead of blocking. `directory_url` and `observer_url` default to `off`. |
| `variants/linux/target.h/.cpp` | Repeater `radio_driver` is a `LinuxRadioSwitch` (SPI or USB modem); companion's is a `DualRadio` over a `SharedRadioClient` plus the optional second SX1262. |
| `variants/linux/platformio.ini` | Adds `linux_companion`. |
| `variants/linux/meshcored.ini*` | A commented `radio_share_path` line. |
| `variants/linux/meshcored.service` | Comment line only (install path). |
| `variants/linux/README.md` | "Companion node", "Yagi radio" and "USB modem radio" sections. |

Fork only:

| Path | What it is |
|---|---|
| `src/helpers/linux/SharedRadio.*` | `SharedRadioHub` (repeater) and `SharedRadioClient` (companion): one radio for two processes over a Unix `SOCK_SEQPACKET` socket. |
| `src/helpers/linux/KissModemRadio.*` | `mesh::Radio` driving a MeshCore KISS modem (`examples/kiss_modem`) on USB serial. |
| `src/helpers/linux/DualRadio.*` | Shared radio plus an optional second radio: receive on both with de-duplication and per-antenna figures, transmit on either. |
| `variants/linux/LinuxRadioSwitch.h` | Forwards the repeater's radio calls to the SPI wrapper or `KissModemRadio`, chosen by `radio_modem`. |
| `src/helpers/linux/Web*.{h,cpp}` | HTTP/WebSocket server (`WebCompanionInterface`), command ordering (`WebArbiter`), direct and channel outboxes (`WebOutbox`, `WebChannelOutbox`), received-message filing (`WebIncoming`) and history (`WebHistory`). See [WEB.md](WEB.md). |
| `src/helpers/linux/companion_page.inc` | The web page, embedded in the binary, including the MCOimg decoder and drawing dialog. |
| `variants/linux/companion.ini`, `meshcored-companion.service` | Companion config template and systemd unit. |
| `variants/linux/meshcored.ini.rak6421-slot1`, `-slot2` | Templates for the RAK6421 Pi HAT with a RAK13300 in IO slot 1 or 2. |
| `test/test_shared_radio/`, `test_kiss_radio/`, `test_dual_radio/` | Host tests for the radio classes (fake radios, real Unix sockets, a pseudo-terminal as the modem). |
| `test/test_web_*/` | Host tests for the web service classes. |
| `test/web/` | Page, service and contract tests for the web companion; see [test/web/README.md](../../test/web/README.md). |
| `docs/pi-meshcore/` | This document, RADIOS.md, WEB.md, `mcoimg-viewing.md`, `mcoimg-sending.md`, and `mcoimg-reference/` (MCOimg format specs and reference Dart codec, read as data, not built). |

## 4. What reaches non-Linux targets

Linux code is fenced by `ARDULINUX_PLATFORM` (every Linux env), `LINUX_SHARED_RADIO_CLIENT` and
`ENABLE_WEB_INTERFACE` (`linux_companion`), and `MESHCORE_HOST_TEST` (`[env:native]`). The radio
classes in `src/helpers/linux/` are also wrapped in `#if` on those symbols. The MCU environments'
source filter (`arduino_base`) does not include `src/helpers/linux/` or `variants/linux/`.

Compiled into every target:

- `Radio::getLastRxSource()` and the four `_rx_*` bytes per packet. An ordinary radio returns
  `false`, so routing is unchanged; the cost is one virtual call per received packet.
- Companion `createAdvertByPolicy()`: policy values 2 and 3 now advertise a rounded position
  (upstream treats any non-zero value as the exact position); 0 and 1 behave as before.
- Companion `DEVICE_INFO` clamp: no effect while `MAX_CONTACTS` is at most 510.
- Repeater `loop()`: `delay(1)` when not sleeping, and the CLI read through `console` (= `Serial`), from PR #2025.

## 5. Building and testing

Linux builds need `pkg-config` and `libgpiod-dev` (`variants/linux/README.md`, "Build"):

```sh
FIRMWARE_VERSION=dev pio run -e linux_repeater -e linux_companion
pio test -e native                        # host unit tests (googletest)
```

Install both binaries from the same build: the shared-radio socket checks a protocol version.
Diagnostic prints (`RXDIAG`, `RX2`, `NOISE`) are compiled only with `-D LINUX_RADIO_DIAG`.
Install, configuration keys and systemd units are covered in `variants/linux/README.md`.

## 6. Moving to a newer upstream

Merge the newer upstream into the fork (and, if PR #2025 has been updated or merged upstream, take
its version of the PR files first), then build `linux_repeater`, `linux_companion` and at least one
MCU companion and repeater env, and run `pio test -e native` and the `test/web/` suites.

Likely textual conflicts:

- `examples/companion_radio/MyMesh.cpp/.h` (changed often upstream): `logRxRaw()`,
  `onDiscoveredContact()`, `queueMessage()`, `onChannelMessageRecv()`, `onChannelDataRecv()`, the
  constructor, `handleCmdFrame()`, `loop()`, `advert()`.
- `examples/companion_radio/main.cpp`: the `BOOT_TRACE` markers are spread through `setup()` and
  `loop()`; they are diagnostic only and can be dropped.
- `examples/simple_repeater/main.cpp` and `MyMesh.cpp`: `the_mesh` construction, the CLI loop,
  `allowPacketForward()`, `begin()`, `handleCommand()`.
- `platformio.ini` (`[linux_base]`, `[env:native]`), `variants/rak4631/platformio.ini` (envs
  appended at the end).
- The `#elif defined(RP2040_PLATFORM) || defined(ARDULINUX_PLATFORM)` lines, if upstream changes
  those platform chains.

Breaks without a textual conflict:

- **Radio interface drift.** `LinuxSX1262Wrapper`, `LinuxRadioSwitch`, `SharedRadioHub`,
  `SharedRadioClient`, `DualRadio` and `KissModemRadio` implement `mesh::Radio` by hand (and the
  repeater calls `RadioLibWrapper` methods on `radio_driver`). A new pure virtual breaks the build;
  a new virtual with a default silently does nothing on Linux. Compare with `CustomSX1262Wrapper`.
- **KISS modem protocol** (`docs/kiss_modem_protocol.md`): modem firmware and daemon must change
  together.
- **Companion protocol.** The web service and page speak it directly; `WebArbiter` assumes the node
  answers at most one command per loop pass and writes all its replies in that pass.
- **Location policy.** If upstream gives `advert_loc_policy` values 2 or 3 a meaning,
  `createAdvertByPolicy()` conflicts in behaviour, not in text.
