#!/usr/bin/env python3
"""Moonlight onto a GamePad running the Homebrew Menu (Developer Mode and File Sharing on), and started there: the
.wup by FTP into /apps/moonlight/, then started by calling the menu's own code through its debug server (port 28802). The
menu running there must be the one built in the wup-homebrew checkout next to this one: its code is compared first,
and nothing is called if it differs.
    python3 tools/run_on_pad.py PAD_IP [build/apps/moonlight.wup]"""
import ftplib, io, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); APP = os.path.dirname(HERE)
HB = os.path.join(os.path.dirname(os.path.dirname(APP)), 'wup-homebrew')
sys.path.insert(0, os.path.join(HB, 'libwup', 'tools'))
from wupmon import WupMon

ip = sys.argv[1]; wup = sys.argv[2] if len(sys.argv) > 2 else os.path.join(APP, 'build', 'apps', 'moonlight.wup')
elf = os.path.join(HB, 'libwup', 'build', 'apps', 'homebrew_menu', 'app.elf')
syms = {p[2]: int(p[0], 16) for p in (l.split() for l in subprocess.run(['llvm-nm', elf], capture_output=True, text=True).stdout.splitlines()) if len(p) == 3}
entry = {p[7]: int(p[1], 16) for p in (l.split() for l in subprocess.run(['llvm-readelf', '-s', elf], capture_output=True, text=True).stdout.splitlines()) if len(p) == 8 and p[3] == 'FUNC'}   # (bit 0: Thumb)
import tempfile
with tempfile.TemporaryDirectory() as t:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.text', elf, os.path.join(t, 'text')], check=True)
    text = open(os.path.join(t, 'text'), 'rb').read()
taddr = next(int(l.split()[3], 16) for l in subprocess.run(['llvm-objdump', '-h', elf], capture_output=True, text=True).stdout.splitlines() if ' .text ' in l)

m = WupMon(port='tcp:' + ip)
for name in ('menu_start', 'ui_step', 'menu_poll'):
    a = syms[name] & ~1
    if m.read(a, 48, progress=False) != text[a - taddr:a - taddr + 48]:
        sys.exit('the menu on the GamePad is not this build (%s differs): install it, or start Moonlight by hand' % name)

f = ftplib.FTP(ip, timeout=20); f.login()
try: f.mkd('/apps/moonlight')
except ftplib.error_perm: pass
data = open(wup, 'rb').read()
f.storbinary('STOR /apps/moonlight/moonlight.wup', io.BytesIO(data))
size = f.size('/apps/moonlight/moonlight.wup'); f.quit()
if size != len(data): sys.exit('upload incomplete: %s of %d bytes' % (size, len(data)))
path = b'/apps/moonlight/moonlight.wup\0'
buf = syms['kb_text']                                  # (the menu's keyboard text: free while nothing is typed)
for i, b in enumerate(path): m.cmd('w8 0x%x 0x%x' % (buf + i, b))
# menu_start() refuses while this debug connection is open (it guards installs over it): what it does after that
# check, done here: the app staged (libwup's wup_exec), then the menu's hand-off, which ends its loop
for name in ('wup_exec', 'handoff'):
    a = syms[name] & ~1
    if m.read(a, 48, progress=False) != text[a - taddr:a - taddr + 48]: sys.exit('%s differs: not called' % name)
r0, _ = m.call(entry['wup_exec'], buf, 0)
if r0: sys.exit('the menu could not stage it (wup_exec %d)' % (r0 - (1 << 32) if r0 >> 31 else r0))
m.call(entry['handoff'])
print('uploaded %d KB; starting' % (len(data) >> 10))
