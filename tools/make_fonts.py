#!/usr/bin/env python3
"""JetBrains Mono TTF -> VLW smooth fonts for Seeed_GFX2, as C headers.

Run from the repo root:  python3 tools/make_fonts.py
Writes heysticky/src/fonts/<name>.h and heysticky/src/fonts/fonts.h.

VLW layout (see libs/Seeed_GFX2/src/font/Font_Smooth.cpp), all int32 big-endian:
  header: count, 11, size, 0, ascent, descent
  per glyph: unicode, height, width, xAdvance, dY (top above baseline), dX, 0
  then 8-bit alpha bitmaps, row by row.
Spaces: the library never looks up U+0020 and guesses its width, so we ship U+00A0
with the real monospace advance and ui.h draws every space as U+00A0.
"""
import struct
import unicodedata
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "heysticky" / "src" / "fonts"
INK_THRESHOLD = 128  # alpha 0..255 -> ink; calibration knob for stroke weight on the panel

ASCII = "".join(chr(c) for c in range(0x21, 0x7F))
VI_BASES = "aăâeêioôơuưyAĂÂEÊIOÔƠUƯY"
VI_TONES = ["", "̀", "́", "̉", "̃", "̣"]  # none, huyền, sắc, hỏi, ngã, nặng
VIETNAMESE = "đĐ" + "".join(unicodedata.normalize("NFC", b + t) for b in VI_BASES for t in VI_TONES)
EXTRA = " °·…“”‘’–—•●×−"  # − (U+2212): UTC−3
TEXT = ASCII + VIETNAMESE + EXTRA

# name: (style, px size, characters)
FONTS = {
    "B20": ("Bold", 20, TEXT),
    "R20": ("Regular", 20, TEXT),
    "B25": ("Bold", 25, TEXT),
    "B26": ("Bold", 26, TEXT),
    "X25": ("ExtraBold", 25, TEXT),
    "R25": ("Regular", 25, TEXT),
    "R30": ("Regular", 30, TEXT),
    "B35": ("Bold", 35, TEXT),
    "B28": ("Bold", 28, TEXT),
    "X30": ("ExtraBold", 30, TEXT),
    "X32": ("ExtraBold", 32, TEXT),
    "X28": ("ExtraBold", 28, "0123456789.,-°%CF "),
    "X48": ("ExtraBold", 48, "0123456789-°CF %"),  # % : AI Usage ring
    "X120": ("ExtraBold", 120, "0123456789:- "),
    "X64": ("ExtraBold", 64, "0123456789:%-HeySticky"),  # % : Bambu Lab horizontal; HeySticky: 00a Welcome
    "X42": ("ExtraBold", 42, "0123456789.HeySticky-Setup%"),  # 04j address box; % : AI Usage ring (horizontal)
    "X40": ("ExtraBold", 40, TEXT),  # titles (02f/03f, 02i/03h, 01e/01f): full set, a subset kept dropping letters
    "X88": ("ExtraBold", 88, "0123456789%-"),  # Bambu Lab percent
    "B22": ("Bold", 22, TEXT),  # Bambu Lab status pill
    "I25": ("Italic", 25, "Title Start typing… or hold ● to speak and let AI write it."
                          "Tiêu đề Bắt đầu gõ… hoặc giữ ● để nói và để AI viết."),  # placeholders only
}


SS = 4  # supersampling: glyphs are drawn at 4x and averaged down, so the font's own (uneven) hinting can't decide stroke widths
SHIFTS = range(SS)  # sub-pixel offsets tried per glyph, in 1/4 px
STEM_REF = "lIhnmudbpLPBEFHKNRT"  # glyphs whose left stroke is a plain vertical stem


def raster(font, ch, shift):
    """Glyph ch from the 4x font, `shift`/4 px right, averaged to 1x and thresholded: (bitmap, x0, y0, w, h) from the origin."""
    x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
    k = (max(-x0, 0) + SS - 1) // SS + 1  # the origin sits k whole pixels in (room for ink left of it), plus the shift
    base = (max(-y0, 0) + SS - 1) // SS * SS  # baseline on a whole 1x row
    big = Image.new("L", (((k * SS + shift + x1) // SS + 2) * SS, ((base + max(y1, 0)) // SS + 2) * SS), 0)
    ImageDraw.Draw(big).text((k * SS + shift, base), ch, font=font, fill=255, anchor="ls")
    # 1-bit panel: the library maps any non-black pixel to white, so anti-aliased edges
    # would vanish and thin the strokes. Pre-threshold at 50% coverage instead.
    img = big.reduce(SS).point(lambda a: 255 if a >= INK_THRESHOLD else 0)
    box = img.getbbox()
    if not box:
        return img.crop((0, 0, 1, 1)), 0, 0, 0, 0
    l, t, r, b = box
    return img.crop(box), l - k, t - base // SS, r - l, b - t


def stem(img, right=False):
    """Left stroke widths at 50, 70 and 90 % of the glyph's height (rows with ink only); with right, the right ones too
    (the stem of d, u, q is on the right: judged by its left bowl alone, it came out 1 px)."""
    out, rw, ends = [], [], set()
    for f in (0.5, 0.7, 0.9):
        y = min(int(img.height * f), img.height - 1)
        full = "".join("1" if img.getpixel((x, y)) else "0" for x in range(img.width))
        row = full.strip("0")
        if row:
            out.append(len(row) - len(row.lstrip("1")))
            rw.append(len(row) - len(row.rstrip("1")))
            ends.add(len(full.rstrip("0")))
    return out + rw if right and len(ends) == 1 else out  # the right side counts only when it is a straight stem (not B, D, R)


def vlw(style, size, chars):
    font = ImageFont.truetype(str(ROOT / "fonts" / f"JetBrainsMono-{style}.ttf"), size)
    big = ImageFont.truetype(str(ROOT / "fonts" / f"JetBrainsMono-{style}.ttf"), size * SS)
    ascent, descent = font.getmetrics()
    space_adv = round(font.getlength(" "))
    # The stem width this font should have: the most common one over plain stems at every offset.
    # Each glyph is then nudged (0 to 3/4 px) so its strokes get that width: drawn at whatever sub-pixel
    # phase the outline lands on, an "L" came out a pixel wider or thinner than its neighbours.
    widths = [w for c in STEM_REF for sh in SHIFTS for w in stem(raster(big, c, sh)[0])]
    target = max(set(widths), key=widths.count)
    records, bitmaps = [], []
    for ch in sorted(set(chars), key=ord):
        if ch == " ":
            records.append(struct.pack(">7i", ord(ch), 0, 0, space_adv, 0, 0, 0))
            continue
        best = min(SHIFTS, key=lambda sh: (sum(abs(w - target) for w in stem(raster(big, ch, sh)[0], True)), sh))
        img, x0, y0, w, h = raster(big, ch, best)
        adv = round(font.getlength(ch))
        assert w <= 255 and h <= 255 and adv <= 255 and -128 <= x0 <= 127, (ch, w, h, adv, x0)
        records.append(struct.pack(">7i", ord(ch), h, w, adv, -y0, x0, 0))
        bitmaps.append(img.tobytes() if w and h else b"")
    head = struct.pack(">6i", len(records), 11, size, 0, ascent, descent)
    return head + b"".join(records) + b"".join(bitmaps), ascent, descent


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    index = ["// Generated by tools/make_fonts.py - do not edit.", "#pragma once", "#include <stdint.h>",
             "struct Font { const uint8_t *data; uint8_t asc, desc; };"]
    total = 0
    for name, (style, size, chars) in FONTS.items():
        data, asc, desc = vlw(style, size, chars)
        total += len(data)
        rows = ",\n".join(", ".join(f"0x{b:02x}" for b in data[i:i + 24]) for i in range(0, len(data), 24))
        (OUT / f"{name}.h").write_text(
            f"// JetBrains Mono {style} {size}px, {len(set(chars))} glyphs. Generated by tools/make_fonts.py.\n"
            f"#pragma once\n#include <pgmspace.h>\nconst uint8_t {name}_vlw[] PROGMEM = {{\n{rows}\n}};\n")
        index += [f'#include "{name}.h"', f"inline Font F_{name} = {{{name}_vlw, {asc}, {desc}}};"]
        print(f"{name:5s} {style:9s} {size:3d}px  {len(set(chars)):3d} glyphs  asc={asc} desc={desc}  {len(data) / 1024:6.1f} KB")
    (OUT / "fonts.h").write_text("\n".join(index) + "\n")
    print(f"total {total / 1024:.0f} KB")


if __name__ == "__main__":
    main()
