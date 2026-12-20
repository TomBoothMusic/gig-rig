#!/usr/bin/env python3
# Run: python3 tools/make_app_icon.py remote   (needs Pillow). The icon of the tablet app (docs/tablet-app.md).
# Draws the tablet app's icon (remote/icon-192.png, icon-512.png): three console faders on the page's dark ground.
import sys
from PIL import Image, ImageDraw
def draw(n, path):
    s = 4; N = n * s
    im = Image.new("RGB", (N, N), (17, 21, 26)); d = ImageDraw.Draw(im)
    # everything inside the middle 60% (the safe zone of a maskable icon is the middle 80%)
    cols = [(52, 210, 123), (255, 176, 46), (78, 168, 255)]
    caps = [0.62, 0.38, 0.52]
    left, right, top, bot = 0.24, 0.76, 0.22, 0.78
    for i, (c, cap) in enumerate(zip(cols, caps)):
        x = (left + (right - left) * (i + 0.5) / 3) * N
        d.rounded_rectangle([x - 0.012*N, top*N, x + 0.012*N, bot*N], radius=0.012*N, fill=(58, 66, 78))
        y = (top + (bot - top) * cap) * N
        d.rounded_rectangle([x - 0.065*N, y - 0.045*N, x + 0.065*N, y + 0.045*N], radius=0.018*N, fill=(36, 40, 46), outline=(90, 98, 110), width=max(1, int(0.006*N)))
        d.rectangle([x - 0.065*N + 0.01*N, y - 0.007*N, x + 0.065*N - 0.01*N, y + 0.007*N], fill=c)
    im.resize((n, n), Image.LANCZOS).save(path)
draw(192, sys.argv[1] + "/icon-192.png"); draw(512, sys.argv[1] + "/icon-512.png")
