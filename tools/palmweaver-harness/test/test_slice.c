/*
 * test_slice.c - slice.c: the portable half of the EDIT-control view.
 *
 * The "control" here is a plain CRLF buffer edited the way a user would
 * edit an EDIT control. After every step the control must hold exactly the
 * slice rendered with CRLF, which is the invariant view.c relies on.
 */
#include <stdlib.h>
#include <string.h>
#include "testutil.h"
#include "slice.h"
#include "history.h"

enum { CTLMAX = 4096 };

static wchar_t g_ctl[CTLMAX];   /* the simulated control */
static int g_cn;

static void RenderToCtl(PwDoc *d, PwSlice *s)
{
    g_cn = Slice_Render(d, s->start, s->end, g_ctl, CTLMAX);
    if (g_cn < 0) { fprintf(stderr, "render overflow\n"); abort(); }
}

/* Control == slice rendered? */
static int CtlInSync(PwDoc *d, PwSlice *s)
{
    static wchar_t r[CTLMAX];
    int n = Slice_Render(d, s->start, s->end, r, CTLMAX);
    if (n != g_cn || memcmp(r, g_ctl, sizeof(wchar_t) * (size_t)n) != 0) {
        char a[200], b[200];
        r[n < 150 ? n : 150] = 0;
        g_ctl[g_cn < 150 ? g_cn : 150] = 0;
        pw_narrow(r, a, 200);
        pw_narrow(g_ctl, b, 200);
        fprintf(stderr, "  slice [%d,%d) renders %d \"%s\"\n  control has %d \"%s\"\n",
                s->start, s->end, n, a, g_cn, b);
        return 0;
    }
    return 1;
}

static int BetweenCrLf(int c)
{
    return c > 0 && c < g_cn && g_ctl[c - 1] == L'\r' && g_ctl[c] == L'\n';
}

void suite_slice_map(void)
{
    PwDoc d;
    PwSlice s;
    int c, p;

    DocFromString(&d, L"ab\ncd\n\nef");
    s.start = 0; s.end = Doc_Length(&d);
    RenderToCtl(&d, &s);
    CHECK_EQ_INT(g_cn, 12);
    CHECK_EQ_INT(Slice_CtlLength(&d, &s), 12);
    CHECK_EQ_INT(Slice_DocToCtl(&d, &s, 3), 4);    /* 'c' */
    CHECK_EQ_INT(Slice_DocToCtl(&d, &s, 6), 8);    /* empty line */
    CHECK_EQ_INT(Slice_CtlToDoc(&d, &s, 4), 3);
    CHECK_EQ_INT(Slice_CtlToDoc(&d, &s, 3), 2);    /* between CR and LF */
    CHECK_EQ_INT(Slice_CtlToDoc(&d, &s, 99), 9);

    /* A slice starting mid-line and ending mid-line. */
    s.start = 1; s.end = 8;   /* "b\ncd\n\ne" */
    CHECK_EQ_INT(Slice_CtlLength(&d, &s), 10);
    CHECK_EQ_INT(Slice_DocToCtl(&d, &s, 1), 0);
    CHECK_EQ_INT(Slice_DocToCtl(&d, &s, 0), 0);    /* clamped */
    CHECK_EQ_INT(Slice_DocToCtl(&d, &s, 7), 9);
    RenderToCtl(&d, &s);
    for (c = 0; c <= g_cn; c++) {
        p = Slice_CtlToDoc(&d, &s, c);
        if (BetweenCrLf(c)) CHECK_EQ_INT(Slice_DocToCtl(&d, &s, p), c - 1);
        else CHECK_EQ_INT(Slice_DocToCtl(&d, &s, p), c);
    }
    Doc_Free(&d);
}

void suite_slice_choose(void)
{
    PwDoc d;
    PwSlice s;
    wchar_t text[3000];
    int i, round, anchor, n, lead;

    /* Fits: the whole document. */
    DocFromString(&d, L"one\ntwo\nthree");
    Slice_Choose(&d, 5, 6, 100, &s);
    CHECK_EQ_INT(s.start, 0);
    CHECK_EQ_INT(s.end, 13);
    Doc_Free(&d);

    /* Lead: 30 lines of "abcd" (5 control chars + CR = 6 each). */
    for (i = 0; i < 30 * 5; i++) text[i] = (i % 5 == 4) ? L'\n' : L'a' + i % 5;
    Doc_Init(&d);
    Doc_Replace(&d, 0, 0, text, 30 * 5);
    Slice_ChooseLead(&d, 75, 48, 2, 48, &s);   /* line 15; 12 before, 36 after */
    CHECK_EQ_INT(s.start, 65);
    CHECK_EQ_INT(s.end, 104);
    Slice_ChooseLead(&d, 75, 48, 6, 48, &s);   /* 36 before, 12 after */
    CHECK_EQ_INT(s.start, 45);
    CHECK_EQ_INT(s.end, 84);
    Slice_ChooseLead(&d, 140, 48, 2, 48, &s);  /* near the end: the rest goes up */
    CHECK_EQ_INT(s.end, 150);
    CHECK(Slice_CtlLength(&d, &s) > 40);
    Doc_Free(&d);

    /* The caret walks to the slice's edge, a new slice loads there, and so
     * on (view.c's CheckEdges): however long a line, both ways must reach
     * the document's end, and each slice must go on past the edge zone. */
    {
        static const int longLen[] = { 900, 1100, 2000, 2900, 3100, 4000, 6500, 16000 };
        static wchar_t x[16001];
        int t, up, steps, len, edge, pos, target;
        PwSlice ns;

        for (i = 0; i < 16000; i++) x[i] = L'x';
        for (t = 0; t < 32; t++) {
            target = (t & 8) ? 8000 : 4000;
            up = (t >> 4) & 1;
            Doc_Init(&d);
            for (i = 0; i < 121; i++) {
                len = Doc_Length(&d);
                Doc_Replace(&d, len, len, x, i == 60 ? longLen[t & 7] : 200);
                len = Doc_Length(&d);
                Doc_Replace(&d, len, len, L"\n", 1);
            }
            len = Doc_Length(&d);
            pos = up ? len : 0;
            Slice_Choose(&d, pos, target, 12000, &s);
            for (steps = 0; steps < 200 && pos != (up ? 0 : len); steps++) {
                edge = up ? s.start : s.end;
                if (edge == (up ? 0 : len)) {
                    pos = edge;
                    break;
                }
                Slice_ChooseLead(&d, edge, target, up ? 6 : 2, 12000, &ns);
                CHECK(Slice_CtlLength(&d, &ns) <= 12000);
                CHECK(up ? (ns.start == 0 || edge - ns.start >= target / 8)
                         : (ns.end == len || ns.end - edge >= target / 8));
                s = ns;
            }
            CHECK_EQ_INT(pos, up ? 0 : len);
            Doc_Free(&d);
        }
    }

    Rng_Seed(555UL);
    for (round = 0; round < 400; round++) {
        int target = 20 + Rng_Next(200);
        int wholeMax = target + Rng_Next(100);
        int longLines = Rng_Next(4) == 0;

        n = 200 + Rng_Next(2500);
        for (i = 0; i < n; i++) {
            int r = Rng_Next(longLines ? 400 : 12);
            text[i] = (r == 0) ? L'\n' : (r == 1 ? 0xD834 : L'x');
            if (text[i] == 0xD834) {
                if (i + 1 < n) text[++i] = 0xDD1E;
                else text[i] = L'y';
            }
        }
        Doc_Init(&d);
        Doc_Replace(&d, 0, 0, text, n);
        anchor = Rng_Next(n + 1);
        lead = (round % 2) ? 1 + Rng_Next(7) : 4;
        if (lead == 4) Slice_Choose(&d, anchor, target, wholeMax, &s);
        else Slice_ChooseLead(&d, anchor, target, lead, wholeMax, &s);

        CHECK(s.start <= anchor && anchor <= s.end);
        CHECK(Slice_CtlLength(&d, &s) <= wholeMax);
        CHECK(!(s.start > 0 && text[s.start] == 0xDD1E));
        CHECK(!(s.end < n && s.end > 0 && text[s.end] == 0xDD1E));
        /* Short lines (all under a quarter of the budget): slices start and
         * end on line boundaries. */
        {
            int maxLine = 0, ln;
            for (ln = 0; ln < Doc_LineCount(&d); ln++) {
                if (Doc_LineLength(&d, ln) > maxLine) maxLine = Doc_LineLength(&d, ln);
            }
            if (maxLine + 2 > target / 4) longLines = 1;
        }
        if (!longLines && Slice_CtlLength(&d, &s) > 0 && target >= 60) {
            CHECK(s.start == 0 || text[s.start - 1] == L'\n');
            CHECK(s.end == n || text[s.end] == L'\n');
        }
        /* The part before the anchor stays within its share unless the
         * end of the document handed it the rest (+1: a surrogate edge). */
        if (s.end < n || n + Doc_LineCount(&d) - 1 <= wholeMax) {
            int t = target > wholeMax ? wholeMax : target;
            if (n + Doc_LineCount(&d) - 1 > wholeMax) {
                CHECK(anchor - s.start <= t * lead / 8 + 1);
            }
        }
        /* Not wastefully small when the document is bigger than wholeMax. */
        if (n + Doc_LineCount(&d) - 1 > wholeMax && !longLines && target >= 60) {
            CHECK(Slice_CtlLength(&d, &s) >= target / 3);
        }
        Doc_Free(&d);
    }
}

/*
 * The big one: random user edits in the control, synced into the doc with
 * Slice_Diff + Hist_Edit, interleaved with document-side changes (undo,
 * redo, edits elsewhere) mirrored back with Slice_FromDocChange, and
 * occasional re-slicing. Control and slice must agree after every step.
 */
void suite_slice_sync(void)
{
    static wchar_t tmp[CTLMAX];
    static const wchar_t *pieces[] = { L"a", L"b", L" ", L"\r\n", L"xy\r\nz", L"\n" };
    PwDoc d;
    PwHistory h;
    PwSlice s;
    PwSliceEdit ed;
    int round, i, fails = 0, target, wholeMax;

    Rng_Seed(8086UL);
    DocFromString(&d, L"first line\nsecond line\nthird\n\nfifth line here\nsixth");
    Hist_Init(&h, 10000, 1L << 24);
    target = 40;
    wholeMax = 60;
    Slice_Choose(&d, 0, target, wholeMax, &s);
    RenderToCtl(&d, &s);

    for (round = 0; round < 6000 && fails < 3; round++) {
        int r = Rng_Next(100);

        if (r < 60) {
            /* ---- a user edit in the control ---- */
            int c, e, k, n = 0, kind = HIST_OTHER, ins = 0;
            int expectLen, plainInput;
            wchar_t add[16];

            c = Rng_Next(g_cn + 1);
            while (BetweenCrLf(c)) c--;
            e = c;
            if (Rng_Next(3) == 0) {
                e = c + Rng_Next(6);
                if (e > g_cn) e = g_cn;
                while (BetweenCrLf(e)) e++;
            }
            if (Rng_Next(4) != 0) {
                const wchar_t *pc = pieces[Rng_Next(Rng_Next(8) == 0 ? 6 : 5)];
                n = lstrlenW(pc);
                for (k = 0; k < n; k++) add[k] = pc[k];
                ins = 1;
            }
            if (g_cn - (e - c) + n >= CTLMAX - 8 || (e == c && n == 0)) continue;
            kind = ins ? HIST_TYPING : HIST_DELETE;
            /* What the document must gain: the edit measured in LF units
             * (a CRLF pair is one character in the document). */
            {
                int lf = 0;
                for (k = 0; k < n; k++) {
                    if (!(add[k] == L'\r' && k + 1 < n && add[k + 1] == L'\n')) lf++;
                }
                for (k = c; k < e; k++) {
                    if (!(g_ctl[k] == L'\r' && k + 1 < e && g_ctl[k + 1] == L'\n')) lf--;
                }
                expectLen = Doc_Length(&d) + lf;
                plainInput = !(n == 1 && add[0] == L'\n');
            }

            /* apply to the "control" */
            memmove(g_ctl + c + n, g_ctl + e, sizeof(wchar_t) * (size_t)(g_cn - e));
            for (k = 0; k < n; k++) g_ctl[c + k] = add[k];
            g_cn += n - (e - c);

            /* sync: what view.c does after EN_CHANGE */
            memcpy(tmp, g_ctl, sizeof(wchar_t) * (size_t)g_cn);
            if (Slice_Diff(&d, &s, tmp, g_cn, Rng_Next(5) ? c : -1, &ed)) {
                CHECK_EQ_INT(Hist_Edit(&h, &d, ed.start, ed.end, ed.text, ed.len,
                                       kind, ed.start, ed.end), PW_OK);
                s.end += ed.len - (ed.end - ed.start);
                if (plainInput) CHECK(!ed.irregular);
                if (ed.irregular) RenderToCtl(&d, &s);   /* view rebuilds */
            }
            CHECK_EQ_INT(Doc_Length(&d), expectLen);
        } else if (r < 85) {
            /* ---- a document-side change ---- */
            int ctlFrom, ctlTo, docFrom, docTo, sel0, sel1, k, m;
            int len = Doc_Length(&d);

            Doc_ChangeReset(&d);
            k = Rng_Next(4);
            if (k == 0) {
                Hist_Undo(&h, &d, &sel0, &sel1);
            } else if (k == 1) {
                Hist_Redo(&h, &d, &sel0, &sel1);
            } else {
                /* an edit anywhere, sometimes two (a group) */
                Hist_BeginGroup(&h);
                for (m = 0; m < 1 + (k == 3); m++) {
                    int a = Rng_Next(len + 1), b = a + Rng_Next(4);
                    if (b > len) b = len;
                    Hist_Edit(&h, &d, a, b, L"Q\nR", Rng_Next(4), HIST_OTHER, a, b);
                    len = Doc_Length(&d);
                }
                Hist_EndGroup(&h);
            }
            if (Slice_FromDocChange(&d, &s, g_cn, &ctlFrom, &ctlTo, &docFrom, &docTo)) {
                static wchar_t piece[CTLMAX];
                int pn = Slice_Render(&d, docFrom, docTo, piece, CTLMAX);
                if (pn < 0 || g_cn - (ctlTo - ctlFrom) + pn >= CTLMAX) {
                    Slice_Choose(&d, 0, target, wholeMax, &s);
                    RenderToCtl(&d, &s);
                } else {
                    memmove(g_ctl + ctlFrom + pn, g_ctl + ctlTo,
                            sizeof(wchar_t) * (size_t)(g_cn - ctlTo));
                    for (i = 0; i < pn; i++) g_ctl[ctlFrom + i] = piece[i];
                    g_cn += pn - (ctlTo - ctlFrom);
                }
            } else {
                Slice_Choose(&d, Rng_Next(Doc_Length(&d) + 1), target, wholeMax, &s);
                RenderToCtl(&d, &s);
            }
        } else {
            /* ---- re-slice somewhere (caret near an edge, scrolling) ---- */
            if (Slice_CtlLength(&d, &s) > wholeMax || Rng_Next(2)) {
                Slice_Choose(&d, Rng_Next(Doc_Length(&d) + 1), target, wholeMax, &s);
                RenderToCtl(&d, &s);
            }
        }

        g_checks++;
        if (!CtlInSync(&d, &s)) {
            g_fails++;
            fails++;
            fprintf(stderr, "  (round %d)\n", round);
            Slice_Choose(&d, 0, target, wholeMax, &s);
            RenderToCtl(&d, &s);
        }
        /* keep the document a sensible size for the test */
        if (Doc_Length(&d) > 900) {
            Hist_Edit(&h, &d, 0, 300, NULL, 0, HIST_OTHER, 0, 0);
            Slice_Choose(&d, 0, target, wholeMax, &s);
            RenderToCtl(&d, &s);
        }
    }

    /* The whole history still undoes and redoes cleanly. */
    {
        int a, b;
        while (Hist_Undo(&h, &d, &a, &b) == PW_OK) { /* all */ }
        while (Hist_Redo(&h, &d, &a, &b) == PW_OK) { /* all */ }
    }
    Hist_Free(&h);
    Doc_Free(&d);
}

/* The line-number gutter (0.4.0.24): Slice_RowLabel. */
void suite_slice_rowlabel(void)
{
    PwDoc d;
    PwSlice s;
    int round, i, len, k, pos, want, line;
    wchar_t text[300];
    static const wchar_t alpha[] = L"ab\n";

    /* "ab" "cdef" "" "xyz": control "ab\r\ncdef\r\n\r\nxyz" */
    DocFromString(&d, L"ab\ncdef\n\nxyz");
    s.start = 0;
    s.end = 12;
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 0), 1);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 4), 2);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 6), 0);    /* wrapped inside "cdef" */
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 10), 3);   /* the empty line */
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 12), 4);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 14), 0);   /* wrapped inside "xyz" */
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, -1), 0);   /* EM_LINEINDEX: no row */
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 16), 0);   /* past the control text */

    /* A slice in the middle numbers by the whole document. */
    s.start = 3;
    s.end = 9;                                     /* "cdef\r\n\r\n" */
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 0), 2);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 6), 3);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 8), 0);    /* "xyz" isn't loaded */

    /* A slice that starts mid-line: its first row is a continuation. */
    s.start = 5;
    s.end = 12;                                    /* "ef\r\n\r\nxyz" */
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 0), 0);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 4), 3);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 6), 4);
    Doc_Free(&d);

    /* A trailing newline: the empty last row gets its number. */
    DocFromString(&d, L"ab\n");
    s.start = 0;
    s.end = 3;
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 4), 2);
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 5), 0);    /* past the end: no row */
    Doc_Free(&d);

    /* Empty document: one row, line 1. */
    Doc_Init(&d);
    s.start = s.end = 0;
    CHECK_EQ_INT(Slice_RowLabel(&d, &s, 0), 1);
    Doc_Free(&d);

    /* Random documents and slices against brute force, at every control
     * offset a row can start at (not between CR and LF). */
    Rng_Seed(777UL);
    Doc_Init(&d);
    for (round = 0; round < 2000; round++) {
        len = Rng_Next(120);
        for (i = 0; i < len; i++) text[i] = alpha[Rng_Next(3)];
        Doc_Replace(&d, 0, Doc_Length(&d), text, len);
        s.start = Rng_Next(len + 1);
        s.end = s.start + Rng_Next(len - s.start + 1);
        RenderToCtl(&d, &s);
        for (k = 0; k <= g_cn; k++) {
            if (k > 0 && g_ctl[k - 1] == L'\r') continue;
            /* control offset -> doc position: each CRLF before k is one char */
            pos = s.start;
            for (i = 0; i < k; i++) {
                if (g_ctl[i] == L'\r') continue;
                pos++;
            }
            if (pos >= s.end && s.end < len) want = 0;
            else if (pos == 0 || text[pos - 1] == L'\n') {
                line = 0;
                for (i = 0; i < pos; i++) line += (text[i] == L'\n');
                want = line + 1;
            } else {
                want = 0;
            }
            CHECK_EQ_INT(Slice_RowLabel(&d, &s, k), want);
        }
    }
    Doc_Free(&d);
}
