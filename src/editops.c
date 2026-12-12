/*
 * editops.c - The text behind the editing commands. See editops.h.
 */
#include "pwport.h"
#include "pwutil.h"
#include "editops.h"

void Edit_LineRange(const PwDoc *d, int pos, int *start, int *end)
{
    int line = Doc_LineFromPos(d, pos);

    *start = Doc_LineStart(d, line);
    *end = (line + 1 < Doc_LineCount(d)) ? Doc_LineStart(d, line + 1) : Doc_Length(d);
}

int Edit_TabSpaces(const PwDoc *d, int pos, int tabSize)
{
    int p, col = 0;

    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;
    for (p = Doc_LineStart(d, Doc_LineFromPos(d, pos)); p < pos; p++) {
        if (PW_DOC_AT(d, p) == L'\t') col += tabSize - col % tabSize;
        else col++;
    }
    return tabSize - col % tabSize;
}

int Edit_Column(const PwDoc *d, int pos, int tabSize, int limit)
{
    int p, ls, col = 0;

    if (pos < 0) pos = 0;
    if (pos > Doc_Length(d)) pos = Doc_Length(d);
    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;
    ls = Doc_LineStart(d, Doc_LineFromPos(d, pos));
    if (pos - ls > limit) return pos - ls;   /* too far to read: characters */
    for (p = ls; p < pos; p++) {
        if (PW_DOC_AT(d, p) == L'\t') col += tabSize - col % tabSize;
        else col++;
    }
    return col;
}

static int IsBlankChar(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

int Edit_AutoWrap(const PwDoc *d, int caret, int width, int tabSize, int *start, int *end)
{
    int p, ls, col = 0, seenText = 0, runStart = -1, runCol = 0;
    int best = -1, bestEnd = -1, first = -1, firstEnd = -1;
    wchar_t c;

    if (width < 1 || caret < 1 || caret > Doc_Length(d)) return 0;
    c = PW_DOC_AT(d, caret - 1);
    if (IsBlankChar(c) || c == L'\n') return 0;
    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;

    ls = Doc_LineStart(d, Doc_LineFromPos(d, caret));
    for (p = ls; p < caret; p++) {
        c = PW_DOC_AT(d, p);
        if (IsBlankChar(c)) {
            if (seenText && runStart < 0) {   /* a run starts (not indentation) */
                runStart = p;
                runCol = col;
            }
            col += (c == L'\t') ? tabSize - col % tabSize : 1;
        } else {
            if (runStart >= 0) {   /* the run [runStart, p) ends */
                if (runCol <= width) {
                    best = runStart;
                    bestEnd = p;
                } else if (first < 0) {
                    first = runStart;
                    firstEnd = p;
                }
                runStart = -1;
            }
            seenText = 1;
            col++;
        }
    }
    if (col <= width) return 0;
    if (best < 0) {
        best = first;
        bestEnd = firstEnd;
    }
    if (best < 0) return 0;
    *start = best;
    *end = bestEnd;
    return 1;
}

int Edit_IsBlank(const PwDoc *d)
{
    int i, n = Doc_Length(d);
    wchar_t c;

    for (i = 0; i < n; i++) {
        c = PW_DOC_AT(d, i);
        if (c != L' ' && c != L'\t' && c != L'\n' && c != L'\r') return 0;
    }
    return 1;
}

int Edit_Rule(const PwDoc *d, int pos, int width, wchar_t *out, int cap)
{
    int n = 0, i, atStart;

    if (width < 1) return -1;
    atStart = (Doc_LineStart(d, Doc_LineFromPos(d, pos)) == pos);
    if ((atStart ? 0 : 1) + width + 1 + 1 > cap) return -1;
    if (!atStart) out[n++] = L'\n';
    for (i = 0; i < width; i++) out[n++] = L'-';
    out[n++] = L'\n';
    out[n] = 0;
    return n;
}

/* value as exactly `digits` digits (clamped to fit), at out[*n]. */
static void PutNum(wchar_t *out, int *n, int value, int digits)
{
    int i, max = 1;

    for (i = 0; i < digits; i++) max *= 10;
    if (value < 0) value = 0;
    if (value >= max) value = max - 1;
    for (i = digits - 1; i >= 0; i--) {
        out[*n + i] = (wchar_t)(L'0' + value % 10);
        value /= 10;
    }
    *n += digits;
}

int Edit_DateTime(int which, int year, int month, int day, int hour, int minute,
                  wchar_t *out, int cap)
{
    int n = 0, need;

    if (which == PW_DATE) need = 10;
    else if (which == PW_TIME) need = 5;
    else if (which == PW_DATETIME) need = 16;
    else return -1;
    if (cap < need + 1) return -1;
    if (which != PW_TIME) {
        PutNum(out, &n, year, 4);
        out[n++] = L'-';
        PutNum(out, &n, month, 2);
        out[n++] = L'-';
        PutNum(out, &n, day, 2);
        if (which == PW_DATETIME) out[n++] = L' ';
    }
    if (which != PW_DATE) {
        PutNum(out, &n, hour, 2);
        out[n++] = L':';
        PutNum(out, &n, minute, 2);
    }
    out[n] = 0;
    return n;
}

static int IsBlank(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

static int BlankLine(const PwDoc *d, int line)
{
    int p, e = Doc_LineEnd(d, line);

    for (p = Doc_LineStart(d, line); p < e; p++) {
        if (!IsBlank(PW_DOC_AT(d, p))) return 0;
    }
    return 1;
}

int Edit_ReflowRange(const PwDoc *d, int selStart, int selEnd, int *start, int *end)
{
    int first, last, lines = Doc_LineCount(d), t;

    if (selEnd < selStart) {
        t = selStart;
        selStart = selEnd;
        selEnd = t;
    }
    if (selEnd > selStart) {
        first = Doc_LineFromPos(d, selStart);
        last = Doc_LineFromPos(d, selEnd);
        *start = Doc_LineStart(d, first);
        if (Doc_LineStart(d, last) == selEnd && last > first) {
            *end = selEnd;   /* ends at a line start: that line stays out */
        } else {
            *end = Doc_LineEnd(d, last);
        }
        return *end > *start;
    }
    first = last = Doc_LineFromPos(d, selStart);
    if (BlankLine(d, first)) return 0;
    while (first > 0 && !BlankLine(d, first - 1)) first--;
    while (last + 1 < lines && !BlankLine(d, last + 1)) last++;
    *start = Doc_LineStart(d, first);
    *end = Doc_LineEnd(d, last);
    return 1;
}

int Edit_Reflow(const wchar_t *text, int n, int width, wchar_t *out, int cap)
{
    int i = 0, o = 0, lines = 0, inPara = 0, col = 0, lineEnd, blank, ws, k;
    int trailing, body;

    if (width < 20) width = 20;
    if (width > 200) width = 200;
    if (!out || cap < 1 || (n > 0 && !text)) return -1;
    if (n <= 0) {
        out[0] = 0;
        return 0;
    }
    trailing = (text[n - 1] == L'\n');
    body = trailing ? n - 1 : n;   /* the last line ends here */

    /* Output lines are joined with '\n': a new line writes one first. */
#define PW_NEWLINE() do { if (lines++ > 0) { if (o >= cap - 1) return -1; out[o++] = L'\n'; } col = 0; } while (0)

    for (;;) {   /* each line of text[0..body) */
        for (lineEnd = i; lineEnd < body && text[lineEnd] != L'\n'; lineEnd++) {}
        blank = 1;
        for (k = i; k < lineEnd && blank; k++) blank = IsBlank(text[k]);
        if (blank) {
            inPara = 0;
            PW_NEWLINE();
        } else {
            k = i;
            while (k < lineEnd) {
                while (k < lineEnd && IsBlank(text[k])) k++;
                if (k >= lineEnd) break;
                for (ws = k; k < lineEnd && !IsBlank(text[k]); k++) {}
                /* word text[ws..k) */
                if (!inPara) {
                    PW_NEWLINE();
                    inPara = 1;
                } else if (col + 1 + (k - ws) <= width) {
                    if (o >= cap - 1) return -1;
                    out[o++] = L' ';
                    col++;
                } else {
                    PW_NEWLINE();
                }
                if (o + (k - ws) > cap - 1) return -1;
                Pw_CopyW(out + o, text + ws, k - ws);
                o += k - ws;
                col += k - ws;
            }
        }
        if (lineEnd >= body) break;
        i = lineEnd + 1;
    }
#undef PW_NEWLINE
    if (trailing) {
        if (o >= cap - 1) return -1;
        out[o++] = L'\n';
    }
    out[o] = 0;
    return o;
}
