/* repl.h — interactive read-eval-print loop for Cozy. */
#ifndef COZY_REPL_H
#define COZY_REPL_H

#include <stdbool.h>
#include <stdio.h>

int repl_run(void);   /* runs until EOF; returns a process exit code */

/* The documents `manual` reads. repl_doc_at lists them (the word after
 * `manual`, "" for the manual itself; the file; a title), false past the
 * last. repl_doc_open opens the one asked for, looked for where `manual`
 * looks: null with *file set when it is not found, null with *file null
 * when there is no such document. They touch no interpreter. */
bool  repl_doc_at(int i, const char **name, const char **file, const char **title);
FILE *repl_doc_open(const char *name, const char **file);

#endif
