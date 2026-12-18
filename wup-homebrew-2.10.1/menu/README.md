# menu

The **Homebrew Menu** for the **Wii U GamePad** (model WUP-010), and how wup-homebrew gets onto a pad: the early hook
in the pad's own firmware, the install tools, the menu, App Store and Software Update. They run on the
[wup-homebrew kernel](../kernel).

<p align="center"><img src="docs/images/home.png" width="427" alt="The Homebrew Menu"> <img src="docs/images/settings.png" width="427" alt="Settings"></p>

- **Hold A at power-on** (or set Autoboot) for wup-homebrew. Without A the pad boots Nintendo's firmware exactly as
  before. The Power button turns it off.
- The app list (list or grid layout, favorites with **L**, sort by name/size with **R**), Settings, Wi-Fi setup with an AZERTY/QWERTY on-screen keyboard, battery percentage, signal, clock, and **100% French / English** interface. The TV button opens a TV remote.
- **Touch screen enabled by default** throughout the menu and hint bar (toggleable in *Appearance*; always active on keyboard, Quick Menu, Hardware Test, NFC Reader, PC Update and TV remote), plus 6 accent colors, **Quick Menu overlay (`HOME`/`ZL`)**, **integrated Flash File Explorer** (with **24-bit BMP viewer** & `.wup` launch), **Multi-profile Wi-Fi** (up to 6 saved networks with auto-fallback), **Resume Last App** shortcut & **Favorites-only filter (`ZR`)**, haptic feedback, auto-sleep, Sensor Bar IR toggle, **Smart HOME LED**, **NFC / Amiibo Reader & dump** (`/nfc/`), **Hardware Test** with **live 640×480 Camera preview & BMP photo capture** (`/photos/`), and enriched **TV Remote** (**Philips RC-5**, **Panasonic Kaseikyo**, Flipper `.ir` export/import in `/remotes/`).
- **Safe PC Wi-Fi Updates** (*Settings > System > Receive PC Update*): temporarily opens TCP port `28802` without enabling global Developer Mode, displays a full-screen **PC Update** screen with live progress bar, HOME LED indicator, Power Off button and 3 s auto power-off, and lights up a `>_` icon in the top bar while connected to **WUP Manager** (or FTP).
- **App Store** and **Software Update (Releases)** built in: custom store (`https://freelance-addons.net/wup/store`) + upstream catalogue, plus multi-release OTA manager (`https://freelance-addons.net/wup/releases.json`) with release notes and free upgrade/downgrade over HTTPS.
- **Wi-Fi** on normal WPA2 networks (5 GHz), also ones that hide their name (Other…), with **Multi-profile Wi-Fi** (up to 6 saved networks). **File sharing** over FTP (port 21) and **embedded HTTP/1.1 Keep-Alive Web UI** (`http://<GamePad-IP>`, port 80, with favicon, live status, multi-file drag & drop `.wup` installer and web file explorer with `.bmp` preview) for the pad's flash filesystem (8 MB).
  **Netloader**: send an app from a computer and run it.

Apps are built with [libwup](../libwup), the SDK; the menu itself is an app like the others.

## Install

- **From a Wii U** (no soldering): the [Homebrew Menu Installer](../installer), a
  Wii U app that installs through the GamePad's own firmware update.
- **Over UART** (soldering): `tools/flash/`, see [docs/install.md](docs/install.md).

- **Over Wi-Fi**, on a pad running the Homebrew Menu via *Settings > System > Receive PC Update* (or Developer Mode on): `tools/install.py` (supports `WUP_READ_CHUNK=512|1024|4096` and automatic TCP reconnect) or using `WUP Manager.exe`.

After that, Software Update keeps it current. Read the safety notes in [docs/architecture.md](docs/architecture.md) first.

## Layout

| Folder | What |
|---|---|
| `boot/` | the early hook, patched into the start of Nintendo's firmware |
| `menu/` | the Homebrew Menu |
| `stream/` | Stream: a computer's picture, sound and controls on the GamePad ([libwupstream](../libwupstream)); carried in the menu |
| `tools/` | the install: `mkflash.py` (what an install writes; emulator images), `install.py` (Wi-Fi), `flash/` (UART), `mkrepo.py` (the catalogue) |
| `docs/` | [architecture](docs/architecture.md), [install](docs/install.md), [wiring](docs/wiring.md) |

## Build

Needs [libwup](../libwup) and the [kernel](../kernel) next to this folder (or `LIBWUP=path`) and what they need
(LLVM, Python 3 with Pillow, meson, ninja).

```
make -C ../kernel                                               # -> ../kernel/build/kernel.bin
python3 ../libwup/tools/wupbuild.py app                        # -> build/apps/homebrew_menu.wup
python3 tools/mkflash.py DUMP.bin build/emu.bin                 # into a copy of your pad's flash dump: try it in wup-emu
WUP_PORT=tcp:PAD_IP python3 tools/install.py                    # install or update a pad over Wi-Fi (Developer Mode on)
```

The emulator is [wup-emu](../emulator); dumps of your own pad stay outside every repository
(`../wup-firmware`, or `WUP_FIRMWARE=path`).

## Notes

- Only GamePad firmware LVC rev 7677 (`NR4_12_20140805_release`, Nintendo's last) is supported.
- No Nintendo code or firmware is included; the tools need dumps of your own pad.

## The catalogue

Software Update reads `releases.json` (GitHub `/releases` JSON array format, `common/release.h`, default `https://freelance-addons.net/wup/releases.json`).
App Store reads libget catalogues (`repo.json`, `zips/<name>.zip`, `packages/<name>/icon.png`) from `CATALOG_URL` (`https://freelance-addons.net/wup/store`) and `CATALOG_URL_UPSTREAM` (`common/catalog.h`).
`python3 tools/mkrepo.py` builds it from the apps into `build/repo`; publish that folder over HTTPS
(GitHub Pages, for example). `tools/repo_server.py` serves it from this computer with a test CA, for test builds.

## Licence

GPL-3.0-or-later ([LICENSE](../LICENSE)), as the rest of [wup-homebrew](..).
