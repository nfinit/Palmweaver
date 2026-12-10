/*
 * test_qnmerge.c - qnmerge.c: note names, merge order, what a merge does,
 * the blank line between joined parts, and the folders looked in.
 */
#include "check.h"
#include "pwutil.h"
#include "quicknote.h"
#include "qnmerge.h"
#include "doc.h"

static void SetDoc(PwDoc *d, const wchar_t *text)
{
    Doc_Replace(d, 0, Doc_Length(d), text, (int)lstrlenW(text));
}

/* A part already in the destination note: left behind by an earlier
 * merge (its delete failed), so a join skips it instead of doubling it. */
void suite_qnmerge_contains(void)
{
    PwDoc hay, part;

    CHECK_EQ_INT(Doc_Init(&hay), PW_OK);
    CHECK_EQ_INT(Doc_Init(&part), PW_OK);
    SetDoc(&hay, L"first note\n\nsecond note\nline two\n\nthird");

    SetDoc(&part, L"second note\nline two\n");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&part, L"first note");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&part, L"third");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&part, L"first note\n\nsecond note\nline two\n\nthird");   /* all of it */
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);

    SetDoc(&part, L"Second note");   /* case counts */
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);
    SetDoc(&part, L"second note\nline three");   /* edited since */
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);
    SetDoc(&part, L"first note\n\nsecond note\nline two\n\nthird!");   /* longer */
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);

    SetDoc(&part, L"");   /* an empty part adds nothing anyway */
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&hay, L"");
    SetDoc(&part, L"x");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);

    /* The gap anywhere: text split across it still matches. */
    SetDoc(&hay, L"abcdef");
    Doc_Replace(&hay, 3, 3, L"XY", 2);   /* "abcXYdef", gap moved mid-text */
    SetDoc(&part, L"abcXYdef");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    Doc_Replace(&part, 2, 2, L"Q", 1);   /* not in it */
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);

    /* Whole lines only, wherever the first match is. */
    SetDoc(&hay, L"Notes for 100\n10\nNo");
    SetDoc(&part, L"Not");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);
    SetDoc(&part, L"10");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&part, L"10\n");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&part, L"0\n10");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);
    SetDoc(&part, L"No");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 1);
    SetDoc(&hay, L"aaaa");
    SetDoc(&part, L"aa");
    CHECK_EQ_INT(QMerge_Contains(&hay, &part), 0);

    Doc_Free(&part);
    Doc_Free(&hay);
}

void suite_qnmerge_name(void)
{
    int y = -1, m = -1, d = -1;

    CHECK_EQ_INT(QMerge_ParseName(L"2026-12-08.txt", &y, &m, &d), 1);
    CHECK_EQ_INT(y, 2026);
    CHECK_EQ_INT(m, 12);
    CHECK_EQ_INT(d, 8);
    CHECK_EQ_INT(QMerge_ParseName(L"1999-01-31.TXT", &y, &m, &d), 1);   /* FAT: any case */
    CHECK_EQ_INT(d, 31);
    CHECK_EQ_INT(QMerge_ParseName(L"2026-12-08.Txt", &y, &m, &d), 1);

    /* Not notes: left where they are. */
    y = m = d = -1;
    CHECK_EQ_INT(QMerge_ParseName(L"2026-12-08.txt.pw~", &y, &m, &d), 0);
    CHECK_EQ_INT(y, -1);   /* untouched */
    CHECK_EQ_INT(QMerge_ParseName(L"2026-12-8.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"2026_12_08.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"2026-12-08.doc", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"2026-12-08txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"20a6-12-08.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L" 2026-12-08.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"Palmweaver.id", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(NULL, &y, &m, &d), 0);

    /* Dates QNote_FileName wouldn't make. */
    CHECK_EQ_INT(QMerge_ParseName(L"2026-13-01.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"2026-00-01.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"2026-01-00.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"2026-01-32.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"1600-01-01.txt", &y, &m, &d), 0);
    CHECK_EQ_INT(QMerge_ParseName(L"1601-01-01.txt", &y, &m, &d), 1);
    CHECK_EQ_INT(QMerge_ParseName(L"9999-12-31.txt", &y, &m, &d), 1);
}

static QMergeNote Note(int folder, int y, int m, int d, unsigned long hi, unsigned long lo)
{
    QMergeNote n;

    n.folder = folder;
    n.year = y;
    n.month = m;
    n.day = d;
    n.timeHi = hi;
    n.timeLo = lo;
    return n;
}

void suite_qnmerge_order(void)
{
    QMergeNote v[7];
    QMergeSummary s;

    /* Two folders' listings, one after the other (as the app scans). */
    v[0] = Note(0, 2026, 12, 8, 5, 0);   /* device, written later */
    v[1] = Note(0, 2026, 12, 1, 1, 0);
    v[2] = Note(0, 2025, 12, 31, 1, 0);
    v[3] = Note(1, 2026, 12, 8, 4, 9);   /* card, same day, older */
    v[4] = Note(1, 2026, 1, 15, 2, 0);
    v[5] = Note(2, 2026, 12, 8, 4, 9);   /* 0.3's folder: same time as v[3] */
    v[6] = Note(2, 2026, 12, 1, 0, 7);
    QMerge_Sort(v, 7);

    CHECK_EQ_INT(v[0].year, 2025);
    CHECK_EQ_INT(v[1].month, 1);
    CHECK_EQ_INT(v[2].day, 1);           /* 12-01: oldest first */
    CHECK_EQ_INT(v[2].folder, 2);
    CHECK_EQ_INT(v[3].day, 1);
    CHECK_EQ_INT(v[3].folder, 0);
    CHECK_EQ_INT(v[4].folder, 1);        /* 12-08: (4,9) folder 1, (4,9) folder 2, (5,0) */
    CHECK_EQ_INT(v[5].folder, 2);
    CHECK_EQ_INT(v[6].folder, 0);
    CHECK_EQ_INT(v[6].timeHi, 5);

    CHECK_EQ_INT(QMerge_DayEnd(v, 7, 0), 1);
    CHECK_EQ_INT(QMerge_DayEnd(v, 7, 2), 4);
    CHECK_EQ_INT(QMerge_DayEnd(v, 7, 4), 7);
    CHECK_EQ_INT(QMerge_DayEnd(v, 7, 7), 7);

    /* Into folder 1 (the card): 2025-12-31 moves, 2026-01-15 is there,
     * 12-01 and 12-08 are joined (2 + 3 notes). */
    QMerge_Summarize(v, 7, 1, &s);
    CHECK_EQ_INT(s.notes, 7);
    CHECK_EQ_INT(s.days, 4);
    CHECK_EQ_INT(s.moves, 1);
    CHECK_EQ_INT(s.inPlace, 1);
    CHECK_EQ_INT(s.joins, 2);
    CHECK_EQ_INT(s.joined, 5);

    /* Into folder 0 (device memory): 12-31 is there, 01-15 moves. */
    QMerge_Summarize(v, 7, 0, &s);
    CHECK_EQ_INT(s.moves, 1);
    CHECK_EQ_INT(s.inPlace, 1);
    CHECK_EQ_INT(s.joins, 2);

    /* Into folder 2 (0.3's): both single days move. */
    QMerge_Summarize(v, 7, 2, &s);
    CHECK_EQ_INT(s.moves, 2);
    CHECK_EQ_INT(s.inPlace, 0);
    CHECK_EQ_INT(s.joins, 2);

    /* Nothing found. */
    QMerge_Sort(v, 0);
    QMerge_Summarize(v, 0, 0, &s);
    CHECK_EQ_INT(s.notes, 0);
    CHECK_EQ_INT(s.days, 0);
    CHECK_EQ_INT(s.moves + s.joins + s.inPlace, 0);
}

void suite_qnmerge_separator(void)
{
    /* "abc" + "\n\n" + next: one blank line between. */
    CHECK_EQ_INT(QMerge_Separator(3, L'b', L'c'), 2);
    CHECK_EQ_INT(QMerge_Separator(1, 0, L'c'), 2);
    /* "abc\n": one more. */
    CHECK_EQ_INT(QMerge_Separator(4, L'c', L'\n'), 1);
    /* "abc\n\n" or "\n": the blank line is there. */
    CHECK_EQ_INT(QMerge_Separator(5, L'\n', L'\n'), 0);
    CHECK_EQ_INT(QMerge_Separator(1, 0, L'\n'), 0);
    /* Nothing yet: no blank line at the top. */
    CHECK_EQ_INT(QMerge_Separator(0, 0, 0), 0);
}

void suite_qnmerge_paths(void)
{
    const wchar_t *p[QMERGE_MAX_PATHS];

    /* The default path: 0.3's \Notes added on a card only. */
    CHECK_EQ_INT(QMerge_VolumePaths(QNOTE_DEFAULT_PATH, 1, p), 2);
    CHECK_EQ_WSTR(p[0], QNOTE_DEFAULT_PATH);
    CHECK_EQ_WSTR(p[1], L"\\Notes");
    CHECK_EQ_INT(QMerge_VolumePaths(QNOTE_DEFAULT_PATH, 0, p), 1);

    /* A path of the owner's: the default is looked in too. */
    CHECK_EQ_INT(QMerge_VolumePaths(L"\\Journal", 1, p), 3);
    CHECK_EQ_WSTR(p[0], L"\\Journal");
    CHECK_EQ_WSTR(p[1], QNOTE_DEFAULT_PATH);
    CHECK_EQ_WSTR(p[2], L"\\Notes");
    CHECK_EQ_INT(QMerge_VolumePaths(L"\\Journal", 0, p), 2);

    /* 0.3's own path, in another case: listed once. */
    CHECK_EQ_INT(QMerge_VolumePaths(L"\\NOTES", 1, p), 2);
    CHECK_EQ_WSTR(p[0], L"\\NOTES");
    CHECK_EQ_WSTR(p[1], QNOTE_DEFAULT_PATH);
    CHECK_EQ_INT(QMerge_VolumePaths(L"\\my documents\\notes", 0, p), 1);

    /* The volume's root (path ""): never listed as a path. */
    CHECK_EQ_INT(QMerge_VolumePaths(L"", 1, p), 2);
    CHECK_EQ_WSTR(p[0], QNOTE_DEFAULT_PATH);
}
