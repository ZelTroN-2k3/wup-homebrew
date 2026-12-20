#!/usr/bin/env python3
"""wup-homebrew's Streamer (menu/stream, in a checkout of wup-homebrew next to this one), built and carried in the app:
build/stream_app.S (app.cfg's prebuild). Moonlight starts it with wup_exec_mem; it starts Moonlight again when it ends."""
import os, subprocess, sys, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); APP = os.path.dirname(HERE)
HB = next((d for d in (os.path.dirname(APP), os.path.join(os.path.dirname(APP), 'wup-homebrew'), os.path.join(os.path.dirname(os.path.dirname(APP)), 'wup-homebrew'))
           if os.path.isdir(os.path.join(d, 'libwup'))), None) or sys.exit('wup-homebrew: check it out next to this folder')
sys.path.insert(0, os.path.join(HB, 'libwup', 'tools'))
import wupbuild, wupack
out = os.path.join(APP, 'build'); os.makedirs(out, exist_ok=True)
data = wupack.pack(*wupbuild.build_app(os.path.join(HB, 'menu', 'stream')))
wup, s = os.path.join(out, 'stream.wup'), os.path.join(out, 'stream_app.S')
open(wup, 'wb').write(data)
text = '''/* tools/mkstream.py made it: wup-homebrew's Streamer, %d bytes, CRC %08x */
    .section .rodata.stream_wup, "a"
    .global stream_wup, stream_wup_size
    .balign 4
stream_wup:
    .incbin "%s"
    .balign 4
stream_wup_size:
    .word %d
''' % (len(data), zlib.crc32(data), wup.replace('\\', '/'), len(data))
if not os.path.exists(s) or open(s).read() != text: open(s, 'w').write(text)
