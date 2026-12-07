/*
 * search.c - Find and Replace All over a PwDoc. See search.h.
 */
#include "search.h"

static int MatchAt(const PwDoc *d, int pos, const wchar_t *needle, int n, int fold)
{
    int i;
    wchar_t c;

    for (i = 0; i < n; i++) {
        c = PW_DOC_AT(d, pos + i);
        if (fold) {
            if (Pw_FoldCase(c) != Pw_FoldCase(needle[i])) return 0;
        } else if (c != needle[i]) {
            return 0;
        }
    }
    return 1;
}

/* First match starting in [lo, hi], scanning up. -1 if none. */
static int ScanUp(const PwDoc *d, int lo, int hi, const wchar_t *needle, int n, int fold)
{
    int p;
    wchar_t first = fold ? Pw_FoldCase(needle[0]) : needle[0];
    wchar_t c;

    for (p = lo; p <= hi; p++) {
        c = PW_DOC_AT(d, p);
        if (fold) c = Pw_FoldCase(c);
        if (c == first && MatchAt(d, p, needle, n, fold)) return p;
    }
    return -1;
}

/* Last match starting in [lo, hi], scanning down. -1 if none. */
static int ScanDown(const PwDoc *d, int lo, int hi, const wchar_t *needle, int n, int fold)
{
    int p;
    wchar_t first = fold ? Pw_FoldCase(needle[0]) : needle[0];
    wchar_t c;

    for (p = hi; p >= lo; p--) {
        c = PW_DOC_AT(d, p);
        if (fold) c = Pw_FoldCase(c);
        if (c == first && MatchAt(d, p, needle, n, fold)) return p;
    }
    return -1;
}

int Search_Find(const PwDoc *d, const wchar_t *needle, int n, int from,
                int flags, int *outPos, int *outWrapped)
{
    int last, found, wrapped = 0;
    int fold = !(flags & PW_FIND_MATCHCASE);

    if (outWrapped) *outWrapped = 0;
    if (!d || !needle || n <= 0) return 0;
    last = Doc_Length(d) - n;           /* last possible match start */
    if (last < 0) return 0;
    if (from < 0) from = 0;
    if (from > last + 1) from = last + 1;

    if (!(flags & PW_FIND_BACKWARD)) {
        found = ScanUp(d, from, last, needle, n, fold);
        if (found < 0 && (flags & PW_FIND_WRAP) && from > 0) {
            found = ScanUp(d, 0, from - 1, needle, n, fold);
            wrapped = 1;
        }
    } else {
        found = ScanDown(d, 0, from - 1, needle, n, fold);
        if (found < 0 && (flags & PW_FIND_WRAP) && from <= last) {
            found = ScanDown(d, from, last, needle, n, fold);
            wrapped = 1;
        }
    }
    if (found < 0) return 0;
    if (outPos) *outPos = found;
    if (outWrapped) *outWrapped = wrapped;
    return 1;
}

/*
 * Find every match first (left to right, not overlapping), then replace
 * them all with one Hist_ReplaceEach: one compact undo entry instead of
 * one per match (0.4.0.19 lost undo for ~7,200 matches), and no change at
 * all if memory runs out.
 */
int Search_ReplaceAll(PwHistory *h, PwDoc *d, const wchar_t *needle, int n,
                      const wchar_t *repl, int m, int flags,
                      int selStart, int selEnd, int *outCount)
{
    int *at = NULL, *grown;
    int cap = 0, count = 0, pos = 0, found, status;
    int findFlags = flags & PW_FIND_MATCHCASE;

    if (outCount) *outCount = 0;
    if (!h || !d || !needle || n <= 0 || m < 0 || (m > 0 && !repl)) return PW_EINVAL;

    while (Search_Find(d, needle, n, pos, findFlags, &found, NULL)) {
        if (count == cap) {
            cap = cap ? cap * 2 : 64;
            grown = Pw_AllocInts(cap);
            if (!grown) {
                Pw_Free(at);
                return PW_ENOMEM;
            }
            Pw_CopyInts(grown, at, count);
            Pw_Free(at);
            at = grown;
        }
        at[count++] = found;
        pos = found + n;
    }
    if (count == 0) return PW_OK;

    status = Hist_ReplaceEach(h, d, at, count, n, repl, m, selStart, selEnd);
    Pw_Free(at);
    if (status == PW_OK && outCount) *outCount = count;
    return status;
}
