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

enum { THEME_SYSTEM = 0, THEME_LIGHT = 1, THEME_DARK = 2 };
static QString  g_sysStyle;
static QPalette g_sysPalette;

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
        h.read = cb_read; h.history_add = cb_history; h.plot = cb_plot; h.quit = cb_quit; h.ud = m_b;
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
    enum { OUT = 0, ERR = 1, PROMPT = 2, ENDED = 3 };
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
     * wanted" and EOT "the session is over". Terminal escapes have no
     * meaning here and are dropped. */
    void feed(unsigned char c)
    {
        switch (m_state) {
        case S_TEXT:
            if (c >= 1 && c <= 4) {
                flush();                         /* what was printed before the mark goes before it */
                if (c == 1)      m_err = true;
                else if (c == 2) m_err = false;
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
    bool m_err = false;
    QByteArray m_acc;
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
        if (isErr) f.setForeground(m_errColor);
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
        c.insertText(text);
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

    void setErrColor(const QColor &c) { m_errColor = c; }
    QColor errColor() const { return m_errColor; }
    bool hasPrompt() const { return m_hasPrompt; }
    void dropPending() { m_pending.clear(); m_pendingTail.clear(); }

    void injectAndSubmit(const QString &line)
    {
        if (!m_hasPrompt) return;
        if (m_search) searchEnd(false);
        setTail(line);
        submitTail();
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
    QColor m_errColor{200, 60, 40};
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
    PlotView() { setAutoFillBackground(true); }
    bool show(const QByteArray &svg) { bool ok = m_r.load(svg); m_r.setAspectRatioMode(Qt::KeepAspectRatio); update(); return ok; }
    bool valid() const { return m_r.isValid(); }
protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!m_r.isValid()) return;
        QPainter p(this);
        m_r.render(&p, QRectF(rect()));
    }
private:
    QSvgRenderer m_r;
};

/* ================= main window ============================================== */

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(Bridge *b, OutputPump *pump, bool persist) : m_b(b), m_pump(pump), m_persist(persist)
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
        addDockWidget(Qt::LeftDockWidgetArea, makeDock(QStringLiteral("Workspace"), m_ws, "workspace"));

        m_history = new QListWidget;
        connect(m_history, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it) {
            if (m_parked && m_ask == COZY_ASK_PROMPT) m_console->injectAndSubmit(it->data(Qt::UserRole).toString());
        });
        addDockWidget(Qt::LeftDockWidgetArea, makeDock(QStringLiteral("History"), m_history, "history"));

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
        QAction *aQuit = file->addAction(QStringLiteral("&Quit"));
        aQuit->setShortcut(QKeySequence::Quit);
        connect(aQuit, &QAction::triggered, this, &QWidget::close);

        auto *session = menuBar()->addMenu(QStringLiteral("&Session"));
        session->addAction(m_breakAct);
        QAction *aClear = session->addAction(QStringLiteral("&Clear the console"));
        connect(aClear, &QAction::triggered, this, [this] { m_console->clearScreen(); });

        auto *view = menuBar()->addMenu(QStringLiteral("&View"));
        const auto docks = findChildren<QDockWidget *>();
        for (QDockWidget *d : docks) view->addAction(d->toggleViewAction());
        view->addSeparator();
        auto *themeMenu = view->addMenu(QStringLiteral("&Theme"));
        auto *themeGroup = new QActionGroup(this);
        static const char *const themeNames[3] = { "System", "Light", "Dark" };
        for (int i = 0; i < 3; ++i) {
            QAction *a = themeMenu->addAction(QString::fromUtf8(themeNames[i]));
            a->setCheckable(true);
            themeGroup->addAction(a);
            m_themeActs[i] = a;
            connect(a, &QAction::triggered, this, [this, i] { applyTheme(i); });
        }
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
        QAction *aReset = view->addAction(QStringLiteral("&Default font"));
        aReset->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
        connect(aReset, &QAction::triggered, this, [this] { zoom(0); });
        view->addSeparator();
        QAction *aLayout = view->addAction(QStringLiteral("&Reset layout"));
        connect(aLayout, &QAction::triggered, this, [this] { restoreState(m_defaultState, LAYOUT_VERSION); });

        auto *help = menuBar()->addMenu(QStringLiteral("&Help"));
        for (const char *cmd : { "help", "tutor", "manual" }) {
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

        resizeDocks({ findChild<QDockWidget *>(QStringLiteral("dock_workspace")), m_dataDock }, { 270, 400 }, Qt::Horizontal);
        m_defaultState = saveState(LAYOUT_VERSION);
        int theme = THEME_SYSTEM;
        if (m_persist) {
            QSettings st;
            const QString t = st.value(QStringLiteral("look/theme")).toString();
            theme = t == QStringLiteral("dark") ? THEME_DARK : t == QStringLiteral("light") ? THEME_LIGHT : THEME_SYSTEM;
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
        setBusy(true);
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
        QTimer::singleShot(120000, this, [this] { fail(QStringLiteral("timed out at script line %1").arg(m_scriptAt)); verdict(); });
    }

protected:
    void closeEvent(QCloseEvent *e) override
    {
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
        if (m_test) m_stream += text;
        m_console->appendOutput(text, kind == OutputPump::ERR);
    }

    /* the REPL waits for a line: everything it printed is on the screen */
    void onParked()
    {
        QString prompt;
        { std::lock_guard<std::mutex> lk(m_b->q); m_ask = m_b->ask; prompt = m_b->prompt; }
        m_parked = true;
        if (m_test) m_stream += prompt;
        refreshPanes();
        setBusy(false);
        m_console->setInlinePrompt(m_ask != COZY_ASK_PROMPT);
        m_console->showPrompt(prompt);
        if (!m_shown) { m_shown = true; m_console->setFocus(); }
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

    void onQuitRequested(int code)
    {
        saveWindow();
        if (m_test) { m_quitCode = code; verdict(); return; }
        std::_Exit(code);
    }

    void onFinished(int rc)
    {
        m_done = true;
        if (m_test) { verdict(); return; }
        saveWindow();
        std::_Exit(rc);          /* not exit(): the pump's thread is still reading, and has nothing to tidy */
    }

private:
    static constexpr int    LAYOUT_VERSION = 1;
    static constexpr double FONT_MIN = 6.0, FONT_MAX = 48.0;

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
    void refreshPanes()
    {
        QVector<WsRow> rows;
        if (!m_b->tryIdle()) return;             /* the REPL has moved on: the panes keep what they show */
        cozy_gui_workspace(wsRow, &rows);
        m_b->idle.unlock();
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
        m_ws->resizeColumnToContents(0);
        m_ws->resizeColumnToContents(1);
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
    void applyTheme(int t)
    {
        if (t != m_theme) {
            QPalette pal = g_sysPalette;
            if (t == THEME_SYSTEM) {
                if (QStyle *s = QStyleFactory::create(g_sysStyle)) qApp->setStyle(s);
            } else {
                if (QStyle *s = QStyleFactory::create(QStringLiteral("Fusion"))) qApp->setStyle(s);
                pal = t == THEME_DARK ? darkPalette() : lightPalette();
            }
            qApp->setPalette(pal);
            QToolTip::setPalette(pal);
            m_theme = t;
            saveLook();
        }
        const bool dark = qApp->palette().color(QPalette::Base).lightness() < 128;
        m_console->setErrColor(dark ? QColor(240, 112, 92) : QColor(200, 60, 40));
        if (m_themeActs[t]) m_themeActs[t]->setChecked(true);
    }
    void applyMono()
    {
        m_console->setFont(m_mono);
        m_history->setFont(m_mono);
        m_gridView->setFont(m_mono);
        m_gridView->verticalHeader()->setDefaultSectionSize(QFontMetrics(m_mono).height() + 6);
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
        st.setValue(QStringLiteral("look/theme"), m_theme == THEME_DARK ? QStringLiteral("dark")
                                                : m_theme == THEME_LIGHT ? QStringLiteral("light") : QStringLiteral("system"));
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
            check(dark && light && qApp->palette() == g_sysPalette, QStringLiteral("theme switch (dark %1, light %2)").arg(dark).arg(light));
        } else if (verb == QStringLiteral("paste")) {            /* several lines at once, \n between them */
            QString t = rest; t.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            QApplication::clipboard()->setText(t);
            m_console->paste();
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
    QDockWidget    *m_dataDock{}, *m_plotDock{};
    QAction        *m_breakAct{};
    QAction        *m_themeActs[3]{};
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
    QString         m_testViewBusy;
    QString         m_stream, m_testDir;
};

/* ================= entry ==================================================== */

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)               /* before there is a display to need */
        if (!strcmp(argv[i], "--version")) {
            printf("cozy-qt %s (Qt %s)\n", cozy_gui_version(), qVersion());
            return 0;
        }
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("cozy"));
    QCoreApplication::setApplicationName(QStringLiteral("cozy-qt"));
    g_sysStyle   = app.style()->objectName();
    g_sysPalette = app.palette();

    const QStringList args = app.arguments();
    const int ti = int(args.indexOf(QStringLiteral("--test")));
    const bool test = ti >= 0 && ti + 1 < args.size();
    const int oi = int(args.indexOf(QStringLiteral("--out")));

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
    MainWindow w(bridge, pump, !test || args.contains(QStringLiteral("--persist")));
    if (test) w.testRun(args.at(ti + 1), oi >= 0 && oi + 1 < args.size() ? args.at(oi + 1) : QString());
    w.show();

    auto *repl = new ReplThread(bridge);
    repl->start();
    return app.exec();
}

#include "cozy_qt.moc"
