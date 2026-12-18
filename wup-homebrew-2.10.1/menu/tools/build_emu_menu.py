#!/usr/bin/env python3
"""Build an emulator-only Homebrew Menu (.wup) with WUP_EMU_TOUCH enabled so mouse clicks work everywhere in wup-emu.
The stock binary (build/apps/homebrew_menu.wup, used for UART flashing on a real GamePad) is untouched."""
import os, sys

MENU_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(MENU_DIR)
os.chdir(MENU_DIR)
sys.path.insert(0, os.path.join(ROOT, 'libwup', 'tools'))
import wupbuild, wupack, paths  # noqa: E402

_orig_build = wupbuild.build


def _build_with_touch(srcs, name, *args, **kwargs):
    # args[2] is `defines`
    args = list(args)
    args[2] = list(args[2]) + ['WUP_EMU_TOUCH']
    return _orig_build(srcs, name, *args, **kwargs)


wupbuild.build = _build_with_touch
code, name, author, version, icon, description = wupbuild.build_app(os.path.join(MENU_DIR, 'app'))
data = wupack.pack(code, name, author, version, icon, description)
out = os.path.join(paths.apps_out(), 'homebrew_menu_emu.wup')
open(out, 'wb').write(data)
print('%s (%d KB)' % (out, len(data) >> 10))
