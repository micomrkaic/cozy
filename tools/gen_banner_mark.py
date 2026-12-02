#!/usr/bin/env python3
"""gen_banner_mark.py — the logo mark for the REPL's start-up banner.

Writes banner_mark.inc, which repl.c includes, with the mark (brand/: three
nested arcs around the hearth's ember) in two forms:

  BANNER_MARK_PNG   the mark itself, a small palette PNG (base64), for
                    terminals that draw inline images — the browser
                    terminal, iTerm2, WezTerm, kitty, Ghostty. Smooth
                    curves, scaled by the terminal to 8 rows.
  BANNER_MARK       the fallback everywhere else: the mark in half-block
                    pixels and 24-bit colour, 8 rows by 25 columns. The
                    arcs sit on integer radii with one clear pixel between
                    them, so they stay separate at this size (a straight
                    downscale of the SVG blurs them together).

    python3 tools/gen_banner_mark.py           # regenerate banner_mark.inc
    python3 tools/gen_banner_mark.py --check   # fail if it is out of date

Regenerating needs rsvg-convert and Pillow (for the PNG); --check only
re-derives the block rows and compares, so it needs neither.
"""
import math

ARCS = [(0xd9, 0x55, 0x2a), (0x9b, 0x4f, 0x36), (0x8e, 0x33, 0x18)]  # brand palette
EMBER = (0xf4, 0xa6, 0x3a)
R, GAP, SW, EMBER_R, TOP = 11, 3.5, 1.6, 1.4, 4   # outer radius, arc spacing, stroke (px)
SS, THRESHOLD = 8, 0.5                             # supersampling, coverage to light a pixel


def pixels():
    radii = [R, R - GAP, R - 2 * GAP]
    w = int(2 * R + math.ceil(SW) + 1)
    cx, cy = w / 2, float(TOP)
    h = int(math.ceil(cy + R + SW / 2)); h += h % 2
    ey = cy - GAP * 0.95

    def colour(x, y):
        if math.hypot(x - cx, y - ey) <= EMBER_R:
            return EMBER
        for r, c in zip(radii, ARCS):
            if y >= cy and abs(math.hypot(x - cx, y - cy) - r) <= SW / 2:
                return c
            if cy - SW * 0.55 <= y < cy and min(abs(x - (cx - r)), abs(x - (cx + r))) <= SW / 2:
                return c          # the round cap above each arc's end
        return None

    grid = []
    for j in range(h):
        row = []
        for i in range(w):
            hits = {}
            for a in range(SS):
                for b in range(SS):
                    c = colour(i + (a + .5) / SS, j + (b + .5) / SS)
                    if c:
                        hits[c] = hits.get(c, 0) + 1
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


# The PNG: the favicon's geometry, cropped to the arcs, on no background.
CROP = "10.4 22.3 43.2 29.5"          # x y w h in the 64-unit favicon space
PNG_WIDTH = 420                       # sharp at 8 rows on a 2x screen


def png_bytes():
    import io, subprocess
    from PIL import Image
    svg = open("brand/cozy-favicon.svg").read()
    svg = svg.replace('viewBox="0 0 64 64" width="64" height="64"', f'viewBox="{CROP}"')
    svg = "\n".join(l for l in svg.split("\n") if not l.startswith("<rect"))   # drop the tile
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
    return "\n".join(lines + ["};", ""])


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
