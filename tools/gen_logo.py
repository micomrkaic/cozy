#!/usr/bin/env python3
"""gen_logo.py — Cozy's logo, generated.

The name comes from admiration for 1970s interiors — the conversation
pit: a sunken circle of curved orange sectional around a hearth, under a
dusk window. The painting that fixed the reference can't be a logo (it
dies at 16 px and in one color), so the mark keeps its motif and its
palette: three nested arcs (the sectional's rows, seen from above) around
the hearth's ember, in burnt orange / terracotta on dusk indigo, with the
wordmark set in URW Gothic Demi — the free ITC Avant Garde, the 1970s
typeface. Glyphs are converted to paths so the SVGs are self-contained.

Outputs (in the directory given, default brand/):
  cozy-mark.svg / .png      the tile alone — app icon, README corner
  cozy-favicon-{16,32,180}.png favicons, 180 = apple-touch (also cozy-favicon.svg)
  cozy-mark-mono.svg        one color, no background — print, stamps
  cozy-logo.svg / .png      horizontal lockup on cream, with the tagline
  cozy-logo-dark.svg / .png the lockup on indigo (workbench header)
Requires fontTools and the fonts-urw-base35 package; rsvg-convert for PNGs.
"""
import os, sys, subprocess, shutil
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen

OUT = sys.argv[1] if len(sys.argv) > 1 else "brand"
FONT = "/usr/share/fonts/opentype/urw-base35/URWGothic-Demi.otf"

# Palette — sampled from the painting (median-cut), then tuned to print.
INDIGO = "#2b2a4a"   # the dusk window
CREAM  = "#f3e6d3"   # plaster
EMBER  = "#f4a63a"   # the hearth
ARCS   = ("#d9552a", "#9b4f36", "#8e3318")   # sectional orange -> terracotta -> tile
TAGLINE = "A HEAVIER NUMERICAL LANGUAGE, WARMLY HELD"


def word_paths(text, size, track=-0.01):
    f = TTFont(FONT)
    gs, cmap, upm, hmtx = f.getGlyphSet(), f.getBestCmap(), f['head'].unitsPerEm, f['hmtx']
    s, x, out = size / upm, 0.0, []
    for ch in text:
        g = cmap[ord(ch)]
        pen = SVGPathPen(gs)
        gs[g].draw(TransformPen(pen, (s, 0, 0, -s, x, 0)))
        out.append(pen.getCommands())
        x += hmtx[g][0] * s + track * size
    return out, x


def pit_mark(cx, cy, R, mono=None, tile=None):
    """The conversation pit, as a mark: three sunken arcs around an ember."""
    el = []
    if tile:
        el.append(f'<rect x="{cx-R*1.25:.1f}" y="{cy-R*1.25:.1f}" width="{R*2.5:.1f}" '
                  f'height="{R*2.5:.1f}" rx="{R*0.42:.1f}" fill="{tile}"/>')
    base = cy - R * 0.08
    for r, col in zip((0.86, 0.60, 0.34), ARCS):
        rr, sw = R * r, R * 0.16
        el.append(f'<path d="M {cx-rr:.1f} {base:.1f} A {rr:.1f} {rr:.1f} 0 0 0 {cx+rr:.1f} {base:.1f}" '
                  f'fill="none" stroke="{mono or col}" stroke-width="{sw:.1f}" stroke-linecap="round"/>')
    el.append(f'<circle cx="{cx}" cy="{cy-R*0.30:.1f}" r="{R*0.12:.1f}" fill="{mono or EMBER}"/>')
    return "\n".join(el)


def svg(w, h, body, bg=None):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">\n'
            + (f'<rect width="{w}" height="{h}" fill="{bg}"/>\n' if bg else '') + body + '\n</svg>\n')


def lockup(bg, ink, tag_ink, tile):
    paths, ww = word_paths("cozy", 150)
    wm = "\n".join(f'<path d="{p}" fill="{ink}"/>' for p in paths)
    body = pit_mark(118, 118, 72, tile=tile)
    body += f'\n<g transform="translate(236 158)">{wm}</g>'
    body += (f'\n<text x="239" y="234" font-family="URW Gothic, ITC Avant Garde Gothic, sans-serif" '
             f'font-size="21" letter-spacing="3" fill="{tag_ink}">{TAGLINE}</text>')
    return svg(880, 262, body, bg=bg)


os.makedirs(OUT, exist_ok=True)
files = {
    "cozy-mark.svg":      svg(256, 256, pit_mark(128, 128, 90, tile=INDIGO)),
    "cozy-favicon.svg":   svg(64, 64, pit_mark(32, 32, 22.5, tile=INDIGO)),
    "cozy-mark-mono.svg": svg(256, 256, pit_mark(128, 128, 90, mono="#000000")),
    "cozy-logo.svg":      lockup(CREAM, INDIGO, ARCS[1], INDIGO),
    "cozy-logo-dark.svg": lockup(INDIGO, CREAM, EMBER, None),
}
for name, content in files.items():
    open(os.path.join(OUT, name), "w").write(content)
if shutil.which("rsvg-convert"):
    for name, w in (("cozy-mark", 512), ("cozy-logo", 1760), ("cozy-logo-dark", 1760)):
        subprocess.run(["rsvg-convert", "-w", str(w), f"{OUT}/{name}.svg", "-o", f"{OUT}/{name}.png"], check=True)
    for px in (16, 32, 180):
        subprocess.run(["rsvg-convert", "-w", str(px), f"{OUT}/cozy-favicon.svg", "-o", f"{OUT}/cozy-favicon-{px}.png"], check=True)
print(f"logo: {len(files)} svg files in {OUT}" + (" + png renders" if shutil.which("rsvg-convert") else ""))
