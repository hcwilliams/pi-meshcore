# pi-meshcore

A fork of [MeshCore](https://github.com/meshcore-dev/MeshCore) that runs MeshCore nodes as Linux
daemons on a Raspberry Pi:

- `meshcored`, a repeater (PlatformIO env `linux_repeater`), and
- `meshcored-companion`, a companion (chat) node with a built-in web page (env `linux_companion`).

It keeps upstream's history up to commit `75b04ef0` (2026-11-14), merges the Linux target from
upstream pull request #2025 on top, then adds its own commits. MIT licensed, like upstream.

**Status.** A personal project running on one site. Exercised daily: the repeater on a USB KISS
modem, the radio shared by both daemons, two-radio receive, and messaging through the web page.
Experimental: MCOimg pictures. The decoder is checked against the format's published fixtures;
pictures drawn here have not yet been confirmed to display in other apps, and the drawing dialog
has only been tested with a stub DOM, not in real browsers.

## Hardware

- A Raspberry Pi (or similar Linux board) with an SX1262 LoRa module on SPI. Config templates are
  provided for the Waveshare SX1262 HAT, the PoW SX1262 HAT, and the RAK6421 WisBlock Pi HAT with a
  RAK13300 in IO slot 1 or 2 (`variants/linux/meshcored.ini.*`).
- Or, instead of the SPI module, a LoRa board running MeshCore's KISS modem firmware
  (`examples/kiss_modem`) on a USB port.
- Optionally a second SX1262 for the companion, intended for a directional antenna.

## What is different from upstream

The upstream repository (at `75b04ef0`) has no Linux target, no host-side driver that uses its KISS
modem firmware as a radio, and no web companion. This fork adds:

- **Linux target** (from PR #2025): config in an INI file, data in a directory, a systemd unit, the
  repeater CLI on a local pseudo-terminal.
- **SX1262 over SPI or a USB KISS modem**, chosen at start-up by `radio_modem`. The modem may be
  unplugged and re-plugged while the daemon runs.
- **One radio shared by two daemons.** The repeater owns the radio and shares it with the companion
  over a Unix socket: both receive every packet, each hears the other's transmissions as if on air
  (so the repeater repeats the companion), and transmissions are serialised.
- **Two-radio receive.** The companion can add a second radio of its own; a packet heard on both is
  delivered once, with each antenna's SNR and RSSI recorded, and it can transmit through either.
- **Companion web service.** A web page and a WebSocket carrying the companion protocol. Sending,
  retrying and filing of messages run in the daemon, not the browser, so every device sees the same
  history. The page shows and sends MCOimg pictures.
- The companion resends its own packets when no repeater is heard passing them on; the repeater can
  be told not to re-flood the co-hosted companion's packets (`set repeat.cohost off`).

Small changes reach other targets too (a receive-source hook in `Dispatcher`/`Packet`, a rounded
advert position for location-policy values 2 and 3, RAK WisMesh Pocket V3 build environments).
[FORK.md](docs/pi-meshcore/FORK.md) lists every changed file.

## Quick start

```sh
sudo apt install -y pkg-config libgpiod-dev        # build dependencies
FIRMWARE_VERSION=dev pio run -e linux_repeater -e linux_companion
# binaries: .pio/build/linux_repeater/meshcored, .pio/build/linux_companion/meshcored-companion
# example configs: variants/linux/meshcored.ini* and variants/linux/companion.ini (-> /etc/meshcored/)
# systemd units:   variants/linux/meshcored.service, variants/linux/meshcored-companion.service
# udev rule:       variants/linux/99-meshcore.rules
pio test -e native                                  # host unit tests
# then open http://<pi>:8080/ (set web_password in companion.ini first)
```

The full install (user and group, SPI/GPIO access, radio sharing, the USB modem) is in
[variants/linux/README.md](variants/linux/README.md).

## Security

The web service is meant for a trusted LAN only:

- plain HTTP, no TLS: messages, channel secrets and the password cross the network in clear text;
- the password travels in the URL query string (`?key=`) of every API request and of the WebSocket,
  and the page stores it in the browser's `localStorage`;
- password attempts are not rate-limited, and with `web_password` empty there is no authentication
  at all.

Never expose the port to the internet. For remote access put it behind a VPN, or behind a TLS
reverse proxy with its own authentication (`web_bind = 127.0.0.1`).

Outside connections: by default the daemons make none. The node-directory and observer lookups are
opt-in (`directory_url` and `observer_url` in `companion.ini`, both `off` by default; when enabled
they are fetched by a `python3` helper, and the observer lookup also asks OpenStreetMap's Nominatim
for place names). The page's maps load Leaflet from unpkg.com and tiles from OpenStreetMap in the
browser.

## Known issues

- A companion send can be logged as failed and still be transmitted: the shared radio may hold a
  companion packet for up to 4 s waiting for a clear channel, while the companion gives up after
  1.5 times the packet's airtime.
- Each daemon keeps its own duty-cycle budget, so together they can use more airtime than one node.
- The shared radio serves one companion only, and both daemons must come from the same build.
- Only one web page session at a time: opening the page elsewhere closes the previous one.
- The Linux companion has no BLE or USB-serial interface; the phone app cannot connect to it.
- A channel message counts as sent when a repeater is heard relaying it; there is no end-to-end
  confirmation.

## Documentation

- [docs/pi-meshcore/FORK.md](docs/pi-meshcore/FORK.md): provenance, changes to upstream files,
  moving to a newer upstream.
- [docs/pi-meshcore/RADIOS.md](docs/pi-meshcore/RADIOS.md): the radio layer.
- [docs/pi-meshcore/WEB.md](docs/pi-meshcore/WEB.md): the companion web service and page.
- [docs/pi-meshcore/mcoimg-viewing.md](docs/pi-meshcore/mcoimg-viewing.md),
  [mcoimg-sending.md](docs/pi-meshcore/mcoimg-sending.md): MCOimg pictures in the web companion.
- [test/web/README.md](test/web/README.md): web page, service and contract tests.
- [variants/linux/README.md](variants/linux/README.md): installing and configuring the daemons.

`CONTRIBUTING.md`, `SECURITY.md` and `RELEASE.md` are upstream's and describe the upstream
project's process, not this fork's.

## Credits

- The MeshCore project and its contributors; upstream history is preserved in this repository.
- The Linux target: upstream pull request #2025 by l5yth, with commits by l5y, Grzegorz Godlewski
  and Robert Grizzell.
- The MCOimg format and reference codec: the MCO Advanced project, MIT licensed, copyright zjs81
  (see `docs/pi-meshcore/mcoimg-reference/LICENSE`).

---

# Upstream MeshCore README

## About MeshCore

MeshCore is a lightweight, portable C++ library that enables multi-hop packet routing for embedded projects using LoRa and other packet radios. It is designed for developers who want to create resilient, decentralized communication networks that work without the internet.

## 🔍 What is MeshCore?

MeshCore now supports a range of LoRa devices, allowing for easy flashing without the need to compile firmware manually. Users can flash a pre-built binary using tools like Adafruit ESPTool and interact with the network through a serial console.
MeshCore provides the ability to create wireless mesh networks, similar to Meshtastic and Reticulum but with a focus on lightweight multi-hop packet routing for embedded projects. Unlike Meshtastic, which is tailored for casual LoRa communication, or Reticulum, which offers advanced networking, MeshCore balances simplicity with scalability, making it ideal for custom embedded solutions, where devices (nodes) can communicate over long distances by relaying messages through intermediate nodes. This is especially useful in off-grid, emergency, or tactical situations where traditional communication infrastructure is unavailable.

## ⚡ Key Features

* Multi-Hop Packet Routing
  * Devices can forward messages across multiple nodes, extending range beyond a single radio's reach.
  * Supports up to a configurable number of hops to balance network efficiency and prevent excessive traffic.
  * Nodes use fixed roles where "Companion" nodes are not repeating messages at all to prevent adverse routing paths from being used.
* Supports LoRa Radios – Works with Heltec, RAK Wireless, and other LoRa-based hardware.
* Decentralized & Resilient – No central server or internet required; the network is self-healing.
* Low Power Consumption – Ideal for battery-powered or solar-powered devices.
* Simple to Deploy – Pre-built example applications make it easy to get started.

## 🎯 What Can You Use MeshCore For?

* Off-Grid Communication: Stay connected even in remote areas.
* Emergency Response & Disaster Recovery: Set up instant networks where infrastructure is down.
* Outdoor Activities: Hiking, camping, and adventure racing communication.
* Tactical & Security Applications: Military, law enforcement, and private security use cases.
* IoT & Sensor Networks: Collect data from remote sensors and relay it back to a central location.

## 🚀 How to Get Started

- Watch the [MeshCore QuickStart Playlist](https://www.youtube.com/watch?v=iaFltojJrAc&list=PLshzThxhw4O4WU_iZo3NmNZOv6KMrUuF9) by The Comms Channel
- Watch the [MeshCore Technical Presentation](https://www.youtube.com/watch?v=OwmkVkZQTf4) by Liam Cottle.
- Read through our [Frequently Asked Questions](./docs/faq.md) and [Documentation](https://docs.meshcore.io).
- Flash the MeshCore firmware on a supported device.
- Connect with a supported client.

For developers:

- Install [PlatformIO](https://docs.platformio.org) in [Visual Studio Code](https://code.visualstudio.com).
- Clone and open the MeshCore repository in Visual Studio Code.
- See the example applications you can modify and run:
  - [Companion Radio](./examples/companion_radio) - For use with an external chat app, over BLE, USB or Wi-Fi.
  - [KISS Modem](./examples/kiss_modem) - Serial KISS protocol bridge for host applications. ([protocol docs](./docs/kiss_modem_protocol.md))
  - [Simple Repeater](./examples/simple_repeater) - Extends network coverage by relaying messages.
  - [Simple Room Server](./examples/simple_room_server) - A simple BBS server for shared Posts.
  - [Simple Secure Chat](./examples/simple_secure_chat) - Secure terminal based text communication between devices.
  - [Simple Sensor](./examples/simple_sensor) - Remote sensor node with telemetry and alerting.

The Simple Secure Chat example can be interacted with through the Serial Monitor in Visual Studio Code, or with a Serial USB Terminal on Android.

## ⚡️ MeshCore Flasher

We have prebuilt firmware ready to flash on supported devices.

- Launch https://meshcore.io/flasher
- Select a supported device
- Flash one of the firmware types:
  - Companion, Repeater or Room Server
- Once flashing is complete, you can connect with one of the MeshCore clients below.

## 📱 MeshCore Clients

**Companion Firmware**

The companion firmware can be connected to via BLE, USB or Wi-Fi depending on the firmware type you flashed.

- Web: https://app.meshcore.nz
- Android: https://play.google.com/store/apps/details?id=com.liamcottle.meshcore.android
- iOS: https://apps.apple.com/us/app/meshcore/id6742354151?platform=iphone
- NodeJS: https://github.com/liamcottle/meshcore.js
- Python: https://github.com/fdlamotte/meshcore-cli

**Repeater and Room Server Firmware**

The repeater and room server firmware can be set up via USB in the web config tool.

- https://config.meshcore.io

They can also be managed via LoRa in the mobile app by using the Remote Management feature.

## 🛠 Hardware Compatibility

MeshCore is designed for devices listed in the [MeshCore Flasher](https://meshcore.io/flasher)

## 📜 License

MeshCore is open-source software released under the MIT License. You are free to use, modify, and distribute it for personal and commercial projects.

## Contributing

Please submit PR's using 'dev' as the base branch!
For minor changes just submit your PR and we'll try to review it, but for anything more 'impactful' please open an Issue first and start a discussion. It is better to sound out what it is you want to achieve first, and try to come to a consensus on what the best approach is, especially when it impacts the structure or architecture of this codebase.

Here are some general principles you should try to adhere to:
* Keep it simple. Please, don't think like a high-level lang programmer. Think embedded, and keep code concise, without any unnecessary layers.
* No dynamic memory allocation, except during setup/begin functions.
* Use the same brace and indenting style that's in the core source modules. (A .clang-format is probably going to be added soon, but please do NOT retroactively re-format existing code. This just creates unnecessary diffs that make finding problems harder)

Help us prioritize! Please react with thumbs-up to issues/PRs you care about most. We look at reaction counts when planning work.

### Running unit tests

To run unit tests, run the following command:

```bash
pio test --environment native --verbose
```

## Road-Map / To-Do

There are a number of fairly major features in the pipeline, with no particular time-frames attached yet. In very rough chronological order:
- [X] Companion radio: UI redesign
- [X] Repeater + Room Server: add ACL's (like Sensor Node has)
- [X] Standardise Bridge mode for repeaters
- [ ] Repeater/Bridge: Standardise the Transport Codes for zoning/filtering
- [X] Core + Repeater: enhanced zero-hop neighbour discovery
- [ ] Core: round-trip manual path support
- [ ] Companion + Apps: support for multiple sub-meshes (and 'off-grid' client repeat mode)
- [ ] Core + Apps: support for LZW message compression
- [ ] Core: dynamic CR (Coding Rate) for weak vs strong hops
- [ ] Core: new framework for hosting multiple virtual nodes on one physical device
- [ ] V2 protocol spec: discussion and consensus around V2 packet protocol, including path hashes, new encryption specs, etc

## 📞 Get Support

- Report bugs and request features on the [GitHub Issues](https://github.com/meshcore-dev/meshcore/issues) page.
- Find additional guides and components on [my site](https://buymeacoffee.com/ripplebiz).
- Join [MeshCore Discord](https://meshcore.gg) to chat with the developers and get help from the community.
