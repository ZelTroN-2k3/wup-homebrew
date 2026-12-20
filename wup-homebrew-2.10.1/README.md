# wup-homebrew

Custom firmware for the **Wii U GamePad** (model WUP-010), side by side with Nintendo's. Hold **A** at power-on and
the GamePad starts **wup-homebrew**: our own kernel, the **Homebrew Menu** and its apps, with the whole pad to
themselves. Don't, and it starts Nintendo's firmware exactly as it always has.

**Website: [ravensclawx.github.io/wup-homebrew](https://ravensclawx.github.io/wup-homebrew/)**: installing, apps, PC games and help.

<p align="center"><img src="menu/docs/images/home.png" width="427" alt="The Homebrew Menu"> <img src="menu/docs/images/settings.png" width="427" alt="Settings"></p>

## How it works

```
 power on ─▶ boot ROM ─▶ stage 2 (Nintendo's, untouched) ─▶ Nintendo's firmware, its first instruction
                                                                │  a 4-byte branch to
                                                                ▼
                                          the early hook (~1 KB): A held, or Autoboot on?
                                    no │                                              │ yes
                                       ▼                                              ▼
                     Nintendo's firmware, exactly as before        the wup-homebrew kernel (its drivers: screen,
                     (pairing, the Wii U, TV remote, standby)      sound, buttons, flash, Wi-Fi, mic, rumble)
                                                                    └─ the Homebrew Menu ─▶ apps (one flat 1.8 MB
                                                                       block each; nothing of Nintendo's runs)
```

- **Stock stays stock.** Nintendo's firmware is changed in three places only: the branch, and the early hook's code
  over error-message text it never uses. Without A (or Autoboot) the hook puts back everything it touched and stock
  runs from its normal start.
- **The whole pad.** Under wup-homebrew nothing of Nintendo's runs: apps get the CPU and about 1.8 MB of memory each,
  where they had a few hundred KB around Nintendo's firmware.
- **Safe.** If the kernel or the menu in flash is not whole, A starts stock. Hold the Power button a second to turn
  it off, as on stock.

## Get it

From a Wii U with [Aroma](https://aroma.foryour.cafe/): the **Homebrew Menu Installer** (`homebrew_menu_installer.wuhb`
from the [releases](https://github.com/ravensclawx/wup-homebrew/releases)), which installs through the GamePad's own
firmware update: no opening the pad. Steps: [installer](installer#use). **Had version 1?** Remove it
with the version 1 installer first, then install version 2.

After that, Settings > System > Software Update keeps it current. Also over UART or, on a pad running the Homebrew
Menu, over Wi-Fi ([menu/docs/install.md](menu/docs/install.md)).

### Something wrong?

- **Quick Start says "preparing", or the GamePad's own screens look wrong** after using 2.2.0 or older: on some
  GamePads those versions kept apps where the GamePad's own language data is stored. Update to 2.2.1 or later: it
  moves your apps to a safe place (it tells you once). Then, on the Wii U, change the language in System Settings and
  change it back, which writes the GamePad's language data again.
- **Black screen with sound**, **red screen**, or **an empty Wi-Fi list** on 2.x: fixed in 2.2.1. Update with the
  installer on the Wii U, since Software Update needs a working screen.
- Still stuck? [Open an issue](https://github.com/ravensclawx/wup-homebrew/issues) with your GamePad's region and,
  if you can, a photo of the screen. A red screen is a crash we can trace.

## What's here

| Folder | What |
|---|---|
| [`kernel`](kernel) | the wup-homebrew kernel: scheduler, the pad's drivers (NFC among them), the services apps use |
| [`libwup`](libwup) | the SDK: the runtime every app is built on (C library, LVGL, threads, sockets, the pad's hardware), the `.wup` app format, and the tools to build, send and debug apps |
| [`menu`](menu) | the early hook, the Homebrew Menu (with its App Store and Software Update), and the install tools (UART, Wi-Fi) |
| [`installer`](installer) | the Homebrew Menu Installer: a Wii U app that installs through the GamePad's own firmware update |
| [`libwupstream`](libwupstream) | the library for computer programs that use the GamePad through the menu's Stream |
| [`wup-emu`](emulator) | the GamePad emulator, running the real boot ROM and flash of your own pad |
| [`website`](website) | the website: plain HTML, published on GitHub Pages |

Why it is one repository, which folder to change, and how to make an app in its own: [CONTRIBUTING.md](CONTRIBUTING.md).

## Apps

Apps come to the GamePad through the App Store, from any repositories you add, or over File Sharing (FTP):

- [RetroArch](https://github.com/ravensclawx/wup-retroarch): RetroArch 1.19.1 with its menu, and its cores loaded as
  it runs: Gambatte (Game Boy, Game Boy Color) and QuickNES (NES).
- [Doom](https://github.com/ravensclawx/wup-doom): the shareware episode, with the original OPL music.
- [Moonlight](https://github.com/ravensclawx/wup-moonlight): play your computer's games on the GamePad, streamed by
  [Sunshine for the Wii U GamePad](https://github.com/ravensclawx/sunshine-gamepad) (Windows and Linux).

**Stream** (press **-**): programs on your computer use the GamePad as their screen and controller, with nothing to install
on it. [Cemu](https://github.com/ravensclawx/cemu-gamepad), [melonDS](https://github.com/ravensclawx/melonds-gamepad) and
[Azahar](https://github.com/ravensclawx/azahar-gamepad) for Windows and Linux do, as the Wii U's own GamePad or the DS's and the
3DS's touch screen; Cemu and Azahar take amiibo from its NFC touchpoint. Your own programs can too:
[libwupstream](libwupstream).

Write your own with [libwup](libwup): `kit = yes` in an app's `app.cfg` gives it the menu's look.

## Quick start

Needs LLVM (`clang`, `ld.lld`), Python 3 with Pillow, meson and ninja.

```
make -C kernel                                              # the kernel -> kernel/build/kernel.bin
cd libwup && python3 tools/wupbuild.py examples/hello      # an app -> build/apps/hello_world.wup
python3 tools/wuplink.py build/apps/hello_world.wup         # send it to the pad (press Y in the Homebrew Menu first)
cd ../menu && python3 ../libwup/tools/wupbuild.py app  # the menu itself
python3 tools/mkflash.py DUMP.bin build/emu.bin             # wup-homebrew in a copy of your pad's flash: try it in wup-emu
```

## Custom additions in this workspace

In addition to upstream `wup-homebrew 2.10.1` (now versioned `2.10.8` in this custom edition), this workspace includes:
- **100% French / English Homebrew Menu with 9 Folders (`v2.10.8`)**: automatic AZERTY / QWERTY on-screen keyboard, **3-way home layout** (**Grid / List / Folders**) toggled via **`ZR`** on Home, Quick Menu (`H`/`ZL`), or *Settings > Appearance*. The **Folders** view shows all **9 color-coded directories** (*Games, Mini-games, Shareware, Softwares, Utilities, System, Dev-Tools, Multimedia, Freeware*) in a single 3×3 grid with a **top-right colored circular app-count badge**, per-app folder reassignment (`Y` inside folders or via Web UI, saved in `/config/folders.txt`), **48-app limit** (`APPS_MAX = 48`) with dynamic slot-by-path icon caching, 6 accent colors, favorites (`L`), **Resume Last App** history, **Quick Menu overlay (`HOME`/`ZL`)**, **integrated Flash File Explorer** with **24-bit BMP photo viewer** & `.wup` launch, **Multi-profile Wi-Fi** (up to 6 saved networks), sort by name/size (`R`), battery percentage, haptic feedback, auto-sleep, Sensor Bar IR toggle, **Smart HOME LED**, **NFC / Amiibo Reader & dump** (`/nfc/`), **Hardware Test** diagnostic screen with **live 640×480 Camera preview & BMP photo capture** (`/photos/`), and enriched **TV Remote** (Philips RC-5, Panasonic Kaseikyo, Flipper `.ir` export/import in `/remotes/`).
- **Touch screen enabled by default** across all menu screens (no dead zones on badges; toggleable in *Appearance*, always active on keyboard, diagnostic, PC update and TV remote).
- **Safe PC Wi-Fi Update UI**: *Settings > System > Receive PC Update* opens TCP port `28802` only while on that screen (no need to keep Developer Mode enabled), switches to a full-screen **PC Update** progress screen (Prepare / Install / Verify, HOME LED indicator, Power Off button + 3 s auto power-off), and shows a `>_` indicator in the top bar while connected to **WUP Manager** (`../WUP Manager.exe`).
- **Ultra-fast & reliable Wi-Fi flashing (~19 s)**: fixed lwIP `LOCK_TCPIP_CORE()` stall, coalesced TCP replies, probe guard + on-pad `fcrc` sector CRC32 command in `menu/app/dbgsrv.c` (~1.5 KB vs 1.34 MB during prep/verify), `TCP_NODELAY` in `wupmon.py`, automatic unchanged-kernel skip and TCP reconnect in `menu/tools/install.py`.
- **Modernized Embedded HTTP/1.1 Web Console (`menu/app/httpd.c`, TCP port 80, `v2.10.8`)**: Dark/Light dashboard over HTTP/1.1 Keep-Alive (6 slots, graceful `ST_CLOSING`), 3 tabs (*Apps & Folders*, *Install `.wup`*, *Flash Explorer*), live telemetry strip, interactive **9-folder filter grid with colored count badges**, live search, **1-click per-app folder reassignment** (`POST /api/folder`) & deletion, multi-`.wup` drag-and-drop queue with speed (`KB/s`) & target folder selection, and breadcrumb Flash file browser with `.bmp`/`.png` preview.
- **Custom OTA Releases Manager & 9-Folder App Store (`https://freelance-addons.net/wup/`)**: *Software Update* parses `releases.json` (GitHub `/releases` format), lists all versions (*New / Installed / Older*) with release notes and free upgrade/downgrade installation; *App Store* (`+ Store`) displays the same **9 color-coded folders** with top-right count badges & update indicators, fast per-folder lazy icon loading (`L` for All Apps), automatic folder assignment on install, and includes both `https://freelance-addons.net/wup/store` (**33 apps** across all **9/9 folders**) and upstream `ravensclawx.github.io` by default.
- **33 standalone `.wup` apps (`apps/`) organized across all 9 folders**:
  - **Shareware (7)**: **DOOM (Episode 1 Shareware)** (`apps/doom/`, `doomgeneric` + OPL2 AdLib/DMX SFX), **Heretic (Episode 1 Shareware v1.2)** (`apps/heretic/`, Chocolate Heretic + `DPAK` + OPL2/DMX SFX), **Wolfenstein 3D (Episode 1 Shareware v1.4 `.wl1`)** (`apps/wolf3d/`, full **Wolf4SDL** port), **Blake Stone: Aliens of Gold (Episode 1 Shareware v3.0 `.BS1`)** (`apps/bstone/`, **Blake4SDL** with LRU `VSWAP` streaming, `BPAK`, textured floors/ceilings & OPL2/PCM audio), **Raptor: Call of the Shadows (Shareware v1.2)** (`apps/raptor/`, Apogee shoot'em up with `BPAK` streaming, OPL2/DMX audio, stylus flight & stick controls), **Commander Keen 4** (`apps/keen4/`, standalone **Omnispeak** port), and **Jazz Jackrabbit (Episode 1 Shareware)** (`apps/jazz/`, **OpenJazz** port).
  - **Freeware (3)**: **Tyrian 2000** (`apps/tyrian/`, full **OpenTyrian** Freeware port with OPL2 music & stylus/stick controls), **Prince of Persia** (`apps/pop/`, **SDLPoP** with integer `dbopl` OPL2 synth), and **Micropolis (SimCity Classic GPLv3)** (`apps/micropolis/`, authentic 1989 C engine with stylus UI, 18 tools, 8 scenarios, 22 WAV SFX, minimap, overlays & 3 Flash save slots).
  - **Games (5)**: **Fruit Ninja**, **Mini Golf**, **Air Hockey 2J & Pong**, **Rhythm Pad**, and **Tower Defense**.
  - **Mini-games (11)**: **2048 GamePad**, **Breakout**, **Stylus Minesweeper**, **Flappy Pad**, **Connect 4 & Tic-Tac-Toe**, **Simon Says** (mic blow & shake), **Snake GamePad**, **Space Invaders**, **Stylus Sudoku**, **Tetris GamePad**, and **Tilt Maze**.
  - **Multimedia (2)**: **Piano / Synth** (48 kHz polyphonic stylus synthesizer + oscilloscope) and **Sketchpad** (stylus drawing + BMP export).
  - **Utilities (2)**: **Desk Clock / Charging Stand** (night mode + live Wi-Fi HTTPS local weather) and **HelioTrack S3 v3.2 PRO** (`apps/heliotrack/`, full Wi-Fi SCADA/HMI console for an Arduino Nano ESP32-S3-R8 Dual-Axis Solar Tracker with ST7920 128×64 6× mirror, fullscreen zoomable Solar Compass & MPU-6050 Artificial Horizon, actuator jog pad, multi-scale 10m/1h/6h shaded charts with cursor inspection + NTP CSV export, NVS/GPS Astro config, 20-event ESP32 log + persistent local alarm journal + Free Mobile SMS, 1-click multi-IP favorites, hardware diagnostics, and 24/7 auto eco-night dimming).
  - **Softwares (1)**: **Calc Pro** (`apps/calcpro/`, tactile Scientific, 32-bit Programmer HEX/DEC/OCT/BIN & Electronics 4-band Resistor / Ohm's Law / E24 LED calculator).
  - **System (1)**: **WUP System Monitor** (`apps/sysmon/`, live battery curve & quick hardware controls, 8 MB Flash analyzer, 7-pattern full-screen LCD dead-pixel tester & 9-axis sensor telemetry).
  - **Dev-Tools (1)**: **Net Sensor Lab** (`apps/devlab/`, non-blocking `/24` Wi-Fi LAN scanner, 10-port TCP scanner & continuous Ping latency chart, 48 kHz Microphone Oscilloscope & 2D Spirit Level / 3-axis IMU plotter).

## Notes

- Only GamePad firmware LVC rev 7677 (`NR4_12_20140805_release`, Nintendo's last) is supported.
- No Nintendo code or firmware is included. At start-up the kernel reads two things from the pad's own firmware
  bank: the Wi-Fi radio's firmware (Broadcom's, which runs inside the radio chip) and the settings of its board. The
  display and sound start-up replays the register values the stock firmware writes (`kernel/src/fw_init.c`,
  `fw_audio.c`, recorded in the emulator). The emulator and the install tools need dumps of your own pad, kept outside
  the repository (`wup-firmware/` next to these folders is ignored, or `WUP_FIRMWARE=path`).

## Licence

**GPL-3.0-or-later** ([LICENSE](LICENSE)): the kernel, libwup, menu and wup-emu. Apps built with libwup are
therefore GPL too. `installer` is GPL-2.0-or-later, like DRXUtil, which it is built on.

Third-party code is fetched by the builds, not kept here, each under its own licence (`libwup/tools/deps.py`):
BearSSL, jsmn and picohttpparser (MIT), LVGL (MIT), littlefs (BSD-3-Clause), lwIP (BSD-3-Clause), picolibc (BSD),
tinf (zlib). Kept here with their own licences: the Inter fonts (SIL OFL 1.1), Hello World's icon (Twemoji,
CC-BY 4.0); App Store's and Software Update's icons are drawn with Font Awesome Free symbols (CC-BY 4.0,
fontawesome.com).
