/* gui/cozy_gui.h — what a windowed host asks of Cozy (cozy-qt; 0.2.11,
 * design entry 55).
 *
 * The host does not evaluate anything. It runs the REPL, the same repl_run()
 * a terminal runs, on a thread of its own, and stands where the line editor
 * stands: the REPL asks for a line, the host's window supplies one. So the
 * prompt's commands, continuation lines, input(), pause(), the demo and the
 * tutor are the terminal's, because they are the same code.
 *
 * Plain C, and nothing of the interpreter's own headers: the window is the
 * one C++ file in the tree, and value.h is C23.
 *
 * WHO MAY CALL WHAT. cozy_gui_run() runs on the REPL's thread and calls the
 * host back on that thread. cozy_gui_break() is for any thread. Everything
 * under "while the REPL waits" reads the interpreter's memory and may be
 * called only while the REPL is inside the host's read(): the host keeps a
 * lock the REPL's thread holds whenever it is not waiting there. */
#ifndef COZY_GUI_H
#define COZY_GUI_H
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { COZY_ASK_PROMPT, COZY_ASK_INPUT, COZY_ASK_PAUSE } CozyAsk;

typedef struct {
    /* The REPL wants a line: the prompt ("cozy> ", the continuation prompt),
     * input()'s question or pause()'s message. Everything printed so far has
     * been flushed. Returns the line malloc'd, without its newline; null at
     * the end of input (the session ends). Abandoned with Break: set
     * *cancelled and return null. */
    char *(*read)(void *ud, CozyAsk ask, const char *prompt, bool *cancelled);
    /* An entry for the history: a whole entry, several lines if it had them. */
    void  (*history_add)(void *ud, const char *entry);
    /* A plot was written to this file (an absolute path). */
    void  (*plot)(void *ud, const char *path);
    /* exit() or quit() was called. Must not return. */
    void  (*quit)(void *ud, int code);
    /* packeur was called: show the list of packages (0.2.13). */
    void  (*packages)(void *ud);
    void  *ud;
} CozyGuiHost;

/* The REPL, until the end of input. Call once, on the thread that is to be
 * the interpreter's. */
int  cozy_gui_run(const CozyGuiHost *host);

/* Break: stop what is running at its next loop pass or call. Any thread.
 * A Break stays asked for until something sees it, so the host withdraws
 * one that nothing saw (cozy_gui_break_clear) when it hands the REPL its
 * next line: otherwise it would stop that line instead. */
void cozy_gui_break(void);
void cozy_gui_break_clear(void);

const char *cozy_gui_version(void);

/* ---- while the REPL waits ------------------------------------------- */

/* The workspace as `who` lists it: loaded packages first, then the names
 * that are no package's. kind is who's word ("array", "record", ...), detail
 * the rest of who's line ("3x4 Float"); viewable says cozy_gui_shape will
 * answer for the name. */
typedef void (*CozyGuiRow)(void *ud, const char *name, bool pkg, const char *kind,
                           const char *detail, bool viewable);
void cozy_gui_workspace(CozyGuiRow row, void *ud);

/* A value as a grid. path is a global's name, or name.field.field. An array
 * is itself; a record of columns of one length is a table, a column to a
 * field; any other record is a list of its fields; a sparse matrix is its
 * stored entries as row, column, value. False if there is no such value or
 * it has no grid (a number, a string, a function, a tensor). title is a
 * line to put above the grid. */
bool cozy_gui_shape(const char *path, long *rows, long *cols, char *title, size_t cap);

/* The heading of column c (from 0): a table's field name, else the number. */
void cozy_gui_colname(const char *path, long c, char *buf, size_t cap);

/* The text of cell (r, c), from 0, printed as the REPL prints that element
 * under the current format. Returns 0 for text (set it left), 1 for anything
 * else (set it right), -1 if there is no such cell: the value may have
 * changed since its shape was asked, so every call checks. */
int  cozy_gui_cell(const char *path, long r, long c, char *buf, size_t cap);

/* The names Tab offers for `word`. add() returns false to stop. */
void cozy_gui_complete(const char *word, bool (*add)(void *ud, const char *name), void *ud);

/* ---- documents and help (0.2.12) ----
 *
 * What the REPL would hand a pager it hands a host down the output stream,
 * between ENQ (5) and ACK (6), so that it comes after what was printed
 * before it and before the next prompt: a first line saying what it is,
 * then the text.
 *     "page"       an entry's output under `more on`
 *     "doc NAME"   `manual NAME` was typed (NAME as below; nothing follows)
 * (The other marks in the stream: SOH..STX around a diagnostic, ETX "a line
 * is wanted", EOT "the session is over".) */

/* Call once before any thread is started: it settles what the calls below
 * only read. */
void  cozy_gui_prepare(void);

/* The documents `manual` reads: the word that asks for each ("" for the
 * manual itself), its file's name, and a title. False past the last. Any
 * thread. */
bool  cozy_gui_doc_at(int i, const char **name, const char **file, const char **title);

/* The text of one, found where `manual` finds it: malloc'd, with its length;
 * null when it is not installed. Reads files and nothing of the session:
 * any thread, at any time. */
char *cozy_gui_doc(const char *name, size_t *len);

/* While the REPL waits: what `help WHAT` prints, or `lookfor WHAT` when
 * WHAT is several words. malloc'd. */
char *cozy_gui_help(const char *what);

/* ---- packages (0.2.13) ----
 *
 * While the REPL waits: the packages packeur offers, in its order. `name`
 * is what load() takes ("dist"), `label` what clear() takes to unload it
 * (the label of its file, as `who` shows it), `names` how many of its names
 * are in the workspace now, `about` the head of the file's own first
 * comment. The host does not load or unload anything: it types load(...)
 * or clear(...) at the prompt, as its user would. */
typedef void (*CozyGuiPkg)(void *ud, const char *name, const char *label, bool loaded, int names, const char *about);
void cozy_gui_packages(CozyGuiPkg row, void *ud);

/* ---- the editor (0.2.15) ----
 *
 * The reserved words, one at a time; null past the last. Any thread. (The
 * names of the builtins are what cozy_gui_complete("") gives at the first
 * prompt, less these.)
 *
 * One more thing comes down the output stream between ENQ and ACK:
 *     "edit PATH"  `edit PATH` was typed (PATH absolute; "edit" alone: a
 *                  new buffer) */
const char *cozy_gui_keyword(int i);

#ifdef __cplusplus
}
#endif
#endif
