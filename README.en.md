# Latiddo · desktop AI companion firmware

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/banner-oscuro.png">
  <img alt="Latiddo · Un compañero que late (a companion with a heartbeat)." src="docs/banner-claro.png" width="100%">
</picture>

[![version 0.6.32](https://img.shields.io/badge/version-v0.6.32-FFB000?labelColor=0c0e1a)](https://releases.latiddo.com/robot/latiddo-waveshare-154/latest.json)
[![license PolyForm NC 1.0.0](https://img.shields.io/badge/license-PolyForm%20NC%201.0.0-E69500?labelColor=0c0e1a)](LICENSE)
[![boards: Waveshare 1.54 · DIY ESP32-S3](https://img.shields.io/badge/boards-Waveshare%201.54%20%C2%B7%20DIY%20ESP32--S3-7df0ff?labelColor=0c0e1a)](#boards)
[![secrets: gitleaks](https://img.shields.io/badge/secrets-gitleaks-a59b88?labelColor=0c0e1a)](.github/workflows/gitleaks.yml)

[Español](README.md)

**Desktop AI companion · in beta.** Latiddo listens to you, answers in Spanish and reacts with its heart.
It is in beta now: build it yourself with a free guide or use a Waveshare board, and install the firmware
from your browser.

**Contents:** [What it does](#what-it-does) · [How to install it](#how-to-install-it) · [Boards](#boards) ·
[What data it sends](#what-data-it-sends-and-where) · [First setup](#first-setup) ·
[Home Assistant](#home-assistant-asking-for-state) · [Building](#building) · [Flashing](#flashing) ·
[License](#license) · [Related](#related)

## What it does

<img src="docs/cara.gif" width="108" height="108" align="right" alt="One of Latiddo's faces, happy">

- 💛 **Keeps you company.** 11 faces and a life of its own, chat and voice in Spanish, and it wakes up when
  you say «Latido» or «Hey Gigi».
- 🎯 **Helps you focus.** Focus sessions with music, reminders and habits, alarms and guided breathing.
- 📋 **Your day, at hand.** Shopping list, the weather, Telegram notifications, written chat with the AI, information
  screens and the Claude Code status.
- 🔎 **Knows and searches.** Web search: ask it anything and it tells you where the answer comes from.
- ✏️ **Explains by drawing.** When it explains something visual (geometry, fractions, data, steps or dates),
  it draws it on screen while it talks.
- 🏠 **Controls your home.** Home Assistant by voice: lights, plugs and more.
- 🔒 **Yours and private.** Your own server, no apps needed, installs from the browser, updates over WiFi,
  and battery and power saving.

## How to install it

The easy way is the **latiddo.com web installer**: it installs from your browser, on the DIY board or on
the Waveshare.

**→ [latiddo.com/portal-center/#robot](https://latiddo.com/portal-center/#robot)** (in Spanish)

The guide to build the DIY board is at [latiddo.com/arma/](https://latiddo.com/arma/). If you would rather
build the firmware yourself, go on to [Building](#building).

## This repository

This repository is the firmware source of version **0.6.32**: the same code as the published binaries,
with **cosmetic changes only**. Names and personal test data (MAC, IP, BSSID, paths) were removed and
the copyright headers changed; the logic was not touched. That is why **the binaries you build will not
be byte-for-byte identical to the published ones**. The build also embeds the date, the time and the
commit, so two builds are never identical anyway.

> [!NOTE]
> For now we **do not accept contributions** (pull requests). If you find a bug, write to
> hola@latiddo.com.

## Boards

| Board | Folder | Hardware |
|---|---|---|
| Waveshare ESP32-S3-LCD-1.54 (no touch; the code starts from the xiaozhi-esp32 Touch variant) | `main/boards/latiddo-waveshare-154/` | ESP32-S3, 16 MB flash, 1.54″ 240×240 display, microphone and speaker. Optional battery, with an MX1.25 connector. Copy of the xiaozhi-esp32 board `waveshare/esp32-s3-touch-lcd-1.54` under its own name; Latiddo does not use the touch panel |
| Latiddo DIY (`latiddo-proto`) | `main/boards/latiddo-proto/` | ESP32-S3 N16R8 (16 MB flash, 8 MB OPI PSRAM), 7-pin ST7789 240×240 display, INMP441 microphone and MAX98357A amplifier. Pins in its `README.md` |

What both boards share (screens, faces, web portal, Focus, alarms…) is in `main/boards/latiddo-common/`.

## What data it sends, and where

How to read it: ☁️ if the device connects to a server on the Internet; 🏠 if the connection stays on
your local network; ☁️/🏠 if it depends on the server you set up.

| Where | When | What |
|---|---|---|
| ☁️/🏠 Voice and AI server: by default the xiaozhi.me one (activation through `api.tenclass.net`, the xiaozhi-esp32 default). You can set your own server in the portal | At start-up (activation check) and every time you talk to it | The xiaozhi-esp32 defaults. At start-up, a POST with the MAC, a device UUID and system data: chip, memory, partitions, version, board, **your WiFi network name (SSID)**, signal, channel and **local IP**. Each time it detects «Latido», up to **2 seconds of microphone audio from before the detection, including the word itself** (as Opus); then the conversation audio until it ends, and the tools (MCP) the server asks it to use |
| ☁️ `releases.latiddo.com` | When checking for updates | A GET of `latest.json` (and of the binary if you update), with no device identifier |
| 🏠 Your network's DNS (a lookup of `releases.latiddo.com`) | Only if you use your own server and its name does not resolve, once per connection attempt | One DNS lookup, to tell whether your server's name fails or the network has no Internet («No encuentro mi servidor», I can't find my server). It does not connect to latiddo.com or send it anything |
| ☁️ `latiddo.com/api/fallo` | Only if you send «Contar un fallo» (report a problem) from the portal | Your text, the board, the version, the exact code version (commit) and an identifier derived from the MAC (16 hex of a SHA-256): a pseudonym, not anonymous. The MAC can be rebuilt by brute force, because Espressif MACs start with a known prefix; the MAC itself is not sent. With «technical data», also the last reset reason, the uptime, the free memory, the WiFi signal in dBm and the codes of the last events. Never the network, the IP, passwords or your texts |
| ☁️ `api.open-meteo.com` and `geocoding-api.open-meteo.com` | For the weather | The city or coordinates you set |
| ☁️ `pool.ntp.org` | When it connects | A time request (SNTP) |
| ☁️ `api.telegram.org` | Only if you set up Telegram | Your bot's messages, with your token |
| ☁️ `api.tavily.com` or `api.exa.ai` | Only if you turn on web search with your key | What you ask it to search |
| ☁️/🏠 Home Assistant, on your network, or over the Internet if you use an external https address (for example, Nabu Casa) | Only if you set it up | The commands and queries you make |
| ☁️ The radio station you choose | Only if you play music in Focus | A request for the stream |

> [!WARNING]
> The portal (`http://latiddo-xxxx.local`) and the API used by the bridge and the Pulse are **on your local
> network**. Do not expose them to the Internet.

## Security

> [!IMPORTANT]
> If you find a vulnerability, write to **hola@latiddo.com** and do not open a public issue. More in
> [SECURITY.md](SECURITY.md).

## First setup

With no WiFi set up, Latiddo creates an open `Latiddo-XXXX` network (XXXX are the last two bytes of its
MAC) and shows a QR code on screen to join it. From that network, the page to choose your WiFi is at
`http://192.168.4.1`: it tries the network before saving it and, if it can't connect, says why (wrong
password, network not found or no answer). Once on your home network, the portal is at `http://latiddo-xxxx.local` (the same
suffix, in lower case), at `http://latiddo.local` if no other device uses that name, and at its IP, which
Latiddo shows on screen with a QR code if you ask it for its page.

The official binaries of each version are at `https://releases.latiddo.com/robot/<board>/`, with their
`LICENSES.txt`. Latiddo updates itself from there. If a new version does not start properly (audio and screen
running for a minute), it goes back to the previous one on the next restart.

Latiddo draws on its own when it helps. If it does not with your AI, add this sentence to the role (in the
xiaozhi.me console or in your server's settings). It is in Spanish because Latiddo talks in Spanish:

> «Cuando expliques algo visual (geometría, fracciones, comparar datos, pasos o fechas), usa self.screen.draw mientras hablas.»

## Home Assistant: asking for state

With its built-in sentences, Assist (the Home Assistant assistant) did not understand questions such as
«¿está encendida la luz del arbolito?» (is the little tree's light on?), and Latiddo answered that it did
not know. To make it understand them, copy `extras/home-assistant/custom_sentences/es/estado.yaml` to
`/homeassistant/custom_sentences/es/estado.yaml` (create the folders if they do not exist) and restart
Home Assistant. For example:

- «¿Está encendida la luz del salón?» → «Sí» or «No».
- «Estado del enchufe X» → «X está encendido».

It only works with devices exposed to Assist, and the name you say must match the device's name (or one
of its aliases).

## Building

Exact versions of 0.6.32:

| Part | Version |
|---|---|
| ESP-IDF | `v6.1.1-568-gc43d665a96c` (`release/v6.1` branch) |
| Docker image with that version | `espressif/idf:release-v6.1@sha256:4d57a2457abd207dfe10f98bf092f21634d3e87d9395d3209e3696a188590892` |
| Components (ESP-SR 2.4.7, LVGL 9.5.0 and the rest) | `main/boards/latiddo-common/tools/pinned-dependencies.lock` |
| Language and wake word | `es-ES`, custom wake word «Latido» (MultiNet `mn7_en`, phrases in each board's `config.json`) or «Hey Gigi» (WakeNet `wn9l_heygigi`, the same app with another assets package) |

With Docker (Linux, macOS or Windows with WSL), from the repository root:

```sh
cp main/boards/latiddo-common/tools/pinned-dependencies.lock dependencies.lock
docker run --rm -v "$PWD":/project -w /project \
  espressif/idf:release-v6.1@sha256:4d57a2457abd207dfe10f98bf092f21634d3e87d9395d3209e3696a188590892 \
  bash -c '. "$IDF_PATH/export.sh" && python scripts/build.py latiddo-waveshare-154 --language es-ES --wake-word custom'
```

For the DIY board, use `latiddo-proto` instead of `latiddo-waveshare-154`. Two files come out in
`build/`: `merged-binary.bin` (the whole flash) and `xiaozhi.bin` (the app only). The «Hey Gigi» assets
package is made from the «Latido» one by `main/boards/latiddo-common/tools/make_wake_assets.py`
(`build_local.ps1` and the workflow already do it: `assets-heygigi.bin`, for `0xaa0000`).

On Windows without Docker, `main/boards/latiddo-common/tools/build_local.ps1` does the same as the CI:
it runs the PC tests, uses the component lock, regenerates the portal and builds. Give it the paths with
`-IdfPath`, `-WorkDir`, `-OutDir` and `-Python`, or with the `LATIDDO_IDF`, `LATIDDO_WORK`,
`LATIDDO_OUT` and `LATIDDO_PYTHON` variables. The instructions are at the top of the script.

The `.github/workflows/latiddo.yml` workflow builds both boards on GitHub Actions. It only runs by hand
(`workflow_dispatch`).

## Flashing

With [esptool](https://github.com/espressif/esptool) and the board on USB (`PORT` is the serial port,
for example `COM5` or `/dev/ttyACM0`):

```sh
# First time: the whole flash. Erases the saved settings (WiFi, reminders, habits).
esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x0 build/merged-binary.bin

# App only: keeps the settings, but does not update the assets partition.
esptool --chip esp32s3 -p PORT -b 460800 write-flash 0x20000 build/xiaozhi.bin
```

This is the esptool 5 syntax (`esptool` without `.py`, and `write-flash` with a hyphen). The partition
table is `main/boards/latiddo-common/partitions_16m.csv`.

> [!TIP]
> If the Waveshare does not answer esptool, try adding `--no-stub`.

## Tests on the PC

The logic that does not depend on the hardware (text interpreter, Focus, battery, habits, alarms,
Telegram, Home Assistant…) has 29 test suites in `main/boards/latiddo-common/tests/`. They only need a
C++20 compiler:

```sh
cd main/boards/latiddo-common/tests
g++ -std=c++20 -Wall -Wextra -I.. text_test.cc ../latiddo_text.cc ../latiddo_end_mark.cc -o text_test
./text_test
```

The commands for all 29 are in the `text-tests` job of `.github/workflows/latiddo.yml`. Run `info_test`
with `TZ=UTC0`. On Windows, `build_local.ps1` builds them with `python -m ziglang c++`.

<details>
<summary><b>Repository layout</b></summary>

```
LICENSE                        PolyForm Noncommercial 1.0.0 and its exceptions
LICENSE.xiaozhi-esp32          the MIT license of xiaozhi-esp32
AVISOS_TERCEROS.md             third-party licenses (and the OFL text of the fonts)
main/
  boards/latiddo-common/       everything Latiddo: screens, faces, portal, Focus, alarms…
    portal/index.html          the web portal (tools/gen_portal.py packs it into latiddo_portal_page.h)
    wifi_setup/index.html      the page to choose the WiFi (tools/gen_wifi_setup.py)
    esp-wifi-connect/          copy of esp-wifi-connect 3.3.3 (MIT) with Latiddo's changes
    tests/                     PC tests
    tools/                     build, image, font and sound generators, licenses
  boards/latiddo-proto/        DIY board
  boards/latiddo-waveshare-154/  Waveshare board
  boards/…                     the other xiaozhi-esp32 boards, untouched
  …                            the rest of xiaozhi-esp32 (audio, protocols, MCP, OTA…)
extras/home-assistant/         sentences to ask Home Assistant for a state (CC0)
scripts/                       xiaozhi-esp32 build scripts (build.py and the assets)
partitions/  sdkconfig.defaults*  CMakeLists.txt
```

</details>

## License

Latiddo's code is under the **PolyForm Noncommercial License 1.0.0**
(`Required Notice: Latiddo (hola@latiddo.com)`). It lets you use, study, change and share it **for
noncommercial purposes**. It is not an open source license.

Exceptions (details in `LICENSE`):
- Everything that comes from xiaozhi-esp32, including the 24 files Latiddo changed, stays **MIT**.
- `latiddo-proto/latiddo-proto.cc` and `config.h`, and `latiddo-waveshare-154/latiddo-waveshare-154.cc`,
  `config.h`, `power_manager.h` and `config.json` are **MIT**.
- The GIF faces (`main/boards/latiddo-common/emoji/`) and the sounds `latiddo_alarm.ogg` and
  `latiddo_focus.ogg` are Latiddo's, under the PolyForm Noncommercial.
- `latiddo_qr.*` (Project Nayuki) is **MIT**.
- `main/boards/latiddo-common/esp-wifi-connect/` is a copy of esp-wifi-connect 3.3.3 (Terrence),
  **MIT**, Latiddo's changes included, except `wifi_setup_page.h` (Latiddo's page, packed, under the
  PolyForm Noncommercial).
- The Montserrat and Noto Sans fonts are under the **SIL OFL 1.1**.
- `extras/home-assistant/custom_sentences/es/estado.yaml` is in the public domain
  ([CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)): copy it as you like.
- The components downloaded at build time keep their licenses: see
  [AVISOS_TERCEROS.md](AVISOS_TERCEROS.md).

## Relationship with xiaozhi-esp32

Latiddo is a fork of [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32), based on commit `4de00ae`
(v2.6.0). The audio, the wake word, the server protocols, MCP, OTA and the other boards come from
xiaozhi-esp32. Latiddo adds its boards, its interface and its features in `main/boards/latiddo-*`, with
small changes to 24 upstream files. The other xiaozhi-esp32 boards stay in the tree so their build
system is not touched, but they are not tested here. xiaozhi-esp32 and its authors are not related to
Latiddo and do not endorse it.

## Name and logo

The name «Latiddo» and its logo are not included in this license: you have no right to use them to
identify your own products or services.

## Related

- [latiddo-puente](https://github.com/latiddo/latiddo-puente): the PC bridge (Claude Code, Pulse and
  Latiddo).
- [latiddo-firmware-pulse](https://github.com/latiddo/latiddo-firmware-pulse): the Latiddo Pulse
  firmware.
