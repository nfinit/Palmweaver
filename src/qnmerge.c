/*
 * qnmerge.c - Merge Quick Notes (portable). See qnmerge.h.
 */
#include "pwport.h"
#include "pwutil.h"
#include "quicknote.h"
#include "qnmerge.h"
#include "search.h"

#define QMERGE_OLD_PATH L"\\Notes"   /* 0.3's, on a card */

/* n decimal digits at s, into *out; 0 if any isn't a digit. */
static int Digits(const wchar_t *s, int n, int *out)
{
    int i, v = 0;

    for (i = 0; i < n; i++) {
        if (s[i] < L'0' || s[i] > L'9') return 0;
        v = v * 10 + (s[i] - L'0');
    }
    *out = v;
    return 1;
}

int QMerge_ParseName(const wchar_t *name, int *year, int *month, int *day)
{
    int y, m, d;

    /* "YYYY-MM-DD.txt": 14 chars */
    if (!name || lstrlenW(name) != 14) return 0;
    if (name[4] != L'-' || name[7] != L'-' || name[10] != L'.') return 0;
    if (Pw_FoldCase(name[11]) != L't' || Pw_FoldCase(name[12]) != L'x' ||
        Pw_FoldCase(name[13]) != L't') {
        return 0;
    }
    if (!Digits(name, 4, &y) || !Digits(name + 5, 2, &m) || !Digits(name + 8, 2, &d)) return 0;
    if (y < 1601 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
    *year = y;
    *month = m;
    *day = d;
    return 1;
}

/* Same day: 0; else <0 or >0 as a's day is before or after b's. */
static int DayCmp(const QMergeNote *a, const QMergeNote *b)
{
    if (a->year != b->year) return a->year < b->year ? -1 : 1;
    if (a->month != b->month) return a->month < b->month ? -1 : 1;
    if (a->day != b->day) return a->day < b->day ? -1 : 1;
    return 0;
}

/* Merge order: day, then time written, then folder. */
static int Before(const QMergeNote *a, const QMergeNote *b)
{
    int c = DayCmp(a, b);

    if (c != 0) return c < 0;
    if (a->timeHi != b->timeHi) return a->timeHi < b->timeHi;
    if (a->timeLo != b->timeLo) return a->timeLo < b->timeLo;
    return a->folder < b->folder;
}

void QMerge_Sort(QMergeNote *notes, int n)
{
    QMergeNote t;
    int i, j;

    /* Insertion sort: stable, no memory, and a few hundred notes (a year
     * of them, once a day) are quick enough; an already sorted run costs
     * one pass. */
    for (i = 1; i < n; i++) {
        t = notes[i];
        for (j = i; j > 0 && Before(&t, &notes[j - 1]); j--) notes[j] = notes[j - 1];
        notes[j] = t;
    }
}

int QMerge_DayEnd(const QMergeNote *notes, int n, int start)
{
    int i;

    if (start >= n) return n;
    for (i = start + 1; i < n && DayCmp(&notes[i], &notes[start]) == 0; i++) {}
    return i;
}

void QMerge_Summarize(const QMergeNote *notes, int n, int dest, QMergeSummary *s)
{
    int i, end;

    s->notes = n > 0 ? n : 0;
    s->days = s->moves = s->joins = s->joined = s->inPlace = 0;
    for (i = 0; i < n; i = end) {
        end = QMerge_DayEnd(notes, n, i);
        s->days++;
        if (end - i > 1) {
            s->joins++;
            s->joined += end - i;
        } else if (notes[i].folder == dest) {
            s->inPlace++;
        } else {
            s->moves++;
        }
    }
}

int QMerge_Separator(int len, wchar_t beforeLast, wchar_t last)
{
    if (len <= 0) return 0;
    if (last != L'\n') return 2;
    if (len == 1 || beforeLast == L'\n') return 0;
    return 1;
}

/* path already in out[0..n), without case? */
static int Listed(const wchar_t *const *out, int n, const wchar_t *path)
{
    int i;

    for (i = 0; i < n; i++) {
        if (lstrcmpiW(out[i], path) == 0) return 1;
    }
    return 0;
}

int QMerge_VolumePaths(const wchar_t *path, int card, const wchar_t **out)
{
    int n = 0;

    if (path && path[0]) out[n++] = path;
    if (!Listed(out, n, QNOTE_DEFAULT_PATH)) out[n++] = QNOTE_DEFAULT_PATH;
    if (card && !Listed(out, n, QMERGE_OLD_PATH)) out[n++] = QMERGE_OLD_PATH;
    return n;
}

int QMerge_Contains(const PwDoc *hay, PwDoc *part)
{
    int n = Doc_Length(part), len = Doc_Length(hay), from = 0, pos;
    const wchar_t *text;

    if (n == 0) return 1;
    if (n > len) return 0;
    text = Doc_ContigPtr(part, 0, n);
    if (!text) return 0;
    /* Whole lines only: "10" is not in "100" (its file would be deleted). */
    while (from + n <= len &&
           Search_Find(hay, text, n, from, PW_FIND_MATCHCASE, &pos, NULL) && pos >= from) {
        if ((pos == 0 || Doc_CharAt(hay, pos - 1) == L'\n') &&
            (pos + n == len || text[n - 1] == L'\n' || Doc_CharAt(hay, pos + n) == L'\n')) {
            return 1;
        }
        from = pos + 1;
    }
    return 0;
}
