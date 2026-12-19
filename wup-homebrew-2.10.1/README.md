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

In addition to upstream `wup-homebrew 2.10.1` (now versioned `2.10.7` in this custom edition), this workspace includes:
- **100% French / English Homebrew Menu** with automatic AZERTY / QWERTY on-screen keyboard, grid/list home layout (**24-icon cache**), 6 accent colors, favorites (`L`) & **Favorites-only filter (`ZR`)**, **Resume Last App** history, **Quick Menu overlay (`HOME`/`ZL`)**, **integrated Flash File Explorer** with **24-bit BMP photo viewer** & `.wup` launch, **Multi-profile Wi-Fi** (up to 6 saved networks with auto-fallback), sort by name/size (`R`), battery percentage, haptic feedback, auto-sleep, Sensor Bar IR toggle, **Smart HOME LED**, **NFC / Amiibo Reader & dump** (`/nfc/`), **Hardware Test** diagnostic screen with **live 640×480 Camera preview & BMP photo capture** (`/photos/`), and enriched **TV Remote** (Philips RC-5, Panasonic Kaseikyo, Flipper `.ir` export/import in `/remotes/`).
- **Touch screen enabled by default** across all menu screens (no dead zones on badges; toggleable in *Appearance*, always active on keyboard, diagnostic, PC update and TV remote).
- **Safe PC Wi-Fi Update UI**: *Settings > System > Receive PC Update* opens TCP port `28802` only while on that screen (no need to keep Developer Mode enabled), switches to a full-screen **PC Update** progress screen (Prepare / Install / Verify, HOME LED indicator, Power Off button + 3 s auto power-off), and shows a `>_` indicator in the top bar while connected to **WUP Manager** (`../WUP Manager.exe`).
- **Ultra-fast & reliable Wi-Fi flashing (~19 s)**: fixed lwIP `LOCK_TCPIP_CORE()` stall, coalesced TCP replies, probe guard + on-pad `fcrc` sector CRC32 command in `menu/app/dbgsrv.c` (~1.5 KB vs 1.34 MB during prep/verify), `TCP_NODELAY` in `wupmon.py`, automatic unchanged-kernel skip and TCP reconnect in `menu/tools/install.py`.
- **Embedded HTTP/1.1 Web Interface (`menu/app/httpd.c`, TCP port 80)**: HTTP/1.1 Keep-Alive (6 slots, graceful `ST_CLOSING`, enlarged lwIP TCP pools `32`/`10`), open `http://<GamePad-IP>` from any PC or phone browser (with Wii U favicon) to view live GamePad status, multi-file drag-and-drop install `.wup` apps, and browse/preview `.bmp`/download/upload/delete files on littlefs.
- **Custom OTA Releases Manager & App Store (`https://freelance-addons.net/wup/`)**: *Software Update* parses `releases.json` (GitHub `/releases` format), lists all versions (*New / Installed / Older*) with release notes and free upgrade/downgrade installation; *App Store* includes both `https://freelance-addons.net/wup/store` (**20 apps**) and upstream `ravensclawx.github.io` by default, with **v2.10.7 RAM & icon reliability fixes** (`wup_thread_join` freeing the 128 KB job stack immediately, mutual Home/Store icon freeing, `lv_image_cache_drop` reclaiming 64 KB, and 3× automatic HTTPS icon retries).
- **21 standalone `.wup` apps (`apps/`)**:
  - **20 public Store apps**: **Wolfenstein 3D (Episode 1 Shareware v1.4, `.wl1` only)** (`apps/wolf3d/`, full **Wolf4SDL** port on `libwup` with self-extracting `.wl1` bundle in a single 738 KB `.wup`, `large = yes`, 8-bit screen with 3 aspect modes, 48 kHz AdLib OPL2 + digitized voices, dual-stick FPS controls, haptic rumble & persistent saves), **Sketchpad** (stylus drawing + BMP export), **Desk Clock / Charging Stand** (night mode + **live Wi-Fi HTTPS local weather** via *ipwho.is* & *Open-Meteo*), **Piano / Synth** (2-octave 4-voice 48 kHz real-time stylus synthesizer with 4 instruments & live oscilloscope), and 16 games with **48 kHz synthesized SFX (`apps/common/sfx.h`, `draw2d.h`)**: **2048 GamePad**, **Stylus Minesweeper**, **Tetris GamePad**, **Snake GamePad**, **Tilt Maze** (accelerometer/gyro), **Breakout** (stylus/stick/gyro), **Connect 4 & Tic-Tac-Toe** (1P AI / 2P), **Stylus Sudoku** (pencil notes & hints), **Space Invaders**, **Flappy Pad**, **Fruit Ninja** (stylus katana slicing + gyro Focus slow-mo), **Mini Golf** (9-hole slingshot maze with sand, water, bumpers, slopes & portals), **Air Hockey 2J & Pong** (2P local dual-stick/buttons/touch or 1P vs AI), **Rhythm Pad** (real-time 48 kHz polyphonic synth, 4 tracks 112–164 BPM, 4 pads & beat-synced HOME LED), **Simon Says** (4 modes including *GamePad Challenge* with **mic blow** & **motion shake**), and **Tower Defense** (stylus strategy, 3 maps, 4 upgradeable towers, 15 waves & Bosses).
  - **HelioTrack S3 v3.0 PRO (`apps/heliotrack/`, private `store = no`)**: full Wi-Fi SCADA/HMI console for an **Arduino Nano ESP32-S3-R8 Dual-Axis Solar Tracker** (borderless dot-matrix **ST7920 128×64** live mirror with tap-to-zoom **6× fullscreen**, Solar Compass & MPU-6050 Horizon, manual actuator jog pad with 400 ms dead-man & INA226 4.5 A gauge, live **120-point SCADA Charts + CSV export**, NVS config & GPS Astro editor, 20-event log & Free Mobile SMS status/test, 3 HMI themes, Pupitre safety lock, 3 m Wall Kiosk mode, dynamic alarm banner, and 48 kHz sound effects).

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
