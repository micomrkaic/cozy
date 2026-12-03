#!/usr/bin/env python3
"""gen_banner_mark.py — the logo mark for the REPL's start-up banner.

Writes banner_mark.inc, which repl.c includes, with the mark (brand/: the o
of "cozy" as the conversation pit from above — the letter's ring, a ring of
sectional, the hearth's ember — on its dusk-indigo tile) in two forms:

  BANNER_MARK_PNG   the mark itself, a small palette PNG (base64), for
                    terminals that draw inline images — the browser
                    terminal, iTerm2, WezTerm, kitty, Ghostty. Smooth
                    curves, scaled by the terminal to 8 rows.
  BANNER_MARK       the fallback everywhere else: the mark in half-block
                    pixels and 24-bit colour, 8 rows by 16 columns (16 x 16
                    pixels). The tile is drawn too, so the cream ring has
                    its ground on a light terminal as on a dark one. The
                    rings sit on pixel boundaries (a straight downscale of
                    the SVG blurs them together).
  BANNER_MARK_COLS  its width, which repl.c lays the wordmark out beside.

    python3 tools/gen_banner_mark.py           # regenerate banner_mark.inc
    python3 tools/gen_banner_mark.py --check   # fail if it is out of date

Regenerating needs rsvg-convert and Pillow (for the PNG); --check only
re-derives the block rows and compares, so it needs neither.
"""
import math

INDIGO, CREAM = (0x2b, 0x2a, 0x4a), (0xf3, 0xe6, 0xd3)                # brand palette
ORANGE, EMBER = (0xd9, 0x55, 0x2a), (0xf4, 0xa6, 0x3a)
SIZE = 16                                # pixels each way: 8 text rows of half-blocks
# Distances from the centre, in pixels, chosen so every edge falls between pixels:
EMBER_R = 1.0                            # the centre 2 x 2
SOFA = (1.9, 2.9)                        # the ring of sectional: one pixel
LETTER = (3.9, 6.1)                      # the o itself: two pixels
CORNER = 2.6                             # the tile's corner radius
SS, THRESHOLD = 8, 0.5                   # supersampling, coverage to light a pixel


def pixels():
    c = SIZE / 2

    def colour(x, y):
        dx, dy = abs(x - c), abs(y - c)
        qx, qy = dx - (c - CORNER), dy - (c - CORNER)        # the rounded corners of the tile
        if qx > 0 and qy > 0 and qx * qx + qy * qy > CORNER * CORNER:
            return None
        d = (dx * dx + dy * dy) ** 0.5
        if d <= EMBER_R: return EMBER
        if SOFA[0] <= d <= SOFA[1]: return ORANGE
        if LETTER[0] <= d <= LETTER[1]: return CREAM
        return INDIGO

    grid = []
    for j in range(SIZE):
        row = []
        for i in range(SIZE):
            hits = {}
            for a in range(SS):
                for b in range(SS):
                    col = colour(i + (a + .5) / SS, j + (b + .5) / SS)
                    if col:
                        hits[col] = hits.get(col, 0) + 1
            lit = hits and sum(hits.values()) >= THRESHOLD * SS * SS
            row.append(max(hits, key=hits.get) if lit else None)
        grid.append(row)
    return grid


def fg(c): return "\\033[38;2;%d;%d;%dm" % c
def bg(c): return "\\033[48;2;%d;%d;%dm" % c


def c_rows(grid):
    rows = []
    for j in range(0, len(grid), 2):
        s, state = "", (None, None)            # (fg, bg) currently set
        for top, bot in zip(grid[j], grid[j + 1]):
            if top and bot and top != bot: want, ch = (top, bot), "\\u2580"   # upper half
            elif top and bot:               want, ch = (top, None), "\\u2588"  # full block
            elif top:                       want, ch = (top, None), "\\u2580"
            elif bot:                       want, ch = (bot, None), "\\u2584"  # lower half
            else:                           want, ch = (None, None), " "
            if want != state:
                if (state[1] and not want[1]) or (state[0] and not want[0]):
                    s += "\\033[0m"; state = (None, None)
                if want[0] and want[0] != state[0]: s += fg(want[0])
                if want[1] and want[1] != state[1]: s += bg(want[1])
                state = want
            s += ch
        if state != (None, None):
            s += "\\033[0m"
        rows.append(s)
    return rows


# The PNG: the favicon itself, cropped to its tile (the corners stay transparent).
CROP = "3.9 3.9 56.2 56.2"            # x y w h in the 64-unit favicon space
PNG_WIDTH = 420                       # sharp at 8 rows on a 2x screen


def png_bytes():
    import io, subprocess
    from PIL import Image
    svg = open("brand/cozy-favicon.svg").read()
    svg = svg.replace('viewBox="0 0 64 64" width="64" height="64"', f'viewBox="{CROP}"')
    png = subprocess.run(["rsvg-convert", "-w", str(PNG_WIDTH)], input=svg.encode(),
                         capture_output=True, check=True).stdout
    img = Image.open(io.BytesIO(png)).convert("RGBA")
    out = io.BytesIO()
    img.quantize(colors=32, method=Image.Quantize.FASTOCTREE).save(out, "PNG", optimize=True)
    return out.getvalue()


def blocks_text():
    g = pixels()
    lines = [f"/* BANNER_MARK: {len(g) // 2} rows x {len(g[0])} columns of half-block pixels */",
             "static const char *const BANNER_MARK[] = {"]
    lines += [f'    "{r}",' for r in c_rows(g)]
    return "\n".join(lines + ["};", f"enum {{ BANNER_MARK_COLS = {len(g[0])} }};", ""])


def png_text(data):
    import base64
    b = base64.b64encode(data).decode()
    lines = [f"/* BANNER_MARK_PNG: the mark as a {len(data)}-byte PNG, base64 */",
             f"enum {{ BANNER_MARK_PNG_BYTES = {len(data)} }};",
             "static const char BANNER_MARK_PNG[] ="]
    lines += [f'    "{b[i:i + 76]}"' for i in range(0, len(b), 76)]
    lines[-1] += ";"
    return "\n".join(lines + [""])


HEAD = ("/* banner_mark.inc — GENERATED by tools/gen_banner_mark.py from brand/'s mark;\n"
        " * do not edit. The REPL banner's logo: an inline-image PNG and a\n"
        " * half-block fallback (see print_banner in repl.c). */\n")

if __name__ == "__main__":
    import sys
    if "--check" in sys.argv:
        cur = open("banner_mark.inc").read()
        if blocks_text() not in cur or not cur.startswith(HEAD):
            sys.exit("banner_mark.inc: stale — run python3 tools/gen_banner_mark.py")
        print("banner_mark.inc: current")
    else:
        open("banner_mark.inc", "w").write(HEAD + blocks_text() + png_text(png_bytes()))
        print("banner_mark.inc: written")
