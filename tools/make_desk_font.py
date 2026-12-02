#!/usr/bin/env python3
"""Makes remote/desk-font.css: the typeface for the mixer's console look (Tom, 3 Dec 2026: the labels "in a text that is
comparable to something old school"). It is Barlow Condensed Bold (SIL Open Font Licence, tools/fonts/), the same
letters as the footswitch screens, cut down to the characters the page uses and packed into the CSS file, so the
rig's page needs no internet and no extra file type. Never edit remote/desk-font.css by hand: run this again.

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


def main():
    font = TTFont(FONT)
    opts = subset.Options()
    opts.flavor = "woff2"
    opts.layout_features = ["kern", "liga"]
    opts.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]   # keep the copyright and licence lines inside the font
    opts.notdef_outline = True
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=CHARS)
    sub.subset(font)
    buf = io.BytesIO()
    font.flavor = "woff2"
    font.save(buf)
    data = base64.b64encode(buf.getvalue()).decode("ascii")

    css = ("/* The mixer's console-look typeface: Barlow Condensed Bold, (c) The Barlow Project Authors, SIL Open Font\n"
           "   Licence 1.1 (tools/fonts/). Made by tools/make_desk_font.py: never edit by hand. Used as 'Desk' in app.css. */\n"
           "@font-face { font-family: 'Desk'; font-weight: 100 900; font-style: normal; font-display: swap;\n"
           "  src: url(data:font/woff2;base64," + data + ") format('woff2'); }\n")
    OUT.write_text(css, encoding="utf-8")
    print(f"Wrote {OUT.relative_to(ROOT)}: {len(css) // 1024} KB")


if __name__ == "__main__":
    main()
