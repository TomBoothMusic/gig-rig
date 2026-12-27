#!/usr/bin/env python3
# The board screen's loading picture (linux/board-screen.sh, "The cover"; docs/linux-setup.md, "The board's screen").
#
#   board-cover.py gigrig-board-cover X Y W H LIMIT [LOGO] [NAME] [BUILD] [PORT]   over the board's screen (the script starts it)
#   board-cover.py film DIR W H FRAMES [LOGO] [NAME]                                the same picture as PNG files (no screen)
#
# A black window over the board's screen alone, above every other window (override-redirect: the desktop never moves or
# hides it), taking no keys. On it, once Pillow is there: the logo in the middle, a ring round it with an amber glow that
# runs round while the rig starts, and the name under it. Without Pillow, or on an unusual screen, it stays plain black,
# as the cover always was. It takes itself down after LIMIT seconds whatever happens.
#
# The logo is a PNG: ~/gigrig/splash.png if Tom puts one there, else remote/logo.png (made by tools/make_app_icon.py,
# the same picture as the tablet app's icon and loading screen). The name is board-screen.txt's `name` (Black Box).
# Under the name, small, what is loading (Tom, 27 Dec 2026): the build, then once the app's page answers on PORT (it is
# asked once a second, on its own thread), the interface and the song. The page's own loading screen says the same
# words (splashInfo in remote/core.js): keep the two in step.
import ctypes, ctypes.util, json, math, sys, threading, time, urllib.request


def info_lines(state, build):
    """The two small lines under the name. state: the app's /api/state answer's "s", or None before the app answers."""
    if not state:
        return ["Build " + build if build else "", "Starting the app"]
    b = str(state.get("build") or build or "")
    rig = state.get("rig") or {}
    first = "Build " + b if b else ""
    if rig.get("open"):
        dev = str(rig.get("device") or "").split(",")[0].strip()[:32]
        first += (" \u00b7 " if first else "") + "%s \u00b7 %gk / %d" % (dev, float(rig.get("rate") or 0) / 1000, int(rig.get("buffer") or 0))
        songs, cur = state.get("songs") or [], state.get("current", -1)
        song = songs[cur].get("name", "") if isinstance(cur, int) and 0 <= cur < len(songs) and isinstance(songs[cur], dict) else ""
        second = "Song: " + song[:40] if song else "Ready"
    else:
        second = "Looking for the interface"
    return [first, second]

AMBER = (255, 176, 46)


def load_pil():
    try:
        from PIL import Image, ImageDraw, ImageFilter, ImageFont
        return Image, ImageDraw, ImageFilter, ImageFont
    except Exception:
        return None


class Picture:
    """Everything drawn on the cover, worked out once for a screen W x H. frame(t) gives the ring at t seconds."""

    def __init__(self, pil, w, h, logo, name):
        Image, ImageDraw, ImageFilter, ImageFont = pil
        self.Image, self.ImageDraw = Image, ImageDraw
        self.w, self.h = w, h
        R = int(min(w, h) * 0.26)                       # the ring's radius
        G = int(R * 0.3)                                # room for the glow
        S = 2 * (R + G)
        self.S, self.R = S, R
        self.cx, self.cy = w // 2, int(h * 0.42)        # the ring's middle on the screen
        t = max(3, int(R * 0.04))                       # the ring's thickness

        # The ring's track and the logo: never change.
        base = Image.new("RGBA", (S, S), (0, 0, 0, 255))
        d = ImageDraw.Draw(base)
        c = S / 2
        d.ellipse([c - R, c - R, c + R, c + R], outline=(46, 34, 16, 255), width=t)
        try:
            im = Image.open(logo).convert("RGBA")
            side = int(R * 1.35)
            im.thumbnail((side, side), Image.LANCZOS)
            base.alpha_composite(im, (int(c - im.width / 2), int(c - im.height / 2)))
        except Exception:
            pass
        self.base = base

        # The glow that runs round: a bright head with a tail that fades, drawn four times as big and brought down smooth.
        k = 4
        big = Image.new("RGBA", (S * k, S * k), (0, 0, 0, 0))
        bd = ImageDraw.Draw(big)
        C, Rk = S * k / 2, R * k
        steps = 90
        for i in range(steps):                          # 0 = the head, at the top; the tail trails anticlockwise
            a0 = -90 - (i + 1) * 1.4
            a1 = -90 - i * 1.4
            fade = (1 - i / steps) ** 2.2
            bd.arc([C - Rk, C - Rk, C + Rk, C + Rk], a0, a1 + 0.3, fill=AMBER + (int(255 * fade),), width=t * k + k)
        comet = big.resize((S, S), Image.LANCZOS)
        glow = comet.filter(ImageFilter.GaussianBlur(max(2, R * 0.07)))
        glow2 = comet.filter(ImageFilter.GaussianBlur(max(4, R * 0.18)))
        out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        for g in (glow2, glow2, glow, glow, glow):
            out.alpha_composite(g)
        out.alpha_composite(comet)
        self.comet = out

        # The name under the ring, spaced out like engraving.
        self.text = None
        if name:
            size = max(14, int(h * 0.055))
            font = None
            for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"):
                try:
                    font = ImageFont.truetype(f, size); break
                except Exception:
                    pass
            if font is None:
                try:
                    font = ImageFont.load_default(size)
                except Exception:
                    font = ImageFont.load_default()
            gap = size * 0.45
            word = name.upper()
            widths = [d.textlength(ch, font=font) for ch in word]
            tw = int(sum(widths) + gap * (len(word) - 1)) + 2
            th = int(size * 1.5)
            img = Image.new("RGB", (max(1, tw), th), (0, 0, 0))
            td = ImageDraw.Draw(img)
            x = 0
            for ch, cw in zip(word, widths):
                td.text((x, 0), ch, font=font, fill=(205, 205, 210)); x += cw + gap
            self.text = img
            self.tx, self.ty = (w - img.width) // 2, self.cy + R + G // 2 + int(h * 0.05)
        self.small = None
        for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"):
            try:
                self.small = ImageFont.truetype(f, max(11, int(h * 0.028))); break
            except Exception:
                pass
        self.iy = (self.ty + self.text.height if self.text else self.cy + R + G) + int(h * 0.04)
        self.ih = int(h * 0.1)

    def info(self, lines):
        """The small lines under the name, as a strip the whole width of the screen (black where there are none)."""
        img = self.Image.new("RGB", (self.w, max(1, self.ih)), (0, 0, 0))
        if self.small:
            d = self.ImageDraw.Draw(img)
            y = 0
            for i, line in enumerate(lines):
                if line:
                    tw = d.textlength(line, font=self.small)
                    d.text(((self.w - tw) / 2, y), line, font=self.small, fill=(150, 150, 158) if i == 0 else (120, 120, 128))
                y += int(self.ih / 2)
        return img

    def frame(self, t):
        """The ring's square at t seconds: one turn every 2.6 s (Tom, 27 Dec 2026: a little slower than first drawn)."""
        angle = (t / 2.6) * 360.0
        f = self.base.copy()
        f.alpha_composite(self.comet.rotate(-angle, resample=self.Image.BICUBIC))
        return f.convert("RGB")

    def whole(self, t, lines=None):
        im = self.Image.new("RGB", (self.w, self.h), (0, 0, 0))
        im.paste(self.frame(t), (self.cx - self.S // 2, self.cy - self.S // 2))
        if self.text:
            im.paste(self.text, (self.tx, self.ty))
        if lines:
            im.paste(self.info(lines), (0, self.iy))
        return im


def film(argv):
    out, w, h, n = argv[2], int(argv[3]), int(argv[4]), int(argv[5])
    logo = argv[6] if len(argv) > 6 else ""
    name = argv[7] if len(argv) > 7 else "Black Box"
    pil = load_pil()
    p = Picture(pil, w, h, logo, name)
    example = {"build": "690", "rig": {"open": True, "device": "Scarlett 18i16 4th Gen", "rate": 96000, "buffer": 64},
               "songs": [{"name": "Made-up Song"}], "current": 0}
    for i in range(n):
        lines = info_lines(None, "690") if i < n * 0.45 else info_lines(example, "690")
        p.whole(i / 30.0, lines).save("%s/frame-%04d.png" % (out, i))


def cover(argv):
    bx, by, bw, bh, limit = (int(float(a)) for a in argv[2:7])
    logo = argv[7] if len(argv) > 7 else ""
    name = argv[8] if len(argv) > 8 else ""
    build = argv[9] if len(argv) > 9 else ""
    port = argv[10] if len(argv) > 10 else ""
    x = ctypes.cdll.LoadLibrary(ctypes.util.find_library("X11") or "libX11.so.6")
    x.XOpenDisplay.restype = ctypes.c_void_p
    x.XDefaultRootWindow.restype = ctypes.c_ulong
    x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    x.XDefaultScreen.argtypes = [ctypes.c_void_p]
    x.XBlackPixel.restype = ctypes.c_ulong
    x.XBlackPixel.argtypes = [ctypes.c_void_p, ctypes.c_int]

    class Attrs(ctypes.Structure):
        _fields_ = [("background_pixmap", ctypes.c_ulong), ("background_pixel", ctypes.c_ulong),
                    ("border_pixmap", ctypes.c_ulong), ("border_pixel", ctypes.c_ulong), ("bit_gravity", ctypes.c_int),
                    ("win_gravity", ctypes.c_int), ("backing_store", ctypes.c_int), ("backing_planes", ctypes.c_ulong),
                    ("backing_pixel", ctypes.c_ulong), ("save_under", ctypes.c_int), ("event_mask", ctypes.c_long),
                    ("do_not_propagate_mask", ctypes.c_long), ("override_redirect", ctypes.c_int),
                    ("colormap", ctypes.c_ulong), ("cursor", ctypes.c_ulong)]

    x.XCreateWindow.restype = ctypes.c_ulong
    x.XCreateWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint,
                                ctypes.c_uint, ctypes.c_int, ctypes.c_uint, ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(Attrs)]
    x.XStoreName.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_char_p]
    x.XMapRaised.argtypes = x.XRaiseWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
    x.XFlush.argtypes = [ctypes.c_void_p]
    d = x.XOpenDisplay(None)
    if not d or bw <= 0 or bh <= 0:
        raise SystemExit(0)
    scr = x.XDefaultScreen(d)
    a = Attrs(); a.background_pixel = x.XBlackPixel(d, scr); a.override_redirect = 1
    w = x.XCreateWindow(d, x.XDefaultRootWindow(d), bx, by, bw, bh, 0, 0, 1, None, (1 << 1) | (1 << 9), ctypes.byref(a))
    x.XStoreName(d, w, b"Gig Rig: black cover")
    x.XMapRaised(d, w); x.XFlush(d)          # black at once: the picture is worked out after
    end = time.monotonic() + limit        # the computer's own stopwatch: a clock set back at start-up must never hold the cover up

    # The picture, if this computer can draw it (Pillow, and an ordinary 24-bit colour screen).
    draw = None
    pil = load_pil()
    x.XDefaultDepth.argtypes = [ctypes.c_void_p, ctypes.c_int]
    x.XDefaultVisual.restype = ctypes.c_void_p
    x.XDefaultVisual.argtypes = [ctypes.c_void_p, ctypes.c_int]
    if pil and x.XDefaultDepth(d, scr) in (24, 32):
        try:
            p = Picture(pil, bw, bh, logo, name)
            x.XDefaultGC.restype = ctypes.c_void_p
            x.XDefaultGC.argtypes = [ctypes.c_void_p, ctypes.c_int]
            x.XCreateImage.restype = ctypes.c_void_p
            x.XCreateImage.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_int,
                                       ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_int, ctypes.c_int]
            x.XPutImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int,
                                    ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint]
            gc, vis, depth = x.XDefaultGC(d, scr), x.XDefaultVisual(d, scr), x.XDefaultDepth(d, scr)

            def ximage(im):     # kept with its bytes, which X reads from (never freed: the cover's life is short)
                buf = ctypes.create_string_buffer(im.tobytes("raw", "BGRX"), im.width * im.height * 4)
                return buf, x.XCreateImage(d, vis, depth, 2, 0, buf, im.width, im.height, 32, 0)

            ring_buf, ring = ximage(p.frame(0))
            text = ximage(p.text) if p.text else None
            news = {"state": None}

            def ask():          # the app's page, once a second; never holds the picture up
                while port:
                    try:
                        with urllib.request.urlopen("http://127.0.0.1:%s/api/state" % port, timeout=1) as r:
                            news["state"] = json.loads(r.read().decode("utf-8")).get("s")
                    except Exception:
                        pass
                    time.sleep(1)
            threading.Thread(target=ask, daemon=True).start()
            shown = {"lines": None, "img": None}

            def draw(t, all_of_it):
                ctypes.memmove(ring_buf, p.frame(t).tobytes("raw", "BGRX"), p.S * p.S * 4)
                x.XPutImage(d, w, gc, ring, 0, 0, p.cx - p.S // 2, p.cy - p.S // 2, p.S, p.S)
                if all_of_it and text:
                    x.XPutImage(d, w, gc, text[1], 0, 0, p.tx, p.ty, p.text.width, p.text.height)
                lines = info_lines(news["state"], build)
                if lines != shown["lines"]:
                    shown["lines"], shown["img"] = lines, ximage(p.info(lines))
                    all_of_it = True
                if all_of_it:
                    x.XPutImage(d, w, gc, shown["img"][1], 0, 0, 0, p.iy, p.w, p.ih)
                x.XFlush(d)
        except Exception:
            draw = None

    start, n = time.monotonic(), 0
    while time.monotonic() < end:          # kept on top of anything that opens under it, until it is taken down
        if draw:
            draw(time.monotonic() - start, n % 15 == 0)
            time.sleep(1 / 30)
            if n % 15 == 0:
                x.XRaiseWindow(d, w); x.XFlush(d)
        else:
            time.sleep(0.5); x.XRaiseWindow(d, w); x.XFlush(d)
        n += 1


if __name__ == "__main__":
    (film if len(sys.argv) > 1 and sys.argv[1] == "film" else cover)(sys.argv)
