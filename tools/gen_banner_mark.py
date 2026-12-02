#!/usr/bin/env python3
"""gen_banner_mark.py — the logo mark for the REPL's start-up banner.

Draws brand/'s mark (three nested arcs around the hearth's ember) on a
pixel grid small enough for a terminal: 8 text rows by 25 columns, two
pixels per cell with the upper/lower half-block characters and 24-bit
colour. The arcs sit on integer radii with one clear pixel between them,
so they stay separate at this size (a straight downscale of the SVG blurs
them together). Prints the C string literals that repl.c's print_banner
uses; paste them over BANNER_MARK when the mark changes.

    python3 tools/gen_banner_mark.py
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


if __name__ == "__main__":
    g = pixels()
    print(f"/* {len(g) // 2} rows x {len(g[0])} columns, from tools/gen_banner_mark.py */")
    for r in c_rows(g):
        print(f'    "{r}",')
