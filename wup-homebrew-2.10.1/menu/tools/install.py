#!/usr/bin/env python3
"""wup-homebrew onto a pad running the Homebrew Menu over Wi-Fi (Settings > System > Receive PC Update, or Developer Mode).

    WUP_PORT=tcp:192.168.1.50 python3 tools/install.py

What tools/mkflash.py patches() lists, in its order: the menu and the kernel (each header erased first, written last),
the early hook, v1's hook undone, and last the 4-byte branch to the early hook.
- Uses on-pad CRC32 (`fcrc`) when supported so Prep & Verify transfer ~1.5 KB instead of 1.3 MB over 5 GHz Wi-Fi.
- On older menus without `fcrc`, only reads the ~3 partial Product1 sectors + headers (skipping unchanged kernel),
  relying on dbgsrv's per-sector on-pad flash_read + memcmp verification after every `fw` write."""
import os, sys, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import paths
from wupmon import WupMon, MonError
import mkflash


def main():
    port = os.environ.get('WUP_PORT')
    if not port: sys.exit(__doc__)
    if not os.path.isfile(mkflash.KERNEL): sys.exit('no kernel: make -C ../kernel')
    if not os.path.isfile(mkflash.MENU): sys.exit('no menu: python3 ../libwup/tools/wupbuild.py app')
    m = WupMon(port, timeout=8.0)
    has_upd = True
    has_fcrc = True

    def reconnect():
        nonlocal m
        try:
            if m.tcp: m.s.sock.close()
        except Exception:
            pass
        m = WupMon(port, timeout=8.0)

    def ui_upd(phase, done=0, total=0, addr=0):
        nonlocal has_upd
        if not has_upd: return
        try:
            m.cmd('upd %s %d %d 0x%x' % (phase, done, total, addr))
        except MonError as e:
            if 'unknown command' in str(e):
                has_upd = False

    read_chunk = int(os.environ.get('WUP_READ_CHUNK', '256') or '256')
    if read_chunk not in (128, 256, 512, 1024, 4096): read_chunk = 256

    def rd(a, n):
        out = bytearray()
        for o in range(0, n, read_chunk):
            k = min(read_chunk, n - o)
            for attempt in range(5):
                try:
                    out += m.flash(a + o, k, progress=False)
                    break
                except (MonError, OSError):
                    if attempt == 4: raise
                    reconnect()
        return bytes(out)

    def fcrc_batch(start_sector, count):
        nonlocal has_fcrc
        for attempt in range(4):
            try:
                return m.flash_crcs(start_sector, count)
            except MonError as e:
                if 'unknown command' in str(e):
                    has_fcrc = False
                    return None
                if attempt == 3: raise
                reconnect()
            except OSError:
                if attempt == 3: raise
                reconnect()

    def wr(s, data):
        for attempt in range(5):
            try:
                m.flash_write(s, data)
                return
            except (MonError, OSError):
                if attempt == 4: raise
                reconnect()

    ui_upd('prep', 0, 0)
    plan = mkflash.patches(rd)

    # Probe fast on-pad CRC32 support once
    fcrc_batch(mkflash.KMENU_HDR, 1)

    # Identify sectors that belong exclusively to wup-homebrew slots (full 4 KB writes, padded with 0xFF)
    # vs partial sectors inside Product1 firmware (must always be read-modify-written).
    def is_slot_sector(s):
        return (mkflash.KMENU_HDR <= s < mkflash.KMENU_END) or (mkflash.SYS_HDR <= s < mkflash.SYS_END)

    # Compute final target bytes for every touched sector, and determine which partial sectors must be read
    partial_sectors = []
    slot_sectors = []
    seen = set()
    for addr, data in plan:
        for s in range(addr & ~0xfff, addr + len(data), 0x1000):
            if s not in seen:
                seen.add(s)
                if is_slot_sector(s): slot_sectors.append(s)
                else: partial_sectors.append(s)

    # Always read the ~3 partial Product1 sectors in full
    pad = {}
    pad_crc = {}
    n_prep = len(partial_sectors) + len(slot_sectors)
    prep_done = 0
    for s in partial_sectors:
        b = bytearray(rd(s, 0x1000))
        pad[s] = b
        pad_crc[s] = zlib.crc32(b) & 0xffffffff
        prep_done += 1
        print('\r  Reading %d / %d sectors' % (prep_done, n_prep), end='', flush=True)
        ui_upd('prep', prep_done, n_prep, s)

    # Check existing slot sectors: via fast `fcrc` (16 sectors per tiny packet), or header check on legacy menus
    kernel_same = False
    if has_fcrc:
        # Group consecutive slot sectors into batches of up to 16
        sorted_slots = sorted(slot_sectors)
        i = 0
        while i < len(sorted_slots):
            j = i + 1
            while j < len(sorted_slots) and j - i < 16 and sorted_slots[j] == sorted_slots[j - 1] + 0x1000:
                j += 1
            crcs = fcrc_batch(sorted_slots[i], j - i)
            for k, crc in enumerate(crcs):
                pad_crc[sorted_slots[i + k]] = crc
            prep_done += (j - i)
            print('\r  Reading %d / %d sectors (fast CRC)' % (prep_done, n_prep), end='', flush=True)
            ui_upd('prep', prep_done, n_prep, sorted_slots[j - 1])
            i = j
    else:
        # Legacy pad without `fcrc`: check kernel header (16 B) so unchanged kernel skips all 30 sectors!
        k_hdr_want = next((d for a, d in plan if a == mkflash.SYS_HDR and len(d) == 0x1000), None)
        if k_hdr_want is not None and rd(mkflash.SYS_HDR, 16) == k_hdr_want[:16]:
            kernel_same = True
        prep_done = n_prep
        print('\r  Reading %d / %d sectors (quick mode)' % (prep_done, n_prep), end='', flush=True)
        ui_upd('prep', prep_done, n_prep, mkflash.KMENU_HDR)
    print()

    # Build exact ordered write sequence, skipping sectors whose CRC32 already matches
    # First compute final desired image of each slot sector so we know if a slot (menu or kernel) changed at all
    final_slot = {}
    for addr, data in plan:
        for s in range(addr & ~0xfff, addr + len(data), 0x1000):
            if not is_slot_sector(s): continue
            lo, hi = max(addr, s), min(addr + len(data), s + 0x1000)
            buf = final_slot.setdefault(s, bytearray(b'\xff' * 0x1000))
            buf[lo - s:hi - s] = data[lo - addr:hi - addr]

    def slot_unchanged(lo_s, hi_s):
        if kernel_same and lo_s == mkflash.SYS_HDR:
            return True
        if not has_fcrc:
            return False
        for s, buf in final_slot.items():
            if lo_s <= s < hi_s:
                if pad_crc.get(s) != (zlib.crc32(buf) & 0xffffffff):
                    return False
        return True

    menu_unchanged = slot_unchanged(mkflash.KMENU_HDR, mkflash.KMENU_END)
    kern_unchanged = slot_unchanged(mkflash.SYS_HDR, mkflash.SYS_END)

    # Build exact ordered list of (sector_addr, 4096-byte payload) writes to execute
    writes = []
    cur_crc = dict(pad_crc)
    cur_partial = {s: bytearray(b) for s, b in pad.items()}
    for addr, data in plan:
        if mkflash.KMENU_HDR <= addr < mkflash.KMENU_END and menu_unchanged:
            continue
        if mkflash.SYS_HDR <= addr < mkflash.SYS_END and kern_unchanged:
            continue
        for s in range(addr & ~0xfff, addr + len(data), 0x1000):
            lo, hi = max(addr, s), min(addr + len(data), s + 0x1000)
            if is_slot_sector(s):
                new = bytearray(b'\xff' * 0x1000)
                new[lo - s:hi - s] = data[lo - addr:hi - addr]
                nc = zlib.crc32(new) & 0xffffffff
                if has_fcrc and cur_crc.get(s) == nc:
                    continue
                writes.append((s, bytes(new)))
                cur_crc[s] = nc
            else:
                new = bytearray(cur_partial[s])
                new[lo - s:hi - s] = data[lo - addr:hi - addr]
                if new == cur_partial[s]:
                    continue
                writes.append((s, bytes(new)))
                cur_partial[s] = new
                cur_crc[s] = zlib.crc32(new) & 0xffffffff

    total_writes = len(writes)
    written = 0
    for s, payload in writes:
        ui_upd('write', written, total_writes, s)
        wr(s, payload)
        written += 1
        print('\r  Writing %d / %d sectors' % (written, total_writes), end='', flush=True)
    if total_writes:
        ui_upd('write', written, total_writes)
    print()

    # Final verification
    if has_fcrc:
        all_sectors = sorted(cur_crc.keys())
        n_ver = len(all_sectors)
        ui_upd('verify', 0, n_ver)
        i = 0
        while i < n_ver:
            j = i + 1
            while j < n_ver and j - i < 16 and all_sectors[j] == all_sectors[j - 1] + 0x1000:
                j += 1
            crcs = fcrc_batch(all_sectors[i], j - i)
            for k, got in enumerate(crcs):
                s = all_sectors[i + k]
                if got != cur_crc[s]:
                    ui_upd('err', i + k + 1, n_ver, s)
                    sys.exit('VERIFY CRC DIFFERS at 0x%x: install again' % s)
            print('\r  Verifying %d / %d sectors (fast CRC)' % (j, n_ver), end='', flush=True)
            ui_upd('verify', j, n_ver, all_sectors[j - 1])
            i = j
        print()
    else:
        # Every written `fw` sector was already read-back + memcmp verified inside dbgsrv.c;
        # double-check the menu & kernel headers + any modified partial sectors.
        written_set = {s for s, _ in writes}
        checks = [(mkflash.KMENU_HDR, final_slot[mkflash.KMENU_HDR][:20]),
                  (mkflash.SYS_HDR, final_slot[mkflash.SYS_HDR][:16])]
        for s in partial_sectors:
            if s in written_set:
                checks.append((s, bytes(cur_partial[s])))
        ui_upd('verify', 0, len(checks))
        for idx, (a, want) in enumerate(checks, 1):
            if rd(a, len(want)) != want:
                ui_upd('err', idx, len(checks), a)
                sys.exit('READ-BACK DIFFERS at 0x%x: install again' % a)
            print('\r  Verifying %d / %d checks' % (idx, len(checks)), end='', flush=True)
            ui_upd('verify', idx, len(checks), a)
        print()

    ui_upd('done', written, total_writes)
    print('Installed and verified (%d sectors). Power the pad off, then on holding A (or with Autoboot on): wup-homebrew; '
          'otherwise stock.' % written)


if __name__ == '__main__':
    main()
