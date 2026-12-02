# MeshCore Linux Variant

Native Linux support for MeshCore, targeting Raspberry Pi (Zero, 3, 4, 5) and similar SBCs with an SX1262 LoRa radio attached over SPI. Uses [ArduLinux, Arduino API for Linux](https://github.com/l5yth/ardulinux) to run the same firmware codebase on Linux without modification to the core library.

## Hardware

- Raspberry Pi (any model with SPI)
- SX1262-based LoRa module wired to the Pi's SPI bus (e.g. Waveshare SX1262 HAT, PoW SX1262 HAT, RAK6421 WisBlock Pi HAT with a RAK13300; see the `meshcored.ini.*` templates)
- or, instead, a board running the MeshCore KISS modem firmware on a USB port (`radio_modem`; see [RADIOS.md](../../docs/pi-meshcore/RADIOS.md))
- SPI, IRQ, RESET, and optionally BUSY/RXEN/TXEN GPIO pins

## Build

**Dependencies** (install on the build machine and on the Pi):

```sh
# Arch Linux
sudo pacman -S pkgconf libgpiod i2c-tools bluez-libs libuv

# Debian/Raspberry Pi OS
sudo apt install pkg-config libgpiod-dev libi2c-dev libbluetooth-dev libuv1-dev
```

The ArduLinux platform always links `bluetooth`, `uv`, `pthread`, and
`stdc++fs`; `gpiod`/`i2c` are added automatically when libgpiod is detected via
`pkg-config`. If `pkg-config` is missing (e.g. on DietPi, which does not ship
it in the base image), libgpiod goes undetected and the build falls back to
simulated GPIO/I2C — the resulting `meshcored` will refuse to start with a
`FATAL: meshcored was built without libgpiod support` message pointing back at
the missing dep. Missing `bluez-libs`/`libbluetooth-dev` shows up at link time
as `cannot find -lbluetooth`.

You also need **PlatformIO Core** (`pio`) to build:

```sh
# Arch Linux
sudo pacman -S platformio-core   # or: pipx install platformio

# Debian/Raspberry Pi OS
pipx install platformio          # or: pip install --user platformio
```

**Build with `build.sh`** (recommended, embeds version and commit hash):

```sh
FIRMWARE_VERSION=dev ./build.sh build-firmware linux_repeater
# binary: .pio/build/linux_repeater/meshcored
```

Alternatively, build directly with PlatformIO (no version metadata):

```sh
FIRMWARE_VERSION=dev pio run -e linux_repeater
```

## Setup

### 1. Install the binary

```sh
sudo install -m 755 .pio/build/linux_repeater/meshcored /usr/bin/meshcored
```

### 2. Create the config file

Two ready-made templates are provided in `variants/linux/`:

| Template | Hardware |
|----------|----------|
| `meshcored.ini.pow-sx1262` | RPi Zero 2W + PoW SX1262 HAT |
| `meshcored.ini.waveshare` | RPi 3/4/5 + Waveshare SX1262 LoRa HAT |
| `meshcored.ini.rak6421-slot1` | RPi + RAK6421 WisBlock Pi HAT, RAK13300 in IO slot 1 |
| `meshcored.ini.rak6421-slot2` | RPi + RAK6421 WisBlock Pi HAT, RAK13300 in IO slot 2 |

```sh
# Pick the template that matches your hardware (install -D creates /etc/meshcored):
sudo install -D -m 644 variants/linux/meshcored.ini.waveshare /etc/meshcored/meshcored.ini
sudo nano /etc/meshcored/meshcored.ini
```

The config file has two roles:

- **Hardware config** (always read on every startup): SPI device, GPIO pin numbers, LoRa radio parameters.
- **First-run node defaults**: `advert_name`, `admin_password`, `lat`, `lon`. On the first boot these are saved to the node's persisted prefs (`prefs.json`; an older `com_prefs` is still read). After that, use the console CLI to change them (`set name`, `set password`, etc.; see [§5](#5-reconfiguring-after-first-run)), the INI values are no longer consulted for these fields.

Key settings:

| Key | Default | Notes |
|-----|---------|-------|
| `spidev` | `/dev/spidev0.0` | SPI device node |
| `lora_gpiochip` | `gpiochip0` | Name of the `/dev/gpiochip*` device (or kernel label). `gpiochip0` is correct for Pi 3/4/Zero 2W; Pi 5 may need `gpiochip4` or `pinctrl-rp1` depending on kernel |
| `lora_irq_pin` | (none) | GPIO line number for IRQ |
| `lora_reset_pin` | (none) | GPIO line number for RESET |
| `lora_nss_pin` | (none) | GPIO line number for NSS/CS (if not handled by the SPI driver) |
| `lora_busy_pin` | (none) | GPIO line number for BUSY |
| `lora_rxen_pin` | (none) | GPIO line number for RX enable (RF switch); omit if unused |
| `lora_txen_pin` | (none) | GPIO line number for TX enable (RF switch); omit if unused |
| `lora_enable_pins` | (none) | Comma-separated GPIO line numbers (max 4) driven HIGH before radio init, e.g. module power enables. **Required for the RAK6421 Pi HAT** (`12,13` for slot 1, `26,23` for slot 2) |
| `lora_freq` | `869.618` | Frequency in MHz |
| `lora_bw` | `62.5` | Bandwidth in kHz |
| `lora_sf` | `8` | Spreading factor |
| `lora_cr` | `8` | Coding rate |
| `lora_tcxo` | `1.8` | TCXO voltage (V); set to `0.0` if your module has no TCXO |
| `lora_tx_power` | `22` | TX power in dBm |
| `current_limit` | `140` | Radio over-current protection limit in mA |
| `dio2_as_rf_switch` | `0` | `1` = use DIO2 to drive the TX/RX RF switch. **Required for the Waveshare Core1262** (without it the radio inits but TX/RX are dead); depends on module wiring |
| `rx_boosted_gain` | `1` | `1` enables the SX126x RX boosted-gain mode; `0` disables |
| `advert_name` | `"Linux Repeater"` | Node name, first-run default only |
| `admin_password` | `"password"` | Admin password, **change this**, first-run default only |
| `lat` / `lon` | `0.0` | GPS coordinates for advertisement, first-run default only |

### 3. Enable SPI and GPIO access

First make sure the SPI interface is actually enabled, the radio needs a
`/dev/spidev*` node. Check with `ls /dev/spidev*`; if there is none:

```sh
# Raspberry Pi OS
sudo raspi-config          # Interface Options → SPI → Enable, then reboot

# Arch Linux ARM (no raspi-config): enable the SPI device-tree overlay
echo 'dtparam=spi=on' | sudo tee -a /boot/config.txt   # then reboot
```

> The boot config path varies by image, it is `/boot/config.txt` on most
> Raspberry Pi images but `/boot/firmware/config.txt` on some. After rebooting,
> confirm `/dev/spidev0.0` exists.
>
> **Arch Linux kernel caveat:** `dtparam=spi=on` is only honored by the Raspberry
> Pi `linux-rpi` (vendor) kernel. The mainline `linux-aarch64` kernel boots via
> U-Boot, which loads its own device tree and ignores `config.txt` overlays, so
> `/dev/spidev*` never appears regardless of `config.txt`. If SPI is missing after
> enabling it and rebooting, switch to the vendor kernel
> (`sudo pacman -S linux-rpi`, remove `linux-aarch64`) and reboot.

Then grant non-root access to the SPI and GPIO devices using the provided udev
rules, which place `/dev/spidev*` and `/dev/gpiochip*` in a `meshcore` group.
Create the group, add yourself to it, and install the rules:

```sh
sudo groupadd -f -r meshcore
sudo usermod -aG meshcore "$USER"     # log out/in afterwards for this to take effect
sudo install -m 644 variants/linux/99-meshcore.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Confirm the device nodes are now group-owned by `meshcore`:

```sh
ls -l /dev/gpiochip* /dev/spidev*    # → crw-rw---- root meshcore
```

Your current login session won't pick up the new group until you log out and
back in. To use it immediately in one shell, prefix the command with
`sg meshcore -c '…'`. (On Raspberry Pi OS you can instead use the built-in
`spi`/`gpio` groups: `sudo usermod -aG spi,gpio $USER`.)

### 4. Run

`meshcored` takes a small set of options, parsed by the ArduLinux core:

| Flag | Description |
|------|-------------|
| `-d`, `--fsdir=DIR` | Directory to use as the VFS root, where all data is persisted. Default: `~/.local/share/meshcored/default` |
| `-e`, `--erase` | Recursively wipe the VFS root, then start. This is a **full reset**: it also removes the node identity, so the node comes back with a new Repeater ID (see step 5). Never put this in the systemd unit. |
| `--usage`, `-?` / `--help` | Short usage / full option list |
| `-V`, `--version` | Print the firmware version |

**Directly** (for testing). With the udev rules in place you can run as your own
user, no `sudo`. Data is persisted under the VFS root, which defaults to the XDG
data dir; pass `--fsdir` to choose another location:

```sh
meshcored                              # VFS root: ~/.local/share/meshcored/default
meshcored --fsdir /var/lib/meshcore    # explicit location
# before re-logging in (group not yet active in this shell):
sg meshcore -c 'meshcored --fsdir /var/lib/meshcore'
```

**As a systemd service** (recommended for production). The unit runs as the
`meshcore` user and passes `--fsdir /var/lib/meshcore`:

```sh
sudo install -m 644 variants/linux/meshcored.service /etc/systemd/system/
sudo install -m 644 variants/linux/99-meshcore.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo useradd -r -g meshcore -s /sbin/nologin meshcore   # -g: reuse the existing meshcore group (its udev rules grant device access)
sudo chmod 640 /etc/meshcored/meshcored.ini
sudo chown root:meshcore /etc/meshcored/meshcored.ini
sudo systemctl daemon-reload
sudo systemctl enable --now meshcored
sudo journalctl -u meshcored -f
```

> The unit's `StateDirectory=meshcore` makes systemd create `/var/lib/meshcore`
> owned by `meshcore:meshcore` before startup, so you don't need to pre-create it.
> If you smoke-tested by running directly first, clear any stale state so the
> service first-boots with the INI defaults: `sudo rm -rf /var/lib/meshcore/*`

> For the local CLI console under systemd, uncomment
> `console_path = /run/meshcored/console` in `/etc/meshcored/meshcored.ini`
> (the unit's `RuntimeDirectory` provides `/run/meshcored`). See
> [§5](#5-reconfiguring-after-first-run).

### 5. Reconfiguring after first run

`meshcored` exposes a local CLI at the path set by `console_path` in
`meshcored.ini`, kept separate from the logs (which go to stdout / journald).
Under the systemd unit, uncomment `console_path = /run/meshcored/console` — the
unit's `RuntimeDirectory` creates that directory, owned by the `meshcore` user.

Connect with [`meshcore-cli`](https://github.com/fdlamotte/meshcore-cli):

```sh
sudo meshcore-cli -r -s /run/meshcored/console
```

```
set name <name>
set password <password>
set lat <lat>
set lon <lon>
set freq 910.525
set sf 7
```

> **Logs are separate from the console.** Debug logs (`MESH_DEBUG`, on in this
> experimental build) go to stdout → journald, *not* to the console, so it shows
> only your commands and their replies. Those commands/replies are also copied to
> the log, so `journalctl -u meshcored -f` still records what was run.

> **Security:** connecting to the console grants the privileged, *unauthenticated*
> local CLI — it can change the radio, read the private key (`get prv.key`), erase
> state, etc. The console is owner-only (mode `0600`), so keep the daemon's user
> (`root`/`meshcore`) trusted. When `console_path` is unset (e.g. running
> `meshcored` **directly**, not under systemd) it defaults to
> `$XDG_RUNTIME_DIR/meshcore/console` (else `/tmp/meshcore-<uid>/console`).

Logs stream to journald (`sudo journalctl -u meshcored -f`); the daemon
line-buffers stdout itself, so no `stdbuf` wrapper is needed.

There are two levels of reset:

**Prefs only**, keeps the node identity (same Repeater ID). Delete the saved prefs so the INI first-run defaults are re-applied on the next boot:

```sh
sudo rm -f /var/lib/meshcore/prefs.json /var/lib/meshcore/com_prefs
sudo systemctl restart meshcored
```

**Full reset**, also discards the identity, so the node returns with a **new** Repeater ID. This wipes the whole VFS root. The built-in `-e`/`--erase` flag does exactly that before starting, but for the managed service just clear the directory while it is stopped (keep `--erase` out of the unit, see the note below):

```sh
sudo systemctl stop meshcored
sudo rm -rf /var/lib/meshcore/*
sudo systemctl start meshcored
```

> When running **directly** (not under systemd), `meshcored --fsdir /var/lib/meshcore --erase` is the equivalent one-shot full reset. Do **not** add `--erase` to the service unit: systemd re-runs `ExecStart` on every restart, so it would wipe the filesystem and regenerate the identity each time. (The firmware's own `reboot()` strips `--erase` to avoid self-wiping, but that protection does not extend to a systemd restart.)

> **Note:** LoRa radio parameters (`lora_freq`, `lora_bw`, `lora_sf`, `lora_cr`, `lora_tx_power`) are also first-run defaults. After first boot they are saved in `prefs.json` and the INI values are no longer read for those fields. To apply a changed radio parameter on a running node, use the console CLI (`set freq`, `set sf`, etc.; see [§5](#5-reconfiguring-after-first-run)) or reset prefs as above.

## Companion node

A companion (chat) node can run on the same machine and the same radio as the
repeater, with a web page as its interface. It is a second process,
`meshcored-companion`, with its own identity, contacts and channels.

```
 browser --HTTP/WebSocket--> meshcored-companion --unix socket--> meshcored --SPI--> radio
```

`meshcored` keeps sole ownership of the radio and shares it over a local socket:

- every packet the radio receives goes to both nodes;
- a packet either node sends goes on air once, and is also handed to the other
  node as if heard on air, so the repeater repeats the companion like any other
  neighbour;
- transmissions are serialised, so the two never talk over each other.

Radio settings stay with the repeater. The companion shows them but cannot
change them.

### Build and install

```sh
FIRMWARE_VERSION=dev pio run -e linux_repeater -e linux_companion
sudo install -m 755 .pio/build/linux_repeater/meshcored /usr/bin/meshcored
sudo install -m 755 .pio/build/linux_companion/meshcored-companion /usr/bin/meshcored-companion
sudo install -m 640 -g meshcore variants/linux/companion.ini /etc/meshcored/companion.ini
sudo install -m 644 variants/linux/meshcored-companion.service /etc/systemd/system/
```

Both binaries must come from the same build: they check a protocol version on
the socket and refuse to pair otherwise.

### Configure

1. In `/etc/meshcored/meshcored.ini`, turn sharing on:
   `radio_share_path = /run/meshcored/radio`
2. In `/etc/meshcored/companion.ini`, set `web_password` (and `web_port` /
   `web_bind` if the defaults do not suit).
3. Start both:

```sh
sudo systemctl daemon-reload
sudo systemctl restart meshcored
sudo systemctl enable --now meshcored-companion
```

Open `http://<pi address>:8080/`. Set the node's name under Settings, then press
Advertise so other nodes learn about it.

The companion keeps its data in `/var/lib/meshcore-companion` (run directly,
without `--fsdir`: `~/.local/share/meshcored-companion/default`). The two daemons
can start in either order and the companion reconnects if `meshcored` restarts.

### Things to know

- **Password and transport.** Whoever can open the page controls the node. The
  page is plain HTTP, so the password and messages cross the LAN unencrypted;
  do not expose the port to the internet. For TLS, set `web_bind = 127.0.0.1`
  and put a reverse proxy in front.
- **One browser at a time.** Opening the page somewhere else takes the session
  over; the old window says so and offers to take it back.
- **The companion does the messaging, not the browser.** The history is kept
  on the Pi (`web_history.jsonl` in the data directory), so every device sees
  the same conversations. Messages you send are handed to the companion, which
  sends them, waits for the confirmation, tries again (along the stored route,
  then by flood) and sends a channel message again if no repeater is heard
  passing it on; received messages are fetched from the node, filed in the
  history, checked for duplicates and used to learn a route back to the sender,
  whether or not a page is open. Only unread counts and notifications stay in
  the browser. Needs a data directory (the default).
- The page is described in [WEB.md](../../docs/pi-meshcore/WEB.md). The WebSocket at `/ws` carries the standard companion protocol (one binary
  message per frame), so other clients can use it.
- **Shared airtime.** Each node keeps its own duty-cycle budget, so together
  they can use more airtime than a single node would.
- `MESHCORED_CONFIG=/path/to.ini` overrides the config file for either daemon.

### Yagi radio (optional second radio for the companion)

The companion can have a radio of its own, on a directional antenna, next to the
shared one. The intended layout: `meshcored` uses a USB radio on an omni antenna
and keeps sharing it as above; the SX1262 on the Pi HAT belongs to the companion
alone and feeds a Yagi on a rotator.

- **Listening:** on both radios, whenever the Yagi radio is up. A packet heard on
  both is handed to the node once (the second copy within 3 s is dropped, so the
  packet log, the statistics and the airtime count it once and nothing is
  acknowledged twice). To say exactly which antenna heard what, a packet that
  one radio heard is held for the other radio's copy: up to 400 ms when the Yagi
  heard it first (the usual case: main's copy follows after about 50 ms, rarely
  300), 60 ms when main did; the copy releases it at once. It then goes on as
  **Yagi only**, **vertical only** or **both**, with both radios' SNR and RSSI
  when both heard it (the node's own path-SNR and scoring use the better pair).
  Nothing is held without a Yagi radio, nor a packet from the repeater on this
  machine; at most 8 packets wait at once. A packet the repeater's radio heard from this node's own
  Yagi transmission and passed back over the socket is dropped too (20 s).
- **Sending:** through the shared radio, as without a Yagi radio, unless **Yagi
  mode** is on. With it on, every packet the companion sends (messages, adverts,
  acknowledgements, logins, traces) goes out through the Yagi radio, and only
  while that radio is up and has been given the shared radio's settings.
  Otherwise the packet goes through the shared radio, and the page says "YAGI ON:
  NOT READY". A send already under way is never moved by switching the mode.
- **Settings:** the Yagi radio's frequency, bandwidth, SF and CR are not
  configured. They follow what `meshcored` reports on the socket, are applied
  when the companion starts and again whenever the report changes, and the radio
  does not transmit until they are known.
- **Channel busy:** a send waits while either radio is part-way through
  receiving a packet (the shared radio also reports busy while the repeater
  transmits).
- **The page:** when a Yagi radio is configured a button in the header shows
  `Yagi: off`, or `YAGI ON` in a warning colour (`YAGI ON: NOT READY` in red),
  and switches the mode. Without a Yagi radio the button is not there. The mode
  is kept on the node (`web_prefs.json`, off by default), changed with
  `POST /api/prefs {"yagi_mode":true}` under the same key and origin rules as the
  other settings, and read back from `GET /api/status` (`yagi_configured`,
  `yagi_ok`, `yagi_mode`, `yagi_active`, and `yagi_error` when the radio did not
  start). A mode set while no Yagi radio exists is kept and does nothing.
- **Which antenna heard it:** the packet log and every incoming message (channel
  and direct) say so, with a tag: **Yagi only** (highlighted; the tooltip says to
  turn Yagi mode on before replying), **Yagi + vertical** (quiet; both SNRs, e.g.
  `V -3 / Y +9.75`), nothing for vertical only or when there is no Yagi radio.
  The search box finds `yagi`, `yagi only` and `yagi + vertical`. Packet log
  record flags: bit 0 from the repeater on this machine, bit 1 heard on the Yagi,
  bit 2 heard on both; with bit 2 the SNR and RSSI in the header are main's and
  two bytes after the packet carry the Yagi's SNR x4 and RSSI (older records
  have no bit 2). Live pushes to the page use `0xF5` for these packets (`0xF3`
  is only the hop report). A message's history line gets `"rx":"y"` or `"b"`
  plus `"ysnr"`, `"yrssi"`; its `snr` is main's when both heard it, the Yagi's
  when only it did; only the first copy of a message is filed, so only that
  copy's source is recorded.
- **If it fails to start** (the device cannot be opened, the GPIO lines are
  taken, the chip does not answer) the companion logs why, reports it in
  `/api/status`, and runs on the shared radio alone.

Settings in `companion.ini` (all optional; with `yagi_spidev` unset the
companion never opens SPI or GPIO):

| key | meaning |
|---|---|
| `yagi_spidev` | SPI device of the Yagi radio, e.g. `/dev/spidev0.0`. Setting it turns the feature on |
| `yagi_busy_pin`, `yagi_irq_pin` | required, BCM numbers |
| `yagi_nss_pin` | optional: leave out when the SPI driver handles chip select (RAK6421 HAT) |
| `yagi_reset_pin`, `yagi_rxen_pin`, `yagi_txen_pin` | optional |
| `yagi_enable_pins` | pins driven high before the radio is probed (power/enable lines on the RAK6421), comma separated |
| `yagi_gpiochip` | default: `lora_gpiochip` (`gpiochip0`) |
| `yagi_tcxo` | TCXO voltage, default 1.8 |
| `yagi_dio2_as_rf_switch` | 0/1, default 0 |
| `yagi_rx_boost` | RX boosted gain, 0/1, default 1 |
| `yagi_tx_power` | dBm, default 22, never above 22 |

The pin keys have the same meaning as `lora_*` in `meshcored.ini`
(`meshcored.ini.rak6421-slot1` and `-slot2` list the RAK6421 pin sets).

Things to watch:

- **Never point both daemons at the same radio.** The companion claims its GPIO
  lines exclusively, so if `meshcored` already holds them the companion's claim
  fails and it runs without the Yagi radio. SPI device nodes have no such lock,
  so keep `spidev` (meshcored) and `yagi_spidev` on different chip selects, or
  stop `meshcored` from using the SX1262 before giving it to the companion.
- Lines claimed before a failure stay claimed until the companion exits.
- The repeater on this machine hears the companion's Yagi transmissions on air
  and, like any neighbour, repeats a flood: the directional transmission is
  repeated on the repeater's omni antenna.
- While one of the two radios transmits, the other, a few metres away, is deaf.

## USB modem radio (instead of the SPI SX1262)

`meshcored` can use a MeshCore KISS USB modem (the `examples/kiss_modem` firmware,
protocol in `docs/kiss_modem_protocol.md`) as its radio. It is chosen at runtime
in `meshcored.ini`; the same binary does both, and with no `radio_modem` key the
daemon behaves exactly as before.

| Key | Default | Meaning |
|-----|---------|---------|
| `radio_modem` | empty (SPI) | Serial device of the modem, e.g. `/dev/serial/by-id/usb-...`. Use the by-id path so it survives re-plugging. |
| `radio_modem_baud` | `115200` | Nominal baud rate (USB CDC ignores it). |
| `radio_modem_max_power` | `16` | Upper limit, in dBm, for every power value sent to the modem. |

```ini
radio_modem           = /dev/serial/by-id/usb-RAKwireless_...-if00
radio_modem_max_power = 16
lora_freq = 869.618
lora_bw   = 62.5
lora_sf   = 8
lora_cr   = 8
lora_tx_power = 22      # sent as 16: clamped by radio_modem_max_power
```

- **Transmit power.** The modem board has an amplifier that adds about +8 dB to the
  SX1262 setting, so the value sent is the SX1262 setting and the radiated power is
  roughly 8 dB more. `lora_tx_power`, `set tx` and the saved prefs are all clamped to
  `radio_modem_max_power` before they reach the modem, and each clamp is logged
  (`KissModem: tx power 22 dBm clamped to 16 ...`). Set the limit from your licence or
  band rules, not from what the board can do.
- **No SPI.** In modem mode `spidev`, the `lora_*_pin` keys and `lora_enable_pins` are
  ignored: the SPI device and GPIOs are never opened, so another process can own them.
- **Unplugging.** If the modem goes away, `meshcored` keeps running, retries the device
  with backoff, and re-applies the radio parameters and power on every reconnect.
  While the modem is away or not yet configured the channel is reported busy so the
  mesh holds its transmissions (packets still queued after the usual busy limit are dropped).
  The serial device is opened with an exclusive lock, so run only one `meshcored` per modem.
- **Channel access.** At every connect the daemon tells the modem to key up at once and
  transmit as soon as the channel is clear (TXDELAY 0, persistence 255, slot 10 ms,
  half duplex); the mesh does its own back-off, so the modem's default 500 ms key-up
  delay is not wanted.
- **Companion sharing** (`radio_share_path`) works with the modem as with the SPI radio.
- **Permissions.** The user running `meshcored` needs access to the tty (group `dialout`
  on Raspberry Pi OS).
- Noise floor, AGC and channel calibration are handled by the modem firmware.

## Known Gaps / TODO

- **Config path has no flag**, meshcored loads `/etc/meshcored/meshcored.ini` unless the `MESHCORED_CONFIG` environment variable names another file. (The data *path* is separate and configurable: it is the ArduLinux VFS root, set with `--fsdir`.)
- **Companion has no BLE/serial interface**, `linux_companion` is reached through its web page / WebSocket only (see [Companion node](#companion-node)); the phone app cannot connect to it.
- **Serial `erase` command is a no-op**, `formatFileSystem()` returns `false` on Linux, so the interactive serial `erase` command reports failure. To wipe the filesystem, use the `--erase` *startup* flag (or clear the VFS dir) instead, see step 5.
- **No power management**, `board.sleep()` only yields briefly whatever duration is asked, so the repeater's power-saving setting has no effect on Linux.
- **Upstream-sync fragility**, the radio wrapper (`LinuxSX1262Wrapper`) implements the `RadioLibWrapper` interface by hand, so it can drift from upstream in two ways: a new **pure-virtual** method breaks the Linux build (e.g. `setParams()`), and a new **virtual-with-default** method silently no-ops on Linux until overridden (e.g. `set`/`getRxBoostedGainMode()`, which reported and applied the wrong state until added). Mirror `CustomSX1262Wrapper` when syncing.
