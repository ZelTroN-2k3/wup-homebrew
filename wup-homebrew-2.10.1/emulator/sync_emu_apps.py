#!/usr/bin/env python3
"""Create/update emulator/emu_flash.bin (32 MiB virtual flash with an 8 MiB littlefs partition at Lang2)
and incrementally sync only new or modified files from:
  - emulator/apps/*.wup -> /apps/<name>/<name>.wup
  - emulator/apps_fs/** -> /<relative path> (e.g. /apps/doom/doom1.wad, /roms/...)
Pass --reset to reformat the 8 MiB littlefs partition from scratch."""
import glob, json, os, shutil, struct, subprocess, sys

EMU_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(EMU_DIR)
APPS_DIR = os.path.join(EMU_DIR, 'apps')
FS_DIR = os.path.join(EMU_DIR, 'apps_fs')
FLASH_PATH = os.path.join(EMU_DIR, 'emu_flash.bin')
MANIFEST_PATH = os.path.join(EMU_DIR, '.emu_flash_files.json')
EE_PATH = os.path.join(EMU_DIR, 'uic_eeprom.bin')
FSIMAGE = os.path.join(ROOT, 'build-vs2022', 'emulator', 'Release', 'fsimage.exe')
HELLO_SRC = os.path.join(ROOT, 'libwup', 'build', 'apps', 'hello_world.wup')


def ensure_eeprom():
    """Ensure emulator/uic_eeprom.bin has byte 0x1356 (offset 0x356) = 0 (Lang1 active -> Lang2 free for littlefs)."""
    if os.path.isfile(EE_PATH):
        data = bytearray(open(EE_PATH, 'rb').read())
        if len(data) == 0x800 and data[0x356] > 1:
            data[0x356] = 0
            open(EE_PATH, 'wb').write(data)
            print('Patched uic_eeprom.bin selector (0x1356 -> 0)')


def ensure_flash(reset=False):
    if reset or not os.path.isfile(FLASH_PATH) or os.path.getsize(FLASH_PATH) != (32 << 20):
        img = bytearray(b'\xff' * (32 << 20))
        struct.pack_into('<I', img, 0x900000, 1)  # Lang1 marker so libwup/src/fs.c mounts Lang2
        open(FLASH_PATH, 'wb').write(img)
        print('Created 32 MiB virtual flash:', FLASH_PATH)
        return True
    with open(FLASH_PATH, 'r+b') as f:
        f.seek(0x900000)
        n = struct.unpack('<I', f.read(4))[0]
        if not (1 <= n <= 1024):
            f.seek(0x900000)
            f.write(struct.pack('<I', 1))
    return False


def collect_entries():
    entries = []
    for p in sorted(glob.glob(os.path.join(APPS_DIR, '*.wup'))):
        stem = os.path.splitext(os.path.basename(p))[0]
        entries.append((f'/apps/{stem}/{stem}.wup', p))
    if os.path.isdir(FS_DIR):
        for dp, _, fns in os.walk(FS_DIR):
            for fn in sorted(fns):
                full = os.path.join(dp, fn)
                rel = os.path.relpath(full, FS_DIR).replace('\\', '/')
                entries.append(('/' + rel, full))
    return entries


def main():
    reset = '--reset' in sys.argv[1:]
    os.makedirs(APPS_DIR, exist_ok=True)
    os.makedirs(FS_DIR, exist_ok=True)
    if not glob.glob(os.path.join(APPS_DIR, '*.wup')) and os.path.isfile(HELLO_SRC):
        shutil.copy2(HELLO_SRC, os.path.join(APPS_DIR, 'hello_world.wup'))

    ensure_eeprom()
    fresh = ensure_flash(reset=reset)
    entries = collect_entries()

    prev = {}
    need_initial_reset = False
    if not fresh and not reset and os.path.isfile(MANIFEST_PATH):
        try:
            prev = json.load(open(MANIFEST_PATH, encoding='utf-8'))
        except Exception:
            prev = {}
    elif not fresh and not reset:
        # First run after upgrade to incremental manifest: reformat cleanly once so CoW never overflows
        need_initial_reset = True

    cur = {}
    to_write = []
    for dest, src in entries:
        st = os.stat(src)
        sig = [st.st_size, int(st.st_mtime)]
        cur[dest] = sig
        if fresh or reset or need_initial_reset or prev.get(dest) != sig:
            to_write.append((dest, src))

    if not to_write:
        return

    # If a very large existing file changed (> 2 MiB), littlefs CoW overwrite can exceed 8 MiB -> reformat cleanly
    need_format = fresh or reset or need_initial_reset
    if not need_format:
        overwriting_big = any(dest in prev and cur[dest][0] > (2 << 20) for dest, _ in to_write)
        if overwriting_big:
            need_format = True
            to_write = entries

    args = [FSIMAGE, FLASH_PATH]
    if need_format:
        args.append('--format')
    for dest, src in to_write:
        args.append(f'{dest}={src}')
    subprocess.run(args, check=True)
    json.dump(cur, open(MANIFEST_PATH, 'w', encoding='utf-8'), indent=2)


if __name__ == '__main__':
    main()
