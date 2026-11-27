#!/usr/bin/env python3
"""Draws the All Apps icon (3x3 grid of rounded tiles in the launcher's icon colours).
Writes assets/images/allapps.png (100 px), allapps_100.png and allapps_80.png. Run from the project root."""
from PIL import Image, ImageDraw

COLOURS = ["#1EB8F0", "#F6CA1E", "#F0136E",
           "#3BCB3B", "#2F6FE0", "#F07030",
           "#20C8A0", "#A060E0", "#FFFFFF"]
S = 400                       # draw big, downsample for smooth edges
tile, gap = 104, 22
start = (S - (3 * tile + 2 * gap)) // 2
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
for i, c in enumerate(COLOURS):
    x = start + (i % 3) * (tile + gap)
    y = start + (i // 3) * (tile + gap)
    d.rounded_rectangle([x, y, x + tile, y + tile], radius=26, fill=c)
for name, size in (("allapps.png", 100), ("allapps_100.png", 100), ("allapps_80.png", 80)):
    img.resize((size, size), Image.LANCZOS).save(f"assets/images/{name}", optimize=True)
print("ok")
