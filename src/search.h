/*
 * search.h - Find and Replace All over a PwDoc.
 *
 * Works on the whole document in one coordinate space (no paged windows,
 * no copying the text out of a control as 0.3 did for every Find Next).
 * Case-insensitive matching uses Pw_FoldCase (ASCII, Latin-1, Greek,
 * Cyrillic), wider than 0.3's ASCII-only folding.
 */
#ifndef SEARCH_H
#define SEARCH_H

#include "history.h"

#define PW_FIND_MATCHCASE 1
#define PW_FIND_BACKWARD  2
#define PW_FIND_WRAP      4   /* continue from the other end */

/* Forward: first match starting at or after `from`. Backward: last match
 * starting before `from`. Returns 1 and sets *outPos (and *outWrapped,
 * which may be NULL) when found; 0 otherwise. n must be > 0. */
int Search_Find(const PwDoc *d, const wchar_t *needle, int n, int from,
                int flags, int *outPos, int *outWrapped);

/* Replace every non-overlapping match, left to right, as ONE compact undo
 * step (Hist_ReplaceEach). Only PW_FIND_MATCHCASE is used from flags.
 * selStart/selEnd is the selection before it, which undo restores (so
 * undo leaves the caret where the user was, not at the first match).
 * *outCount gets the number of replacements made. PW_OK, PW_EINVAL or
 * PW_ENOMEM; on PW_ENOMEM nothing was replaced (*outCount is 0). If the
 * step is too big for the undo budget it is still made and history is
 * dropped (Hist_TakeDropped). */
int Search_ReplaceAll(PwHistory *h, PwDoc *d, const wchar_t *needle, int n,
                      const wchar_t *repl, int m, int flags,
                      int selStart, int selEnd, int *outCount);

#endif /* SEARCH_H */
