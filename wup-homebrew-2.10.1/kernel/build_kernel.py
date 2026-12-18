#!/usr/bin/env python3
"""Cross-platform kernel builder (Windows/Linux/macOS, mirrors kernel/Makefile without requiring GNU make)."""
import glob, os, subprocess, sys

KDIR = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(KDIR)
sys.path.insert(0, os.path.join(ROOT, 'libwup', 'tools'))
import paths, deps  # noqa: E402


def main():
    deps.fetch('zlib')
    os.chdir(KDIR)
    os.makedirs('build', exist_ok=True)
    zlib = os.path.join('..', 'libwup', 'third_party', 'zlib')
    clang = paths.tool('clang')
    lld = paths.LD
    objcopy = paths.OBJCOPY
    cflags = [
        '--target=armv5te-none-eabi', '-mcpu=arm926ej-s', '-marm', '-mfloat-abi=soft',
        '-O2', '-g', '-ffreestanding', '-fno-common', '-ffunction-sections', '-fdata-sections',
        '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers',
        '-std=gnu11', '-Isrc', '-Isrc/compat', '-I' + zlib, '-DZ_SOLO', '-DNO_GZIP',
    ]
    zsrc = [os.path.join(zlib, f) for f in ('inflate.c', 'inffast.c', 'inftrees.c', 'zutil.c', 'adler32.c')]
    srcs = sorted(glob.glob(os.path.join('src', '*.c'))) + zsrc
    objs = [os.path.join('build', 'start.o')]
    subprocess.run([clang] + cflags + ['-c', os.path.join('src', 'start.S'), '-o', objs[0]], check=True)
    for s in srcs:
        o = os.path.join('build', os.path.splitext(os.path.basename(s))[0] + '.o')
        subprocess.run([clang] + cflags + ['-c', s, '-o', o], check=True)
        objs.append(o)
    elf = os.path.join('build', 'kernel.elf')
    bin_out = os.path.join('build', 'kernel.bin')
    subprocess.run([lld, '-T', os.path.join('src', 'link.ld'), '--gc-sections', '-o', elf] + objs, check=True)
    subprocess.run([objcopy, '-O', 'binary', elf, bin_out], check=True)
    print('kernel.bin: %d KB (%d bytes)' % (os.path.getsize(bin_out) >> 10, os.path.getsize(bin_out)))


if __name__ == '__main__':
    main()
