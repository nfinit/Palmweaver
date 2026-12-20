/*
 * search.c - Find and Replace All over a PwDoc. See search.h.
 *
 * Scans split around the gap buffer so the inner loop walks contiguous
 * wchar_t pointers with no per-character gap check, and ASCII case folding
 * stays inline (non-ASCII falls through to Pw_FoldCase).
 */
#include "search.h"

#define FOLD_FAST(c) \
    ((wchar_t)(((unsigned int)(c) < 0x80) \
               ? (((c) >= L'A' && (c) <= L'Z') ? ((c) + 32) : (c)) \
               : Pw_FoldCase((c))))

static int MatchAt(const PwDoc *d, int pos, const wchar_t *needle, int n, int fold)
{
    int i;
    wchar_t c;

    for (i = 1; i < n; i++) {
        c = PW_DOC_AT(d, pos + i);
        if (fold) {
            if (FOLD_FAST(c) != FOLD_FAST(needle[i])) return 0;
        } else if (c != needle[i]) {
            return 0;
        }
    }
    return 1;
}

static int MatchContig(const wchar_t *p, const wchar_t *needle, int n, int fold)
{
    int i;

    if (!fold) {
        for (i = 1; i < n; i++) {
            if (p[i] != needle[i]) return 0;
        }
        return 1;
    }
    for (i = 1; i < n; i++) {
        if (FOLD_FAST(p[i]) != FOLD_FAST(needle[i])) return 0;
    }
    return 1;
}

/* First match starting in [lo, hi], scanning up. -1 if none. */
static int ScanUp(const PwDoc *d, int lo, int hi, const wchar_t *needle, int n, int fold)
{
    int gapStart = d->gapStart;
    int gapLen = d->gapEnd - gapStart;
    int end1, start2, p;
    wchar_t first = fold ? FOLD_FAST(needle[0]) : needle[0];
    const wchar_t *buf = d->buf;

    if (lo > hi) return -1;

    /* 1. Completely before the gap (p + n <= gapStart). */
    end1 = gapStart - n;
    if (end1 > hi) end1 = hi;
    if (lo <= end1) {
        if (!fold) {
            for (p = lo; p <= end1; p++) {
                if (buf[p] == first && MatchContig(buf + p, needle, n, 0)) return p;
            }
        } else {
            for (p = lo; p <= end1; p++) {
                wchar_t c = buf[p];
                if (FOLD_FAST(c) == first && MatchContig(buf + p, needle, n, 1)) return p;
            }
        }
        lo = end1 + 1;
    }

    /* 2. Positions straddling the gap (at most n - 1 starts). */
    start2 = gapStart;
    if (lo < start2) {
        int bridgeHi = start2 - 1;
        if (bridgeHi > hi) bridgeHi = hi;
        for (p = lo; p <= bridgeHi; p++) {
            wchar_t c = buf[p];
            if (fold) c = FOLD_FAST(c);
            if (c == first && MatchAt(d, p, needle, n, fold)) return p;
        }
        lo = bridgeHi + 1;
    }

    /* 3. Completely after the gap (p >= gapStart). */
    if (lo <= hi) {
        const wchar_t *post = buf + gapLen;
        if (!fold) {
            for (p = lo; p <= hi; p++) {
                if (post[p] == first && MatchContig(post + p, needle, n, 0)) return p;
            }
        } else {
            for (p = lo; p <= hi; p++) {
                wchar_t c = post[p];
                if (FOLD_FAST(c) == first && MatchContig(post + p, needle, n, 1)) return p;
            }
        }
    }
    return -1;
}

/* Last match starting in [lo, hi], scanning down. -1 if none. */
static int ScanDown(const PwDoc *d, int lo, int hi, const wchar_t *needle, int n, int fold)
{
    int gapStart = d->gapStart;
    int gapLen = d->gapEnd - gapStart;
    int start2, end1, p;
    wchar_t first = fold ? FOLD_FAST(needle[0]) : needle[0];
    const wchar_t *buf = d->buf;

    if (lo > hi) return -1;

    /* 1. Completely after the gap (p >= gapStart). */
    start2 = gapStart;
    if (hi >= start2) {
        int postLo = lo > start2 ? lo : start2;
        const wchar_t *post = buf + gapLen;
        if (!fold) {
            for (p = hi; p >= postLo; p--) {
                if (post[p] == first && MatchContig(post + p, needle, n, 0)) return p;
            }
        } else {
            for (p = hi; p >= postLo; p--) {
                wchar_t c = post[p];
                if (FOLD_FAST(c) == first && MatchContig(post + p, needle, n, 1)) return p;
            }
        }
        hi = postLo - 1;
    }

    /* 2. Positions straddling the gap. */
    end1 = gapStart - n;
    if (hi > end1 && hi >= lo) {
        int bridgeLo = (end1 + 1 > lo) ? end1 + 1 : lo;
        for (p = hi; p >= bridgeLo; p--) {
            wchar_t c = buf[p];
            if (fold) c = FOLD_FAST(c);
            if (c == first && MatchAt(d, p, needle, n, fold)) return p;
        }
        hi = bridgeLo - 1;
    }

    /* 3. Completely before the gap. */
    if (hi >= lo) {
        if (!fold) {
            for (p = hi; p >= lo; p--) {
                if (buf[p] == first && MatchContig(buf + p, needle, n, 0)) return p;
            }
        } else {
            for (p = hi; p >= lo; p--) {
                wchar_t c = buf[p];
                if (FOLD_FAST(c) == first && MatchContig(buf + p, needle, n, 1)) return p;
            }
        }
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
