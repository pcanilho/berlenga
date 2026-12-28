#!/usr/bin/env python3
# Berlenga: builds main/splash.png, the default boot splash of exported games: the silver mark over "Made with Berlenga"
# on an 800 x 600 canvas, stored at SCALE times that size so it stays sharp on phones and 4K screens
# (docs/ideas/boot-splash-progress.md, "One scale for every screen"). Needs pillow, numpy, fonttools and brotli.
# Run from the repository root: python misc/scripts/make_boot_splash_image.py

import io
import sys

import numpy as np
from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

SCALE = 3
CANVAS = (800, 600)
MARK = "docs/media/berlenga-512.png"
FONT = "thirdparty/fonts/Inter_Bold.woff2"
# On the canvas: the mark's box, then each line's text, font size, centre, baseline and colour.
# scene/main/boot_splash.cpp draws the ring and the live mark round MARK_CENTER (399.5, 254.5),
# and resizes only its CONTENT_START to CONTENT_END box: keep everything inside it.
MARK_BOX = (325.0, 180.0, 475.0, 330.0)
LINES = [
    ("Made with", 26.0, 400.0, 384.0, (154, 161, 169)),
    ("Berlenga", 51.0, 400.0, 448.0, (230, 233, 236)),
]

size = (CANVAS[0] * SCALE, CANVAS[1] * SCALE)
image = Image.new("RGBA", size)

mark = Image.open(MARK).convert("RGBA")
mark = mark.crop(mark.getchannel("A").point(lambda a: 255 if a > 8 else 0).getbbox())
box = [round(v * SCALE) for v in MARK_BOX]
# Premultiplied while resizing, so transparent pixels don't darken the rim.
image.paste(mark.convert("RGBa").resize((box[2] - box[0], box[3] - box[1]), Image.LANCZOS).convert("RGBA"), box[:2])

font_file = TTFont(FONT)
font_file.flavor = None
ttf = io.BytesIO()
font_file.save(ttf)
for text, font_size, center, baseline, color in LINES:
    ttf.seek(0)
    font = ImageFont.truetype(ttf, font_size * SCALE)
    alpha = Image.new("L", size)
    ImageDraw.Draw(alpha).text((center * SCALE, baseline * SCALE), text, font=font, fill=255, anchor="ms")
    line = Image.new("RGBA", size, color + (0,))
    line.putalpha(alpha)
    image.alpha_composite(line)

# The engine resizes with straight alpha: give transparent pixels their nearest line's colour, or the rim's.
pixels = np.array(image)
clear = pixels[:, :, 3] == 0
rows = np.arange(size[1])[:, None] / SCALE
for top, bottom, color in [(0, 340, (190, 190, 188)), (340, 397, LINES[0][4]), (397, CANVAS[1], LINES[1][4])]:
    pixels[clear & (rows >= top) & (rows < bottom), :3] = color

Image.fromarray(pixels).save(sys.argv[1] if len(sys.argv) > 1 else "main/splash.png", optimize=True)
