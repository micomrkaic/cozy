#!/usr/bin/env python3
"""gen_logo.py — Cozy's logo, generated.

The name comes from admiration for 1970s interiors — the conversation
pit: a sunken circle of curved orange sectional around a hearth, under a
dusk window. The logo is the word itself, set the way that decade set
warm words: a fat, soft serif (Caprasimo, in the manner of Cooper Black)
with two stacked drop shadows, in the painting's palette — burnt orange,
ember, dusk indigo, plaster cream. No emblem: the letters carry it. Where
a mark is needed alone (app icon, favicon, the REPL banner) it is the c,
cream on the indigo tile.

(Earlier logos drew the pit: until 0.1.65 three nested arcs, which read
as a Wi-Fi symbol; in 0.1.66-0.1.67 three nested squircles; in 0.1.68
the o of the word as rings around an ember, which was dropped because a
ringed dot is a bullseye, and that shape is another company's mark.)

Both typefaces are under the SIL Open Font License and travel with the
repository (brand/fonts/, with their licences), so the generator needs no
installed font. Every glyph is converted to paths: the SVGs are
self-contained.

Outputs (in the directory given, default brand/):
  cozy-logo.svg / .png      the wordmark on cream, with the tagline
  cozy-logo-dark.svg / .png the wordmark on indigo (workbench header)
  cozy-logo-mono.svg        the word alone, one color, no shadows — print, stamps
  cozy-mark.svg / .png      the c on its tile — app icon, README corner
  cozy-favicon-{16,32,180}.png favicons, 180 = apple-touch (also cozy-favicon.svg)
  cozy-mark-mono.svg        the c in one color, no background
With the default directory it also refreshes what the web pages use, so one
command updates every copy:
  docs/favicon-32.png, docs/apple-touch-icon.png, docs/brand/cozy-logo.png
  docs/og-card.png          the social-preview card, 1200 x 630
  docs/{index,nowcast,dsge}.html   the inline SVG favicon and header mark
(then tools/gen_dsge_page.py for the standalone pages, and
tools/gen_banner_mark.py for the REPL banner).
Requires fontTools; rsvg-convert for the PNGs.
"""
import os, re, sys, subprocess, shutil
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.boundsPen import BoundsPen

OUT = sys.argv[1] if len(sys.argv) > 1 else "brand"
HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "brand", "fonts")
FONT = os.path.join(HERE, "Caprasimo-Regular.ttf")       # the word (SIL OFL 1.1)
FONT_TAG = os.path.join(HERE, "Poppins-Light.ttf")       # the tagline (SIL OFL 1.1)

# Palette — sampled from the painting (median-cut), then tuned to print.
INDIGO = "#2b2a4a"   # the dusk window
CREAM  = "#f3e6d3"   # plaster
EMBER  = "#f4a63a"   # the hearth
ORANGE, TERRA, RUST = "#d9552a", "#9b4f36", "#8e3318"    # sectional orange -> terracotta -> tile
TAGLINE = "A HEAVIER NUMERICAL LANGUAGE, WARMLY HELD"


def glyph_paths(font_path, text, size, track, x0, y0):
    """glyph outlines as path data with the baseline at (x0, y0); returns (paths, advance)"""
    f = TTFont(font_path)
    gs, cmap, upm, hmtx = f.getGlyphSet(), f.getBestCmap(), f['head'].unitsPerEm, f['hmtx']
    s, x, out = size / upm, x0, []
    for ch in text:
        g = cmap[ord(ch)]
        pen = SVGPathPen(gs)
        gs[g].draw(TransformPen(pen, (s, 0, 0, -s, x, y0)))
        if pen.getCommands():
            out.append(pen.getCommands())
        x += hmtx[g][0] * s + track * size
    return out, x - x0


def glyph_box(font_path, ch, size):
    """a glyph's ink box at this size, baseline at 0, y up: xmin, ymin, xmax, ymax"""
    f = TTFont(font_path)
    gs = f.getGlyphSet()
    bp = BoundsPen(gs); gs[f.getBestCmap()[ord(ch)]].draw(bp)
    s = size / f['head'].unitsPerEm
    return tuple(v * s for v in bp.bounds)


# The stack, back to front: (offset, color) on each ground. The face is last.
STACK = {"light": ((16, INDIGO), (8, EMBER), (0, ORANGE)),
         "dark":  ((16, RUST),   (8, ORANGE), (0, CREAM))}
HAIRLINE = 3.5                   # a line of the ground around each layer keeps the layers apart
WORD_SIZE, WORD_X, WORD_BASE, WORD_TRACK = 178, 56.0, 166.0, 0.012
TAG_TRACK = 0.14                 # the tagline's letterspacing, in em


def stacked(text, size, track, x0, y0, stack, ground, hairline, unit=1.0):
    """the text drawn once per layer, each shifted down-right by its offset"""
    body, w = [], 0
    for off, col in stack:
        ds, w = glyph_paths(FONT, text, size, track, x0 + off * unit, y0 + off * unit)
        body += [f'<path d="{d}" fill="{col}" stroke="{ground}" stroke-width="{hairline:g}" '
                 f'stroke-linejoin="round" paint-order="stroke"/>' for d in ds]
    return "\n".join(body), w


def tagline(x, y, width, color, cap=21.0):
    """the tagline as paths, set to span `width` (never larger than cap)"""
    _, w100 = glyph_paths(FONT_TAG, TAGLINE, 100, TAG_TRACK, 0, 0)
    size = min(cap, 100 * width / w100)
    ds, _ = glyph_paths(FONT_TAG, TAGLINE, size, TAG_TRACK, x, y)
    return "\n".join(f'<path d="{d}" fill="{color}"/>' for d in ds)


def lockup_body(ground_name):
    ground = CREAM if ground_name == "light" else INDIGO
    word, w = stacked("cozy", WORD_SIZE, WORD_TRACK, WORD_X, WORD_BASE, STACK[ground_name], ground, HAIRLINE)
    tag = tagline(WORD_X + 6, 258, w - 6, TERRA if ground_name == "light" else EMBER)
    return word + "\n" + tag, WORD_X + w + 16 + 44, 292


LOCKUP_W, LOCKUP_K = 880, 1.3    # the band every placement was laid out for, and the word's scale within it


def lockup(ground_name):
    body, w, h = lockup_body(ground_name)
    k = LOCKUP_K
    return svg(LOCKUP_W, round(h * k),
               f'<g transform="translate({(LOCKUP_W - w * k) / 2:.1f} 0) scale({k})">\n{body}\n</g>',
               bg=CREAM if ground_name == "light" else INDIGO)


def word_mono():
    """the word alone: one color, no shadows, no ground"""
    ds, w = glyph_paths(FONT, "cozy", WORD_SIZE, WORD_TRACK, 20, WORD_BASE - 20)
    return svg(round(w + 40), 210, "\n".join(f'<path d="{d}" fill="#000000"/>' for d in ds))


def c_mark(cx, cy, R, mono=None, tile=None):
    """The mark: the c of the word. On its tile it keeps the stack (cream face, orange and
    rust behind); in one color it is the letter alone."""
    size = R * 2.78
    xmin, ymin, xmax, ymax = glyph_box(FONT, "c", size)
    shift = 0 if mono else R * 0.055                 # the stack leans down-right: centre the whole, not the face
    x0 = cx - (xmin + xmax) / 2 - shift
    y0 = cy + (ymin + ymax) / 2 - shift
    el = []
    if tile:
        el.append(f'<rect x="{cx-R*1.25:.1f}" y="{cy-R*1.25:.1f}" width="{R*2.5:.1f}" '
                  f'height="{R*2.5:.1f}" rx="{R*0.42:.1f}" fill="{tile}"/>')
    if mono:
        ds, _ = glyph_paths(FONT, "c", size, 0, x0, y0)
        el += [f'<path d="{d}" fill="{mono}"/>' for d in ds]
    else:
        stack = ((R * 0.133, RUST), (R * 0.067, ORANGE), (0, CREAM))
        for off, col in stack:
            ds, _ = glyph_paths(FONT, "c", size, 0, x0 + off, y0 + off)
            el += [f'<path d="{d}" fill="{col}"/>' for d in ds]
    return "\n".join(el)


def svg(w, h, body, bg=None):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">\n'
            + (f'<rect width="{w}" height="{h}" fill="{bg}"/>\n' if bg else '') + body + '\n</svg>\n')


def og_card():
    """The social-preview card: the dark wordmark, larger, over one line of what Cozy is."""
    body, w, h = lockup_body("dark")
    k = 1.6
    return svg(1200, 630,
               f'<g transform="translate({(1200 - w * k) / 2:.1f} 34) scale({k})">\n{body}\n</g>'
               f'\n<text x="600" y="543" text-anchor="middle" font-family="DejaVu Sans, Verdana, sans-serif" '
               f'font-size="24" fill="{CREAM}" fill-opacity="0.78">functional matrix language  ·  C23  ·  '
               f'runs in your browser</text>', bg=INDIGO)


def inline_in_pages(favicon_svg):
    """The pages inline the favicon (as a data URI) and the header mark, so the
    standalone copies stay one file. Rewrite both from the favicon just made."""
    uri = (favicon_svg.strip().replace('"', "'").replace("#", "%23")
           .replace("<", "%3C").replace(">", "%3E").replace("\n", "%0A"))
    icon = f'<link rel="icon" type="image/svg+xml" href="data:image/svg+xml,{uri}">'
    inner = "".join(favicon_svg.strip().split("\n")[1:-1])                 # the tile and the c
    mark = ('<svg class="mark" xmlns="http://www.w3.org/2000/svg" viewBox="3.9 3.9 56.2 56.2" '
            f'width="22" height="22" aria-hidden="true">{inner}</svg>')
    for page in ("docs/index.html", "docs/nowcast.html", "docs/dsge.html"):
        html = open(page).read()
        html, n1 = re.subn(r'<link rel="icon" type="image/svg\+xml" href="data:image/svg\+xml,[^\n]*>', lambda m: icon, html)
        html, n2 = re.subn(r'<svg class="mark".*?</svg>', lambda m: mark, html)
        if (n1, n2) != (1, 1):
            sys.exit(f"gen_logo: {page}: expected one inline favicon and one header mark, found {n1} and {n2}")
        open(page, "w").write(html)


os.makedirs(OUT, exist_ok=True)
files = {
    "cozy-mark.svg":      svg(256, 256, c_mark(128, 128, 90, tile=INDIGO)),
    "cozy-favicon.svg":   svg(64, 64, c_mark(32, 32, 22.5, tile=INDIGO)),
    "cozy-mark-mono.svg": svg(256, 256, c_mark(128, 128, 90, mono="#000000")),
    "cozy-logo.svg":      lockup("light"),
    "cozy-logo-dark.svg": lockup("dark"),
    "cozy-logo-mono.svg": word_mono(),
}
for name, content in files.items():
    open(os.path.join(OUT, name), "w").write(content)
have_rsvg = bool(shutil.which("rsvg-convert"))
if have_rsvg:
    for name, w in (("cozy-mark", 512), ("cozy-logo", 1760), ("cozy-logo-dark", 1760)):
        subprocess.run(["rsvg-convert", "-w", str(w), f"{OUT}/{name}.svg", "-o", f"{OUT}/{name}.png"], check=True)
    for px in (16, 32, 180):
        subprocess.run(["rsvg-convert", "-w", str(px), f"{OUT}/cozy-favicon.svg", "-o", f"{OUT}/cozy-favicon-{px}.png"], check=True)
print(f"logo: {len(files)} svg files in {OUT}" + (" + png renders" if have_rsvg else ""))

if OUT == "brand" and os.path.isdir("docs"):
    inline_in_pages(files["cozy-favicon.svg"])
    done = "docs: inline favicon and header mark in 3 pages"
    if have_rsvg:
        shutil.copyfile("brand/cozy-favicon-32.png", "docs/favicon-32.png")
        shutil.copyfile("brand/cozy-favicon-180.png", "docs/apple-touch-icon.png")
        shutil.copyfile("brand/cozy-logo.png", "docs/brand/cozy-logo.png")
        subprocess.run(["rsvg-convert", "-w", "1200", "-o", "docs/og-card.png"], input=og_card().encode(), check=True)
        done += ", favicon-32, apple-touch-icon, brand/cozy-logo, og-card"
    print(done)
