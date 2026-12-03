#!/usr/bin/env python3
"""gen_logo.py — Cozy's logo, generated.

The name comes from admiration for 1970s interiors — the conversation
pit: a sunken circle of curved orange sectional around a hearth, under a
dusk window. The painting that fixed the reference can't be a logo (it
dies at 16 px and in one color), so the logo keeps its motif and its
palette and puts them where the name already has a circle: THE O OF
"cozy" IS THE PIT. The letter's own ring is the sunken floor's edge,
seen from above; inside it a ring of sectional, burnt orange; at the
centre the hearth's ember. The word is set in URW Gothic Demi — the free
ITC Avant Garde, the 1970s typeface — whose o is a true circle, which is
what lets the letter be the drawing. Glyphs are converted to paths so
the SVGs are self-contained. The mark, where one is needed alone (app
icon, favicon, banner), is that o by itself on the dusk-indigo tile.

(Earlier marks, both drawn beside the word and not in it: until 0.1.65
three nested arcs under the ember, which read as a Wi-Fi symbol upside
down; in 0.1.66-0.1.67 three nested squircles open on one side, which
needed explaining and blurred at 16 px.)

Outputs (in the directory given, default brand/):
  cozy-logo.svg / .png      the wordmark on cream, with the tagline
  cozy-logo-dark.svg / .png the wordmark on indigo (workbench header)
  cozy-mark.svg / .png      the o alone on its tile — app icon, README corner
  cozy-favicon-{16,32,180}.png favicons, 180 = apple-touch (also cozy-favicon.svg)
  cozy-mark-mono.svg        the o in one color, no background — print, stamps
With the default directory it also refreshes what the web pages use, so one
command updates every copy:
  docs/favicon-32.png, docs/apple-touch-icon.png, docs/brand/cozy-logo.png
  docs/og-card.png          the social-preview card, 1200 x 630
  docs/{index,nowcast,dsge}.html   the inline SVG favicon and header mark
(then tools/gen_dsge_page.py for the standalone pages, and
tools/gen_banner_mark.py for the REPL banner).
Requires fontTools and the fonts-urw-base35 package; rsvg-convert for PNGs.
"""
import os, re, sys, subprocess, shutil
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.recordingPen import RecordingPen

OUT = sys.argv[1] if len(sys.argv) > 1 else "brand"
FONT = "/usr/share/fonts/opentype/urw-base35/URWGothic-Demi.otf"
FONT_TAG = "/usr/share/fonts/opentype/urw-base35/URWGothic-Book.otf"   # the tagline

# Palette — sampled from the painting (median-cut), then tuned to print.
INDIGO = "#2b2a4a"   # the dusk window
CREAM  = "#f3e6d3"   # plaster
EMBER  = "#f4a63a"   # the hearth
ARCS   = ("#d9552a", "#9b4f36", "#8e3318")   # sectional orange -> terracotta -> tile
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


def o_metrics():
    """The o of the wordmark face, in em units: its box, advance, and stem
    (half the difference between its outer and inner contours' widths)."""
    f = TTFont(FONT)
    gs, upm = f.getGlyphSet(), f['head'].unitsPerEm
    g = f.getBestCmap()[ord("o")]
    rp = RecordingPen(); gs[g].draw(rp)
    conts, cur = [], []
    for op, args in rp.value:
        if op == "moveTo": cur = [args[0]]
        elif op in ("lineTo", "curveTo", "qCurveTo"): cur += list(args)
        elif op in ("closePath", "endPath"): conts.append(cur); cur = []
    xs = sorted((min(p[0] for p in c), max(p[0] for p in c)) for c in conts)
    ys = [p[1] for c in conts for p in c]
    (xo0, xo1), (xi0, xi1) = xs[0], xs[-1]          # outer contour is the widest
    return dict(xmin=xo0 / upm, xmax=xo1 / upm, ymin=min(ys) / upm, ymax=max(ys) / upm,
                adv=f['hmtx'][g][0] / upm, stem=((xo1 - xo0) - (xi1 - xi0)) / 2 / upm)


# The pit, in units of the o's counter radius (the hole inside the letter):
SOFA_R, SOFA_W = 0.60, 0.24     # the ring of sectional: its radius and thickness
EMBER_R = 0.22                  # the hearth


def pit_o(cx, cy, r_out, stem, ink, mono=None):
    """The letter o as the conversation pit from above: the letter's ring, a
    ring of sectional inside it, the ember at the centre."""
    rc = r_out - stem
    return (f'<circle cx="{cx:.2f}" cy="{cy:.2f}" r="{r_out - stem/2:.2f}" fill="none" stroke="{mono or ink}" stroke-width="{stem:.2f}"/>\n'
            f'<circle cx="{cx:.2f}" cy="{cy:.2f}" r="{rc*SOFA_R:.2f}" fill="none" stroke="{mono or ARCS[0]}" stroke-width="{rc*SOFA_W:.2f}"/>\n'
            f'<circle cx="{cx:.2f}" cy="{cy:.2f}" r="{rc*EMBER_R:.2f}" fill="{mono or EMBER}"/>')


def pit_mark(cx, cy, R, mono=None, tile=None):
    """The mark: the o alone, cream on the indigo tile (or in one color, no tile)."""
    m = o_metrics()
    r_out = R * 0.93
    stem = r_out * m["stem"] / ((m["xmax"] - m["xmin"]) / 2)      # the letter's own proportion
    el = []
    if tile:
        el.append(f'<rect x="{cx-R*1.25:.1f}" y="{cy-R*1.25:.1f}" width="{R*2.5:.1f}" '
                  f'height="{R*2.5:.1f}" rx="{R*0.42:.1f}" fill="{tile}"/>')
    el.append(pit_o(cx, cy, r_out, stem, CREAM, mono))
    return "\n".join(el)


def svg(w, h, body, bg=None):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">\n'
            + (f'<rect width="{w}" height="{h}" fill="{bg}"/>\n' if bg else '') + body + '\n</svg>\n')


WORD_SIZE, WORD_X, WORD_BASE, WORD_TRACK = 190, 60.0, 172.0, -0.01
TAG_TRACK = 0.14                 # the tagline's letterspacing, in em


def wordmark(ink):
    """c, the pit, z, y — returns (svg body, x where the word ends)"""
    m, x, body = o_metrics(), WORD_X, []
    f = TTFont(FONT); cmap, hmtx, upm = f.getBestCmap(), f['hmtx'], f['head'].unitsPerEm
    for ch in "cozy":
        if ch == "o":
            r = (m["xmax"] - m["xmin"]) / 2 * WORD_SIZE
            cx = x + (m["xmin"] + m["xmax"]) / 2 * WORD_SIZE
            cy = WORD_BASE - (m["ymin"] + m["ymax"]) / 2 * WORD_SIZE
            body.append(pit_o(cx, cy, r, m["stem"] * WORD_SIZE, ink))
        else:
            ds, _ = glyph_paths(FONT, ch, WORD_SIZE, 0, x, WORD_BASE)
            body += [f'<path d="{d}" fill="{ink}"/>' for d in ds]
        x += hmtx[cmap[ord(ch)]][0] / upm * WORD_SIZE + WORD_TRACK * WORD_SIZE
    return "\n".join(body), x


def tagline(x, y, width, color, cap=21.0):
    """the tagline as paths, set to span `width` (never larger than cap)"""
    _, w100 = glyph_paths(FONT_TAG, TAGLINE, 100, TAG_TRACK, 0, 0)
    size = min(cap, 100 * width / w100)
    ds, _ = glyph_paths(FONT_TAG, TAGLINE, size, TAG_TRACK, x, y)
    return "\n".join(f'<path d="{d}" fill="{color}"/>' for d in ds)


def lockup_body(ink, tag_ink):
    word, x_end = wordmark(ink)
    return word + "\n" + tagline(WORD_X + 6, 248, x_end - WORD_X - 14, tag_ink), x_end + 54, 286


LOCKUP_W = 880                   # the band the word is centred in: the width every placement was laid out for


def lockup(bg, ink, tag_ink):
    body, w, h = lockup_body(ink, tag_ink)
    return svg(LOCKUP_W, h, f'<g transform="translate({(LOCKUP_W - w) / 2:.1f} 0)">\n{body}\n</g>', bg=bg)


def og_card():
    """The social-preview card: the dark wordmark, larger, over one line of what Cozy is."""
    body, w, h = lockup_body(CREAM, EMBER)
    k = 1.2
    return svg(1200, 630,
               f'<g transform="translate({(1200 - w * k) / 2:.1f} 96) scale({k})">\n{body}\n</g>'
               f'\n<text x="600" y="543" text-anchor="middle" font-family="DejaVu Sans, Verdana, sans-serif" '
               f'font-size="24" fill="{CREAM}" fill-opacity="0.78">functional matrix language  ·  C23  ·  '
               f'runs in your browser</text>', bg=INDIGO)


def inline_in_pages(favicon_svg):
    """The pages inline the favicon (as a data URI) and the header mark, so the
    standalone copies stay one file. Rewrite both from the favicon just made."""
    uri = (favicon_svg.strip().replace('"', "'").replace("#", "%23")
           .replace("<", "%3C").replace(">", "%3E").replace("\n", "%0A"))
    icon = f'<link rel="icon" type="image/svg+xml" href="data:image/svg+xml,{uri}">'
    inner = "".join(favicon_svg.strip().split("\n")[1:-1])                 # the tile, the rings, the ember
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
    "cozy-mark.svg":      svg(256, 256, pit_mark(128, 128, 90, tile=INDIGO)),
    "cozy-favicon.svg":   svg(64, 64, pit_mark(32, 32, 22.5, tile=INDIGO)),
    "cozy-mark-mono.svg": svg(256, 256, pit_mark(128, 128, 90, mono="#000000")),
    "cozy-logo.svg":      lockup(CREAM, INDIGO, ARCS[1]),
    "cozy-logo-dark.svg": lockup(INDIGO, CREAM, EMBER),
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
