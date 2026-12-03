# brand/ — the Cozy logo

<p align="center"><img alt="Cozy" src="cozy-logo.png" width="560"></p>

The name comes from admiration for 1970s interiors — the conversation pit: a
sunken circle of curved orange sectional around a hearth, under a dusk
window. [The painting](reference-painting.png) that fixed the reference can't
be a logo (it dies at 16 px and in one color), so the logo keeps its motif and
its palette and puts them where the name already has a circle: **the o of
"cozy" is the pit**, seen from above. The letter's own ring is the edge of
the sunken floor; inside it is a ring of sectional, burnt orange; at the
centre is the hearth's ember. The word is set in URW Gothic Demi — the free
ITC Avant Garde, the 1970s typeface — whose o is a true circle, which is what
lets the letter be the drawing. Where a mark is needed alone (app icon,
favicon, the REPL banner) it is that o by itself, cream on the indigo tile.

Earlier marks sat beside the word, not in it. Until 0.1.65: three nested
arcs under the ember, which read as a Wi-Fi symbol upside down. In 0.1.66
and 0.1.67: three nested squircles open on one side, which needed explaining
and blurred at 16 px.

## Files

| file | use |
|---|---|
| `cozy-logo.svg` / `.png` | the wordmark on cream, with the tagline — README, documents |
| `cozy-logo-dark.svg` / `.png` | the wordmark on indigo — dark backgrounds, workbench header |
| `cozy-mark.svg` / `.png` | the o alone on its tile — app icon, avatars, small placements |
| `cozy-mark-mono.svg` | the o in one color, no background — print, stamps, embossing |
| `cozy-favicon.svg`, `cozy-favicon-{16,32,180}.png` | favicons (180 px = Apple touch icon) |
| `reference-painting.png` | the source painting; reference only, not for use as a logo |
| `banner-ascii.png` | the old ASCII banner (the REPL's start-up banner), kept for history |

Copies used by the web pages live in `docs/` (`favicon-32.png`,
`apple-touch-icon.png`, `og-card.png`, and `brand/cozy-logo.png`, so the
books' `brand/cozy-logo.png` resolves in the docs pane as it does on
GitHub); the SVG favicon and the header mark are inlined in each page so the
standalone pages stay one file.

## Where else the logo appears

- **The web pages** (`docs/`): the header mark, the favicons, and the
  social-preview card.
- **The REPL's start-up banner**: the mark (the o on its tile) beside the ASCII wordmark, when
  the terminal is colour and at least 72 columns wide (narrower, or
  `NO_COLOR`, keeps the wordmark alone). Where the terminal draws inline
  images it is the real PNG: the browser playground and the workbench
  (xterm.js with its image addon), iTerm2 and WezTerm (iTerm2 protocol),
  kitty and Ghostty (kitty protocol). Everywhere else, and inside tmux or
  screen, it is drawn in half-block pixels. `COZY_BANNER_IMAGE=iterm`,
  `kitty` or `none` overrides the choice. `tools/gen_banner_mark.py` makes
  both forms into `banner_mark.inc`.
- **The three books** (manual, book, packages): their Markdown opens with the lockup, and
  their PDFs open with a title page carrying it
  (`doc/titlepage_*.tex`; `make pdfs`).
  `doc/pdf_titlepage.lua` drops the inline copy from the PDFs so it is not
  printed twice.

## Palette

| name | hex | role |
|---|---|---|
| indigo | `#2b2a4a` | the dusk window — tile and dark background |
| cream | `#f3e6d3` | plaster — light background |
| ember | `#f4a63a` | the hearth, tagline on indigo |
| sectional | `#d9552a` | the ring of sectional inside the o |
| terracotta | `#9b4f36` | tagline on cream |
| tile | `#8e3318` | not in the logo; kept for accents (captions, rules) |

## Regenerating

All SVGs are generated. Every glyph, the tagline's included, is converted to
paths, so the SVGs need no font to display:

    python3 tools/gen_logo.py            # brand/, and every copy under docs/
    python3 tools/gen_banner_mark.py     # the REPL banner (banner_mark.inc)
    python3 tools/gen_dsge_page.py       # the standalone web pages
    make pdfs                            # the books' title pages

Run with no argument, `gen_logo.py` also refreshes the copies the web pages
use: `docs/favicon-32.png`, `docs/apple-touch-icon.png`, `docs/og-card.png`,
`docs/brand/cozy-logo.png`, and the favicon and header mark inlined in
`docs/index.html`, `nowcast.html` and `dsge.html`. Given a directory
(`gen_logo.py somewhere`) it writes only the kit there.

It needs fontTools and the `fonts-urw-base35` package; with `rsvg-convert`
on the PATH it also renders the PNGs. Don't edit the SVGs by hand.
