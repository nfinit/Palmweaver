/*
 * doc.c - Gap-buffer document with a lazily-shifted line-start index.
 * See doc.h for the contract.
 *
 * Line index design (same idea as Scintilla's Partitioning):
 *   ls is a gap vector holding one start position per line. Inserting or
 *   deleting text shifts the starts of every later line. Instead of
 *   touching them all, entries with index > stepLine are stored WITHOUT a
 *   pending stepDelta, which LsGet adds on read. Consecutive edits near one
 *   place only move the step point a little, so typing is O(1) amortized.
 *
 * Invariants (checked by the harness's differential tests):
 *   - 0 <= gapStart <= gapEnd <= cap
 *   - lineCount >= 1, LsGet(0) == 0, starts strictly increasing
 *   - 0 <= stepLine <= lineCount - 1
 *   - LsGet(i) - 1 is the position of a L'\n' for every i >= 1
 */
#include "doc.h"

#define DOC_INIT_CHARS 256
#define DOC_INIT_LINES 64
#define DOC_GAP_MIN    4096    /* text gap slack after growth, chars */
#define DOC_GAP_MAX    65536
#define LS_GAP_MIN     256     /* line index slack after growth, entries */

/* ---- line-start gap vector ---------------------------------------- */

static int LsRawIndex(const PwDoc *d, int i)
{
    return (i < d->lsGapStart) ? i : i + (d->lsGapEnd - d->lsGapStart);
}

static int LsGet(const PwDoc *d, int i)
{
    int v = d->ls[LsRawIndex(d, i)];
    if (i > d->stepLine) v += d->stepDelta;
    return v;
}

static void LsAddRaw(PwDoc *d, int i, int delta)
{
    d->ls[LsRawIndex(d, i)] += delta;
}

/* Make entries (stepLine, p] absolute. Requires nothing about p. */
static void LsApplyStepTo(PwDoc *d, int p)
{
    int j;

    if (p > d->lineCount - 1) p = d->lineCount - 1;
    if (p <= d->stepLine) return;
    if (d->stepDelta != 0) {
        for (j = d->stepLine + 1; j <= p; j++) LsAddRaw(d, j, d->stepDelta);
    }
    d->stepLine = p;
}

/* Make entries (p, stepLine] pending again. Requires p < stepLine. */
static void LsBackStepTo(PwDoc *d, int p)
{
    int j;

    if (d->stepDelta != 0) {
        for (j = p + 1; j <= d->stepLine; j++) LsAddRaw(d, j, -d->stepDelta);
    }
    d->stepLine = p;
}

/* Add delta to every entry with index > line. */
static void LsAddDelta(PwDoc *d, int line, int delta)
{
    if (delta == 0) return;

    if (d->stepDelta == 0) {
        d->stepLine = line;
        d->stepDelta = delta;
    } else if (line >= d->stepLine) {
        LsApplyStepTo(d, line);
        d->stepDelta += delta;
    } else if (d->stepLine - line <= d->lineCount / 10 + 1) {
        LsBackStepTo(d, line);
        d->stepDelta += delta;
    } else {
        LsApplyStepTo(d, d->lineCount - 1);
        d->stepLine = line;
        d->stepDelta = delta;
    }
}

static void LsMoveGap(PwDoc *d, int i)
{
    int gapLen = d->lsGapEnd - d->lsGapStart;

    if (i < d->lsGapStart) {
        Pw_MoveInts(d->ls + i + gapLen, d->ls + i, d->lsGapStart - i);
    } else if (i > d->lsGapStart) {
        Pw_MoveInts(d->ls + d->lsGapStart, d->ls + d->lsGapEnd, i - d->lsGapStart);
    }
    d->lsGapStart = i;
    d->lsGapEnd = i + gapLen;
}

/* Ensure room for `extra` more entries. PW_OK or PW_ENOMEM (unchanged). */
static int LsReserve(PwDoc *d, int extra)
{
    int gapLen = d->lsGapEnd - d->lsGapStart;
    int slack, newCap, tail;
    int *nl;

    if (extra <= gapLen) return PW_OK;

    slack = d->lineCount / 8;
    if (slack < LS_GAP_MIN) slack = LS_GAP_MIN;
    if (extra > PW_MAX_CHARS - d->lineCount - slack) return PW_ENOMEM;
    newCap = d->lineCount + extra + slack;

    nl = Pw_AllocInts(newCap);
    if (!nl) return PW_ENOMEM;

    tail = d->lsCap - d->lsGapEnd;
    Pw_CopyInts(nl, d->ls, d->lsGapStart);
    Pw_CopyInts(nl + newCap - tail, d->ls + d->lsGapEnd, tail);
    Pw_Free(d->ls);
    d->ls = nl;
    d->lsGapEnd = newCap - tail;
    d->lsCap = newCap;
    return PW_OK;
}

/* Remove entries [i, i+k). i >= 1 (line 0 is never removed). */
static void LsRemove(PwDoc *d, int i, int k)
{
    int below;

    if (k <= 0) return;
    if (d->stepLine >= i) {
        below = d->stepLine - i + 1;
        if (below > k) below = k;
        d->stepLine -= below;
    }
    LsMoveGap(d, i);
    d->lsGapEnd += k;
    d->lineCount -= k;
}

/* Insert one entry per L'\n' in text (absolute start = base + j + 1) at
 * index i. Capacity must already be reserved. */
static void LsInsertFromText(PwDoc *d, int i, const wchar_t *text, int len, int base)
{
    int j, added = 0;
    int absolute = (i <= d->stepLine);
    int adjust = absolute ? 0 : d->stepDelta;

    LsMoveGap(d, i);
    for (j = 0; j < len; j++) {
        if (text[j] == L'\n') {
            d->ls[d->lsGapStart++] = base + j + 1 - adjust;
            added++;
        }
    }
    d->lineCount += added;
    if (absolute) d->stepLine += added;
}

/* ---- text gap buffer ---------------------------------------------- */

static void MoveGap(PwDoc *d, int pos)
{
    int gapLen = d->gapEnd - d->gapStart;

    if (pos < d->gapStart) {
        Pw_MoveW(d->buf + pos + gapLen, d->buf + pos, d->gapStart - pos);
    } else if (pos > d->gapStart) {
        Pw_MoveW(d->buf + d->gapStart, d->buf + d->gapEnd, pos - d->gapStart);
    }
    d->gapStart = pos;
    d->gapEnd = pos + gapLen;
}

/* Ensure the gap holds at least `need` chars. PW_OK or PW_ENOMEM. */
static int GrowText(PwDoc *d, int need)
{
    int len = PW_DOC_LEN(d);
    int gapLen = d->gapEnd - d->gapStart;
    int extra, newCap, tail;
    wchar_t *nb;

    if (need <= gapLen) return PW_OK;

    /* Frugal growth: the old and new buffers coexist during the copy, so
     * a percentage-based growth would double peak memory on big files. */
    extra = len / 16;
    if (extra < DOC_GAP_MIN) extra = DOC_GAP_MIN;
    if (extra > DOC_GAP_MAX) extra = DOC_GAP_MAX;
    if (need > PW_MAX_CHARS - len - extra) return PW_ENOMEM;
    newCap = len + need + extra;

    nb = Pw_AllocChars(newCap);
    if (!nb) return PW_ENOMEM;

    tail = d->cap - d->gapEnd;
    Pw_CopyW(nb, d->buf, d->gapStart);
    Pw_CopyW(nb + newCap - tail, d->buf + d->gapEnd, tail);
    Pw_Free(d->buf);
    d->buf = nb;
    d->gapEnd = newCap - tail;
    d->cap = newCap;
    return PW_OK;
}

/* ---- change tracking ------------------------------------------------ */

/* Widen the change span by an edit that replaced [s, e) with n chars. */
static void TrackChange(PwDoc *d, int s, int e, int n)
{
    int delta = n - (e - s);
    int lo, hi;

    if (!d->chgAny) {
        d->chgAny = 1;
        d->chgLo = s;
        d->chgHi = s + n;
        d->chgDelta = delta;
        return;
    }
    /* Carry the old span through this edit, then join the edit to it.
     * (A start after s would move, but joining the edit pulls it to s.) */
    lo = d->chgLo;
    hi = d->chgHi;
    if (hi > s) hi = (hi >= e) ? hi + delta : s + n;
    if (lo > s) lo = s;
    if (hi < s + n) hi = s + n;
    d->chgLo = lo;
    d->chgHi = hi;
    d->chgDelta += delta;
}

void Doc_ChangeReset(PwDoc *d)
{
    d->chgAny = 0;
    d->chgLo = 0;
    d->chgHi = 0;
    d->chgDelta = 0;
}

int Doc_ChangeSpan(const PwDoc *d, int *lo, int *hi, int *delta)
{
    if (!d->chgAny) return 0;
    if (lo) *lo = d->chgLo;
    if (hi) *hi = d->chgHi;
    if (delta) *delta = d->chgDelta;
    return 1;
}

/* ---- public API ---------------------------------------------------- */

int Doc_Init(PwDoc *d)
{
    if (!d) return PW_EINVAL;

    d->buf = Pw_AllocChars(DOC_INIT_CHARS);
    d->ls = Pw_AllocInts(DOC_INIT_LINES);
    if (!d->buf || !d->ls) {
        Pw_Free(d->buf);
        Pw_Free(d->ls);
        d->buf = NULL;
        d->ls = NULL;
        return PW_ENOMEM;
    }
    d->cap = DOC_INIT_CHARS;
    d->gapStart = 0;
    d->gapEnd = DOC_INIT_CHARS;

    d->ls[0] = 0;
    d->lsCap = DOC_INIT_LINES;
    d->lsGapStart = 1;
    d->lsGapEnd = DOC_INIT_LINES;
    d->lineCount = 1;
    d->stepLine = 0;
    d->stepDelta = 0;
    Doc_ChangeReset(d);
    return PW_OK;
}

void Doc_Free(PwDoc *d)
{
    if (!d) return;
    Pw_Free(d->buf);
    Pw_Free(d->ls);
    d->buf = NULL;
    d->ls = NULL;
    d->cap = d->gapStart = d->gapEnd = 0;
    d->lsCap = d->lsGapStart = d->lsGapEnd = 0;
    d->lineCount = 0;
    d->stepLine = 0;
    d->stepDelta = 0;
}

int Doc_Length(const PwDoc *d)
{
    return PW_DOC_LEN(d);
}

int Doc_LineCount(const PwDoc *d)
{
    return d->lineCount;
}

wchar_t Doc_CharAt(const PwDoc *d, int pos)
{
    if (pos < 0 || pos >= PW_DOC_LEN(d)) return 0;
    return PW_DOC_AT(d, pos);
}

int Doc_GetText(const PwDoc *d, int start, int n, wchar_t *out)
{
    int first;

    if (!d || !out || start < 0 || n < 0 || start > PW_DOC_LEN(d) - n) {
        return PW_EINVAL;
    }
    /* Part before the gap, then the part after it. */
    first = d->gapStart - start;
    if (first < 0) first = 0;
    if (first > n) first = n;
    Pw_CopyW(out, d->buf + start, first);
    if (n > first) {
        int src = start + first + (d->gapEnd - d->gapStart);
        Pw_CopyW(out + first, d->buf + src, n - first);
    }
    return PW_OK;
}

int Doc_LineStart(const PwDoc *d, int line)
{
    if (line <= 0) return 0;
    if (line >= d->lineCount) line = d->lineCount - 1;
    return LsGet(d, line);
}

int Doc_LineEnd(const PwDoc *d, int line)
{
    if (line < 0) line = 0;
    if (line >= d->lineCount - 1) return PW_DOC_LEN(d);
    return LsGet(d, line + 1) - 1;
}

int Doc_LineLength(const PwDoc *d, int line)
{
    return Doc_LineEnd(d, line) - Doc_LineStart(d, line);
}

int Doc_LineFromPos(const PwDoc *d, int pos)
{
    int lo = 0;
    int hi = d->lineCount - 1;
    int mid;

    if (pos <= 0) return 0;
    if (pos > PW_DOC_LEN(d)) pos = PW_DOC_LEN(d);

    /* Largest line whose start is <= pos. */
    while (lo < hi) {
        mid = lo + (hi - lo + 1) / 2;
        if (LsGet(d, mid) <= pos) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

int Doc_Replace(PwDoc *d, int start, int end, const wchar_t *text, int len)
{
    int docLen, delLen, nl, i, ls, le, status;

    if (!d) return PW_EINVAL;
    docLen = PW_DOC_LEN(d);
    if (start < 0 || end < start || end > docLen || len < 0 || (len > 0 && !text)) {
        return PW_EINVAL;
    }
    delLen = end - start;
    if (len - delLen > PW_MAX_CHARS - docLen) return PW_ENOMEM;

    nl = 0;
    for (i = 0; i < len; i++) {
        if (text[i] == L'\n') nl++;
    }

    /* Allocate everything first so a failure leaves the content as-is. */
    if (len > delLen) {
        status = GrowText(d, len - delLen);
        if (status != PW_OK) return status;
    }
    if (nl > 0) {
        status = LsReserve(d, nl);
        if (status != PW_OK) return status;
    }

    ls = Doc_LineFromPos(d, start);
    le = (delLen > 0) ? Doc_LineFromPos(d, end) : ls;

    /* Lines starting in (start, end] lose their line break. */
    if (le > ls) LsRemove(d, ls + 1, le - ls);

    MoveGap(d, start);
    d->gapEnd += delLen;
    Pw_CopyW(d->buf + d->gapStart, text, len);
    d->gapStart += len;

    /* Every remaining later line moves by the size change; then the new
     * line breaks are added with absolute positions. */
    LsAddDelta(d, ls, len - delLen);
    if (nl > 0) LsInsertFromText(d, ls + 1, text, len, start);
    TrackChange(d, start, end, len);
    return PW_OK;
}

int Doc_Reserve(PwDoc *d, int chars, int lines)
{
    int status;

    if (!d || chars < 0 || lines < 0) return PW_EINVAL;
    status = GrowText(d, chars);
    if (status != PW_OK) return status;
    return LsReserve(d, lines);
}

int Doc_Adopt(PwDoc *d, wchar_t *buf, int len, int cap)
{
    int nl = 0;
    int i, j, newCap;
    int *ls;

    if (!d || !buf || len < 0 || cap < len || cap <= 0) return PW_EINVAL;

    for (i = 0; i < len; i++) {
        if (buf[i] == L'\n') nl++;
    }
    newCap = nl + 1 + LS_GAP_MIN;
    ls = Pw_AllocInts(newCap);
    if (!ls) return PW_ENOMEM;

    ls[0] = 0;
    j = 1;
    for (i = 0; i < len; i++) {
        if (buf[i] == L'\n') ls[j++] = i + 1;
    }

    Pw_Free(d->buf);
    Pw_Free(d->ls);
    d->buf = buf;
    d->cap = cap;
    d->gapStart = len;
    d->gapEnd = cap;
    d->ls = ls;
    d->lsCap = newCap;
    d->lsGapStart = j;
    d->lsGapEnd = newCap;
    d->lineCount = j;
    d->stepLine = 0;
    d->stepDelta = 0;
    Doc_ChangeReset(d);
    return PW_OK;
}

const wchar_t *Doc_ContigPtr(PwDoc *d, int start, int n)
{
    int gapLen;

    if (!d || start < 0 || n < 0 || start > PW_DOC_LEN(d) - n) return NULL;
    gapLen = d->gapEnd - d->gapStart;

    if (start + n <= d->gapStart) return d->buf + start;
    if (start >= d->gapStart) return d->buf + start + gapLen;

    /* The gap splits the range: move it to whichever end is cheaper. */
    if (d->gapStart - start <= start + n - d->gapStart) {
        MoveGap(d, start);
        return d->buf + start + gapLen;
    }
    MoveGap(d, start + n);
    return d->buf + start;
}
