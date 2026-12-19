# brand/ — the Cozy logo

<p align="center"><img alt="Cozy" src="cozy-logo.png" width="560"></p>

The name comes from admiration for 1970s interiors — the conversation pit: a
sunken circle of curved orange sectional around a hearth, under a dusk
window ([the painting](reference-painting.png) that fixed the reference). The
logo is the word itself, set the way that decade set warm words: a fat, soft
serif with two stacked drop shadows, in the painting's palette — burnt
orange, ember, dusk indigo, plaster cream. There is no emblem; the letters
carry it. Where a mark is needed alone (app icon, favicon, the REPL banner)
it is the **c**, cream on the indigo tile.

The word is set in Caprasimo, a face in the manner of Cooper Black, and the
tagline in Poppins Light. Both are under the SIL Open Font License and are
kept in [`fonts/`](fonts/) with their licences. Poppins Regular is there
too: the window (`cozy --cute`) sets its own words in it under the two Cozy
themes, and its panes' titles in Caprasimo.

Earlier logos drew the pit. Until 0.1.65: three nested arcs under an ember,
which read as a Wi-Fi symbol upside down. In 0.1.66 and 0.1.67: three nested
squircles open on one side. In 0.1.68: the o of the word as rings around an
ember; it was dropped because a ringed dot is a bullseye, and that shape is
another company's well-known mark.

## Files

| file | use |
|---|---|
| `cozy-logo.svg` / `.png` | the wordmark on cream, with the tagline — README, documents |
| `cozy-logo-dark.svg` / `.png` | the wordmark on indigo — dark backgrounds, workbench header |
| `cozy-logo-mono.svg` | the word alone in one color, no shadows — print, stamps, embossing |
| `cozy-mark.svg` / `.png` | the c on its tile — app icon, avatars, small placements |
| `cozy-mark-mono.svg` | the c in one color, no background |
| `cozy-favicon.svg`, `cozy-favicon-{16,32,180}.png` | favicons (180 px = Apple touch icon) |
| `fonts/` | the two typefaces and their licences (SIL OFL 1.1) |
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
- **The REPL's start-up banner**: the mark (the c on its tile) beside the ASCII wordmark, when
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
| indigo | `#2b2a4a` | the dusk window — tile, dark background, the deepest shadow on cream |
| cream | `#f3e6d3` | plaster — light background, the letters on indigo |
| ember | `#f4a63a` | the hearth — middle shadow on cream, tagline on indigo |
| sectional | `#d9552a` | the letters on cream, middle shadow on indigo |
| terracotta | `#9b4f36` | tagline on cream |
| tile | `#8e3318` | the deepest shadow on indigo |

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

It needs fontTools; with `rsvg-convert` on the PATH it also renders the PNGs.
The typefaces come from `fonts/`, so nothing has to be installed. Don't edit
the SVGs by hand.
