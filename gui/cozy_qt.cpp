/* gui/cozy_qt.cpp — cozy-qt, the REPL in a window (0.2.11, design entry 55;
 * `cozy --cute`). The one C++ file in the tree, and the shell of tea-qt
 * (github.com/micomrkaic/tea, gui/tea_qt.cpp) with one thing changed: tea-qt
 * hands each line to its core and is its own REPL; this window hands each
 * line to Cozy's REPL, which runs whole (repl_run) on a thread here and asks
 * the window for its lines where it would ask the line editor (lineedit.h,
 * LeHost). So what a line means is decided in one place for the terminal,
 * the browser and this window.
 *
 *   - Console: the prompt lives at the tail of the document; what the REPL
 *     prints goes in above it. Keys as at a terminal (Ctrl-A/E/K/U/W/Y,
 *     Ctrl-P/N, Ctrl-R, Tab, Ctrl-D on an empty line, Ctrl-C).
 *   - Workspace: `who`, as a list, after every prompt.
 *   - Data: any array, table, record or sparse matrix as a grid, read out of
 *     the interpreter's memory a cell at a time while the REPL waits.
 *   - Plots: each SVG the session writes.
 *   - History: the entries the REPL kept.
 *   - Docs (0.2.12): the books `manual` reads, help on a name, and whatever
 *     `more on` would hand a pager, in a reader with less's keys.
 *   - Packages (0.2.13): packeur's list. A box ticked types load(...) at
 *     the prompt; the session says at the next prompt what is loaded.
 *
 *   - Editor (0.2.15): buffers in tabs. Every key is looked up in a key map
 *     (Notepad++'s or MicroEMACS's, and a file of changes); Run types
 *     run("file") at the prompt.
 *
 * THE LOOK (0.2.14). Five themes: the system's, a light and a dark one, and
 * two in the logo's colours and faces (Cozy, Cozy dusk); a window nobody has
 * set up starts as Cozy. The Manual's cover is the splash screen and About.
 *
 * THREADS. The REPL's thread owns the interpreter. It holds Bridge::idle
 * whenever it is not waiting for a line; the window reads the interpreter
 * (workspace, cells, completion) only when it has taken that lock, which it
 * can do only while the REPL waits. Output comes through one pipe that both
 * stdout and stderr are pointed at, read by a third thread; the REPL's wish
 * for a line travels down the same pipe as a byte (ETX), so the prompt is
 * drawn after everything printed before it, by construction.
 *
 * --test FILE: drive the window from a file, offscreen: each line is typed
 * at the next prompt, and lines that start with #! are checks of the panes
 * (tests/run_gui.py; `make test` runs it where Qt is installed). */
#include <QtWidgets>
#include <QtSvg/QSvgRenderer>
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <fcntl.h>
#include <unistd.h>
#include "cozy_gui.h"

/* the real stderr, kept before fd 2 is pointed at the pipe: the test verdict */
static int g_real_err = 2;

#ifdef Q_OS_MACOS
static const Qt::KeyboardModifier EDIT_MOD = Qt::MetaModifier;   /* the physical Control key */
#else
static const Qt::KeyboardModifier EDIT_MOD = Qt::ControlModifier;
#endif
static const Qt::KeyboardModifiers CHORD_MASK = Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier;

enum { THEME_SYSTEM = 0, THEME_LIGHT, THEME_DARK, THEME_COZY, THEME_DUSK, THEME_COUNT };
static const char *const THEME_KEY[THEME_COUNT]  = { "system", "light", "dark", "cozy", "cozy-dusk" };     /* as the settings keep it */
static const char *const THEME_NAME[THEME_COUNT] = { "System", "Light", "Dark", "Cozy", "Cozy dusk" };
static QString  g_sysStyle;
static QPalette g_sysPalette;
static QFont    g_sysFont;
static bool     g_brandFonts = false;    /* Caprasimo and Poppins were found and loaded */

/* the logo's colours (tools/gen_logo.py: sampled from the painting) */
static const QColor COZY_INDIGO(0x2b, 0x2a, 0x4a), COZY_CREAM(0xf3, 0xe6, 0xd3), COZY_EMBER(0xf4, 0xa6, 0x3a),
                    COZY_ORANGE(0xd9, 0x55, 0x2a), COZY_TERRA(0x9b, 0x4f, 0x36);

static QPalette paletteFrom(const QColor &win, const QColor &base, const QColor &alt, const QColor &text,
                            const QColor &btn, const QColor &hi, const QColor &hiText, const QColor &dis,
                            const QColor &link, const QColor &tip, const QColor &light, const QColor &mid,
                            const QColor &dark)
{
    QPalette p;
    p.setColor(QPalette::Window, win);            p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);             p.setColor(QPalette::AlternateBase, alt);
    p.setColor(QPalette::Text, text);             p.setColor(QPalette::Button, btn);
    p.setColor(QPalette::ButtonText, text);       p.setColor(QPalette::BrightText, hiText);
    p.setColor(QPalette::Highlight, hi);          p.setColor(QPalette::HighlightedText, hiText);
    p.setColor(QPalette::PlaceholderText, dis);   p.setColor(QPalette::Link, link);
    p.setColor(QPalette::LinkVisited, link);      p.setColor(QPalette::ToolTipBase, tip);
    p.setColor(QPalette::ToolTipText, text);      p.setColor(QPalette::Light, light);
    p.setColor(QPalette::Midlight, light);        p.setColor(QPalette::Mid, mid);
    p.setColor(QPalette::Dark, dark);             p.setColor(QPalette::Shadow, QColor(0, 0, 0));
    for (QPalette::ColorRole r : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::HighlightedText })
        p.setColor(QPalette::Disabled, r, dis);
    p.setColor(QPalette::Disabled, QPalette::Highlight, mid);
    return p;
}
static QPalette lightPalette()
{
    return paletteFrom(QColor(240, 240, 240), QColor(255, 255, 255), QColor(246, 246, 246), QColor(20, 20, 20),
                       QColor(240, 240, 240), QColor(38, 110, 190), QColor(255, 255, 255), QColor(150, 150, 150),
                       QColor(20, 90, 200), QColor(255, 255, 225), QColor(255, 255, 255), QColor(190, 190, 190),
                       QColor(150, 150, 150));
}
static QPalette darkPalette()
{
    return paletteFrom(QColor(40, 40, 42), QColor(28, 28, 30), QColor(46, 46, 49), QColor(222, 222, 222),
                       QColor(54, 54, 58), QColor(42, 92, 150), QColor(255, 255, 255), QColor(125, 125, 125),
                       QColor(100, 165, 235), QColor(62, 62, 66), QColor(74, 74, 78), QColor(60, 60, 64),
                       QColor(22, 22, 24));
}

/* Cozy: the logo's page. Plaster for the ground, the dusk window's indigo
 * for ink, the sectional's orange for whatever is chosen. */
static QPalette cozyPalette()
{
    return paletteFrom(QColor(0xef, 0xe1, 0xcb), QColor(0xfb, 0xf4, 0xe8), COZY_CREAM, COZY_INDIGO,
                       QColor(0xea, 0xd9, 0xc0), COZY_ORANGE, QColor(0xff, 0xf7, 0xea), QColor(0x9c, 0x8f, 0x84),
                       COZY_TERRA, QColor(0xfb, 0xf4, 0xe8), QColor(0xff, 0xfa, 0xf0), QColor(0xd8, 0xc6, 0xab),
                       QColor(0xb3, 0x9d, 0x80));
}
/* Cozy dusk: the same room after sunset. Indigo ground, cream ink, the hearth's ember. */
static QPalette duskPalette()
{
    return paletteFrom(QColor(0x23, 0x22, 0x40), COZY_INDIGO, QColor(0x34, 0x33, 0x5a), COZY_CREAM,
                       QColor(0x3a, 0x39, 0x64), COZY_EMBER, COZY_INDIGO, QColor(0x8d, 0x89, 0xad),
                       COZY_EMBER, QColor(0x3a, 0x39, 0x64), QColor(0x4a, 0x49, 0x80), QColor(0x45, 0x44, 0x72),
                       QColor(0x17, 0x16, 0x2c));
}
/* What a palette cannot say: the panes' titles in the logo's face, soft corners. */
static QString cozySheet(bool dusk)
{
    const QPalette p = dusk ? duskPalette() : cozyPalette();
    const QString accent = (dusk ? COZY_EMBER : COZY_ORANGE).name(), warm = (dusk ? COZY_ORANGE : COZY_EMBER).name();
    return QStringLiteral(
        "QDockWidget { font-family: \"Caprasimo\"; font-size: 12pt; color: %1; }"
        "QDockWidget::title { background: %2; padding: 5px 9px; border-bottom: 2px solid %3; }"
        "QToolBar { border: none; border-bottom: 1px solid %4; padding: 3px; spacing: 5px; }"
        "QToolButton, QPushButton { border: 1px solid %4; border-radius: 10px; padding: 3px 11px; background: %5; }"
        "QToolButton:hover, QPushButton:hover { background: %3; color: %6; }"
        "QToolButton:disabled, QPushButton:disabled { color: %7; }"
        "QToolButton::menu-indicator { image: none; }"
        "QLineEdit { border: 1px solid %4; border-radius: 9px; padding: 2px 8px; background: %8; }"
        "QTabBar::tab { padding: 5px 13px; border: none; border-bottom: 3px solid transparent; }"
        "QTabBar::tab:selected { border-bottom: 3px solid %1; }"
        "QHeaderView::section { background: %2; border: none; border-bottom: 1px solid %4; padding: 3px 6px; }"
        "QMenuBar::item:selected, QMenu::item:selected { background: %1; color: %9; }"
        "QStatusBar { border-top: 1px solid %4; }")
        .arg(accent, p.color(QPalette::AlternateBase).name(), warm, p.color(QPalette::Mid).name(), p.color(QPalette::Button).name(),
             COZY_INDIGO.name(), p.color(QPalette::PlaceholderText).name(), p.color(QPalette::Base).name(), p.color(QPalette::HighlightedText).name());
}

/* A list's first two columns as wide as their widest cell or their heading,
 * whichever is wider, and the last column given what is left. What is left
 * may be little, and a stretched last column that cannot have the width it
 * had before it was stretched (100 pixels, Qt's default) takes that width
 * anyway: the list then grows a scroll bar to show two pixels more. So the
 * width it "had" is made its least, and it takes the room there is, its
 * text cut with an ellipsis. */
static void fitColumns(QTreeWidget *list)
{
    QHeaderView *h = list->header();
    h->ensurePolished();
    list->resizeColumnToContents(0);
    list->resizeColumnToContents(1);
    h->setStretchLastSection(false);
    h->resizeSection(h->count() - 1, h->minimumSectionSize());
    h->setStretchLastSection(true);
}

/* ---- the brand's files, wherever this build keeps them ---- */
static QString brandFile(const QString &name)
{
    const QString app = QCoreApplication::applicationDirPath();
    for (const char *d : { "/brand/", "/docs/brand/", "/../share/cozy/docs/brand/" }) {
        const QString p = app + QString::fromUtf8(d) + name;
        if (QFileInfo::exists(p)) return p;
    }
    return QString();
}
/* Caprasimo (the wordmark's face) and Poppins (the tagline's): beside the
 * binary in a build tree, in ../share/cozy/fonts installed. True: all there. */
static bool loadBrandFonts()
{
    const QString app = QCoreApplication::applicationDirPath();
    for (const char *d : { "/brand/fonts/", "/../share/cozy/fonts/" }) {
        int n = 0;
        for (const char *f : { "Caprasimo-Regular.ttf", "Poppins-Regular.ttf", "Poppins-Light.ttf" })
            if (QFontDatabase::addApplicationFont(app + QString::fromUtf8(d) + QString::fromUtf8(f)) >= 0) n++;
        if (n == 3) return true;
    }
    return false;
}
/* The Manual's cover as a picture: the wordmark on its cream, the version,
 * where the project lives. The splash screen and About show it. */
static QPixmap coverPixmap(qreal dpr, bool *logoFound = nullptr)
{
    const int W = 640, H = 420;
    QPixmap pm(QSize(W, H) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(COZY_CREAM);
    QPainter p(&pm);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
    const QImage logo(brandFile(QStringLiteral("cozy-logo.png")));
    if (logoFound) *logoFound = !logo.isNull();
    if (!logo.isNull()) {
        const QSize ls = logo.size().scaled(620, 290, Qt::KeepAspectRatio);
        p.drawImage(QRectF((W - ls.width()) / 2.0, 14, ls.width(), ls.height()), logo);
    } else {                                     /* no picture here: the word, in its face if that was found */
        QFont f(QStringLiteral("Caprasimo"));
        f.setPixelSize(150);
        p.setFont(f);
        p.setPen(COZY_ORANGE);
        p.drawText(QRect(0, 40, W, 220), Qt::AlignCenter, QStringLiteral("cozy"));
    }
    p.setPen(QPen(COZY_EMBER, 2));
    p.drawLine(QPointF(W / 2.0 - 70, 316), QPointF(W / 2.0 + 70, 316));
    QFont v(QStringLiteral("Poppins"));
    v.setPixelSize(20);
    p.setFont(v);
    p.setPen(COZY_INDIGO);
    p.drawText(QRect(0, 328, W, 32), Qt::AlignCenter, QStringLiteral("Version %1").arg(QString::fromUtf8(cozy_gui_version())));
    QFont u(QStringLiteral("Poppins"));
    u.setWeight(QFont::Light);
    u.setPixelSize(13);
    p.setFont(u);
    p.setPen(COZY_TERRA);
    p.drawText(QRect(0, 372, W, 24), Qt::AlignCenter, QStringLiteral("https://github.com/micomrkaic/cozy"));
    return pm;
}

/* ================= the bridge: what the REPL's thread and the window share == */

class Bridge : public QObject {
    Q_OBJECT
public:
    /* (the standard library's locks, not Qt's: the thread sanitizer follows them) */
    std::mutex idle;             /* held by the REPL's thread except while it waits for a line */
    /* The window takes it only by trying, and never waits: if it is not
     * free the REPL is not waiting (it runs, or it has gone), and there is
     * nothing the window may read. The REPL lets it go BEFORE it says that
     * it wants a line, so a window that has just heard so finds it free. */
    bool tryIdle() { return idle.try_lock(); }

    std::mutex q;                /* guards everything below */
    std::condition_variable cv;
    int     ask = COZY_ASK_PROMPT;    /* what the REPL is waiting for */
    QString prompt;
    bool    have = false, eof = false, cancel = false;
    QByteArray line;
    bool    quitting = false;    /* the window is closing: every read is the end of input */
    bool    breakAsked = false;  /* Break came after a line was handed over and before the REPL took it */
    /* How the session ended, read when EOT comes down the pipe: the REPL
     * returned (its exit code), or exit() was called (the code it was given). */
    std::atomic<int>  endCode{0};
    std::atomic<bool> endByExit{false};

    /* the window's answer to the REPL's question */
    void answer(const QByteArray &l, bool isEof, bool isCancel)
    {
        { std::lock_guard<std::mutex> lk(q); line = l; eof = isEof; cancel = isCancel; have = true; }
        cv.notify_all();
    }
    /* Break while the REPL is not waiting. Under the lock the REPL takes its
     * line under: either it has the line (it is running: raise the flag) or
     * it has not yet (raise the flag as it takes the line, after the stale
     * one is withdrawn). Without the lock, a Break in that moment would be
     * withdrawn with the stale one, or a stale one would stop this line. */
    void breakRunning()
    {
        std::lock_guard<std::mutex> lk(q);
        if (have) breakAsked = true;
        else cozy_gui_break();
    }
    void closeDown()
    {
        { std::lock_guard<std::mutex> lk(q); quitting = true; }
        cv.notify_all();
    }
signals:
    void historyAdded(const QString &entry);
    void plotWritten(const QString &path);
    void packagesAsked();        /* packeur was called */
};

/* The session is over. Said down the pipe (EOT), like the wish for a line,
 * so that the window hears it after the last thing printed and not before. */
static void sayEnded(Bridge *b, int code, bool byExit)
{
    fflush(stdout); fflush(stderr);
    b->endCode = code;
    b->endByExit = byExit;
    const char eot = 4;
    (void)!write(1, &eot, 1);
}

/* ---- the REPL's thread ---- */

static char *cb_read(void *ud, CozyAsk ask, const char *prompt, bool *cancelled)
{
    auto *b = static_cast<Bridge *>(ud);
    {
        std::lock_guard<std::mutex> lk(b->q);
        b->ask = ask;
        b->prompt = QString::fromUtf8(prompt);
        b->have = false;
    }
    b->idle.unlock();            /* first: whoever hears the next line may read at once */
    const char etx = 3;          /* down the pipe, behind everything printed so far */
    (void)!write(1, &etx, 1);
    QByteArray line;
    bool eof = false, cancel = false;
    {
        std::unique_lock<std::mutex> lk(b->q);
        while (!b->have && !b->quitting) b->cv.wait(lk);
        if (b->have) { line = b->line; eof = b->eof; cancel = b->cancel; }
        else eof = true;
        b->have = false;
        cozy_gui_break_clear();                  /* a Break nothing saw is not for this line */
        if (b->breakAsked) { b->breakAsked = false; cozy_gui_break(); }   /* one that is */
    }
    b->idle.lock();
    if (cancel) { *cancelled = true; return nullptr; }
    if (eof) return nullptr;
    return strdup(line.constData());
}
static void cb_history(void *ud, const char *entry) { emit static_cast<Bridge *>(ud)->historyAdded(QString::fromUtf8(entry)); }
static void cb_plot(void *ud, const char *path)     { emit static_cast<Bridge *>(ud)->plotWritten(QString::fromUtf8(path)); }
static void cb_packages(void *ud) { emit static_cast<Bridge *>(ud)->packagesAsked(); }
static void cb_quit(void *ud, int code)
{
    sayEnded(static_cast<Bridge *>(ud), code, true);
    for (;;) pause();            /* the window ends the program; this thread has nothing left to do */
}

class ReplThread : public QThread {
    Q_OBJECT
public:
    explicit ReplThread(Bridge *b) : m_b(b) { setStackSize(32u * 1024 * 1024); }   /* recursion needs the main thread's 8 MB at least */
protected:
    void run() override
    {
        m_b->idle.lock();
        CozyGuiHost h;
        h.read = cb_read; h.history_add = cb_history; h.plot = cb_plot; h.quit = cb_quit; h.packages = cb_packages; h.ud = m_b;
        int rc = cozy_gui_run(&h);
        /* The lock is NOT let go: the interpreter is torn down, and the
         * window must never again find it free to read. (It was let go here
         * at first. A window closed during a loop then drew the prompt the
         * REPL had asked for on its way out, read the workspace for it, and
         * read freed memory: a crash on macOS, nothing to see on Linux.) */
        sayEnded(m_b, rc, false);
    }
private:
    Bridge *m_b;
};

/* ================= output pump: one pipe for stdout and stderr ============== */

class OutputPump : public QThread {
    Q_OBJECT
public:
    enum { OUT = 0, ERR = 1, PROMPT = 2, ENDED = 3, PAGE = 4 };
    void begin()
    {
        g_real_err = dup(2);
        int p[2];
        if (pipe(p) != 0) return;
        /* neither is for a program the session starts (!cmd, system, gnuplot,
         * a pmap worker): one it leaves running would hold them open */
        fcntl(g_real_err, F_SETFD, FD_CLOEXEC);
        fcntl(p[0], F_SETFD, FD_CLOEXEC);
        setvbuf(stdout, nullptr, _IOLBF, 0);     /* as at a terminal: a line at a time, so stderr falls in order */
        dup2(p[1], 1);
        dup2(p[1], 2);
        ::close(p[1]);
        m_rd = p[0];
        int devnull = ::open("/dev/null", O_RDONLY);     /* nothing here reads a keyboard */
        if (devnull >= 0) { dup2(devnull, 0); ::close(devnull); }
        start();
    }
    std::atomic<int> pending{0};  /* chunks sent and not yet drawn: the pump waits when the window falls behind */
signals:
    void chunk(const QString &text, int kind);
protected:
    void run() override
    {
        char buf[65536];
        ssize_t n;
        while ((n = ::read(m_rd, buf, sizeof buf)) > 0) {
            for (ssize_t i = 0; i < n; i++) feed(static_cast<unsigned char>(buf[i]));
            flush();
            while (pending.load() > 64) QThread::msleep(2);
        }
    }
private:
    /* SOH/STX bracket a diagnostic (repl.c: print_diag); ETX is "a line is
     * wanted" and EOT "the session is over". ENQ/ACK bracket what the REPL
     * would hand a pager (repl.c: host_page): it is not the console's, and
     * goes on whole. Terminal escapes have no meaning here and are dropped. */
    void feed(unsigned char c)
    {
        switch (m_state) {
        case S_TEXT:
            if (m_inPage) {
                if (c == 6) { m_inPage = false; send(QString::fromUtf8(m_page), PAGE); m_page.clear(); }
                else m_page.append(static_cast<char>(c));
                break;
            }
            if (c >= 1 && c <= 5) {
                flush();                         /* what was printed before the mark goes before it */
                if (c == 1)      m_err = true;
                else if (c == 2) m_err = false;
                else if (c == 5) m_inPage = true;
                else send(QString(), c == 3 ? PROMPT : ENDED);
            }
            else if (c == 27) m_state = S_ESC;
            else if (c != '\r') m_acc.append(static_cast<char>(c));
            break;
        case S_ESC:  m_state = c == '[' ? S_CSI : c == ']' ? S_OSC : S_TEXT; break;
        case S_CSI:  if (c >= 0x40 && c <= 0x7e) m_state = S_TEXT; break;
        case S_OSC:  if (c == 7) m_state = S_TEXT; else if (c == 27) m_state = S_OSC_ESC; break;
        case S_OSC_ESC: m_state = S_TEXT; break;
        }
    }
    void flush()
    {
        if (m_acc.isEmpty()) return;
        QString s = m_dec(m_acc);
        m_acc.clear();
        if (!s.isEmpty()) send(s, m_err ? ERR : OUT);
    }
    void send(const QString &s, int kind) { pending.fetch_add(1); emit chunk(s, kind); }

    enum { S_TEXT, S_ESC, S_CSI, S_OSC, S_OSC_ESC } m_state = S_TEXT;
    int m_rd = -1;
    bool m_err = false, m_inPage = false;
    QByteArray m_acc, m_page;
    QStringDecoder m_dec{QStringDecoder::Utf8};
};

/* ================= console: the terminal's manners in a text widget ========= */

class Console : public QPlainTextEdit {
    Q_OBJECT
public:
    Console()
    {
        setUndoRedoEnabled(false);
        setMaximumBlockCount(200000);
        setLineWrapMode(QPlainTextEdit::WidgetWidth);
    }

    /* (line, cursor) -> candidates; empty while the REPL is busy */
    std::function<QStringList(const QString &, int, int *)> completer;

    void appendOutput(const QString &t, bool isErr)
    {
        QTextCharFormat f;
        if (isErr) { f.setForeground(m_errColor); f.setProperty(INK_KIND, INK_ERROR); }
        QTextCursor c(document());
        if (m_hasPrompt) {
            /* output that arrives under a standing prompt (something left
             * running in the background) goes in above it */
            c.setPosition(m_promptStart);
            c.setCharFormat(f);
            c.insertText(t);
            int d = int(t.size());
            m_promptStart += d;
            m_promptPos   += d;
        } else {
            c.movePosition(QTextCursor::End);
            c.setCharFormat(f);
            c.insertText(t);
            setTextCursor(c);
        }
        ensureCursorVisible();
    }

    void showPrompt(const QString &text)
    {
        QTextCursor c(document());
        c.movePosition(QTextCursor::End);
        if (c.columnNumber() != 0 && !m_inlinePrompt) c.insertText(QStringLiteral("\n"));
        c.setCharFormat(QTextCharFormat());
        m_promptStart = c.position();
        if (!m_inlinePrompt) {
            /* the theme's colour for the prompt (if it has one), and not for
             * the space that ends it: what is typed takes the look of the
             * character before it. Marked as a prompt either way, so that a
             * theme chosen later can find it. */
            int ink = int(text.size());
            while (ink > 0 && text.at(ink - 1).isSpace()) ink--;
            QTextCharFormat f;
            f.setProperty(INK_KIND, INK_PROMPT);
            if (m_promptColor.isValid()) f.setForeground(m_promptColor);
            c.insertText(text.left(ink), f);
            c.insertText(text.mid(ink), QTextCharFormat());
        } else c.insertText(text);
        m_promptPos = c.position();
        m_promptText = text;
        m_hasPrompt = true;
        m_search = false;
        m_histPos = int(m_hist.size());
        setTextCursor(c);
        ensureCursorVisible();
        if (!m_pending.isEmpty()) {              /* pasted or recalled lines still to go */
            QString next = m_pending.takeFirst();
            QTimer::singleShot(0, this, [this, next] { if (m_hasPrompt) { setTail(next); submitTail(); } });
        } else if (!m_pendingTail.isEmpty()) {
            setTail(m_pendingTail);
            m_pendingTail.clear();
        }
    }
    /* input() asks on the line its question ends: no newline is forced */
    void setInlinePrompt(bool on) { m_inlinePrompt = on; }

    /* The theme's colours for errors and for the prompt (invalid: the text's
     * own). What is already on the screen is drawn again in the new colour:
     * an error that was legible on cream is not on indigo. Errors and
     * prompts carry a mark that says what they are, and are found by it. */
    enum { INK_KIND = QTextFormat::UserProperty + 1, INK_ERROR = 1, INK_PROMPT = 2 };
    void setErrColor(const QColor &c) { m_errColor = c; recolour(INK_ERROR, c); }
    QColor errColor() const { return m_errColor; }
    void setPromptColor(const QColor &c) { m_promptColor = c; recolour(INK_PROMPT, c); }
    /* the colours of the newest prompt's first character and of the character typed after it (test) */
    void promptLook(QColor *prompt, QColor *typed) const
    {
        auto at = [this](int pos) {
            QTextCursor c(document());
            c.setPosition(qMin(pos + 1, document()->characterCount() - 1));
            const QBrush b = c.charFormat().foreground();
            return b.style() == Qt::NoBrush ? QColor() : b.color();
        };
        *prompt = at(m_promptStart);
        *typed = at(m_promptPos);
    }
    bool hasPrompt() const { return m_hasPrompt; }
    void dropPending() { m_pending.clear(); m_pendingTail.clear(); }

    void injectAndSubmit(const QString &line)
    {
        if (!m_hasPrompt) return;
        if (m_search) searchEnd(false);
        setTail(line);
        submitTail();
    }
    /* lines to run, from the editor: typed one after another at the prompts the REPL gives, as a paste is */
    bool runLines(const QString &text)
    {
        if (!m_hasPrompt) return false;
        if (m_search) searchEnd(false);
        QStringList parts = text.split(QChar('\n'));
        while (!parts.isEmpty() && parts.last().trimmed().isEmpty()) parts.removeLast();
        if (parts.isEmpty()) return false;
        setTail(parts.takeFirst());
        m_pending = parts + m_pending;
        submitTail();
        return true;
    }
    void insertAtPrompt(const QString &t)
    {
        if (!m_hasPrompt) return;
        QTextCursor c = textCursor();
        if (c.position() < m_promptPos) c.movePosition(QTextCursor::End);
        c.insertText(t);
        setTextCursor(c);
        setFocus();
    }
    /* the question is over without an answer (Break, the end of input): what
     * was typed stays where it is, and what is printed next goes below it */
    void abandonLine()
    {
        if (!m_hasPrompt) return;
        if (m_search) searchEnd(false);
        QTextCursor c(document());
        c.movePosition(QTextCursor::End);
        c.insertText(QStringLiteral("\n"));
        setTextCursor(c);
        m_hasPrompt = false;
    }
    void typeText(const QString &t) { if (m_hasPrompt) setTail(t); }
    void pressChord(int key) { QKeyEvent ev(QEvent::KeyPress, key, EDIT_MOD); keyPressEvent(&ev); }
    void pressKey(int key) { QKeyEvent ev(QEvent::KeyPress, key, Qt::NoModifier); keyPressEvent(&ev); }
    void clearScreen()
    {
        const QString tail = m_hasPrompt ? tailText() : QString();
        const QString prompt = m_promptText;
        const bool had = m_hasPrompt;
        m_hasPrompt = false;
        clear();
        if (had) { showPrompt(prompt); setTail(tail); }
    }

    void historyAdd(const QString &entry)
    {
        if (entry.isEmpty() || (!m_hist.isEmpty() && m_hist.last() == entry)) return;
        m_hist.append(entry);
        m_histPos = int(m_hist.size());
    }
    const QStringList &history() const { return m_hist; }

    QString tailText() const
    {
        QTextCursor c(document());
        c.setPosition(m_promptPos);
        c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        QString s = c.selectedText();
        s.replace(QChar(0x2029), QChar('\n'));   /* a recalled entry of several lines */
        return s;
    }
    QString promptText() const
    {
        QTextCursor c(document());
        c.setPosition(m_promptStart);
        c.setPosition(m_promptPos, QTextCursor::KeepAnchor);
        return c.selectedText();
    }
    /* what F1 asks about: the selection, or the name the cursor stands in */
    QString wordAtCursor() const
    {
        QTextCursor c = textCursor();
        if (c.hasSelection()) return c.selectedText().trimmed();
        const QString line = c.block().text();
        auto inName = [](QChar ch) { return ch.isLetterOrNumber() || ch == QChar('_') || ch == QChar('.'); };
        int a = c.positionInBlock(), b = a;
        while (a > 0 && inName(line.at(a - 1))) --a;
        while (b < line.size() && inName(line.at(b))) ++b;
        QString w = line.mid(a, b - a);
        while (w.endsWith(QChar('.'))) w.chop(1);
        while (w.startsWith(QChar('.'))) w.remove(0, 1);
        return w;
    }
    int visibleLines() const { return viewport()->height() / qMax(1, QFontMetrics(font()).lineSpacing()); }

    /* Drives the line editor through its own key handler and reports the
     * first thing that came out wrong (empty: all good). */
    QString selfTest()
    {
        if (!m_hasPrompt) return QStringLiteral("no prompt to type at");
        const QStringList keep = m_hist;
        const QString home = m_promptText;
        m_hist = { QStringLiteral("let A = rand(3, 4)"), QStringLiteral("eig(A' * A)"), QStringLiteral("plot(A[:, 1])") };
        m_histPos = int(m_hist.size());
        auto press = [this](int k, Qt::KeyboardModifiers m = Qt::NoModifier, const QString &t = QString()) {
            QKeyEvent ev(QEvent::KeyPress, k, m, t);
            keyPressEvent(&ev);
        };
        auto chord = [&](int k) { press(k, EDIT_MOD); };
        auto type  = [&](const QString &txt) { for (QChar ch : txt) press(0, Qt::NoModifier, QString(ch)); };
        auto atStart = [this] { return textCursor().position() == m_promptPos; };
        QString bad;
        auto want = [&](bool ok, const char *what) {
            if (!ok && bad.isEmpty())
                bad = QStringLiteral("%1 (tail \"%2\", prompt \"%3\")").arg(QString::fromUtf8(what), tailText(), promptText());
        };

        type(QStringLiteral("abc def"));
        want(tailText() == QStringLiteral("abc def"), "typing");
        chord(Qt::Key_A);            want(atStart(), "C-a goes to the start");
        chord(Qt::Key_B);            want(atStart(), "C-b stops at the prompt");
        press(Qt::Key_Backspace);    want(promptText() == home, "backspace leaves the prompt alone");
        type(QStringLiteral("x"));   want(tailText() == QStringLiteral("xabc def"), "insert at the start");
        chord(Qt::Key_D);            want(tailText() == QStringLiteral("xbc def"), "C-d deletes forward on a line with text");
        chord(Qt::Key_E); chord(Qt::Key_W);
        want(tailText() == QStringLiteral("xbc "), "C-w kills the last word");
        chord(Qt::Key_Y);
        want(tailText() == QStringLiteral("xbc def"), "C-y yanks it back");
        chord(Qt::Key_A); chord(Qt::Key_F); chord(Qt::Key_K);
        want(tailText() == QStringLiteral("x"), "C-f then C-k kills to the end");
        chord(Qt::Key_U);
        want(tailText().isEmpty(), "C-u kills to the start");

        chord(Qt::Key_P);
        want(tailText() == QStringLiteral("plot(A[:, 1])"), "C-p recalls");
        press(Qt::Key_Up);
        want(tailText() == QStringLiteral("eig(A' * A)"), "Up recalls the one before");
        chord(Qt::Key_N); chord(Qt::Key_N);
        want(tailText().isEmpty(), "C-n returns to the empty line");

        chord(Qt::Key_R); type(QStringLiteral("a["));
        want(tailText() == QStringLiteral("plot(A[:, 1])") && promptText().startsWith(QStringLiteral("(reverse-i-search)")),
             "C-r finds the newest match, whatever its case");
        chord(Qt::Key_R);
        want(promptText().startsWith(QStringLiteral("(failed ")), "C-r past the oldest match says so");
        press(Qt::Key_Escape);
        want(tailText().isEmpty() && promptText() == home, "Esc abandons the search");

        chord(Qt::Key_R); type(QStringLiteral("rand")); chord(Qt::Key_A);
        want(tailText() == QStringLiteral("let A = rand(3, 4)") && atStart() && promptText() == home,
             "a movement key accepts the match");
        chord(Qt::Key_K);
        want(tailText().isEmpty(), "line left clean");

        m_hist = keep;
        m_histPos = int(m_hist.size());
        return bad;
    }

    /* for the test: type text and press Tab; what the line then reads */
    QString completeTest(const QString &typed)
    {
        setTail(typed);
        complete();
        QString got = tailText();
        setTail(QString());
        return got;
    }

signals:
    void command(const QString &line);
    void endOfInput();           /* Ctrl-D on an empty line */
    void breakRequested();       /* Ctrl-C with nothing selected */

protected:
    /* Claim our chords before a window shortcut can take them. */
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ShortcutOverride) {
            auto *k = static_cast<QKeyEvent *>(e);
            if ((m_search && k->key() == Qt::Key_Escape) ||
                ((k->modifiers() & CHORD_MASK) == EDIT_MOD && isEditChord(k->key()))) {
                e->accept();
                return true;
            }
        }
        return QPlainTextEdit::event(e);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        /* Ctrl-C: copy what is selected, else Break (running or not) */
        if ((e->modifiers() & CHORD_MASK) == EDIT_MOD && e->key() == Qt::Key_C) {
            if (textCursor().hasSelection() && EDIT_MOD == Qt::ControlModifier) copy();
            else emit breakRequested();
            return;
        }
        const bool modifies = !e->text().isEmpty() || e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete ||
                              e->matches(QKeySequence::Paste) || e->matches(QKeySequence::Cut);
        if (!m_hasPrompt) {                      /* busy: the console is read-only */
            if (!modifies) QPlainTextEdit::keyPressEvent(e);
            return;
        }
        if (m_search && searchKey(e)) return;
        if ((e->modifiers() & CHORD_MASK) == EDIT_MOD && editChord(e->key())) return;
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) { submitTail(); return; }
        if (e->key() == Qt::Key_Up)   { histMove(-1); return; }
        if (e->key() == Qt::Key_Down) { histMove(+1); return; }
        if (e->key() == Qt::Key_Tab)  { complete();   return; }
        if (e->key() == Qt::Key_Home) {
            QTextCursor c = textCursor();
            if (c.position() >= m_promptPos) {
                c.setPosition(m_promptPos, e->modifiers() & Qt::ShiftModifier ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
                setTextCursor(c);
                return;
            }
        }
        if (modifies) {
            QTextCursor c = textCursor();
            if (c.position() < m_promptPos || (c.hasSelection() && c.selectionStart() < m_promptPos)) {
                c.movePosition(QTextCursor::End);        /* edits happen in the tail only */
                setTextCursor(c);
            }
            if (e->key() == Qt::Key_Backspace && textCursor().position() <= m_promptPos && !textCursor().hasSelection())
                return;                                  /* the prompt is not the user's to erase */
        }
        QPlainTextEdit::keyPressEvent(e);
    }

    /* A paste of several lines is several entries, as at a terminal: the
     * first completes the line being typed and goes, the rest follow at the
     * prompts the REPL gives next, and what came after the last newline is
     * left on the line. */
    void insertFromMimeData(const QMimeData *src) override
    {
        if (!m_hasPrompt) return;
        QTextCursor c = textCursor();
        if (c.position() < m_promptPos) { c.movePosition(QTextCursor::End); setTextCursor(c); }
        QString t = src->text();
        t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        t.replace(QChar('\r'), QChar('\n'));
        if (!t.contains(QChar('\n'))) { insertPlainText(t); return; }
        QStringList parts = t.split(QChar('\n'));
        insertPlainText(parts.takeFirst());
        m_pendingTail = parts.takeLast();
        m_pending = parts + m_pending;
        submitTail();
    }

private:
    void setTail(const QString &t)
    {
        QTextCursor c(document());
        c.setPosition(m_promptPos);
        c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        c.insertText(t);
        c.movePosition(QTextCursor::End);
        setTextCursor(c);
    }

    void submitTail()
    {
        QString line = tailText();
        if (line.contains(QChar('\n'))) {        /* a recalled entry of several lines: one line now, the rest in turn */
            QStringList parts = line.split(QChar('\n'));
            line = parts.takeFirst();
            m_pending = parts + m_pending;
            setTail(line);
        }
        QTextCursor c(document());
        c.movePosition(QTextCursor::End);
        c.insertText(QStringLiteral("\n"));
        setTextCursor(c);
        m_hasPrompt = false;
        emit command(line);
    }

    void histMove(int d)
    {
        if (m_hist.isEmpty()) return;
        m_histPos = qBound(0, m_histPos + d, int(m_hist.size()));
        setTail(m_histPos < m_hist.size() ? m_hist.at(m_histPos) : QString());
    }

    static bool isEditChord(int key)
    {
        switch (key) {
        case Qt::Key_A: case Qt::Key_E: case Qt::Key_B: case Qt::Key_F: case Qt::Key_K: case Qt::Key_U:
        case Qt::Key_W: case Qt::Key_Y: case Qt::Key_P: case Qt::Key_N: case Qt::Key_R: case Qt::Key_G:
        case Qt::Key_D: case Qt::Key_C: case Qt::Key_L:
            return true;
        }
        return false;
    }

    bool editChord(int key)
    {
        if (!isEditChord(key)) return false;
        if (key == Qt::Key_P) { histMove(-1);  return true; }
        if (key == Qt::Key_N) { histMove(+1);  return true; }
        if (key == Qt::Key_R) { searchBegin(); return true; }
        if (key == Qt::Key_G) return true;
        if (key == Qt::Key_L) { clearScreen(); return true; }
        if (key == Qt::Key_D && tailText().isEmpty()) { emit endOfInput(); return true; }

        QTextCursor c = textCursor();
        c.clearSelection();
        if (c.position() < m_promptPos) c.movePosition(QTextCursor::End);
        switch (key) {
        case Qt::Key_A: c.setPosition(m_promptPos); break;
        case Qt::Key_E: c.movePosition(QTextCursor::End); break;
        case Qt::Key_B: if (c.position() > m_promptPos) c.movePosition(QTextCursor::Left); break;
        case Qt::Key_F: c.movePosition(QTextCursor::Right); break;
        case Qt::Key_D: c.deleteChar(); break;
        case Qt::Key_K: c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor); kill(c); break;
        case Qt::Key_U: c.setPosition(m_promptPos, QTextCursor::KeepAnchor); kill(c); break;
        case Qt::Key_W: {
            const QString tail = tailText();
            int point = qBound(0, c.position() - m_promptPos, int(tail.size()));
            int s = point;
            while (s > 0 && tail.at(s - 1).isSpace())  --s;
            while (s > 0 && !tail.at(s - 1).isSpace()) --s;
            c.setPosition(m_promptPos + s, QTextCursor::KeepAnchor);
            kill(c);
            break;
        }
        case Qt::Key_Y: c.insertText(m_kill); break;
        }
        setTextCursor(c);
        ensureCursorVisible();
        return true;
    }

    void kill(QTextCursor &c)
    {
        if (!c.hasSelection()) return;
        m_kill = c.selectedText();
        c.removeSelectedText();
    }

    /* ---- Ctrl-R: incremental search back through the history ---- */
    void setPromptText(const QString &p)
    {
        QTextCursor c(document());
        c.setPosition(m_promptStart);
        c.setPosition(m_promptPos, QTextCursor::KeepAnchor);
        c.setCharFormat(QTextCharFormat());
        c.insertText(p);
        m_promptPos = m_promptStart + int(p.size());
        c.movePosition(QTextCursor::End);
        setTextCursor(c);
        ensureCursorVisible();
    }
    void searchPaint()
    {
        setPromptText(QStringLiteral("(%1reverse-i-search)'%2': ")
                          .arg(m_searchFailed ? QStringLiteral("failed ") : QString(), m_searchPat));
    }
    void searchBegin()
    {
        m_search = true;
        m_searchFailed = false;
        m_searchPat.clear();
        m_searchSaved = tailText();
        m_searchIdx = int(m_hist.size());
        searchPaint();
    }
    void searchFind(int from)
    {
        for (int i = qMin(from, int(m_hist.size()) - 1); i >= 0; --i) {
            if (m_hist.at(i).contains(m_searchPat, Qt::CaseInsensitive)) {
                m_searchIdx = i;
                m_searchFailed = false;
                setTail(m_hist.at(i));
                searchPaint();
                return;
            }
        }
        m_searchFailed = true;
        searchPaint();
    }
    void searchEnd(bool keepMatch)
    {
        m_search = false;
        if (!m_searchPat.isEmpty()) m_searchLast = m_searchPat;
        setPromptText(m_promptText);
        if (!keepMatch) setTail(m_searchSaved);
        else if (m_searchIdx < m_hist.size()) m_histPos = m_searchIdx;
    }
    /* true: the key belonged to the search. false: the search is closed with
     * the match kept, and the key is handled as usual. */
    bool searchKey(QKeyEvent *e)
    {
        const int key = e->key();
        const bool chord = (e->modifiers() & CHORD_MASK) == EDIT_MOD;
        if (key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Meta || key == Qt::Key_Alt ||
            key == Qt::Key_AltGr || key == Qt::Key_CapsLock)
            return true;
        if (chord && key == Qt::Key_R) {
            if (m_searchPat.isEmpty()) {
                if (m_searchLast.isEmpty()) return true;
                m_searchPat = m_searchLast;
                searchFind(int(m_hist.size()) - 1);
            } else searchFind(m_searchIdx - 1);
            return true;
        }
        if (key == Qt::Key_Escape || (chord && key == Qt::Key_G)) { searchEnd(false); return true; }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) { searchEnd(true); submitTail(); return true; }
        if (key == Qt::Key_Backspace) {
            m_searchPat.chop(1);
            m_searchIdx = int(m_hist.size());
            if (m_searchPat.isEmpty()) { m_searchFailed = false; setTail(m_searchSaved); searchPaint(); }
            else searchFind(m_searchIdx);
            return true;
        }
        if (!(e->modifiers() & CHORD_MASK) && !e->text().isEmpty() && e->text().at(0).isPrint()) {
            m_searchPat += e->text();
            searchFind(m_searchIdx);
            return true;
        }
        searchEnd(true);
        return false;
    }

    /* Tab: one candidate completes the word; several complete as far as they
     * agree and are listed above the prompt. */
    void complete()
    {
        if (!completer) return;
        const QString tail = tailText();
        QTextCursor c = textCursor();
        int point = qBound(0, c.position() - m_promptPos, int(tail.size()));
        int start = point;
        QStringList cands = completer(tail, point, &start);
        if (cands.isEmpty()) return;
        QString common = cands.first();
        for (const QString &s : cands) {
            int k = 0;
            while (k < common.size() && k < s.size() && common.at(k) == s.at(k)) k++;
            common.truncate(k);
        }
        QString nt = tail;
        if (common.size() > point - start) nt.replace(start, point - start, common);
        if (cands.size() > 1) {
            const QString prompt = m_promptText;
            cands.sort();
            m_hasPrompt = false;
            QTextCursor e(document());
            e.movePosition(QTextCursor::End);
            e.insertText(QStringLiteral("\n") + cands.join(QStringLiteral("  ")) + QStringLiteral("\n"));
            showPrompt(prompt);
        }
        setTail(nt);
    }

    int m_promptPos = 0;         /* after the prompt: the tail starts here */
    int m_promptStart = 0;       /* before the prompt: late output goes in here */
    bool m_hasPrompt = false, m_inlinePrompt = false;
    QString m_promptText;
    QStringList m_hist;
    int m_histPos = 0;
    QStringList m_pending;       /* lines to submit at the coming prompts */
    QString m_pendingTail;
    QString m_kill;
    bool m_search = false, m_searchFailed = false;
    int m_searchIdx = 0;
    QString m_searchPat, m_searchSaved, m_searchLast;
    void recolour(int kind, const QColor &now)
    {
        struct Run { int at, len; QTextCharFormat f; };
        QList<Run> runs;                         /* found first, changed after: a change splits and joins what is being walked */
        for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QTextFragment f = it.fragment();
                if (f.charFormat().intProperty(INK_KIND) == kind) runs.append({ f.position(), f.length(), f.charFormat() });
            }
        QTextCursor c(document());
        for (Run &r : runs) {
            if (now.isValid()) r.f.setForeground(now); else r.f.clearForeground();
            c.setPosition(r.at);
            c.setPosition(r.at + r.len, QTextCursor::KeepAnchor);
            c.setCharFormat(r.f);
        }
    }

    QColor m_errColor{200, 60, 40}, m_promptColor;
};

/* ================= the data grid ============================================
 * A model over cozy_gui_cell: nothing is copied out of the interpreter but
 * the text of the cells on screen. A cell can be read only while the REPL
 * waits; while it runs, cells already drawn keep their text and the others
 * show a dot. Every prompt throws the lot away and starts again. */

class GridModel : public QAbstractTableModel {
    Q_OBJECT
public:
    explicit GridModel(Bridge *b) : m_b(b) {}

    /* A value asked for while the REPL runs cannot be read yet: the grid
     * empties, and fills at the next prompt. */
    void setPath(const QString &p)
    {
        m_path = p;
        if (refresh()) return;
        beginResetModel();
        m_cells.clear(); m_heads.clear();
        m_rows = m_cols = 0; m_valid = false; m_title.clear(); m_waiting = true;
        endResetModel();
    }
    bool waiting() const { return m_waiting; }
    QString path() const { return m_path; }
    QString title() const { return m_title; }
    bool valid() const { return m_valid; }

    /* the REPL has come to wait: the value may be another, or gone */
    bool refresh()
    {
        if (!m_b->tryIdle()) return false;       /* not waiting any more: what is drawn stays */
        m_waiting = false;
        beginResetModel();
        m_cells.clear(); m_heads.clear();
        m_rows = m_cols = 0; m_valid = false; m_title.clear();
        if (!m_path.isEmpty()) {
            char title[600]; long r = 0, c = 0;
            m_valid = cozy_gui_shape(m_path.toUtf8().constData(), &r, &c, title, sizeof title);
            if (m_valid) { m_rows = r; m_cols = c; m_title = QString::fromUtf8(title); }
        }
        m_b->idle.unlock();
        endResetModel();
        return true;
    }

    int rowCount(const QModelIndex & = {}) const override { return int(qMin<long>(m_rows, INT_MAX)); }
    int columnCount(const QModelIndex & = {}) const override { return int(qMin<long>(m_cols, INT_MAX)); }

    QVariant data(const QModelIndex &ix, int role) const override
    {
        if (!ix.isValid() || (role != Qt::DisplayRole && role != Qt::TextAlignmentRole)) return {};
        const Cell *c = cell(ix.row(), ix.column());
        if (role == Qt::DisplayRole) return c ? c->text : QStringLiteral("\u00b7");
        return QVariant((c && c->left ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
    }
    QVariant headerData(int s, Qt::Orientation o, int role) const override
    {
        if (role != Qt::DisplayRole) return {};
        if (o == Qt::Vertical) return s + 1;
        auto it = m_heads.constFind(s);
        if (it != m_heads.constEnd()) return it.value();
        if (!m_b->tryIdle()) return s + 1;
        char buf[256];
        cozy_gui_colname(m_path.toUtf8().constData(), s, buf, sizeof buf);
        m_b->idle.unlock();
        return *m_heads.insert(s, QString::fromUtf8(buf));
    }
    /* the text of a cell now, or null QString if it cannot be read (test) */
    QString textAt(int r, int c) const { const Cell *x = cell(r, c); return x ? x->text : QString(); }

private:
    struct Cell { QString text; bool left; };
    const Cell *cell(int r, int c) const
    {
        const quint64 key = quint64(r) * quint64(m_cols > 0 ? m_cols : 1) + quint64(c);
        auto it = m_cells.constFind(key);
        if (it != m_cells.constEnd()) return &it.value();
        if (!m_b->tryIdle()) return nullptr;
        char buf[1024];
        int a = cozy_gui_cell(m_path.toUtf8().constData(), r, c, buf, sizeof buf);
        m_b->idle.unlock();
        if (m_cells.size() > 400000) m_cells.clear();
        return &*m_cells.insert(key, Cell{ a < 0 ? QString() : QString::fromUtf8(buf), a == 0 });
    }

    Bridge *m_b;
    QString m_path, m_title;
    long m_rows = 0, m_cols = 0;
    bool m_valid = false, m_waiting = false;
    mutable QHash<quint64, Cell> m_cells;
    mutable QHash<int, QString> m_heads;
};

/* ================= the plot pane: an SVG at its own proportions ============== */

class PlotView : public QWidget {
public:
    PlotView() { setAutoFillBackground(true); setFocusPolicy(Qt::StrongFocus); }
    bool show(const QByteArray &svg) { bool ok = m_r.load(svg); m_r.setAspectRatioMode(Qt::KeepAspectRatio); update(); return ok; }
    bool valid() const { return m_r.isValid(); }
    std::function<void(int)> step;       /* Left and Right, once the pane has the keyboard: the plot before, the one after */
protected:
    void keyPressEvent(QKeyEvent *e) override
    {
        if (step && (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right)) step(e->key() == Qt::Key_Left ? -1 : 1);
        else QWidget::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent *) override
    {
        if (!m_r.isValid()) return;
        QPainter p(this);
        m_r.render(&p, QRectF(rect()));
    }
private:
    QSvgRenderer m_r;
};

/* ================= the Docs pane: the books, help, and a pager ==============
 * One reader for three things: the documents `manual` reads, rendered from
 * their Markdown; what help or lookfor says of a name; and what `more on`
 * would hand a pager at a terminal. The keys are less's, so that reading
 * here and reading there are the same habit. */

class PagerView : public QTextBrowser {
    Q_OBJECT
public:
    PagerView()
    {
        setOpenLinks(false);
        setUndoRedoEnabled(false);
        setFocusPolicy(Qt::StrongFocus);
    }
    QStringList imageDirs;       /* where a document's pictures are looked for */
    bool plain = false;          /* a page of lines (help, output), not a rendered document */

    int lineStep() const { return qMax(1, QFontMetrics(document()->defaultFont()).lineSpacing()); }
    int pageStep() const { return qMax(lineStep(), viewport()->height() - lineStep()); }
    void scrollBy(int px) { verticalScrollBar()->setValue(verticalScrollBar()->value() + px); }
    /* Bring this place in the text to the top of the view: the top of the
     * line it is in, as the layout has it. */
    void toPosition(int pos)
    {
        pos = qBound(0, pos, qMax(0, document()->characterCount() - 1));
        const QTextBlock b = document()->findBlock(pos);
        QRectF box = document()->documentLayout()->blockBoundingRect(b);         /* (lays the document out as far as this) */
        if (b.layout()->lineCount() == 0 && b.length() > 1) {
            /* The block has a place and no lines: its layout was thrown away
             * and not made again (seen on macOS, Qt 6.12, by the probe below:
             * "box h 0, 0 lines", and every block after it a few pixels tall).
             * A place taken from that is not a place. Lay the whole document
             * out afresh, and ask again. */
            document()->markContentsDirty(0, document()->characterCount());
            (void)document()->documentLayout()->documentSize();
            box = document()->documentLayout()->blockBoundingRect(b);
        }
        const QTextLayout *lay = b.layout();
        const QTextLine line = lay->lineForTextPosition(pos - b.position());
        const qreal y = box.top() - lay->boundingRect().top() + (line.isValid() ? line.y() : 0);
        verticalScrollBar()->setValue(int(y));
    }
    void toLine(int n)
    {
        QTextBlock b = document()->findBlockByNumber(qMax(0, n - 1));
        toPosition(b.isValid() ? b.position() : document()->lastBlock().position());
    }
    QString count() const { return m_count; }

    /* less's keys. False: not one of them. */
    bool pagerKey(QKeyEvent *e)
    {
        const Qt::KeyboardModifiers mods = e->modifiers() & CHORD_MASK;
        const int key = e->key();
        QScrollBar *sb = verticalScrollBar();
        const bool had = !m_count.isEmpty();
        const int n = m_count.toInt();
        auto done = [this] { if (!m_count.isEmpty()) { m_count.clear(); emit countChanged(); } return true; };
        if (mods == EDIT_MOD) {
            switch (key) {
            case Qt::Key_F: case Qt::Key_V: scrollBy(pageStep());      return done();
            case Qt::Key_B:                 scrollBy(-pageStep());     return done();
            case Qt::Key_D:                 scrollBy(pageStep() / 2);  return done();
            case Qt::Key_U:                 scrollBy(-pageStep() / 2); return done();
            case Qt::Key_N: case Qt::Key_E: scrollBy(qMax(1, n) * lineStep());  return done();
            case Qt::Key_P: case Qt::Key_Y: scrollBy(-qMax(1, n) * lineStep()); return done();
            }
            return false;
        }
        if (mods != Qt::NoModifier) return false;
        switch (key) {
        case Qt::Key_Escape:   emit leave(); return done();
        case Qt::Key_PageDown: scrollBy(pageStep());  return done();
        case Qt::Key_PageUp: case Qt::Key_Backspace: scrollBy(-pageStep()); return done();
        case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Down: scrollBy(qMax(1, n) * lineStep());  return done();
        case Qt::Key_Up:       scrollBy(-qMax(1, n) * lineStep()); return done();
        case Qt::Key_Home:     sb->setValue(0);             return done();
        case Qt::Key_End:      sb->setValue(sb->maximum()); return done();
        }
        const QChar ch = e->text().size() == 1 ? e->text().at(0) : QChar();
        if (ch.isDigit()) { m_count += ch; emit countChanged(); return true; }
        switch (ch.unicode()) {
        case ' ': case 'f': scrollBy(pageStep());      return done();
        case 'b':           scrollBy(-pageStep());     return done();
        case 'd':           scrollBy(pageStep() / 2);  return done();
        case 'u':           scrollBy(-pageStep() / 2); return done();
        case 'j': case 'e': scrollBy(qMax(1, n) * lineStep());  return done();
        case 'k': case 'y': scrollBy(-qMax(1, n) * lineStep()); return done();
        case 'g': case '<': if (had) toLine(n); else sb->setValue(0);             return done();
        case 'G': case '>': if (had) toLine(n); else sb->setValue(sb->maximum()); return done();
        case 'p': case '%': sb->setValue(int(qMin(n, 100) / 100.0 * sb->maximum())); return done();
        case '/': done(); emit findAsked(false); return true;
        case '?': done(); emit findAsked(true);  return true;
        case 'n': done(); emit findStep(false);  return true;
        case 'N': done(); emit findStep(true);   return true;
        case 'h': case 'H': done(); emit keysAsked(); return true;
        case 'q': case 'Q': done(); emit leave();     return true;
        }
        return false;
    }

signals:
    void findAsked(bool backward);
    void findStep(bool reversed);
    void keysAsked();
    void leave();
    void countChanged();

protected:
    void keyPressEvent(QKeyEvent *e) override { if (!pagerKey(e)) QTextBrowser::keyPressEvent(e); }
    /* A pane made wider or narrower breaks its lines anew, and the same
     * number of pixels down is then another place in the text. A reader
     * keeps its place: the line that was at the top is put there again. */
    void resizeEvent(QResizeEvent *e) override
    {
        const bool reflow = e->size().width() != e->oldSize().width() && e->oldSize().width() > 0 && verticalScrollBar()->value() > 0;
        const int top = reflow ? cursorForPosition(QPoint(6, 6)).position() : 0;
        QTextBrowser::resizeEvent(e);
        if (reflow) toPosition(top);
    }
    /* the books' pictures, wherever this build keeps them, at a width a pane can hold */
    QVariant loadResource(int type, const QUrl &name) override
    {
        if (type == QTextDocument::ImageResource && name.isRelative()) {
            for (const QString &d : std::as_const(imageDirs)) {
                QImage im(d + QChar('/') + name.path());
                if (im.isNull()) continue;
                const int room = qBound(160, viewport()->width() - 24, 520);
                return im.width() > room ? im.scaledToWidth(room, Qt::SmoothTransformation) : im;
            }
            return QImage();
        }
        return QTextBrowser::loadResource(type, name);
    }
private:
    QString m_count;             /* digits typed before a key: 40% or 120g */
};

class DocsPane : public QWidget {
    Q_OBJECT
public:
    explicit DocsPane(Bridge *b) : m_b(b)
    {
        const char *name, *file, *title;
        for (int i = 0; cozy_gui_doc_at(i, &name, &file, &title); i++)
            m_pages.append({ QString::fromUtf8(name), QString::fromUtf8(file), QString::fromUtf8(title), true, QString(), 0 });
        m_helpAt = int(m_pages.size());
        m_pages.append({ QString(), QString(), QStringLiteral("Help"), false,
                         QStringLiteral("Type a name in the box above (eig, norm.pdf, a package) for its help, or several words to\n"
                                        "search the descriptions and the books. F1 in the console asks about the name at the cursor.\n"), 0 });
        m_outAt = int(m_pages.size());
        m_pages.append({ QString(), QString(), QStringLiteral("Output"), false,
                         QStringLiteral("After `more on`, output too long for the console is shown here.\n"), 0 });
        m_keysAt = int(m_pages.size());
        m_pages.append({ QString(), QString(), QStringLiteral("Pager keys"), false, QString::fromUtf8(
            "The keys of this pane, with the text in focus (they are less's):\n\n"
            "  space  f  PgDn        forward a page            b  PgUp  Backspace   back a page\n"
            "  d                     forward half a page       u                    back half a page\n"
            "  j  e  Enter  Down     forward a line            k  y  Up             back a line\n"
            "  g  <  Home            the top                   G  >  End            the bottom\n"
            "  N g                   line N (of a rendered book: paragraph N)\n"
            "  N %   N p             N percent of the way down\n"
            "  N j   N k             N lines\n\n"
            "  /                     find, forward             ?                    find, backward\n"
            "  n                     the next match            N                    the one before\n"
            "                        (a pattern with a capital in it matches case; in the Find\n"
            "                        box, Enter keeps the match and Shift-Enter goes back one)\n\n"
            "  h                     this page                 q  Esc               back to the console\n\n"
            "With Ctrl: f and v forward a page, b back; d and u half a page; n and e forward a line,\n"
            "p and y back.\n"), 0 });

        m_which = new QComboBox;
        for (const Page &p : std::as_const(m_pages)) m_which->addItem(p.title);
        connect(m_which, &QComboBox::activated, this, [this](int i) { show(i); m_view->setFocus(); });
        /* the headings, in a list that drops from a button: the text keeps the pane's whole width */
        m_toc = new QTreeWidget;
        m_toc->setHeaderHidden(true);
        m_toc->setUniformRowHeights(true);
        m_toc->setMinimumSize(360, 440);
        m_tocBtn = new QToolButton;
        m_tocBtn->setText(QStringLiteral("Contents"));
        m_tocBtn->setPopupMode(QToolButton::InstantPopup);
        m_tocBtn->setEnabled(false);
        auto *tocMenu = new QMenu(m_tocBtn);
        auto *tocAct = new QWidgetAction(tocMenu);
        tocAct->setDefaultWidget(m_toc);
        tocMenu->addAction(tocAct);
        m_tocBtn->setMenu(tocMenu);
        connect(m_toc, &QTreeWidget::itemClicked, this, [this, tocMenu](QTreeWidgetItem *it) {
            tocMenu->hide();
            m_view->toPosition(it->data(0, Qt::UserRole).toInt());
            m_view->setFocus();
        });
        m_helpEdit = new QLineEdit;
        m_helpEdit->setPlaceholderText(QStringLiteral("help on a name, or words"));
        m_helpEdit->setToolTip(QStringLiteral("a name (eig, norm.pdf, a package) for help; several words to search the descriptions and the books"));
        m_helpEdit->setClearButtonEnabled(true);
        connect(m_helpEdit, &QLineEdit::returnPressed, this, [this] { help(m_helpEdit->text()); m_view->setFocus(); });
        m_findEdit = new FindEdit;
        m_findEdit->setPlaceholderText(QStringLiteral("find in this page"));
        m_findEdit->setClearButtonEnabled(true);
        connect(m_findEdit, &QLineEdit::textEdited, this, [this] { refind(); m_matchAt = -1; step(m_backward); });
        connect(m_findEdit, &QLineEdit::returnPressed, this, [this] { if (m_matchAt < 0) step(m_backward); m_view->setFocus(); });
        m_findEdit->onBack = [this] { step(!m_backward); };
        m_findEdit->onEscape = [this] { m_view->setFocus(); };
        auto *prev = new QToolButton; prev->setText(QStringLiteral("\u2191")); prev->setToolTip(QStringLiteral("the match before (N)"));
        auto *next = new QToolButton; next->setText(QStringLiteral("\u2193")); next->setToolTip(QStringLiteral("the next match (n)"));
        connect(prev, &QToolButton::clicked, this, [this] { step(!m_backward); });
        connect(next, &QToolButton::clicked, this, [this] { step(m_backward); });

        auto *top = new QHBoxLayout;
        top->setContentsMargins(4, 3, 4, 3);
        top->addWidget(m_which);
        top->addWidget(m_tocBtn);
        top->addWidget(m_helpEdit, 2);
        top->addWidget(m_findEdit, 2);
        top->addWidget(prev);
        top->addWidget(next);

        m_view = new PagerView;
        for (const char *sub : { "", "/docs", "/../share/cozy", "/../share/cozy/docs" })
            m_view->imageDirs.append(QCoreApplication::applicationDirPath() + QString::fromUtf8(sub));
        connect(m_view, &QTextBrowser::anchorClicked, this, &DocsPane::follow);
        connect(m_view, &PagerView::findAsked, this, [this](bool backward) {
            m_backward = backward;
            m_findEdit->setFocus();
            m_findEdit->selectAll();
        });
        connect(m_view, &PagerView::findStep, this, [this](bool reversed) { step(reversed ? !m_backward : m_backward); });
        connect(m_view, &PagerView::keysAsked, this, [this] { show(m_keysAt); });
        connect(m_view, &PagerView::leave, this, [this] { emit leave(); });
        connect(m_view, &PagerView::countChanged, this, [this] { say(); });
        connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { say(); });
        connect(m_view->verticalScrollBar(), &QScrollBar::rangeChanged, this, [this] { say(); });
        m_status = new QLabel;
        m_status->setContentsMargins(6, 2, 6, 2);
        m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *hint = new QLabel(QStringLiteral("space page \u00b7 / find \u00b7 q console \u00b7 h keys"));
        hint->setContentsMargins(6, 2, 6, 2);
        hint->setEnabled(false);
        auto *foot = new QHBoxLayout;
        foot->setContentsMargins(0, 0, 0, 0);
        foot->addWidget(m_status, 1);
        foot->addWidget(hint);

        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);
        lay->addLayout(top);
        lay->addWidget(m_view, 1);
        lay->addLayout(foot);
        m_body = font();
        m_mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    }

    /* one of the documents, by the word `manual` takes ("" is the manual) */
    void openDoc(const QString &name, const QString &anchor = QString())
    {
        for (int i = 0; i < m_pages.size(); i++)
            if (m_pages.at(i).isDoc && m_pages.at(i).name == name) { show(i, anchor); emit wanted(); return; }
    }
    /* one of the documents at the first heading that holds `needle` */
    void openDocAt(const QString &name, const QString &needle)
    {
        for (int i = 0; i < m_pages.size(); i++) {
            if (!m_pages.at(i).isDoc || m_pages.at(i).name != name) continue;
            show(i);
            int pos = -1;
            for (const Head &h : std::as_const(m_heads))
                if (h.text.contains(needle)) { pos = h.pos; break; }
            if (pos >= 0) m_view->toPosition(pos);
            else m_note = QStringLiteral("no section headed \u201c%1\u201d here").arg(needle.trimmed());
            say();
            emit wanted();
            return;
        }
    }
    void openPage(int i) { if (i >= 0 && i < m_pages.size()) { show(i); emit wanted(); } }
    int pageCount() const { return int(m_pages.size()); }
    int docCount() const { return m_helpAt; }
    int keysPage() const { return m_keysAt; }
    QString pageTitle(int i) const { return m_pages.at(i).title; }

    /* what `more on` caught */
    void output(const QString &text)
    {
        m_pages[m_outAt].text = text;
        m_pages[m_outAt].scroll = 0;
        if (m_at == m_outAt) m_at = -1;          /* the page is another: nothing of the old one is kept */
        show(m_outAt);
        emit wanted();
    }

    /* help on a name, or lookfor on words. The interpreter can be asked only
     * while the REPL waits: asked meanwhile, it is answered at the next prompt. */
    void help(const QString &what)
    {
        const QString w = what.trimmed();
        if (w.isEmpty()) return;
        m_helpEdit->setText(w);
        m_helpWhat = w;
        Page &p = m_pages[m_helpAt];
        if (m_b->tryIdle()) {
            char *t = cozy_gui_help(w.toUtf8().constData());
            m_b->idle.unlock();
            p.text = QStringLiteral("%1 %2\n\n%3").arg(w.contains(QChar(' ')) ? QStringLiteral("lookfor") : QStringLiteral("help"), w,
                                                     t ? QString::fromUtf8(t) : QString());
            free(t);
            m_helpPending = false;
        } else {
            p.text = QStringLiteral("help %1: at the next prompt\n").arg(w);
            m_helpPending = true;
        }
        p.scroll = 0;
        if (m_at == m_helpAt) m_at = -1;
        show(m_helpAt);
        emit wanted();
    }
    void atPrompt() { if (m_helpPending) help(m_helpWhat); }
    void askHelp() { m_helpEdit->setFocus(); m_helpEdit->selectAll(); emit wanted(); }

    /* the look changed (theme, text size): the page is drawn again where it stood */
    void setFonts(const QFont &body, const QFont &mono) { m_body = body; m_mono = mono; redraw(); }
    void redraw()
    {
        if (m_at < 0) return;
        QScrollBar *sb = m_view->verticalScrollBar();
        const double at = sb->maximum() > 0 ? double(sb->value()) / sb->maximum() : 0.0;
        const int i = m_at;
        m_at = -1;
        show(i);
        sb->setValue(qRound(at * sb->maximum()));
    }
    /* the headings' face and colour (the theme's; an empty family and an invalid colour: the text's own) */
    void setHeadLook(const QString &family, const QColor &color) { m_headFamily = family; m_headColor = color; }
    QColor headColor() const { return m_headColor; }
    QString headFamily() const                   /* of the first heading, as drawn (test) */
    {
        for (QTextBlock b = m_view->document()->begin(); b.isValid(); b = b.next())
            if (b.blockFormat().headingLevel() > 0 && b.begin() != b.end())
                return b.begin().fragment().charFormat().fontFamilies().toStringList().value(0);
        return QString();
    }
    void focusText() { m_view->setFocus(); }
    QWidget *textWidget() const { return m_view; }
    /* brought forward by its tab, with nothing asked of it: the manual */
    void broughtForward() { if (m_at < 0) show(0); }

    /* ---- for the test ---- */
    QString title() const { return m_at < 0 ? QString() : m_pages.at(m_at).title; }
    QString text() const { return m_view->toPlainText(); }
    QString status() const { return m_status->text(); }
    QString selected() const { return m_view->textCursor().selectedText(); }
    int at() const { return m_view->verticalScrollBar()->value(); }
    int bottom() const { return m_view->verticalScrollBar()->maximum(); }
    int pageStep() const { return m_view->pageStep(); }
    int lineStep() const { return m_view->lineStep(); }
    QString topLine() const { return m_view->cursorForPosition(QPoint(6, 6)).block().text(); }
    /* For a failure on a platform that cannot be looked at (macOS is CI's):
     * where the view stands, where the layout puts the first heading that
     * holds this text, and what the hit test finds down the left edge. */
    QString probe(const QString &text) const
    {
        int bare = 0, blocks = 0;
        for (QTextBlock b = m_view->document()->begin(); b.isValid(); b = b.next()) { blocks++; if (b.layout()->lineCount() == 0 && b.length() > 1) bare++; }
        QString out = QStringLiteral("[scroll %1 of %2, view %3x%4, %5 of %6 blocks without lines, font %7 %8pt (widget %9 %10pt)")
                          .arg(at()).arg(bottom()).arg(m_view->viewport()->width()).arg(m_view->viewport()->height()).arg(bare).arg(blocks)
                          .arg(m_view->document()->defaultFont().family()).arg(m_view->document()->defaultFont().pointSizeF())
                          .arg(m_view->font().family()).arg(m_view->font().pointSizeF());
        for (const Head &h : m_heads) {
            if (!h.text.contains(text)) continue;
            const QTextBlock b = m_view->document()->findBlock(h.pos);
            const QRectF box = m_view->document()->documentLayout()->blockBoundingRect(b);
            const QTextLayout *lay = b.layout();
            QTextCursor c(m_view->document());
            c.setPosition(h.pos);
            const QRect cr = m_view->cursorRect(c);
            out += QStringLiteral("; heading at %1: box y %2 h %3, layout pos y %4, bounding top %5, %6 lines, line0 y %7 h %8, margins %9/%10, cursor rect y %11 h %12")
                       .arg(h.pos).arg(box.top()).arg(box.height()).arg(lay->position().y()).arg(lay->boundingRect().top()).arg(lay->lineCount())
                       .arg(lay->lineCount() ? lay->lineAt(0).y() : -1).arg(lay->lineCount() ? lay->lineAt(0).height() : -1)
                       .arg(b.blockFormat().topMargin()).arg(b.blockFormat().bottomMargin()).arg(cr.top()).arg(cr.height());
            break;
        }
        out += QStringLiteral("; hit");
        for (int y : { 0, 3, 6, 10, 16, 24, 40 })
            out += QStringLiteral(" y%1=\"%2\"").arg(y).arg(m_view->cursorForPosition(QPoint(6, y)).block().text().left(14));
        return out + QChar(']');
    }
    int headings() const { return int(m_heads.size()); }
    int tocItems() const { int n = 0; for (QTreeWidgetItemIterator it(m_toc); *it; ++it) n++; return n; }
    bool tocOffered() const { return m_tocBtn->isEnabled(); }
    /* the examples that stand on a ground of their own, counted in the document as it is drawn */
    int codeBlocks() const
    {
        int n = 0; bool in = false;
        for (QTextBlock b = m_view->document()->begin(); b.isValid(); b = b.next()) {
            const bool code = b.blockFormat().background().style() != Qt::NoBrush;
            if (code && !in) n++;
            in = code;
        }
        return n;
    }
    /* the pictures the page names: how many were found and drawn, how many were not */
    void pictures(int *drawn, int *missing) const
    {
        *drawn = *missing = 0;
        for (QTextBlock b = m_view->document()->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isImageFormat()) {
                    const QTextImageFormat f = it.fragment().charFormat().toImageFormat();
                    const bool ok = !m_view->document()->resource(QTextDocument::ImageResource, QUrl(f.name())).value<QImage>().isNull();
                    ++*(ok ? drawn : missing);
                }
    }
    void press(const QString &keys)              /* words: a key's name, or the characters themselves */
    {
        static const QHash<QString, int> named = {
            { QStringLiteral("space"), Qt::Key_Space }, { QStringLiteral("enter"), Qt::Key_Return }, { QStringLiteral("esc"), Qt::Key_Escape },
            { QStringLiteral("pgdn"), Qt::Key_PageDown }, { QStringLiteral("pgup"), Qt::Key_PageUp }, { QStringLiteral("home"), Qt::Key_Home },
            { QStringLiteral("end"), Qt::Key_End }, { QStringLiteral("up"), Qt::Key_Up }, { QStringLiteral("down"), Qt::Key_Down },
            { QStringLiteral("bksp"), Qt::Key_Backspace },
        };
        for (const QString &w : keys.split(QChar(' '), Qt::SkipEmptyParts)) {
            if (named.contains(w)) {
                QKeyEvent ev(QEvent::KeyPress, named.value(w), Qt::NoModifier, w == QStringLiteral("space") ? QStringLiteral(" ") : QString());
                m_view->pagerKey(&ev);
            } else if (w.startsWith(QStringLiteral("C-")) && w.size() == 3) {
                QKeyEvent ev(QEvent::KeyPress, w.at(2).toUpper().unicode(), EDIT_MOD);
                m_view->pagerKey(&ev);
            } else for (QChar ch : w) {
                QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
                m_view->pagerKey(&ev);
            }
        }
    }
    void typeFind(const QString &pat) { m_findEdit->setText(pat); emit m_findEdit->textEdited(pat); }
    void findKey(const QString &k)               /* in the Find box: enter, back (Shift-Enter), esc */
    {
        QKeyEvent ev(QEvent::KeyPress, k == QStringLiteral("esc") ? Qt::Key_Escape : Qt::Key_Return,
                     k == QStringLiteral("back") ? Qt::ShiftModifier : Qt::NoModifier);
        QCoreApplication::sendEvent(m_findEdit, &ev);
    }
    bool goHeading(const QString &t)
    {
        for (QTreeWidgetItemIterator it(m_toc); *it; ++it)
            if ((*it)->text(0) == t) { emit m_toc->itemClicked(*it, 0); return true; }
        return false;
    }
    void click(const QString &url) { follow(QUrl(url)); }

signals:
    void wanted();               /* something asked for this pane: bring it forward */
    void leave();                /* q: back to the console */

private:
    struct Page { QString name, file, title; bool isDoc; QString text; int scroll; };
    struct Head { int pos; QString text; };

    /* Shift-Enter and Esc in the Find box */
    class FindEdit : public QLineEdit {
    public:
        std::function<void()> onBack, onEscape;
    protected:
        void keyPressEvent(QKeyEvent *e) override
        {
            if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && (e->modifiers() & Qt::ShiftModifier)) { if (onBack) onBack(); return; }
            if (e->key() == Qt::Key_Escape) { if (onEscape) onEscape(); return; }
            QLineEdit::keyPressEvent(e);
        }
    };

    void show(int i, const QString &anchor = QString())
    {
        if (i < 0 || i >= m_pages.size()) return;
        if (m_at >= 0) m_pages[m_at].scroll = m_view->verticalScrollBar()->value();
        if (i != m_at) {
            m_at = i;
            { QSignalBlocker bl(m_which); m_which->setCurrentIndex(i); }
            load();
        }
        if (!anchor.isEmpty()) jump(anchor);
        say();
    }

    void load()
    {
        Page &p = m_pages[m_at];
        m_heads.clear(); m_slugs.clear(); m_toc->clear();
        m_view->plain = !p.isDoc;
        m_view->setExtraSelections({});
        if (p.isDoc) {
            size_t len = 0;
            char *t = cozy_gui_doc(p.name.toUtf8().constData(), &len);
            m_view->document()->clear();
            m_view->document()->setDefaultFont(m_body);
            if (t) { m_view->setMarkdown(QString::fromUtf8(t, qsizetype(len))); dress(); }
            else m_view->setPlainText(QStringLiteral("%1 was not found: beside cozy-qt, in ../share/cozy from it (make install puts it there), "
                                                     "or in the working folder.\n").arg(p.file));
            free(t);
        } else {
            m_view->document()->clear();
            m_view->document()->setDefaultFont(m_mono);
            m_view->setPlainText(p.text.isEmpty() ? QString() : p.text);
        }
        /* laid out whole, now: the scroll bar's range is the document's, so
         * the bottom is the bottom and a remembered place is a place */
        (void)m_view->document()->documentLayout()->documentSize();
        m_view->verticalScrollBar()->setValue(p.scroll);
        tocShown();
        refind();
        m_matchAt = -1;
    }

    /* after the Markdown is in: list the headings, and set the examples on a ground of their own */
    void dress()
    {
        QTextDocument *doc = m_view->document();
        const QColor ground = palette().color(QPalette::AlternateBase);
        QTreeWidgetItem *open[7] = {};
        QHash<QString, int> seen;
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            const QTextBlockFormat bf = b.blockFormat();
            const int lvl = bf.headingLevel();
            if (lvl > 0) {
                const QString t = b.text().trimmed();
                m_heads.append({ b.position(), t });
                if (!m_headFamily.isEmpty() || m_headColor.isValid()) {
                    QTextCharFormat hf;
                    if (!m_headFamily.isEmpty()) { hf.setFontFamilies({ m_headFamily }); hf.setFontWeight(QFont::Normal); }   /* (the face has one weight) */
                    if (m_headColor.isValid()) hf.setForeground(m_headColor);
                    QTextCursor hc(b);
                    hc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                    hc.mergeCharFormat(hf);
                }
                QString slug;
                for (QChar ch : t.toLower()) {
                    if (ch.isLetterOrNumber() || ch == QChar('_') || ch == QChar('-')) slug += ch;
                    else if (ch == QChar(' ')) slug += QChar('-');
                }
                const int k = seen[slug]++;
                m_slugs.insert(k ? QStringLiteral("%1-%2").arg(slug).arg(k) : slug, b.position());
                if (lvl <= 3) {
                    QTreeWidgetItem *parent = nullptr;
                    for (int l = lvl - 1; l >= 1 && !parent; l--) parent = open[l];
                    auto *it = parent ? new QTreeWidgetItem(parent, { t }) : new QTreeWidgetItem(m_toc, { t });
                    it->setData(0, Qt::UserRole, b.position());
                    open[lvl] = it;
                    for (int l = lvl + 1; l < 7; l++) open[l] = nullptr;
                }
            } else if (bf.hasProperty(QTextFormat::BlockCodeFence) || bf.hasProperty(QTextFormat::BlockCodeLanguage)) {
                QTextBlockFormat nf;
                nf.setBackground(ground);
                QTextCursor c(b);
                c.mergeBlockFormat(nf);
            }
        }
        /* a book's one title holds everything: open it, so the chapters show */
        if (m_toc->topLevelItemCount() <= 2) m_toc->expandToDepth(0);
    }

    void tocShown() { m_tocBtn->setEnabled(m_at >= 0 && m_pages.at(m_at).isDoc && !m_heads.isEmpty()); }

    void jump(const QString &anchor)
    {
        auto it = m_slugs.constFind(anchor.toLower());
        if (it != m_slugs.constEnd()) m_view->toPosition(it.value());
        else m_note = QStringLiteral("no heading \u201c%1\u201d here").arg(anchor);
    }

    /* a link: a heading of this page, another of the documents, or the world's */
    void follow(const QUrl &u)
    {
        m_note.clear();
        if (!u.scheme().isEmpty() && u.scheme() != QStringLiteral("file")) {
            if (!QDesktopServices::openUrl(u)) m_note = QStringLiteral("could not open %1").arg(u.toString());
            say();
            return;
        }
        const QString file = QFileInfo(u.path()).fileName();
        if (file.isEmpty()) { jump(u.fragment()); say(); return; }
        for (int i = 0; i < m_pages.size(); i++)
            if (m_pages.at(i).isDoc && m_pages.at(i).file == file) { show(i, u.fragment()); return; }
        m_note = QStringLiteral("%1 is not one of the documents here").arg(u.path());
        say();
    }

    /* ---- find ---- */
    void refind()
    {
        m_matches.clear();
        m_note.clear();
        const QString pat = m_findEdit->text();
        m_patLen = int(pat.size());
        QList<QTextEdit::ExtraSelection> sel;
        if (!pat.isEmpty()) {
            QTextDocument::FindFlags fl;
            if (pat != pat.toLower()) fl |= QTextDocument::FindCaseSensitively;
            QTextEdit::ExtraSelection x;
            x.format.setBackground(QColor(244, 166, 58, 110));       /* ember, thin */
            for (QTextCursor c = m_view->document()->find(pat, 0, fl); !c.isNull(); c = m_view->document()->find(pat, c, fl)) {
                m_matches.append(c.selectionStart());
                if (sel.size() < 4000) { x.cursor = c; sel.append(x); }
            }
        }
        m_view->setExtraSelections(sel);
    }
    /* to the next match (backward: the one before). The first step after a
     * new pattern starts from what is on screen, as less does. */
    void step(bool backward)
    {
        m_note.clear();
        const int n = int(m_matches.size());
        if (m_patLen == 0) { say(); return; }
        if (n == 0) { m_matchAt = -1; m_note = QStringLiteral("not found"); say(); return; }
        if (m_matchAt < 0) {
            const int top = m_view->cursorForPosition(QPoint(6, 6)).position();
            int k = int(std::lower_bound(m_matches.begin(), m_matches.end(), top) - m_matches.begin());
            if (backward) k = k - 1;
            if (k < 0 || k >= n) { k = backward ? n - 1 : 0; m_note = backward ? QStringLiteral("from the bottom") : QStringLiteral("from the top"); }
            m_matchAt = k;
        } else {
            int k = m_matchAt + (backward ? -1 : 1);
            if (k < 0)  { k = n - 1; m_note = QStringLiteral("from the bottom"); }
            if (k >= n) { k = 0;     m_note = QStringLiteral("from the top"); }
            m_matchAt = k;
        }
        QTextCursor c(m_view->document());
        c.setPosition(m_matches.at(m_matchAt));
        c.setPosition(m_matches.at(m_matchAt) + m_patLen, QTextCursor::KeepAnchor);
        m_view->setTextCursor(c);
        m_view->toPosition(m_matches.at(m_matchAt));
        say();
    }

    /* the line under the text: where this is, as less's prompt says it */
    void say()
    {
        if (m_at < 0) { m_status->clear(); return; }
        QStringList parts{ m_pages.at(m_at).title };
        QScrollBar *sb = m_view->verticalScrollBar();
        if (!m_heads.isEmpty()) {
            const int top = m_view->cursorForPosition(QPoint(6, 6)).position();
            int k = -1;
            for (int lo = 0, hi = int(m_heads.size()) - 1; lo <= hi; ) {
                const int mid = (lo + hi) / 2;
                if (m_heads.at(mid).pos <= top) { k = mid; lo = mid + 1; } else hi = mid - 1;
            }
            if (k >= 0) parts.append(m_heads.at(k).text);
        }
        parts.append(sb->maximum() <= 0 ? QStringLiteral("all") : sb->value() >= sb->maximum() ? QStringLiteral("end")
                     : QStringLiteral("%1%").arg(int(100.0 * sb->value() / sb->maximum())));
        if (m_patLen > 0 && m_matchAt >= 0) parts.append(QStringLiteral("match %1 of %2").arg(m_matchAt + 1).arg(m_matches.size()));
        if (!m_note.isEmpty()) parts.append(m_note);
        if (!m_view->count().isEmpty()) parts.append(QStringLiteral(":%1").arg(m_view->count()));
        m_status->setText(parts.join(QStringLiteral(" \u00b7 ")));
    }

    Bridge       *m_b;
    QVector<Page> m_pages;
    int           m_at = -1, m_helpAt = 0, m_outAt = 0, m_keysAt = 0;
    QComboBox    *m_which{};
    QToolButton  *m_tocBtn{};
    QLineEdit    *m_helpEdit{};
    FindEdit     *m_findEdit{};
    QTreeWidget  *m_toc{};
    PagerView    *m_view{};
    QLabel       *m_status{};
    QFont         m_body, m_mono;
    QVector<Head> m_heads;
    QHash<QString, int> m_slugs;
    QVector<int>  m_matches;
    int           m_matchAt = -1, m_patLen = 0;
    bool          m_backward = false, m_helpPending = false;
    QString       m_helpWhat, m_note, m_headFamily;
    QColor        m_headColor;
};

/* ================= the Packages pane: packeur's list, as a list ==============
 * What packeur draws on a terminal: the packages on offer, with a box for
 * each that says whether it is loaded. The pane loads nothing itself. A box
 * ticked types load("name") at the prompt and a box cleared types
 * clear("label"), as its user would; the list is read from the session again
 * at the next prompt. So the boxes say what is so, and a load that failed
 * leaves its box empty. */

class PackagesPane : public QWidget {
    Q_OBJECT
public:
    struct Row { QString name, label, about; bool loaded; int names; };
    QWidget *list() const { return m_list; }

    PackagesPane()
    {
        m_filter = new QLineEdit;
        m_filter->setPlaceholderText(QStringLiteral("filter: a word of the name or the description"));
        m_filter->setClearButtonEnabled(true);
        connect(m_filter, &QLineEdit::textChanged, this, [this] { applyFilter(); });

        m_list = new QTreeWidget;
        m_list->setRootIsDecorated(false);
        m_list->setUniformRowHeights(true);
        m_list->setHeaderLabels({ QStringLiteral("Package"), QStringLiteral("Names"), QStringLiteral("What it is") });
        m_list->header()->setStretchLastSection(true);
        connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int col) {
            if (m_building || col != 0) return;
            const int k = it->data(0, Qt::UserRole).toInt();
            if (k < 0 || k >= m_rows.size()) return;
            const bool want = it->checkState(0) == Qt::Checked;
            if (want != m_rows.at(k).loaded) emit asked(m_rows.at(k).name, m_rows.at(k).label, want);
        });
        connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it, int) {
            const int k = it->data(0, Qt::UserRole).toInt();
            if (k >= 0 && k < m_rows.size()) emit read(m_rows.at(k).name);
        });
        connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { buttons(); });

        m_toggle = new QToolButton;
        connect(m_toggle, &QToolButton::clicked, this, [this] {
            if (const Row *r = current()) emit asked(r->name, r->label, !r->loaded);
        });
        m_book = new QToolButton;
        m_book->setText(QStringLiteral("In the book"));
        m_book->setToolTip(QStringLiteral("this package's section of the Packages book (a double-click does the same)"));
        connect(m_book, &QToolButton::clicked, this, [this] { if (const Row *r = current()) emit read(r->name); });
        m_help = new QToolButton;
        m_help->setText(QStringLiteral("Its names"));
        m_help->setToolTip(QStringLiteral("what help says of a loaded package: its names, a line each"));
        connect(m_help, &QToolButton::clicked, this, [this] { if (const Row *r = current()) emit names(r->name); });
        m_note = new QLabel;
        m_note->setContentsMargins(6, 2, 6, 2);
        m_about = new QLabel;                    /* the chosen one's description in full: the column cuts it */
        m_about->setContentsMargins(6, 3, 6, 1);
        m_about->setWordWrap(true);
        m_about->setTextInteractionFlags(Qt::TextSelectableByMouse);

        auto *bar = new QHBoxLayout;
        bar->setContentsMargins(4, 3, 4, 3);
        bar->addWidget(m_toggle);
        bar->addWidget(m_book);
        bar->addWidget(m_help);
        bar->addStretch(1);
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);
        lay->addWidget(m_filter);
        lay->addWidget(m_list, 1);
        lay->addWidget(m_about);
        lay->addLayout(bar);
        lay->addWidget(m_note);
        buttons();
    }

    /* the session's answer, at a prompt */
    void refresh(const QVector<Row> &rows)
    {
        const int at = m_list->verticalScrollBar()->value();
        const Row *cur = current();
        const QString was = cur ? cur->name : QString();
        m_building = true;
        m_builds++;
        m_rows = rows;
        m_list->clear();
        QTreeWidgetItem *again = nullptr;
        int loaded = 0;
        for (int k = 0; k < m_rows.size(); k++) {
            const Row &r = m_rows.at(k);
            auto *it = new QTreeWidgetItem(m_list, { r.name, r.loaded ? QString::number(r.names) : QString(), r.about });
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(0, r.loaded ? Qt::Checked : Qt::Unchecked);
            it->setData(0, Qt::UserRole, k);
            it->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            it->setToolTip(0, r.loaded ? QStringLiteral("loaded from %1: %2 of its names are in the workspace").arg(r.label).arg(r.names)
                                       : QStringLiteral("tick to type load(\"%1\") at the prompt").arg(r.name));
            it->setToolTip(2, r.about);
            if (r.loaded) { QFont f = it->font(0); f.setBold(true); it->setFont(0, f); loaded++; }
            if (r.name == was) again = it;
        }
        m_building = false;
        fit();
        applyFilter();
        if (again) m_list->setCurrentItem(again);
        m_list->verticalScrollBar()->setValue(at);
        m_note->setText(m_rows.isEmpty() ? QStringLiteral("no packages directory was found")
                                         : QStringLiteral("%1 packages, %2 loaded").arg(m_rows.size()).arg(loaded));
        buttons();
    }
    /* The columns as wide as their widest cell or their heading, whichever
     * is wider. After the list changes, and after the theme does: a theme
     * changes the heading's face and padding, and so what it needs. */
    void fit()
    {
        fitColumns(m_list);
    }
    /* The box was not the user's to change just now: put every box back to
     * what is so, and say why. In place, and never by making the list again:
     * this runs inside the box's own "changed" signal, where Qt is still at
     * work on the item, and making the list again frees the item under it
     * (0.2.13 to 0.2.18 did; it was read after it was freed). */
    void refuse(const QString &why)
    {
        for (int i = 0; i < m_list->topLevelItemCount(); i++) {
            QTreeWidgetItem *it = m_list->topLevelItem(i);
            it->setCheckState(0, m_rows.at(it->data(0, Qt::UserRole).toInt()).loaded ? Qt::Checked : Qt::Unchecked);
        }
        m_note->setText(why);
    }

    /* ---- for the test ---- */
    const QVector<Row> &rows() const { return m_rows; }
    int builds() const { return m_builds; }      /* how often the list was made again */
    QString note() const { return m_note->text(); }
    QString about() const { return m_about->isHidden() ? QString() : m_about->text(); }
    int shown() const { int n = 0; for (int i = 0; i < m_list->topLevelItemCount(); i++) n += !m_list->topLevelItem(i)->isHidden(); return n; }
    void typeFilter(const QString &t) { m_filter->setText(t); }
    QTreeWidgetItem *itemOf(const QString &name) const
    {
        for (int i = 0; i < m_list->topLevelItemCount(); i++)
            if (m_list->topLevelItem(i)->text(0) == name) return m_list->topLevelItem(i);
        return nullptr;
    }
    bool ticked(const QString &name) const { QTreeWidgetItem *it = itemOf(name); return it && it->checkState(0) == Qt::Checked; }
    bool click(const QString &name)              /* the box, as a click changes it */
    {
        QTreeWidgetItem *it = itemOf(name);
        if (!it) return false;
        it->setCheckState(0, it->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        return true;
    }
    bool open(const QString &name) { QTreeWidgetItem *it = itemOf(name); if (it) emit m_list->itemDoubleClicked(it, 0); return it != nullptr; }
    bool select(const QString &name) { QTreeWidgetItem *it = itemOf(name); if (it) m_list->setCurrentItem(it); return it != nullptr; }
    bool scrollTo(const QString &name) { QTreeWidgetItem *it = itemOf(name); if (it) m_list->scrollToItem(it, QAbstractItemView::PositionAtTop); return it != nullptr; }
    QString topName() const { QTreeWidgetItem *it = m_list->itemAt(QPoint(4, 4)); return it ? it->text(0) : QString(); }
    QString toggleText() const { return m_toggle->text(); }
    bool canToggle() const { return m_toggle->isEnabled(); }
    bool canNames() const { return m_help->isEnabled(); }
    void pressToggle() { m_toggle->click(); }
    void pressNames() { m_help->click(); }

signals:
    void asked(const QString &name, const QString &label, bool load);   /* a box was changed */
    void read(const QString &name);              /* its section of the book */
    void names(const QString &name);             /* help on it */

private:
    const Row *current() const
    {
        QTreeWidgetItem *it = m_list->currentItem();
        const int k = it ? it->data(0, Qt::UserRole).toInt() : -1;
        return k >= 0 && k < m_rows.size() ? &m_rows.at(k) : nullptr;
    }
    void buttons()
    {
        const Row *r = current();
        m_toggle->setText(r && r->loaded ? QStringLiteral("Unload") : QStringLiteral("Load"));
        m_toggle->setEnabled(r != nullptr);
        m_book->setEnabled(r != nullptr);
        m_help->setEnabled(r && r->loaded);
        m_about->setText(r ? QStringLiteral("%1: %2").arg(r->name, r->about.isEmpty() ? QStringLiteral("(its file does not say what it is)") : r->about) : QString());
        m_about->setVisible(r != nullptr);
    }
    /* every word typed must be in the name or the description */
    void applyFilter()
    {
        const QStringList words = m_filter->text().split(QChar(' '), Qt::SkipEmptyParts);
        for (int i = 0; i < m_list->topLevelItemCount(); i++) {
            QTreeWidgetItem *it = m_list->topLevelItem(i);
            bool all = true;
            for (const QString &w : words)
                all = all && (it->text(0).contains(w, Qt::CaseInsensitive) || it->text(2).contains(w, Qt::CaseInsensitive));
            it->setHidden(!all);
        }
    }

    QLineEdit    *m_filter{};
    QTreeWidget  *m_list{};
    QToolButton  *m_toggle{}, *m_book{}, *m_help{};
    QLabel       *m_note{}, *m_about{};
    QVector<Row>  m_rows;
    bool          m_building = false;
    int           m_builds = 0;
};

/* ================= the editor ================================================
 * A place to write a script and run it: buffers in tabs, each a plain text
 * editor with line numbers, the language's colours and an indent that
 * follows the line above. Two things set it apart from a text box.
 *
 * EVERY KEY IS A BINDING. What a key does is looked up in a key map: a
 * table from a key, or a prefix and a key (Ctrl+X Ctrl+S), to one of the
 * commands below. Two maps are built in, Notepad++'s and MicroEMACS's, and
 * a file of the user's changes one line at a time (KeyMap::fromFile). Keys
 * the map does not name do what Qt's editor does with them.
 *
 * IT RUNS NOTHING. Run types run("file") at the prompt; running lines
 * hands them to the console as a paste would. The REPL does the rest. */

/* The MicroEMACS map lives on the Control key, which Qt on a Mac calls
 * Meta: there the map's "Ctrl+" is written "Meta+" when the map is made.
 * A test's script presses the keys as the map is written here, on every
 * platform, so under --test the map is left as written. (That leaves the
 * three lines that make the exchange untested anywhere: KNOWN_LIMITATIONS.) */
static bool g_keysAsWritten = false;

struct EdCommand { const char *id; const char *what; };
static const EdCommand ED_COMMANDS[] = {
    { "new",            "a new, empty buffer" },
    { "open",           "open a file" },
    { "save",           "save the buffer" },
    { "save-as",        "save it under another name" },
    { "close",          "close the buffer" },
    { "next-buffer",    "the next buffer" },
    { "prev-buffer",    "the buffer before" },
    { "run",            "save the buffer and run it" },
    { "run-lines",      "run the selected lines, or this line and move to the next" },
    { "undo",           "undo" },
    { "redo",           "redo" },
    { "cut",            "cut the selection (kill the region)" },
    { "copy",           "copy the selection" },
    { "paste",          "paste (yank)" },
    { "select-all",     "select everything" },
    { "duplicate-line", "duplicate the line, or the selected lines" },
    { "delete-line",    "delete the line, or the selected lines" },
    { "move-line-up",   "move the line, or the selected lines, up one" },
    { "move-line-down", "move them down one" },
    { "comment",        "comment the lines, or uncomment them if all are comments" },
    { "indent",         "indent the selected lines; with none, to the next stop" },
    { "unindent",       "take one indent off the line, or the selected lines" },
    { "left",           "back a character" },
    { "right",          "forward a character" },
    { "up",             "up a line" },
    { "down",           "down a line" },
    { "word-left",      "back a word" },
    { "word-right",     "forward a word" },
    { "line-start",     "the start of the line (its first non-blank, then column 1)" },
    { "line-end",       "the end of the line" },
    { "page-up",        "up a page" },
    { "page-down",      "down a page" },
    { "top",            "the top of the buffer" },
    { "bottom",         "the bottom of the buffer" },
    { "goto-line",      "go to a line by its number" },
    { "set-mark",       "set the mark here: movement selects from it" },
    { "swap-mark",      "exchange the cursor and the mark" },
    { "kill-line",      "kill to the end of the line (at the end: the line break)" },
    { "kill-word",      "kill the word after the cursor" },
    { "kill-word-back", "kill the word before the cursor" },
    { "delete-char",    "delete the character under the cursor" },
    { "open-line",      "open a line: break here and stay" },
    { "transpose",      "exchange the two characters around the cursor" },
    { "recenter",       "bring the cursor's line to the middle of the view" },
    { "quit",           "abandon: a prefix typed, a search, the mark, the selection" },
    { "find",           "find, forward, as you type" },
    { "find-back",      "find, backward" },
    { "find-next",      "the next match" },
    { "find-prev",      "the match before" },
    { "replace",        "find and replace" },
    { "help",           "help on the name at the cursor" },
    { "console",        "to the console" },
};
static const int ED_NCOMMANDS = int(sizeof ED_COMMANDS / sizeof *ED_COMMANDS);

/* A key map: sequence -> command. A sequence is one key or two ("Ctrl+X
 * Ctrl+S"), each written as Qt writes keys, portably. */
class KeyMap {
public:
    static QStringList presets() { return { QStringLiteral("notepad++"), QStringLiteral("microemacs") }; }
    KeyMap() : m_preset(QStringLiteral("notepad++")), m_cmd(presetTable(m_preset)) { }

    QString preset() const { return m_preset; }
    /* The map in use. Each map keeps the keys that were changed in it:
     * going to the other one and coming back loses nothing (since 0.2.17;
     * before, choosing a map put it back as it came). */
    void setPreset(const QString &name)
    {
        const QString to = presets().contains(name) ? name : QStringLiteral("notepad++");
        m_kept.insert(m_preset, m_cmd);          /* (the map in use named again: put by and taken back, as it was) */
        m_preset = to;
        m_cmd = m_kept.contains(to) ? m_kept.take(to) : presetTable(to);
    }
    /* the map in use, as it came */
    void restoreOwn() { m_cmd = presetTable(m_preset); }
    static bool isCommand(const QString &id)
    {
        for (int i = 0; i < ED_NCOMMANDS; i++) if (id == QLatin1String(ED_COMMANDS[i].id)) return true;
        return false;
    }
    QStringList keysOf(const QString &cmd) const { return m_cmd.keys(cmd); }
    bool changed() const { return m_cmd != presetTable(m_preset); }
    QString commandFor(const QString &seq) const { return m_cmd.value(seq); }
    bool isPrefix(const QString &chord) const
    {
        const QString p = chord + QChar(' ');
        for (auto it = m_cmd.constBegin(); it != m_cmd.constEnd(); ++it) if (it.key().startsWith(p)) return true;
        return false;
    }
    /* These keys, and no others, for this command. A key is taken from
     * whatever had it; a key that is another binding's prefix (or has one
     * for its own) takes that binding with it. Returns what was displaced. */
    QStringList bind(const QString &cmd, const QStringList &keys) { return bindIn(m_cmd, cmd, keys); }
    static QStringList bindIn(QMap<QString, QString> &table, const QString &cmd, const QStringList &keys)
    {
        QStringList gone;
        for (const QString &k : table.keys(cmd)) table.remove(k);
        for (const QString &k : keys) {
            const QString first = k.section(QChar(' '), 0, 0);
            for (const QString &other : table.keys()) {
                const bool clash = other == k || other.startsWith(k + QChar(' ')) || (k.contains(QChar(' ')) && other == first);
                if (clash) { gone.append(QStringLiteral("%1 (was %2)").arg(other, table.value(other))); table.remove(other); }
            }
            table.insert(k, cmd);
        }
        return gone;
    }

    /* The two maps side by side, a line a command, as a table for the
     * manual (cozy-qt --keys; MANUAL.md's copy is compared with it in make
     * test). The keys as written here: on a Mac the MicroEMACS map's Ctrl
     * is the Control key, which Qt writes Meta. */
    static QString table()
    {
        const QMap<QString, QString> a = presetTable(QStringLiteral("notepad++"), true), b = presetTable(QStringLiteral("microemacs"), true);
        auto cell = [](QStringList k) { k.sort(); for (QString &x : k) x = QChar('`') + x + QChar('`'); return k.join(QStringLiteral(", ")); };
        QString out = QStringLiteral("| Command | Notepad++ | MicroEMACS | Does |\n|---|---|---|---|\n");
        for (int i = 0; i < ED_NCOMMANDS; i++) {
            const QString id = QString::fromLatin1(ED_COMMANDS[i].id);
            out += QStringLiteral("| `%1` | %2 | %3 | %4 |\n").arg(id, cell(a.keys(id)), cell(b.keys(id)), QString::fromLatin1(ED_COMMANDS[i].what));
        }
        return out;
    }
    /* "ctrl+x ctrl+s" -> "Ctrl+X Ctrl+S"; empty if it is not one or two keys */
    static QString normalize(const QString &typed)
    {
        const QStringList chords = typed.simplified().split(QChar(' '), Qt::SkipEmptyParts);
        if (chords.isEmpty() || chords.size() > 2) return QString();
        QStringList out;
        for (const QString &c : chords) {
            const QKeySequence ks = QKeySequence::fromString(c, QKeySequence::PortableText);
            if (ks.count() != 1 || ks[0].key() == Qt::Key_unknown || ks[0].key() == 0) return QString();
            out.append(ks.toString(QKeySequence::PortableText));
        }
        return out.join(QChar(' '));
    }
    /* Why a sequence cannot be bound, or nothing. A printable key with no
     * Ctrl, Alt or Meta is typing wherever it comes first: the editor never
     * looks it up, so a command given it would have a key that does nothing. */
    static QString unusable(const QString &seq)
    {
        const QKeySequence ks = QKeySequence::fromString(seq.section(QChar(' '), 0, 0), QKeySequence::PortableText);
        if (ks.count() != 1) return QStringLiteral("not a key");
        const int key = ks[0].key();
        if (key >= 0x20 && key <= 0x7e && !(ks[0].keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
            return QStringLiteral("types a character: give it Ctrl or Alt, or put a prefix before it");
        return QString();
    }
    /* the key an event is, as the map writes it; empty for a modifier alone */
    static QString chordOf(const QKeyEvent *e)
    {
        int key = e->key();
        if (key == 0 || key == Qt::Key_unknown || key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Meta ||
            key == Qt::Key_Alt || key == Qt::Key_AltGr || key == Qt::Key_CapsLock || key == Qt::Key_NumLock)
            return QString();
        Qt::KeyboardModifiers m = e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier);
        if (key == Qt::Key_Backtab) { key = Qt::Key_Tab; m |= Qt::ShiftModifier; }
        /* a symbol reached with Shift is that symbol: Alt+< , not Alt+Shift+< */
        if (key >= 0x21 && key <= 0x7e && !(key >= Qt::Key_A && key <= Qt::Key_Z) && !(key >= Qt::Key_0 && key <= Qt::Key_9))
            m &= ~Qt::KeyboardModifiers(Qt::ShiftModifier);
        return QKeySequence(QKeyCombination(m, Qt::Key(key))).toString(QKeySequence::PortableText);
    }
    /* typing, and not a key to look up: a printable character with no Ctrl, Alt or Meta */
    static bool isTyping(const QKeyEvent *e)
    {
        if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return false;
        return !e->text().isEmpty() && e->text().at(0).isPrint();
    }

    /* The file: the map in use, then one line for each command whose keys
     * are not that map's own; then, under its name in brackets, the same
     * for a map that is not in use but has keys of yours in it.
     *     map = microemacs
     *     save = Ctrl+X Ctrl+S, F2
     *     duplicate-line =            (no key at all)
     *
     *     [notepad++]
     *     comment = Ctrl+J */
    QString toFile() const
    {
        QString out = QStringLiteral(
            "# The editor's keys (cozy --cute). One line a command:  command = key, key ...\n"
            "# A key is written as Qt writes it (Ctrl+S, Alt+F, F5, Shift+Tab); two in a row\n"
            "# (Ctrl+X Ctrl+S) are a prefix and a key. A command with nothing after the =\n"
            "# has no key. The lines after \"map =\" change the map in use; every other\n"
            "# command keeps that map's keys. Lines under a [name] are your changes to a\n"
            "# map that is not in use now. The maps: notepad++, microemacs.\n\n");
        out += QStringLiteral("map = %1\n").arg(m_preset) + differences(m_preset, m_cmd);
        for (const QString &p : presets()) {
            if (p == m_preset || !m_kept.contains(p)) continue;
            const QString d = differences(p, m_kept.value(p));
            if (!d.isEmpty()) out += QStringLiteral("\n[%1]\n").arg(p) + d;
        }
        return out;
    }
    static QString differences(const QString &preset, const QMap<QString, QString> &table)
    {
        QString out;
        const QMap<QString, QString> base = presetTable(preset);
        for (int i = 0; i < ED_NCOMMANDS; i++) {
            const QString id = QString::fromLatin1(ED_COMMANDS[i].id);
            QStringList mine = table.keys(id), theirs = base.keys(id);
            mine.sort(); theirs.sort();
            if (mine != theirs) out += QStringLiteral("%1 = %2\n").arg(id, mine.join(QStringLiteral(", ")));
        }
        return out;
    }
    /* Reads such a file: the map it describes, and in `bad` the lines that
     * could not be used, each with why; the rest are applied. */
    static KeyMap fromFile(const QString &text, QStringList *bad) { KeyMap m; *bad = m.read(text); return m; }
private:
    /* (into a map as it is made, which is why fromFile is the way in) */
    QStringList read(const QString &text)
    {
        QStringList bad;
        QString into = m_preset;                 /* the map the lines being read belong to; empty under a [name] that is no map */
        int n = 0;
        for (QString line : text.split(QChar('\n'))) {
            n++;
            const int hash = int(line.indexOf(QChar('#')));
            if (hash >= 0) line.truncate(hash);
            line = line.trimmed();
            if (line.isEmpty()) continue;
            if (line.startsWith(QChar('[')) && line.endsWith(QChar(']'))) {
                into = line.mid(1, line.size() - 2).trimmed();
                if (!presets().contains(into)) {
                    bad.append(QStringLiteral("line %1: no map called \"%2\" (notepad++, microemacs); the lines under it are not used").arg(n).arg(into));
                    into.clear();
                } else if (!m_kept.contains(into)) m_kept.insert(into, presetTable(into));      /* (named twice: the second adds to the first) */
                continue;
            }
            const int eq = int(line.indexOf(QChar('=')));
            if (eq < 0) { bad.append(QStringLiteral("line %1: no = in \"%2\"").arg(n).arg(line)); continue; }
            const QString name = line.left(eq).trimmed(), rest = line.mid(eq + 1).trimmed();
            if (name == QStringLiteral("map")) {
                if (presets().contains(rest)) { setPreset(rest); into = m_preset; }
                else bad.append(QStringLiteral("line %1: no map called \"%2\" (notepad++, microemacs)").arg(n).arg(rest));
                continue;
            }
            if (into.isEmpty()) continue;
            if (!isCommand(name)) { bad.append(QStringLiteral("line %1: no command called \"%2\"").arg(n).arg(name)); continue; }
            QStringList keys; bool ok = true;
            for (const QString &k : rest.split(QChar(','), Qt::SkipEmptyParts)) {
                const QString norm = normalize(k);
                if (norm.isEmpty()) { bad.append(QStringLiteral("line %1: \"%2\" is not a key, or a prefix and a key").arg(n).arg(k.trimmed())); ok = false; }
                else if (!unusable(norm).isEmpty()) { bad.append(QStringLiteral("line %1: %2 %3").arg(n).arg(norm, unusable(norm))); ok = false; }
                else keys.append(norm);
            }
            if (ok) bindIn(into == m_preset ? m_cmd : m_kept[into], name, keys);
        }
        return bad;
    }

    static QMap<QString, QString> presetTable(const QString &name, bool asWritten = false)
    {
        struct B { const char *cmd, *keys; };
        static const B npp[] = {
            { "new", "Ctrl+N" }, { "open", "Ctrl+O" }, { "save", "Ctrl+S" }, { "save-as", "Ctrl+Alt+S" }, { "close", "Ctrl+W" },
            { "next-buffer", "Ctrl+Tab, Ctrl+PgDown" }, { "prev-buffer", "Ctrl+Shift+Tab, Ctrl+PgUp" },
            { "run", "F5" }, { "run-lines", "Ctrl+Return, F9" },
            { "undo", "Ctrl+Z" }, { "redo", "Ctrl+Y, Ctrl+Shift+Z" }, { "cut", "Ctrl+X" }, { "copy", "Ctrl+C" }, { "paste", "Ctrl+V" },
            { "select-all", "Ctrl+A" }, { "duplicate-line", "Ctrl+D" }, { "delete-line", "Ctrl+L" },
            { "move-line-up", "Ctrl+Shift+Up" }, { "move-line-down", "Ctrl+Shift+Down" }, { "comment", "Ctrl+Q, Ctrl+/" },
            { "indent", "Tab" }, { "unindent", "Shift+Tab" }, { "line-start", "Home" },
            { "goto-line", "Ctrl+G" }, { "find", "Ctrl+F" }, { "find-next", "F3" }, { "find-prev", "Shift+F3" }, { "replace", "Ctrl+H" },
            { "quit", "Esc" }, { "help", "F1" }, { "console", "F12" },
        };
        static const B uemacs[] = {
            { "new", "Ctrl+X Ctrl+N" }, { "open", "Ctrl+X Ctrl+F" }, { "save", "Ctrl+X Ctrl+S" }, { "save-as", "Ctrl+X Ctrl+W" },
            { "close", "Ctrl+X K" }, { "next-buffer", "Ctrl+X X, Ctrl+X B" }, { "prev-buffer", "Ctrl+X P" },
            { "run", "F5, Ctrl+C Ctrl+C" }, { "run-lines", "Ctrl+Return, Ctrl+C Ctrl+R" },
            { "undo", "Ctrl+_, Ctrl+X U, Ctrl+/" }, { "redo", "Alt+_" },
            { "cut", "Ctrl+W" }, { "copy", "Alt+W" }, { "paste", "Ctrl+Y" }, { "select-all", "Ctrl+X H" },
            { "move-line-up", "Alt+Up" }, { "move-line-down", "Alt+Down" }, { "comment", "Alt+;" },
            { "indent", "Tab" }, { "unindent", "Shift+Tab" },
            { "left", "Ctrl+B, Left" }, { "right", "Ctrl+F, Right" }, { "up", "Ctrl+P, Up" }, { "down", "Ctrl+N, Down" },
            { "word-left", "Alt+B, Ctrl+Left" }, { "word-right", "Alt+F, Ctrl+Right" },
            { "line-start", "Ctrl+A, Home" }, { "line-end", "Ctrl+E, End" },
            { "page-up", "Alt+V, Ctrl+Z, PgUp" }, { "page-down", "Ctrl+V, PgDown" },
            { "top", "Alt+<, Ctrl+Home" }, { "bottom", "Alt+>, Ctrl+End" }, { "goto-line", "Alt+G" },
            { "set-mark", "Ctrl+Space, Alt+." }, { "swap-mark", "Ctrl+X Ctrl+X" },
            { "kill-line", "Ctrl+K" }, { "kill-word", "Alt+D" }, { "kill-word-back", "Alt+Backspace" }, { "delete-char", "Ctrl+D" },
            { "open-line", "Ctrl+O" }, { "transpose", "Ctrl+T" }, { "recenter", "Ctrl+L" }, { "quit", "Ctrl+G" },
            { "find", "Ctrl+S" }, { "find-back", "Ctrl+R" }, { "replace", "Alt+R, Alt+%" },
            { "help", "F1, Alt+?" }, { "console", "Ctrl+X O" },
        };
        const bool emacs = name == QStringLiteral("microemacs");
        const B *t = emacs ? uemacs : npp;
        const int n = int(emacs ? sizeof uemacs / sizeof *uemacs : sizeof npp / sizeof *npp);
        QMap<QString, QString> out;
        for (int i = 0; i < n; i++)
            for (const QString &k : QString::fromLatin1(t[i].keys).split(QStringLiteral(", "))) {
                QString key = normalize(k);
#ifdef Q_OS_MACOS
                /* MicroEMACS lives on the Control key, which Qt calls Meta on a Mac (Ctrl is Command there) */
                if (emacs && !asWritten && !g_keysAsWritten) key.replace(QStringLiteral("Ctrl+"), QStringLiteral("Meta+"));
#endif
                (void)asWritten;
                if (!key.isEmpty()) out.insert(key, QString::fromLatin1(t[i].cmd));
            }
        return out;
    }

    QString m_preset;
    QMap<QString, QString> m_cmd;        /* sequence -> command, in the map in use */
    QMap<QString, QMap<QString, QString>> m_kept;   /* the same for a map not in use, once it has been in use or the file named it */
};

/* ---- colours: the language, on whatever ground the window has ---- */
struct EdColors { QColor keyword, builtin, string, number, comment, gutter, gutterText, line, paren; };
static EdColors edColorsFor(const QPalette &p)
{
    const bool dark = p.color(QPalette::Base).lightness() < 128;
    EdColors c;
    c.keyword = dark ? QColor(244, 166, 58)  : QColor(155, 79, 54);
    c.builtin = dark ? QColor(130, 190, 235) : QColor(30, 90, 160);
    c.string  = dark ? QColor(160, 200, 130) : QColor(60, 120, 50);
    c.number  = dark ? QColor(220, 150, 200) : QColor(140, 60, 130);
    c.comment = p.color(QPalette::PlaceholderText);
    c.gutter  = p.color(QPalette::AlternateBase);
    c.gutterText = p.color(QPalette::PlaceholderText);
    c.line    = dark ? p.color(QPalette::Base).lighter(125) : p.color(QPalette::Base).darker(104);
    c.paren   = QColor(244, 166, 58, 120);
    return c;
}

class CozyHighlighter : public QSyntaxHighlighter {
public:
    explicit CozyHighlighter(QTextDocument *d) : QSyntaxHighlighter(d) {}
    void setWords(const QSet<QString> &builtins) { m_bi = builtins; rehighlight(); }      /* (the reserved words are the lexer's: keywords()) */
    void setColors(const EdColors &c)
    {
        m_fKw.setForeground(c.keyword);   m_fKw.setFontWeight(QFont::Bold);
        m_fBi.setForeground(c.builtin);
        m_fStr.setForeground(c.string);
        m_fNum.setForeground(c.number);
        m_fCom.setForeground(c.comment);  m_fCom.setFontItalic(true);
        rehighlight();
    }
    /* The language's reserved words, from the lexer's own table. */
    static const QSet<QString> &keywords()
    {
        static QSet<QString> kw;
        if (kw.isEmpty()) for (int i = 0; cozy_gui_keyword(i); i++) kw.insert(QString::fromUtf8(cozy_gui_keyword(i)));
        return kw;
    }
    /* What each place in a line is: 'c' comment, 's' string, 0 code. By
     * the lexer's rules (lexer.c): # or % to the end of the line; %{ ... %}
     * and #{ ... #} over as many lines as it takes (in: 1 or 2 if the line
     * starts inside one; out: the same for the line after); "..." with
     * backslash escapes; '...' with '' for a quote, where the quote does
     * not follow a value (there it is the transpose); and whatever follows
     * a ... that continues the line. */
    static QByteArray kinds(const QString &t, int in = 0, int *out = nullptr)
    {
        QByteArray k(t.size(), 0);
        const int n = int(t.size());
        int i = 0, state = in > 0 ? in : 0;
        bool value = false;                      /* the last token closed a value: a ' here is the transpose */
        while (i < n) {
            if (state) {                         /* inside a block comment: to its close, or the line's end */
                const QChar open = state == 1 ? QChar('%') : QChar('#');
                while (i < n && !(t.at(i) == open && i + 1 < n && t.at(i + 1) == QChar('}'))) k[i++] = 'c';
                if (i < n) { k[i] = k[i + 1] = 'c'; i += 2; state = 0; }
                continue;
            }
            const QChar ch = t.at(i);
            if (ch == QChar(' ') || ch == QChar('\t')) { i++; continue; }
            if (ch == QChar('%') || ch == QChar('#')) {
                if (i + 1 < n && t.at(i + 1) == QChar('{')) { state = ch == QChar('%') ? 1 : 2; k[i] = k[i + 1] = 'c'; i += 2; continue; }
                while (i < n) k[i++] = 'c';
                break;
            }
            if (ch == QChar('.') && i + 2 < n && t.at(i + 1) == QChar('.') && t.at(i + 2) == QChar('.')) {
                i += 3;                          /* the continuation's dots are code; the rest of the line is not read */
                while (i < n) k[i++] = 'c';
                break;
            }
            if (ch == QChar('"')) {
                int j = i + 1;
                while (j < n && t.at(j) != QChar('"')) j += t.at(j) == QChar('\\') ? 2 : 1;
                for (int x = i; x <= j && x < n; x++) k[x] = 's';
                i = j + 1; value = true; continue;
            }
            if (ch == QChar('\'')) {
                if (value) { i++; continue; }    /* the transpose; what it leaves is a value still */
                int j = i + 1;
                while (j < n) {
                    if (t.at(j) != QChar('\'')) { j++; continue; }
                    if (j + 1 < n && t.at(j + 1) == QChar('\'')) { j += 2; continue; }
                    break;
                }
                for (int x = i; x <= j && x < n; x++) k[x] = 's';
                i = j + 1; value = true; continue;
            }
            if (ch.isLetter() || ch == QChar('_')) {
                int j = i;
                while (j < n && (t.at(j).isLetterOrNumber() || t.at(j) == QChar('_'))) j++;
                const QString w = t.mid(i, j - i);
                value = w == QStringLiteral("end") || !keywords().contains(w);
                i = j; continue;
            }
            if (ch.isDigit()) {
                while (i < n && (t.at(i).isLetterOrNumber() || t.at(i) == QChar('_') || (t.at(i) == QChar('.') && i + 1 < n && t.at(i + 1).isDigit()))) i++;
                value = true; continue;
            }
            if (ch == QChar('.') && i + 1 < n && t.at(i + 1) == QChar('\'')) { i += 2; value = true; continue; }   /* .' */
            value = ch == QChar(')') || ch == QChar(']') || ch == QChar('}');
            i++;
        }
        if (out) *out = state;
        return k;
    }
    /* the state a block starts in: what the block before it left (the highlighter keeps it there) */
    static int stateBefore(const QTextBlock &b)
    {
        const QTextBlock p = b.previous();
        return p.isValid() && p.userState() > 0 ? p.userState() : 0;
    }
protected:
    void highlightBlock(const QString &t) override
    {
        int state = 0;
        const QByteArray k = kinds(t, previousBlockState(), &state);
        setCurrentBlockState(state);
        for (int i = 0; i < t.size(); ) {
            if (k.at(i) == 'c') { int j = i; while (j < t.size() && k.at(j) == 'c') j++; setFormat(i, j - i, m_fCom); i = j; continue; }
            if (k.at(i) == 's') { int j = i; while (j < t.size() && k.at(j) == 's') j++; setFormat(i, j - i, m_fStr); i = j; continue; }
            const QChar ch = t.at(i);
            if (ch.isLetter() || ch == QChar('_')) {
                int j = i;
                while (j < t.size() && (t.at(j).isLetterOrNumber() || t.at(j) == QChar('_'))) j++;
                const QString w = t.mid(i, j - i);
                if (keywords().contains(w)) setFormat(i, j - i, m_fKw);
                else if (m_bi.contains(w) && !(i > 0 && t.at(i - 1) == QChar('.'))) setFormat(i, j - i, m_fBi);
                i = j;
            } else if (ch.isDigit()) {
                int j = i;
                while (j < t.size() && k.at(j) == 0 &&
                       (t.at(j).isLetterOrNumber() || t.at(j) == QChar('_') || (t.at(j) == QChar('.') && j + 1 < t.size() && t.at(j + 1).isDigit()) ||
                        ((t.at(j) == QChar('+') || t.at(j) == QChar('-')) && j > i && (t.at(j - 1) == QChar('e') || t.at(j - 1) == QChar('E')))))
                    j++;
                setFormat(i, j - i, m_fNum);
                i = j;
            } else i++;
        }
    }
private:
    QSet<QString> m_bi;
    QTextCharFormat m_fKw, m_fBi, m_fStr, m_fNum, m_fCom;
};

/* a strip that paints what it is told to (the editor's line numbers) */
class PaintedStrip : public QWidget {
public:
    explicit PaintedStrip(QWidget *p) : QWidget(p) {}
    std::function<void(QPaintEvent *)> paint;
protected:
    void paintEvent(QPaintEvent *e) override { if (paint) paint(e); }
};

/* ---- one buffer ---- */
class CodeEdit : public QPlainTextEdit {
    Q_OBJECT
public:
    /* Two things every buffer has alike, set in Preferences: the step of an
     * indent in spaces, and whether the lines are numbered. */
    static inline int  INDENT  = 4;
    static inline bool NUMBERS = true;
    void optionsChanged() { layoutGutter(); }                 /* (a strip of no width is no strip) */
    bool numbered() const { return viewportMargins().left() > 0; }     /* (for the test: is the strip there) */
    explicit CodeEdit(const KeyMap *map) : m_map(map)
    {
        setLineWrapMode(QPlainTextEdit::NoWrap);
        m_hl = new CozyHighlighter(document());
        m_gutter = new PaintedStrip(this);
        m_gutter->paint = [this](QPaintEvent *e) { paintGutter(e); };
        connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { layoutGutter(); });
        connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &r, int dy) {
            if (dy) m_gutter->scroll(0, dy); else m_gutter->update(0, r.y(), m_gutter->width(), r.height());
        });
        connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] { if (textCursor().blockNumber() != m_closedLine) m_closedLine = -1; decorate(); emit moved(); });
        m_colors = edColorsFor(palette());
        m_hl->setColors(m_colors);
        layoutGutter();
        decorate();
    }

    QString path;                /* empty: never saved */
    QString title;               /* what its tab says while it has no path */

    void setColors(const EdColors &c) { m_colors = c; m_hl->setColors(c); decorate(); m_gutter->update(); }
    void setWords(const QSet<QString> &bi) { m_hl->setWords(bi); }
    void setSearchMarks(const QList<QTextEdit::ExtraSelection> &m) { m_search = m; decorate(); }
    QString prefix() const { return m_prefix; }
    bool markSet() const { return m_mark; }
    void dropMark() { m_mark = false; }

    QString wordAtCursor() const
    {
        QTextCursor c = textCursor();
        if (c.hasSelection()) return c.selectedText().trimmed();
        const QString line = c.block().text();
        auto inName = [](QChar ch) { return ch.isLetterOrNumber() || ch == QChar('_') || ch == QChar('.'); };
        int a = c.positionInBlock(), b = a;
        while (a > 0 && inName(line.at(a - 1))) --a;
        while (b < line.size() && inName(line.at(b))) ++b;
        QString w = line.mid(a, b - a);
        while (w.endsWith(QChar('.'))) w.chop(1);
        while (w.startsWith(QChar('.'))) w.remove(0, 1);
        return w;
    }
    /* what run-lines sends: the selected lines whole, or this line */
    QString linesToRun() const
    {
        int first, last;
        lineRange(&first, &last);
        QStringList out;
        for (int n = first; n <= last; n++) out.append(document()->findBlockByNumber(n).text());
        return out.join(QChar('\n'));
    }
    /* a line was run with nothing selected: on to the next one */
    void lineRan()
    {
        QTextCursor c = textCursor();
        if (c.hasSelection()) return;
        c.movePosition(QTextCursor::NextBlock);
        setTextCursor(c);
    }

    /* A key, as the map writes it ("Ctrl+X", "K", "Return"), put through
     * the same door a pressed key comes in by. For the menu and the test. */
    void press(const QString &chord)
    {
        const QKeySequence ks = QKeySequence::fromString(chord, QKeySequence::PortableText);
        if (ks.count() != 1) return;
        const QKeyCombination kc = ks[0];
        QString text;
        const int key = kc.key();
        if (!(kc.keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            if (key >= Qt::Key_A && key <= Qt::Key_Z)
                text = QString(QChar(kc.keyboardModifiers() & Qt::ShiftModifier ? key : key + 32));
            else if (key >= 0x20 && key <= 0x7e) text = QString(QChar(key));
        }
        QKeyEvent ev(QEvent::KeyPress, key, kc.keyboardModifiers(), text);
        keyPressEvent(&ev);
    }
    void type(const QString &t)                  /* as typed, a character at a time; \n is Enter */
    {
        for (QChar ch : t) {
            if (ch == QChar('\n')) { QKeyEvent ev(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r")); keyPressEvent(&ev); }
            else {
                const ushort u = ch.toUpper().unicode();
                QKeyEvent ev(QEvent::KeyPress, u >= 0x20 && u <= 0x7e ? int(u) : 0, ch.isUpper() ? Qt::ShiftModifier : Qt::NoModifier, QString(ch));
                keyPressEvent(&ev);
            }
        }
    }

    /* ---- for the test ---- */
    /* how a place is coloured: keyword, builtin, string, number, comment, or plain (line and column from 1) */
    QString kindAt(int line, int col) const
    {
        const QTextBlock b = document()->findBlockByNumber(line - 1);
        if (!b.isValid()) return QStringLiteral("no such line");
        for (const QTextLayout::FormatRange &r : b.layout()->formats()) {
            if (col - 1 < r.start || col - 1 >= r.start + r.length) continue;
            const QColor c = r.format.foreground().color();
            return c == m_colors.keyword ? QStringLiteral("keyword") : c == m_colors.builtin ? QStringLiteral("builtin")
                 : c == m_colors.string ? QStringLiteral("string") : c == m_colors.number ? QStringLiteral("number")
                 : c == m_colors.comment ? QStringLiteral("comment") : QStringLiteral("other");
        }
        return QStringLiteral("plain");
    }
    /* the colour a place is drawn in, as #rrggbb; "text" where it has none of its own */
    QString inkAt(int line, int col) const
    {
        const QTextBlock b = document()->findBlockByNumber(line - 1);
        if (!b.isValid()) return QStringLiteral("no such line");
        for (const QTextLayout::FormatRange &r : b.layout()->formats())
            if (col - 1 >= r.start && col - 1 < r.start + r.length) return r.format.foreground().color().name();
        return QStringLiteral("text");
    }
    /* the bracket that answers the one at the cursor, as "line col" (from 1); empty if there is none */
    QString partnerAt() const
    {
        int a, b;
        if (!partner(&a, &b)) return QString();
        const QTextBlock blk = document()->findBlock(b);
        return QStringLiteral("%1 %2").arg(blk.blockNumber() + 1).arg(b - blk.position() + 1);
    }
    void place(int line, int col)
    {
        const QTextBlock b = document()->findBlockByNumber(line - 1);
        QTextCursor c(document());
        c.setPosition(b.position() + qMin(col - 1, b.length() - 1), m_mark ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
        setTextCursor(c);
    }

    static bool inWord(QChar ch) { return ch.isLetterOrNumber() || ch == QChar('_'); }

    /* A command by its name. False: it is the pane's to do (files, the
     * mini-bar, running), and the pane is told. */
    bool command(const QString &cmd)
    {
        const bool wasKill = m_last == QStringLiteral("kill-line");
        m_last = cmd;
        QTextCursor c = textCursor();
        const QTextCursor::MoveMode mm = m_mark ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
        auto go = [&](QTextCursor::MoveOperation op, int n = 1) { c.movePosition(op, mm, n); setTextCursor(c); };
        const int page = qMax(1, viewport()->height() / qMax(1, fontMetrics().lineSpacing()) - 1);

        if (cmd == QStringLiteral("left"))            go(QTextCursor::Left);
        else if (cmd == QStringLiteral("right"))      go(QTextCursor::Right);
        else if (cmd == QStringLiteral("up"))         go(QTextCursor::Up);
        else if (cmd == QStringLiteral("down"))       go(QTextCursor::Down);
        else if (cmd == QStringLiteral("word-left"))  go(QTextCursor::PreviousWord);
        else if (cmd == QStringLiteral("word-right")) go(QTextCursor::NextWord);
        else if (cmd == QStringLiteral("line-end"))   go(QTextCursor::EndOfBlock);
        else if (cmd == QStringLiteral("page-up"))    go(QTextCursor::Up, page);
        else if (cmd == QStringLiteral("page-down"))  go(QTextCursor::Down, page);
        else if (cmd == QStringLiteral("top"))        go(QTextCursor::Start);
        else if (cmd == QStringLiteral("bottom"))     go(QTextCursor::End);
        else if (cmd == QStringLiteral("line-start")) {
            const QString t = c.block().text();
            int ind = 0;
            while (ind < t.size() && t.at(ind).isSpace()) ind++;
            c.setPosition(c.block().position() + (c.positionInBlock() == ind ? 0 : ind), mm);
            setTextCursor(c);
        }
        else if (cmd == QStringLiteral("undo")) undo();
        else if (cmd == QStringLiteral("redo")) redo();
        else if (cmd == QStringLiteral("cut"))   { cut();  m_mark = false; }
        else if (cmd == QStringLiteral("copy"))  { copy(); m_mark = false; c = textCursor(); c.clearSelection(); setTextCursor(c); }
        else if (cmd == QStringLiteral("paste")) { paste(); m_mark = false; }
        else if (cmd == QStringLiteral("select-all")) selectAll();
        else if (cmd == QStringLiteral("set-mark")) { c.clearSelection(); setTextCursor(c); m_mark = true; }
        else if (cmd == QStringLiteral("swap-mark")) {
            const int a = c.anchor(), p = c.position();
            c.setPosition(p); c.setPosition(a, QTextCursor::KeepAnchor);
            setTextCursor(c);
        }
        else if (cmd == QStringLiteral("delete-char")) { c.clearSelection(); c.deleteChar(); setTextCursor(c); }
        else if (cmd == QStringLiteral("open-line")) { const int p = c.position(); c.insertText(QStringLiteral("\n")); c.setPosition(p); setTextCursor(c); }
        else if (cmd == QStringLiteral("transpose")) {
            int p = c.positionInBlock();
            const QString t = c.block().text();
            if (p == t.size()) p--;              /* at the end of the line: the two before it */
            if (p >= 1 && p < t.size()) {
                const int at = c.block().position() + p;
                c.beginEditBlock();
                c.setPosition(at - 1); c.setPosition(at + 1, QTextCursor::KeepAnchor);
                c.insertText(QString(t.at(p)) + t.at(p - 1));
                c.endEditBlock();
                setTextCursor(c);
            }
        }
        else if (cmd == QStringLiteral("recenter")) centerCursor();
        else if (cmd == QStringLiteral("kill-line") || cmd == QStringLiteral("kill-word") || cmd == QStringLiteral("kill-word-back")) {
            c.clearSelection();
            /* a word killed is the word: what stands between the cursor and it goes too, what follows it stays */
            if (cmd == QStringLiteral("kill-word")) {
                int p = c.position();
                const int end = document()->characterCount() - 1;
                while (p < end && !inWord(document()->characterAt(p))) p++;
                while (p < end && inWord(document()->characterAt(p))) p++;
                c.setPosition(p, QTextCursor::KeepAnchor);
            } else if (cmd == QStringLiteral("kill-word-back")) {
                int p = c.position();
                while (p > 0 && !inWord(document()->characterAt(p - 1))) p--;
                while (p > 0 && inWord(document()->characterAt(p - 1))) p--;
                c.setPosition(p, QTextCursor::KeepAnchor);
            }
            else if (c.atBlockEnd()) c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor);    /* the line break */
            else c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            QString killed = c.selectedText();
            killed.replace(QChar(0x2029), QChar('\n'));
            c.removeSelectedText();
            setTextCursor(c);
            /* kills in a row are one kill, as in Emacs: Ctrl+K Ctrl+K takes a line and its break */
            m_kill = cmd == QStringLiteral("kill-line") && wasKill ? m_kill + killed : killed;
            if (!m_kill.isEmpty()) QApplication::clipboard()->setText(m_kill);
            m_mark = false;
        }
        else if (cmd == QStringLiteral("duplicate-line") || cmd == QStringLiteral("delete-line") ||
                 cmd == QStringLiteral("move-line-up") || cmd == QStringLiteral("move-line-down") ||
                 cmd == QStringLiteral("comment") || cmd == QStringLiteral("unindent")) lines(cmd);
        else if (cmd == QStringLiteral("indent")) {
            int first, last;
            lineRange(&first, &last);
            if (c.hasSelection() && (last > first || c.selectedText().size() == document()->findBlockByNumber(first).length() - 1)) lines(cmd);
            else {
                const int col = c.selectionStart() - document()->findBlock(c.selectionStart()).position();
                c.insertText(QString(INDENT - col % INDENT, QChar(' ')));
                setTextCursor(c);
            }
        }
        else if (cmd == QStringLiteral("quit")) {
            m_mark = false;
            c.clearSelection();
            setTextCursor(c);
            emit paneCommand(cmd);               /* the mini-bar, if it is open */
        }
        else { emit paneCommand(cmd); return false; }
        emit stateChanged();
        return true;
    }

signals:
    void moved();
    void stateChanged();                 /* the mark, or a prefix typed: what the status line says besides the place */
    void paneCommand(const QString &cmd);
    void said(const QString &what);

protected:
    /* a key the map binds is the editor's, before any shortcut of the window's */
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ShortcutOverride) {
            auto *k = static_cast<QKeyEvent *>(e);
            const QString chord = KeyMap::chordOf(k);
            if (!chord.isEmpty() && (!m_prefix.isEmpty() || (!KeyMap::isTyping(k) && (!m_map->commandFor(chord).isEmpty() || m_map->isPrefix(chord))))) {
                e->accept();
                return true;
            }
        }
        return QPlainTextEdit::event(e);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        const QString chord = KeyMap::chordOf(e);
        if (chord.isEmpty()) {                   /* a modifier alone, or a character with no key to its name (an input method's) */
            const bool typed = KeyMap::isTyping(e);
            if (typed) m_mark = false;
            QPlainTextEdit::keyPressEvent(e);
            if (typed) closer();
            return;
        }
        if (!m_prefix.isEmpty()) {               /* the second key of two */
            const QString seq = m_prefix + QChar(' ') + chord;
            m_prefix.clear();
            emit stateChanged();
            const QString cmd = m_map->commandFor(seq);
            if (!cmd.isEmpty()) command(cmd);
            else if (m_map->commandFor(chord) == QStringLiteral("quit") || e->key() == Qt::Key_Escape) emit said(QStringLiteral("quit"));
            else emit said(QStringLiteral("%1 is not bound").arg(seq));
            return;
        }
        if (!KeyMap::isTyping(e)) {
            const QString cmd = m_map->commandFor(chord);
            if (!cmd.isEmpty()) { command(cmd); return; }
            if (m_map->isPrefix(chord)) { m_prefix = chord; emit stateChanged(); return; }
        }
        /* not the map's: the editor's own manners, then Qt's */
        m_last.clear();
        const bool plain = !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
        if (plain && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) { newline(); return; }
        const bool typing = KeyMap::isTyping(e);
        if (typing) m_mark = false;
        QPlainTextEdit::keyPressEvent(e);
        if (typing) closer();
    }

    void resizeEvent(QResizeEvent *e) override { QPlainTextEdit::resizeEvent(e); layoutGutter(); }

private:
    /* the lines the selection touches (a selection that ends at the start of a line does not touch it) */
    void lineRange(int *first, int *last) const
    {
        const QTextCursor c = textCursor();
        QTextBlock a = document()->findBlock(c.selectionStart()), b = document()->findBlock(c.selectionEnd());
        if (c.hasSelection() && b.blockNumber() > a.blockNumber() && c.selectionEnd() == b.position()) b = b.previous();
        *first = a.blockNumber(); *last = b.blockNumber();
    }
    void selectLines(int first, int last)
    {
        QTextCursor c(document());
        c.setPosition(document()->findBlockByNumber(first).position());
        const QTextBlock b = document()->findBlockByNumber(last);
        c.setPosition(b.position() + b.length() - 1, QTextCursor::KeepAnchor);
        setTextCursor(c);
    }

    /* the commands that work on whole lines, each one undo */
    void lines(const QString &cmd)
    {
        int first, last;
        lineRange(&first, &last);
        const bool had = textCursor().hasSelection();
        const int col = textCursor().positionInBlock();
        QStringList L;
        for (int n = first; n <= last; n++) L.append(document()->findBlockByNumber(n).text());
        QTextCursor c(document());
        c.beginEditBlock();
        auto replace = [&](int a, int b, const QStringList &with) {      /* lines a..b become these */
            c.setPosition(document()->findBlockByNumber(a).position());
            const QTextBlock eb = document()->findBlockByNumber(b);
            c.setPosition(eb.position() + eb.length() - 1, QTextCursor::KeepAnchor);
            c.insertText(with.join(QChar('\n')));
        };
        int nf = first, nl = last;
        if (cmd == QStringLiteral("duplicate-line")) {
            replace(first, last, L + L);
            nf = last + 1; nl = last + int(L.size());
        } else if (cmd == QStringLiteral("delete-line")) {
            c.setPosition(document()->findBlockByNumber(first).position());
            const QTextBlock eb = document()->findBlockByNumber(last);
            if (eb.next().isValid()) c.setPosition(eb.next().position(), QTextCursor::KeepAnchor);
            else {                               /* the last lines: take the break before them */
                c.setPosition(eb.position() + eb.length() - 1, QTextCursor::KeepAnchor);
                if (first > 0) { const int end = c.position(); c.setPosition(document()->findBlockByNumber(first).position() - 1); c.setPosition(end, QTextCursor::KeepAnchor); }
            }
            c.removeSelectedText();
            c.endEditBlock();
            setTextCursor(c);
            return;
        } else if (cmd == QStringLiteral("move-line-up")) {
            if (first == 0) { c.endEditBlock(); return; }
            const QString above = document()->findBlockByNumber(first - 1).text();
            replace(first - 1, last, L + QStringList{ above });
            nf = first - 1; nl = last - 1;
        } else if (cmd == QStringLiteral("move-line-down")) {
            if (last + 1 >= document()->blockCount()) { c.endEditBlock(); return; }
            const QString below = document()->findBlockByNumber(last + 1).text();
            replace(first, last + 1, QStringList{ below } + L);
            nf = first + 1; nl = last + 1;
        } else if (cmd == QStringLiteral("indent")) {
            for (QString &s : L) if (!s.trimmed().isEmpty()) s.prepend(QString(INDENT, QChar(' ')));
            replace(first, last, L);
        } else if (cmd == QStringLiteral("unindent")) {
            for (QString &s : L) {
                int k = 0;
                while (k < INDENT && k < s.size() && s.at(k) == QChar(' ')) k++;
                if (k == 0 && s.startsWith(QChar('\t'))) k = 1;
                s.remove(0, k);
            }
            replace(first, last, L);
        } else if (cmd == QStringLiteral("comment")) {
            bool all = true; int least = INT_MAX;
            for (const QString &s : L) {
                if (s.trimmed().isEmpty()) continue;
                int ind = 0;
                while (ind < s.size() && s.at(ind).isSpace()) ind++;
                least = qMin(least, ind);
                all = all && s.at(ind) == QChar('#');
            }
            if (least == INT_MAX) { c.endEditBlock(); return; }          /* nothing but blank lines */
            for (QString &s : L) {
                if (s.trimmed().isEmpty()) continue;
                if (all) {
                    const int at = int(s.indexOf(QChar('#')));
                    s.remove(at, s.mid(at, 2) == QStringLiteral("# ") ? 2 : 1);
                } else s.insert(least, QStringLiteral("# "));
            }
            replace(first, last, L);
        }
        c.endEditBlock();
        if (had) selectLines(nf, nl);
        else {
            const QTextBlock b = document()->findBlockByNumber(nf);
            c.setPosition(b.position() + qMin(col, b.length() - 1));
            setTextCursor(c);
        }
    }

    /* Enter: the new line starts where this one did, and a step further in
     * after a line that opens something (do, then, else, a bracket, ->) */
    void newline()
    {
        QTextCursor c = textCursor();
        c.insertText(QStringLiteral("\n") + QString(depthAfter(c.block().text().left(c.positionInBlock()), CozyHighlighter::stateBefore(c.block())), QChar(' ')));
        setTextCursor(c);
        m_mark = false;
    }
    /* how far in the line after this one starts */
    static int depthAfter(const QString &before, int state)
    {
        int ind = 0;
        while (ind < before.size() && before.at(ind) == QChar(' ')) ind++;
        const QByteArray k = CozyHighlighter::kinds(before, state);
        int end = int(before.size());
        while (end > 0 && (k.at(end - 1) == 'c' || before.at(end - 1).isSpace())) end--;
        static const QRegularExpression opens(QStringLiteral("(\\b(do|then|else)|[\\(\\[\\{]|->)$"));
        return end > 0 && k.at(end - 1) != 's' && opens.match(before.left(end)).hasMatch() ? ind + INDENT : ind;
    }
    /* A line that has just become `end`, `else` or `elseif`, at the depth
     * Enter gave it, closes what the lines above opened: it moves one step
     * out. If the word then grows into a name (`endpoint`, or `else` on its
     * way to `elseif`) it was no closer after all, and the step is given
     * back. */
    void closer()
    {
        QTextCursor c = textCursor();
        const QString t = c.block().text(), w = t.trimmed();
        if (c.positionInBlock() != t.size()) { m_closedLine = -1; return; }
        const bool closes = w == QStringLiteral("end") || w == QStringLiteral("else") || w == QStringLiteral("elseif");
        if (!closes) {
            static const QRegularExpression grown(QStringLiteral("^(end|else|elseif)\\w+$"));
            if (m_closedLine == c.blockNumber() && grown.match(w).hasMatch()) {
                QTextCursor d(c.block());
                d.insertText(QString(INDENT, QChar(' ')));
            }
            m_closedLine = -1;
            return;
        }
        int ind = 0;
        while (ind < t.size() && t.at(ind) == QChar(' ')) ind++;
        QTextBlock above = c.block().previous();
        while (above.isValid() && above.text().trimmed().isEmpty()) above = above.previous();
        if (!above.isValid() || ind < INDENT || ind != depthAfter(above.text(), CozyHighlighter::stateBefore(above))) return;
        QTextCursor d(c.block());
        d.setPosition(c.block().position() + INDENT, QTextCursor::KeepAnchor);
        d.removeSelectedText();
        m_closedLine = c.blockNumber();
    }

    /* ---- what is drawn over the text: this line, the bracket's partner, the search's matches ---- */
    void decorate()
    {
        QList<QTextEdit::ExtraSelection> sel;
        QTextEdit::ExtraSelection line;
        line.format.setBackground(m_colors.line);
        line.format.setProperty(QTextFormat::FullWidthSelection, true);
        line.cursor = textCursor();
        line.cursor.clearSelection();
        sel.append(line);
        sel += m_search;
        int a, b;
        if (partner(&a, &b)) {
            for (int pos : { a, b }) {
                QTextEdit::ExtraSelection x;
                x.format.setBackground(m_colors.paren);
                x.cursor = QTextCursor(document());
                x.cursor.setPosition(pos);
                x.cursor.setPosition(pos + 1, QTextCursor::KeepAnchor);
                sel.append(x);
            }
        }
        setExtraSelections(sel);
    }
    /* the bracket at the cursor (after it, else before it) and the one that closes or opens it */
    bool partner(int *at, int *other) const
    {
        static const QString open = QStringLiteral("([{"), close = QStringLiteral(")]}");
        const QTextCursor c = textCursor();
        const QTextBlock blk = c.block();
        const QString t = blk.text();
        const QByteArray k = CozyHighlighter::kinds(t, CozyHighlighter::stateBefore(blk));
        for (int p : { c.positionInBlock(), c.positionInBlock() - 1 }) {
            if (p < 0 || p >= t.size() || k.at(p) != 0) continue;
            const int io = int(open.indexOf(t.at(p))), ic = int(close.indexOf(t.at(p)));
            if (io < 0 && ic < 0) continue;
            const QChar me = t.at(p), you = io >= 0 ? close.at(io) : open.at(ic);
            const int dir = io >= 0 ? 1 : -1;
            int depth = 0, scanned = 0;
            for (QTextBlock b = blk; b.isValid() && scanned < 200000; b = dir > 0 ? b.next() : b.previous()) {
                const QString bt = b.text();
                const QByteArray bk = CozyHighlighter::kinds(bt, CozyHighlighter::stateBefore(b));
                int i = b == blk ? p : (dir > 0 ? 0 : int(bt.size()) - 1);
                for (; i >= 0 && i < bt.size(); i += dir) {
                    if (bk.at(i) != 0) continue;
                    if (bt.at(i) == me) depth++;
                    else if (bt.at(i) == you && --depth == 0) { *at = blk.position() + p; *other = b.position() + i; return true; }
                }
                scanned += int(bt.size()) + 1;
            }
            return false;
        }
        return false;
    }

    int gutterWidth() const
    {
        if (!NUMBERS) return 0;
        int digits = 1;
        for (int n = qMax(1, blockCount()); n >= 10; n /= 10) digits++;
        return 12 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * qMax(3, digits);
    }
    void layoutGutter()
    {
        setViewportMargins(gutterWidth(), 0, 0, 0);
        const QRect cr = contentsRect();
        m_gutter->setGeometry(QRect(cr.left(), cr.top(), gutterWidth(), cr.height()));
    }
    void paintGutter(QPaintEvent *e)
    {
        QPainter p(m_gutter);
        p.fillRect(e->rect(), m_colors.gutter);
        p.setFont(font());
        QTextBlock b = firstVisibleBlock();
        int n = b.blockNumber();
        int top = qRound(blockBoundingGeometry(b).translated(contentOffset()).top());
        int bottom = top + qRound(blockBoundingRect(b).height());
        const int here = textCursor().blockNumber();
        while (b.isValid() && top <= e->rect().bottom()) {
            if (b.isVisible() && bottom >= e->rect().top()) {
                p.setPen(n == here ? palette().color(QPalette::Text) : m_colors.gutterText);
                p.drawText(0, top, m_gutter->width() - 6, fontMetrics().height(), Qt::AlignRight, QString::number(n + 1));
            }
            b = b.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(b).height());
            ++n;
        }
    }

    const KeyMap    *m_map;
    CozyHighlighter *m_hl{};
    PaintedStrip    *m_gutter{};
    EdColors         m_colors;
    QList<QTextEdit::ExtraSelection> m_search;
    QString          m_prefix;   /* the first key of two, typed and waiting */
    QString          m_last;     /* the command before this one */
    int              m_closedLine = -1;   /* the line a closing word has just moved out (closer) */
    QString          m_kill;
    bool             m_mark = false;
};

/* ---- the keys, in a dialog ---- */
class KeysDialog : public QDialog {
    Q_OBJECT
public:
    /* file: where the keys are kept (empty: nowhere, a test); problems: the lines of that file that could not be used */
    KeysDialog(const KeyMap &map, QWidget *parent, const QString &file = QString(), const QStringList &problems = QStringList())
        : QDialog(parent), m_map(map)
    {
        setWindowTitle(QStringLiteral("Editor keys"));
        resize(760, 560);
        m_preset = new QComboBox;
        m_preset->addItems(KeyMap::presets());
        m_preset->setCurrentText(m_map.preset());
        connect(m_preset, &QComboBox::activated, this, [this] { choosePreset(m_preset->currentText()); });
        m_list = new QTreeWidget;
        m_list->setRootIsDecorated(false);
        m_list->setUniformRowHeights(true);
        m_list->setHeaderLabels({ QStringLiteral("Command"), QStringLiteral("Keys"), QStringLiteral("What it does") });
        connect(m_list, &QTreeWidget::currentItemChanged, this, [this] { m_edit->setText(m_list->currentItem() ? m_list->currentItem()->text(1) : QString()); });
        m_edit = new QLineEdit;
        m_edit->setPlaceholderText(QStringLiteral("keys for the command chosen: Ctrl+S, or Ctrl+X Ctrl+S, F2 for two"));
        connect(m_edit, &QLineEdit::returnPressed, this, [this] { if (m_list->currentItem()) setKeys(m_list->currentItem()->text(0), m_edit->text()); });
        m_grab = new QKeySequenceEdit;
        m_grab->setToolTip(QStringLiteral("click, then press a key, or a prefix and a key: it is added to the box on the left"));
        connect(m_grab, &QKeySequenceEdit::editingFinished, this, [this] {
            const QKeySequence ks = m_grab->keySequence();
            QStringList chords;
            for (int i = 0; i < ks.count() && i < 2; i++) chords.append(QKeySequence(ks[i]).toString(QKeySequence::PortableText));
            m_grab->clear();
            if (chords.isEmpty()) return;
            m_edit->setText(m_edit->text().trimmed().isEmpty() ? chords.join(QChar(' ')) : m_edit->text() + QStringLiteral(", ") + chords.join(QChar(' ')));
        });
        auto *set = new QPushButton(QStringLiteral("Set"));
        connect(set, &QPushButton::clicked, this, [this] { if (m_list->currentItem()) setKeys(m_list->currentItem()->text(0), m_edit->text()); });
        auto *one = new QPushButton(QStringLiteral("As in the map"));
        one->setToolTip(QStringLiteral("give the command chosen the keys the map above has for it"));
        connect(one, &QPushButton::clicked, this, [this] { if (m_list->currentItem()) resetCommand(m_list->currentItem()->text(0)); });
        m_note = new QLabel;
        m_note->setWordWrap(true);
        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto *own = new QPushButton(QStringLiteral("This map as it came"));
        own->setToolTip(QStringLiteral("take back every change made to the map chosen; the other map keeps its own"));
        connect(own, &QPushButton::clicked, this, [this] { restoreOwn(); });
        auto *top = new QHBoxLayout;
        top->addWidget(new QLabel(QStringLiteral("The map in use")));
        top->addWidget(m_preset);
        top->addWidget(own);
        top->addStretch(1);
        auto *row = new QHBoxLayout;
        row->addWidget(m_edit, 3);
        row->addWidget(new QLabel(QStringLiteral("or press:")));
        row->addWidget(m_grab, 1);
        row->addWidget(set);
        row->addWidget(one);
        auto *lay = new QVBoxLayout(this);
        lay->addLayout(top);
        lay->addWidget(m_list, 1);
        lay->addLayout(row);
        lay->addWidget(m_note);
        if (!file.isEmpty()) {
            auto *where = new QLabel(QStringLiteral("Kept in %1, a text file that can be written by hand: one line a command.").arg(QDir::toNativeSeparators(file)));
            where->setWordWrap(true);
            where->setTextInteractionFlags(Qt::TextSelectableByMouse);
            lay->addWidget(where);
        }
        lay->addWidget(box);
        fill();
        if (!problems.isEmpty()) m_note->setText(QStringLiteral("Not used from the file: ") + problems.join(QStringLiteral("; ")));
    }
    const KeyMap &map() const { return m_map; }
    QString note() const { return m_note->text(); }
    QString shown(const QString &cmd) const
    {
        for (int i = 0; i < m_list->topLevelItemCount(); i++)
            if (m_list->topLevelItem(i)->text(0) == cmd) return m_list->topLevelItem(i)->text(1);
        return QString();
    }

    /* the map named, with whatever was changed in it before */
    void choosePreset(const QString &name)
    {
        m_map.setPreset(name);
        m_preset->setCurrentText(m_map.preset());
        m_note->setText(QStringLiteral("the keys are %1's%2").arg(m_map.preset(), m_map.changed() ? QStringLiteral(", with your changes to it") : QString()));
        fill();
    }
    /* the map in use, as it came: your changes to it are gone (the other map's stay) */
    void restoreOwn()
    {
        m_map.restoreOwn();
        m_note->setText(QStringLiteral("%1 as it came").arg(m_map.preset()));
        fill();
    }
    /* "Ctrl+S, Ctrl+X Ctrl+S" for a command; false, and nothing changed, if a key is not one */
    bool setKeys(const QString &cmd, const QString &text)
    {
        QStringList keys;
        for (const QString &k : text.split(QChar(','), Qt::SkipEmptyParts)) {
            const QString norm = KeyMap::normalize(k);
            if (norm.isEmpty()) { m_note->setText(QStringLiteral("\u201c%1\u201d is not a key, or a prefix and a key").arg(k.trimmed())); return false; }
            if (!KeyMap::unusable(norm).isEmpty()) { m_note->setText(QStringLiteral("%1 %2").arg(norm, KeyMap::unusable(norm))); return false; }
            keys.append(norm);
        }
        const QStringList gone = m_map.bind(cmd, keys);
        m_note->setText(gone.isEmpty() ? QStringLiteral("%1: %2").arg(cmd, keys.isEmpty() ? QStringLiteral("no key") : keys.join(QStringLiteral(", ")))
                                       : QStringLiteral("%1: %2. Taken from: %3").arg(cmd, keys.join(QStringLiteral(", ")), gone.join(QStringLiteral("; "))));
        fill(cmd);
        return true;
    }
    void resetCommand(const QString &cmd)
    {
        KeyMap base;
        base.setPreset(m_map.preset());
        setKeys(cmd, base.keysOf(cmd).join(QStringLiteral(", ")));
    }

private:
    void fill(const QString &keep = QString())
    {
        const QString cur = !keep.isEmpty() ? keep : m_list->currentItem() ? m_list->currentItem()->text(0) : QString();
        m_list->clear();
        for (int i = 0; i < ED_NCOMMANDS; i++) {
            const QString id = QString::fromLatin1(ED_COMMANDS[i].id);
            QStringList keys = m_map.keysOf(id);
            keys.sort();
            auto *it = new QTreeWidgetItem(m_list, { id, keys.join(QStringLiteral(", ")), QString::fromLatin1(ED_COMMANDS[i].what) });
            if (id == cur) m_list->setCurrentItem(it);
        }
        for (int c = 0; c < 2; c++) m_list->resizeColumnToContents(c);
    }

    KeyMap           m_map;
    QComboBox       *m_preset{};
    QTreeWidget     *m_list{};
    QLineEdit       *m_edit{};
    QKeySequenceEdit *m_grab{};
    QLabel          *m_note{};
};

/* ---- the pane: buffers in tabs, a line to type into under them (find,
 * replace, go to a line), and a line that says where you are ---- */
/* ---- Preferences ----
 * What the window keeps between sessions, in one place. Every setting here
 * can also be changed where it lives (View, Editor); this is the list of
 * them. The dialog holds values and says when they are wanted (Apply, OK);
 * the window applies them, by the same functions its menus use. */
static constexpr double FONT_MIN = 6.0, FONT_MAX = 48.0;      /* the fixed-width font's size, in points */
static constexpr int INDENT_MIN = 1, INDENT_MAX = 8;          /* a step of indent in the editor, in spaces */
struct Prefs {
    QString theme;                       /* as the settings keep it: system, light, dark, cozy, cozy-dusk */
    QString fontFamily;
    double  fontSize = 10;
    bool    cover = true;
    QString keyMap;                      /* notepad++, microemacs */
    int     indent = 4;
    bool    numbers = true;
    bool    reopen = true;
    QString layout;                      /* a layout to put on, or nothing: leave the panes where they are */
};

class PrefsDialog : public QDialog {
    Q_OBJECT
public:
    PrefsDialog(const Prefs &now, const QStringList &layoutKeys, const QStringList &layoutLabels, const QString &where, QWidget *parent)
        : QDialog(parent)
    {
        setWindowTitle(QStringLiteral("Preferences"));
        m_theme = new QComboBox;
        for (int i = 0; i < THEME_COUNT; i++) m_theme->addItem(QString::fromUtf8(THEME_NAME[i]), QString::fromLatin1(THEME_KEY[i]));
        /* The fixed-width faces, and whichever face is in use (set() adds it if
         * it is not one of them, so that the box never shows a face other than
         * the one it was given: Qt's own box of fonts shows its first). */
        m_font = new QComboBox;
        for (const QString &f : QFontDatabase::families()) if (QFontDatabase::isFixedPitch(f) && !QFontDatabase::isPrivateFamily(f)) m_font->addItem(f);
        m_size = new QDoubleSpinBox;
        m_size->setRange(FONT_MIN, FONT_MAX);
        m_size->setDecimals(1);
        m_size->setSingleStep(1.0);
        m_size->setSuffix(QStringLiteral(" pt"));
        m_cover = new QCheckBox(QStringLiteral("Show the cover while the session starts"));
        auto *look = new QWidget;
        auto *lf = new QFormLayout(look);
        lf->addRow(QStringLiteral("Theme"), m_theme);
        lf->addRow(QStringLiteral("Fixed-width font"), m_font);
        lf->addRow(QStringLiteral("Its size"), m_size);
        lf->addRow(QString(), m_cover);
        lf->addRow(QString(), note(QStringLiteral("The font is the console's, the editor's and the data grid's. Ctrl with + and - change its size from the keyboard.")));

        m_map = new QComboBox;
        m_map->addItem(QStringLiteral("Notepad++"), QStringLiteral("notepad++"));
        m_map->addItem(QStringLiteral("MicroEMACS"), QStringLiteral("microemacs"));
        m_indent = new QSpinBox;
        m_indent->setRange(INDENT_MIN, INDENT_MAX);
        m_indent->setSuffix(QStringLiteral(" spaces"));
        m_numbers = new QCheckBox(QStringLiteral("Number the lines"));
        m_reopen = new QCheckBox(QStringLiteral("Open again the files that were open"));
        auto *ed = new QWidget;
        auto *ef = new QFormLayout(ed);
        ef->addRow(QStringLiteral("Key map"), m_map);
        ef->addRow(QStringLiteral("A step of indent"), m_indent);
        ef->addRow(QString(), m_numbers);
        ef->addRow(QString(), m_reopen);
        ef->addRow(QString(), note(QStringLiteral("Each key map keeps the keys you changed in it. Single keys are changed in Editor, Keys.")));

        m_layout = new QComboBox;
        m_layout->addItem(QStringLiteral("As the panes are now"), QString());
        for (int i = 0; i < layoutKeys.size(); i++) m_layout->addItem(QString(layoutLabels.value(i)).remove(QChar('&')), layoutKeys.at(i));
        auto *win = new QWidget;
        auto *wf = new QFormLayout(win);
        wf->addRow(QStringLiteral("Layout"), m_layout);
        wf->addRow(QString(), note(QStringLiteral("A layout is a place to start from: any pane can be dragged by its title to another side of the console, "
                                                  "and the window remembers where. Ctrl+0 goes to the console, Ctrl+1 to Ctrl+7 to the panes (View).")));

        m_tabs = new QTabWidget;
        m_tabs->addTab(look, QStringLiteral("Look"));
        m_tabs->addTab(ed, QStringLiteral("Editor"));
        m_tabs->addTab(win, QStringLiteral("Window"));
        auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply | QDialogButtonBox::RestoreDefaults);
        connect(box, &QDialogButtonBox::accepted, this, [this] { emit wanted(); accept(); });
        connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(box->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { apply(); });
        connect(box->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] { emit defaultsWanted(); });
        auto *lay = new QVBoxLayout(this);
        lay->addWidget(m_tabs);
        lay->addWidget(note(where));
        lay->addWidget(box);
        set(now);
    }

    /* what the dialog shows */
    Prefs prefs() const
    {
        Prefs p;
        p.theme = m_theme->currentData().toString();
        p.fontFamily = m_font->currentText();
        p.fontSize = m_size->value();
        p.cover = m_cover->isChecked();
        p.keyMap = m_map->currentData().toString();
        p.indent = m_indent->value();
        p.numbers = m_numbers->isChecked();
        p.reopen = m_reopen->isChecked();
        p.layout = m_layout->currentData().toString();
        return p;
    }
    void set(const Prefs &p)
    {
        choose(m_theme, p.theme);
        if (m_font->findText(p.fontFamily) < 0) m_font->addItem(p.fontFamily);
        m_font->setCurrentText(p.fontFamily);
        m_size->setValue(p.fontSize);
        m_cover->setChecked(p.cover);
        choose(m_map, p.keyMap);
        m_indent->setValue(p.indent);
        m_numbers->setChecked(p.numbers);
        m_reopen->setChecked(p.reopen);
        choose(m_layout, p.layout);
    }
    /* Apply: the values are wanted now, and the dialog stays. A layout is put
     * on once: the box goes back to "as the panes are now", or the next Apply
     * would undo whatever was dragged since. */
    void apply() { emit wanted(); choose(m_layout, QString()); }

    /* ---- for the test: a field by its name, set as the mouse would and read back ---- */
    bool setField(const QString &name, const QString &value)
    {
        if (name == QStringLiteral("theme")) return choose(m_theme, value);
        if (name == QStringLiteral("keymap")) return choose(m_map, value);
        if (name == QStringLiteral("layout")) return choose(m_layout, value == QStringLiteral("asis") ? QString() : value);
        if (name == QStringLiteral("font")) { const int i = m_font->findText(value); if (i >= 0) m_font->setCurrentIndex(i); return i >= 0; }
        if (name == QStringLiteral("size")) { m_size->setValue(value.toDouble()); return true; }
        if (name == QStringLiteral("indent")) { m_indent->setValue(value.toInt()); return true; }
        QCheckBox *b = name == QStringLiteral("cover") ? m_cover : name == QStringLiteral("numbers") ? m_numbers : name == QStringLiteral("reopen") ? m_reopen : nullptr;
        if (b) b->setChecked(value == QStringLiteral("yes"));
        return b != nullptr;
    }
    QString field(const QString &name) const
    {
        const Prefs p = prefs();
        if (name == QStringLiteral("theme")) return p.theme;
        if (name == QStringLiteral("keymap")) return p.keyMap;
        if (name == QStringLiteral("layout")) return p.layout.isEmpty() ? QStringLiteral("asis") : p.layout;
        if (name == QStringLiteral("font")) return p.fontFamily;
        if (name == QStringLiteral("size")) return QString::number(p.fontSize);
        if (name == QStringLiteral("indent")) return QString::number(p.indent);
        if (name == QStringLiteral("cover")) return p.cover ? QStringLiteral("yes") : QStringLiteral("no");
        if (name == QStringLiteral("numbers")) return p.numbers ? QStringLiteral("yes") : QStringLiteral("no");
        if (name == QStringLiteral("reopen")) return p.reopen ? QStringLiteral("yes") : QStringLiteral("no");
        return QStringLiteral("(no such field)");
    }
    QStringList faces() const { QStringList f; for (int i = 0; i < m_font->count(); i++) f.append(m_font->itemText(i)); return f; }
    QStringList pages() const { QStringList t; for (int i = 0; i < m_tabs->count(); i++) t.append(m_tabs->tabText(i)); return t; }

signals:
    void wanted();                       /* Apply or OK: prefs() is to be put on */
    void defaultsWanted();               /* the window knows what they are */

private:
    static QLabel *note(const QString &text)
    {
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont f = l->font();
        f.setPointSizeF(f.pointSizeF() > 0 ? f.pointSizeF() * 0.9 : 9);
        l->setFont(f);
        return l;
    }
    static bool choose(QComboBox *box, const QString &data)
    {
        const int i = box->findData(data);
        if (i >= 0) box->setCurrentIndex(i);
        return i >= 0;
    }
    QTabWidget     *m_tabs{};
    QComboBox      *m_theme{}, *m_font{}, *m_map{}, *m_layout{};
    QDoubleSpinBox *m_size{};
    QSpinBox       *m_indent{};
    QCheckBox      *m_cover{}, *m_numbers{}, *m_reopen{};
};

class EditorPane : public QWidget {
    Q_OBJECT
public:
    enum Bar { BAR_NONE, BAR_FIND, BAR_REPLACE, BAR_GOTO };

    explicit EditorPane(bool persist, bool dialogs) : m_persist(persist), m_dialogs(dialogs)
    {
        m_tabs = new QTabWidget;
        m_tabs->setDocumentMode(true);
        m_tabs->setTabsClosable(true);
        m_tabs->setMovable(true);
        connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int i) { closeAt(i, false); });
        connect(m_tabs, &QTabWidget::currentChanged, this, [this] { barClose(false); remember(); say(); });

        m_barLabel = new QLabel;
        m_barEdit = new BarEdit;
        m_barWith = new BarEdit;
        m_barWith->setPlaceholderText(QStringLiteral("replace with"));
        m_barAll = new QToolButton;
        m_barAll->setText(QStringLiteral("All"));
        m_barAll->setToolTip(QStringLiteral("replace every match from here to the end of the buffer, and from its start to here"));
        connect(m_barAll, &QToolButton::clicked, this, [this] { replaceAll(); });
        connect(m_barEdit, &QLineEdit::textEdited, this, [this] { barTyped(); });
        m_barEdit->onKey = [this](QKeyEvent *e) { return barKey(e, false); };
        m_barWith->onKey = [this](QKeyEvent *e) { return barKey(e, true); };
        m_bar = new QWidget;
        auto *bl = new QHBoxLayout(m_bar);
        bl->setContentsMargins(4, 2, 4, 2);
        bl->addWidget(m_barLabel);
        bl->addWidget(m_barEdit, 2);
        bl->addWidget(m_barWith, 2);
        bl->addWidget(m_barAll);
        m_bar->hide();

        m_status = new QLabel;
        m_status->setContentsMargins(6, 2, 6, 2);
        auto *lay = new QVBoxLayout(this);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);
        lay->addWidget(m_tabs, 1);
        lay->addWidget(m_bar);
        lay->addWidget(m_status);

        if (m_dialogs)
            askChanges = [this](const QString &name, bool canStay) {
                const auto b = QMessageBox::question(this, QStringLiteral("Changes not saved"), QStringLiteral("%1 has changes that are not saved.").arg(name),
                                                     canStay ? QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel : QMessageBox::Save | QMessageBox::Discard,
                                                     QMessageBox::Save);
                return b == QMessageBox::Save ? 's' : b == QMessageBox::Discard ? 'd' : 'c';
            };
        m_font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        m_colors = edColorsFor(palette());
        loadKeys();
        if (m_persist) {
            QSettings st;
            m_opt.indent  = qBound(INDENT_MIN, st.value(QStringLiteral("editor/indent"), 4).toInt(), INDENT_MAX);
            m_opt.numbers = st.value(QStringLiteral("editor/numbers"), true).toBool();
            m_opt.reopen  = st.value(QStringLiteral("editor/reopen"), true).toBool();
        }
        CodeEdit::INDENT = m_opt.indent;
        CodeEdit::NUMBERS = m_opt.numbers;
        if (m_persist && m_opt.reopen) {         /* the files that were open, and the one that was in front */
            QSettings st;
            const QStringList files = st.value(QStringLiteral("editor/files")).toStringList();
            const QString front = st.value(QStringLiteral("editor/front")).toString();
            for (const QString &p : files)
                if (QFileInfo::exists(p)) openPath(p);
            for (int i = 0; i < m_tabs->count(); i++) if (at(i)->path == front) m_tabs->setCurrentIndex(i);
        }
        if (m_tabs->count() == 0) newBuffer();
    }

    /* The program is leaving: the files written to run buffers that have no
     * file go with it. (Called by the window on every way out; the program
     * ends by _Exit, which runs no destructor.) */
    void dropScratch() { for (const QString &p : std::as_const(m_scratch)) QFile::remove(p); m_scratch.clear(); }

    /* ---- the look, from the window ---- */
    void setLook(const QFont &mono, const EdColors &c)
    {
        m_font = mono; m_colors = c;
        for (int i = 0; i < m_tabs->count(); i++) { at(i)->setFont(mono); at(i)->setColors(c); }
    }
    void setWords(const QSet<QString> &bi)
    {
        m_bi = bi;
        for (int i = 0; i < m_tabs->count(); i++) at(i)->setWords(bi);
    }

    /* ---- buffers ---- */
    CodeEdit *current() const { return qobject_cast<CodeEdit *>(m_tabs->currentWidget()); }
    CodeEdit *at(int i) const { return qobject_cast<CodeEdit *>(m_tabs->widget(i)); }
    int count() const { return m_tabs->count(); }
    QString nameOf(const CodeEdit *e) const { return e->path.isEmpty() ? e->title : QFileInfo(e->path).fileName(); }

    CodeEdit *newBuffer()
    {
        auto *e = make();
        e->title = QStringLiteral("untitled-%1").arg(++m_untitled);
        m_tabs->setCurrentIndex(m_tabs->addTab(e, e->title));
        e->setFocus();
        say();
        return e;
    }
    /* a buffer for a file that does not exist yet: it has its name, and nothing is written until it is saved */
    CodeEdit *newNamed(const QString &p)
    {
        const QString full = QFileInfo(p).absoluteFilePath();
        for (int i = 0; i < m_tabs->count(); i++)
            if (at(i)->path == full) { m_tabs->setCurrentIndex(i); return at(i); }
        CodeEdit *e = spare();
        if (!e) {
            e = make();
            m_tabs->setCurrentIndex(m_tabs->addTab(e, QString()));
        }
        e->path = full;
        retitle(e);
        e->setFocus();
        note(QStringLiteral("%1 is new: nothing is written until it is saved").arg(nameOf(e)));
        return e;
    }
    void busy() { m_busy = true; }                /* (said when the command is over: it clears the note first) */
    /* a file, in a buffer of its own (the one it is already in, if it is open) */
    bool openPath(const QString &p)
    {
        const QString full = QFileInfo(p).absoluteFilePath();
        for (int i = 0; i < m_tabs->count(); i++)
            if (at(i)->path == full) { m_tabs->setCurrentIndex(i); return true; }
        QFile f(full);
        if (!f.open(QIODevice::ReadOnly)) { note(QStringLiteral("cannot read %1: %2").arg(p, f.errorString())); return false; }
        const QString text = QString::fromUtf8(f.readAll());
        CodeEdit *e = spare();
        if (!e) {
            e = make();
            m_tabs->setCurrentIndex(m_tabs->addTab(e, QString()));
        }
        e->path = full;
        e->setPlainText(text);
        e->document()->setModified(false);
        retitle(e);
        e->setFocus();
        remember();
        say();
        return true;
    }
    bool saveTo(CodeEdit *e, const QString &p)
    {
        const QString full = QFileInfo(p).absoluteFilePath();
        QSaveFile f(full);
        QByteArray bytes = e->toPlainText().toUtf8();
        if (!bytes.isEmpty() && !bytes.endsWith('\n')) bytes.append('\n');   /* a text file ends its last line */
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
            note(QStringLiteral("cannot write %1: %2").arg(p, f.errorString()));
            return false;
        }
        e->path = full;
        e->document()->setModified(false);
        retitle(e);
        remember();
        note(QStringLiteral("wrote %1").arg(full));
        return true;
    }
    /* What Preferences sets for the editor: the step of an indent, numbered
     * lines, and whether the files that were open are opened again. */
    struct Options { int indent = 4; bool numbers = true; bool reopen = true; };
    Options options() const { return m_opt; }
    void setOptions(Options o)
    {
        m_opt = o;
        CodeEdit::INDENT = o.indent;
        CodeEdit::NUMBERS = o.numbers;
        for (int i = 0; i < m_tabs->count(); i++) at(i)->optionsChanged();
        if (!m_persist) return;
        QSettings st;
        st.setValue(QStringLiteral("editor/indent"), o.indent);
        st.setValue(QStringLiteral("editor/numbers"), o.numbers);
        st.setValue(QStringLiteral("editor/reopen"), o.reopen);
    }

    /* What is to become of a buffer with changes: 's' save it, 'd' let them
     * go, 'c' stay. The window asks with a box; a test answers from its
     * script (edanswer); with neither there is nobody to ask. */
    std::function<char(const QString &name, bool canStay)> askChanges;

    /* force: without asking. Otherwise a buffer with changes asks first (or, where there is nobody to ask, stays). */
    bool closeAt(int i, bool force)
    {
        CodeEdit *e = at(i);
        if (!e) return false;
        if (!force && e->document()->isModified()) {
            if (!askChanges) { note(QStringLiteral("%1 has changes: save it first").arg(nameOf(e))); return false; }
            m_tabs->setCurrentIndex(i);
            const char a = askChanges(nameOf(e), true);
            if (a == 'c') return false;
            if (a == 's' && !save(e)) return false;
        }
        m_tabs->removeTab(i);
        e->deleteLater();
        if (m_tabs->count() == 0) newBuffer();
        remember();
        say();
        return true;
    }
    /* The program is leaving: every buffer with changes is asked about.
     * False: stay. canStay is false when the session has already ended
     * (quit() at the prompt): then there is no staying, only save or not. */
    bool mayClose(bool canStay = true)
    {
        if (!askChanges) return true;
        for (int i = 0; i < m_tabs->count(); i++) {
            CodeEdit *e = at(i);
            if (!e->document()->isModified()) continue;
            m_tabs->setCurrentIndex(i);
            const char a = askChanges(nameOf(e), canStay);
            if (a == 'c' && canStay) return false;
            if (a == 's' && !save(e) && canStay) return false;
        }
        return true;
    }

    /* ---- commands: the pane's own, and the buffer's passed on ---- */
    void command(const QString &cmd)
    {
        CodeEdit *e = current();
        if (!e) return;
        m_asked.clear();
        m_note.clear();
        if (cmd == QStringLiteral("new")) newBuffer();
        else if (cmd == QStringLiteral("open")) {
            if (!m_dialogs) { m_asked = cmd; return; }
            const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Open"), e->path.isEmpty() ? QDir::currentPath() : QFileInfo(e->path).path(),
                                                           QStringLiteral("Cozy scripts (*.cz);;all files (*)"));
            if (!p.isEmpty()) openPath(p);
        }
        else if (cmd == QStringLiteral("save")) save(e);
        else if (cmd == QStringLiteral("save-as")) saveAs(e);
        else if (cmd == QStringLiteral("close")) closeAt(m_tabs->currentIndex(), false);
        else if (cmd == QStringLiteral("next-buffer")) m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
        else if (cmd == QStringLiteral("prev-buffer")) m_tabs->setCurrentIndex((m_tabs->currentIndex() + m_tabs->count() - 1) % m_tabs->count());
        else if (cmd == QStringLiteral("run")) {
            /* a buffer with a file is saved and run from it; one without is run from a scratch file, and stays unsaved */
            QString p = e->path;
            if (!p.isEmpty()) { if (e->document()->isModified() && !saveTo(e, p)) return; }
            else {
                p = QDir::temp().filePath(QStringLiteral("cozy-%1-%2.cz").arg(QCoreApplication::applicationPid()).arg(e->title));
                QFile f(p);
                QByteArray bytes = e->toPlainText().toUtf8();
                if (!bytes.endsWith('\n')) bytes.append('\n');
                if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()) { note(QStringLiteral("cannot write %1").arg(p)); return; }
                if (!m_scratch.contains(p)) m_scratch.append(p);
            }
            emit runFile(p);
        }
        else if (cmd == QStringLiteral("run-lines")) {
            const QString t = e->linesToRun();
            if (t.trimmed().isEmpty()) e->lineRan();                 /* an empty line: nothing to run, and on */
            else if (runner && runner(t)) e->lineRan();
            else { note(QStringLiteral("the session is busy: run them at the prompt")); return; }
        }
        else if (cmd == QStringLiteral("find"))      barOpen(BAR_FIND, false);
        else if (cmd == QStringLiteral("find-back")) barOpen(BAR_FIND, true);
        else if (cmd == QStringLiteral("replace"))   barOpen(BAR_REPLACE, false);
        else if (cmd == QStringLiteral("goto-line")) barOpen(BAR_GOTO, false);
        else if (cmd == QStringLiteral("find-next")) findStep(false);
        else if (cmd == QStringLiteral("find-prev")) findStep(true);
        else if (cmd == QStringLiteral("quit")) barClose(false);
        else if (cmd == QStringLiteral("help")) { const QString w = e->wordAtCursor(); if (!w.isEmpty()) emit helpOn(w); }
        else if (cmd == QStringLiteral("console")) emit toConsole();
        else if (!m_inBuffer) {                  /* the buffer's own: and if it is nobody's, it comes back here once */
            m_inBuffer = true;
            e->command(cmd);
            m_inBuffer = false;
        }
        if (m_busy) { m_busy = false; m_note = QStringLiteral("the session is busy: run it at the prompt"); }
        say();
    }

    /* lines for the prompt; false if the session cannot take them now */
    std::function<bool(const QString &)> runner;

    /* ---- keys ---- */
    const KeyMap &keys() const { return m_map; }
    void setKeys(const KeyMap &m) { m_map = m; m_keyProblems.clear(); saveKeys(); say(); emit keysChanged(); }
    /* beside the window's settings: in the platform's place for them, or where COZY_QT_CONFIG says */
    static QString keysPath()
    {
        if (!qEnvironmentVariableIsEmpty("COZY_QT_CONFIG")) return QString::fromLocal8Bit(qgetenv("COZY_QT_CONFIG")) + QStringLiteral("/cozy/keys");
        return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/keys");
    }
    void editKeys()
    {
        KeysDialog d(m_map, this, m_persist ? keysPath() : QString(), m_keyProblems);
        if (d.exec() == QDialog::Accepted) setKeys(d.map());
    }
    QStringList keyProblems() const { return m_keyProblems; }

    /* ---- for the test ---- */
    QString status() const { return m_status->text(); }
    QString asked() const { return m_asked; }
    Bar bar() const { return m_barMode; }
    void barType(const QString &t, bool with = false)       /* (typed, key by key, over what stood there) */
    {
        QLineEdit *box = with ? m_barWith : m_barEdit;
        box->selectAll();
        if (t.isEmpty()) { QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier); QCoreApplication::sendEvent(box, &del); }
        for (QChar ch : t) {
            QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, QString(ch));
            QCoreApplication::sendEvent(box, &ev);
        }
    }
    void barPress(const QString &chord, bool with = false)
    {
        const QKeySequence ks = QKeySequence::fromString(chord, QKeySequence::PortableText);
        if (ks.count() != 1) return;
        QKeyEvent ev(QEvent::KeyPress, ks[0].key(), ks[0].keyboardModifiers());
        QCoreApplication::sendEvent(with ? m_barWith : m_barEdit, &ev);
    }
    void pressAll() { m_barAll->click(); }
    QString tabText(int i) const { return m_tabs->tabText(i); }
    int currentIndex() const { return m_tabs->currentIndex(); }

signals:
    void runFile(const QString &path);
    void helpOn(const QString &word);
    void toConsole();
    void keysChanged();

private:
    /* the line edit of the mini-bar: its keys are the pane's to read first */
    class BarEdit : public QLineEdit {
    public:
        std::function<bool(QKeyEvent *)> onKey;
    protected:
        bool event(QEvent *e) override
        {
            if (e->type() == QEvent::ShortcutOverride) { e->accept(); return true; }   /* Esc, Ctrl+S, F3: ours here */
            return QLineEdit::event(e);
        }
        void keyPressEvent(QKeyEvent *e) override { if (!onKey || !onKey(e)) QLineEdit::keyPressEvent(e); }
    };

    /* the one buffer there is, if it is nameless, empty and untouched: it makes way for a file */
    CodeEdit *spare() const
    {
        CodeEdit *e = current();
        return e && m_tabs->count() == 1 && e->path.isEmpty() && !e->document()->isModified() && e->document()->isEmpty() ? e : nullptr;
    }
    CodeEdit *make()
    {
        auto *e = new CodeEdit(&m_map);
        e->setFont(m_font);
        e->setColors(m_colors);
        e->setWords(m_bi);
        connect(e, &CodeEdit::paneCommand, this, &EditorPane::command);
        connect(e, &CodeEdit::moved, this, [this] { if (m_barMode == BAR_NONE) m_note.clear(); say(); });   /* a note lasts until the cursor moves */
        connect(e, &CodeEdit::stateChanged, this, [this] { say(); });
        connect(e, &CodeEdit::said, this, [this](const QString &w) { note(w); });
        connect(e->document(), &QTextDocument::modificationChanged, this, [this, e] { retitle(e); say(); });
        return e;
    }
    void retitle(CodeEdit *e)
    {
        const int i = m_tabs->indexOf(e);
        if (i < 0) return;
        m_tabs->setTabText(i, nameOf(e) + (e->document()->isModified() ? QStringLiteral(" *") : QString()));
        m_tabs->setTabToolTip(i, e->path.isEmpty() ? QStringLiteral("not saved yet") : e->path);
    }
    bool save(CodeEdit *e) { return e->path.isEmpty() ? saveAs(e) : saveTo(e, e->path); }
    bool saveAs(CodeEdit *e)
    {
        if (!m_dialogs) { m_asked = QStringLiteral("save-as"); return false; }
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Save"), e->path.isEmpty() ? QDir::current().filePath(e->title + QStringLiteral(".cz")) : e->path,
                                                       QStringLiteral("Cozy scripts (*.cz);;all files (*)"));
        return !p.isEmpty() && saveTo(e, p);
    }
    void remember()
    {
        if (!m_persist) return;
        QStringList files;
        for (int i = 0; i < m_tabs->count(); i++) if (!at(i)->path.isEmpty()) files.append(at(i)->path);
        QSettings st;
        st.setValue(QStringLiteral("editor/files"), files);
        st.setValue(QStringLiteral("editor/front"), current() ? current()->path : QString());
    }
    void loadKeys()
    {
        m_keyProblems.clear();
        if (!m_persist) return;
        QFile f(keysPath());
        if (!f.open(QIODevice::ReadOnly)) return;
        m_map = KeyMap::fromFile(QString::fromUtf8(f.readAll()), &m_keyProblems);
    }
    void saveKeys()
    {
        if (!m_persist) return;
        QDir().mkpath(QFileInfo(keysPath()).path());
        QSaveFile f(keysPath());
        if (f.open(QIODevice::WriteOnly)) { f.write(m_map.toFile().toUtf8()); f.commit(); }
    }

    /* ---- the mini-bar ---- */
    void barOpen(Bar mode, bool backward)
    {
        CodeEdit *e = current();
        if (!e) return;
        if (m_barMode == BAR_FIND && mode == BAR_FIND) {     /* the find key again: the next match, that way */
            if (m_barEdit->text().isEmpty() && !m_lastPat.isEmpty()) { m_barEdit->setText(m_lastPat); barTyped(); }
            else findStep(backward);
            return;
        }
        m_barMode = mode;
        m_backward = backward;
        m_origin = e->textCursor();
        m_barLabel->setText(mode == BAR_GOTO ? QStringLiteral("Line") : mode == BAR_REPLACE ? QStringLiteral("Replace") : backward ? QStringLiteral("Find back") : QStringLiteral("Find"));
        m_barWith->setVisible(mode == BAR_REPLACE);
        m_barAll->setVisible(mode == BAR_REPLACE);
        const QString sel = e->textCursor().selectedText();
        m_barEdit->setText(mode != BAR_GOTO && !sel.isEmpty() && !sel.contains(QChar(0x2029)) ? sel : QString());
        m_bar->show();
        m_barEdit->setFocus();
        m_barEdit->selectAll();
        if (mode != BAR_GOTO) barTyped();
        say();
    }
    /* keep: the place the search came to stays; else the cursor goes back where the search began */
    void barClose(bool keep)
    {
        if (m_barMode == BAR_NONE) return;
        CodeEdit *e = current();
        if (m_barMode != BAR_GOTO && !m_barEdit->text().isEmpty()) m_lastPat = m_barEdit->text();
        if (e) {
            if (!keep && m_barMode != BAR_GOTO) e->setTextCursor(m_origin);
            e->setSearchMarks({});
            e->setFocus();
        }
        m_barMode = BAR_NONE;
        m_bar->hide();
        m_matches.clear();
        m_note.clear();                          /* "match 2 of 4" is the bar's to say, while it is open */
        say();
    }
    QTextDocument::FindFlags flags(const QString &pat, bool backward) const
    {
        QTextDocument::FindFlags fl;
        if (pat != pat.toLower()) fl |= QTextDocument::FindCaseSensitively;
        if (backward) fl |= QTextDocument::FindBackward;
        return fl;
    }
    /* the pattern changed: mark every match, and stand on the first from where the search began */
    void barTyped()
    {
        CodeEdit *e = current();
        if (!e || m_barMode == BAR_GOTO || m_barMode == BAR_NONE) return;
        const QString pat = m_barEdit->text();
        m_matches.clear();
        QList<QTextEdit::ExtraSelection> marks;
        if (!pat.isEmpty()) {
            QTextEdit::ExtraSelection x;
            x.format.setBackground(QColor(244, 166, 58, 90));
            for (QTextCursor c = e->document()->find(pat, 0, flags(pat, false)); !c.isNull(); c = e->document()->find(pat, c, flags(pat, false))) {
                m_matches.append(c.selectionStart());
                if (marks.size() < 2000) { x.cursor = c; marks.append(x); }
            }
        }
        e->setSearchMarks(marks);
        m_note.clear();
        if (pat.isEmpty()) { e->setTextCursor(m_origin); say(); return; }
        QTextCursor from = m_origin;
        from.setPosition(m_backward ? m_origin.selectionEnd() : m_origin.selectionStart());
        land(e->document()->find(pat, from, flags(pat, m_backward)), pat, m_backward);
    }
    void findStep(bool backward)
    {
        CodeEdit *e = current();
        if (!e) return;
        const QString pat = m_barMode == BAR_FIND || m_barMode == BAR_REPLACE ? m_barEdit->text() : m_lastPat;
        if (pat.isEmpty()) { note(QStringLiteral("nothing to find yet")); return; }
        m_note.clear();
        land(e->document()->find(pat, e->textCursor(), flags(pat, backward)), pat, backward);
    }
    /* stand on a match; with none that way, start again from the other end and say so */
    void land(QTextCursor c, const QString &pat, bool backward)
    {
        CodeEdit *e = current();
        if (c.isNull()) {
            QTextCursor edge(e->document());
            if (backward) edge.movePosition(QTextCursor::End);
            c = e->document()->find(pat, edge, flags(pat, backward));
            if (c.isNull()) { m_note = QStringLiteral("not found"); say(); return; }
            m_note = backward ? QStringLiteral("from the bottom") : QStringLiteral("from the top");
        }
        e->setTextCursor(c);
        e->centerCursor();
        if (m_matches.isEmpty())                 /* (the bar is closed: find-next on the last pattern) */
            for (QTextCursor m = e->document()->find(pat, 0, flags(pat, false)); !m.isNull(); m = e->document()->find(pat, m, flags(pat, false)))
                m_matches.append(m.selectionStart());
        const int k = int(m_matches.indexOf(c.selectionStart()));
        m_note = QStringLiteral("match %1 of %2%3").arg(k + 1).arg(m_matches.size()).arg(m_note.isEmpty() ? QString() : QStringLiteral(" \u00b7 ") + m_note);
        if (m_barMode == BAR_NONE) m_matches.clear();
        say();
    }
    void replaceOne()
    {
        CodeEdit *e = current();
        const QString pat = m_barEdit->text();
        if (!e || pat.isEmpty()) return;
        QTextCursor c = e->textCursor();
        const Qt::CaseSensitivity cs = pat != pat.toLower() ? Qt::CaseSensitive : Qt::CaseInsensitive;
        if (c.hasSelection() && c.selectedText().compare(pat, cs) == 0) {
            c.insertText(m_barWith->text());
            e->setTextCursor(c);
            m_origin = c;
            barTyped();                          /* the matches have moved: count them again, stand on the next */
        } else findStep(false);
    }
    void replaceAll()
    {
        CodeEdit *e = current();
        const QString pat = m_barEdit->text();
        if (!e || pat.isEmpty()) return;
        int n = 0;
        QTextCursor c(e->document());
        c.beginEditBlock();
        for (QTextCursor m = e->document()->find(pat, 0, flags(pat, false)); !m.isNull(); m = e->document()->find(pat, m, flags(pat, false))) {
            m.insertText(m_barWith->text());
            n++;
        }
        c.endEditBlock();
        barClose(true);
        note(QStringLiteral("%1 replaced").arg(n));
    }
    /* a key in the mini-bar. True: it was the bar's. */
    bool barKey(QKeyEvent *e, bool inWith)
    {
        const QString chord = KeyMap::chordOf(e);
        const QString cmd = chord.isEmpty() || KeyMap::isTyping(e) ? QString() : m_map.commandFor(chord);
        const bool enter = e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
        if (e->key() == Qt::Key_Escape || cmd == QStringLiteral("quit")) { barClose(false); return true; }
        if (m_barMode == BAR_GOTO) {
            if (!enter) return false;
            CodeEdit *ed = current();
            bool ok = false;
            const int n = m_barEdit->text().trimmed().toInt(&ok);
            if (!ok || n < 1) { note(QStringLiteral("a line number, from 1")); return true; }
            QTextBlock b = ed->document()->findBlockByNumber(qMin(n, ed->document()->blockCount()) - 1);
            QTextCursor c(b);
            ed->setTextCursor(c);
            ed->centerCursor();
            barClose(true);
            return true;
        }
        if (cmd == QStringLiteral("find") || cmd == QStringLiteral("find-next") || e->key() == Qt::Key_Down) { findStep(false); return true; }
        if (cmd == QStringLiteral("find-back") || cmd == QStringLiteral("find-prev") || e->key() == Qt::Key_Up) { findStep(true); return true; }
        if (enter) {
            if (m_barMode == BAR_FIND) barClose(true);
            else if (!inWith) { m_barWith->setFocus(); m_barWith->selectAll(); }
            else if (e->modifiers() & Qt::AltModifier) replaceAll();
            else replaceOne();
            return true;
        }
        return false;
    }

    void note(const QString &w) { m_note = w; say(); }
    void say()
    {
        CodeEdit *e = current();
        if (!e) { m_status->clear(); return; }
        const QTextCursor c = e->textCursor();
        QStringList parts{ nameOf(e) + (e->document()->isModified() ? QStringLiteral(" (changed)") : QString()),
                           QStringLiteral("line %1 of %2, column %3").arg(c.blockNumber() + 1).arg(e->document()->blockCount()).arg(c.positionInBlock() + 1),
                           QStringLiteral("keys: %1%2").arg(m_map.preset(), m_map.changed() ? QStringLiteral(", changed") : QString()) };
        if (e->markSet()) parts.append(QStringLiteral("mark set"));
        if (!e->prefix().isEmpty()) parts.append(e->prefix() + QStringLiteral(" \u2026"));
        /* lines of the keys file that could not be used: said until the keys are set again (Editor, Keys) */
        if (!m_keyProblems.isEmpty())
            parts.append(QStringLiteral("keys file, %1%2").arg(m_keyProblems.first(), m_keyProblems.size() > 1 ? QStringLiteral(" (and %1 more: Editor, Keys)").arg(m_keyProblems.size() - 1) : QString()));
        if (!m_note.isEmpty()) parts.append(m_note);
        m_status->setText(parts.join(QStringLiteral(" \u00b7 ")));
    }

    const bool    m_persist, m_dialogs;
    bool          m_busy = false;
    Options       m_opt;
    QStringList   m_scratch;             /* files written to run buffers that have no file */
    QTabWidget   *m_tabs{};
    QWidget      *m_bar{};
    QLabel       *m_barLabel{}, *m_status{};
    BarEdit      *m_barEdit{}, *m_barWith{};
    QToolButton  *m_barAll{};
    Bar           m_barMode = BAR_NONE;
    bool          m_backward = false;
    QTextCursor   m_origin;
    QVector<int>  m_matches;
    QString       m_lastPat, m_note, m_asked;
    bool          m_inBuffer = false;
    KeyMap        m_map;
    QStringList   m_keyProblems;
    QFont         m_font;
    EdColors      m_colors;
    QSet<QString> m_bi;
    int           m_untitled = 0;
};

/* ================= main window ============================================== */

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(Bridge *b, OutputPump *pump, bool persist, bool dialogs) : m_b(b), m_pump(pump), m_persist(persist)
    {
        setWindowTitle(QStringLiteral("Cozy %1").arg(QString::fromUtf8(cozy_gui_version())));
        resize(1280, 840);
        for (const QString &d : { QCoreApplication::applicationDirPath() + QStringLiteral("/docs"),
                                  QCoreApplication::applicationDirPath() + QStringLiteral("/../share/cozy/docs") }) {
            QIcon icon(d + QStringLiteral("/logo.png"));
            if (!icon.availableSizes().isEmpty()) { setWindowIcon(icon); break; }
        }

        m_defaultMono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        m_defaultMono.setStyleHint(QFont::TypeWriter);
        m_mono = m_defaultMono;

        /* centre: the console is the command line */
        m_console = new Console;
        m_console->completer = [this](const QString &line, int point, int *start) { return completions(line, point, start); };
        connect(m_console, &Console::command, this, &MainWindow::onCommand);
        connect(m_console, &Console::endOfInput, this, [this] { if (m_parked && m_ask == COZY_ASK_PROMPT) sendEof(); });
        connect(m_console, &Console::breakRequested, this, &MainWindow::onBreak);
        setCentralWidget(m_console);
        /* A pane put above or below the console is as wide as the console: the
         * columns of panes at the sides run the window's whole height. */
        setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);
        setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
        setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
        setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

        /* left: workspace and history */
        m_ws = new QTreeWidget;
        m_ws->setRootIsDecorated(false);
        m_ws->setUniformRowHeights(true);
        m_ws->setHeaderLabels({ QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("") });
        m_ws->header()->setStretchLastSection(true);
        connect(m_ws, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it, int) {
            if (it->data(0, Qt::UserRole + 1).toBool()) return;                 /* a package's line */
            if (it->data(0, Qt::UserRole).toBool()) viewValue(it->text(0));
            else m_console->insertAtPrompt(it->text(0));
        });
        m_wsDock = makeDock(QStringLiteral("Workspace"), m_ws, "workspace");
        addDockWidget(Qt::LeftDockWidgetArea, m_wsDock);

        m_history = new QListWidget;
        connect(m_history, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it) {
            if (m_parked && m_ask == COZY_ASK_PROMPT) m_console->injectAndSubmit(it->data(Qt::UserRole).toString());
        });
        QDockWidget *historyDock = m_histDock = makeDock(QStringLiteral("History"), m_history, "history");
        addDockWidget(Qt::LeftDockWidgetArea, historyDock);

        m_pkgs = new PackagesPane;
        m_pkgDock = makeDock(QStringLiteral("Packages"), m_pkgs, "packages");
        addDockWidget(Qt::LeftDockWidgetArea, m_pkgDock);
        tabifyDockWidget(historyDock, m_pkgDock);
        historyDock->raise();
        connect(m_pkgs, &PackagesPane::asked, this, &MainWindow::onPackage);

        /* right: data and plots, tabbed */
        m_grid = new GridModel(m_b);
        m_gridView = new QTableView;
        m_gridView->setModel(m_grid);
        m_gridView->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_gridView->horizontalHeader()->setDefaultSectionSize(96);
        connect(m_gridView, &QTableView::doubleClicked, this, [this](const QModelIndex &ix) {
            /* a record's field list: a field that has a grid opens */
            if (m_grid->headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() != QStringLiteral("field")) return;
            const QString sub = m_grid->path() + QChar('.') + m_grid->textAt(ix.row(), 0);
            long r, c; bool ok = false;
            if (m_b->tryIdle()) { ok = cozy_gui_shape(sub.toUtf8().constData(), &r, &c, nullptr, 0); m_b->idle.unlock(); }
            if (ok) viewValue(sub);
        });
        m_gridTitle = new QLabel(QStringLiteral("double-click an array, a table or a record in the workspace"));
        m_gridTitle->setContentsMargins(6, 3, 6, 3);
        m_gridUp = new QToolButton;
        m_gridUp->setText(QStringLiteral("\u2191 up"));
        m_gridUp->setEnabled(false);
        connect(m_gridUp, &QToolButton::clicked, this, [this] {
            const int dot = m_grid->path().lastIndexOf(QChar('.'));
            if (dot > 0) viewValue(m_grid->path().left(dot));
        });
        auto *gridTop = new QHBoxLayout;
        gridTop->setContentsMargins(0, 0, 0, 0);
        gridTop->addWidget(m_gridUp);
        gridTop->addWidget(m_gridTitle, 1);
        auto *gridBox = new QWidget;
        auto *gridLay = new QVBoxLayout(gridBox);
        gridLay->setContentsMargins(0, 0, 0, 0);
        gridLay->setSpacing(0);
        gridLay->addLayout(gridTop);
        gridLay->addWidget(m_gridView, 1);
        m_dataDock = makeDock(QStringLiteral("Data"), gridBox, "data");
        addDockWidget(Qt::RightDockWidgetArea, m_dataDock);

        m_plot = new PlotView;
        m_plot->step = [this](int d) { showPlot(m_plotAt + d); };
        m_plotLabel = new QLabel;
        m_plotLabel->setContentsMargins(6, 3, 6, 3);
        auto *prev = new QToolButton; prev->setText(QStringLiteral("\u2190"));
        auto *next = new QToolButton; next->setText(QStringLiteral("\u2192"));
        connect(prev, &QToolButton::clicked, this, [this] { showPlot(m_plotAt - 1); });
        connect(next, &QToolButton::clicked, this, [this] { showPlot(m_plotAt + 1); });
        auto *plotTop = new QHBoxLayout;
        plotTop->setContentsMargins(0, 0, 0, 0);
        plotTop->addWidget(prev); plotTop->addWidget(next); plotTop->addWidget(m_plotLabel, 1);
        auto *plotBox = new QWidget;
        auto *plotLay = new QVBoxLayout(plotBox);
        plotLay->setContentsMargins(0, 0, 0, 0);
        plotLay->setSpacing(0);
        plotLay->addLayout(plotTop);
        plotLay->addWidget(m_plot, 1);
        m_plotDock = makeDock(QStringLiteral("Plots"), plotBox, "plots");
        addDockWidget(Qt::RightDockWidgetArea, m_plotDock);
        tabifyDockWidget(m_dataDock, m_plotDock);

        m_docs = new DocsPane(m_b);
        m_docsDock = makeDock(QStringLiteral("Docs"), m_docs, "docs");
        addDockWidget(Qt::RightDockWidgetArea, m_docsDock);
        tabifyDockWidget(m_plotDock, m_docsDock);
        connect(m_docs, &DocsPane::wanted, this, [this] {
            m_docsDock->show();
            m_docsDock->raise();
            if (!m_docsSized && !m_docsDock->isFloating() && m_docsDock->width() < 520) resizeDocks({ m_docsDock }, { 560 }, Qt::Horizontal);
            m_docsSized = true;                  /* once: after that the width is the user's */
        });
        connect(m_docs, &DocsPane::leave, this, [this] { m_docsLeft++; m_console->setFocus(); });
        m_editor = new EditorPane(m_persist, dialogs);
        m_editorDock = makeDock(QStringLiteral("Editor"), m_editor, "editor");
        addDockWidget(Qt::RightDockWidgetArea, m_editorDock);
        tabifyDockWidget(m_docsDock, m_editorDock);
        m_dataDock->raise();
        connect(m_editor, &EditorPane::runFile, this, [this](const QString &path) {
            /* (as one would type it: a file under the working directory by its name there) */
            const QString rel = QDir::current().relativeFilePath(path);
            if (atPrompt()) m_console->injectAndSubmit(QStringLiteral("run(%1)").arg(quoted(rel.startsWith(QStringLiteral("..")) ? path : rel)));
            else m_editor->busy();
        });
        m_editor->runner = [this](const QString &text) { return atPrompt() && m_console->runLines(text); };
        connect(m_editor, &EditorPane::helpOn, this, [this](const QString &w) { m_docs->help(w); });
        connect(m_editor, &EditorPane::toConsole, this, [this] { m_console->setFocus(); });
        connect(m_editor, &EditorPane::keysChanged, this, [this] { editorMenu(); });
        /* (after the Docs pane exists: two of the Packages pane's buttons open it) */
        connect(m_pkgs, &PackagesPane::read, this, [this](const QString &name) {
            m_docs->openDocAt(QStringLiteral("packages"), QStringLiteral(" %1.cz ").arg(name));
        });
        connect(m_pkgs, &PackagesPane::names, this, [this](const QString &name) { m_docs->help(name); });
        connect(m_docsDock, &QDockWidget::visibilityChanged, this, [this](bool on) { if (on && m_shown) m_docs->broughtForward(); });
        m_dataDock->raise();

        /* toolbar and menus */
        auto *tb = addToolBar(QStringLiteral("Session"));
        tb->setObjectName(QStringLiteral("toolbar_session"));
        tb->setMovable(false);
        QAction *aRun = tb->addAction(QStringLiteral("Run script\u2026"));
        aRun->setShortcut(QKeySequence::Open);
        connect(aRun, &QAction::triggered, this, [this] {
            if (!atPrompt()) return;
            QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Run a script"), QDir::currentPath(),
                                                     QStringLiteral("Cozy scripts (*.cz);;all files (*)"));
            if (!p.isEmpty()) m_console->injectAndSubmit(QStringLiteral("run(%1)").arg(quoted(p)));
        });
        QAction *aCd = tb->addAction(QStringLiteral("Folder\u2026"));
        connect(aCd, &QAction::triggered, this, [this] {
            if (!atPrompt()) return;
            QString p = QFileDialog::getExistingDirectory(this, QStringLiteral("Working folder"), QDir::currentPath());
            if (!p.isEmpty()) m_console->injectAndSubmit(QStringLiteral("cd(%1)").arg(quoted(p)));
        });
        tb->addSeparator();
        m_breakAct = tb->addAction(QStringLiteral("Break"));
        m_breakAct->setEnabled(false);
        connect(m_breakAct, &QAction::triggered, this, &MainWindow::onBreak);

        auto *file = menuBar()->addMenu(QStringLiteral("&File"));
        file->addAction(aRun);
        file->addAction(aCd);
        file->addSeparator();
        QAction *aPrefs = file->addAction(QStringLiteral("&Preferences\u2026"));
        aPrefs->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
        aPrefs->setMenuRole(QAction::PreferencesRole);       /* (a Mac puts it where its users look for it) */
        connect(aPrefs, &QAction::triggered, this, [this] { showPrefs(); });
        file->addSeparator();
        QAction *aQuit = file->addAction(QStringLiteral("&Quit"));
        aQuit->setShortcut(QKeySequence::Quit);
        connect(aQuit, &QAction::triggered, this, &QWidget::close);

        auto *session = menuBar()->addMenu(QStringLiteral("&Session"));
        session->addAction(m_breakAct);
        QAction *aClear = session->addAction(QStringLiteral("&Clear the console"));
        connect(aClear, &QAction::triggered, this, [this] { m_console->clearScreen(); });

        /* The editor's commands, with the keys the map gives them now. The
         * keys are shown, not registered: they are the editor's when the
         * editor has the keyboard, and nobody's otherwise. */
        m_edMenu = menuBar()->addMenu(QStringLiteral("&Editor"));
        static const struct { const char *cmd, *label; } items[] = {
            { "new", "&New" }, { "open", "&Open\u2026" }, { "save", "&Save" }, { "save-as", "Save &as\u2026" }, { "close", "&Close" },
            { nullptr, nullptr },
            { "run", "&Run the file" }, { "run-lines", "Run the &lines" },
            { nullptr, nullptr },
            { "undo", "&Undo" }, { "redo", "Re&do" }, { "comment", "Co&mment" }, { "duplicate-line", "Du&plicate the line" },
            { nullptr, nullptr },
            { "find", "&Find\u2026" }, { "replace", "R&eplace\u2026" }, { "goto-line", "&Go to a line\u2026" },
        };
        for (const auto &it : items) {
            if (!it.cmd) { m_edMenu->addSeparator(); continue; }
            QAction *a = m_edMenu->addAction(QString::fromUtf8(it.label));
            a->setData(QString::fromLatin1(it.cmd));
            a->setProperty("label", QString::fromUtf8(it.label));
            const QString cmd = QString::fromLatin1(it.cmd);
            connect(a, &QAction::triggered, this, [this, cmd] { showEditor(); m_editor->command(cmd); });
        }
        m_edMenu->addSeparator();
        /* The map in use, to be seen and changed here. Each map keeps what
         * was changed in it, so going from one to the other loses nothing. */
        auto *mapMenu = m_edMenu->addMenu(QStringLiteral("Key &map"));
        auto *mapGroup = new QActionGroup(this);
        static const char *const MAP_LABEL[] = { "&Notepad++", "&MicroEMACS" };
        const QStringList maps = KeyMap::presets();
        for (int i = 0; i < maps.size() && i < 2; i++) {
            QAction *a = mapMenu->addAction(QString::fromLatin1(MAP_LABEL[i]));
            a->setCheckable(true);
            mapGroup->addAction(a);
            m_mapActs[i] = a;
            const QString name = maps.at(i);
            connect(a, &QAction::triggered, this, [this, name] { KeyMap m = m_editor->keys(); m.setPreset(name); m_editor->setKeys(m); });
        }
        QAction *aEdKeys = m_edMenu->addAction(QStringLiteral("&Keys\u2026"));
        connect(aEdKeys, &QAction::triggered, this, [this] { m_editor->editKeys(); });
        editorMenu();

        auto *view = menuBar()->addMenu(QStringLiteral("&View"));
        /* Ctrl+0 is the console, Ctrl+1 to Ctrl+7 the panes: shown if it was
         * hidden, brought in front of the panes it shares a place with, and
         * given the keyboard. */
        for (int i = 0; i < PANE_COUNT; i++) {
            QAction *a = view->addAction(QString::fromLatin1(PANE_LABEL[i]));
            a->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(i)));
            a->setData(QStringLiteral("pane:%1").arg(QString::fromLatin1(PANE_KEY[i])));
            connect(a, &QAction::triggered, this, [this, i] { goTo(i); });
        }
        view->addSeparator();
        auto *shown = view->addMenu(QStringLiteral("&Panes shown"));
        for (int i = 1; i < PANE_COUNT; i++) shown->addAction(paneDock(i)->toggleViewAction());
        auto *layouts = view->addMenu(QStringLiteral("La&yout"));
        for (int i = 0; i < LAYOUT_COUNT; i++) {
            QAction *a = layouts->addAction(QString::fromLatin1(LAYOUT_LABEL[i]));
            a->setData(QStringLiteral("layout:%1").arg(QString::fromLatin1(LAYOUT_KEY[i])));
            connect(a, &QAction::triggered, this, [this, i] { applyLayout(i); });
        }
        view->addSeparator();
        auto *themeMenu = view->addMenu(QStringLiteral("&Theme"));
        auto *themeGroup = new QActionGroup(this);
        for (int i = 0; i < THEME_COUNT; ++i) {
            QAction *a = themeMenu->addAction(QString::fromUtf8(THEME_NAME[i]));
            a->setCheckable(true);
            themeGroup->addAction(a);
            m_themeActs[i] = a;
            connect(a, &QAction::triggered, this, [this, i] { applyTheme(i); });
        }
        m_splashAct = view->addAction(QStringLiteral("Show the &cover at start"));
        m_splashAct->setCheckable(true);
        connect(m_splashAct, &QAction::toggled, this, [this](bool on) { m_splashWanted = on; saveLook(); });
        view->addSeparator();
        QAction *aFont = view->addAction(QStringLiteral("Console &font\u2026"));
        connect(aFont, &QAction::triggered, this, [this] {
            bool ok = false;
            QFont f = QFontDialog::getFont(&ok, m_mono, this, QStringLiteral("Console font"), QFontDialog::MonospacedFonts);
            if (!ok) return;
            m_mono = f; applyMono(); saveLook();
        });
        QAction *aBig = view->addAction(QStringLiteral("&Larger text"));
        aBig->setShortcuts({ QKeySequence(QKeySequence::ZoomIn), QKeySequence(QStringLiteral("Ctrl+=")) });
        connect(aBig, &QAction::triggered, this, [this] { zoom(+1); });
        QAction *aSmall = view->addAction(QStringLiteral("&Smaller text"));
        aSmall->setShortcut(QKeySequence::ZoomOut);
        connect(aSmall, &QAction::triggered, this, [this] { zoom(-1); });
        QAction *aReset = view->addAction(QStringLiteral("&Default font"));      /* (Ctrl+0 was its key until 0.2.17: the console's now) */
        connect(aReset, &QAction::triggered, this, [this] { zoom(0); });

        auto *help = menuBar()->addMenu(QStringLiteral("&Help"));
        for (int i = 0; i < m_docs->docCount(); i++) {
            QAction *a = help->addAction(m_docs->pageTitle(i));
            connect(a, &QAction::triggered, this, [this, i] { m_docs->openPage(i); m_docs->focusText(); });
        }
        help->addSeparator();
        m_helpWordAct = help->addAction(QStringLiteral("Help on the &name at the cursor"));
        m_helpWordAct->setShortcut(QKeySequence(Qt::Key_F1));
        connect(m_helpWordAct, &QAction::triggered, this, [this] {
            const QString w = m_console->wordAtCursor();
            if (w.isEmpty()) m_docs->askHelp(); else m_docs->help(w);
        });
        QAction *aLook = help->addAction(QStringLiteral("&Look up\u2026"));
        connect(aLook, &QAction::triggered, this, [this] { m_docs->askHelp(); });
        QAction *aKeys = help->addAction(QStringLiteral("Pager &keys"));
        connect(aKeys, &QAction::triggered, this, [this] { m_docs->openPage(m_docs->keysPage()); });
        QAction *aAbout = help->addAction(QStringLiteral("&About Cozy"));
        connect(aAbout, &QAction::triggered, this, [this] { QDialog *d = aboutDialog(); d->exec(); d->deleteLater(); });
        help->addSeparator();
        for (const char *cmd : { "help", "tutor" }) {
            const QString c = QString::fromUtf8(cmd);
            QAction *a = help->addAction(QStringLiteral("Type \u201c%1\u201d").arg(c));
            connect(a, &QAction::triggered, this, [this, c] { if (atPrompt()) m_console->injectAndSubmit(c); });
        }

        m_state = new QLabel;
        statusBar()->addPermanentWidget(m_state);

        /* the wiring to the REPL's side */
        connect(m_pump, &OutputPump::chunk, this, &MainWindow::onChunk, Qt::QueuedConnection);
        connect(m_b, &Bridge::historyAdded, this, &MainWindow::onHistory, Qt::QueuedConnection);
        connect(m_b, &Bridge::plotWritten, this, &MainWindow::onPlot, Qt::QueuedConnection);
        connect(m_b, &Bridge::packagesAsked, this, [this] { m_pkgDock->show(); m_pkgDock->raise(); }, Qt::QueuedConnection);

        resizeDocks({ findChild<QDockWidget *>(QStringLiteral("dock_workspace")), m_dataDock }, { 270, 400 }, Qt::Horizontal);
        m_defaultState = saveState(LAYOUT_VERSION);
        int theme = THEME_SYSTEM;
        if (m_persist) {
            QSettings st;
            /* a window nobody has set up yet is Cozy; one with a theme chosen keeps it */
            theme = themeOf(st.value(QStringLiteral("look/theme"), QStringLiteral("cozy")).toString());
            m_splashWanted = st.value(QStringLiteral("look/splash"), true).toBool();
            const QString fam = st.value(QStringLiteral("look/fontFamily")).toString();
            if (!fam.isEmpty()) m_mono.setFamily(fam);
            const double pt = st.value(QStringLiteral("look/fontSize")).toDouble();
            if (pt >= FONT_MIN && pt <= FONT_MAX) m_mono.setPointSizeF(pt);
            restoreGeometry(st.value(QStringLiteral("window/geometry")).toByteArray());
            restoreState(st.value(QStringLiteral("window/state")).toByteArray(), LAYOUT_VERSION);
            loadHistoryFile();
        }
        applyMono();
        applyTheme(theme);
        { QSignalBlocker bl(m_splashAct); m_splashAct->setChecked(m_splashWanted); }
        setBusy(true);
    }

    /* ---- the panes: going to one, and where they are ---- */
    enum { PANE_CONSOLE, PANE_EDITOR, PANE_WORKSPACE, PANE_DATA, PANE_PLOTS, PANE_HISTORY, PANE_PACKAGES, PANE_DOCS, PANE_COUNT };
    static constexpr const char *PANE_KEY[PANE_COUNT]   = { "console", "editor", "workspace", "data", "plots", "history", "packages", "docs" };
    static constexpr const char *PANE_LABEL[PANE_COUNT] = { "&Console", "&Editor", "&Workspace", "&Data", "P&lots", "&History", "Pac&kages", "D&ocs" };
    QDockWidget *paneDock(int pane) const
    {
        switch (pane) {
        case PANE_EDITOR:    return m_editorDock;
        case PANE_WORKSPACE: return m_wsDock;
        case PANE_DATA:      return m_dataDock;
        case PANE_PLOTS:     return m_plotDock;
        case PANE_HISTORY:   return m_histDock;
        case PANE_PACKAGES:  return m_pkgDock;
        case PANE_DOCS:      return m_docsDock;
        default:             return nullptr;     /* the console is the window's centre, not a pane that can be put away */
        }
    }
    /* what takes the keyboard in a pane */
    QWidget *paneWidget(int pane) const
    {
        if (pane < 0 || pane >= PANE_COUNT) return nullptr;
        switch (pane) {
        case PANE_EDITOR:    return m_editor->current();
        case PANE_WORKSPACE: return m_ws;
        case PANE_DATA:      return m_gridView;
        case PANE_PLOTS:     return m_plot;
        case PANE_HISTORY:   return m_history;
        case PANE_PACKAGES:  return m_pkgs->list();
        case PANE_DOCS:      return m_docs->textWidget();
        default:             return m_console;
        }
    }
    static int paneOf(const QString &key)
    {
        for (int i = 0; i < PANE_COUNT; i++) if (key == QLatin1String(PANE_KEY[i])) return i;
        return -1;
    }
    void goTo(int pane)
    {
        if (pane == PANE_EDITOR) showEditor();
        else if (QDockWidget *d = paneDock(pane)) { d->show(); d->raise(); }
        if (QWidget *w = paneWidget(pane)) w->setFocus(Qt::ShortcutFocusReason);
    }

    /* Layouts to start from; after that every pane can still be dragged by
     * its title to another place, and the window remembers where. */
    enum { LAYOUT_BESIDE, LAYOUT_BELOW, LAYOUT_ABOVE, LAYOUT_CONSOLE, LAYOUT_COUNT };
    static constexpr const char *LAYOUT_KEY[LAYOUT_COUNT]   = { "beside", "below", "above", "console" };
    static constexpr const char *LAYOUT_LABEL[LAYOUT_COUNT] = { "Editor &beside the console", "Editor b&elow the console",
                                                                "Editor &above the console", "The &console alone" };
    void applyLayout(int which)
    {
        restoreState(m_defaultState, LAYOUT_VERSION);        /* every pane where it came, shown, not floating */
        m_editorSized = false;                               /* (and the editor as narrow as it came: the next showing widens it) */
        if (which == LAYOUT_BELOW || which == LAYOUT_ABOVE) {
            addDockWidget(which == LAYOUT_BELOW ? Qt::BottomDockWidgetArea : Qt::TopDockWidgetArea, m_editorDock);
            resizeDocks({ m_editorDock }, { qMax(160, centralWidget()->height() / 2) }, Qt::Vertical);
        } else if (which == LAYOUT_BESIDE) {
            showEditor();                                    /* a layout named for the editor shows it: in front of its tabs, at a width to write in */
        } else if (which == LAYOUT_CONSOLE) {
            for (int i = 1; i < PANE_COUNT; i++) paneDock(i)->hide();
        }
    }

    /* ---- Preferences ---- */
    static double pointsOf(const QFont &f) { return f.pointSizeF() > 0 ? f.pointSizeF() : QFontInfo(f).pointSizeF(); }     /* (a font given in pixels has no points of its own) */
    Prefs prefsNow() const
    {
        Prefs p;
        p.theme = QString::fromLatin1(THEME_KEY[m_theme]);
        p.fontFamily = QFontInfo(m_mono).family();
        p.fontSize = pointsOf(m_mono);
        p.cover = m_splashWanted;
        p.keyMap = m_editor->keys().preset();
        const EditorPane::Options o = m_editor->options();
        p.indent = o.indent; p.numbers = o.numbers; p.reopen = o.reopen;
        return p;                                /* (no layout: the panes stay where they are unless one is asked for) */
    }
    /* the window as it comes to someone who has set nothing */
    Prefs prefsDefault() const
    {
        Prefs p;
        p.theme = QStringLiteral("cozy");
        p.fontFamily = QFontInfo(m_defaultMono).family();
        p.fontSize = pointsOf(m_defaultMono);
        p.keyMap = QStringLiteral("notepad++");
        p.layout = QString::fromLatin1(LAYOUT_KEY[LAYOUT_BESIDE]);
        return p;
    }
    /* Each value goes where its own menu item would have put it, and is kept as that item keeps it. */
    void applyPrefs(const Prefs &p)
    {
        const Prefs def = prefsDefault();
        if (p.fontFamily == def.fontFamily && qFuzzyCompare(p.fontSize, def.fontSize)) m_mono = m_defaultMono;     /* (so that "the default" stays the system's, whatever that becomes) */
        else { m_mono.setFamily(p.fontFamily); m_mono.setPointSizeF(p.fontSize); }
        m_splashAct->setChecked(p.cover);        /* (the View menu's item: it keeps the choice itself) */
        applyTheme(themeOf(p.theme));            /* (which lays the fonts again, a new theme or not) */
        saveLook();                              /* (a font alone is kept by nothing above) */
        KeyMap m = m_editor->keys();
        m.setPreset(p.keyMap);
        m_editor->setKeys(m);
        m_editor->setOptions({ p.indent, p.numbers, p.reopen });
        for (int i = 0; i < LAYOUT_COUNT; i++) if (p.layout == QLatin1String(LAYOUT_KEY[i])) applyLayout(i);
    }
    void showPrefs()
    {
        if (m_prefs) { m_prefs->activateWindow(); return; }       /* one dialog: asked for again, it is the one that is open */
        QStringList keys, labels;
        for (int i = 0; i < LAYOUT_COUNT; i++) { keys.append(QString::fromLatin1(LAYOUT_KEY[i])); labels.append(QString::fromLatin1(LAYOUT_LABEL[i])); }
        const QString where = m_persist ? QStringLiteral("Kept in %1").arg(QDir::toNativeSeparators(QSettings().fileName()))
                                        : QStringLiteral("This session keeps nothing (a test).");
        m_prefs = new PrefsDialog(prefsNow(), keys, labels, where, this);
        m_prefs->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_prefs, &PrefsDialog::wanted, this, [this] { applyPrefs(m_prefs->prefs()); });
        connect(m_prefs, &PrefsDialog::defaultsWanted, this, [this] { m_prefs->set(prefsDefault()); });
        m_prefs->show();
    }

    /* ---- the editor ---- */
    void showEditor()
    {
        m_editorDock->show();
        m_editorDock->raise();
        /* (the first time. Above or below the console it is as wide as the console, and asking changes nothing there) */
        if (!m_editorSized && !m_editorDock->isFloating() && m_editorDock->width() < 560) resizeDocks({ m_editorDock }, { 620 }, Qt::Horizontal);
        m_editorSized = true;                    /* once: after that the width is the user's */
    }
    void editorMenu()
    {
        const auto acts = m_edMenu->actions();
        for (QAction *a : acts) {
            const QString cmd = a->data().toString();
            if (cmd.isEmpty()) continue;
            QStringList keys = m_editor->keys().keysOf(cmd);
            keys.sort();
            a->setText(keys.isEmpty() ? a->property("label").toString() : a->property("label").toString() + QChar('\t') + keys.join(QStringLiteral(", ")));
        }
        const int at = int(KeyMap::presets().indexOf(m_editor->keys().preset()));
        if (at >= 0 && at < 2 && m_mapActs[at]) m_mapActs[at]->setChecked(true);
    }
    /* the language's words for the editor's colours: the reserved ones, and the builtins' names */
    void editorWords()
    {
        QSet<QString> bi;
        QStringList all;
        if (m_b->tryIdle()) { cozy_gui_complete("", addName, &all); m_b->idle.unlock(); }
        for (const QString &n : std::as_const(all)) bi.insert(n);       /* (a reserved word among them is coloured as one: the colourer asks that first) */
        m_editor->setWords(bi);
    }

    /* ---- the cover ---- */
    bool splashWanted() const { return m_splashWanted; }
    /* Over the window while the session starts: until the first prompt, and a
     * second and a half at least, so that it can be seen; a click sends it away. */
    void showSplash()
    {
        m_splash = new QSplashScreen(coverPixmap(devicePixelRatioF()), Qt::WindowStaysOnTopHint);
        m_splash->show();
        m_splashSince.start();
    }
    QDialog *aboutDialog()
    {
        auto *d = new QDialog(this);
        d->setWindowTitle(QStringLiteral("About Cozy"));
        auto *pic = new QLabel;
        pic->setObjectName(QStringLiteral("cover"));
        pic->setPixmap(coverPixmap(devicePixelRatioF()));
        auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(box, &QDialogButtonBox::rejected, d, &QDialog::reject);
        auto *lay = new QVBoxLayout(d);
        lay->setContentsMargins(0, 0, 0, 8);
        lay->addWidget(pic);
        lay->addWidget(box);
        return d;
    }

    /* ---- the test driver (--test FILE) ---- */
    void testRun(const QString &file, const QString &outDir)
    {
        m_test = true;
        m_testDir = outDir;
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) { fail(QStringLiteral("cannot read %1").arg(file)); return; }
        m_script = QString::fromUtf8(f.readAll()).split(QChar('\n'));
        if (!m_script.isEmpty() && m_script.last().isEmpty()) m_script.removeLast();
        /* (two minutes for a script, unless COZY_QT_TEST_SECONDS says more: under valgrind the program is twenty times slower) */
        const int patience = qMax(120, qEnvironmentVariableIntValue("COZY_QT_TEST_SECONDS"));
        QTimer::singleShot(patience * 1000, this, [this] { fail(QStringLiteral("timed out at script line %1").arg(m_scriptAt)); verdict(); });
    }

protected:
    void closeEvent(QCloseEvent *e) override
    {
        if (!m_closing && !m_editor->mayClose()) { e->ignore(); return; }     /* a buffer with changes, and Cancel */
        if (m_done) { saveWindow(); QMainWindow::closeEvent(e); return; }
        /* the REPL is still there: tell it the input has ended, stop what
         * it is running, and leave when it has left (or in three seconds) */
        e->ignore();
        if (m_closing) return;
        m_closing = true;
        saveWindow();
        m_console->dropPending();
        m_b->breakRunning();
        m_b->closeDown();
        QTimer::singleShot(3000, this, [] { std::_Exit(0); });
    }

private slots:
    void onChunk(const QString &text, int kind)
    {
        m_pump->pending.fetch_sub(1);
        if (kind == OutputPump::PROMPT) { onParked(); return; }
        if (kind == OutputPump::ENDED) {
            if (m_b->endByExit) onQuitRequested(m_b->endCode); else onFinished(m_b->endCode);
            return;
        }
        if (kind == OutputPump::PAGE) { onPage(text); return; }
        if (m_test) m_stream += text;
        m_console->appendOutput(text, kind == OutputPump::ERR);
    }

    /* What the REPL would have handed a pager (cozy_gui.h): `manual` asking
     * for a document, or an entry's output under `more on`. Output that fits
     * the console goes there, as at a terminal; the rest is the Docs pane's,
     * which takes the keyboard as a pager does, until q. */
    void onPage(const QString &text)
    {
        const int nl = int(text.indexOf(QChar('\n')));
        const QString what = nl < 0 ? text : text.left(nl), body = nl < 0 ? QString() : text.mid(nl + 1);
        if (what.startsWith(QStringLiteral("doc"))) {
            m_docs->openDoc(what.mid(4));
            m_docs->focusText();
        } else if (what.startsWith(QStringLiteral("edit"))) {    /* `edit [file]`: with no file, the editor as it stands; a file that is not there yet is a new buffer of that name */
            showEditor();
            const QString path = what.mid(5);
            if (path.isEmpty()) { }
            else if (QFileInfo::exists(path)) m_editor->openPath(path);
            else m_editor->newNamed(path);
        } else if (what == QStringLiteral("page")) {
            if (body.count(QChar('\n')) < m_console->visibleLines()) {
                if (m_test) m_stream += body;
                m_console->appendOutput(body, false);
            } else {
                m_docs->output(body);
                m_docs->focusText();
            }
        }
    }

    /* the REPL waits for a line: everything it printed is on the screen */
    void onParked()
    {
        QString prompt;
        { std::lock_guard<std::mutex> lk(m_b->q); m_ask = m_b->ask; prompt = m_b->prompt; }
        m_parked = true;
        if (m_test) m_stream += prompt;
        refreshPanes();
        m_docs->atPrompt();
        setBusy(false);
        m_console->setInlinePrompt(m_ask != COZY_ASK_PROMPT);
        m_console->showPrompt(prompt);
        if (!m_shown) {
            m_shown = true;
            m_console->setFocus();
            editorWords();
            if (m_splash)
                QTimer::singleShot(int(qMax<qint64>(0, SPLASH_MS - m_splashSince.elapsed())), this, [this] {
                    if (m_splash) { m_splash->finish(this); m_splash->deleteLater(); m_splash = nullptr; }
                });
            if (m_docsDock->isVisible() && !m_docs->visibleRegion().isEmpty()) m_docs->broughtForward();   /* the layout came back with it in front */
        }
        if (m_test) QTimer::singleShot(0, this, &MainWindow::testStep);
    }

    void onCommand(const QString &line)
    {
        if (!m_parked) return;
        m_parked = false;
        setBusy(true);
        m_b->answer(line.toUtf8(), false, false);
        for (const QString &bc : std::as_const(m_testBusy))       /* checks to make while this line runs */
            QTimer::singleShot(150, this, [this, bc] {
                const int r = bc.section(QChar(' '), 0, 0).toInt(), c = bc.section(QChar(' '), 1, 1).toInt();
                const QString want = bc.section(QChar(' '), 2);
                const QString got = m_grid->data(m_grid->index(r - 1, c - 1), Qt::DisplayRole).toString();
                check(!m_parked && got == want, QStringLiteral("while running (%1), cell (%2, %3) of %4 reads \"%5\", wanted \"%6\"")
                          .arg(m_parked ? "it was not" : "it was").arg(r).arg(c).arg(m_grid->path(), got, want));
            });
        m_testBusy.clear();
        if (!m_testViewBusy.isEmpty()) {         /* open a value while this line runs */
            const QString path = m_testViewBusy;
            m_testViewBusy.clear();
            QTimer::singleShot(150, this, [this, path] {
                viewValue(path);
                check(!m_parked && m_gridTitle->text() == path + QStringLiteral(": at the next prompt") && m_grid->rowCount() == 0,
                      QStringLiteral("opened while running, the grid's title is \"%1\" with %2 rows").arg(m_gridTitle->text()).arg(m_grid->rowCount()));
            });
        }
        if (!m_testPkgBusy.isEmpty()) {          /* click a package's box while this line runs */
            const QString name = m_testPkgBusy;
            m_testPkgBusy.clear();
            QTimer::singleShot(150, this, [this, name] {
                const bool before = m_pkgs->ticked(name);
                const int builds = m_pkgs->builds();
                m_pkgs->click(name);
                /* (the list as it was, box for box, and not a new one: a list made again inside the click frees the item Qt is in) */
                check(!m_parked && m_pkgs->ticked(name) == before && m_pkgs->builds() == builds && m_pkgs->note().contains(QStringLiteral("the session is busy")),
                      QStringLiteral("a box clicked while running: it reads %1 (was %2), the list was made again %3 times, and the pane says \"%4\"")
                          .arg(m_pkgs->ticked(name)).arg(before).arg(m_pkgs->builds() - builds).arg(m_pkgs->note()));
            });
        }
        if (!m_testEdBusy.isEmpty()) {           /* an editor command (run, run-lines) while this line runs */
            const QString cmd = m_testEdBusy;
            m_testEdBusy.clear();
            QTimer::singleShot(150, this, [this, cmd] {
                const QTextCursor was = m_editor->current()->textCursor();
                const int lines = m_console->document()->blockCount();
                m_editor->command(cmd);
                check(!m_parked && m_editor->status().contains(QStringLiteral("the session is busy")) && m_editor->current()->textCursor() == was &&
                      m_console->document()->blockCount() == lines,
                      QStringLiteral("%1 while running: the editor says \"%2\", its cursor %3, the console has %4 lines (had %5)")
                          .arg(cmd, m_editor->status(), m_editor->current()->textCursor() == was ? "stayed" : "moved").arg(m_console->document()->blockCount()).arg(lines));
            });
        }
        if (!m_testHelpBusy.isEmpty()) {         /* ask for help while this line runs */
            const QString what = m_testHelpBusy;
            m_testHelpBusy.clear();
            QTimer::singleShot(150, this, [this, what] {
                m_docs->help(what);
                check(!m_parked && m_docs->text().contains(QStringLiteral("help %1: at the next prompt").arg(what)),
                      QStringLiteral("help asked while running: the page reads \"%1\"").arg(m_docs->text().left(80)));
            });
        }
        if (m_testCloseMs > 0) { QTimer::singleShot(m_testCloseMs, this, [this] { close(); }); m_testCloseMs = 0; }
        if (m_testBreakMs > 0) {
            const int ms = m_testBreakMs;
            m_testBreakMs = 0;
            m_testBreakArmed = true;
            QTimer::singleShot(ms, this, [this] { m_testBreakArmed = false; onBreak(); });
        }
    }

    void sendEof()
    {
        if (!m_parked) return;
        m_console->abandonLine();
        m_parked = false;
        setBusy(true);
        m_b->answer(QByteArray(), true, false);
    }

    /* Break. Running: the VM stops at its next loop pass or call. Waiting:
     * the question is abandoned, as Ctrl-C abandons it at a terminal (an
     * entry half typed, input(), pause()). */
    void onBreak()
    {
        if (!m_parked) { m_b->breakRunning(); return; }
        m_console->dropPending();
        m_console->abandonLine();
        m_parked = false;
        setBusy(true);
        m_b->answer(QByteArray(), false, true);
    }

    void onHistory(const QString &entry)
    {
        m_console->historyAdd(entry);
        addHistoryItem(entry);
        if (m_persist) appendHistoryFile(entry);
    }

    void onPlot(const QString &path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return;
        m_plots.append({ QFileInfo(path).fileName(), f.readAll() });
        showPlot(int(m_plots.size()) - 1);
        m_plotDock->show();
        m_plotDock->raise();
    }

    /* A box in the Packages pane, or its button. The pane loads nothing:
     * the line is typed at the prompt, where it is seen, kept in the history,
     * and answered by the REPL like any other. */
    void onPackage(const QString &name, const QString &label, bool load)
    {
        if (!atPrompt()) {
            m_pkgs->refuse(QStringLiteral("the session is busy: packages are loaded and unloaded at the prompt"));
            return;
        }
        m_console->injectAndSubmit(load ? QStringLiteral("load(%1)").arg(quoted(name)) : QStringLiteral("clear(%1)").arg(quoted(label)));
    }

    void onQuitRequested(int code)
    {
        m_editor->mayClose(false);               /* the session is over: buffers with changes can still be saved */
        saveWindow();
        if (m_test) { m_quitCode = code; verdict(); return; }
        std::_Exit(code);
    }

    void onFinished(int rc)
    {
        m_done = true;
        m_editor->mayClose(false);
        if (m_test) { verdict(); return; }
        saveWindow();
        std::_Exit(rc);          /* not exit(): the pump's thread is still reading, and has nothing to tidy */
    }

private:
    static constexpr int    LAYOUT_VERSION = 4;      /* 2: the Docs pane (0.2.12); 3: Packages (0.2.13); 4: the editor (0.2.15) */
    static constexpr int    SPLASH_MS = 1500;

    QDockWidget *makeDock(const QString &title, QWidget *w, const char *key)
    {
        auto *d = new QDockWidget(title);
        d->setObjectName(QStringLiteral("dock_%1").arg(QString::fromUtf8(key)));
        d->setWidget(w);
        return d;
    }

    bool atPrompt() const { return m_parked && m_ask == COZY_ASK_PROMPT && m_console->hasPrompt(); }

    static QString quoted(const QString &s)
    {
        QString q = s;
        q.replace(QChar('\\'), QStringLiteral("\\\\"));
        q.replace(QChar('"'), QStringLiteral("\\\""));
        return QChar('"') + q + QChar('"');
    }

    void setBusy(bool busy)
    {
        m_breakAct->setEnabled(busy || (m_parked && m_ask != COZY_ASK_PROMPT));
        m_state->setText(busy ? QStringLiteral("running")
                              : m_ask == COZY_ASK_PROMPT ? QDir::currentPath() : QStringLiteral("waiting for an answer"));
    }

    /* ---- panes: read while the REPL waits ---- */
    struct WsRow { QString name, kind, detail; bool pkg, viewable; };
    static void wsRow(void *ud, const char *name, bool pkg, const char *kind, const char *detail, bool viewable)
    {
        static_cast<QVector<WsRow> *>(ud)->append({ QString::fromUtf8(name), QString::fromUtf8(kind),
                                                    QString::fromUtf8(detail), pkg, viewable });
    }
    static void pkgRow(void *ud, const char *name, const char *label, bool loaded, int names, const char *about)
    {
        static_cast<QVector<PackagesPane::Row> *>(ud)->append({ QString::fromUtf8(name), QString::fromUtf8(label),
                                                                QString::fromUtf8(about), loaded, names });
    }
    void refreshPanes()
    {
        QVector<WsRow> rows;
        QVector<PackagesPane::Row> pkgs;
        if (!m_b->tryIdle()) return;             /* the REPL has moved on: the panes keep what they show */
        cozy_gui_workspace(wsRow, &rows);
        cozy_gui_packages(pkgRow, &pkgs);
        m_b->idle.unlock();
        m_pkgs->refresh(pkgs);
        /* the list is rebuilt at every prompt: keep the place the user had
         * scrolled to. (The grid keeps its own: a model that is reset to the
         * same shape leaves the view where it was.) */
        const int wsAt = m_ws->verticalScrollBar()->value();
        m_ws->clear();
        for (const WsRow &r : rows) {
            auto *it = new QTreeWidgetItem(m_ws, { r.name, r.kind, r.detail });
            it->setData(0, Qt::UserRole, r.viewable);
            it->setData(0, Qt::UserRole + 1, r.pkg);
            if (r.pkg) { QFont f = it->font(0); f.setItalic(true); it->setFont(0, f); }
            it->setToolTip(0, r.viewable ? QStringLiteral("double-click to open in Data")
                                         : r.pkg ? QStringLiteral("who %1 lists its names").arg(QFileInfo(r.name).baseName())
                                                 : QStringLiteral("double-click to put the name at the prompt"));
        }
        fitWorkspace();
        m_wsRows = rows;
        m_ws->verticalScrollBar()->setValue(wsAt);
        m_grid->refresh();
        gridChrome();
    }

    void viewValue(const QString &path)
    {
        m_grid->setPath(path);
        gridChrome();
        m_dataDock->show();
        m_dataDock->raise();
    }
    void gridChrome()
    {
        if (m_grid->path().isEmpty()) return;
        m_gridTitle->setText(m_grid->valid() ? m_grid->title()
                             : m_grid->waiting() ? QStringLiteral("%1: at the next prompt").arg(m_grid->path())
                             : QStringLiteral("%1: nothing to show (not an array, a table, a record or a sparse matrix)").arg(m_grid->path()));
        m_gridUp->setEnabled(m_grid->path().contains(QChar('.')));
    }

    void showPlot(int k)
    {
        if (m_plots.isEmpty()) return;
        m_plotAt = qBound(0, k, int(m_plots.size()) - 1);
        m_plotOk = m_plot->show(m_plots.at(m_plotAt).svg);
        m_plotLabel->setText(QStringLiteral("%1 of %2: %3").arg(m_plotAt + 1).arg(m_plots.size()).arg(m_plots.at(m_plotAt).name));
    }

    /* ---- Tab: names, or file names inside a string ---- */
    static bool addName(void *ud, const char *name) { static_cast<QStringList *>(ud)->append(QString::fromUtf8(name)); return true; }
    QStringList completions(const QString &line, int point, int *start)
    {
        const QString before = line.left(point);
        int quotes = 0;
        for (int i = 0; i < before.size(); i++) {
            if (before.at(i) == QChar('\\') && i + 1 < before.size()) { i++; continue; }
            if (before.at(i) == QChar('"')) quotes++;
        }
        QStringList out;
        if (quotes % 2 == 1) {                   /* a path: complete its last component */
            const int q = before.lastIndexOf(QChar('"')) + 1;
            const QString typed = before.mid(q);
            const int slash = typed.lastIndexOf(QChar('/'));
            const QString dir = slash >= 0 ? typed.left(slash + 1) : QString();
            const QString stem = typed.mid(slash + 1);
            *start = q + (slash + 1);
            QDir d(dir.isEmpty() ? QStringLiteral(".") : dir);
            const auto entries = d.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
            for (const QFileInfo &fi : entries)
                if (fi.fileName().startsWith(stem)) out.append(fi.fileName() + (fi.isDir() ? QStringLiteral("/") : QString()));
            return out;
        }
        int s = point;
        while (s > 0 && (before.at(s - 1).isLetterOrNumber() || before.at(s - 1) == QChar('_'))) --s;
        *start = s;
        if (!m_b->tryIdle()) return out;
        cozy_gui_complete(before.mid(s).toUtf8().constData(), addName, &out);
        m_b->idle.unlock();
        return out;
    }

    /* ---- history: the terminal's file, in isocline's escapes, so a session
     * here and a session there recall each other's entries ---- */
    static QString historyPath()
    {
        const QByteArray home = qgetenv("HOME");
        return (home.isEmpty() ? QStringLiteral(".") : QString::fromUtf8(home)) + QStringLiteral("/.cozy_history");
    }
    void loadHistoryFile()
    {
        QFile f(historyPath());
        if (!f.open(QIODevice::ReadOnly)) return;
        const QList<QByteArray> lines = f.readAll().split('\n');
        const int from = qMax(0, int(lines.size()) - 1000);
        for (int i = from; i < lines.size(); i++) {
            const QByteArray &l = lines.at(i);
            if (l.isEmpty() || l.startsWith('#')) continue;
            QByteArray e;
            for (int k = 0; k < l.size(); k++) {
                char c = l.at(k);
                if (c == '\r') continue;
                if (c != '\\' || k + 1 >= l.size()) { e.append(c); continue; }
                c = l.at(++k);
                if (c == 'n') e.append('\n');
                else if (c == 't') e.append('\t');
                else if (c == '\\') e.append('\\');
                else if (c == 'x' && k + 2 < l.size()) { e.append(char(l.mid(k + 1, 2).toInt(nullptr, 16))); k += 2; }
            }
            const QString entry = QString::fromUtf8(e);
            m_console->historyAdd(entry);
            addHistoryItem(entry);
        }
    }
    void appendHistoryFile(const QString &entry)
    {
        QFile f(historyPath());
        if (!f.open(QIODevice::Append)) return;
        QByteArray out;
        for (char c : entry.toUtf8()) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (c == '\\') out.append("\\\\");
            else if (c == '\n') out.append("\\n");
            else if (c == '\r') { }
            else if (c == '\t') out.append("\\t");
            else if (u < ' ' || u > '~' || c == '#') { out.append("\\x"); out.append(QByteArray(1, c).toHex()); }
            else out.append(c);
        }
        if (!out.isEmpty()) { out.append('\n'); f.write(out); }
    }
    void addHistoryItem(const QString &entry)
    {
        if (m_history->count() && m_history->item(m_history->count() - 1)->data(Qt::UserRole).toString() == entry) return;
        QString shown = entry;
        shown.replace(QChar('\n'), QStringLiteral(" \u23ce "));
        auto *it = new QListWidgetItem(shown, m_history);
        it->setData(Qt::UserRole, entry);
        m_history->scrollToBottom();
    }

    /* ---- look ---- */
    static int themeOf(const QString &key)
    {
        for (int i = 0; i < THEME_COUNT; i++) if (key == QLatin1String(THEME_KEY[i])) return i;
        return THEME_SYSTEM;
    }
    void applyTheme(int t)
    {
        t = qBound(0, t, THEME_COUNT - 1);
        const bool cozy = t == THEME_COZY || t == THEME_DUSK;
        if (t != m_theme) {
            QPalette pal = g_sysPalette;
            if (t == THEME_SYSTEM) {
                if (QStyle *s = QStyleFactory::create(g_sysStyle)) qApp->setStyle(s);
            } else {
                if (QStyle *s = QStyleFactory::create(QStringLiteral("Fusion"))) qApp->setStyle(s);
                pal = t == THEME_DARK ? darkPalette() : t == THEME_LIGHT ? lightPalette() : t == THEME_DUSK ? duskPalette() : cozyPalette();
            }
            qApp->setPalette(pal);
            QToolTip::setPalette(pal);
            qApp->setStyleSheet(cozy ? cozySheet(t == THEME_DUSK) : QString());
            QFont ui = g_sysFont;                /* the tagline's face for the window's own words, at the size they had */
            if (cozy && g_brandFonts) ui.setFamilies({ QStringLiteral("Poppins") });
            qApp->setFont(ui);
            m_theme = t;
            saveLook();
        }
        const bool dark = qApp->palette().color(QPalette::Base).lightness() < 128;
        m_console->setErrColor(t == THEME_COZY ? QColor(0xc0, 0x27, 0x1f) : t == THEME_DUSK ? QColor(0xff, 0x8f, 0x73)
                               : dark ? QColor(240, 112, 92) : QColor(200, 60, 40));
        m_console->setPromptColor(t == THEME_COZY ? COZY_ORANGE : t == THEME_DUSK ? COZY_EMBER : QColor());
        m_docs->setHeadLook(cozy && g_brandFonts ? QStringLiteral("Caprasimo") : QString(),
                            t == THEME_COZY ? COZY_ORANGE : t == THEME_DUSK ? COZY_EMBER : QColor());
        if (m_themeActs[t]) m_themeActs[t]->setChecked(true);
        applyMono();                             /* the books take the window's face, and are drawn again on the new ground */
        fitWorkspace();                          /* a heading in another face needs another width */
        m_pkgs->fit();
    }
    void fitWorkspace() { fitColumns(m_ws); }
    void applyMono()
    {
        m_console->setFont(m_mono);
        m_history->setFont(m_mono);
        m_gridView->setFont(m_mono);
        m_gridView->verticalHeader()->setDefaultSectionSize(QFontMetrics(m_mono).height() + 6);
        QFont body = QApplication::font();       /* the books are read at the console's size */
        const double pt = m_mono.pointSizeF() > 0 ? m_mono.pointSizeF() : QFontInfo(m_mono).pointSizeF();
        if (pt > 0) body.setPointSizeF(pt);
        m_docs->setFonts(body, m_mono);
        m_editor->setLook(m_mono, edColorsFor(qApp->palette()));
    }
    void zoom(int d)
    {
        if (d == 0) m_mono = m_defaultMono;
        else {
            double pt = m_mono.pointSizeF();
            if (pt <= 0) pt = QFontInfo(m_mono).pointSizeF();
            if (pt <= 0) pt = 10;
            m_mono.setPointSizeF(qBound(FONT_MIN, pt + d, FONT_MAX));
        }
        applyMono();
        saveLook();
    }
    void saveLook()
    {
        if (!m_persist) return;
        QSettings st;
        st.setValue(QStringLiteral("look/theme"), QString::fromLatin1(THEME_KEY[m_theme]));
        st.setValue(QStringLiteral("look/splash"), m_splashWanted);
        if (m_mono == m_defaultMono) {
            st.remove(QStringLiteral("look/fontFamily"));
            st.remove(QStringLiteral("look/fontSize"));
        } else {
            st.setValue(QStringLiteral("look/fontFamily"), m_mono.family());
            st.setValue(QStringLiteral("look/fontSize"), m_mono.pointSizeF() > 0 ? m_mono.pointSizeF() : QFontInfo(m_mono).pointSizeF());
        }
    }
    void saveWindow()
    {
        m_editor->dropScratch();                 /* (every way out of the program passes here) */
        if (!m_persist) return;
        QSettings st;
        st.setValue(QStringLiteral("window/geometry"), saveGeometry());
        st.setValue(QStringLiteral("window/state"), saveState(LAYOUT_VERSION));
        st.sync();
    }

    /* ---- the test driver ----
     * A script line is typed at the next prompt (or given as the answer to
     * input() or pause()). A line that starts with #! is not typed: it is a
     * check, made while the REPL waits at a prompt. */
    void fail(const QString &what)
    {
        m_failures++;
        dprintf(g_real_err, "cozy-qt test: FAIL line %d: %s\n", m_scriptAt, what.toUtf8().constData());
    }
    void check(bool ok, const QString &what) { m_checks++; if (!ok) fail(what); }

    void testStep()
    {
        if (!m_parked || m_verdictGiven || m_closing) return;    /* (closing: the window ends the session, not the script) */
        while (m_scriptAt < m_script.size()) {
            const QString raw = m_script.at(m_scriptAt++);
            if (!raw.startsWith(QStringLiteral("#!"))) { m_console->injectAndSubmit(raw); return; }
            if (m_ask != COZY_ASK_PROMPT) {
                if (m_testBreakArmed) { m_scriptAt--; return; }   /* a Break is on its way to this question */
                fail(QStringLiteral("a check where the session wants an answer"));
                continue;
            }
            const QString d = raw.mid(2).trimmed();
            const QString verb = d.section(QChar(' '), 0, 0);
            const QString rest = d.section(QChar(' '), 1);
            if (verb == QStringLiteral("shot")) {
                /* painted first: come back when the events have run */
                QTimer::singleShot(250, this, [this, rest] {
                    QDir().mkpath(m_testDir);
                    check(grab().save(m_testDir + QChar('/') + rest), QStringLiteral("could not save the picture %1").arg(rest));
                    testStep();
                });
                return;
            }
            testDirective(verb, rest);
            if (!m_parked) return;               /* the check typed something (a paste): wait for the prompt */
        }
        sendEof();                               /* the script is done: end the session as Ctrl-D does */
    }

    void testDirective(const QString &verb, const QString &rest)
    {
        if (verb == QStringLiteral("view")) {
            viewValue(rest);
        } else if (verb == QStringLiteral("shape")) {            /* #! shape ROWS COLS */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            check(a.size() == 2 && m_grid->valid() && m_grid->rowCount() == a.at(0).toInt() && m_grid->columnCount() == a.at(1).toInt(),
                  QStringLiteral("the grid of %1 is %2 x %3 (valid %4), wanted %5").arg(m_grid->path())
                      .arg(m_grid->rowCount()).arg(m_grid->columnCount()).arg(m_grid->valid()).arg(rest));
        } else if (verb == QStringLiteral("nogrid")) {
            check(!m_grid->valid(), QStringLiteral("%1 has a grid and should have none").arg(m_grid->path()));
        } else if (verb == QStringLiteral("cell")) {             /* #! cell ROW COL TEXT, from 1 */
            const int r = rest.section(QChar(' '), 0, 0).toInt(), c = rest.section(QChar(' '), 1, 1).toInt();
            const QString want = rest.section(QChar(' '), 2);
            const QString got = m_grid->data(m_grid->index(r - 1, c - 1), Qt::DisplayRole).toString();
            check(got == want, QStringLiteral("cell (%1, %2) of %3 reads \"%4\", wanted \"%5\"").arg(r).arg(c).arg(m_grid->path(), got, want));
        } else if (verb == QStringLiteral("left") || verb == QStringLiteral("right")) {   /* #! left ROW COL */
            const int r = rest.section(QChar(' '), 0, 0).toInt(), c = rest.section(QChar(' '), 1, 1).toInt();
            const int al = m_grid->data(m_grid->index(r - 1, c - 1), Qt::TextAlignmentRole).toInt();
            check(bool(al & Qt::AlignLeft) == (verb == QStringLiteral("left")),
                  QStringLiteral("cell (%1, %2) of %3 is not set %4").arg(r).arg(c).arg(m_grid->path(), verb));
        } else if (verb == QStringLiteral("col")) {              /* #! col COL NAME */
            const int c = rest.section(QChar(' '), 0, 0).toInt();
            const QString want = rest.section(QChar(' '), 1);
            const QString got = m_grid->headerData(c - 1, Qt::Horizontal, Qt::DisplayRole).toString();
            check(got == want, QStringLiteral("column %1 of %2 is headed \"%3\", wanted \"%4\"").arg(c).arg(m_grid->path(), got, want));
        } else if (verb == QStringLiteral("title")) {
            check(m_gridTitle->text() == rest, QStringLiteral("the grid's title is \"%1\", wanted \"%2\"").arg(m_gridTitle->text(), rest));
        } else if (verb == QStringLiteral("ws")) {               /* #! ws NAME KIND DETAIL... */
            const QString name = rest.section(QChar(' '), 0, 0), kind = rest.section(QChar(' '), 1, 1), detail = rest.section(QChar(' '), 2);
            bool found = false; QString got;
            for (const WsRow &r : m_wsRows)
                if (r.name == name) { found = r.kind == kind && r.detail == detail; got = r.kind + QChar(' ') + r.detail; }
            check(found, QStringLiteral("the workspace lists %1 as \"%2\", wanted \"%3 %4\"").arg(name, got, kind, detail));
        } else if (verb == QStringLiteral("nows")) {
            bool found = false;
            for (const WsRow &r : m_wsRows) found = found || r.name == rest;
            check(!found, QStringLiteral("the workspace lists %1 and should not").arg(rest));
        } else if (verb == QStringLiteral("wscount")) {
            check(m_wsRows.size() == rest.toInt() && m_ws->topLevelItemCount() == rest.toInt(),
                  QStringLiteral("the workspace has %1 lines (%2 drawn), wanted %3").arg(m_wsRows.size()).arg(m_ws->topLevelItemCount()).arg(rest));
        } else if (verb == QStringLiteral("plots")) {
            check(m_plots.size() == rest.toInt() && (rest.toInt() == 0 || (m_plotOk && m_plot->valid())),
                  QStringLiteral("%1 plots (last one drawn: %2), wanted %3").arg(m_plots.size()).arg(m_plotOk).arg(rest));
        } else if (verb == QStringLiteral("plotat")) {           /* #! plotat 2: which of the session's plots the pane shows */
            check(!m_plots.isEmpty() && m_plotAt + 1 == rest.toInt() && m_plotLabel->text().startsWith(QStringLiteral("%1 of %2").arg(rest).arg(m_plots.size())),
                  QStringLiteral("the pane shows \"%1\", wanted plot %2").arg(m_plotLabel->text(), rest));
        } else if (verb == QStringLiteral("panekey")) {          /* #! panekey plots Left: a key pressed in the widget of the pane that takes keys */
            const QKeySequence ks = QKeySequence::fromString(rest.section(QChar(' '), 1), QKeySequence::PortableText);
            if (QWidget *w = paneWidget(paneOf(rest.section(QChar(' '), 0, 0)))) {
                QKeyEvent press(QEvent::KeyPress, ks[0].key(), ks[0].keyboardModifiers());
                QCoreApplication::sendEvent(w, &press);
            }
        } else if (verb == QStringLiteral("clicktakes")) {       /* #! clicktakes plots yes: a click in the pane gives it the keyboard (Qt's rule for the widget; no mouse is moved here) */
            const QWidget *w = paneWidget(paneOf(rest.section(QChar(' '), 0, 0)));
            const bool takes = w && (w->focusPolicy() & Qt::ClickFocus);
            check(takes == (rest.section(QChar(' '), 1) == QStringLiteral("yes")), QStringLiteral("a click in %1 %2 it the keyboard").arg(rest.section(QChar(' '), 0, 0), takes ? "gives" : "does not give"));
        } else if (verb == QStringLiteral("history")) {          /* the newest entry, a newline written \n */
            QString want = rest; want.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            const QString got = m_console->history().isEmpty() ? QString() : m_console->history().last();
            const QString item = m_history->count() ? m_history->item(m_history->count() - 1)->data(Qt::UserRole).toString() : QString();
            check(got == want && item == want, QStringLiteral("the newest history entry is \"%1\" (pane \"%2\"), wanted \"%3\"").arg(got, item, want));
        } else if (verb == QStringLiteral("tail")) {             /* what stands on the line being typed */
            check(m_console->tailText() == rest, QStringLiteral("the line reads \"%1\", wanted \"%2\"").arg(m_console->tailText(), rest));
        } else if (verb == QStringLiteral("red") || verb == QStringLiteral("plain")) {   /* is this text drawn as an error? */
            /* the last place it stands: the line that typed it comes first, and is never red */
            QTextCursor end(m_console->document());
            end.movePosition(QTextCursor::End);
            QTextCursor c = m_console->document()->find(rest, end, QTextDocument::FindBackward);
            const bool red = !c.isNull() && c.charFormat().foreground().style() != Qt::NoBrush &&
                             c.charFormat().foreground().color() == m_console->errColor();
            check(!c.isNull() && red == (verb == QStringLiteral("red")),
                  QStringLiteral("\"%1\" is %2").arg(rest, c.isNull() ? "not in the console" : red ? "drawn as an error" : "not drawn as an error"));
        } else if (verb == QStringLiteral("stalebreak")) {       /* a Break that arrives while the REPL already waits */
            cozy_gui_break();
        } else if (verb == QStringLiteral("breakfirst")) {       /* a Break between Enter and the REPL's taking the line */
            std::lock_guard<std::mutex> lk(m_b->q);
            m_b->breakAsked = true;
        } else if (verb == QStringLiteral("console")) {
            check(m_console->toPlainText().contains(rest), QStringLiteral("the console does not show \"%1\"").arg(rest));
        } else if (verb == QStringLiteral("noconsole")) {
            check(!m_console->toPlainText().contains(rest), QStringLiteral("the console shows \"%1\"").arg(rest));
        } else if (verb == QStringLiteral("keys")) {
            const QString bad = m_console->selfTest();
            check(bad.isEmpty(), QStringLiteral("console keys: %1").arg(bad));
        } else if (verb == QStringLiteral("tab")) {              /* #! tab TYPED => LINE AFTER TAB */
            const QString typed = rest.section(QStringLiteral(" => "), 0, 0), want = rest.section(QStringLiteral(" => "), 1);
            const QString got = m_console->completeTest(typed);
            check(got == want, QStringLiteral("Tab after \"%1\" gives \"%2\", wanted \"%3\"").arg(typed, got, want));
        } else if (verb == QStringLiteral("break")) {            /* Break this many ms into the next line */
            m_testBreakMs = rest.toInt();
        } else if (verb == QStringLiteral("closeafter")) {       /* close the window this many ms into the next line */
            m_testCloseMs = rest.toInt();
        } else if (verb == QStringLiteral("scroll")) {           /* #! scroll ROW: bring that row of the grid to the top */
            m_gridView->scrollTo(m_grid->index(rest.toInt() - 1, 0), QAbstractItemView::PositionAtTop);
        } else if (verb == QStringLiteral("wsscroll")) {         /* #! wsscroll N: bring line N of the workspace to the top */
            m_ws->scrollToItem(m_ws->topLevelItem(rest.toInt() - 1), QAbstractItemView::PositionAtTop);
        } else if (verb == QStringLiteral("wstop")) {            /* the first line of the workspace that is on screen */
            QTreeWidgetItem *it = m_ws->itemAt(QPoint(4, 4));
            const int top = it ? m_ws->indexOfTopLevelItem(it) + 1 : 0;
            check(top == rest.toInt(), QStringLiteral("the workspace's first line on screen is %1, wanted %2").arg(top).arg(rest));
        } else if (verb == QStringLiteral("toprow")) {           /* the first row of the grid that is on screen */
            const int top = m_gridView->rowAt(0) + 1;
            check(top == rest.toInt(), QStringLiteral("the grid's first row on screen is %1, wanted %2").arg(top).arg(rest));
        } else if (verb == QStringLiteral("viewbusy")) {         /* open this value 150 ms into the next line */
            m_testViewBusy = rest;
        } else if (verb == QStringLiteral("busy")) {             /* #! busy ROW COL TEXT: read 150 ms into the next line */
            m_testBusy.append(rest);
        } else if (verb == QStringLiteral("type")) {             /* put text on the line, and leave it there */
            m_console->typeText(rest);
        } else if (verb == QStringLiteral("ctrlc")) {
            m_console->pressChord(Qt::Key_C);
        } else if (verb == QStringLiteral("ctrld")) {
            m_console->pressChord(Qt::Key_D);
        } else if (verb == QStringLiteral("recall")) {           /* Up this many times, then Enter */
            for (int k = 0; k < rest.toInt(); k++) m_console->pressKey(Qt::Key_Up);
            m_console->pressKey(Qt::Key_Return);
        } else if (verb == QStringLiteral("breakable")) {
            check(m_breakAct->isEnabled() == (rest == QStringLiteral("yes")), QStringLiteral("Break is %1").arg(m_breakAct->isEnabled() ? "enabled" : "disabled"));
        } else if (verb == QStringLiteral("status")) {
            const QString want = rest == QStringLiteral("cwd") ? QDir::currentPath() : rest;
            check(m_state->text() == want, QStringLiteral("the status reads \"%1\", wanted \"%2\"").arg(m_state->text(), want));
        } else if (verb == QStringLiteral("theme")) {
            auto base = [] { return qApp->palette().color(QPalette::Base).lightness(); };
            applyTheme(THEME_DARK);   const bool dark = base() < 128;
            applyTheme(THEME_LIGHT);  const bool light = base() >= 128;
            applyTheme(THEME_SYSTEM);
            check(dark && light && qApp->palette() == g_sysPalette && qApp->font() == g_sysFont && qApp->styleSheet().isEmpty(),
                  QStringLiteral("theme switch (dark %1, light %2)").arg(dark).arg(light));
        } else if (verb == QStringLiteral("doc")) {              /* #! doc TITLE: the page the Docs pane shows, in front */
            const bool front = m_docsDock->isVisible() && !m_docs->visibleRegion().isEmpty();
            check(m_docs->title() == rest && front,
                  QStringLiteral("the Docs pane shows \"%1\" (in front: %2), wanted \"%3\"").arg(m_docs->title()).arg(front).arg(rest));
        } else if (verb == QStringLiteral("pkg")) {              /* #! pkg NAME yes|no [NAMES]: listed, its box, its names in the workspace */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            bool found = false, loaded = false; int names = -1;
            for (const PackagesPane::Row &r : m_pkgs->rows())
                if (a.size() >= 2 && r.name == a.at(0)) { found = true; loaded = r.loaded; names = r.names; }
            const bool want = a.size() >= 2 && a.at(1) == QStringLiteral("yes");
            check(found && loaded == want && m_pkgs->ticked(a.value(0)) == want && (a.size() < 3 || names == a.at(2).toInt()),
                  QStringLiteral("package %1: listed %2, loaded %3, box %4, %5 names; wanted %6").arg(a.value(0)).arg(found).arg(loaded)
                      .arg(m_pkgs->ticked(a.value(0))).arg(names).arg(rest));
        } else if (verb == QStringLiteral("pkgabout")) {         /* #! pkgabout NAME TEXT: what it says it is */
            const QString name = rest.section(QChar(' '), 0, 0), want = rest.section(QChar(' '), 1);
            QString got = QStringLiteral("(not listed)");
            for (const PackagesPane::Row &r : m_pkgs->rows()) if (r.name == name) got = r.about;
            check(got == want, QStringLiteral("package %1 says \"%2\", wanted \"%3\"").arg(name, got, want));
        } else if (verb == QStringLiteral("pkglabel")) {         /* #! pkglabel NAME LABEL: what clear() will be given */
            const QString name = rest.section(QChar(' '), 0, 0), want = rest.section(QChar(' '), 1);
            QString got = QStringLiteral("(not listed)");
            for (const PackagesPane::Row &r : m_pkgs->rows()) if (r.name == name) got = r.label;
            check(got == want, QStringLiteral("package %1 is labelled \"%2\", wanted \"%3\"").arg(name, got, want));
        } else if (verb == QStringLiteral("pkgcount")) {         /* #! pkgcount LISTED SHOWN */
            const int n = rest.section(QChar(' '), 0, 0).toInt(), m = rest.section(QChar(' '), 1, 1).toInt();
            check(m_pkgs->rows().size() == n && m_pkgs->shown() == m,
                  QStringLiteral("%1 packages listed, %2 shown; wanted %3 and %4").arg(m_pkgs->rows().size()).arg(m_pkgs->shown()).arg(n).arg(m));
        } else if (verb == QStringLiteral("pkgclick")) {         /* the box of this package is clicked */
            if (!m_pkgs->click(rest)) fail(QStringLiteral("no package %1 to click").arg(rest));
        } else if (verb == QStringLiteral("pkgclickbusy")) {     /* the same, 150 ms into the next line */
            m_testPkgBusy = rest;
        } else if (verb == QStringLiteral("pkgfilter")) {        /* as typed in the filter */
            m_pkgs->typeFilter(rest);
        } else if (verb == QStringLiteral("pkgopen")) {          /* a double-click */
            if (!m_pkgs->open(rest)) fail(QStringLiteral("no package %1 to open").arg(rest));
        } else if (verb == QStringLiteral("pkgselect")) {
            if (!m_pkgs->select(rest)) fail(QStringLiteral("no package %1 to select").arg(rest));
        } else if (verb == QStringLiteral("pkgbuttons")) {       /* #! pkgbuttons Load|Unload|none names|nonames */
            const QString a = rest.section(QChar(' '), 0, 0), b = rest.section(QChar(' '), 1, 1);
            const QString got = m_pkgs->canToggle() ? m_pkgs->toggleText() : QStringLiteral("none");
            check(got == a && m_pkgs->canNames() == (b == QStringLiteral("names")),
                  QStringLiteral("the button reads \"%1\" and Its names is %2; wanted %3").arg(got, m_pkgs->canNames() ? "on" : "off", rest));
        } else if (verb == QStringLiteral("pkgpress")) {         /* #! pkgpress toggle|names */
            if (rest == QStringLiteral("names")) m_pkgs->pressNames(); else m_pkgs->pressToggle();
        } else if (verb == QStringLiteral("pkgscroll")) {        /* bring this package's line to the top of the list */
            if (!m_pkgs->scrollTo(rest)) fail(QStringLiteral("no package %1 to scroll to").arg(rest));
        } else if (verb == QStringLiteral("pkgtop")) {           /* the first line of the list that is on screen */
            check(m_pkgs->topName() == rest, QStringLiteral("the list's first line on screen is %1, wanted %2").arg(m_pkgs->topName(), rest));
        } else if (verb == QStringLiteral("pkgsays")) {          /* the chosen package's description under the list (empty: none shown) */
            check(m_pkgs->about() == rest, QStringLiteral("under the list: \"%1\", wanted \"%2\"").arg(m_pkgs->about(), rest));
        } else if (verb == QStringLiteral("pkgnote")) {
            check(m_pkgs->note().contains(rest), QStringLiteral("the Packages pane says \"%1\", wanted \"%2\" in it").arg(m_pkgs->note(), rest));
        } else if (verb == QStringLiteral("pkgfront")) {         /* #! pkgfront yes|no: is the pane the one on show? */
            const bool front = m_pkgDock->isVisible() && !m_pkgs->visibleRegion().isEmpty();
            check(front == (rest == QStringLiteral("yes")), QStringLiteral("the Packages pane is %1").arg(front ? "in front" : "not in front"));
        } else if (verb == QStringLiteral("shortcut")) {         /* #! shortcut Ctrl+3: the one action of the window that has this key, done */
            const QKeySequence want = QKeySequence::fromString(rest, QKeySequence::PortableText);
            QList<QAction *> owners;
            const auto acts = findChildren<QAction *>();
            for (QAction *a : acts) if (a->shortcuts().contains(want)) owners.append(a);
            check(owners.size() == 1, QStringLiteral("%1 is the key of %2 actions, wanted one").arg(rest).arg(owners.size()));
            if (owners.size() == 1) owners.first()->trigger();
        } else if (verb == QStringLiteral("shortcuts")) {        /* #! shortcuts: no key is two actions' */
            QMap<QString, QStringList> by;
            const auto acts = findChildren<QAction *>();
            for (QAction *a : acts)
                for (const QKeySequence &k : a->shortcuts()) by[k.toString(QKeySequence::PortableText)].append(a->text().remove(QChar('&')).section(QChar('\t'), 0, 0));
            QStringList twice;
            for (auto it = by.constBegin(); it != by.constEnd(); ++it) if (it.value().size() > 1) twice.append(it.key() + QStringLiteral(": ") + it.value().join(QStringLiteral(" and ")));
            check(twice.isEmpty() && by.size() >= PANE_COUNT, QStringLiteral("%1 keys in the menus; shared: %2").arg(by.size()).arg(twice.join(QStringLiteral("; "))));
        } else if (verb == QStringLiteral("menukey")) {          /* #! menukey Ctrl+3 Data: the label of the action that has the key */
            const QKeySequence want = QKeySequence::fromString(rest.section(QChar(' '), 0, 0), QKeySequence::PortableText);
            QString got = QStringLiteral("(none)");
            const auto acts = findChildren<QAction *>();
            for (QAction *a : acts) if (a->shortcuts().contains(want)) got = a->text().remove(QChar('&'));
            check(got == rest.section(QChar(' '), 1), QStringLiteral("%1 is the key of \"%2\", wanted \"%3\"").arg(rest.section(QChar(' '), 0, 0), got, rest.section(QChar(' '), 1)));
        } else if (verb == QStringLiteral("focusis")) {          /* #! focusis PANE: the pane that has the keyboard (console, editor, ...) */
            const QWidget *f = focusWidget();
            QString got = QStringLiteral("nothing");
            for (int i = 0; i < PANE_COUNT && f; i++) {
                const QWidget *top = i == PANE_CONSOLE ? static_cast<QWidget *>(m_console) : static_cast<QWidget *>(paneDock(i));
                if (f == top || top->isAncestorOf(f)) got = QString::fromLatin1(PANE_KEY[i]);
            }
            /* #! focusis PANE CLASS: and with the widget of the pane that takes keys, not with its frame */
            const QString cls = f ? QString::fromLatin1(f->metaObject()->className()) : QStringLiteral("no widget"), wantCls = rest.section(QChar(' '), 1);
            check(got == rest.section(QChar(' '), 0, 0) && (wantCls.isEmpty() || wantCls == cls), QStringLiteral("the keyboard is with %1 (%2), wanted %3").arg(got, cls, rest));
        } else if (verb == QStringLiteral("front")) {            /* #! front PANE yes|no: shown, and not behind the panes it shares a place with */
            const int p = paneOf(rest.section(QChar(' '), 0, 0));
            const QDockWidget *d = paneDock(p);
            const bool front = d && d->isVisible() && !d->widget()->visibleRegion().isEmpty();
            check(d && front == (rest.section(QChar(' '), 1) == QStringLiteral("yes")), QStringLiteral("%1 is %2").arg(rest.section(QChar(' '), 0, 0), !d ? "no pane" : front ? "in front" : "not in front"));
        } else if (verb == QStringLiteral("claims")) {           /* #! claims PANE KEY yes|no: does the pane take this key before the window's shortcuts see it */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            const QKeySequence ks = QKeySequence::fromString(a.value(1), QKeySequence::PortableText);
            QWidget *w = paneWidget(paneOf(a.value(0)));
            bool took = false;
            if (w && ks.count() == 1) {
                QKeyEvent ev(QEvent::ShortcutOverride, ks[0].key(), ks[0].keyboardModifiers());
                ev.ignore();
                QCoreApplication::sendEvent(w, &ev);
                took = ev.isAccepted();
            }
            check(a.size() == 3 && took == (a.at(2) == QStringLiteral("yes")), QStringLiteral("%1 %2 %3").arg(a.value(0), took ? "takes" : "leaves", a.value(1)));
        } else if (verb == QStringLiteral("prefs")) {            /* #! prefs set FIELD VALUE | apply | ok | cancel | defaults: the dialog's widgets and buttons */
            const QString what = rest.section(QChar(' '), 0, 0);
            if (!m_prefs) { fail(QStringLiteral("prefs %1: the dialog is not open").arg(what)); return; }
            auto press = [this](QDialogButtonBox::StandardButton b) { m_prefs->findChild<QDialogButtonBox *>()->button(b)->click(); };
            if (what == QStringLiteral("page")) {
                auto *tabs = m_prefs->findChild<QTabWidget *>();
                for (int i = 0; i < tabs->count(); i++) if (tabs->tabText(i) == rest.section(QChar(' '), 1)) tabs->setCurrentIndex(i);
            } else if (rest == QStringLiteral("set font other")) {   /* a face of the box that is not the one in use, if it has two; monofacekept then asks for it */
                m_testFace = m_prefs->field(QStringLiteral("font"));
                for (const QString &f : m_prefs->faces()) if (f != m_testFace) { m_testFace = f; break; }
                m_prefs->setField(QStringLiteral("font"), m_testFace);
            } else if (what == QStringLiteral("set")) {
                if (!m_prefs->setField(rest.section(QChar(' '), 1, 1), rest.section(QChar(' '), 2))) fail(QStringLiteral("prefs: cannot set %1").arg(rest.section(QChar(' '), 1)));
            } else if (what == QStringLiteral("apply")) press(QDialogButtonBox::Apply);
            else if (what == QStringLiteral("ok")) press(QDialogButtonBox::Ok);
            else if (what == QStringLiteral("cancel")) press(QDialogButtonBox::Cancel);
            else if (what == QStringLiteral("defaults")) press(QDialogButtonBox::RestoreDefaults);
            else if (what == QStringLiteral("shot")) { QDir().mkpath(m_testDir); m_prefs->grab().save(m_testDir + QChar('/') + rest.section(QChar(' '), 1)); }
            else fail(QStringLiteral("prefs: no such thing to do as %1").arg(what));
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);     /* (a dialog closed is gone before the next line asks) */
            QCoreApplication::processEvents();
        } else if (verb == QStringLiteral("prefsis")) {          /* #! prefsis FIELD VALUE: what the dialog shows */
            const QString got = m_prefs ? m_prefs->field(rest.section(QChar(' '), 0, 0)) : QStringLiteral("(the dialog is not open)");
            QString want = rest.section(QChar(' '), 1);
            if (rest == QStringLiteral("size default")) want = QString::number(prefsDefault().fontSize);
            check(got == want, QStringLiteral("Preferences shows %1 = %2, wanted %3").arg(rest.section(QChar(' '), 0, 0), got, rest.section(QChar(' '), 1)));
        } else if (verb == QStringLiteral("prefsfonts")) {       /* #! prefsfonts [N]: the box of faces lists fixed-width ones, and N that are not: the face in use, when it is not
                                                                  * one. Without N, none or that one: the system's own face is fixed-width on this Linux and not on CI's Mac. */
            QStringList wide;
            if (m_prefs) for (const QString &f : m_prefs->faces()) if (!QFontDatabase::isFixedPitch(f)) wide.append(f);
            const bool inUse = wide.isEmpty() || (wide.size() == 1 && wide.at(0) == m_prefs->field(QStringLiteral("font")));
            const QStringList faces = m_prefs ? m_prefs->faces() : QStringList();
            const int twice = int(faces.size() - QSet<QString>(faces.cbegin(), faces.cend()).size());
            check(m_prefs && (rest.isEmpty() || wide.size() == rest.toInt()) && inUse && twice == 0,
                  QStringLiteral("the box of faces lists %1 that are not fixed-width: %2; and %3 twice").arg(wide.size()).arg(wide.mid(0, 5).join(QStringLiteral(", "))).arg(twice));
        } else if (verb == QStringLiteral("prefsfaceis")) {      /* the box shows the face monoface or "set font other" left */
            check(m_prefs && m_prefs->field(QStringLiteral("font")) == m_testFace, QStringLiteral("the box of faces shows %1, wanted %2").arg(m_prefs ? m_prefs->field(QStringLiteral("font")) : QString(), m_testFace));
        } else if (verb == QStringLiteral("prefsrole")) {        /* the item is marked as the application's Preferences (a Mac moves it by that mark) */
            bool marked = false;
            for (const QAction *a : findChildren<QAction *>()) if (a->shortcut() == QKeySequence(QStringLiteral("Ctrl+,"))) marked = a->menuRole() == QAction::PreferencesRole;
            check(marked, QStringLiteral("the item on Ctrl+, is not marked as Preferences"));
        } else if (verb == QStringLiteral("prefsnote")) {        /* #! prefsnote TEXT: one of the dialog's notes has this in it */
            bool found = false;
            QStringList notes;
            if (m_prefs) for (const QLabel *l : m_prefs->findChildren<QLabel *>()) { notes.append(l->text()); found = found || l->text().contains(rest); }
            check(found, QStringLiteral("Preferences says: %1; wanted \"%2\" in it").arg(notes.join(QStringLiteral(" | ")), rest));
        } else if (verb == QStringLiteral("prefsopen")) {        /* #! prefsopen yes|no [PAGE, PAGE]: is the dialog there, and its pages */
            int shown = 0;
            for (const PrefsDialog *d : findChildren<PrefsDialog *>()) if (d->isVisible()) shown++;
            const bool open = m_prefs && m_prefs->isVisible() && shown == 1;      /* (one, however often it was asked for) */
            const QString pages = m_prefs ? m_prefs->pages().join(QStringLiteral(", ")) : QString();
            const QString want = rest.section(QChar(' '), 1);
            check(open == (rest.section(QChar(' '), 0, 0) == QStringLiteral("yes")) && (want.isEmpty() || want == pages),
                  QStringLiteral("Preferences is %1%2").arg(open ? "open" : "not open", pages.isEmpty() ? QString() : QStringLiteral(", with the pages ") + pages));
        } else if (verb == QStringLiteral("monoface")) {         /* #! monoface serif: the console's face, set as View, Console font would set it */
            m_mono.setFamily(rest);
            applyMono();
            m_testFace = QFontInfo(m_mono).family();
        } else if (verb == QStringLiteral("monofacekept")) {     /* the face is the one monoface left */
            check(QFontInfo(m_mono).family() == m_testFace, QStringLiteral("the console's face is %1; it was %2").arg(QFontInfo(m_mono).family(), m_testFace));
        } else if (verb == QStringLiteral("monois")) {           /* #! monois SIZE: the fixed-width font's size, in the console and in the editor */
            /* ("default" is the system's fixed-width size, which is not one number: 9 on this Linux, larger on a Mac) */
            const double c = QFontInfo(m_console->font()).pointSizeF(), e = QFontInfo(m_editor->current()->font()).pointSizeF();
            const double want = rest == QStringLiteral("default") ? prefsDefault().fontSize : rest.toDouble();
            check(qAbs(c - want) < 0.26 && qAbs(e - want) < 0.26, QStringLiteral("the console is set in %1 pt and the editor in %2, wanted %3 (%4)").arg(c).arg(e).arg(rest).arg(want));
        } else if (verb == QStringLiteral("layout")) {           /* #! layout below: the Layout menu's item, chosen */
            const auto acts = findChildren<QAction *>();
            for (QAction *a : acts) if (a->data().toString() == QStringLiteral("layout:") + rest) a->trigger();
            QCoreApplication::processEvents();               /* (the panes take their places when the window next lays itself out) */
        } else if (verb == QStringLiteral("where")) {            /* #! where PANE right|left|top|bottom|hidden|floating [above|below|beside]: where a pane is, and how it lies to the console */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            QDockWidget *d = paneDock(paneOf(a.value(0)));
            QString got = QStringLiteral("no pane");
            if (d) {
                const Qt::DockWidgetArea ar = dockWidgetArea(d);
                got = !d->isVisible() && d->toggleViewAction()->isChecked() == false ? QStringLiteral("hidden") : d->isFloating() ? QStringLiteral("floating")
                    : ar == Qt::LeftDockWidgetArea ? QStringLiteral("left") : ar == Qt::RightDockWidgetArea ? QStringLiteral("right")
                    : ar == Qt::TopDockWidgetArea ? QStringLiteral("top") : ar == Qt::BottomDockWidgetArea ? QStringLiteral("bottom") : QStringLiteral("nowhere");
            }
            QString lies;
            if (d && a.size() == 3) {                            /* by the pixels: where its rectangle is, in the window, against the console's */
                const QRect c(m_console->mapTo(this, QPoint(0, 0)), m_console->size()), e(d->mapTo(this, QPoint(0, 0)), d->size());
                const int shared = qMin(c.right(), e.right()) - qMax(c.left(), e.left());
                lies = e.top() >= c.bottom() && shared * 10 >= c.width() * 9 && e.width() <= c.width() + 4 ? QStringLiteral("below")
                     : e.bottom() <= c.top() && shared * 10 >= c.width() * 9 && e.width() <= c.width() + 4 ? QStringLiteral("above")
                     : e.left() >= c.right() || e.right() <= c.left() ? QStringLiteral("beside") : QStringLiteral("across");
            }
            check(got == a.value(1) && (a.size() < 3 || lies == a.at(2)),
                  QStringLiteral("%1 is %2%3, wanted %4").arg(a.value(0), got, lies.isEmpty() ? QString() : QStringLiteral(" and lies ") + lies, rest.section(QChar(' '), 1)));
        } else if (verb == QStringLiteral("atleast")) {          /* #! atleast PANE WIDTH HEIGHT: the pane is no smaller than this */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            const QDockWidget *d = paneDock(paneOf(a.value(0)));
            QCoreApplication::processEvents();                   /* (a size asked for is given when the window next lays itself out) */
            check(d && a.size() == 3 && d->isVisible() && d->width() >= a.at(1).toInt() && d->height() >= a.at(2).toInt(),
                  d ? QStringLiteral("%1 is %2 by %3%4, wanted %5 by %6 at the least").arg(a.value(0)).arg(d->width()).arg(d->height()).arg(d->isVisible() ? "" : " and not shown", a.value(1), a.value(2))
                    : QStringLiteral("no pane called %1").arg(a.value(0)));
        } else if (verb == QStringLiteral("submenu")) {          /* #! submenu Layout = ITEM, ITEM: the items of the menu of that title, as they read */
            const QString title = rest.section(QStringLiteral(" = "), 0, 0).trimmed();
            QStringList items;
            bool found = false;
            for (const QMenu *m : menuBar()->findChildren<QMenu *>()) {
                if (QString(m->title()).remove(QChar('&')) != title) continue;
                found = true;
                for (const QAction *a : m->actions()) if (!a->isSeparator()) items.append(QString(a->text()).remove(QChar('&')));
            }
            check(found && items.join(QStringLiteral(", ")) == rest.section(QStringLiteral(" = "), 1).trimmed(),
                  found ? QStringLiteral("the menu %1 has: %2").arg(title, items.join(QStringLiteral(", "))) : QStringLiteral("no menu called %1").arg(title));
        } else if (verb.startsWith(QStringLiteral("ed"))) {
            editorDirective(verb, rest);
        } else if (verb == QStringLiteral("look")) {             /* choose a theme, by the word the settings keep */
            applyTheme(themeOf(rest));
        } else if (verb == QStringLiteral("lookis")) {           /* #! lookis KEY: the theme, and what it should have brought */
            const int t = themeOf(rest);
            const QColor base = qApp->palette().color(QPalette::Base);
            const bool cozy = t == THEME_COZY || t == THEME_DUSK;
            bool ok = m_theme == t && QLatin1String(THEME_KEY[t]) == rest && m_themeActs[t]->isChecked();
            if (t == THEME_COZY) ok = ok && base == QColor(0xfb, 0xf4, 0xe8);
            if (t == THEME_DUSK) ok = ok && base == COZY_INDIGO;
            if (t == THEME_SYSTEM) ok = ok && qApp->palette() == g_sysPalette;
            ok = ok && qApp->styleSheet().isEmpty() == !cozy && (qApp->font().family() == QStringLiteral("Poppins")) == (cozy && g_brandFonts);
            check(ok, QStringLiteral("the look is %1 (base %2, sheet %3 characters, the window's words in %4), wanted %5")
                          .arg(QString::fromLatin1(THEME_KEY[m_theme]), base.name()).arg(qApp->styleSheet().size()).arg(qApp->font().family(), rest));
        } else if (verb == QStringLiteral("contrast")) {         /* can the theme on show be read? WCAG's ratio, colour against ground */
            auto lum = [](const QColor &c) {
                auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
                return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
            };
            auto ratio = [&](const QColor &a, const QColor &b) { const double x = lum(a), y = lum(b); return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05); };
            const QPalette p = qApp->palette();
            const QColor base = p.color(QPalette::Base);
            QColor prompt, typed;
            m_console->promptLook(&prompt, &typed);
            struct { const char *what; QColor fg, bg; double least; } rows[] = {
                { "text on its ground", p.color(QPalette::Text), base, 7.0 },
                { "text on the panes' frame", p.color(QPalette::WindowText), p.color(QPalette::Window), 7.0 },
                { "text on a button", p.color(QPalette::ButtonText), p.color(QPalette::Button), 7.0 },
                { "an error", m_console->errColor(), base, 4.5 },
                { "a link", p.color(QPalette::Link), base, 4.5 },
                { "what is chosen", p.color(QPalette::HighlightedText), p.color(QPalette::Highlight), 3.0 },
                { "the prompt", prompt.isValid() ? prompt : p.color(QPalette::Text), base, 3.0 },
                { "a heading in the books", m_docs->headColor().isValid() ? m_docs->headColor() : p.color(QPalette::Text), base, 3.0 },
            };
            QStringList low;
            for (const auto &r : rows)
                if (ratio(r.fg, r.bg) < r.least) low.append(QStringLiteral("%1 %2 on %3 is %4:1, under %5").arg(QString::fromLatin1(r.what), r.fg.name(), r.bg.name()).arg(ratio(r.fg, r.bg), 0, 'f', 1).arg(r.least));
            check(low.isEmpty(), QStringLiteral("hard to read in %1: %2").arg(QString::fromLatin1(THEME_KEY[m_theme]), low.join(QStringLiteral("; "))));
        } else if (verb == QStringLiteral("headsfit")) {         /* every column heading on show has the room its words need */
            QStringList cut;
            const auto heads = findChildren<QHeaderView *>();
            for (QHeaderView *h : heads) {
                if (h->orientation() != Qt::Horizontal || !h->isVisible() || !h->model()) continue;
                for (int i = 0; i < h->count(); i++) {
                    if (h->isSectionHidden(i)) continue;
                    const QString label = h->model()->headerData(i, Qt::Horizontal).toString();
                    if (!label.isEmpty() && h->sectionSize(i) < h->sectionSizeHint(i))
                        cut.append(QStringLiteral("\"%1\" has %2 px and needs %3").arg(label).arg(h->sectionSize(i)).arg(h->sectionSizeHint(i)));
                }
            }
            /* and no list is wider than its room when its columns would fit: the last column takes what is left, no more */
            const auto lists = findChildren<QTreeWidget *>();
            for (QTreeWidget *l : lists) {
                const QHeaderView *h = l->header();
                if (!l->isVisible() || !h->stretchLastSection()) continue;
                int need = 0;
                for (int i = 0; i < h->count(); i++) need += i + 1 < h->count() ? h->sectionSize(i) : h->minimumSectionSize();
                if (h->length() > l->viewport()->width() && need <= l->viewport()->width())
                    cut.append(QStringLiteral("a list %1 px wide in %2 px of room").arg(h->length()).arg(l->viewport()->width()));
            }
            check(cut.isEmpty(), QStringLiteral("column headings cut short in %1: %2").arg(QString::fromLatin1(THEME_KEY[m_theme]), cut.join(QStringLiteral("; "))));
        } else if (verb == QStringLiteral("titlefont")) {        /* #! titlefont FAMILY|none: the face a pane's title is drawn in */
            m_docsDock->ensurePolished();
            const QString got = QFontInfo(m_docsDock->font()).family();
            const bool brand = got == QStringLiteral("Caprasimo");
            check(brand == (rest == QStringLiteral("Caprasimo")), QStringLiteral("a pane's title is set in \"%1\", wanted %2").arg(got, rest));
        } else if (verb == QStringLiteral("redis")) {            /* #! redis #rrggbb: the colour errors are drawn in */
            check(m_console->errColor().name() == rest, QStringLiteral("errors are drawn in %1, wanted %2").arg(m_console->errColor().name(), rest));
        } else if (verb == QStringLiteral("fonts")) {            /* #! fonts yes|no: the logo's two faces are loaded */
            const QStringList fams = QFontDatabase::families();
            const bool have = g_brandFonts && fams.contains(QStringLiteral("Caprasimo")) && fams.contains(QStringLiteral("Poppins"));
            check(have == (rest == QStringLiteral("yes")), QStringLiteral("the logo's faces are %1").arg(have ? "loaded" : "not loaded"));
        } else if (verb == QStringLiteral("promptlook")) {       /* #! promptlook PROMPT TYPED: colours as #rrggbb, or none */
            QColor a, b;
            m_console->promptLook(&a, &b);
            const QString got = QStringLiteral("%1 %2").arg(a.isValid() ? a.name() : QStringLiteral("none"), b.isValid() ? b.name() : QStringLiteral("none"));
            check(got == rest, QStringLiteral("the prompt and what is typed after it are drawn %1, wanted %2").arg(got, rest));
        } else if (verb == QStringLiteral("docheadfont")) {      /* the face of the Docs pane's first heading, or none */
            const QString got = m_docs->headFamily();
            check((got.isEmpty() ? QStringLiteral("none") : got) == rest, QStringLiteral("the first heading is set in \"%1\", wanted %2").arg(got, rest));
        } else if (verb == QStringLiteral("cover")) {            /* #! cover FILE: the cover as painted, saved, and looked at */
            bool logo = false;
            const QImage im = coverPixmap(1.0, &logo).toImage().convertToFormat(QImage::Format_RGB32);
            QDir().mkpath(m_testDir);
            const bool saved = im.save(m_testDir + QChar('/') + rest);
            auto near = [](QRgb p, const QColor &c) { return qAbs(qRed(p) - c.red()) + qAbs(qGreen(p) - c.green()) + qAbs(qBlue(p) - c.blue()) < 40; };
            int orange = 0, ink = 0, terra = 0;
            for (int y = 0; y < im.height(); y++)
                for (int x = 0; x < im.width(); x++) {
                    const QRgb p = im.pixel(x, y);
                    if (y < 300 && near(p, COZY_ORANGE)) orange++;
                    if (y >= 328 && y < 360 && near(p, COZY_INDIGO)) ink++;
                    if (y >= 372 && y < 396 && !near(p, COZY_CREAM)) terra++;
                }
            check(saved && logo && im.size() == QSize(640, 420) && near(im.pixel(3, 3), COZY_CREAM) && orange > 12000 && ink > 120 && terra > 300,
                  QStringLiteral("the cover: saved %1, the wordmark found %2, %3x%4, %5 orange pixels above, %6 of ink in the version's line, %7 not cream in the address's")
                      .arg(saved).arg(logo).arg(im.width()).arg(im.height()).arg(orange).arg(ink).arg(terra));
        } else if (verb == QStringLiteral("splash")) {           /* #! splash up|gone */
            const bool up = m_splash && m_splash->isVisible();
            check(up == (rest == QStringLiteral("up")), QStringLiteral("the cover is %1").arg(up ? "up" : "not up"));
        } else if (verb == QStringLiteral("about")) {            /* About holds the cover */
            QDialog *d = aboutDialog();
            const QLabel *pic = d->findChild<QLabel *>(QStringLiteral("cover"));
            const QPixmap pm = pic ? pic->pixmap(Qt::ReturnByValue) : QPixmap();
            check(!pm.isNull() && pm.deviceIndependentSize().toSize() == QSize(640, 420), QStringLiteral("About's picture is %1x%2").arg(pm.width()).arg(pm.height()));
            delete d;
        } else if (verb == QStringLiteral("splashwanted")) {     /* #! splashwanted yes|no: what the settings say of the cover at start */
            check(m_splashWanted == (rest == QStringLiteral("yes")) && m_splashAct->isChecked() == m_splashWanted,
                  QStringLiteral("the cover at start is %1 (the menu's tick: %2)").arg(m_splashWanted ? "wanted" : "not wanted").arg(m_splashAct->isChecked()));
        } else if (verb == QStringLiteral("splashset")) {        /* #! splashset on|off: the View menu's tick */
            m_splashAct->setChecked(rest == QStringLiteral("on"));
        } else if (verb == QStringLiteral("resize")) {           /* #! resize W H: the window's size */
            resize(rest.section(QChar(' '), 0, 0).toInt(), rest.section(QChar(' '), 1, 1).toInt());
            QCoreApplication::processEvents();
        } else if (verb == QStringLiteral("docwidth")) {         /* #! docwidth N: the Docs pane, this many pixels wide */
            resizeDocks({ m_docsDock }, { rest.toInt() }, Qt::Horizontal);
        } else if (verb == QStringLiteral("doctab")) {           /* the pane's tab is clicked: nothing is asked of it */
            m_docsDock->show();
            m_docsDock->raise();
        } else if (verb == QStringLiteral("order")) {            /* #! order A | B: the last A in the console stands before the last B */
            const QString a = rest.section(QStringLiteral(" | "), 0, 0), b = rest.section(QStringLiteral(" | "), 1);
            const QString all = m_console->toPlainText();
            const int pa = int(all.lastIndexOf(a)), pb = int(all.lastIndexOf(b));
            check(pa >= 0 && pb > pa, QStringLiteral("in the console \"%1\" stands at %2 and \"%3\" at %4").arg(a).arg(pa).arg(b).arg(pb));
        } else if (verb == QStringLiteral("docopen")) {          /* as the Help menu opens one: by its number, from 1 */
            m_docs->openPage(rest.toInt() - 1);
        } else if (verb == QStringLiteral("dochas") || verb == QStringLiteral("docnot")) {
            const bool has = m_docs->text().contains(rest);
            check(has == (verb == QStringLiteral("dochas")), QStringLiteral("the page \"%1\" %2 \"%3\"").arg(m_docs->title(), has ? "holds" : "does not hold", rest));
        } else if (verb == QStringLiteral("dockeys")) {          /* keys to the pager: characters, or space enter esc pgdn pgup home end up down bksp C-x */
            m_docs->press(rest);
        } else if (verb == QStringLiteral("docat")) {            /* #! docat top | end | pct N | [pages N] [lines N] [halves N] */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            const int at = m_docs->at(), bottom = m_docs->bottom();
            bool ok = false; int want = 0;
            if (rest == QStringLiteral("top")) ok = at == 0 && bottom > 0;
            else if (rest == QStringLiteral("end")) ok = at == bottom && bottom > 0;
            else if (a.size() == 2 && a.at(0) == QStringLiteral("pct")) { want = int(a.at(1).toInt() / 100.0 * bottom); ok = at == want && bottom > 0; }
            else {
                for (int i = 0; i + 1 < a.size(); i += 2)
                    want += a.at(i + 1).toInt() * (a.at(i) == QStringLiteral("pages") ? m_docs->pageStep()
                                                   : a.at(i) == QStringLiteral("halves") ? m_docs->pageStep() / 2 : m_docs->lineStep());
                ok = at == want && want > 0 && want < bottom;
            }
            check(ok, QStringLiteral("the page stands at %1 of %2 (a page is %3, a line %4), wanted %5 (%6)")
                          .arg(at).arg(bottom).arg(m_docs->pageStep()).arg(m_docs->lineStep()).arg(rest).arg(want));
        } else if (verb == QStringLiteral("docfind")) {          /* as typed in the Find box */
            m_docs->typeFind(rest);
        } else if (verb == QStringLiteral("docfindkey")) {       /* a key in the Find box: enter, back (Shift-Enter), esc */
            m_docs->findKey(rest);
        } else if (verb == QStringLiteral("docsel")) {           /* the match the pager stands on */
            check(m_docs->selected() == rest, QStringLiteral("the match selected is \"%1\", wanted \"%2\"").arg(m_docs->selected(), rest));
        } else if (verb == QStringLiteral("docstatus") || verb == QStringLiteral("docnostatus")) {
            const bool has = m_docs->status().contains(rest);
            check(has == (verb == QStringLiteral("docstatus")), QStringLiteral("the pager's line reads \"%1\", %2 \"%3\"").arg(m_docs->status(), has ? "which holds" : "without", rest));
        } else if (verb == QStringLiteral("doctop")) {           /* the line at the top of the view */
            check(m_docs->topLine().contains(rest), QStringLiteral("the top line reads \"%1\", wanted \"%2\" in it %3").arg(m_docs->topLine().left(60), rest, m_docs->probe(rest)));
        } else if (verb == QStringLiteral("docgo")) {            /* click a heading in the contents */
            check(m_docs->goHeading(rest), QStringLiteral("the contents have no heading \"%1\"").arg(rest));
        } else if (verb == QStringLiteral("doclink")) {          /* click a link */
            m_docs->click(rest);
        } else if (verb == QStringLiteral("dochelp")) {          /* as typed in the Help on box */
            m_docs->help(rest);
        } else if (verb == QStringLiteral("dochelpbusy")) {      /* the same, 150 ms into the next line */
            m_testHelpBusy = rest;
        } else if (verb == QStringLiteral("f1")) {               /* #! f1 TEXT: F1 with TEXT on the line, the cursor at its end */
            m_console->typeText(rest);
            m_helpWordAct->trigger();
            m_console->typeText(QString());
        } else if (verb == QStringLiteral("doctoc")) {           /* #! doctoc yes|no: is there a list of headings to offer? */
            check(m_docs->tocOffered() == (rest == QStringLiteral("yes")), QStringLiteral("Contents is %1").arg(m_docs->tocOffered() ? "offered" : "not offered"));
        } else if (verb == QStringLiteral("docheads")) {         /* #! docheads N M: N headings in the text, M in the contents */
            const int n = rest.section(QChar(' '), 0, 0).toInt(), m = rest.section(QChar(' '), 1, 1).toInt();
            check(m_docs->headings() == n && m_docs->tocItems() == m,
                  QStringLiteral("%1 headings, %2 in the contents; wanted %3 and %4").arg(m_docs->headings()).arg(m_docs->tocItems()).arg(n).arg(m));
        } else if (verb == QStringLiteral("doccode")) {          /* at least this many examples on their own ground */
            check(m_docs->codeBlocks() >= rest.toInt() && rest.toInt() > 0, QStringLiteral("%1 examples set apart, wanted at least %2").arg(m_docs->codeBlocks()).arg(rest));
        } else if (verb == QStringLiteral("docpics")) {          /* #! docpics N: every picture found, and N of them at least */
            int drawn, missing;
            m_docs->pictures(&drawn, &missing);
            check(missing == 0 && drawn >= rest.toInt() && rest.toInt() > 0,
                  QStringLiteral("%1 pictures drawn and %2 not found, wanted at least %3 and none missing").arg(drawn).arg(missing).arg(rest));
        } else if (verb == QStringLiteral("docleft")) {          /* how often q has handed the keyboard back */
            check(m_docsLeft == rest.toInt(), QStringLiteral("the pager was left %1 times, wanted %2").arg(m_docsLeft).arg(rest));
        } else if (verb == QStringLiteral("doczoom")) {          /* larger text: the page keeps its place */
            const double before = m_docs->bottom() > 0 ? double(m_docs->at()) / m_docs->bottom() : -1;
            const int line = m_docs->lineStep();
            zoom(+3);
            const double after = m_docs->bottom() > 0 ? double(m_docs->at()) / m_docs->bottom() : -2;
            check(m_docs->lineStep() > line && before > 0.05 && qAbs(after - before) < 0.01,
                  QStringLiteral("larger text: a line went from %1 to %2, the place from %3 to %4").arg(line).arg(m_docs->lineStep()).arg(before).arg(after));
            zoom(0);
        } else if (verb == QStringLiteral("paste")) {            /* several lines at once, \n between them */
            QString t = rest; t.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            QApplication::clipboard()->setText(t);
            m_console->paste();
        } else fail(QStringLiteral("unknown check '%1'").arg(verb));
    }

    /* ---- the editor's checks. Text is written with \n for a line break. ---- */
    void editorDirective(const QString &verb, const QString &rest)
    {
        CodeEdit *e = m_editor->current();
        if (!m_testFontSaid) {                   /* (once: where the face is not of fixed pitch, Up and Down keep the place across the line and not the column) */
            m_testFontSaid = true;
            if (!QFontInfo(e->font()).fixedPitch())
                dprintf(g_real_err, "cozy-qt test: note: the editor's face here, %s, is not of fixed pitch\n", qPrintable(QFontInfo(e->font()).family()));
        }
        auto plain = [](QString t) { t.replace(QStringLiteral("\\n"), QStringLiteral("\n")); return t; };
        auto shown = [](QString t) { t.replace(QChar(0x2029), QChar('\n')); t.replace(QChar('\n'), QStringLiteral("\\n")); return t; };
        if (verb == QStringLiteral("ednew")) m_editor->command(QStringLiteral("new"));
        else if (verb == QStringLiteral("edopen")) m_editor->openPath(rest);
        else if (verb == QStringLiteral("edsaveto")) m_editor->saveTo(e, rest);
        else if (verb == QStringLiteral("edclose")) m_editor->closeAt(m_editor->currentIndex(), rest == QStringLiteral("force"));
        else if (verb == QStringLiteral("edtype")) e->type(plain(rest));
        else if (verb == QStringLiteral("edime")) {              /* characters that arrive with no key to their name, as an input method commits them */
            for (QChar ch : plain(rest)) { QKeyEvent ev(QEvent::KeyPress, 0, Qt::NoModifier, QString(ch)); QCoreApplication::sendEvent(e, &ev); }
        }
        else if (verb == QStringLiteral("edset")) { e->setPlainText(plain(rest)); e->document()->setModified(false); }
        else if (verb == QStringLiteral("edkeys")) {             /* keys as the map writes them, one after another */
            for (const QString &k : rest.split(QChar(' '), Qt::SkipEmptyParts)) m_editor->current()->press(k);
        }
        else if (verb == QStringLiteral("edcmd")) m_editor->command(rest);
        else if (verb == QStringLiteral("edgo")) e->place(rest.section(QChar(' '), 0, 0).toInt(), rest.section(QChar(' '), 1, 1).toInt());
        else if (verb == QStringLiteral("edanswer")) {           /* #! edanswer save|discard|stay|nobody: what a buffer with changes is told from here on */
            const char a = rest == QStringLiteral("save") ? 's' : rest == QStringLiteral("discard") ? 'd' : 'c';
            if (rest == QStringLiteral("nobody")) m_editor->askChanges = nullptr;
            else m_editor->askChanges = [this, a](const QString &name, bool canStay) {
                m_testAsked.append(QStringLiteral("%1%2").arg(name, canStay ? QString() : QStringLiteral(" (leaving)")));
                return a;
            };
        }
        else if (verb == QStringLiteral("edbusy")) m_testEdBusy = rest;   /* #! edbusy COMMAND: tried 150 ms into the next line */
        else if (verb == QStringLiteral("edselect")) {           /* #! edselect LINE COL LINE COL: from the first place to the second */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            if (a.size() == 4) {
                const QTextBlock b1 = e->document()->findBlockByNumber(a.at(0).toInt() - 1), b2 = e->document()->findBlockByNumber(a.at(2).toInt() - 1);
                QTextCursor c(e->document());
                c.setPosition(b1.position() + a.at(1).toInt() - 1);
                c.setPosition(b2.position() + a.at(3).toInt() - 1, QTextCursor::KeepAnchor);
                e->setTextCursor(c);
            }
        }
        else if (verb == QStringLiteral("edmap")) { KeyMap m = m_editor->keys(); m.setPreset(rest); m_editor->setKeys(m); }
        else if (verb == QStringLiteral("edmapmenu")) {          /* #! edmapmenu microemacs: Editor, Key map, that item */
            const int at = int(KeyMap::presets().indexOf(rest));
            if (at >= 0 && at < 2 && m_mapActs[at]) m_mapActs[at]->trigger();
        }
        else if (verb == QStringLiteral("edmapdialog")) {        /* #! edmapdialog microemacs: the keys dialog's box of maps, that one chosen, then OK */
            KeysDialog d(m_editor->keys(), this);
            if (auto *box = d.findChild<QComboBox *>()) { box->setCurrentText(rest); emit box->activated(box->currentIndex()); }
            m_testKeysNote = d.note();
            m_editor->setKeys(d.map());
        }
        else if (verb == QStringLiteral("edown")) {              /* the dialog's "This map as it came", then OK */
            KeysDialog d(m_editor->keys(), this);
            for (QPushButton *b : d.findChildren<QPushButton *>()) if (b->text() == QStringLiteral("This map as it came")) b->click();
            m_testKeysNote = d.note();
            m_editor->setKeys(d.map());
        }
        else if (verb == QStringLiteral("edbind")) {             /* #! edbind COMMAND = KEYS: as the dialog's Set does, then OK */
            KeysDialog d(m_editor->keys(), this, QString(), m_editor->keyProblems());
            if (rest.trimmed().isEmpty()) { m_testKeysNote = d.note(); return; }     /* (the dialog as it opens) */
            const bool ok = d.setKeys(rest.section(QChar('='), 0, 0).trimmed(), rest.section(QChar('='), 1).trimmed());
            m_testKeysNote = d.note();
            if (ok) m_editor->setKeys(d.map());
        }
        else if (verb == QStringLiteral("edbartype")) m_editor->barType(plain(rest));
        else if (verb == QStringLiteral("edbarwith")) m_editor->barType(plain(rest), true);
        else if (verb == QStringLiteral("edbarkeys")) { for (const QString &k : rest.split(QChar(' '), Qt::SkipEmptyParts)) m_editor->barPress(k); }
        else if (verb == QStringLiteral("edbarwithkeys")) { for (const QString &k : rest.split(QChar(' '), Qt::SkipEmptyParts)) m_editor->barPress(k, true); }
        else if (verb == QStringLiteral("edbarall")) m_editor->pressAll();
        else if (verb == QStringLiteral("edtext")) {
            check(e->toPlainText() == plain(rest), QStringLiteral("the buffer holds \"%1\", wanted \"%2\"").arg(shown(e->toPlainText()), rest));
        } else if (verb == QStringLiteral("edline")) {           /* #! edline N TEXT */
            const int n = rest.section(QChar(' '), 0, 0).toInt();
            const QString got = e->document()->findBlockByNumber(n - 1).text(), want = rest.section(QChar(' '), 1);
            check(got == want, QStringLiteral("line %1 reads \"%2\", wanted \"%3\"").arg(n).arg(got, want));
        } else if (verb == QStringLiteral("edat")) {             /* #! edat LINE COL */
            const QTextCursor c = e->textCursor();
            const QString got = QStringLiteral("%1 %2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1);
            check(got == rest, QStringLiteral("the cursor is at %1, wanted %2").arg(got, rest));
        } else if (verb == QStringLiteral("edsel")) {
            check(shown(e->textCursor().selectedText()) == rest, QStringLiteral("selected: \"%1\", wanted \"%2\"").arg(shown(e->textCursor().selectedText()), rest));
        } else if (verb == QStringLiteral("edstatus") || verb == QStringLiteral("ednostatus")) {
            const bool has = m_editor->status().contains(rest);
            check(has == (verb == QStringLiteral("edstatus")), QStringLiteral("the editor's line reads \"%1\", %2 \"%3\"").arg(m_editor->status(), has ? "which holds" : "without", rest));
        } else if (verb == QStringLiteral("edtab")) {            /* #! edtab N TITLE (from 1) */
            const int n = rest.section(QChar(' '), 0, 0).toInt();
            check(m_editor->tabText(n - 1) == rest.section(QChar(' '), 1), QStringLiteral("tab %1 is \"%2\", wanted \"%3\"").arg(n).arg(m_editor->tabText(n - 1), rest.section(QChar(' '), 1)));
        } else if (verb == QStringLiteral("edcount")) {          /* #! edcount BUFFERS CURRENT */
            const QString got = QStringLiteral("%1 %2").arg(m_editor->count()).arg(m_editor->currentIndex() + 1);
            check(got == rest, QStringLiteral("%1 buffers, the current one is number %2; wanted %3").arg(m_editor->count()).arg(m_editor->currentIndex() + 1).arg(rest));
        } else if (verb == QStringLiteral("ednumbers")) {        /* #! ednumbers yes|no: is there a strip of line numbers */
            const bool on = e->numbered();
            check(on == (rest == QStringLiteral("yes")), QStringLiteral("the editor's lines are %1").arg(on ? "numbered" : "not numbered"));
        } else if (verb == QStringLiteral("edmapmenuis")) {      /* the map the Editor menu shows as chosen */
            QString got = QStringLiteral("none");
            for (int i = 0; i < 2; i++) if (m_mapActs[i] && m_mapActs[i]->isChecked()) got = KeyMap::presets().value(i);
            check(got == rest, QStringLiteral("the menu's map is %1, wanted %2").arg(got, rest));
        } else if (verb == QStringLiteral("edmapis")) {
            check(m_editor->keys().preset() == rest, QStringLiteral("the map is %1, wanted %2").arg(m_editor->keys().preset(), rest));
        } else if (verb == QStringLiteral("edkeysof")) {         /* #! edkeysof COMMAND KEY, KEY (sorted; nothing: no key) */
            QStringList k = m_editor->keys().keysOf(rest.section(QChar(' '), 0, 0));
            k.sort();
            check(k.join(QStringLiteral(", ")) == rest.section(QChar(' '), 1), QStringLiteral("%1 is on \"%2\", wanted \"%3\"").arg(rest.section(QChar(' '), 0, 0), k.join(QStringLiteral(", ")), rest.section(QChar(' '), 1)));
        } else if (verb == QStringLiteral("edkeysnote")) {       /* what the keys dialog said of the last edbind */
            check(m_testKeysNote.contains(rest), QStringLiteral("the keys dialog said \"%1\", wanted \"%2\" in it").arg(m_testKeysNote, rest));
        } else if (verb == QStringLiteral("edkeysnoteis")) {     /* the same, the whole of it */
            check(m_testKeysNote == rest, QStringLiteral("the keys dialog said \"%1\", wanted \"%2\"").arg(m_testKeysNote, rest));
        } else if (verb == QStringLiteral("edbar")) {            /* #! edbar none|find|replace|goto */
            static const char *const names[] = { "none", "find", "replace", "goto" };
            check(QLatin1String(names[m_editor->bar()]) == rest, QStringLiteral("the mini-bar is %1, wanted %2").arg(QLatin1String(names[m_editor->bar()]), rest));
        } else if (verb == QStringLiteral("edhl")) {             /* #! edhl LINE COL KIND */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            const QString got = a.size() == 3 ? e->kindAt(a.at(0).toInt(), a.at(1).toInt()) : QStringLiteral("?");
            check(a.size() == 3 && got == a.at(2), QStringLiteral("line %1 column %2 is coloured as %3, wanted %4").arg(a.value(0), a.value(1), got, a.value(2)));
        } else if (verb == QStringLiteral("edink")) {            /* #! edink LINE COL #rrggbb: the colour a place is drawn in */
            const QStringList a = rest.split(QChar(' '), Qt::SkipEmptyParts);
            const QString got = a.size() == 3 ? e->inkAt(a.at(0).toInt(), a.at(1).toInt()) : QStringLiteral("?");
            check(a.size() == 3 && got == a.at(2), QStringLiteral("line %1 column %2 is drawn in %3, wanted %4").arg(a.value(0), a.value(1), got, a.value(2)));
        } else if (verb == QStringLiteral("edpartner")) {        /* the bracket answering the one at the cursor: LINE COL, or none */
            const QString got = e->partnerAt();
            check((got.isEmpty() ? QStringLiteral("none") : got) == rest, QStringLiteral("the bracket's partner is at \"%1\", wanted %2").arg(got, rest));
        } else if (verb == QStringLiteral("edasked")) {          /* a dialog the test has nobody to answer: which was asked for */
            check(m_editor->asked() == rest, QStringLiteral("the editor asked for \"%1\", wanted \"%2\"").arg(m_editor->asked(), rest));
        } else if (verb == QStringLiteral("edwasasked")) {       /* #! edwasasked NAME, NAME: the buffers asked about since the last such check */
            check(m_testAsked.join(QStringLiteral(", ")) == rest, QStringLiteral("asked about \"%1\", wanted \"%2\"").arg(m_testAsked.join(QStringLiteral(", ")), rest));
            m_testAsked.clear();
        } else if (verb == QStringLiteral("edmod")) {
            check(e->document()->isModified() == (rest == QStringLiteral("yes")), QStringLiteral("the buffer is %1").arg(e->document()->isModified() ? "changed" : "not changed"));
        } else if (verb == QStringLiteral("edfile")) {           /* #! edfile PATH TEXT: what the file holds */
            QFile f(rest.section(QChar(' '), 0, 0));
            const QString got = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QStringLiteral("(cannot read)");
            check(got == plain(rest.section(QChar(' '), 1)), QStringLiteral("%1 holds \"%2\", wanted \"%3\"").arg(rest.section(QChar(' '), 0, 0), shown(got), rest.section(QChar(' '), 1)));
        } else if (verb == QStringLiteral("edfront")) {
            const bool front = m_editorDock->isVisible() && !m_editor->visibleRegion().isEmpty();
            check(front == (rest == QStringLiteral("yes")), QStringLiteral("the editor is %1").arg(front ? "in front" : "not in front"));
        } else if (verb == QStringLiteral("edmenu")) {           /* #! edmenu COMMAND KEYS: what the Editor menu shows beside a command */
            QString got = QStringLiteral("(no such item)");
            const auto acts = m_edMenu->actions();
            for (QAction *a : acts) if (a->data().toString() == rest.section(QChar(' '), 0, 0)) got = a->text().section(QChar('\t'), 1);
            check(got == rest.section(QChar(' '), 1), QStringLiteral("the menu shows \"%1\" for %2, wanted \"%3\"").arg(got, rest.section(QChar(' '), 0, 0), rest.section(QChar(' '), 1)));
        } else fail(QStringLiteral("unknown check '%1'").arg(verb));
    }

    void verdict()
    {
        if (m_verdictGiven) return;
        m_verdictGiven = true;
        if (m_scriptAt < m_script.size()) fail(QStringLiteral("the session ended with %1 script lines unread").arg(m_script.size() - m_scriptAt));
        if (!m_testDir.isEmpty()) {
            QDir().mkpath(m_testDir);
            QFile s(m_testDir + QStringLiteral("/stream.txt"));
            if (s.open(QIODevice::WriteOnly)) s.write(m_stream.toUtf8());
            QFile c(m_testDir + QStringLiteral("/console.txt"));
            if (c.open(QIODevice::WriteOnly)) c.write(m_console->toPlainText().toUtf8());
        }
        saveWindow();                            /* as every other way out does: a test with --persist can then ask the next session where the panes are */
        dprintf(g_real_err, "cozy-qt test: %s, %d checks, %d failed%s\n", m_failures ? "FAIL" : "PASS", m_checks, m_failures,
                m_quitCode >= 0 ? QStringLiteral(", quit(%1)").arg(m_quitCode).toUtf8().constData() : "");
        std::_Exit(m_failures ? 1 : 0);
    }

    Bridge         *m_b;
    OutputPump     *m_pump;
    Console        *m_console{};
    QTreeWidget    *m_ws{};
    QListWidget    *m_history{};
    GridModel      *m_grid{};
    QTableView     *m_gridView{};
    QLabel         *m_gridTitle{}, *m_plotLabel{}, *m_state{};
    QToolButton    *m_gridUp{};
    PlotView       *m_plot{};
    QDockWidget    *m_dataDock{}, *m_plotDock{}, *m_docsDock{};
    DocsPane       *m_docs{};
    PackagesPane   *m_pkgs{};
    EditorPane     *m_editor{};
    QDockWidget    *m_editorDock{}, *m_wsDock{}, *m_histDock{};
    QPointer<PrefsDialog> m_prefs;          /* open, or not */
    QAction        *m_mapActs[2]{};         /* Editor, Key map: one for each of KeyMap::presets() */
    QMenu          *m_edMenu{};
    bool            m_editorSized = false;
    QDockWidget    *m_pkgDock{};
    int             m_docsLeft = 0;
    bool            m_docsSized = false;
    QAction        *m_breakAct{}, *m_helpWordAct{}, *m_splashAct{};
    QPointer<QSplashScreen> m_splash;
    QElapsedTimer   m_splashSince;
    bool            m_splashWanted = true;
    QAction        *m_themeActs[THEME_COUNT]{};
    QFont           m_mono, m_defaultMono;
    QByteArray      m_defaultState;
    int             m_theme = THEME_SYSTEM;
    const bool      m_persist;
    bool            m_parked = false, m_done = false, m_closing = false, m_shown = false;
    int             m_ask = COZY_ASK_PROMPT;
    struct Plot { QString name; QByteArray svg; };
    QVector<Plot>   m_plots;
    int             m_plotAt = 0;
    bool            m_plotOk = false;
    QVector<WsRow>  m_wsRows;

    bool            m_test = false, m_verdictGiven = false;
    QStringList     m_script;
    int             m_scriptAt = 0, m_checks = 0, m_failures = 0, m_testBreakMs = 0, m_testCloseMs = 0, m_quitCode = -1;
    bool            m_testBreakArmed = false;
    QStringList     m_testBusy;
    QString         m_testViewBusy, m_testHelpBusy, m_testPkgBusy, m_testKeysNote, m_testEdBusy, m_testFace;
    QStringList     m_testAsked;
    bool            m_testFontSaid = false;
    QString         m_stream, m_testDir;
};

/* ================= entry ==================================================== */

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)               /* before there is a display to need */
        if (!strcmp(argv[i], "--version")) {
            printf("cozy-qt %s (Qt %s)\n", cozy_gui_version(), qVersion());
            return 0;
        } else if (!strcmp(argv[i], "--keys")) {  /* the editor's commands and the two maps' keys for them */
            fputs(KeyMap::table().toUtf8().constData(), stdout);
            return 0;
        }
    cozy_gui_prepare();
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("cozy"));
    QCoreApplication::setApplicationName(QStringLiteral("cozy-qt"));
    /* COZY_QT_CONFIG=DIR: the window's settings are kept in DIR (as
     * cozy/cozy-qt.ini) and not in the platform's own place. On a Mac that
     * place is the user's preferences whatever HOME says, so a test that
     * moved HOME alone read and wrote the real ones (0.2.11 to 0.2.13). */
    if (!qEnvironmentVariableIsEmpty("COZY_QT_CONFIG")) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QString::fromLocal8Bit(qgetenv("COZY_QT_CONFIG")));
    }
    g_sysStyle   = app.style()->objectName();
    g_sysPalette = app.palette();
    g_sysFont    = app.font();
    g_brandFonts = loadBrandFonts();

    const QStringList args = app.arguments();
    const int ti = int(args.indexOf(QStringLiteral("--test")));
    const bool test = ti >= 0 && ti + 1 < args.size();
    const int oi = int(args.indexOf(QStringLiteral("--out")));
    g_keysAsWritten = test;

    auto *bridge = new Bridge;
    auto *pump = new OutputPump;
    pump->begin();
    /* Qt's own remarks are not the session's: they go where stderr went
     * before the console took it */
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &msg) {
        dprintf(g_real_err, "cozy-qt: %s\n", msg.toLocal8Bit().constData());
    });

    /* a test session reads and writes nobody's settings or history, unless
     * that is what it tests (--persist, with HOME pointed somewhere empty) */
    MainWindow w(bridge, pump, !test || args.contains(QStringLiteral("--persist")), !test);   /* (a test has nobody to answer a dialog) */
    if (test) w.testRun(args.at(ti + 1), oi >= 0 && oi + 1 < args.size() ? args.at(oi + 1) : QString());
    w.show();
    /* the cover: as the View menu says; never in a test unless that is the test; never with --no-splash */
    if (!args.contains(QStringLiteral("--no-splash")) && (test ? args.contains(QStringLiteral("--splash")) : w.splashWanted())) w.showSplash();

    auto *repl = new ReplThread(bridge);
    repl->start();
    return app.exec();
}

#include "cozy_qt.moc"
