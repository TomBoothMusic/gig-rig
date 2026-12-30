#!/usr/bin/env python3
"""Makes remote/desk-font.css: the typeface for the mixer's console look (Tom, 3 Dec 2026: the labels "in a text that is
comparable to something old school"). It is Barlow Condensed Bold (SIL Open Font Licence, tools/fonts/), the same
letters as the footswitch screens, cut down to the characters the page uses and packed into the CSS file, so the
rig's page needs no internet and no extra file type. Never edit remote/desk-font.css by hand: run this again.

Since 28 Dec 2026 the same file also carries two typefaces for the gear faces' names (Tom: match the text style of the
real gear): 'GearWide' (Michroma, the wide rounded lettering of the compact pedals) and 'GearScript' (Kaushan Script, the
brush script on an amp's panel and the vibe unit) and, the same day, 'GearNarrow' (Barlow Condensed Medium, the tall narrow
lettering a studio unit's panel is printed in). All SIL Open Font Licence, letters and digits only.

Since 30 Dec 2026 (Tom: "update those compact pedal faces so that they're a much better match") 'GearRound' carries the
compact pedals' names: Urbanist (SIL Open Font Licence, tools/fonts/) made at one weight, its letters drawn 1.25 times
as wide, and the small letters' bodies a little taller with their tall strokes ending at the capitals' height, because
the names on those pedals are round, wide letters with big small letters. Our own change to an open font, made
here every time (`round_letters`); the family is renamed, as the licence asks of a changed font.

Needs Python with fonttools and brotli (pip install fonttools brotli).

    python3 tools/make_desk_font.py
"""
import base64
import io
import pathlib

from fontTools import subset
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.pens.filterPen import FilterPen
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = pathlib.Path(__file__).resolve().parent.parent
FONT = ROOT / "tools" / "fonts" / "BarlowCondensed-Bold.ttf"
OUT = ROOT / "remote" / "desk-font.css"

# Plain letters, digits and signs, and the few others the mixer's labels use: middle dot, minus, infinity, the
# single angle quotes of "< Faders", the en dash, the degree sign, curly quotes and the times sign.
CHARS = [*range(0x20, 0x7F), 0xB0, 0xB7, 0xD7, 0x2013, 0x2018, 0x2019, 0x201C, 0x201D, 0x2039, 0x203A, 0x2212, 0x221E]


# The gear faces' own typefaces: (family name in the CSS, file, who made it). Names are short, so plain ASCII is enough.
GEAR = [("GearWide", "Michroma-Regular.ttf", "Michroma, (c) The Michroma Project Authors"),
        ("GearScript", "KaushanScript-Regular.ttf", "Kaushan Script, (c) Pablo Impallari and Igino Marini"),
        # the tall narrow lettering of a studio unit's panel, at the weight a panel is printed in (the steel plate reverb, 28 Dec 2026)
        ("GearNarrow", "BarlowCondensed-Medium.ttf", "Barlow Condensed Medium, (c) The Barlow Project Authors", [0x2212]),
        # the compact pedals' round, wide names (30 Dec 2026): Urbanist, changed by round_letters
        ("GearRound", "Urbanist[wght].ttf", "made from Urbanist, (c) The Urbanist Project Authors, letters widened (tools/make_desk_font.py)")]


class _Lift(FilterPen):
    """Moves every point of a small letter up or down: its body (up to the x-height) taller by `body`, and what stands over
    the body squeezed so the tall strokes end at the capitals' height."""

    def __init__(self, out, x_height, top, cap):
        super().__init__(out)
        self.xh, self.new_xh = x_height, x_height * ROUND_BODY
        self.k = (cap - self.new_xh) / (top - x_height)

    def _y(self, pt):
        x, y = pt
        return (x, y * ROUND_BODY if y <= self.xh else self.new_xh + (y - self.xh) * self.k)

    def moveTo(self, pt): self._outPen.moveTo(self._y(pt))
    def lineTo(self, pt): self._outPen.lineTo(self._y(pt))
    def curveTo(self, *pts): self._outPen.curveTo(*map(self._y, pts))
    def qCurveTo(self, *pts): self._outPen.qCurveTo(*[None if p is None else self._y(p) for p in pts])


ROUND_WEIGHT, ROUND_WIDE, ROUND_BODY = 570, 1.3, 1.12     # the compact pedals' names (30 Dec 2026): weight, how much wider, how much taller the small letters' bodies


def round_letters(path):
    """'GearRound': Urbanist at one weight, every letter ROUND_WIDE times as wide, the small letters a little taller in the
    body with their tall strokes ending at the capitals' height. The kerning is left out (it was for the narrower letters)."""
    font = instancer.instantiateVariableFont(TTFont(path), {"wght": ROUND_WEIGHT})
    glyphs, glyf, hmtx, cmap = font.getGlyphSet(), font["glyf"], font["hmtx"], font.getBestCmap()
    small = {cmap[c] for c in range(ord("a"), ord("z") + 1) if c in cmap}
    xh, cap = font["OS/2"].sxHeight, font["OS/2"].sCapHeight
    top = max(glyf[cmap[ord(c)]].yMax for c in "bdhkl")
    drawn = {}
    for name in font.getGlyphOrder():
        pen = TTGlyphPen(glyphs)
        out = TransformPen(pen, (ROUND_WIDE, 0, 0, 1, 0, 0))
        glyphs[name].draw(_Lift(out, xh, top, cap) if name in small else out)
        drawn[name] = pen.glyph()
    for name, g in drawn.items():
        glyf[name] = g
        g.recalcBounds(glyf)
        hmtx[name] = (round(hmtx[name][0] * ROUND_WIDE), getattr(g, "xMin", 0))
    font["OS/2"].sxHeight = round(xh * ROUND_BODY)
    # the line's box hugs the capitals (a little over them, the descenders' depth under), so the name sits where it is put
    asc, desc = round(cap * 1.04), round(cap * 0.3)
    font["hhea"].ascent, font["hhea"].descent, font["hhea"].lineGap = asc, -desc, 0
    os2 = font["OS/2"]
    os2.sTypoAscender, os2.sTypoDescender, os2.sTypoLineGap, os2.usWinAscent, os2.usWinDescent = asc, -desc, 0, asc, desc
    for t in ("GPOS", "GSUB", "GDEF", "STAT", "HVAR", "MVAR"):
        if t in font:
            del font[t]
    for rec in font["name"].names:          # a changed font goes by another name (SIL Open Font Licence)
        if rec.nameID in (1, 3, 4, 6, 16):
            rec.string = "GearRound"
    return font


def packed(path, chars):
    """The font cut down to these characters, as base64 woff2."""
    font = path if isinstance(path, TTFont) else TTFont(path)
    opts = subset.Options()
    opts.flavor = "woff2"
    opts.layout_features = ["kern", "liga"]
    opts.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]   # keep the copyright and licence lines inside the font
    opts.notdef_outline = True
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=chars)
    sub.subset(font)
    buf = io.BytesIO()
    font.flavor = "woff2"
    font.save(buf)
    return base64.b64encode(buf.getvalue()).decode("ascii")


def main():
    data = packed(FONT, CHARS)

    css = ("/* The mixer's console-look typeface: Barlow Condensed Bold, (c) The Barlow Project Authors, SIL Open Font\n"
           "   Licence 1.1 (tools/fonts/). Made by tools/make_desk_font.py: never edit by hand. Used as 'Desk' in app.css. */\n"
           "@font-face { font-family: 'Desk'; font-weight: 100 900; font-style: normal; font-display: swap;\n"
           "  src: url(data:font/woff2;base64," + data + ") format('woff2'); }\n")
    for family, name, credit, *more in GEAR:
        css += (f"/* A gear-face typeface: {credit}, SIL Open Font Licence 1.1 (tools/fonts/). Used as '{family}' in app.css. */\n"
                f"@font-face {{ font-family: '{family}'; font-weight: 100 900; font-style: normal; font-display: swap;\n"
                "  src: url(data:font/woff2;base64," + packed(round_letters(ROOT / "tools" / "fonts" / name) if family == "GearRound" else ROOT / "tools" / "fonts" / name,
                                               list(range(0x20, 0x7F)) + (more[0] if more else [])) + ") format('woff2'); }\n")
    OUT.write_text(css, encoding="utf-8")
    print(f"Wrote {OUT.relative_to(ROOT)}: {len(css) // 1024} KB")


if __name__ == "__main__":
    main()
