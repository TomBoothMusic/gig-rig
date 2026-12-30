#!/usr/bin/env python3
"""Makes firmware/shared/GearArt.h: the gear pictures for the footswitch screens.

Each effect on a footswitch screen is drawn as a simple picture of the gear it copies, in the
same finish as its small picture on the remote page's pedalboard (remote/gear.js): the shape, the
colour, the main knobs, the meter or the footswitch. No words, no names, no logos (the repository
is public; Tom's real names are put under the picture by the app, from his own file).

A picture is a short list of shapes (round-cornered boxes, circles and lines) in dots at full
size. The controller and the app draw them with the same code (SwitchTile.cpp), so this file
holds only numbers: adding or changing a picture never touches how anything is drawn.

    python3 tools/make_gear_art.py

Plain Python, nothing to install. After running it, build the app or tools/tile_sheet.cpp to look
(docs/switch-screens.md, "The gear pictures").

RULES (the numbers travel between two programs that are updated separately):
  - A picture's number is its place in PICTURES. Only ever add at the END; never reorder or remove.
  - A program older than a picture draws a plain stomp box in its place, so nothing breaks.
"""
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "firmware" / "shared" / "GearArt.h"

RECT, CIRCLE, LINE = 0, 1, 2
ALWAYS, LIT, UNLIT = 0, 1, 2

OUTLINE = 0x0b0c0d
CHROME, CHROME_HI, CHROME_LO = 0xc3c9cf, 0xe9edf0, 0x7c838a
RED_LAMP = 0xff3b30
CREAM = 0xf1e6c4
BLACK = 0x141416


def mix(c, d, t):
    """Colour c moved t of the way to colour d."""
    out = 0
    for shift in (16, 8, 0):
        a, b = (c >> shift) & 255, (d >> shift) & 255
        out |= int(round(a + (b - a) * t)) << shift
    return out


def light(c):
    r, g, b = (c >> 16) & 255, (c >> 8) & 255, c & 255
    return (r * 299 + g * 587 + b * 114) / 1000 > 150


class Pic:
    def __init__(self, ident, w, h, note):
        self.id, self.w, self.h, self.note, self.shapes = ident, w, h, note, []

    # ---- the three shapes the controller knows
    def rect(self, x, y, w, h, r, c, a=255, when=ALWAYS):
        self.shapes.append((RECT, when, a, c, (x, y, w, h, r)))

    def circle(self, cx, cy, r, c, a=255, when=ALWAYS):
        self.shapes.append((CIRCLE, when, a, c, (cx, cy, r, 0, 0)))

    def line(self, x0, y0, x1, y1, width, c, a=255, when=ALWAYS):
        self.shapes.append((LINE, when, a, c, (x0, y0, x1, y1, width)))

    # ---- made of those
    def box(self, x, y, w, h, r, body):
        # A dark box gets a grey edge, the way its metal edge catches the light: else it vanishes on a black tile.
        rr, gg, bb = (body >> 16) & 255, (body >> 8) & 255, body & 255
        self.rect(x, y, w, h, r, 0x666c74 if (rr * 299 + gg * 587 + bb * 114) / 1000 < 70 else OUTLINE)
        self.rect(x + 2.5, y + 2.5, w - 5, h - 5, max(1, r - 2), body)

    def ring(self, cx, cy, r, width, c, inside):
        self.circle(cx, cy, r, c)
        self.circle(cx, cy, r - width, inside)

    def knob(self, cx, cy, r, cap=BLACK, angle=-40, skirt=None, pointer=None, chicken=False):
        """A knob seen from above: a dark rim, an optional skirt, the cap and its pointer. angle 0 = straight up."""
        self.circle(cx, cy, r + 1.6, OUTLINE)
        if skirt is not None:
            self.circle(cx, cy, r, skirt)
            self.circle(cx, cy, r * 0.66, OUTLINE)
            self.circle(cx, cy, r * 0.62, cap)
        else:
            self.circle(cx, cy, r, cap)
        if pointer is None:
            pointer = 0x111111 if light(cap) else 0xf4f4f1
        a = math.radians(angle)
        reach = r * (1.05 if chicken else 0.82)
        start = -0.45 * r if chicken else 0.0
        if chicken:     # a chicken-head: a long pointed bar over the round base
            self.line(cx + math.sin(a) * start, cy - math.cos(a) * start, cx + math.sin(a) * reach, cy - math.cos(a) * reach, r * 0.7, cap)
            self.line(cx, cy, cx + math.sin(a) * reach * 0.92, cy - math.cos(a) * reach * 0.92, max(1.6, r * 0.14), pointer)
        else:
            self.line(cx + math.sin(a) * r * 0.2, cy - math.cos(a) * r * 0.2, cx + math.sin(a) * reach, cy - math.cos(a) * reach, max(1.8, r * 0.18), pointer)

    def lamp(self, cx, cy, r, c=RED_LAMP):
        """Lit when the effect is on, dark when it is off."""
        self.circle(cx, cy, r * 2.2, c, a=70, when=LIT)
        self.circle(cx, cy, r + 0.8, OUTLINE)
        self.circle(cx, cy, r, c, when=LIT)
        self.circle(cx, cy, r, mix(c, 0x000000, 0.72), when=UNLIT)

    def foot(self, cx, cy, r):
        """The round metal footswitch."""
        self.circle(cx, cy, r + 2.2, OUTLINE)
        self.circle(cx, cy, r, CHROME_LO)
        self.circle(cx, cy - 0.6, r * 0.82, CHROME)
        self.circle(cx - r * 0.2, cy - r * 0.28, r * 0.34, CHROME_HI, a=200)

    def vu(self, x, y, w, h, needle=-25):
        """A lit meter window with its needle; dimmer when the effect is off."""
        self.rect(x - 2, y - 2, w + 4, h + 4, 3, OUTLINE)
        self.rect(x, y, w, h, 2, 0xf6e7b8, when=LIT)
        self.rect(x, y, w, h, 2, 0x8f8566, when=UNLIT)
        self.line(x + 4, y + h * 0.42, x + w - 4, y + h * 0.42, 1.2, 0x5a4a2a, a=160)
        self.line(x + w * 0.62, y + h * 0.42 - 1.2, x + w - 4, y + h * 0.42 - 1.2, 1.4, 0xc0281e, a=200)
        a = math.radians(needle)
        px, py = x + w / 2, y + h + 1
        self.line(px, py, px + math.sin(a) * h * 0.95, py - math.cos(a) * h * 0.95, 1.6, 0x111111)

    def rack(self, w, h, face, ears=CHROME):
        """A studio unit: its rack ears with their screw slots, and the front panel."""
        self.rect(0, 0, w, h, 4, OUTLINE)
        self.rect(2, 2, 14, h - 4, 2, ears)
        self.rect(w - 16, 2, 14, h - 4, 2, ears)
        for x in (9, w - 9):
            for y in (13, h - 13):
                self.rect(x - 3.5, y - 2, 7, 4, 2, OUTLINE)
        self.rect(17, 2, w - 34, h - 4, 2, face)


PICTURES = []


def picture(ident, w, h, note):
    p = Pic(ident, w, h, note)
    PICTURES.append(p)
    return p


# ---------------------------------------------------------------- the shapes many share

def stomp(ident, note, body, w=110, h=150):
    p = picture(ident, w, h, note)
    p.box(0, 0, w, h, 10, body)
    return p


def compact(ident, note, body, knobs, cap=0x1a1a1a, skirt=None, pointer=None, sliders=None, chicken=False):
    """A compact pedal: knobs at the top, its lamp, then the big black pedal plate the foot presses."""
    w, h = 100, 150
    p = picture(ident, w, h, note)
    p.box(0, 0, w, h, 9, body)
    if sliders:
        p.rect(9, 9, 82, 44, 3, 0x1b1c1e)
        for i, at in enumerate(sliders):
            x = 16 + i * 9.6
            p.line(x, 14, x, 47, 1.6, 0x55585c)
            p.rect(x - 3.2, 14 + 30 * at, 6.4, 5, 1.2, 0xf2f2ee)
    else:
        n = len(knobs)
        gap = 82 / n
        for i, angle in enumerate(knobs):
            p.knob(9 + gap * (i + 0.5), 27, 10.5 if n < 4 else 8.5, cap, angle, skirt=skirt, pointer=pointer, chicken=chicken)
    p.lamp(50, 8.5 if not sliders else 57, 3.2)
    p.rect(7, 63, 86, 81, 7, OUTLINE)
    p.rect(10, 66, 80, 75, 5, 0x202124)
    p.rect(15, 72, 70, 3, 1.5, 0x34363a)
    p.rect(41, 140, 18, 6, 2, OUTLINE)
    return p


def rocker(ident, note, body, tread=0x161618, stripe=None):
    """A pedal the foot rocks: the body, the rubber tread with its ridges."""
    w, h = 96, 150
    p = picture(ident, w, h, note)
    p.box(0, 0, w, h, 10, body)
    p.rect(11, 17, 74, 122, 6, OUTLINE)
    p.rect(13, 19, 70, 118, 5, tread)
    if stripe is not None:
        p.rect(30, 19, 36, 118, 3, stripe)
    for i in range(9):
        p.rect(18, 27 + i * 12, 60, 3, 1.5, mix(tread, 0xffffff, 0.16), a=200)
    p.lamp(48, 9, 3)
    return p


def amp(ident, note, tolex, panel, cloth, cap, skirt=None, knobs=4, cloth_lines=0x000000, w=156, h=126):
    p = picture(ident, w, h, note)
    p.box(0, 0, w, h, 10, tolex)
    p.rect(9, 9, w - 18, 34, 3, panel)
    gap = (w - 44) / knobs
    for i in range(knobs):
        p.knob(18 + gap * (i + 0.5), 26, 8, cap, -60 + 25 * i, skirt=skirt)
    p.lamp(w - 18, 26, 4.2)
    p.rect(9, 50, w - 18, h - 60, 3, OUTLINE)
    p.rect(11, 52, w - 22, h - 64, 2, cloth)
    for i in range(7):
        p.line(14, 58 + i * 8.5, w - 14, 58 + i * 8.5, 1.2, cloth_lines, a=60)
    return p


# ---------------------------------------------------------------- drives and boosts

p = stomp("ts", "Tube Screamer style: green, two big knobs and a small one, the wide square switch", 0x3fa35a)
p.knob(29, 31, 14, BLACK, -50)
p.knob(55, 25, 9, BLACK, 0)
p.knob(81, 31, 14, BLACK, 30)
p.lamp(55, 53, 4)
p.rect(25, 94, 60, 40, 5, 0xf1f2ef)
p.rect(30, 99, 50, 30, 3, 0x161616)

compact("bd", "Blues Driver style: blue compact pedal, three knobs", 0x2f6fd0, [-30, 0, 30], cap=0xe9dfbf, skirt=0x111111)

p = picture("klon", 130, 120, "Klon style: gold, three oxblood knobs, metal switch")
p.box(0, 0, 130, 120, 10, 0xcaa752)
p.rect(8, 8, 114, 104, 6, 0xd8b968, a=120)
for i, ang in enumerate((-40, 0, 40)):
    p.knob(28 + i * 37, 34, 14.5, 0x7d1d1d, ang)
p.lamp(112, 14, 3.6)
p.foot(65, 88, 13)

p = picture("marshall", 160, 104, "Amp in a box: a black amp head with its gold control panel")
p.box(0, 0, 160, 104, 9, 0x19191a)
p.rect(8, 8, 144, 46, 3, 0x232325)
for i in range(6):
    p.line(12, 14 + i * 7, 148, 14 + i * 7, 1.2, 0x000000, a=90)
p.rect(8, 8, 144, 46, 3, 0xe8e2d0, a=30)
p.rect(7, 60, 146, 34, 4, OUTLINE)
p.rect(9, 62, 142, 30, 3, 0xcfae55)
for i in range(6):
    p.knob(22 + i * 21, 77, 7.5, 0xe2c36a, -50 + 18 * i, pointer=0x111111)
p.lamp(146, 77, 3.4)

p = picture("fuzz", 140, 140, "Fuzz Face style: the round red pedal, two black knobs, metal switch")
p.circle(70, 70, 69, OUTLINE)
p.circle(70, 70, 66, 0xc0362c)
p.circle(70, 70, 66, 0xffffff, a=18)
p.circle(70, 74, 60, 0xb23a2e)
p.knob(43, 52, 14, BLACK, -40)
p.knob(97, 52, 14, BLACK, 30)
p.lamp(70, 22, 3.6)
p.foot(70, 102, 14)

p = stomp("boost", "Clean boost: white box, two cream knobs, metal switch", 0xeeeeea)
p.knob(31, 32, 13, 0xf3ead2, -30, pointer=0x2a2a2a)
p.knob(79, 32, 13, 0xf3ead2, 20, pointer=0x2a2a2a)
p.rect(22, 63, 66, 5, 2.5, 0xc8a24a)
p.lamp(55, 82, 3.6)
p.foot(55, 115, 14)

# ---------------------------------------------------------------- bass

def bass_box(ident, note, frame):
    p = stomp(ident, note, 0x17181a)
    p.rect(7, 7, 96, 136, 6, frame)
    p.rect(10, 10, 90, 130, 4, 0x17181a)
    for i, ang in enumerate((-60, -10, 20, 50)):
        p.knob(22 + i * 22, 28, 8, BLACK, ang)
    p.lamp(88, 52, 3.4)
    p.foot(55, 112, 14)

bass_box("bass9", "Bass9 copy: black box in a white frame, four knobs, metal switch", 0xf2f2ee)
bass_box("chordbass", "Chord bass: the same box, a sea-green frame", 0x8fd0c8)

# ---------------------------------------------------------------- compressors, EQ, gate

p = picture("comp", 190, 80, "1176 style: a black rack unit, two big knobs and the VU between them (Tom, 17 Dec 2026)")
p.rack(190, 80, 0x17181b)
p.knob(46, 40, 17, 0xd8d9db, -30, skirt=0x101010)
p.vu(74, 18, 42, 32)
p.knob(144, 40, 17, 0xd8d9db, 40, skirt=0x101010)
p.lamp(95, 64, 2.6)

p = picture("la2a", 190, 80, "LA-2A style: a grey rack unit, two big black knobs, the VU in the middle")
p.rack(190, 80, 0xb9bcc0)
p.knob(46, 40, 18, BLACK, -20)
p.vu(74, 16, 42, 34)
p.knob(144, 40, 18, BLACK, 20)
p.lamp(95, 66, 2.6)

p = picture("buscomp", 190, 80, "Bus compressor: dark grey rack unit, the VU on the left, blue-capped knobs")
p.rack(190, 80, 0x34373c)
p.vu(26, 20, 44, 34)
for i in range(3):
    p.knob(96 + i * 28, 38, 10, 0x5b8fd0, -40 + 40 * i, skirt=0x26282b)
p.lamp(164, 64, 2.6)

p = picture("enhancer", 190, 80, "Source enhancer: pale blue-grey rack unit, three cream knobs, the first red")
p.rack(190, 80, 0xcfd8e0)
for i, cap in enumerate((0xc81f2b, CREAM, CREAM)):
    p.knob(58 + i * 37, 38, 12, cap, -30 + 30 * i)
p.lamp(160, 22, 2.8)

p = picture("warmth", 190, 80, "Valve preamp: a black rack unit, knobs and a glowing valve")
p.rack(190, 80, 0x151618)
for i in range(3):
    p.knob(44 + i * 28, 40, 10, 0x2b2c2f, -50 + 40 * i, pointer=0xe9e9e9)
p.rect(128, 18, 22, 44, 10, 0x2a2016)
p.rect(132, 24, 14, 32, 6, 0xff8a1c, when=LIT)
p.rect(132, 24, 14, 32, 6, 0x5a3412, when=UNLIT)
p.lamp(160, 64, 2.6)

p = picture("tape", 190, 86, "Tape machine: a cream deck, two reels and two knobs")
p.rack(190, 86, 0xd6d3ca)
for cx in (44, 86):
    p.circle(cx, 42, 19, OUTLINE)
    p.circle(cx, 42, 17, 0xb9bdc1)
    p.circle(cx, 42, 6, 0x6d7177)
    for k in range(3):
        a = math.radians(k * 120 + 30)
        p.circle(cx + math.sin(a) * 11, 42 - math.cos(a) * 11, 3.6, 0x8a8f95)
p.line(44, 61, 86, 61, 1.6, 0x4a3a2a)
p.knob(124, 42, 12, 0x3c3e42, -30)
p.knob(154, 42, 12, 0x3c3e42, 30)
p.lamp(139, 72, 2.4)

p = picture("peq", 190, 80, "Channel EQ: a dark rack unit, four coloured knobs")
p.rack(190, 80, 0x2b3440)
for i, cap in enumerate((0x8a6248, 0x5b8fd0, 0x4f9a5e, 0xc94a4f)):
    p.knob(48 + i * 32, 38, 11, cap, -40 + 25 * i, skirt=0x1e242c)
p.lamp(160, 66, 2.4)

p = picture("mixcomp", 190, 80, "Mixer compressor: a black rack unit, three knobs and the VU on the right")
p.rack(190, 80, 0x1c1d20)
for i in range(3):
    p.knob(40 + i * 28, 40, 10, 0x9ea4aa, -40 + 40 * i, skirt=0x121212)
p.vu(122, 20, 44, 34)
p.lamp(144, 66, 2.4)

compact("eq", "Graphic EQ: a pale grey compact pedal with its sliders", 0xd5dade, [], sliders=[0.55, 0.35, 0.20, 0.30, 0.50, 0.40, 0.60, 0.45])
compact("gate", "Noise gate: a white compact pedal, three black knobs", 0xeeeeea, [-40, 10, 40], cap=BLACK)

p = picture("body", 110, 150, "Acoustic body: a black box with gold rings, one big knob")
p.box(0, 0, 110, 150, 10, 0x121212)
for r in (46, 36, 26):
    p.ring(55, 48, r, 2, 0xd9a93a, 0x121212)
p.knob(55, 48, 13, BLACK, 20)
p.lamp(94, 12, 3.4, 0xffb020)
p.foot(55, 118, 14)

# ---------------------------------------------------------------- modulation

compact("chorus", "Chorus: a sky-blue compact pedal, two knobs", 0x45c1e8, [-20, 30], cap=0xd8d8d6, skirt=0x111111)
compact("vibrato", "Vibrato: a blue compact pedal, two knurled knobs", 0x3b86dd, [-30, 40], cap=0x1a1a1a, pointer=0xf07a1a)
compact("tremolo", "Tremolo: a teal compact pedal, three cream knobs", 0x1f9e90, [-30, 0, 40], cap=0xe9dfbf, skirt=0x111111)
compact("flanger", "Flanger: a magenta compact pedal, four knobs", 0xa63cab, [-40, 0, 20, 50], cap=0xe9e9e9, skirt=0x111111)

p = picture("univibe", 130, 118, "Uni-Vibe: a black box, two chicken-head knobs, metal switch")
p.box(0, 0, 130, 118, 9, 0x151619)
p.rect(7, 7, 116, 104, 6, 0x6c7178, a=90)
p.rect(9, 9, 112, 100, 5, 0x151619)
p.knob(38, 38, 14, 0x0e0e0f, -45, chicken=True, pointer=0xf2f2f2)
p.knob(92, 38, 14, 0x0e0e0f, 35, chicken=True, pointer=0xf2f2f2)
p.lamp(65, 20, 3.4)
p.foot(65, 86, 13)

# ---------------------------------------------------------------- delays and reverbs

p = picture("analogdelay", 130, 130, "Analog delay: dark green, four black knobs, blue lamp, metal switch")
p.box(0, 0, 130, 130, 10, 0x1f5a35)
for k in range(0, 22, 2):     # its sparkle (every other fleck since 28 Dec 2026: room in the controller's store for the spatial chorus)
    p.circle(12 + (k * 37) % 106, 60 + (k * 23) % 60, 1.1, 0x5fae7a, a=140)
for i, ang in enumerate((-50, -10, 20, 50)):
    p.knob(22 + i * 29, 28, 10.5, BLACK, ang)
p.lamp(115, 52, 3.2, 0x2f8bff)
p.foot(65, 98, 14)

p = picture("digitaldelay", 170, 112, "Digital delay: a big green box, a silver strip of knobs, four small switches")
p.box(0, 0, 170, 112, 9, 0x5bae6a)
p.rect(8, 8, 154, 40, 4, 0xd6dbde)
for i in range(5):
    p.knob(26 + i * 29.5, 28, 9.5, 0x1a1a1a, -60 + 30 * i, chicken=True)
for i in range(4):
    p.foot(28 + i * 38, 84, 9)
    p.lamp(28 + i * 38, 60, 2.6)

p = picture("tapedelay", 180, 84, "Tape echo: a grey unit, the VU on the left, a green panel of knobs")
p.box(0, 0, 180, 84, 7, 0xd4d7d9)
p.rect(6, 6, 168, 10, 2, 0x202124)
p.vu(14, 26, 40, 30)
p.rect(64, 22, 106, 52, 4, 0x2f7a4c)
for i in range(3):
    p.knob(84 + i * 32, 44, 10, 0xe6e6e2, -30 + 30 * i, skirt=0x161616)
p.lamp(160, 66, 2.4)

amp("spring", "Spring reverb: a brown cabinet, three cream knobs, wheat cloth", 0x6b4a2c, 0x4a3420, 0xd8c48c, CREAM, knobs=3, cloth_lines=0x8a6f3a)

p = picture("plate", 190, 80, "Plate reverb: a cream unit with an orange edge, two knobs and a meter")
p.rack(190, 80, 0xc8742c)
p.rect(20, 6, 150, 68, 3, 0xeee9dc)
p.knob(48, 40, 12, BLACK, -30)
p.knob(84, 40, 12, BLACK, 30)
p.vu(118, 20, 40, 32)
p.lamp(102, 66, 2.4)

p = picture("room", 180, 90, "Digital reverb: a grey box with a black remote panel, small faders and red digits")
p.box(0, 0, 180, 90, 7, 0xdcdfe2)
p.rect(10, 10, 160, 70, 4, 0x18191b)
p.rect(18, 18, 30, 14, 2, 0x2a0a0a)
p.rect(21, 21, 24, 8, 1, 0xff3b30, when=LIT)
p.rect(21, 21, 24, 8, 1, 0x5a1612, when=UNLIT)
for i, at in enumerate((0.3, 0.6, 0.45, 0.7, 0.25, 0.5)):
    x = 70 + i * 16
    p.line(x, 20, x, 70, 1.4, 0x5d6066)
    p.rect(x - 5, 20 + 42 * at, 10, 7, 1.5, 0xf2f2ee)
p.lamp(32, 58, 3)

p = picture("ir", 190, 80, "Response file player: a black rack unit, two knobs, a green screen")
p.rack(190, 80, 0x16171a)
p.knob(46, 40, 13, CHROME, -30, skirt=0x0e0e0e)
p.knob(80, 40, 13, CHROME, 30, skirt=0x0e0e0e)
p.rect(106, 26, 56, 28, 3, OUTLINE)
p.rect(108, 28, 52, 24, 2, 0x0f3a1c)
p.line(116, 40, 152, 40, 3, 0x45e07a, when=LIT)
p.lamp(134, 66, 2.4)

p = picture("limiter", 190, 80, "Limiter: a black rack unit, two knobs and a row of lamps")
p.rack(190, 80, 0x16171a)
p.knob(44, 40, 12, CHROME, -20, skirt=0x0e0e0e)
p.knob(76, 40, 12, CHROME, 30, skirt=0x0e0e0e)
for i in range(6):
    c = 0x37d05a if i < 4 else (0xffc21a if i < 5 else 0xff3b30)
    p.rect(104 + i * 10, 34, 7, 12, 1.5, c, when=LIT)
    p.rect(104 + i * 10, 34, 7, 12, 1.5, mix(c, 0, 0.7), when=UNLIT)

p = picture("linedelay", 190, 80, "Line delay: a black rack unit, one knob, a green screen")
p.rack(190, 80, 0x16171a)
p.knob(56, 40, 15, CHROME, 10, skirt=0x0e0e0e)
p.rect(96, 26, 66, 28, 3, OUTLINE)
p.rect(98, 28, 62, 24, 2, 0x0f3a1c)
p.line(106, 40, 150, 40, 3, 0x45e07a, when=LIT)

p = picture("notches", 190, 80, "Notch filters: a black rack unit, four small knobs")
p.rack(190, 80, 0x16171a)
for i in range(4):
    p.knob(48 + i * 30, 40, 9.5, CHROME, -40 + 25 * i, skirt=0x0e0e0e)
p.lamp(160, 40, 2.6)

compact("mixeq", "Mixer EQ: a slate grey pedal, three knobs", 0x56606b, [-40, 0, 40], cap=BLACK)

# ---------------------------------------------------------------- pedals the foot rocks, and the voice

rocker("whammy", "Whammy style: bright red with its black tread", 0xd2232a, tread=0x131314, stripe=0xb21c22)
rocker("wah", "Wah: black, with its ridged rubber tread", 0x1b1b1d, tread=0x242426)
rocker("volume", "Volume pedal: silver grey, black tread", 0xb8bcc0, tread=0x1a1a1c)

p = stomp("harmony", "Vocal harmony: a blue box, three silver knobs, metal switch", 0x3940c8)
for i, ang in enumerate((-40, 0, 40)):
    p.knob(27 + i * 28, 30, 10.5, CHROME, ang, pointer=0x222222)
p.lamp(94, 58, 3.4)
p.foot(55, 112, 14)

amp("amp", "Amp model: a black combo, black panel with silver-skirted knobs, silver cloth",
    0x1c1c1c, 0x101010, 0xb9bbb4, 0x111111, skirt=0xc9c9c9, cloth_lines=0x44464a)

# ---------------------------------------------------------------- not effects: jobs a switch can have

rocker("@expression", "The expression pedal (Toe switch, Pedal toe): dark grey, black tread", 0x4a4f55, tread=0x18191b)

p = stomp("@tuner", "Tuner: a black pedal with the purple strobe lit up", 0x17181a)
p.rect(12, 14, 86, 48, 5, OUTLINE)
p.rect(14, 16, 82, 44, 4, 0x1d1030)
for i in range(7):
    p.rect(19 + i * 11.5, 22, 7, 32, 2, 0x9a5cff, when=LIT)
    p.rect(19 + i * 11.5, 22, 7, 32, 2, 0x3b2560, when=UNLIT)
p.lamp(55, 78, 3.4, 0x37d05a)
p.foot(55, 115, 14)

p = stomp("@tap", "Tap tempo: a small grey box with one big lamp", 0x50565e)
p.circle(55, 46, 22, OUTLINE)
p.circle(55, 46, 19, 0xff3b30, when=LIT)
p.circle(55, 46, 32, 0xff3b30, a=60, when=LIT)
p.circle(55, 46, 19, 0x4a1210, when=UNLIT)
p.circle(49, 40, 6, 0xffffff, a=90)
p.foot(55, 112, 14)

p = picture("@take", 150, 96, "Test take: a small recorder, two reels and its red record lamp")
p.box(0, 0, 150, 96, 8, 0x2b2d31)
for cx in (42, 108):
    p.circle(cx, 40, 22, OUTLINE)
    p.circle(cx, 40, 20, 0xb9bdc1)
    p.circle(cx, 40, 7, 0x6d7177)
p.line(42, 62, 108, 62, 1.8, 0x5a4028)
p.lamp(75, 80, 5)

p = picture("@ab", 140, 100, "A/B: a grey box with two switches and two lamps")
p.box(0, 0, 140, 100, 9, 0x7c848c)
p.lamp(40, 20, 4, 0x37d05a)
p.lamp(100, 20, 4)
p.foot(40, 64, 15)
p.foot(100, 64, 15)


# ---------------------------------------------------------------- effects added after 17 Dec 2026 (only ever add here, at the end)

p = stomp("noisesnare", "Noise snare: a silver box with a snare's wires across it, two big knobs", 0xcfd3d6)
p.rect(8, 58, 94, 26, 4, 0x8b9197)
for i in range(9):
    p.line(13, 62 + i * 2.3, 97, 62 + i * 2.3, 0.9, 0xeef1f3)
p.rect(8, 58, 5, 26, 2, 0x5e646a)
p.rect(97, 58, 5, 26, 2, 0x5e646a)
p.knob(34, 30, 13, BLACK, -30)
p.knob(76, 30, 13, BLACK, 35)
p.lamp(55, 12, 3.2)
p.foot(55, 118, 14)


p = picture("hall", 190, 80, "Hall reverb: a midnight blue studio unit, red digits, four knobs and a row of small faders")
p.rack(190, 80, 0x1d2a44)
p.rect(24, 10, 34, 14, 2, 0x2a0a0a)
p.rect(27, 13, 28, 8, 1, 0xff3b30, when=LIT)
p.rect(27, 13, 28, 8, 1, 0x5a1612, when=UNLIT)
for i, ang in enumerate((-40, 10, -10, 40)):
    p.knob(78 + i * 24, 22, 8.5, 0xc9ccd1, ang)
for i, at in enumerate((0.4, 0.6, 0.3, 0.7, 0.5, 0.35)):
    x = 80 + i * 14
    p.line(x, 42, x, 72, 1.3, 0x55607a)
    p.rect(x - 4, 42 + 24 * at, 8, 6, 1.5, 0xf2f2ee)
p.lamp(41, 60, 3)

p = picture("studiodelay", 190, 80, "Studio delay: a graphite studio unit, red digits, four knobs and a row of small faders")
p.rack(190, 80, 0x2b2d31)
p.rect(24, 10, 34, 14, 2, 0x2a0a0a)
p.rect(27, 13, 28, 8, 1, 0xff3b30, when=LIT)
p.rect(27, 13, 28, 8, 1, 0x5a1612, when=UNLIT)
for i, ang in enumerate((-20, 30, -30, 10)):
    p.knob(78 + i * 24, 22, 8.5, 0xc9ccd1, ang)
for i, at in enumerate((0.6, 0.3, 0.5, 0.7)):       # four faders, not six, since 28 Dec 2026: room in the controller's store
    x = 82 + i * 22
    p.line(x, 42, x, 72, 1.3, 0x5d6066)
    p.rect(x - 4, 42 + 24 * at, 8, 6, 1.5, 0xf2f2ee)
p.lamp(41, 60, 3)


# ---------------------------------------------------------------- writing the file

def fmt(v):
    s = "%.2f" % v
    return ("0.00" if s == "-0.00" else s).rstrip("0") + "f"     # "12.f", "0.5f": always a point


# Split and Join (27 Dec 2026): grey boxes with the two paths drawn on them.
p = stomp("split", "Split: a grey box, one line in and two out", 0xb9bec4)
p.line(55, 30, 55, 52, 3, 0x2a2a2a)
p.line(55, 52, 32, 78, 3, 0x2a2a2a)
p.line(55, 52, 78, 78, 3, 0x2a2a2a)
p.lamp(55, 14, 3.2)
p.foot(55, 118, 14)

p = stomp("splitamp", "Amp side: a grey box, two lines with the right one marked", 0xb9bec4)
p.line(34, 28, 34, 82, 3, 0x2a2a2a)
p.line(76, 28, 76, 82, 3, 0xc8a24a)
p.rect(66, 46, 20, 16, 3, 0xc8a24a)
p.lamp(55, 14, 3.2)
p.foot(55, 118, 14)

p = stomp("join", "Join: a grey box, two lines into one, a black knob", 0xb9bec4)
p.line(32, 24, 55, 50, 3, 0x2a2a2a)
p.line(78, 24, 55, 50, 3, 0x2a2a2a)
p.line(55, 50, 55, 66, 3, 0x2a2a2a)
p.knob(55, 80, 11, BLACK, 0)
p.lamp(55, 12, 3.2)
p.foot(55, 120, 13)


# The classic digital reverb (27 Dec 2026): the old studio unit's remote, a cream box with red digits, a row of program buttons and six faders.
p = picture("classicverb", 190, 80, "Classic digital reverb: the cream remote as the app draws it: red program digits between two keys, two black fader windows, a row of knobs, two blue keys (redrawn 28 Dec 2026)")
p.rack(190, 80, 0xddd8ca)
p.rect(24, 12, 9, 9, 1.5, 0x2a2c30)
p.rect(36, 10, 30, 13, 2, 0x2a0a0a)
p.rect(39, 13, 24, 7, 1, 0xff3b30, when=LIT)
p.rect(39, 13, 24, 7, 1, 0x5a1612, when=UNLIT)
p.rect(69, 12, 9, 9, 1.5, 0x2a2c30)
p.lamp(51, 31, 2.2)
for left, ats in ((86, (0.55, 0.6, 0.4)), (132, (0.1, 0.55, 0.85))):
    p.rect(left, 7, 42, 40, 2, 0x16171a)
    for i, at in enumerate(ats):
        x = left + 8 + i * 13
        p.line(x, 12, x, 42, 1.2, 0x5d6066)
        p.rect(x - 5, 12 + 25 * at, 10, 5, 1, 0xf2f2ee)
for i in range(5):
    p.knob(30 + i * 22, 62, 6.5 if i else 8, 0x5a5d62, -40 + 25 * i)
p.rect(140, 58, 12, 8, 1.5, 0x2f8bff, when=LIT)
p.rect(140, 58, 12, 8, 1.5, 0x1a3150, when=UNLIT)
p.rect(156, 58, 12, 8, 1.5, 0x2f8bff, when=LIT)
p.rect(156, 58, 12, 8, 1.5, 0x1a3150, when=UNLIT)

# The delays from Tom's table (28 Dec 2026). Added at the end: only add here.
p = picture("dyndelay", 190, 80, "Dynamic digital delay: a black studio rack, three white-lined sections with red digits, and a row of keys")
p.rack(190, 80, 0x131416)
for i, w in enumerate((44, 40, 40)):
    x = 24 + (0, 50, 96)[i]
    p.line(x, 12, x + w, 12, 1, 0xd5dae2)
    p.line(x, 48, x + w, 48, 1, 0xd5dae2)
    p.line(x, 12, x, 48, 1, 0xd5dae2)
    p.line(x + w, 12, x + w, 48, 1, 0xd5dae2)
    p.rect(x + 6, 18, w - 12, 12, 2, 0x2a0a0a)
    p.rect(x + 9, 21, w - 18, 6, 1, 0xff3b30, when=LIT)
    p.rect(x + 9, 21, w - 18, 6, 1, 0x5a1612, when=UNLIT)
    p.rect(x + 6, 36, 12, 7, 1.5, 0x3a3d42)
    p.rect(x + w - 18, 36, 12, 7, 1.5, 0x3a3d42)
for i in range(9):
    p.rect(26 + i * 16, 58, 11, 9, 1.5, 0x3a3d42)
p.lamp(171, 62, 3)

# The saturator (28 Dec 2026).
p = picture("sat", 190, 80, "Saturator: a dark grey studio unit, three coloured band blocks over a row of knobs and a glowing valve")
p.rack(190, 80, 0x2a2c30)
for i, (x, w, c) in enumerate(((22, 40, 0xe0a050), (64, 52, 0xf0c070), (118, 34, 0x8ab4e0))):
    p.rect(x, 12, w, 16, 2, c, when=LIT)
    p.rect(x, 12, w, 16, 2, 0x4a4c50, when=UNLIT)
for i, ang in enumerate((-40, 0, 30, -10)):
    p.knob(36 + i * 28, 52, 9, 0x141516, ang, pointer=0xe9e9e9)
p.rect(156, 36, 14, 30, 6, 0xff8a1c, when=LIT)
p.rect(156, 36, 14, 30, 6, 0x5a3412, when=UNLIT)

p = picture("tapeecho", 190, 84, "Three-head tape echo: a black unit, the meter on the left, a long green panel with the big selector and a row of knobs")
p.box(0, 0, 190, 84, 7, 0x16181a)
p.rect(6, 6, 178, 8, 2, 0xd4d7d9)
p.vu(10, 22, 36, 28)
p.knob(28, 64, 6, 0xe6e6e2, -20, skirt=0x161616)
p.rect(54, 20, 130, 56, 4, 0x2f6a35)
p.knob(74, 48, 13, 0xe6e6e2, -60, skirt=0x161616)
for i in range(6):
    p.knob(100 + i * 13, 54, 4.5 if i < 2 else 5.5, 0xe6e6e2, -30 + 20 * i, skirt=0x161616)
p.rect(98, 26, 62, 9, 1.5, 0x111312)
p.lamp(174, 30, 2.4)

p = picture("delayproc", 190, 80, "Digital delay processor: a black studio rack with blue lines, big red figures in the middle and a row of grey knobs")
p.rack(190, 80, 0x101216)
p.line(24, 14, 166, 14, 1, 0x5f8fd6)
p.line(24, 66, 166, 66, 1, 0x5f8fd6)
for i in range(3):
    p.knob(34 + i * 20, 40, 7, 0x8d9299, -40 + 30 * i)
p.rect(92, 28, 34, 22, 2, 0x2a0a0a)
p.rect(96, 33, 26, 12, 1, 0xff3b30, when=LIT)
p.rect(96, 33, 26, 12, 1, 0x5a1612, when=UNLIT)
for i in range(4):
    p.knob(136 + i * 10, 40, 4, 0x8d9299, -40 + 25 * i)
p.lamp(171, 22, 2.4)

p = picture("drumecho", 190, 80, "Drum echo: the gold panel as the app draws it: the green eye window on the left, four black knobs, the small selector, the big twelve-place switch and the green ON key (redrawn 28 Dec 2026)")
p.rack(190, 80, 0xc9a24a)
p.rect(22, 12, 36, 56, 3, 0xb8913d)
p.rect(25, 24, 30, 24, 2, OUTLINE)
p.rect(27, 26, 26, 20, 1.5, 0x4dff8a, when=LIT)
p.rect(27, 26, 26, 20, 1.5, 0x1d5a33, when=UNLIT)
p.line(40, 45, 46, 31, 1.2, 0x10301a)
for row in range(2):
    for col in range(2):
        p.knob(76 + col * 26, 26 + row * 28, 7.5, 0x17181b, -40 + 50 * col - 20 * row)
p.knob(128, 32, 6, 0x17181b, 0)
p.knob(154, 32, 11, 0x17181b, 40, skirt=0xd8d9db)
p.rect(144, 54, 20, 11, 2, 0x37d05a, when=LIT)
p.rect(144, 54, 20, 11, 2, 0x1d4a2a, when=UNLIT)

p = picture("tubedelay", 190, 80, "Tube doubler: the slate blue panel as the app draws it: the meter with its two red keys, two rows of four knobs, the COILS and COLOR keys (redrawn 28 Dec 2026)")
p.rack(190, 80, 0x3c4a5a)
p.vu(24, 12, 32, 24)
p.rect(24, 46, 13, 9, 1.5, 0xe0302a, when=LIT)
p.rect(24, 46, 13, 9, 1.5, 0x5a1612, when=UNLIT)
p.rect(41, 46, 15, 9, 1.5, 0xe0302a)
for row in range(2):
    for col in range(4):
        p.knob(72 + col * 18, 24 + row * 30, 5.5, 0x17181b, -30 + 20 * col)
for row in range(2):
    for col in range(2):
        p.rect(144 + col * 14, 28 + row * 18, 11, 12, 1.5, 0xe9e9e4)

p = picture("deluxedelay", 180, 110, "Deluxe analog delay: the box from Tom's photo: brushed metal, a black panel cut on the slant with the red name label and the footswitch, four knobs on the metal and the two small keys (redrawn 28 Dec 2026)")
p.box(0, 0, 180, 110, 6, 0xc6c9cc)
p.rect(3, 58, 121, 49, 3, 0x111214)          # the black panel: square below the slant ...
for k in range(6):                            # ... and in steps up to it (overlapping, on whole dots: no seams)
    top = 3 + k * 10
    p.rect(3, top, round((top - 3) / 0.471) + 1, 12, 0 if k else 2, 0x111214)
p.line(7.3, 9.8, 120.6, 62.8, 10, 0x111214)  # the slant itself, smooth
p.lamp(8, 51, 2.4)
p.foot(18, 51, 7)
p.rect(7, 66, 30, 10, 1, 0xd2232a)
p.line(7, 83, 46, 83, 2.2, 0xe9e9e4)
p.line(7, 92, 40, 92, 2.2, 0xe9e9e4)
p.knob(100, 83, 6.5, 0x2a2b2e, -20, pointer=0xe9e9e9)
p.knob(100, 28, 7.5, BLACK, 0)
for i, ang in enumerate((-20, 40, 10)):
    p.knob(149, 28 + i * 28, 7.5, BLACK, ang)
p.rect(136, 7, 12, 8, 1.5, 0x26272a)
p.rect(151, 7, 12, 8, 1.5, 0xe9e9e4)
p.circle(113, 48, 1.8, 0xff3b30, when=LIT)
p.circle(113, 48, 1.8, 0x5a1612, when=UNLIT)

p = picture("spatialchorus", 190, 80, "Spatial chorus: a black studio unit with dark handles, five long keys (orange, three ivory, one grey) and a tall red level window")
p.rect(0, 0, 190, 80, 4, OUTLINE)
p.rect(2, 2, 186, 76, 2, 0x101012)
p.rect(5, 12, 9, 56, 2, 0x2a2b2f)
p.rect(176, 12, 9, 56, 2, 0x2a2b2f)
for i, c in enumerate((0xee5a26, 0xf1ead8, 0xf1ead8, 0xf1ead8, 0xc9c7c0)):
    p.rect(26 + i * 19, 24, 18, 15, 1.5, c)
p.lamp(46, 54, 2.2)
p.rect(131, 10, 1.4, 60, 0, 0xe9e8e2)
p.rect(141, 14, 8, 52, 1, 0x5a0d11)
p.rect(142.5, 32, 5, 32.5, 1, 0xff3a25, when=LIT)
p.rect(159, 10, 1.4, 60, 0, 0xe9e8e2)

# The two studio equalisers of a channel's EQ place (28 Dec 2026).
p = picture("programeq", 190, 96, "Passive program equaliser: a tall blue studio unit, four big black dials along the top, pointer switches and one dial under them, a red lamp")
p.rect(0, 0, 190, 96, 3, OUTLINE)
p.rect(2, 2, 186, 92, 2, 0x33718d)
for x in (10, 180):
    for y in (22, 74):
        p.circle(x, y, 2.6, 0xd4d7d9)
for x, ang in ((46, -40), (72, -100), (114, 0), (140, -130)):
    p.knob(x, 30, 10.5, 0x141516, ang, pointer=0xf4f4f1)
p.knob(59, 66, 6, 0x141516, 20, chicken=True)
p.knob(93, 66, 10.5, 0x141516, 30, pointer=0xf4f4f1)
p.knob(127, 66, 6, 0x141516, 40, chicken=True)
p.knob(164, 26, 5, 0x141516, 30, chicken=True)
p.lamp(164, 54, 3.0)
p.rect(26, 60, 5, 14, 2, 0xd4d7d9)

p = picture("consoleeq", 190, 80, "Console channel equaliser: a dark blue-grey module, one red knob, three grey knobs (two inside silver rings), one blue knob, two ivory keys")
p.rect(0, 0, 190, 80, 3, OUTLINE)
p.rect(2, 2, 186, 76, 2, 0x3e4b57)
p.knob(28, 40, 11, 0xc3262e, 90, pointer=0xffffff)
p.circle(61, 40, 13, 0x12161a)
p.knob(61, 40, 8, 0x838d96, -140, pointer=0xffffff)
for x, ang in ((94, 160), (127, -170)):
    p.circle(x, 40, 13.5, OUTLINE)
    p.circle(x, 40, 12.5, 0xd4d7d9)
    p.knob(x, 40, 7.5, 0x838d96, ang, pointer=0xffffff)
p.circle(158, 40, 13, 0x12161a)
p.knob(158, 40, 9, 0x1f5f8f, 150, pointer=0xffffff)
p.rect(175, 18, 9, 21, 1, 0xf2efe6)
p.rect(175, 40, 9, 21, 1, 0xfbe49a, when=LIT)
p.rect(175, 40, 9, 21, 1, 0xa9a69c, when=UNLIT)

p = picture("steelplate", 200, 76, "Steel plate reverb: a cream panel in a wooden frame, three time gauges with red needles, a red lamp, a meter")
p.rect(0, 0, 200, 76, 3, 0x9a5827)
p.rect(5, 5, 190, 66, 2, 0xe6e3d8)
for i, at in enumerate((0.45, 0.6, 0.3)):
    x = 22 + i * 26
    p.rect(x, 11, 22, 46, 3, 0x17181a)
    p.rect(x + 5, 16, 12, 30, 1, 0xefe6c4)
    p.line(x + 9, 46 - 30 * at, x + 17, 46 - 30 * at, 2.2, 0xd3261a)
p.knob(112, 52, 6.5, BLACK, -30)
p.lamp(112, 28, 3.4)
p.rect(136, 11, 50, 34, 3, 0x8d8a7e)
p.rect(139, 14, 44, 28, 2, 0xf6e7b8, when=LIT)
p.rect(139, 14, 44, 28, 2, 0x8f8566, when=UNLIT)
p.line(161, 43, 150, 20, 1.6, 0x111111)
p = picture("lampvibe", 130, 118, "Photocell vibe (circuit): the same black box, two chicken-head knobs, metal switch")
p.box(0, 0, 130, 118, 9, 0x151619)
p.rect(7, 7, 116, 104, 6, 0x6c7178, a=90)
p.rect(9, 9, 112, 100, 5, 0x151619)
p.knob(38, 38, 14, 0x0e0e0f, -45, chicken=True, pointer=0xf2f2f2)
p.knob(92, 38, 14, 0x0e0e0f, 35, chicken=True, pointer=0xf2f2f2)
p.lamp(65, 20, 3.4)
p.foot(65, 86, 13)

p = picture("horseman", 130, 120, "Gold overdrive (circuit): the same gold box, three oxblood knobs, metal switch")
p.box(0, 0, 130, 120, 10, 0xcaa752)
p.rect(8, 8, 114, 104, 6, 0xd8b968, a=120)
for i, ang in enumerate((-40, 0, 40)):
    p.knob(28 + i * 37, 34, 14.5, 0x7d1d1d, ang)
p.lamp(112, 14, 3.6)
p.foot(65, 88, 13)

p = picture("facefuzz", 140, 140, "Round fuzz (circuit): the same round red pedal, two black knobs, metal switch")
p.circle(70, 70, 69, OUTLINE)
p.circle(70, 70, 66, 0xc0362c)
p.circle(70, 70, 66, 0xffffff, a=18)
p.circle(70, 74, 60, 0xb23a2e)
p.knob(43, 52, 14, BLACK, -20)
p.knob(97, 52, 14, BLACK, 50)
p.lamp(70, 22, 3.6)
p.foot(70, 102, 14)

rocker("circuitwah", "Wah (circuit): the same black rocker and ridged tread, a chrome strip at the toe", 0x1b1b1d, tread=0x242426)
PICTURES[-1].rect(13, 19, 70, 5, 2, 0xb9bdc2)

p = picture("deesser", 56, 150, "De-esser: a tall black module, a column of red lamps, a yellow knob over a black one")
p.rect(0, 0, 56, 150, 3, OUTLINE)
p.rect(2, 2, 52, 146, 2, 0x121214)
p.circle(28, 8, 4, 0x2a2a2c)
for i in range(10):
    p.circle(13, 20 + i * 7, 2.2, 0x4a0d0a)
    if i < 4:
        p.circle(13, 20 + i * 7, 2.2, RED_LAMP, when=LIT)
p.circle(40, 24, 5, 0x2a2a2c)
p.lamp(44, 36, 2.2)
p.circle(40, 54, 5, 0x2a2a2c)
p.knob(28, 96, 11, 0xe9e04a, 0, pointer=0x111111)
p.knob(28, 124, 10, BLACK, 0, pointer=0xf2f2f2)
p.rect(25, 136, 6, 12, 2, 0x1c1c1c)
compact("wavetrem", "Tremolo pedal (circuit): the same teal compact pedal, three cream knobs", 0x1f9e90, [-30, 0, 40], cap=0xe9dfbf, skirt=0x111111)
compact("bluescircuit", "Blue overdrive (circuit): the same blue compact pedal, three cream knobs", 0x2f6fd0, [-75, 0, 0], cap=0xe9dfbf, skirt=0x111111)


def main():
    ids = [p.id for p in PICTURES]
    assert len(ids) == len(set(ids)), "two pictures with one id"
    out = ["// Made by tools/make_gear_art.py. Do not edit by hand: change the script and run it again.",
           "//",
           "// The gear pictures for the footswitch screens: each a list of shapes in dots at full size.",
           "// A picture's number is its place in the list (pedal kind firstGearKind + place): only ever add at the end.",
           "// Included by SwitchTile.cpp only.",
           "#pragma once",
           "",
           "#include <stdint.h>",
           "",
           "namespace gigrig { namespace tile { namespace gear",
           "{",
           "",
           "enum Op   { rect = 0, circle = 1, line = 2 };",
           "enum When { always = 0, whenLit = 1, whenUnlit = 2 };",
           "",
           "/** rect: x, y, w, h, corner. circle: centre x, centre y, radius. line: x0, y0, x1, y1, width. rgb: 0xRRGGBB, a: 0 to 255. */",
           "struct Shape { uint8_t op, when, a; uint32_t rgb; float v[5]; };",
           "struct Picture { const char* id; float w, h; const Shape* shapes; uint16_t count; };",
           ""]
    for n, p in enumerate(PICTURES):
        out.append(f"// {n}: {p.id}, {p.note}")
        out.append(f"static const Shape shapes{n}[] = {{")
        for op, when, a, c, v in p.shapes:
            out.append("    { %d, %d, %d, 0x%06x, { %s } }," % (op, when, a, c, ", ".join(fmt(x) for x in v)))
        out.append("};")
    out.append("")
    out.append(f"constexpr int numPictures = {len(PICTURES)};")
    out.append("static const Picture pictures[numPictures] = {")
    for n, p in enumerate(PICTURES):
        out.append(f"    {{ \"{p.id}\", {fmt(p.w)}, {fmt(p.h)}, shapes{n}, {len(p.shapes)} }},")
    out.append("};")
    out.append("")
    out.append("} } } // namespace gigrig::tile::gear")
    OUT.write_text("\n".join(out) + "\n")
    print(f"wrote {OUT}: {len(PICTURES)} pictures, {sum(len(p.shapes) for p in PICTURES)} shapes")


if __name__ == "__main__":
    main()
