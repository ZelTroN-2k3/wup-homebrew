# wup-moonlight

**Moonlight on the Wii U GamePad**, for [wup-homebrew](https://github.com/ravensclawx/wup-homebrew): play your
computer's games on the GamePad, streamed by [Sunshine for the Wii U GamePad](https://github.com/ravensclawx/sunshine-gamepad).
Its look is [Moonlight TV](https://github.com/mariotaku/moonlight-tv)'s.

Get it from the Homebrew Menu's **App Store** (+). On your computer, install
[Sunshine for the Wii U GamePad](https://github.com/ravensclawx/sunshine-gamepad/releases) (Windows or Linux).

- **Your computer** appears by itself when Sunshine is open on the same Wi-Fi network (or choose **Add Computer**
  and enter its IP address). Choose it and pair: enter the PIN it shows in Sunshine's web page.
- **Your games** show with their box art. Steam games are added by Sunshine itself.
- **Playing:** the GamePad is the controller, its touch screen the mouse, and the sound plays on it.
- **HOME** during a game: Resume, Quit Game (closes the game), or Disconnect (it keeps running: choose it again to
  go back to it).

| | |
|---|---|
| D-pad, left stick | choose |
| A | open, play |
| B | back |

## How it's made

- **The launcher:** Moonlight TV's layout, drawn with LVGL, its images from Moonlight TV (`tools/mkimages.py`).
- **GameStream** (`src/gs.c`): pairing with a PIN, the computer's games and their covers, launching and quitting,
  over HTTPS with BearSSL; secure sessions are kept and resumed, the games and covers saved on the GamePad.
- **The stream:** wup-homebrew's Streamer, carried in the app (`tools/mkstream.py`). A launch asks Sunshine to send
  the game to the GamePad (`wupstream=1`); when it ends, the Streamer comes back here.
- **Finding computers:** mDNS (`_nvstream._tcp`, `src/pad.c`).

## Build

With [wup-homebrew](https://github.com/ravensclawx/wup-homebrew) checked out next to this folder:

```
python3 ../wup-homebrew/libwup/tools/wupbuild.py .     # -> build/apps/moonlight.wup
```

## Licence

GPL-3.0 ([LICENSE](LICENSE)), as Moonlight TV, whose images it uses.
