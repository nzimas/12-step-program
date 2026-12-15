#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""12-Step Program's logo: the SMC-PAD Pocket seen from above, its 16 pads, the top three rows (the 12 steps)
lit, and a "12" cut out of them; beside it "STEP PROGRAM", drawn on one stroke grid (no font needed).
Writes assets/logo/*.svg.

  tools/gen_logo.py
"""
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "assets" / "logo"
TRACK = ["#ff3b30", "#ff9500", "#ffd60a", "#30d158", "#40c8ff", "#bf5af2"]   # the six track colours


def emblem(fg, bg, x0=0.0, y0=0.0, s=1.0, uid="e"):
    """The device on a 100 x 100 field: body, 16 pads as thin outlines, and a bold "12" set on the top three
    rows (the 12 steps), the pads under it cut away around it."""
    def X(v): return x0 + v * s
    def Y(v): return y0 + v * s
    pad, gap, inset = 17.0, 4.0, 10.0
    out = [f'<rect x="{X(3):.2f}" y="{Y(3):.2f}" width="{94 * s:.2f}" height="{94 * s:.2f}" rx="{14 * s:.2f}" '
           f'fill="none" stroke="{fg}" stroke-width="{3 * s:.2f}"/>']
    pads = []
    for r in range(4):
        for c in range(4):
            px, py = inset + c * (pad + gap), inset + r * (pad + gap)
            pads.append(f'<rect x="{X(px):.2f}" y="{Y(py):.2f}" width="{pad * s:.2f}" height="{pad * s:.2f}" '
                        f'rx="{2.5 * s:.2f}"/>')
    sw = 11.0 * s
    one = f"M{X(19):.2f} {Y(25):.2f} L{X(31):.2f} {Y(15.5):.2f} L{X(31):.2f} {Y(66):.2f}"
    two = (f"M{X(48.5):.2f} {Y(29):.2f} A{13 * s:.2f} {12.5 * s:.2f} 0 1 1 {X(72):.2f} {Y(38):.2f} "
           f"L{X(51):.2f} {Y(66):.2f} L{X(86):.2f} {Y(66):.2f}")
    num = f"{one} {two}"
    out.append(f'<mask id="{uid}-cut" maskUnits="userSpaceOnUse"><rect x="{x0 - 1:.2f}" y="{y0 - 1:.2f}" '
               f'width="{100 * s + 2:.2f}" height="{100 * s + 2:.2f}" fill="#fff"/>'
               f'<path d="{num}" fill="none" stroke="#000" stroke-width="{sw + 7 * s:.2f}" stroke-linejoin="miter" '
               f'stroke-linecap="square"/></mask>')
    out.append(f'<g mask="url(#{uid}-cut)" fill="none" stroke="{fg}" stroke-width="{1.6 * s:.2f}">'
               f'<g opacity="0.42">' + "".join(pads[:12]) + "</g>" + "".join(pads[12:]) + "</g>")
    out.append(f'<path d="{num}" fill="none" stroke="{fg}" stroke-width="{sw:.2f}" stroke-linejoin="miter" stroke-linecap="butt"/>')
    return "\n".join(out)


# Monoline capitals on a 0..W x 0..H grid (y down), as path data: "M x y L x y ..." and arcs. Stroke SW.
H, SW = 20.0, 3.0
GLYPH = {
    "S": (13, "M12.5 4.5 A5.5 4.5 0 0 0 7 1.5 L6 1.5 A5 4.25 0 0 0 6 10 L7 10 A5 4.25 0 0 1 7 18.5 L6 18.5 A5.5 4.5 0 0 1 0.5 15.5"),
    "T": (13, "M0 1.5 L13 1.5 M6.5 1.5 L6.5 20"),
    "E": (11, "M11 1.5 L1.5 1.5 L1.5 18.5 L11 18.5 M1.5 10 L9 10"),
    "P": (12, "M1.5 20 L1.5 1.5 L6.5 1.5 A5 5 0 0 1 6.5 11.5 L1.5 11.5"),
    "R": (12.5, "M1.5 20 L1.5 1.5 L6.5 1.5 A5 5 0 0 1 6.5 11.5 L1.5 11.5 M6.5 11.5 L12 20"),
    "O": (16, "M8 1.5 A6.5 8.5 0 1 1 8 18.5 A6.5 8.5 0 1 1 8 1.5 Z"),
    "G": (15.5, "M14 5 A6.5 8.5 0 1 0 14.5 13 L14.5 10.5 L9 10.5"),
    "A": (14, "M0.5 20 L7 0.5 L13.5 20 M3.2 13 L10.8 13"),
    "M": (17, "M1.5 20 L1.5 1 L8.5 13 L15.5 1 L15.5 20"),
    " ": (6, ""),
}
TRACKING = 4.0


def word(text, fg, x0, y0, s):
    out, x = [], x0
    for ch in text:
        w, d = GLYPH[ch]
        if d:
            out.append(f'<path transform="translate({x:.2f} {y0:.2f}) scale({s:.3f})" d="{d}" fill="none" stroke="{fg}" '
                       f'stroke-width="{SW:.2f}" stroke-linecap="butt" stroke-linejoin="miter" vector-effect="none"/>')
        x += (w + TRACKING) * s
    return "\n".join(out), x - TRACKING * s


def svg(w, h, body, bg=None):
    back = f'<rect width="{w}" height="{h}" fill="{bg}"/>' if bg else ""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w:.0f} {h:.0f}" width="{w:.0f}" height="{h:.0f}">'
            f'{back}\n{body}\n</svg>\n')


def logotype(fg, bg):
    """Emblem, then the words in two lines: "STEP" over "PROGRAM", the emblem's height."""
    e = emblem(fg, bg, 0, 0, 1.0, uid="l")
    s = 1.55
    top, w1 = word("STEP", fg, 116, 14, s)
    bot, w2 = word("PROGRAM", fg, 116, 56, s)
    return svg(max(w1, w2) + 4, 100, e + "\n" + top + "\n" + bot)


def stacked(fg, bg):
    """Emblem above "STEP PROGRAM" on one line (for the README's header)."""
    s = 1.3
    probe, wd = word("STEP PROGRAM", fg, 0, 0, s)
    width = max(wd, 140)
    ex = (width - 140) / 2
    e = emblem(fg, bg, ex, 0, 1.4, uid="s")
    words, _ = word("STEP PROGRAM", fg, (width - wd) / 2, 162, s)
    return svg(width, 162 + H * s + 2, e + "\n" + words)


def icon(fg, bg, back=None):
    return svg(100, 100, emblem(fg, bg, 0, 0, 1.0, uid="i"), back)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    files = {
        "12step-logotype-white.svg": logotype("#ffffff", "#000"),
        "12step-logotype-black.svg": logotype("#000000", "#fff"),
        "12step-stacked-white.svg": stacked("#ffffff", "#000"),
        "12step-stacked-black.svg": stacked("#000000", "#fff"),
        "12step-icon-white.svg": icon("#ffffff", "#000"),
        "12step-icon-black.svg": icon("#000000", "#fff"),
        "12step-icon-on-black.svg": icon("#ffffff", "#000", "#000"),
    }
    for n, t in files.items():
        (OUT / n).write_text(t)
    print("logo:", ", ".join(files))
