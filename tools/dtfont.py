#!/usr/bin/env python3
"""Convert Atkinson Hyperlegible (OFL) into compact anti-aliased (4-bit) bitmap
fonts for the Dude Tested NanoVNA firmware.

Output: dt_fonts.c / dt_fonts.h  (C tables used by vna_modules/dt_gfx.c)

Character codes: 0x20..0x7E ASCII, plus
  0x7F  Ohm sign   (from DejaVu Sans, Atkinson has none)
  0x80  middle dot
  0x81  minus sign
  0x84  star, for ratings (from DejaVu Sans)
  0x82  degree
  0x83  en dash
The converted bitmaps are a modified version of the fonts, so per the
SIL Open Font License they are not called "Atkinson Hyperlegible".
"""
import sys
from PIL import Image, ImageDraw, ImageFont

import os
# Atkinson Hyperlegible TTFs: set ATK_DIR, or put them in ./fontwork
_ATK_DIR = os.environ.get('ATK_DIR', 'fontwork')
ATK = {400: os.path.join(_ATK_DIR, 'atkinson-400.ttf'), 700: os.path.join(_ATK_DIR, 'atkinson-700.ttf')}
_DEJ_SYS = {400: '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 700: '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'}
_DEJ_LOC = {400: os.path.join(_ATK_DIR, 'DejaVuSans.ttf'), 700: os.path.join(_ATK_DIR, 'DejaVuSans-Bold.ttf')}
DEJAVU = {w: _DEJ_SYS[w] if os.path.exists(_DEJ_SYS[w]) else _DEJ_LOC[w] for w in (400, 700)}
EXTRA = {
    0x7F: ('Ω', 'dejavu'), 0x80: ('·', 'atk'), 0x81: ('−', 'atk'),
    0x82: ('°', 'atk'),    0x83: ('–', 'atk'), 0x84: ('★', 'dejavu'),
    # Turkish characters (UTF-8 decoded to 0x85..0x90 in vna_modules/dt_gfx.c)
    0x85: ('Ç', 'atk'),    0x86: ('Ö', 'atk'), 0x87: ('Ü', 'atk'),
    0x88: ('ç', 'atk'),    0x89: ('ö', 'atk'), 0x8A: ('ü', 'atk'),
    0x8B: ('Ğ', 'atk'),    0x8C: ('ğ', 'atk'), 0x8D: ('İ', 'atk_Idot'),
    0x8E: ('ı', 'atk'),    0x8F: ('Ş', 'atk'), 0x90: ('ş', 'atk'),
}
ASCII = ''.join(chr(c) for c in range(0x20, 0x7F))
BIG_CHARS = " #%'+,-./0123456789ABCDEFGHIKLMNOPRSTUVWXYZabcdefghijklmnoprstuvxyz\x7f"
TR = ''.join(chr(c) for c in range(0x85, 0x91))
TR_UPPER = '\x85\x86\x87\x8b\x8d\x8f'  # Ç Ö Ü Ğ İ Ş

# name, weight, pixel size (CSS font-size at 1x), charset
# Title font (28px bold): symbols/letters used on H4 title lines + keypad
TITLE = ' ()-.0123456789ADEHIKLMNOPRSTVYabcdeiklmnoprtyz\x85\x8a\x8e'
# name, weight, pixel size (CSS font-size at 1x), charset, run-length encoded
FONTS = [
    ('dt_font_huge',  700, 70, ' -.0123456789HI', True),   # SWR readout
    ('dt_font_title', 700, 28, TITLE, True),
    ('dt_font_big',   700, 20, BIG_CHARS + TR, False),
    ('dt_font_body',  400, 13, ASCII + '\x7f\x80\x81\x82\x83' + TR, False),
    ('dt_font_bodyb', 700, 13, ' %+-./0123456789:<>ABCDEFGHIJKLMNOPQRSTUVWXYZkmz\x7f\x80\x81' + TR_UPPER, False),
    ('dt_font_small', 400, 11, ASCII + '\x7f\x80\x81\x82\x83' + TR, False),
    ('dt_font_smallb', 700, 11, ASCII + '\x7f\x80\x81\x82\x83' + TR, False),
    ('dt_font_star16', 700, 16, '\x84', False),          # rating stars in lists
    ('dt_font_star24', 700, 24, '\x84', False),          # rating stars in Antenna Check
]


def rle_encode(nibs):
    # byte = value << 4 | (run length - 1), runs of 1..16
    out, i = bytearray(), 0
    while i < len(nibs):
        v, n = nibs[i], 1
        while i + n < len(nibs) and nibs[i + n] == v and n < 16:
            n += 1
        out.append((v << 4) | (n - 1))
        i += n
    return out


def render_idot(atk, size):
    """Synthesize Turkish capital 'İ' (missing from Atkinson 2020) from Atkinson's 'I'
    plus the exact dot cropped from Atkinson's 'i', aligned vertically with 'Ö'/'Ü'."""
    adv = int(round(atk.getlength('I')))
    bi = atk.getbbox('I')
    iw, ih = bi[2] - bi[0], bi[3] - bi[1]
    img_I = Image.new('L', (iw, ih), 0)
    ImageDraw.Draw(img_I).text((-bi[0], -bi[1]), 'I', font=atk, fill=255)

    # Render 'i' and extract its dot (rows above the first blank gap)
    bs = atk.getbbox('i')
    sw, sh = bs[2] - bs[0], bs[3] - bs[1]
    img_i = Image.new('L', (sw, sh), 0)
    ImageDraw.Draw(img_i).text((-bs[0], -bs[1]), 'i', font=atk, fill=255)
    px_i = img_i.load()
    dot_top, dot_bot = None, None
    for y in range(sh):
        has_ink = any(px_i[x, y] > 16 for x in range(sw))
        if has_ink and dot_top is None:
            dot_top = y
        elif not has_ink and dot_top is not None:
            dot_bot = y
            break
    if dot_top is None or dot_bot is None:
        dot_top, dot_bot = 0, max(2, sh // 5)
    dot = img_i.crop((0, dot_top, sw, dot_bot))
    db = dot.getbbox()
    if db:
        dot = dot.crop(db)
    dw, dh = dot.size

    # Place dot centered over 'I' at Ö's diacritic top, ensuring clean gap above 'I'
    bo = atk.getbbox('Ö')
    gap = 2 if size >= 20 else 1
    dot_y = min(bo[1], bi[1] - gap - dh)
    if dot_y < 0:
        dot_y = 0
    # Center dot horizontally on 'I'
    dot_x = bi[0] + (iw - dw) // 2

    x0 = min(bi[0], dot_x)
    y0 = min(bi[1], dot_y)
    x1 = max(bi[2], dot_x + dw)
    y1 = max(bi[3], dot_y + dh)
    comp = Image.new('L', (x1 - x0, y1 - y0), 0)
    comp.paste(img_I, (bi[0] - x0, bi[1] - y0))
    # Composite dot with max blend so it never erases 'I'
    px_c = comp.load()
    px_d = dot.load()
    for y in range(dh):
        for x in range(dw):
            cx, cy = dot_x - x0 + x, dot_y - y0 + y
            if px_d[x, y] > px_c[cx, cy]:
                px_c[cx, cy] = px_d[x, y]
    return comp, (x0, y0, x1, y1), adv


def render_font(name, weight, size, charset, rle=False, scale=1.0):
    # scale > 1: glyphs drawn bigger for a denser screen (the 480 x 800 NanoVNA-F V2 uses 1.5).
    # The font's height and ascent stay in layout pixels, so the screens lay out the same.
    atk = ImageFont.truetype(ATK[weight], size * scale)
    dej = ImageFont.truetype(DEJAVU[weight], size * scale)
    asc, desc = atk.getmetrics()
    line_asc, line_desc = ImageFont.truetype(ATK[weight], size).getmetrics() if scale != 1.0 else (asc, desc)
    codes = sorted(set(ord(c) for c in charset))
    first, last = codes[0], codes[-1]
    glyphs, data = [], bytearray()
    for code in range(first, last + 1):
        if code not in codes:
            glyphs.append((0, 0, 0, 0, 0, 0))
            continue
        if code in EXTRA:
            ch, src = EXTRA[code]
        else:
            ch, src = chr(code), 'atk'
        if src == 'atk_Idot':
            img, bbox, adv = render_idot(atk, size * scale)
            bbox_shift = 0
            w, h = bbox[2] - bbox[0], bbox[3] - bbox[1]
        else:
            font = dej if src == 'dejavu' else atk
            adv = int(round(font.getlength(ch)))
            bbox = font.getbbox(ch)              # relative to left / ascender-top origin
            if font is dej:                      # align DejaVu baseline to Atkinson's
                bbox_shift = asc - font.getmetrics()[0]
            else:
                bbox_shift = 0
            w, h = bbox[2] - bbox[0], bbox[3] - bbox[1]
            if ch == ' ' or w <= 0 or h <= 0:
                glyphs.append((len(data), 0, 0, 0, 0, adv))
                continue
            img = Image.new('L', (w, h), 0)
            ImageDraw.Draw(img).text((-bbox[0], -bbox[1]), ch, font=font, fill=255)
        px = img.load()
        nib = [min(15, int(px[x, y] * 15 / 255 + 0.5)) for y in range(h) for x in range(w)]
        off = len(data)
        assert off < 65536, f'{name}: offset overflow {off}'
        if rle:
            data += rle_encode(nib)
        else:
            for i in range(0, len(nib), 2):
                a = nib[i]
                b = nib[i + 1] if i + 1 < len(nib) else 0
                data.append((a << 4) | b)
        yo = bbox[1] + bbox_shift
        glyphs.append((off, w, h, bbox[0], yo, adv))
    return dict(name=name, first=first, last=last, glyphs=glyphs, data=data,
                height=line_asc + line_desc, ascent=line_asc, size=size, weight=weight, rle=rle)


def emit(fonts, cpath, hpath, scale=1.0):
    h = ['// Generated by tools/dtfont.py from Atkinson Hyperlegible (SIL OFL 1.1,',
         '// Copyright 2020 Braille Institute of America) and DejaVu Sans (Ohm sign).',
         '// Converted bitmaps: not the original font, see OFL Reserved Font Name rules.',
         '#pragma once', '#include <stdint.h>', '',
         'typedef struct { uint16_t off; uint8_t w, h; int8_t xo, yo; uint8_t adv; } dt_glyph_t;',
         'typedef struct { const dt_glyph_t *g; const uint8_t *bits; uint8_t first, last, height, ascent, rle; } dt_font_t;', '']
    c = ['// Generated by tools/dtfont.py, do not edit. See dt_fonts.h for license notes.'] + \
        ([f'// Glyphs drawn at {scale:g} times the layout size (dtfont.py <dir> {scale:g}).'] if scale != 1.0 else []) + \
        ['#include "dt_fonts.h"', '']
    total = 0
    for f in fonts:
        n = f['name']
        h.append(f'extern const dt_font_t {n};   // {f["weight"]} {f["size"]}px, line {f["height"]}')
        c.append(f'static const dt_glyph_t {n}_g[] = {{')
        for i, (off, w, hh, xo, yo, adv) in enumerate(f['glyphs']):
            code = f['first'] + i
            label = chr(code) if 0x20 < code < 0x7F and chr(code) not in '\\' else hex(code)
            c.append(f'  {{{off:5d},{w:3d},{hh:3d},{xo:3d},{yo:3d},{adv:3d}}}, // {label}')
        c.append('};')
        c.append(f'static const uint8_t {n}_b[{len(f["data"])}] = {{')
        d = f['data']
        for i in range(0, len(d), 24):
            c.append('  ' + ','.join(f'0x{b:02x}' for b in d[i:i + 24]) + ',')
        c.append('};')
        c.append(f'const dt_font_t {n} = {{{n}_g, {n}_b, 0x{f["first"]:02x}, 0x{f["last"]:02x}, {f["height"]}, {f["ascent"]}, {1 if f["rle"] else 0}}};')
        c.append('')
        size = len(d) + 7 * len(f['glyphs'])
        total += size
        print(f'{n:14s} {"rle" if f["rle"] else "raw"} {f["weight"]} {f["size"]:3d}px  glyphs {len(f["glyphs"]):3d}  {size/1024:6.1f} KB', file=sys.stderr)
    print(f'total {total/1024:.1f} KB', file=sys.stderr)
    open(cpath, 'w').write('\n'.join(c) + '\n')
    if hpath:
        open(hpath, 'w').write('\n'.join(h) + '\n')


if __name__ == '__main__':
    # dtfont.py [outdir]            -> dt_fonts.c and dt_fonts.h (the H4 and the 2.8" NanoVNA-H)
    # dtfont.py [outdir] 1.5        -> dt_fonts_x15.c only (same names and header, bigger glyphs)
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    scale = float(sys.argv[2]) if len(sys.argv) > 2 else 1.0
    if scale == 1.0:
        emit([render_font(*f) for f in FONTS], f'{out}/dt_fonts.c', f'{out}/dt_fonts.h')
    else:
        emit([render_font(*f, scale=scale) for f in FONTS], f'{out}/dt_fonts_x{int(round(scale * 10))}.c', None, scale)
