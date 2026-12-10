/*
 * slice.c - Mapping and syncing a document slice shown in an EDIT
 * control. See slice.h.
 */
#include "slice.h"

static int IsLowSur(wchar_t c)  { return c >= 0xDC00 && c <= 0xDFFF; }
static int IsHighSur(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }

/* Control offset of line k's first character shown (k >= first line). */
static int CtlLineStart(const PwDoc *d, const PwSlice *s, int k, int l0)
{
    if (k <= l0) return 0;
    return (Doc_LineStart(d, k) - s->start) + (k - l0);
}

int Slice_CtlLength(const PwDoc *d, const PwSlice *s)
{
    return (s->end - s->start) +
           (Doc_LineFromPos(d, s->end) - Doc_LineFromPos(d, s->start));
}

int Slice_DocToCtl(const PwDoc *d, const PwSlice *s, int pos)
{
    if (pos < s->start) pos = s->start;
    if (pos > s->end) pos = s->end;
    /* Each L'\n' in [start, pos) is two characters in the control. */
    return (pos - s->start) + (Doc_LineFromPos(d, pos) - Doc_LineFromPos(d, s->start));
}

int Slice_CtlToDoc(const PwDoc *d, const PwSlice *s, int ctl)
{
    int l0, hi, lo, mid, base, p, lineEnd;

    if (ctl <= 0) return s->start;
    l0 = Doc_LineFromPos(d, s->start);
    hi = Doc_LineFromPos(d, s->end);
    lo = l0;
    while (lo < hi) {   /* last line whose control start is <= ctl */
        mid = lo + (hi - lo + 1) / 2;
        if (CtlLineStart(d, s, mid, l0) <= ctl) lo = mid;
        else hi = mid - 1;
    }
    base = (lo == l0) ? s->start : Doc_LineStart(d, lo);
    p = base + (ctl - CtlLineStart(d, s, lo, l0));
    lineEnd = Doc_LineEnd(d, lo);
    if (lineEnd > s->end) lineEnd = s->end;
    if (p > lineEnd) p = lineEnd;   /* on the CR/LF pair, or past the end */
    return p;
}

int Slice_RowLabel(const PwDoc *d, const PwSlice *s, int rowCtl)
{
    int pos, line;

    if (rowCtl < 0 || rowCtl > Slice_CtlLength(d, s)) return 0;
    pos = Slice_CtlToDoc(d, s, rowCtl);
    if (pos >= s->end && s->end < Doc_Length(d)) return 0;   /* not loaded */
    line = Doc_LineFromPos(d, pos);
    return (Doc_LineStart(d, line) == pos) ? line + 1 : 0;
}

/* Don't let a slice edge fall between a surrogate pair. */
static int FixEdge(const PwDoc *d, int pos, int forward)
{
    int len = Doc_Length(d);
    if (pos > 0 && pos < len && IsLowSur(PW_DOC_AT(d, pos)) &&
        IsHighSur(PW_DOC_AT(d, pos - 1))) {
        return forward ? pos + 1 : pos - 1;
    }
    return pos;
}

void Slice_Choose(const PwDoc *d, int anchor, int target, int wholeMax, PwSlice *out)
{
    Slice_ChooseLead(d, anchor, target, 4, wholeMax, out);
}

void Slice_ChooseLead(const PwDoc *d, int anchor, int target, int lead,
                      int wholeMax, PwSlice *out)
{
    int len = Doc_Length(d);
    int lines = Doc_LineCount(d);
    int aLine, k, used, budget, left, start, end;

    if (anchor < 0) anchor = 0;
    if (anchor > len) anchor = len;
    if (target > wholeMax) target = wholeMax;
    if (target < 2) target = 2;

    /* Small enough: show it all. */
    if (len + (lines - 1) <= wholeMax) {
        out->start = 0;
        out->end = len;
        return;
    }

    aLine = Doc_LineFromPos(d, anchor);

    /* Up from the anchor: whole lines while they fit in lead/8 of it. */
    if (lead < 0) lead = 0;
    if (lead > 8) lead = 8;
    budget = (int)((long)target * lead / 8);
    used = anchor - Doc_LineStart(d, aLine);
    if (used > budget) {
        start = FixEdge(d, anchor - budget, 0);   /* very long line: cut it */
        used = anchor - start;
    } else {
        k = aLine;
        while (k > 0 && used + Doc_LineLength(d, k - 1) + 2 <= budget) {
            k--;
            used += Doc_LineLength(d, k) + 2;
        }
        start = Doc_LineStart(d, k);
        /* A long line above, and little shown before it: part of it, or
         * the caret could never get into it (review, 0.4.0.106). */
        if (k > 0 && used + 2 < budget && used < budget / 2 &&
            Doc_LineLength(d, k - 1) > target / 4) {
            start = FixEdge(d, start - 1 - (budget - used - 2), 1);
            used = budget;
        }
    }

    /* Down from the anchor with the rest. */
    budget = target - used;
    left = Doc_LineEnd(d, aLine) - anchor;
    if (left > budget) {
        end = FixEdge(d, anchor + budget, 1);
    } else {
        k = aLine;
        while (k + 1 < lines && left + 2 + Doc_LineLength(d, k + 1) <= budget) {
            k++;
            left += 2 + Doc_LineLength(d, k);
        }
        end = Doc_LineEnd(d, k);
        /* The same below. */
        if (k + 1 < lines && left + 2 < budget && left < budget / 2 &&
            Doc_LineLength(d, k + 1) > target / 4) {
            end = FixEdge(d, end + 1 + (budget - left - 2), 0);
        }

        /* Reached the end of the document: spend what's left going up. */
        if (end == len && start > 0 && start == Doc_LineStart(d, Doc_LineFromPos(d, start))) {
            budget = target - (used + left);
            k = Doc_LineFromPos(d, start);
            while (k > 0 && Doc_LineLength(d, k - 1) + 2 <= budget) {
                k--;
                budget -= Doc_LineLength(d, k) + 2;
            }
            start = Doc_LineStart(d, k);
        }
    }
    out->start = start;
    out->end = end;
}

int Slice_Render(const PwDoc *d, int start, int end, wchar_t *out, int cap)
{
    int i, n = 0;
    wchar_t c;

    if (!out || cap <= 0 || start < 0 || end < start || end > Doc_Length(d)) return -1;
    for (i = start; i < end; i++) {
        c = PW_DOC_AT(d, i);
        if (c == L'\n') {
            if (n + 2 >= cap) return -1;
            out[n++] = L'\r';
            out[n++] = L'\n';
        } else {
            if (n + 1 >= cap) return -1;
            out[n++] = c;
        }
    }
    out[n] = 0;
    return n;
}

int Slice_Diff(const PwDoc *d, const PwSlice *s, wchar_t *ctl, int n,
               int hintCtl, PwSliceEdit *out)
{
    int r, w = 0, hint = -1, irregular = 0;
    int lenS = s->end - s->start;
    int lenT, maxP, maxQ, p, q;
    wchar_t c;

    /* CRLF -> LF in place, finding the hint's LF position on the way. */
    for (r = 0; r < n; r++) {
        if (r == hintCtl) hint = w;
        c = ctl[r];
        if (c == L'\r') {
            if (r + 1 < n && ctl[r + 1] == L'\n') {
                r++;
            } else {
                irregular = 1;   /* lone CR: becomes a line break */
            }
            ctl[w++] = L'\n';
        } else {
            if (c == L'\n') irregular = 1;   /* lone LF */
            ctl[w++] = c;
        }
    }
    if (hintCtl >= n) hint = w;
    lenT = w;

    maxP = (lenT < lenS) ? lenT : lenS;
    if (hint >= 0 && hint < maxP) maxP = hint;
    p = 0;
    while (p < maxP && ctl[p] == PW_DOC_AT(d, s->start + p)) p++;

    maxQ = ((lenT < lenS) ? lenT : lenS) - p;
    q = 0;
    while (q < maxQ && ctl[lenT - 1 - q] == PW_DOC_AT(d, s->end - 1 - q)) q++;

    if (lenT == lenS && p + q == lenT && !irregular) return 0;

    out->start = s->start + p;
    out->end = s->end - q;
    out->text = ctl + p;
    out->len = lenT - q - p;
    out->irregular = irregular;
    return 1;
}

int Slice_FromDocChange(const PwDoc *d, PwSlice *s, int oldCtlLen,
                        int *ctlFrom, int *ctlTo, int *docFrom, int *docTo)
{
    int lo, hi, delta, newEnd, suffix;
    PwSlice ns;

    if (!Doc_ChangeSpan(d, &lo, &hi, &delta)) {
        *ctlFrom = *ctlTo = 0;
        *docFrom = *docTo = s->start;
        return 1;   /* nothing changed */
    }
    /* Inside means: nothing before the slice moved, and the old text the
     * change covers ([lo, hi - delta) in old positions) lies within it. */
    if (lo < s->start || hi - delta > s->end || lo > s->end + delta) return 0;

    newEnd = s->end + delta;
    ns.start = s->start;
    ns.end = newEnd;
    /* The slice's unchanged tail [hi, newEnd) is the same text in the
     * control before and after, so measure it in control chars. */
    suffix = (newEnd - hi) + (Doc_LineFromPos(d, newEnd) - Doc_LineFromPos(d, hi));
    *ctlFrom = Slice_DocToCtl(d, &ns, lo);
    *ctlTo = oldCtlLen - suffix;
    *docFrom = lo;
    *docTo = hi;
    if (*ctlTo < *ctlFrom) return 0;   /* inconsistent: rebuild instead */
    s->end = newEnd;
    return 1;
}
