#!/usr/bin/env python3
# Run: python3 tools/make_app_icon.py remote   (needs Pillow).
# Draws the rig's logo and the tablet app's icons (docs/tablet-app.md, "The look at start-up"):
#   remote/logo.png       the logo alone on a clear ground: the middle of the loading screens (the page's, and the board
#                         screen's own cover, linux/board-cover.py). To change the logo (Tom's thylacine, one day), put
#                         another square PNG with a clear ground here, run this file only for the icons below, and that is all.
#   remote/icon-192.png, remote/icon-512.png   the app's icon: the logo inside the amber ring on black, as the loading screen.
# The logo is three console faders. If remote/logo.png is newer than this file's own drawing (another picture), use
# `python3 tools/make_app_icon.py remote --keep-logo` so the icons are drawn round it.
import sys
from PIL import Image, ImageDraw, ImageFilter

AMBER = (255, 176, 46)


def faders(n):
    s = 4; N = n * s
    im = Image.new("RGBA", (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    cols = [(52, 210, 123), AMBER, (78, 168, 255)]
    caps = [0.62, 0.38, 0.52]
    left, right, top, bot = 0.06, 0.94, 0.04, 0.96
    for i, (c, cap) in enumerate(zip(cols, caps)):
        x = (left + (right - left) * (i + 0.5) / 3) * N
        d.rounded_rectangle([x - 0.022*N, top*N, x + 0.022*N, bot*N], radius=0.022*N, fill=(58, 66, 78, 255))
        y = (top + (bot - top) * cap) * N
        d.rounded_rectangle([x - 0.12*N, y - 0.08*N, x + 0.12*N, y + 0.08*N], radius=0.03*N, fill=(36, 40, 46, 255),
                            outline=(90, 98, 110, 255), width=max(1, int(0.011*N)))
        d.rectangle([x - 0.12*N + 0.018*N, y - 0.013*N, x + 0.12*N - 0.018*N, y + 0.013*N], fill=c + (255,))
    return im.resize((n, n), Image.LANCZOS)


def icon(n, logo, path):
    # Everything inside the middle 80% (the safe zone of a maskable icon), the ring lit on its top right as it runs at start-up.
    s = 4; N = n * s
    im = Image.new("RGBA", (N, N), (0, 0, 0, 255))
    c, R, t = N / 2, 0.36 * N, 0.022 * N
    ring = Image.new("RGBA", (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(ring)
    d.ellipse([c - R, c - R, c + R, c + R], outline=(46, 34, 16, 255), width=int(t))
    im.alpha_composite(ring)
    ring = Image.new("RGBA", (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(ring)
    for i in range(90):
        fade = (1 - i / 90) ** 2.2
        d.arc([c - R, c - R, c + R, c + R], 20 - (i + 1) * 1.6, 20 - i * 1.6 + 0.4, fill=AMBER + (int(255 * fade),), width=int(t * 1.3))
    glow = ring.filter(ImageFilter.GaussianBlur(0.03 * N))
    im.alpha_composite(glow); im.alpha_composite(ring)
    side = int(R * 1.3)
    l = logo.resize((side, side), Image.LANCZOS)
    im.alpha_composite(l, (int(c - side / 2), int(c - side / 2)))
    im.convert("RGB").resize((n, n), Image.LANCZOS).save(path)


out = sys.argv[1]
if "--keep-logo" in sys.argv:
    logo = Image.open(out + "/logo.png").convert("RGBA")
else:
    logo = faders(512); logo.save(out + "/logo.png")
big = logo.resize((2048, 2048), Image.LANCZOS)
icon(192, big, out + "/icon-192.png"); icon(512, big, out + "/icon-512.png")
