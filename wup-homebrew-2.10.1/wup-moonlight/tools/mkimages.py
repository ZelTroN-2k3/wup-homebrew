#!/usr/bin/env python3
"""Moonlight TV's images (src/app/res/img in mariotaku/moonlight-tv, GPL-3.0), for LVGL: src/images.c. Run once; the output is
committed. The logo: ARGB8888; the default cover: RGB565, at the size the grid shows it."""
import os, sys
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); APP = os.path.dirname(HERE)
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser('~/Development/build/work/tmp/ml/moonlight-tv/src/app/res/img')
COVER_W, COVER_H = 136, 181
out = ['/* tools/mkimages.py made it: Moonlight TV\'s logo and default cover (GPL-3.0). */', '#include "wup_lvgl.h"', '']
def emit(name, data, w, h, cf, stride):
    out.append('static const uint8_t %s_px[%d] = {' % (name, len(data)))
    for i in range(0, len(data), 24): out.append('    ' + ','.join(str(b) for b in data[i:i + 24]) + ',')
    out.append('};')
    out.append('const lv_image_dsc_t %s = { .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = %s, .w = %d, .h = %d, .stride = %d }, .data_size = %d, .data = %s_px };' % (name, cf, w, h, stride, len(data), name))
logo = Image.open(os.path.join(SRC, 'moonlight.png')).convert('RGBA').resize((36, 36), Image.LANCZOS)
d = bytearray()
for r, g, b, a in logo.getdata(): d += bytes((b, g, r, a))
emit('img_logo', bytes(d), 36, 36, 'LV_COLOR_FORMAT_ARGB8888', 36 * 4)
cov = Image.open(os.path.join(SRC, 'defcover.png')).convert('RGB').resize((COVER_W, COVER_H), Image.LANCZOS)
d = bytearray()
for r, g, b in cov.getdata():
    v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3; d += bytes((v & 255, v >> 8))
emit('img_cover', bytes(d), COVER_W, COVER_H, 'LV_COLOR_FORMAT_RGB565', COVER_W * 2)
open(os.path.join(APP, 'src', 'images.c'), 'w').write('\n'.join(out) + '\n')
print('src/images.c')
