#!/usr/bin/env python3
"""Makes remote/desk-font.css: the typeface for the mixer's console look (Tom, 3 Dec 2026: the labels "in a text that is
comparable to something old school"). It is Barlow Condensed Bold (SIL Open Font Licence, tools/fonts/), the same
letters as the footswitch screens, cut down to the characters the page uses and packed into the CSS file, so the
rig's page needs no internet and no extra file type. Never edit remote/desk-font.css by hand: run this again.

Since 28 Dec 2026 the same file also carries two typefaces for the gear faces' names (Tom: match the text style of the
real gear): 'GearWide' (Michroma, the wide rounded lettering of the compact pedals) and 'GearScript' (Kaushan Script, the
brush script on an amp's panel and the vibe unit) and, the same day, 'GearNarrow' (Barlow Condensed Medium, the tall narrow
lettering a studio unit's panel is printed in). All SIL Open Font Licence, letters and digits only.

Needs Python with fonttools and brotli (pip install fonttools brotli).

    python3 tools/make_desk_font.py
"""
import base64
import io
import pathlib

from fontTools import subset
from fontTools.ttLib import TTFont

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
        ("GearNarrow", "BarlowCondensed-Medium.ttf", "Barlow Condensed Medium, (c) The Barlow Project Authors", [0x2212])]


def packed(path, chars):
    """The font cut down to these characters, as base64 woff2."""
    font = TTFont(path)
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
                "  src: url(data:font/woff2;base64," + packed(ROOT / "tools" / "fonts" / name, list(range(0x20, 0x7F)) + (more[0] if more else [])) + ") format('woff2'); }\n")
    OUT.write_text(css, encoding="utf-8")
    print(f"Wrote {OUT.relative_to(ROOT)}: {len(css) // 1024} KB")


if __name__ == "__main__":
    main()
