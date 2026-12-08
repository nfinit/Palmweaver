/*
 * layout.c - Line wrapping and caret/pixel mapping. See layout.h.
 */
#include "layout.h"

static int IsHigh(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
static int IsLow(wchar_t c)  { return c >= 0xDC00 && c <= 0xDFFF; }

/* Width of the unit at text[i] when it starts at pixel x; *units gets 1
 * or 2 (surrogate pair). */
static int UnitWidth(const PwLayout *lo, const wchar_t *text, int len, int i,
                     int x, int *units)
{
    wchar_t c = text[i];
    int w;

    *units = 1;
    if (c == L'\t') {
        if (lo->tabWidth > 0) return lo->tabWidth - (x % lo->tabWidth);
        c = L' ';
    } else if (IsHigh(c) && i + 1 < len && IsLow(text[i + 1])) {
        *units = 2;
    }
    w = lo->measure ? lo->measure(lo->ctx, c) : 0;
    return (w > 0) ? w : 0;
}

int Layout_WrapLine(const PwLayout *lo, const wchar_t *text, int len,
                    int *rowStarts, int maxRows)
{
    int rows = 1;
    int s = 0;          /* current row start */
    int x = 0;
    int brk = -1;       /* offset just after the last blank in this row */
    int i = 0;
    int w, units, ns;
    wchar_t c;

    if (rowStarts && maxRows > 0) rowStarts[0] = 0;
    if (!lo || !text || len <= 0 || lo->wrapWidth <= 0) return 1;

    while (i < len) {
        c = text[i];
        w = UnitWidth(lo, text, len, i, x, &units);
        if (c == L' ' || c == L'\t') {
            x += w;             /* blanks hang past the edge */
            i += units;
            brk = i;
            continue;
        }
        if (x + w > lo->wrapWidth && i > s) {
            ns = (brk > s) ? brk : i;
            if (rowStarts && rows < maxRows) rowStarts[rows] = ns;
            rows++;
            s = ns;
            x = 0;
            brk = -1;
            i = ns;             /* re-measure the carried-over word */
            continue;
        }
        x += w;
        i += units;
    }
    return rows;
}

int Layout_RowOfOffset(const int *rowStarts, int rows, int offset)
{
    int lo = 0, hi = rows - 1, mid;

    if (!rowStarts || rows <= 1) return 0;
    while (lo < hi) {
        mid = lo + (hi - lo + 1) / 2;
        if (rowStarts[mid] <= offset) lo = mid;
        else hi = mid - 1;
    }
    return lo;
}

int Layout_XOfOffset(const PwLayout *lo, const wchar_t *text, int len,
                     int rowStart, int offset)
{
    int x = 0, i = rowStart, units;

    if (!lo || !text) return 0;
    if (offset > len) offset = len;
    while (i < offset) {
        x += UnitWidth(lo, text, len, i, x, &units);
        i += units;
    }
    return x;
}

int Layout_OffsetAtX(const PwLayout *lo, const wchar_t *text, int len,
                     int rowStart, int rowEnd, int x, int lastRow)
{
    int i = rowStart, cx = 0, w, units, limit;

    if (!lo || !text) return rowStart;
    if (rowEnd > len) rowEnd = len;
    limit = rowEnd;
    if (!lastRow && rowEnd > rowStart) {
        /* Stay before the row's final unit (keep surrogate pairs whole). */
        limit = rowEnd - 1;
        if (limit > rowStart && IsLow(text[limit]) && IsHigh(text[limit - 1])) limit--;
    }
    if (x <= 0) return rowStart;

    while (i < limit) {
        w = UnitWidth(lo, text, len, i, cx, &units);
        if (x < cx + (w + 1) / 2) return i;
        cx += w;
        i += units;
    }
    return (i > limit) ? limit : i;
}
