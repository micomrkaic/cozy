#!/usr/bin/env python3
"""gen_logo.py — Cozy's logo, generated.

The name comes from admiration for 1970s interiors — the conversation
pit: a sunken circle of curved orange sectional around a hearth, under a
dusk window. The painting that fixed the reference can't be a logo (it
dies at 16 px and in one color), so the mark keeps its motif and its
palette: the pit seen from above, drawn in the decade's own shape, the
rounded square — three nested squircles, the steps and the sectional's
rows going down to the hearth's ember, open on one side as the sectional
is, where you walk in. The opening also makes the mark a C. Burnt orange /
terracotta on dusk indigo, with the wordmark set in URW Gothic Demi — the
free ITC Avant Garde, the 1970s typeface. Glyphs are converted to paths so
the SVGs are self-contained.

(Until 0.1.65 the mark was three nested arcs under the ember. It read as a
Wi-Fi symbol upside down, left half the tile empty and blurred at 16 px.)

Outputs (in the directory given, default brand/):
  cozy-mark.svg / .png      the tile alone — app icon, README corner
  cozy-favicon-{16,32,180}.png favicons, 180 = apple-touch (also cozy-favicon.svg)
  cozy-mark-mono.svg        one color, no background — print, stamps
  cozy-logo.svg / .png      horizontal lockup on cream, with the tagline
  cozy-logo-dark.svg / .png the lockup on indigo (workbench header)
With the default directory it also refreshes what the web pages use, so one
command updates every copy of the mark:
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


# The mark's geometry, in units of R (the tile is 2.5 R wide). One place: the
# REPL banner's pixel version (tools/gen_banner_mark.py) restates the idea at
# 16 px, where these proportions cannot hold.
RINGS   = (0.92, 0.64, 0.36)    # half-width of each squircle, outside in
STROKE  = 0.15
EMBER_R = 0.13
OPENING = 0.72                  # the way in: this fraction of each ring's right side is left open
SQ_K    = 0.909                 # cubic control distance: one Bezier per quarter that passes through
                                # the superellipse |x|^4 + |y|^4 = 1 on the diagonal (a circle is 0.5523)


def _split(p0, p1, p2, p3, t):
    """de Casteljau: the two halves of a cubic at t"""
    lerp = lambda a, b: (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
    a, b, c = lerp(p0, p1), lerp(p1, p2), lerp(p2, p3)
    d, e = lerp(a, b), lerp(b, c)
    f = lerp(d, e)
    return (p0, a, d, f), (f, e, c, p3)


def squircle_c(cx, cy, a):
    """A squircle of half-width a, open on the right: path data, 4 cubics."""
    k = SQ_K * a
    q1 = ((a, 0), (a, k), (k, a), (0, a))           # right -> bottom (y grows downward)
    q2 = ((0, a), (-k, a), (-a, k), (-a, 0))        # bottom -> left
    q3 = ((-a, 0), (-a, -k), (-k, -a), (0, -a))     # left -> top
    q4 = ((0, -a), (k, -a), (a, -k), (a, 0))        # top -> right
    lo, hi = 0.0, 1.0                               # where q1 reaches y = OPENING * a
    for _ in range(40):
        t = (lo + hi) / 2
        y = 3 * (1 - t) ** 2 * t * k + 3 * (1 - t) * t * t * a + t ** 3 * a   # q1's y: 0, k, a, a
        lo, hi = (t, hi) if y < OPENING * a else (lo, t)
    t = (lo + hi) / 2
    first = _split(*q1, t)[1]                       # q1 from the opening's lower lip
    last = _split(*q4, 1 - t)[0]                    # q4 up to its upper lip
    pt = lambda p: f"{cx + p[0]:.2f} {cy + p[1]:.2f}"
    d = "M " + pt(first[0])
    for seg in (first, q2, q3, last):
        d += " C " + ", ".join(pt(p) for p in seg[1:])
    return d


def pit_mark(cx, cy, R, mono=None, tile=None):
    """The conversation pit from above: three squircles around an ember, open where you walk in."""
    el = []
    if tile:
        el.append(f'<rect x="{cx-R*1.25:.1f}" y="{cy-R*1.25:.1f}" width="{R*2.5:.1f}" '
                  f'height="{R*2.5:.1f}" rx="{R*0.42:.1f}" fill="{tile}"/>')
    for r, col in zip(RINGS, ARCS):
        el.append(f'<path d="{squircle_c(cx, cy, R * r)}" fill="none" stroke="{mono or col}" '
                  f'stroke-width="{R*STROKE:.1f}" stroke-linecap="round" stroke-linejoin="round"/>')
    el.append(f'<circle cx="{cx}" cy="{cy}" r="{R*EMBER_R:.1f}" fill="{mono or EMBER}"/>')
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


def og_card():
    """The social-preview card: the dark lockup, larger, over one line of what Cozy is."""
    paths, _ = word_paths("cozy", 150)
    wm = "\n".join(f'<path d="{p}" fill="{CREAM}"/>' for p in paths)
    body = ('<g transform="translate(56 120.5) scale(1.237)">\n' + pit_mark(118, 118, 72)
            + f'\n<g transform="translate(236 158)">{wm}</g>'
            + f'\n<text x="239" y="234" font-family="URW Gothic, ITC Avant Garde Gothic, sans-serif" '
              f'font-size="21" letter-spacing="3" fill="{EMBER}">{TAGLINE}</text>\n</g>'
            + f'\n<text x="600" y="543" text-anchor="middle" font-family="DejaVu Sans, Verdana, sans-serif" '
              f'font-size="24" fill="{CREAM}" fill-opacity="0.78">functional matrix language  ·  C23  ·  '
              f'runs in your browser</text>')
    return svg(1200, 630, body, bg=INDIGO)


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
    "cozy-logo.svg":      lockup(CREAM, INDIGO, ARCS[1], INDIGO),
    "cozy-logo-dark.svg": lockup(INDIGO, CREAM, EMBER, None),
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
