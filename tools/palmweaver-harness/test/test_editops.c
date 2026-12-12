/*
 * test_editops.c - editops.c: Cut Line range, tab spaces, rule, date and
 * time, reflow range and reflow (directed cases plus random properties).
 */
#include <string.h>
#include "testutil.h"
#include "editops.h"

void suite_editops_basic(void)
{
    PwDoc d;
    int s, e;
    wchar_t t[64];

    /* Cut Line: the whole line and its break; last line to the end. */
    DocFromString(&d, L"one\ntwo\nthree");
    Edit_LineRange(&d, 5, &s, &e);
    CHECK_EQ_INT(s, 4);
    CHECK_EQ_INT(e, 8);
    Edit_LineRange(&d, 0, &s, &e);
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 4);
    Edit_LineRange(&d, 13, &s, &e);   /* caret at the very end */
    CHECK_EQ_INT(s, 8);
    CHECK_EQ_INT(e, 13);
    Edit_LineRange(&d, 3, &s, &e);    /* caret before the line's break */
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 4);
    Doc_Free(&d);
    Doc_Init(&d);
    Edit_LineRange(&d, 0, &s, &e);    /* empty document */
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 0);
    Doc_Free(&d);

    /* Blank: empty, or only spaces, tabs and line breaks. */
    Doc_Init(&d);
    CHECK_EQ_INT(Edit_IsBlank(&d), 1);
    Doc_Free(&d);
    DocFromString(&d, L" \n\t\n\r\n  ");
    CHECK_EQ_INT(Edit_IsBlank(&d), 1);
    Doc_Free(&d);
    DocFromString(&d, L"\n\n.\n");
    CHECK_EQ_INT(Edit_IsBlank(&d), 0);
    Doc_Free(&d);
    DocFromString(&d, L"x");
    CHECK_EQ_INT(Edit_IsBlank(&d), 0);
    Doc_Free(&d);
    DocFromString(&d, L"   \x00A0");   /* no-break space is text */
    CHECK_EQ_INT(Edit_IsBlank(&d), 0);
    Doc_Free(&d);

    /* Tab spaces: to the next stop; tabs in the line count to their stop. */
    DocFromString(&d, L"ab\tc\nxyz");
    CHECK_EQ_INT(Edit_TabSpaces(&d, 0, 4), 4);
    CHECK_EQ_INT(Edit_TabSpaces(&d, 1, 4), 3);
    CHECK_EQ_INT(Edit_TabSpaces(&d, 2, 4), 2);
    CHECK_EQ_INT(Edit_TabSpaces(&d, 3, 4), 4);   /* after the tab: col 4 */
    CHECK_EQ_INT(Edit_TabSpaces(&d, 4, 4), 3);
    CHECK_EQ_INT(Edit_TabSpaces(&d, 8, 4), 1);   /* "xyz|" on line 2 */
    CHECK_EQ_INT(Edit_TabSpaces(&d, 8, 1), 1);
    CHECK_EQ_INT(Edit_TabSpaces(&d, 8, 8), 5);
    CHECK_EQ_INT(Edit_TabSpaces(&d, 8, 0), 1);   /* clamped to 1 */
    CHECK_EQ_INT(Edit_TabSpaces(&d, 8, 99), 5);  /* clamped to 8 */

    /* Column: tabs reach their stop, as the edit control draws them. */
    CHECK_EQ_INT(Edit_Column(&d, 0, 4, 100), 0);
    CHECK_EQ_INT(Edit_Column(&d, 2, 4, 100), 2);   /* "ab|\tc" */
    CHECK_EQ_INT(Edit_Column(&d, 3, 4, 100), 4);   /* after the tab: its stop */
    CHECK_EQ_INT(Edit_Column(&d, 4, 4, 100), 5);   /* "ab\tc|" */
    CHECK_EQ_INT(Edit_Column(&d, 3, 8, 100), 8);
    CHECK_EQ_INT(Edit_Column(&d, 3, 1, 100), 3);   /* width 1: as characters */
    CHECK_EQ_INT(Edit_Column(&d, 3, 0, 100), 3);   /* clamped to 1 */
    CHECK_EQ_INT(Edit_Column(&d, 3, 99, 100), 8);  /* clamped to 8 */
    CHECK_EQ_INT(Edit_Column(&d, 5, 4, 100), 0);   /* start of line 2 */
    CHECK_EQ_INT(Edit_Column(&d, 8, 4, 100), 3);   /* "xyz|": no tab before */
    /* Further than limit from the line start: characters, unread. */
    CHECK_EQ_INT(Edit_Column(&d, 4, 4, 4), 5);     /* exactly limit: counted */
    CHECK_EQ_INT(Edit_Column(&d, 4, 4, 3), 4);     /* past it: 4 characters */
    CHECK_EQ_INT(Edit_Column(&d, 4, 4, 0), 4);
    Doc_Free(&d);
    DocFromString(&d, L"\t\tx\ta");                /* stops 4, 8; x; tab to 12 */
    CHECK_EQ_INT(Edit_Column(&d, 2, 4, 100), 8);
    CHECK_EQ_INT(Edit_Column(&d, 4, 4, 100), 12);
    CHECK_EQ_INT(Edit_Column(&d, 5, 4, 100), 13);
    CHECK_EQ_INT(Edit_Column(&d, 99, 4, 100), 13); /* past the end: the end */
    CHECK_EQ_INT(Edit_Column(&d, -1, 4, 100), 0);
    Doc_Free(&d);
    DocFromString(&d, L"ab\tc\nxyz");              /* back for the rule cases */

    /* Rule: a break first unless at a line start, one always after. */
    CHECK_EQ_INT(Edit_Rule(&d, 0, 3, t, 64), 4);
    CHECK_EQ_WSTR(t, L"---\n");
    CHECK_EQ_INT(Edit_Rule(&d, 5, 3, t, 64), 4);     /* start of line 2 */
    CHECK_EQ_WSTR(t, L"---\n");
    CHECK_EQ_INT(Edit_Rule(&d, 2, 3, t, 64), 5);
    CHECK_EQ_WSTR(t, L"\n---\n");
    CHECK_EQ_INT(Edit_Rule(&d, 2, 3, t, 6), 5);      /* exactly fits */
    CHECK_EQ_INT(Edit_Rule(&d, 2, 3, t, 5), -1);
    CHECK_EQ_INT(Edit_Rule(&d, 0, 0, t, 64), -1);
    Doc_Free(&d);

    /* Date and time. */
    CHECK_EQ_INT(Edit_DateTime(PW_DATE, 2026, 12, 7, 9, 5, t, 64), 10);
    CHECK_EQ_WSTR(t, L"2026-12-07");
    CHECK_EQ_INT(Edit_DateTime(PW_TIME, 2026, 12, 7, 9, 5, t, 64), 5);
    CHECK_EQ_WSTR(t, L"09:05");
    CHECK_EQ_INT(Edit_DateTime(PW_DATETIME, 1999, 1, 31, 23, 59, t, 64), 16);
    CHECK_EQ_WSTR(t, L"1999-01-31 23:59");
    CHECK_EQ_INT(Edit_DateTime(PW_DATETIME, 1999, 1, 31, 23, 59, t, 17), 16);
    CHECK_EQ_INT(Edit_DateTime(PW_DATETIME, 1999, 1, 31, 23, 59, t, 16), -1);
    CHECK_EQ_INT(Edit_DateTime(7, 1999, 1, 31, 23, 59, t, 64), -1);
    CHECK_EQ_INT(Edit_DateTime(PW_DATE, 12345, 0, 100, 0, 0, t, 64), 10);
    CHECK_EQ_WSTR(t, L"9999-00-99");   /* clamped to the digits */
}

void suite_editops_reflow(void)
{
    PwDoc d;
    int s, e;
    wchar_t out[512];

    /* Range: the paragraph around the caret, between blank lines. */
    DocFromString(&d, L"a\nb\n\nc d\ne\n \t\nf");
    CHECK(Edit_ReflowRange(&d, 0, 0, &s, &e));
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 3);
    CHECK(Edit_ReflowRange(&d, 8, 8, &s, &e));
    CHECK_EQ_INT(s, 5);
    CHECK_EQ_INT(e, 10);
    CHECK(Edit_ReflowRange(&d, 2, 2, &s, &e));    /* second line: up too */
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 3);
    CHECK(Edit_ReflowRange(&d, 9, 9, &s, &e));    /* "e": up to "c d" */
    CHECK_EQ_INT(s, 5);
    CHECK_EQ_INT(e, 10);
    CHECK(!Edit_ReflowRange(&d, 4, 4, &s, &e));   /* empty line */
    CHECK(!Edit_ReflowRange(&d, 12, 12, &s, &e)); /* space and tab only */
    CHECK(Edit_ReflowRange(&d, 14, 14, &s, &e));  /* last line */
    CHECK_EQ_INT(s, 14);
    CHECK_EQ_INT(e, 15);
    /* A selection: just its lines, whole (not the whole paragraph);
     * ending at a line start leaves that line out. */
    CHECK(Edit_ReflowRange(&d, 1, 6, &s, &e));
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 8);                           /* end of "c d" */
    CHECK(Edit_ReflowRange(&d, 6, 1, &s, &e));   /* reversed */
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 8);
    CHECK(Edit_ReflowRange(&d, 2, 5, &s, &e));
    CHECK_EQ_INT(s, 2);
    CHECK_EQ_INT(e, 5);
    Doc_Free(&d);

    /* Reflow. */
    CHECK_EQ_INT(Edit_Reflow(L"one two\nthree", 13, 20, out, 512), 13);
    CHECK_EQ_WSTR(out, L"one two three");
    CHECK_EQ_INT(Edit_Reflow(L"  one\t two  \n  three ", 21, 20, out, 512), 13);
    CHECK_EQ_WSTR(out, L"one two three");
    /* wraps at 20: "aaaa bbbb cccc dddd" is 19, + " eeee" would be 24 */
    CHECK_EQ_INT(Edit_Reflow(L"aaaa bbbb cccc dddd eeee", 24, 20, out, 512), 24);
    CHECK_EQ_WSTR(out, L"aaaa bbbb cccc dddd\neeee");
    /* exactly 20 fits */
    CHECK_EQ_INT(Edit_Reflow(L"aaaa bbbb cccc dddde f", 22, 20, out, 512), 22);
    CHECK_EQ_WSTR(out, L"aaaa bbbb cccc dddde\nf");
    /* a long word gets its own line */
    CHECK_EQ_INT(Edit_Reflow(L"a xxxxxxxxxxxxxxxxxxxxxxxxx b", 29, 20, out, 512), 29);
    CHECK_EQ_WSTR(out, L"a\nxxxxxxxxxxxxxxxxxxxxxxxxx\nb");
    /* blank lines stay (emptied), the final break stays */
    CHECK_EQ_INT(Edit_Reflow(L"a\nb\n \t\nc\n", 9, 20, out, 512), 7);
    CHECK_EQ_WSTR(out, L"a b\n\nc\n");
    CHECK_EQ_INT(Edit_Reflow(L"\n\n", 2, 20, out, 512), 2);
    CHECK_EQ_WSTR(out, L"\n\n");
    CHECK_EQ_INT(Edit_Reflow(L"", 0, 20, out, 512), 0);
    CHECK_EQ_WSTR(out, L"");
    CHECK_EQ_INT(Edit_Reflow(L"\n", 1, 20, out, 512), 1);
    CHECK_EQ_WSTR(out, L"\n");
    CHECK_EQ_INT(Edit_Reflow(L"  ", 2, 20, out, 512), 0);
    /* width clamps to 20..200 */
    CHECK_EQ_INT(Edit_Reflow(L"aaaa bbbb cccc dddd eeee", 24, 5, out, 512), 24);
    CHECK_EQ_WSTR(out, L"aaaa bbbb cccc dddd\neeee");
    /* too small a buffer */
    CHECK_EQ_INT(Edit_Reflow(L"one two", 7, 20, out, 7), -1);
    CHECK_EQ_INT(Edit_Reflow(L"one two", 7, 20, out, 8), 7);
    CHECK_EQ_INT(Edit_Reflow(L"a\n", 2, 20, out, 2), -1);
    CHECK_EQ_INT(Edit_Reflow(NULL, 3, 20, out, 8), -1);
}

/* Random text: properties of Edit_Reflow. */
void suite_editops_reflow_random(void)
{
    static const wchar_t alpha[] = L"ab  \t\n\n";
    wchar_t text[400], out[401], again[401];
    int round, i, n, m, m2, width, k, col, wordsIn, wordsOut, blankIn, emptyOut, start, blank;

    Rng_Seed(31337UL);
    for (round = 0; round < 5000; round++) {
        n = Rng_Next(300);
        for (i = 0; i < n; i++) text[i] = alpha[Rng_Next(7)];
        width = 20 + Rng_Next(30);
        m = Edit_Reflow(text, n, width, out, n + 1);
        CHECK(m >= 0 && m <= n);
        if (m < 0) continue;

        /* the same words in the same order */
        wordsIn = wordsOut = 0;
        for (i = 0; i < n; i++) {
            if (text[i] != L' ' && text[i] != L'\t' && text[i] != L'\n' &&
                (i == 0 || text[i - 1] == L' ' || text[i - 1] == L'\t' || text[i - 1] == L'\n')) wordsIn++;
        }
        for (i = 0; i < m; i++) {
            CHECK(out[i] != L'\t');
            if (out[i] != L' ' && out[i] != L'\n' && (i == 0 || out[i - 1] == L' ' || out[i - 1] == L'\n')) wordsOut++;
            if (out[i] == L' ') CHECK(i > 0 && out[i - 1] != L' ' && out[i - 1] != L'\n' &&
                                      i + 1 < m && out[i + 1] != L' ' && out[i + 1] != L'\n');
        }
        CHECK_EQ_INT(wordsOut, wordsIn);
        {
            /* letters only, in order */
            int a = 0, b = 0;
            while (1) {
                while (a < n && (text[a] == L' ' || text[a] == L'\t' || text[a] == L'\n')) a++;
                while (b < m && (out[b] == L' ' || out[b] == L'\n')) b++;
                if (a >= n || b >= m) break;
                if (text[a] != out[b]) break;
                a++;
                b++;
            }
            while (a < n && (text[a] == L' ' || text[a] == L'\t' || text[a] == L'\n')) a++;
            while (b < m && (out[b] == L' ' || out[b] == L'\n')) b++;
            CHECK(a == n && b == m);
        }

        /* lines fit the width unless they are one word */
        col = 0;
        k = 1;   /* words on this line */
        for (i = 0; i <= m; i++) {
            if (i == m || out[i] == L'\n') {
                if (k > 1) CHECK(col <= width);
                col = 0;
                k = 1;
            } else {
                if (out[i] == L' ') k++;
                col++;
            }
        }

        /* Split on '\n' (a final break leaves an empty last piece): every
         * blank input line is an empty output line, and vice versa. */
        blankIn = emptyOut = 0;
        for (start = 0, i = 0; i <= n; i++) {
            if (i == n || text[i] == L'\n') {
                blank = 1;
                for (k = start; k < i; k++) if (text[k] != L' ' && text[k] != L'\t') blank = 0;
                blankIn += blank;
                start = i + 1;
            }
        }
        for (start = 0, i = 0; i <= m; i++) {
            if (i == m || out[i] == L'\n') {
                emptyOut += (i == start);
                start = i + 1;
            }
        }
        CHECK_EQ_INT(emptyOut, blankIn);

        /* a final break stays; reflowing twice changes nothing */
        if (n > 0 && text[n - 1] == L'\n') CHECK(m > 0 && out[m - 1] == L'\n');
        m2 = Edit_Reflow(out, m, width, again, m + 1);
        CHECK_EQ_INT(m2, m);
        if (m2 == m) CHECK(memcmp(out, again, sizeof(wchar_t) * (size_t)m) == 0);
    }
}

/* Where Edit_AutoWrap breaks "text" with the caret at its end (or at
 * caret if >= 0): the text with the run replaced by '|', or "-" for none. */
static const wchar_t *Wrapped(const wchar_t *text, int caret, int width, int tab)
{
    static wchar_t out[128];
    PwDoc d;
    int s, e, i, n = 0, len;

    DocFromString(&d, text);
    len = Doc_Length(&d);
    if (caret < 0) caret = len;
    if (!Edit_AutoWrap(&d, caret, width, tab, &s, &e)) {
        Doc_Free(&d);
        return L"-";
    }
    CHECK(s < e);
    for (i = 0; i < len; i++) {
        if (i == s) out[n++] = L'|';
        if (i >= s && i < e) continue;
        out[n++] = PW_DOC_AT(&d, i);
    }
    out[n] = 0;
    Doc_Free(&d);
    return out;
}

void suite_editops_autowrap(void)
{
    PwDoc d;
    int s = -7, e = -7;

    /* Within width: none (10 columns exactly fit 10). */
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbbb", -1, 10, 4), L"-");
    /* Past it: the last run whose text fits. */
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbb cc", -1, 10, 4), L"aaaa bbbb|cc");
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbbbb c", -1, 10, 4), L"aaaa|bbbbbb c");
    /* A run of blanks goes whole (no trailing spaces left). */
    CHECK_EQ_WSTR(Wrapped(L"aaaa   bbbbbbb", -1, 10, 4), L"aaaa|bbbbbbb");
    /* A blank typed: none (the next word breaks, as Vim). */
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbbbbb ", -1, 10, 4), L"-");
    /* No blank: none. */
    CHECK_EQ_WSTR(Wrapped(L"aaaaaaaaaaaaaa", -1, 10, 4), L"-");
    /* First word longer than width: break after it. */
    CHECK_EQ_WSTR(Wrapped(L"aaaaaaaaaaaa bb", -1, 10, 4), L"aaaaaaaaaaaa|bb");
    /* Indentation is never a break; the run after the word is. */
    CHECK_EQ_WSTR(Wrapped(L"    aaaaaaaa bb", -1, 10, 4), L"    aaaaaaaa|bb");
    CHECK_EQ_WSTR(Wrapped(L"      aaaaaaaa", -1, 10, 4), L"-");
    /* Tabs count to their stops: "a<TAB>" is 4 columns. */
    CHECK_EQ_WSTR(Wrapped(L"a\tbbbbbb c", -1, 10, 4), L"a\tbbbbbb|c");   /* 10 fit */
    CHECK_EQ_WSTR(Wrapped(L"a\tbbbbbbb c", -1, 10, 4), L"a|bbbbbbb c");  /* 11 don't */
    CHECK_EQ_WSTR(Wrapped(L"a\tbbbbb", -1, 10, 4), L"-");     /* 9 columns */
    CHECK_EQ_WSTR(Wrapped(L"a\tbb", -1, 10, 8), L"-");        /* 10 columns */
    CHECK_EQ_WSTR(Wrapped(L"a\tbbb", -1, 10, 8), L"a|bbb");   /* 11 */
    /* Only the caret's line counts, and only up to the caret. */
    CHECK_EQ_WSTR(Wrapped(L"x y z w v u t s r q p\naaaa bbbb cc", -1, 10, 4),
                  L"x y z w v u t s r q p\naaaa bbbb|cc");
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbb ccXX dd", 13, 10, 4), L"aaaa bbbb|ccXX dd");
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbb cc dd", 4, 10, 4), L"-");

    /* Refused. */
    DocFromString(&d, L"aaaa bbbb cc");
    CHECK_EQ_INT(Edit_AutoWrap(&d, 0, 10, 4, &s, &e), 0);
    CHECK_EQ_INT(Edit_AutoWrap(&d, 12, 0, 4, &s, &e), 0);
    CHECK_EQ_INT(Edit_AutoWrap(&d, 13, 10, 4, &s, &e), 0);
    CHECK_EQ_INT(s, -7);   /* untouched */
    Doc_Free(&d);
    DocFromString(&d, L"aaaa bbbb c\n");
    CHECK_EQ_INT(Edit_AutoWrap(&d, 12, 10, 4, &s, &e), 0);   /* a line break typed */
    Doc_Free(&d);
}
