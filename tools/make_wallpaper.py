#!/usr/bin/env python3
"""Crop/scale a JPEG wallpaper to 240x135 RGB565 and emit a C array.

Usage: make_wallpaper.py <input.jpg> <output.c>
The output symbol is `wallpaper_data[240*135]` (little-endian RGB565), matching
the LVGL RGB565 framebuffer; the display flush swaps bytes before SPI send.
"""
import sys

from PIL import Image

W, H = 240, 135


def main(src: str, dst: str) -> None:
    im = Image.open(src).convert("RGB")
    w, h = im.size
    scale = max(W / w, H / h)
    nw, nh = round(w * scale), round(h * scale)
    im = im.resize((nw, nh), Image.LANCZOS)
    left = (nw - W) // 2
    top = (nh - H) // 2
    im = im.crop((left, top, left + W, top + H)).resize((W, H), Image.LANCZOS)
    px = im.load()

    with open(dst, "w") as f:
        f.write("/* Auto-generated wallpaper, 240x135 RGB565 little-endian. */\n")
        f.write("#include <stdint.h>\n")
        f.write("const uint16_t wallpaper_data[%d] = {\n" % (W * H))
        row = []
        for y in range(H):
            for x in range(W):
                r, g, b = px[x, y]
                v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
                row.append("0x%04X" % v)
                if len(row) == 24:
                    f.write("  " + ",".join(row) + ",\n")
                    row = []
        if row:
            f.write("  " + ",".join(row) + ",\n")
        f.write("};\n")
    print("wrote", dst)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
