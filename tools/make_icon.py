#!/usr/bin/env python3
"""Draws the Wallpaper icon: a rounded picture with a sun and two mountains, in the launcher's icon colours.
Writes assets/images/czwall.png (100 px), czwall_100.png, czwall_80.png and the 256 px Store icon
assets/store/icon.png. Run from the project root."""
import os
from PIL import Image, ImageDraw

S = 512                       # draw big, downsample for smooth edges
pad, radius = 40, 80
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))

# Sky: vertical gradient from launcher blue to a lighter cyan, clipped to a rounded square.
sky = Image.new("RGBA", (S, S))
top, bottom = (0x2F, 0x6F, 0xE0), (0x1E, 0xB8, 0xF0)
for y in range(S):
    t = y / (S - 1)
    sky.paste(tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,), (0, y, S, y + 1))
mask = Image.new("L", (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle([pad, pad, S - pad, S - pad], radius=radius, fill=255)

scene = Image.new("RGBA", (S, S))
scene.paste(sky, (0, 0))
d = ImageDraw.Draw(scene)
d.ellipse([318, 118, 398, 198], fill="#F6CA1E")                                   # sun
d.polygon([(pad, 400), (190, 210), (330, S - pad), (pad, S - pad)], fill="#20C8A0")               # back mountain
d.polygon([(150, S - pad), (320, 250), (S - pad, 420), (S - pad, S - pad)], fill="#3BCB3B")  # front
d.polygon([(320, 250), (283, 297), (305, 290), (320, 305), (338, 288), (357, 296)], fill="#FFFFFF")  # snow
img.paste(scene, (0, 0), mask)

os.makedirs("assets/store", exist_ok=True)
for name, size in (("czwall.png", 100), ("czwall_100.png", 100), ("czwall_80.png", 80)):
    img.resize((size, size), Image.LANCZOS).save(f"assets/images/{name}", optimize=True)
img.resize((256, 256), Image.LANCZOS).save("assets/store/icon.png", optimize=True)
print("ok")
