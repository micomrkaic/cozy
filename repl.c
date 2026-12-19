#define _GNU_SOURCE
/* repl.c — Cozy interactive REPL.
 *
 * Lifetime note: the evaluator stores environment names as non-owning slices
 * into the source and closures as raw pointers into the parse arena. So every
 * ACCEPTED entry's (arena, source) pair must outlive the session — a closure
 * defined at the prompt keeps referencing both. We therefore retain each
 * accepted entry and free the lot only at exit. Rejected/incomplete entries
 * are discarded immediately. (Aborted runtime errors leak their in-flight
 * temporaries via longjmp — bounded per error, the one rough edge here.)
 *
 * Completeness: the parser swallows newlines inside (), [], and if..end, so an
 * unterminated construct fails at EOF. Thus "error whose token is EOF" means
 * "incomplete, read another line"; any other error is a real syntax error. */
#include "repl.h"
#include "lexer.h"
#include "parser.h"
#include "arena.h"
#include "ast.h"
#include "value.h"
#include <time.h>
#include "version.h"
#include "linalg.h"
#include "eval.h"
#include "vm.h"

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <signal.h>
#include <setjmp.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <termios.h>

#include "lineedit.h"                       /* isocline: editing, history, completion */
#ifdef __EMSCRIPTEN__
extern int cozy_term_readbyte(long timeout_ms);   /* the browser's terminal (wasm_api.c) */
extern int cozy_term_rows(void);
extern int cozy_term_cols(void);
#endif

/* Called before each new prompt (not a continuation): the browser REPL
 * sends the page its workspace from here, so the side panes follow the
 * session without running commands of their own. Null natively. */
void (*repl_prompt_hook)(Interp *I) = nullptr;

/* The page's notice, in band: before each prompt the workspace listing
 * travels as a private OSC sequence, ESC ] 5379 ; <base64> BEL, which the
 * page's xterm.js catches (a terminal ignores an OSC it does not know).
 * The same bytes whether the REPL is native on the workbench's pty or
 * WebAssembly in the page: one handler, both engines. */
void repl_osc_notice(Interp *I)
{
    extern void cozy_who_text(Interp *, FILE *);
    char *buf = nullptr; size_t sz = 0;
    FILE *m = open_memstream(&buf, &sz);
    if (!m) return;
    cozy_who_text(I, m);
    fclose(m);
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    fputs("\033]5379;", stdout);
    for (size_t i = 0; i < sz; i += 3) {
        unsigned v = (unsigned char)buf[i] << 16;
        if (i + 1 < sz) v |= (unsigned char)buf[i + 1] << 8;
        if (i + 2 < sz) v |= (unsigned char)buf[i + 2];
        putchar(b64[(v >> 18) & 63]); putchar(b64[(v >> 12) & 63]);
        putchar(i + 1 < sz ? b64[(v >> 6) & 63] : '=');
        putchar(i + 2 < sz ? b64[v & 63] : '=');
    }
    fputs("\007", stdout);
    fflush(stdout);
    free(buf);
}

/* is output a terminal? natively isatty; in the browser, the page's */
static bool out_is_tty(void)
{
#ifdef __EMSCRIPTEN__
    return le_interactive();
#else
    return isatty(fileno(stdout)) != 0;
#endif
}

/* ------------------------------------------------------------------ */
/* session retention: accepted (arena, source) pairs live until exit   */
/* ------------------------------------------------------------------ */
typedef struct { Arena **arenas; char **srcs; size_t count, cap; } Keep;

static void keep_push(Keep *k, Arena *a, char *src)
{
    if (k->count == k->cap) {
        k->cap = k->cap ? k->cap * 2 : 16;
        k->arenas = realloc(k->arenas, k->cap * sizeof *k->arenas);
        k->srcs   = realloc(k->srcs,   k->cap * sizeof *k->srcs);
        if (!k->arenas || !k->srcs) abort();
    }
    k->arenas[k->count] = a;
    k->srcs[k->count]   = src;
    k->count++;
}

static void keep_free_all(Keep *k)
{
    for (size_t i = 0; i < k->count; i++) { arena_free(k->arenas[i]); free(k->srcs[i]); }
    free(k->arenas); free(k->srcs);
}

/* line input: lineedit.c (isocline) — completion, history, editing */

static char *append_line(char *acc, size_t *len, const char *line)
{
    size_t ll = strlen(line);
    acc = realloc(acc, *len + ll + 2);
    if (!acc) abort();
    memcpy(acc + *len, line, ll);
    *len += ll;
    acc[(*len)++] = '\n';
    acc[*len] = '\0';
    return acc;
}

static bool is_blank(const char *s)
{
    for (; *s; s++) if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') return false;
    return true;
}

/* ------------------------------------------------------------------ */
/* diagnostics                                                         */
/* ------------------------------------------------------------------ */
/* Under a host that draws the screen (cozy-qt) a diagnostic travels between
 * two marks, SOH and STX, so the host can set it apart (in red) without a
 * second stream whose order against the first nobody could vouch for. */
static void print_diag(const char *src, uint32_t line, uint32_t col, const char *msg)
{
    if (le_hosted()) { fflush(stdout); fputc('\001', stderr); }
    fprintf(stderr, "  error at %u:%u: %s\n", line, col, msg ? msg : "error");
    const char *p = src;
    for (uint32_t ln = 1; ln < line && *p; p++) if (*p == '\n') ln++;
    const char *eol = p;
    while (*eol && *eol != '\n') eol++;
    fprintf(stderr, "    %.*s\n", (int)(eol - p), p);
    fprintf(stderr, "    %*s^\n", col ? (int)col - 1 : 0, "");
    if (le_hosted()) fputc('\002', stderr);
}

/* ------------------------------------------------------------------ */
/* SIGINT: cancel the current (possibly multi-line) entry, don't exit  */
/* ------------------------------------------------------------------ */
static sigjmp_buf g_sigint_jmp;
static void on_sigint(int sig) { (void)sig; siglongjmp(g_sigint_jmp, 1); }

/* ------------------------------------------------------------------ */
/* output paging ('more on' captures an entry's output and pages it)   */
/* ------------------------------------------------------------------ */
static bool g_more;              /* paging enabled? (default off) */

/* Open the user's pager for writing ($PAGER, else less). What we page is
 * colored, and less prints color escapes as literal ESC[1;36m noise unless
 * it is told -R — which a bare PAGER=less, the commonest setting there is,
 * does not say. So -R is appended to $LESS for the pager we start (the last
 * option wins; other pagers do not read the variable). Once per session. */
static FILE *open_pager(void)
{
    static bool less_told;
    if (!less_told) {
        less_told = true;
        const char *cur = getenv("LESS");
        char buf[1024];
        snprintf(buf, sizeof buf, "%s%s-R", cur ? cur : "", cur && *cur ? " " : "");
        setenv("LESS", buf, 1);
    }
    const char *pager = getenv("PAGER");
    if (!pager || !*pager) pager = "less";
    return popen(pager, "w");
}

/* A small pager for where there is no less: the browser, and the native
 * workbench (COZY_PAGER=builtin), so the page shows the same thing whichever
 * engine answers. Space or f pages, Enter or j steps a line, q (or Ctrl-C,
 * Esc) quits. */
static int pager_key(void)
{
#ifdef __EMSCRIPTEN__
    return cozy_term_readbyte(-1);
#else
    struct termios oldt, raw;
    bool tty = isatty(0) && tcgetattr(0, &oldt) == 0;
    if (tty) { raw = oldt; raw.c_lflag &= (tcflag_t)~(ICANON | ECHO); raw.c_cc[VMIN] = 1; raw.c_cc[VTIME] = 0;
               tcsetattr(0, TCSANOW, &raw); }
    unsigned char c = 0;
    ssize_t n = read(0, &c, 1);
    if (tty) tcsetattr(0, TCSANOW, &oldt);
    return n == 1 ? c : -1;
#endif
}
static int pager_rows(void)
{
#ifdef __EMSCRIPTEN__
    return cozy_term_rows();
#else
    struct winsize ws;
    return ioctl(fileno(stdout), TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0 ? ws.ws_row : 24;
#endif
}
static bool pager_builtin_wanted(void)
{
#ifdef __EMSCRIPTEN__
    return true;
#else
    const char *p = getenv("COZY_PAGER");
    return p && !strcmp(p, "builtin");
#endif
}
static void page_builtin(const char *buf, size_t sz)
{
    int rows = pager_rows();
    if (rows < 4) rows = 24;
    int page = rows - 1, shown = 0;
    size_t pos = 0;
    while (pos < sz) {
        const char *nl = memchr(buf + pos, '\n', sz - pos);
        size_t end = nl ? (size_t)(nl - buf) + 1 : sz;
        fwrite(buf + pos, 1, end - pos, stdout);
        pos = end; shown++;
        if (shown >= page && pos < sz) {
            fputs("\033[7m-- more --  space: page  Enter: line  q: quit\033[0m", stdout);
            fflush(stdout);
            int k = pager_key();
            fputs("\r\033[K", stdout);
            if (k < 0 || k == 'q' || k == 'Q' || k == 3 || k == 27) break;
            shown = (k == '\r' || k == '\n' || k == 'j') ? page - 1 : 0;
        }
    }
    fflush(stdout);
}

/* A host that owns the screen (cozy-qt) has no terminal for a pager to draw
 * on. What would be paged is handed to it down the output stream, between
 * ENQ and ACK, so that it arrives after everything printed before it and
 * before the prompt that follows: `what` on a line, then the text. The host
 * shows it in its own pager, or in its console when it fits there. */
static void host_page(const char *what, const char *buf, size_t sz)
{
    fflush(stdout); fflush(stderr);
    fputc('\005', stdout);
    fputs(what, stdout);
    fputc('\n', stdout);
    for (size_t i = 0; i < sz; i++)
        if (buf[i] != '\006') fputc(buf[i], stdout);
    fputc('\006', stdout);
    fflush(stdout);
}

/* The documents `manual` reads, by the word that asks for each. One list
 * for the command, for a host's menu, and for where each file is looked
 * for: the working directory, /usr/local/share/cozy, beside the binary and
 * ../share/cozy from it (after make install); COZY_MANUAL names another
 * file for the manual itself. */
static const struct { const char *name, *file, *title; } g_docs[] = {
    { "",          "MANUAL.md",       "Manual" },
    { "book",      "BOOK.md",         "Book of examples" },
    { "packages",  "PACKAGES.md",     "Packages" },
    { "changelog", "CHANGELOG.md",    "What changed" },
    { "lessons",   "LESSONS.md",      "Lessons" },
    { "design",    "DESIGN_NOTES.md", "Design notes" },
    { "readme",    "README.md",       "Readme" },
};
bool repl_doc_at(int i, const char **name, const char **file, const char **title)
{
    if (i < 0 || (size_t)i >= sizeof g_docs / sizeof *g_docs) return false;
    *name = g_docs[i].name; *file = g_docs[i].file; *title = g_docs[i].title;
    return true;
}
FILE *repl_doc_open(const char *name, const char **file)
{
    *file = nullptr;
    for (size_t di = 0; di < sizeof g_docs / sizeof *g_docs; di++)
        if (strcmp(name, g_docs[di].name) == 0) { *file = g_docs[di].file; break; }
    if (!*file) return nullptr;
    FILE *mf = nullptr;
    const char *envp = getenv("COZY_MANUAL");
    if (*name == '\0' && envp && *envp && (mf = fopen(envp, "rb"))) return mf;   /* override */
    if ((mf = fopen(*file, "rb"))) return mf;
    char path[1100];
    snprintf(path, sizeof path, "/usr/local/share/cozy/%s", *file);
    if ((mf = fopen(path, "rb"))) return mf;
    return fopen_asset(*file);                   /* beside the binary, wherever we run */
}

static void page_output(const char *buf, size_t sz)
{
    if (!buf || sz == 0) return;
    if (le_hosted()) { host_page("page", buf, sz); return; }
    if (pager_builtin_wanted()) { page_builtin(buf, sz); return; }
    size_t lines = 0;
    for (size_t i = 0; i < sz; i++) if (buf[i] == '\n') lines++;
    int rows = 24;
    struct winsize ws;
    if (ioctl(fileno(stdout), TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) rows = ws.ws_row;
    if ((int)lines < rows) { fwrite(buf, 1, sz, stdout); return; }
    FILE *p = open_pager();
    if (!p) { fwrite(buf, 1, sz, stdout); return; }
    fwrite(buf, 1, sz, p);
    pclose(p);
}

/* If `line` is the command `word` (followed by end or whitespace, not '('),
 * return a pointer to its trimmed argument (empty string if none); else null. */
/* ------------------------------------------------------------------ */
/* the tutor (packages/tutor.cz) — the REPL's side. The lessons and their */
/* checks are Cozy; the REPL starts them ("tutor"), hands every entry to */
/* the lesson (tutor_after, with the entry's text, value and error), maps */
/* the tutor's words (hint, skip, back, again, a bare Enter) to it, and   */
/* keeps the learner's place in ~/.cozy_tutor across sessions.           */
/* ------------------------------------------------------------------ */
static bool tutor_active(EnvObj *g)
{
    Value v;
    if (!env_lookup(g, "tutor_on", 8, &v)) return false;
    bool on = v.kind == VAL_INT && v.as.i > 0;
    value_release(v);
    return on;
}

static void tutor_path(char *buf, size_t n)
{
    const char *home = getenv("HOME");
    snprintf(buf, n, "%s/.cozy_tutor", home ? home : ".");
}

static long tutor_saved(void)
{
    char p[4096]; tutor_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    long k = 0;
    if (f) { if (fscanf(f, "%ld", &k) != 1) k = 0; fclose(f); }
    return k;
}

static void tutor_save(EnvObj *g)
{
    static long last = -1;
    Value v;
    if (!env_lookup(g, "tutor_step", 10, &v)) return;
    if (v.kind == VAL_INT && v.as.i > 0 && v.as.i != last) {
        char p[4096]; tutor_path(p, sizeof p);
        FILE *f = fopen(p, "w");
        if (f) { fprintf(f, "%lld\n", (long long)v.as.i); fclose(f); last = (long)v.as.i; }
    }
    value_release(v);
}

static const char *match_command(const char *line, const char *word)
{
    while (*line == ' ' || *line == '\t') line++;
    size_t wl = strlen(word);
    if (strncmp(line, word, wl) != 0) return nullptr;
    const char *after = line + wl;
    if (*after != '\0' && *after != ' ' && *after != '\t') return nullptr;  /* e.g. 'format(' */
    while (*after == ' ' || *after == '\t') after++;
    return after;
}

/* ------------------------------------------------------------------ */
/* The logo mark (brand/): the c of the wordmark, cream with its orange
 * shadow, on the indigo tile. It is set
 * beside the wordmark when the terminal is colour and wide enough. Where
 * the terminal draws inline images it is the real PNG, smooth curves and
 * all; elsewhere half-block pixels. Both come from banner_mark.inc,
 * generated by tools/gen_banner_mark.py. */
#include "banner_mark.inc"
enum { BANNER_ROWS = 8, BANNER_WITH_MARK_MIN_COLS = 72 };   /* BANNER_MARK_COLS comes with the mark */

static const char *const BANNER_WORD[] = {
    " a88888b.                            ",
    "d8'   `88                            ",
    "88        .d8888b. d888888b dP    dP ",
    "88        88'  `88    .d8P' 88    88 ",
    "Y8.   .88 88.  .88  .Y8P    88.  .88 ",
    " Y88888P' `88888P' d888888P `8888P88 ",
    "                                 .88 ",
    "                             d8888P  ",
};

static int banner_cols(void)
{
#ifdef __EMSCRIPTEN__
    return cozy_term_cols();
#else
    struct winsize ws;
    return ioctl(fileno(stdout), TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 ? ws.ws_col : 80;
#endif
}

/* Which inline-image protocol, if any, this terminal draws. There is no
 * portable query that answers without a round trip, so: the terminals that
 * say who they are. COZY_BANNER_IMAGE=iterm|kitty|none overrides. */
enum { IMG_NONE, IMG_ITERM, IMG_KITTY };
static bool env_is(const char *name, const char *want)
{
    const char *v = getenv(name);
    return v && !strcmp(v, want);
}
static int banner_image_kind(void)
{
    const char *o = getenv("COZY_BANNER_IMAGE");
    if (o) return !strcmp(o, "iterm") ? IMG_ITERM : !strcmp(o, "kitty") ? IMG_KITTY : IMG_NONE;
#ifdef __EMSCRIPTEN__
    return IMG_ITERM;                               /* the page's xterm.js has the image addon */
#else
    if (getenv("TMUX") || getenv("STY")) return IMG_NONE;          /* multiplexers drop them */
    if (getenv("COZY_WORKBENCH")) return IMG_ITERM;                /* the same page, native */
    if (env_is("TERM_PROGRAM", "iTerm.app") || env_is("TERM_PROGRAM", "WezTerm") ||
        env_is("LC_TERMINAL", "iTerm2")) return IMG_ITERM;
    if (env_is("TERM", "xterm-kitty") || getenv("KITTY_WINDOW_ID") ||
        env_is("TERM_PROGRAM", "ghostty") || env_is("TERM", "xterm-ghostty")) return IMG_KITTY;
    return IMG_NONE;
#endif
}

/* Draw the PNG at the cursor, BANNER_ROWS tall, and leave the cursor where
 * it was: the wordmark is then written beside it row by row. Room is made
 * first (one row spare: iTerm-style terminals step below the image), so
 * nothing scrolls between saving the cursor and restoring it. */
static void banner_image(int kind)
{
    printf("%.*s\033[%dA\0337  ", BANNER_ROWS + 1, "\n\n\n\n\n\n\n\n\n\n\n\n", BANNER_ROWS + 1);
    if (kind == IMG_ITERM) {
        printf("\033]1337;File=inline=1;size=%d;width=%d;height=%d;preserveAspectRatio=1:%s\a",
               (int)BANNER_MARK_PNG_BYTES, BANNER_MARK_COLS, BANNER_ROWS, BANNER_MARK_PNG);
    } else {                                        /* kitty: <= 4096-byte chunks, no replies */
        size_t n = strlen(BANNER_MARK_PNG);
        for (size_t at = 0; at < n; at += 4096) {
            bool more = at + 4096 < n;
            if (at == 0) printf("\033_Gf=100,a=T,r=%d,C=1,q=2,m=%d;", BANNER_ROWS, more);
            else         printf("\033_Gm=%d;", more);
            fwrite(BANNER_MARK_PNG + at, 1, more ? 4096 : n - at, stdout);
            fputs("\033\\", stdout);
        }
    }
    fputs("\0338", stdout);
}

static void print_banner(bool color)
{
    /* Cozy in figlet's nancyj — the Cooper Black of ASCII fonts: fat,
     * round, warm, unmistakably 1970s. One word, simply (owner's call,
     * 0.0.21). In colour, and with room, the logo mark sits to its left. */
    static_assert(sizeof BANNER_MARK / sizeof *BANNER_MARK == BANNER_ROWS, "the mark is as tall as the banner");
    static_assert(sizeof BANNER_WORD / sizeof *BANNER_WORD == BANNER_ROWS, "the wordmark is as tall as the banner");
    if (color) {
        bool mark = banner_cols() >= BANNER_WITH_MARK_MIN_COLS;
        int img = mark ? banner_image_kind() : IMG_NONE;
        if (img) banner_image(img);
        for (size_t i = 0; i < BANNER_ROWS; i++) {
            if (img)       printf("\033[%dG", BANNER_MARK_COLS + 5);   /* beside the image */
            else if (mark) printf("  %s  ", BANNER_MARK[i]);
            else           fputs("  ", stdout);
            printf("\033[38;2;255;176;96m%s\033[0m\n", BANNER_WORD[i]);
        }
        printf("\n  %*s\033[38;2;120;132;150ma heavier numerical language, warmly held\033[0m\n",
               mark ? BANNER_MARK_COLS + 2 : 0, "");
        char now[32]; time_t t = time(NULL);
        strftime(now, sizeof now, "%Y-%m-%d %H:%M:%S", localtime(&t));
        printf("  \033[38;2;120;132;150mv%s · %s backend · built %s · session %s\033[0m\n",
               COZY_VERSION, cozy_linalg()->name, COZY_BUILT, now);
    } else {
        fputs("   a88888b.                            \n", stdout);
        fputs("  d8'   `88                            \n", stdout);
        fputs("  88        .d8888b. d888888b dP    dP \n", stdout);
        fputs("  88        88'  `88    .d8P' 88    88 \n", stdout);
        fputs("  Y8.   .88 88.  .88  .Y8P    88.  .88 \n", stdout);
        fputs("   Y88888P' `88888P' d888888P `8888P88 \n", stdout);
        fputs("                                   .88 \n", stdout);
        fputs("                               d8888P  \n", stdout);
        fputs("\n  a heavier numerical language, warmly held\n", stdout);
        char now[32]; time_t t = time(NULL);
        strftime(now, sizeof now, "%Y-%m-%d %H:%M:%S", localtime(&t));
        printf("  v%s · %s backend · built %s · session %s\n",
               COZY_VERSION, cozy_linalg()->name, COZY_BUILT, now);
    }
}

/* ------------------------------------------------------------------ */
/* ---- markdown -> ANSI: a renderer for Cozy's own docs ------------- */
/* Handles the subset our documents use: #/##/### headers, ``` fences,
 * `inline code`, **bold**, bullets, --- rules, tables (passed through).
 * Colors only when writing to a terminal-bound pager. */
static void md_span(FILE *o, const char *p, bool color)
{
    while (*p) {
        if (p[0] == '\\' && p[1] == '|') {   /* markdown table escape: \| is a literal pipe */
            fputc('|', o);
            p += 2; continue;
        }
        if (*p == '[') {                       /* [text](url) -> text */
            const char *rb = strchr(p + 1, ']');
            if (rb && rb[1] == '(') {
                const char *cp = strchr(rb + 2, ')');
                if (cp) {
                    fwrite(p + 1, 1, (size_t)(rb - p - 1), o);
                    p = cp + 1; continue;
                }
            }
        }
        if (*p == '`') {
            const char *e = strchr(p + 1, '`');
            if (e) {
                if (color) fputs("\033[36m", o);
                for (const char *q = p + 1; q < e; q++) {   /* \| stays a pipe here too */
                    if (q[0] == '\\' && q + 1 < e && q[1] == '|') { fputc('|', o); q++; }
                    else fputc(*q, o);
                }
                if (color) fputs("\033[0m", o);
                p = e + 1; continue;
            }
        }
        if (p[0] == '*' && p[1] == '*') {
            const char *e = strstr(p + 2, "**");
            if (e) {
                if (color) fputs("\033[1m", o);
                fwrite(p + 2, 1, (size_t)(e - p - 2), o);
                if (color) fputs("\033[0m", o);
                p = e + 2; continue;
            }
        }
        fputc(*p++, o);
    }
}

static void md_render(FILE *in, FILE *o, bool color)
{
    char *line = nullptr; size_t cap = 0; ssize_t got;
    bool in_code = false;
    while ((got = getline(&line, &cap, in)) != -1) {
        if (got && line[got - 1] == '\n') line[got - 1] = '\0';
        if (strncmp(line, "```", 3) == 0) {
            in_code = !in_code;
            continue;                               /* drop the fence itself */
        }
        if (in_code) {
            if (color) fputs("    \033[32m", o); else fputs("    ", o);
            fputs(line, o);
            if (color) fputs("\033[0m", o);
            fputc('\n', o);
            continue;
        }
        if (line[0] == '#') {
            int n = 0; while (line[n] == '#') n++;
            const char *t = line + n; while (*t == ' ') t++;
            if (color) fputs(n == 1 ? "\033[1;34m" : "\033[1;36m", o);
            if (n >= 3) fputs("  ", o);
            fputs(t, o);
            if (color) fputs("\033[0m", o);
            fputc('\n', o);
            continue;
        }
        if (strncmp(line, "---", 3) == 0 && line[3] == '\0') {
            if (color) fputs("\033[2m", o);
            for (int i = 0; i < 64; i++) fputs("\u2500", o);
            if (color) fputs("\033[0m", o);
            fputc('\n', o);
            continue;
        }
        if (line[0] == '-' && line[1] == ' ') {
            fputs(color ? "  \033[33m\u2022\033[0m " : "  \u2022 ", o);
            md_span(o, line + 2, color);
            fputc('\n', o);
            continue;
        }
        if (line[0] == '|' && color) fputs("\033[2m", o);   /* tables: pass, dimmed pipes stay readable */
        md_span(o, line, color && line[0] != '|');
        if (line[0] == '|' && color) fputs("\033[0m", o);
        fputc('\n', o);
    }
    free(line);
}

/* evaluate code the REPL writes for itself (the tutor's calls): no echo,
 * no history, diagnostics as usual */
static void repl_eval_quiet(Interp *I, EnvObj *globals, Keep *keep, const char *code)
{
    char *src = strdup(code);
    Arena *a = arena_new();
    Parser p;
    parser_init(&p, src, a);
    AstNode *prog = parser_parse(&p);
    if (p.had_error) {
        print_diag(src, p.err_tok.line, p.err_tok.col, p.err_msg);
        arena_free(a); free(src);
        return;
    }
    Value r = vm_eval_program(I, prog, globals, /*echo=*/false);
    if (I->had_error) print_diag(src, I->cur_line, I->cur_col, I->err);
    value_release(r);
    if (I->line_borrows_src) keep_push(keep, a, src);
    else { arena_free(a); free(src); }
}

int repl_run(void)
{
    Interp I;
    interp_init(&I);
    EnvObj *globals = globals_new();
    I.globals = globals;                         /* from the start: a host may ask about a name before the first entry */
    Keep keep = {0};
    value_set_multiline(true);                   /* aligned matrices in the interactive shell */

    char histpath[4096];
    const char *home = getenv("HOME");
    if (home) snprintf(histpath, sizeof histpath, "%s/.cozy_history", home);
    else      snprintf(histpath, sizeof histpath, ".cozy_history");

    le_init(histpath, globals);
    extern char *(*cozy_input_hook)(const char *);
    extern bool (*cozy_pause_hook)(const char *);
    if (getenv("COZY_WORKBENCH") && !repl_prompt_hook) repl_prompt_hook = repl_osc_notice;   /* serve.c's pty */
    if (le_interactive()) {                     /* input() and pause() edit like the prompt */
        cozy_input_hook = le_readline_nohist;
        cozy_pause_hook = le_pause;
    }
    if (le_interactive()) {
        print_banner(out_is_tty() && !getenv("NO_COLOR"));
        fputs("  new here? type  tutor  \u00b7  help  lists everything  \u00b7  Ctrl-D to exit  \u00b7  Ctrl-C cancels  \u00b7  Ctrl-R searches history\n\n", stdout);
    }

    /* Under a host the REPL is one thread among several, and a handler that
     * jumps would jump in whichever thread the signal reached: the host's
     * Break sets cozy_break (eval.h), which loops and calls look at. */
    if (!le_hosted()) {
        struct sigaction sa; memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_sigint;
        sigaction(SIGINT, &sa, nullptr);
    }

    static char  *acc;
    static size_t acclen;
    static bool   cont;
    acc = nullptr; acclen = 0; cont = false;

    for (;;) {
        if (sigsetjmp(g_sigint_jmp, 1)) {       /* landed here on Ctrl-C during evaluation */
            fputc('\n', stdout);
            free(acc); acc = nullptr; acclen = 0; cont = false;
        }

        if (!cont && repl_prompt_hook) repl_prompt_hook(&I);
        bool cancelled = false;
        char *line = le_readline(cont ? "     ...> " : "cozy> ", &cancelled);
        if (line && cancelled) {                /* Ctrl-C at the prompt: abandon the entry */
            free(line);
            free(acc); acc = nullptr; acclen = 0; cont = false;
            continue;
        }
        if (!line) {                            /* EOF / Ctrl-D */
            if (cont) {                         /* cancel partial entry, back to prompt */
                fputc('\n', stdout);
                free(acc); acc = nullptr; acclen = 0; cont = false;
                continue;
            }
            fputc('\n', stdout);
            break;
        }

        if (!cont) {                            /* '!cmd' / 'more' / 'format' commands */
            const char *q = line;
            while (*q == ' ' || *q == '\t') q++;
            const char *arg;
            if (*q == '!') {
                q++;
#ifdef __EMSCRIPTEN__
                fputs("!: there is no shell in the browser (ls, cd and pwd are builtins)\n", stderr);
#else
                if (*q) { fflush(stdout); fflush(stderr); int rc = system(q); (void)rc; }
                else fputs("usage: !<shell command>\n", stderr);
#endif
                le_history_add(line);
                free(line);
                continue;
            }
            if ((arg = match_command(q, "tutor"))) {
                /* tutor | tutor N (lesson N) | tutor restart | tutor off */
                char code[256];
                bool ok = true;
                if (!strcmp(arg, "off") || !strcmp(arg, "quit") || !strcmp(arg, "stop")) {
                    if (tutor_active(globals)) snprintf(code, sizeof code, "tutor_stop()");
                    else { fputs("tutor: not running (type tutor to start)\n", stdout); ok = false; }
                } else if (!strcmp(arg, "restart")) snprintf(code, sizeof code, "load(\"tutor\"); tutor_start(1)");
                else if (*arg == '\0') snprintf(code, sizeof code, "load(\"tutor\"); tutor_start(%ld)", tutor_saved() > 0 ? tutor_saved() : 1L);
                else if (strspn(arg, "0123456789") == strlen(arg) && strlen(arg) < 6) snprintf(code, sizeof code, "load(\"tutor\"); tutor_lesson(%s, %ld)", arg, tutor_saved());
                else { fputs("usage: tutor | tutor <lesson number> | tutor restart | tutor off\n", stderr); ok = false; }
                le_history_add(line);
                free(line);
                if (ok) { repl_eval_quiet(&I, globals, &keep, code); tutor_save(globals); }
                continue;
            }
            if (tutor_active(globals)) {
                /* the tutor's own words, only while it runs */
                static const char *words[] = { "hint", "skip", "back", "again", "lessons" };
                for (size_t w = 0; w < sizeof words / sizeof *words; w++) {
                    size_t wl = strlen(words[w]);
                    const char *e = q + wl;
                    while (*e == ' ' || *e == '\t') e++;
                    if (!strncmp(q, words[w], wl) && *e == '\0') {
                        char code[64];
                        snprintf(code, sizeof code, "tutor_cmd(\"%s\")", words[w]);
                        free(line);
                        repl_eval_quiet(&I, globals, &keep, code);
                        tutor_save(globals);
                        line = nullptr;
                        break;
                    }
                }
                if (!line) continue;
            }
            if ((arg = match_command(q, "more"))) {
                if (!strcmp(arg, "on") || !strcmp(arg, "1"))       g_more = true;
                else if (!strcmp(arg, "off") || !strcmp(arg, "0")) g_more = false;
                else if (*arg == '\0') printf("more is %s\n", g_more ? "on" : "off");
                else fputs("usage: more on | off\n", stderr);
                le_history_add(line);
                free(line);
                continue;
            }
            /* edit [file] — under a host with an editor of its own (cozy-qt), open
             * the file there; with no file, bring the editor forward as it
             * stands. At a terminal `edit` is no command:
             * the line is evaluated as it always was. */
            if (le_hosted() && (arg = match_command(q, "edit")) && *arg != '=') {
                while (*arg == ' ') arg++;
                char what[4300] = "edit";
                if (*arg) {
                    size_t al = strlen(arg);
                    while (al && (arg[al - 1] == ' ' || arg[al - 1] == ';')) al--;
                    if (al >= 2 && arg[0] == '"' && arg[al - 1] == '"') { arg++; al -= 2; }   /* edit "my file.cz" */
                    char cwd[2048];
                    if (arg[0] == '/' || !getcwd(cwd, sizeof cwd)) snprintf(what, sizeof what, "edit %.*s", (int)al, arg);
                    else snprintf(what, sizeof what, "edit %s/%.*s", cwd, (int)al, arg);
                }
                host_page(what, "", 0);
                le_history_add(line);
                free(line);
                continue;
            }
            if ((arg = match_command(q, "manual"))) {
                /* manual [packages|changelog|lessons|design|readme] — render
                 * the document as ANSI-formatted text and page it. Files are
                 * found in the cwd, /usr/local/share/cozy, or beside the
                 * binary (../share/cozy after make install); set
                 * COZY_MANUAL to override the main manual's path. */
                const char *file = nullptr;
                while (*arg == ' ') arg++;
                FILE *mf = repl_doc_open(arg, &file);
                if (!file) {
                    fputs("manual: unknown document; try one of: manual, manual book, manual packages, "
                          "manual changelog, manual lessons, manual design, manual readme\n", stderr);
                    goto manual_done;
                }
                if (!mf) {
                    fprintf(stderr, "manual: %s not found (run from the repo root, "
                            "make install, or set COZY_MANUAL for the main manual)\n", file);
                    goto manual_done;
                }
                if (le_hosted()) {                     /* the host has a reader of its own: it is told which */
                    fclose(mf);
                    char what[64];
                    snprintf(what, sizeof what, "doc %s", arg);
                    host_page(what, "", 0);
                    goto manual_done;
                }
                bool tty = out_is_tty();
                if (tty && pager_builtin_wanted()) {   /* no less: render, then the built-in pager */
                    char *mb = nullptr; size_t ms = 0;
                    FILE *mm = open_memstream(&mb, &ms);
                    if (mm) { md_render(mf, mm, true); fclose(mm); page_builtin(mb, ms); free(mb); }
                    fclose(mf);
                    goto manual_done;
                }
                if (tty) {
                    FILE *pp = open_pager();
                    if (pp) {
                        md_render(mf, pp, true);
                        pclose(pp);
                    } else {
                        md_render(mf, stdout, true);
                    }
                } else {
                    md_render(mf, stdout, false);      /* piped: formatted, no colors */
                }
                fclose(mf);
                manual_done: ;
                le_history_add(line);
                free(line);
                continue;
            }
            if ((arg = match_command(q, "lookfor")) && *arg && *arg != '=') {
                /* lookfor robust standard errors  ->  lookfor("robust standard errors") */
                size_t al = strlen(arg);
                char *call = malloc(2 * al + 16), *w = call;
                if (call) {
                    w += sprintf(w, "lookfor(\"");
                    for (const char *c = arg; *c; c++) { if (*c == '"' || *c == '\\') *w++ = '\\'; *w++ = *c; }
                    strcpy(w, "\")");
                    free(line); line = call; q = line;    /* (q pointed into the old line: the
                                                             tests below read it) */
                }
            }
            /* help norm.pdf  ->  help("norm.pdf");  who dist sorted  ->  who("dist", "sorted").
             * The words are names, not expressions: who and help with nothing
             * after them, or with a parenthesis, are the calls they always were. */
            for (int cw = 0; cw < 2; cw++) {
                const char *word = cw ? "who" : "help";
                if (!(arg = match_command(q, word))) continue;
                if (!(isalpha((unsigned char)*arg) || *arg == '_' || *arg == '"')) break;
                size_t al = strlen(arg);
                while (al && (arg[al - 1] == ' ' || arg[al - 1] == '\t' || arg[al - 1] == ';')) al--;
                char *call = malloc(2 * al + 32), *w = call;
                if (!call) break;
                w += sprintf(w, "%s(", word);
                const char *c = arg, *end = arg + al;
                bool firstarg = true;
                while (c < end) {
                    while (c < end && (*c == ' ' || *c == '\t' || *c == ',')) c++;
                    if (c >= end) break;
                    if (!firstarg) { *w++ = ','; *w++ = ' '; }
                    firstarg = false;
                    *w++ = '"';
                    bool quoted = *c == '"';
                    if (quoted) c++;
                    for (; c < end && (quoted ? *c != '"' : (*c != ' ' && *c != '\t' && *c != ',')); c++) {
                        if (*c == '"' || *c == '\\') *w++ = '\\';
                        *w++ = *c;
                    }
                    if (quoted && c < end) c++;
                    *w++ = '"';
                }
                strcpy(w, ")");
                free(line); line = call; q = line;        /* (q pointed into the old line) */
                break;
            }
            if ((arg = match_command(q, "pretty"))) {
                if (!strcmp(arg, "on") || !strcmp(arg, "1"))       value_set_multiline(true);
                else if (!strcmp(arg, "off") || !strcmp(arg, "0")) value_set_multiline(false);
                else if (*arg == '\0') printf("pretty is %s\n", value_multiline() ? "on" : "off");
                else fputs("usage: pretty on | off\n", stderr);
                le_history_add(line);
                free(line);
                continue;
            }
            if ((arg = match_command(q, "format"))) {
                if (*arg == '\0') printf("format: %s\n", value_format_desc());
                else if (!value_format_by_name(arg))
                    fprintf(stderr, "format: unknown mode '%s' (try short, long, short e, long e, default)\n", arg);
                le_history_add(line);
                free(line);
                continue;
            }
        }

        acc = append_line(acc, &acclen, line);
        free(line);

        if (is_blank(acc)) {
            /* the demo's stepping gesture: when a section is mid-tour
             * (globals hold demo_cursec > 0), a bare Enter advances one
             * problem — the same mapping the workbench page applies, so
             * "[ Enter for the next problem ]" is true on both surfaces */
            Value dcv;
            bool stepping = env_lookup(I.globals, "demo_cursec", 11, &dcv) &&
                            dcv.kind == VAL_INT && dcv.as.i > 0;
            if (stepping) {
                value_release(dcv);
                free(acc);
                acc = strdup("next"); acclen = 4;
            } else if (tutor_active(globals)) {      /* the tutor: Enter turns a page */
                free(acc); acc = nullptr; acclen = 0; cont = false;
                repl_eval_quiet(&I, globals, &keep, "tutor_cmd(\"enter\")");
                tutor_save(globals);
                continue;
            } else { free(acc); acc = nullptr; acclen = 0; cont = false; continue; }
        }

        bool synthetic = acc && strcmp(acc, "next") == 0 && acclen == 4;   /* the demo step, not typed */
        Arena *a = arena_new();
        Parser p;
        parser_init(&p, acc, a);
        AstNode *prog = parser_parse(&p);

        if (p.had_error) {
            if (p.err_tok.kind == TOK_EOF) {    /* unterminated -> read another line */
                arena_free(a);
                cont = true;
                continue;
            }
            print_diag(acc, p.err_tok.line, p.err_tok.col, p.err_msg);
            arena_free(a);
            le_history_add(acc);
            free(acc); acc = nullptr; acclen = 0; cont = false;
            continue;
        }

        if (!synthetic) le_history_add(acc);
        char  *cap = nullptr; size_t capsz = 0; FILE *ms = nullptr;
        bool   paging = g_more && (out_is_tty() || le_hosted());
        if (paging) {
            ms = open_memstream(&cap, &capsz);
            if (ms) value_set_out(ms); else paging = false;
        }

        Value r = vm_eval_program(&I, prog, globals, /*echo=*/true);
        if (I.had_error && strncmp(I.err, "interrupted", 11) == 0 && (I.err[11] == '\0' || I.err[11] == '\n'))
            fputc('\n', stdout);                /* Ctrl-C at input()/pause(), or in the browser:
                                                    the same newline SIGINT gives natively */
        else if (I.had_error)
            print_diag(acc, I.cur_line, I.cur_col, I.err);
        /* the tutor sees the entry: its text, its value, its error */
        bool tutor_after = !synthetic && tutor_active(globals);
        if (tutor_after) {
            Value vs = val_string(acc, (uint32_t)strlen(acc));
            Value ve = val_string(I.had_error ? I.err : "", I.had_error ? (uint32_t)strlen(I.err) : 0);
            env_define(globals, "tutor_src", 9, vs);
            env_define(globals, "tutor_val", 9, r);
            env_define(globals, "tutor_err", 9, ve);
            value_release(vs); value_release(ve);
        }
        value_release(r);

        if (paging) {
            value_set_out(nullptr);
            fclose(ms);
            page_output(cap, capsz);
            free(cap);
        }

        if (I.line_borrows_src)                  /* entry 11: retain only borrowers */
            keep_push(&keep, a, acc);
        else { arena_free(a); free(acc); }
        acc = nullptr; acclen = 0; cont = false;
        if (tutor_after) {
            fflush(stdout); fflush(stderr);
            repl_eval_quiet(&I, globals, &keep, "tutor_after()");
            tutor_save(globals);
        }
    }

    /* the history file is kept current after each line (isocline) */
    free(acc);                                   /* any unfinished entry */
    env_clear(globals);                          /* break global closure/env cycles */
    env_release(globals);
    vm_pool_drain();
    vm_session_end();                            /* free retained chunks before arenas */
    keep_free_all(&keep);                        /* closures are gone; safe to free arenas/srcs */
    return 0;
}
