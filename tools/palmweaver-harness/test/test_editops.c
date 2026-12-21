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

    /* Reflow: plain paragraphs, indentation, width, blank lines. */
    CHECK_EQ_INT(Edit_Reflow(L"one two\nthree", 13, 20, 4, out, 512), 13);
    CHECK_EQ_WSTR(out, L"one two three");
    /* Shared indentation is preserved; body whitespace collapses. */
    CHECK_EQ_INT(Edit_Reflow(L"  one\t two  \n  three ", 21, 20, 4, out, 512), 15);
    CHECK_EQ_WSTR(out, L"  one two three");
    /* wraps at 20: "aaaa bbbb cccc dddd" is 19, + " eeee" would be 24 */
    CHECK_EQ_INT(Edit_Reflow(L"aaaa bbbb cccc dddd eeee", 24, 20, 4, out, 512), 24);
    CHECK_EQ_WSTR(out, L"aaaa bbbb cccc dddd\neeee");
    /* exactly 20 fits */
    CHECK_EQ_INT(Edit_Reflow(L"aaaa bbbb cccc dddde f", 22, 20, 4, out, 512), 22);
    CHECK_EQ_WSTR(out, L"aaaa bbbb cccc dddde\nf");
    /* a long word gets its own line */
    CHECK_EQ_INT(Edit_Reflow(L"a xxxxxxxxxxxxxxxxxxxxxxxxx b", 29, 20, 4, out, 512), 29);
    CHECK_EQ_WSTR(out, L"a\nxxxxxxxxxxxxxxxxxxxxxxxxx\nb");
    /* blank lines stay (emptied), the final break stays */
    CHECK_EQ_INT(Edit_Reflow(L"a\nb\n \t\nc\n", 9, 20, 4, out, 512), 7);
    CHECK_EQ_WSTR(out, L"a b\n\nc\n");
    CHECK_EQ_INT(Edit_Reflow(L"\n\n", 2, 20, 4, out, 512), 2);
    CHECK_EQ_WSTR(out, L"\n\n");
    CHECK_EQ_INT(Edit_Reflow(L"", 0, 20, 4, out, 512), 0);
    CHECK_EQ_WSTR(out, L"");
    CHECK_EQ_INT(Edit_Reflow(L"\n", 1, 20, 4, out, 512), 1);
    CHECK_EQ_WSTR(out, L"\n");
    CHECK_EQ_INT(Edit_Reflow(L"  ", 2, 20, 4, out, 512), 0);
    /* width clamps to 20..200; tabSize affects tab-indented column width */
    CHECK_EQ_INT(Edit_Reflow(L"aaaa bbbb cccc dddd eeee", 24, 5, 4, out, 512), 24);
    CHECK_EQ_WSTR(out, L"aaaa bbbb cccc dddd\neeee");
    /* "\taaaa bbbb cccc": tab=4 -> 18 cols (fits 20); tab=8 -> 22 cols (wraps). */
    CHECK_EQ_INT(Edit_Reflow(L"\taaaa bbbb cccc", 15, 20, 4, out, 512), 15);
    CHECK_EQ_WSTR(out, L"\taaaa bbbb cccc");
    CHECK_EQ_INT(Edit_Reflow(L"\taaaa bbbb cccc", 15, 20, 8, out, 512), 16);
    CHECK_EQ_WSTR(out, L"\taaaa bbbb\n\tcccc");
    /* too small a buffer & sizing pass (out == NULL) */
    CHECK_EQ_INT(Edit_Reflow(L"one two", 7, 20, 4, out, 7), -1);
    CHECK_EQ_INT(Edit_Reflow(L"one two", 7, 20, 4, out, 8), 7);
    CHECK_EQ_INT(Edit_Reflow(L"one two", 7, 20, 4, NULL, 0), 7);
    CHECK_EQ_INT(Edit_Reflow(L"a\n", 2, 20, 4, out, 2), -1);
    CHECK_EQ_INT(Edit_Reflow(NULL, 3, 20, 4, out, 8), -1);

    /* Horizontal rules stay intact and separate surrounding paragraphs. */
    CHECK_EQ_INT(Edit_Reflow(L"TITLE\n-----\nbody one\nbody two", 29, 30, 4, out, 512), 29);
    CHECK_EQ_WSTR(out, L"TITLE\n-----\nbody one body two");
    CHECK_EQ_INT(Edit_Reflow(L"=====\n  ***  \n___", 17, 30, 4, out, 512), 15);
    CHECK_EQ_WSTR(out, L"=====\n  ***\n___");

    /* Bullet and numbered list items never merge into headings or each other. */
    CHECK_EQ_INT(Edit_Reflow(L"NEW FEATURES\n- OUTLINES: alpha\nbeta\n- JOURNALING: gamma\ndelta",
                             61, 40, 4, out, 512), 61);
    CHECK_EQ_WSTR(out, L"NEW FEATURES\n- OUTLINES: alpha beta\n- JOURNALING: gamma delta");
    /* Hanging-indented bullet preserves its continuation indent on wrap. */
    CHECK_EQ_INT(Edit_Reflow(L"- aaaa bbbb\n  cccc dddd eeee ffff", 33, 20, 4, out, 512), 33);
    CHECK_EQ_WSTR(out, L"- aaaa bbbb cccc\n  dddd eeee ffff");
    /* Nested bullets (*, +, 1., 12)) stay separate; bare markers stay standalone. */
    CHECK_EQ_INT(Edit_Reflow(L"  * one\n  * two\n1. first\n2) second", 34, 40, 4, out, 512), 34);
    CHECK_EQ_WSTR(out, L"  * one\n  * two\n1. first\n2) second");
    CHECK_EQ_INT(Edit_Reflow(L"-\nalpha\n*\nbeta", 14, 40, 4, out, 512), 14);
    CHECK_EQ_WSTR(out, L"-\nalpha\n*\nbeta");
    /* Deeper indent under a bullet (e.g. code block) does not merge into it. */
    CHECK_EQ_INT(Edit_Reflow(L"- item\n  cont\n    code", 22, 40, 4, out, 512), 20);
    CHECK_EQ_WSTR(out, L"- item cont\n    code");
    /* Numbered list hanging indent (3 spaces for "1. ") continues and preserves. */
    CHECK_EQ_INT(Edit_Reflow(L"1. aaaa bbbb\n   cccc dddd eeee ffff", 35, 20, 4, out, 512), 35);
    CHECK_EQ_WSTR(out, L"1. aaaa bbbb cccc\n   dddd eeee ffff");

    /* Comment & quote prefixes: //, #, ;, > preserved and never merge with code/prose. */
    CHECK_EQ_INT(Edit_Reflow(L"    // aaaa bbbb cccc dddd eeee", 31, 22, 4, out, 512), 38);
    CHECK_EQ_WSTR(out, L"    // aaaa bbbb cccc\n    // dddd eeee");
    /* Sizing pass handles output longer than input. */
    CHECK_EQ_INT(Edit_Reflow(L"    // aaaa bbbb cccc dddd eeee", 31, 22, 4, NULL, 0), 38);
    CHECK_EQ_INT(Edit_Reflow(L"// comment 1\n// comment 2\nint x = 0;", 36, 40, 4, out, 512), 33);
    CHECK_EQ_WSTR(out, L"// comment 1 comment 2\nint x = 0;");
    /* Prefix-only line acts as paragraph break inside comments. */
    CHECK_EQ_INT(Edit_Reflow(L"// para 1\n//  \n// para 2", 24, 40, 4, out, 512), 22);
    CHECK_EQ_WSTR(out, L"// para 1\n//\n// para 2");
    /* Markdown headings (# vs ## vs plain text) stay separate; #include isn't a comment. */
    CHECK_EQ_INT(Edit_Reflow(L"# Heading\n## Sub\nplain line", 27, 40, 4, out, 512), 27);
    CHECK_EQ_WSTR(out, L"# Heading\n## Sub\nplain line");
    CHECK_EQ_INT(Edit_Reflow(L"#include <windows.h>\n#define X 1", 32, 40, 4, out, 512), 32);
    CHECK_EQ_WSTR(out, L"#include <windows.h> #define X 1");
    /* Scheme ';' and blockquote '>' prefixes. */
    CHECK_EQ_INT(Edit_Reflow(L";; one\n;; two\n> quote a\n> quote b", 33, 40, 4, out, 512), 28);
    CHECK_EQ_WSTR(out, L";; one two\n> quote a quote b");
    /* First-line-indented prose & AutoWrap-broken indented lines rejoin cleanly;
     * flush heading followed by indented code stays separate. */
    CHECK_EQ_INT(Edit_Reflow(L"    Once upon a time\nthat ran for a week.", 41, 60, 4, out, 512), 41);
    CHECK_EQ_WSTR(out, L"    Once upon a time that ran for a week.");
    CHECK_EQ_INT(Edit_Reflow(L"    Once upon a time\nthat ran for a week.", 41, 25, 4, out, 512), 41);
    CHECK_EQ_WSTR(out, L"    Once upon a time that\nran for a week.");
    CHECK_EQ_INT(Edit_Reflow(L"  - Once upon a time\nthat ran for a week.", 41, 60, 4, out, 512), 41);
    CHECK_EQ_WSTR(out, L"  - Once upon a time that ran for a week.");
    CHECK_EQ_INT(Edit_Reflow(L"HEADING\n  indented code", 23, 40, 4, out, 512), 23);
    CHECK_EQ_WSTR(out, L"HEADING\n  indented code");

    /* Wrapping must not create false list items from 4-digit years or mid-line dashes. */
    {
        static const wchar_t yearText[] =
            L"The machine arrived in the spring of 1995. It then went on to run for years.";
        static const wchar_t dashText[] =
            L"They made the screen small - but it lasted for days on two AA cells.";
        wchar_t pass2[512];
        int m1, m2;

        m1 = Edit_Reflow(yearText, 76, 42, 4, out, 512);
        CHECK(m1 > 0);
        m2 = Edit_Reflow(out, m1, 42, 4, pass2, 512);
        CHECK_EQ_INT(m2, m1);
        CHECK_EQ_WSTR(pass2, out);
        /* 4-digit year at line start is still prose, not a numbered list item. */
        CHECK_EQ_INT(Edit_Reflow(L"in spring of\n1995. It then went on.", 35, 60, 4, out, 512), 35);
        CHECK_EQ_WSTR(out, L"in spring of 1995. It then went on.");

        /* Mid-sentence " - " at width 27 ("They made the screen small -" is 28)
         * pulls "small" down so line 2 doesn't start with "- but". */
        m1 = Edit_Reflow(dashText, 68, 27, 4, out, 512);
        CHECK(m1 > 0);
        CHECK_EQ_WSTR(out, L"They made the screen\nsmall - but it lasted for\ndays on two AA cells.");
        m2 = Edit_Reflow(out, m1, 27, 4, pass2, 512);
        CHECK_EQ_INT(m2, m1);
        CHECK_EQ_WSTR(pass2, out);
    }

    /* Edit_ReflowRange with structural boundaries. */
    DocFromString(&d, L"TITLE\n-----\n- first\ncont\n- second\n// c1\n//\n// c2\ncode");
    /* Caret on TITLE: only TITLE (stops before rule). */
    CHECK(Edit_ReflowRange(&d, 2, 2, &s, &e));
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 5);
    /* Caret on rule "-----": nothing to reflow. */
    CHECK(!Edit_ReflowRange(&d, 8, 8, &s, &e));
    /* Caret on "cont" inside bullet 1: grabs "- first\ncont" only. */
    CHECK(Edit_ReflowRange(&d, 21, 21, &s, &e));
    CHECK_EQ_INT(s, 12);
    CHECK_EQ_INT(e, 24);
    /* Caret on "- second": stops before "// c1". */
    CHECK(Edit_ReflowRange(&d, 27, 27, &s, &e));
    CHECK_EQ_INT(s, 25);
    CHECK_EQ_INT(e, 33);
    /* Caret on bare "//": blank separator -> nothing to reflow. */
    CHECK(!Edit_ReflowRange(&d, 41, 41, &s, &e));
    /* Caret on "// c2": stops before "code". */
    CHECK(Edit_ReflowRange(&d, 45, 45, &s, &e));
    CHECK_EQ_INT(s, 43);
    CHECK_EQ_INT(e, 48);
    Doc_Free(&d);

    /* Timestamp & numeric short-date boundaries (Quick Notes / Ctrl+'). */
    {
        static const wchar_t qnote[] =
            L"13:24 Snowflake Iceberg integration\n"
            L"- some text\n"
            L"- more notes\n"
            L"13:56 Snowflake new account setup\n"
            L"- some text\n"
            L"- some notes";
        static const wchar_t proseTime[] =
            L"We met in the hallway at 13:56 to review the setup notes.";
        static const wchar_t proseDate[] =
            L"We shipped the release on 2026-12-21 after testing.";
        wchar_t pass2[512];
        int qlen = lstrlenW(qnote);
        int m1, m2;

        /* Tight timestamped entries with bullets survive full-buffer Reflow. */
        CHECK_EQ_INT(Edit_Reflow(qnote, qlen, 60, 4, out, 512), qlen);
        CHECK_EQ_WSTR(out, qnote);

        /* Wrapped continuation lines still rejoin under a timestamped entry. */
        CHECK_EQ_INT(Edit_Reflow(L"13:24 Snowflake Iceberg\nintegration notes\n- bullet",
                                 50, 60, 4, out, 512), 50);
        CHECK_EQ_WSTR(out, L"13:24 Snowflake Iceberg integration notes\n- bullet");

        /* 12-hour times and ISO / US / EU short dates work as headers and entries. */
        CHECK_EQ_INT(Edit_Reflow(L"2026-12-21\nFirst paragraph\nline two\n12/21/2026 1:56 PM\nSecond note",
                                 66, 60, 4, out, 512), 66);
        CHECK_EQ_WSTR(out, L"2026-12-21\nFirst paragraph line two\n12/21/2026 1:56 PM\nSecond note");
        CHECK_EQ_INT(Edit_Reflow(L"- prev\n1:56 PM Afternoon standup\n21.12.2026 EU date\n21.12.26 Short EU",
                                 69, 60, 4, out, 512), 69);
        CHECK_EQ_WSTR(out, L"- prev\n1:56 PM Afternoon standup\n21.12.2026 EU date\n21.12.26 Short EU");
        /* Bare time / date+time stay standalone. */
        CHECK_EQ_INT(Edit_Reflow(L"2026-12-21 13:56\nBody line\n1:56 PM\nMore body",
                                 44, 60, 4, out, 512), 44);
        CHECK_EQ_WSTR(out, L"2026-12-21 13:56\nBody line\n1:56 PM\nMore body");

        /* Dotted version numbers (2.4.18, 0.4.1.21) are NOT treated as dates. */
        CHECK_EQ_INT(Edit_Reflow(L"kernel\n2.4.18 release\n0.4.1.21 build", 36, 60, 4, out, 512), 36);
        CHECK_EQ_WSTR(out, L"kernel 2.4.18 release 0.4.1.21 build");

        /* Mid-sentence time ("We met in the hallway at 13:56" is 30 -> width 28
         * pulls "at" down) and date stay idempotent across Reflow passes. */
        m1 = Edit_Reflow(proseTime, lstrlenW(proseTime), 28, 4, out, 512);
        CHECK(m1 > 0);
        CHECK_EQ_WSTR(out, L"We met in the hallway\nat 13:56 to review the setup\nnotes.");
        m2 = Edit_Reflow(out, m1, 28, 4, pass2, 512);
        CHECK_EQ_INT(m2, m1);
        CHECK_EQ_WSTR(pass2, out);

        m1 = Edit_Reflow(proseDate, lstrlenW(proseDate), 32, 4, out, 512);
        CHECK(m1 > 0);
        CHECK_EQ_WSTR(out, L"We shipped the release\non 2026-12-21 after testing.");
        m2 = Edit_Reflow(out, m1, 32, 4, pass2, 512);
        CHECK_EQ_INT(m2, m1);
        CHECK_EQ_WSTR(pass2, out);

        /* Edit_ReflowRange on timestamped Quick Notes and bare date headers. */
        DocFromString(&d, qnote);
        /* Caret on "- more notes" stops before "13:56 ...". */
        CHECK(Edit_ReflowRange(&d, 50, 50, &s, &e));
        CHECK_EQ_INT(s, 48);
        CHECK_EQ_INT(e, 60);
        /* Caret on "13:56 Snowflake..." grabs just that entry header. */
        CHECK(Edit_ReflowRange(&d, 65, 65, &s, &e));
        CHECK_EQ_INT(s, 61);
        CHECK_EQ_INT(e, 94);
        Doc_Free(&d);

        DocFromString(&d, L"2026-12-21 13:56\nBody line");
        CHECK(!Edit_ReflowRange(&d, 4, 4, &s, &e));
        CHECK(Edit_ReflowRange(&d, 20, 20, &s, &e));
        CHECK_EQ_INT(s, 17);
        CHECK_EQ_INT(e, 26);
        Doc_Free(&d);
    }

    /* Indented line + flush AutoWrap continuation: Edit_ReflowRange covers both. */
    DocFromString(&d, L"    Once upon a time\nthat ran for a week.\n\n  - Indented bullet\ncontinues flush.");
    CHECK(Edit_ReflowRange(&d, 6, 6, &s, &e));
    CHECK_EQ_INT(s, 0);
    CHECK_EQ_INT(e, 41);
    CHECK(Edit_ReflowRange(&d, 46, 46, &s, &e));
    CHECK_EQ_INT(s, 43);
    CHECK_EQ_INT(e, 79);
    Doc_Free(&d);
}

static int NextAlnumWord(const wchar_t *s, int n, int *pos, int *wStart, int *wLen)
{
    int p = *pos;

    while (p < n) {
        int ws, we, k, hasAlnum = 0;

        while (p < n && (s[p] == L' ' || s[p] == L'\t' || s[p] == L'\n')) p++;
        if (p >= n) break;
        ws = p;
        while (p < n && s[p] != L' ' && s[p] != L'\t' && s[p] != L'\n') {
            wchar_t c = s[p];
            if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                (c >= L'0' && c <= L'9')) hasAlnum = 1;
            p++;
        }
        we = p;
        if (!hasAlnum) continue;
        k = ws;
        while (k < we && (s[k] == L'/' || s[k] == L'#' || s[k] == L';' ||
                          s[k] == L'>' || s[k] == L'%')) k++;
        *pos = p;
        *wStart = k;
        *wLen = we - k;
        return 1;
    }
    *pos = p;
    return 0;
}

/* Random text: properties of Edit_Reflow (including syntax prefixes & tab widths). */
void suite_editops_reflow_random(void)
{
    static const wchar_t alpha[] = L"ab  \t\n\n";
    static const wchar_t rich[] = L"ab  \t\n\n-#/>;*=";
    wchar_t text[400], out[1200], again[1200];
    int round, i, n, m, m2, need, width, tabSize;

    Rng_Seed(31337UL);
    for (round = 0; round < 5000; round++) {
        int useRich = (round >= 2500);
        n = Rng_Next(260);
        for (i = 0; i < n; i++) {
            text[i] = useRich ? rich[Rng_Next(14)] : alpha[Rng_Next(7)];
        }
        width = 20 + Rng_Next(30);
        tabSize = 1 + Rng_Next(8);
        need = Edit_Reflow(text, n, width, tabSize, NULL, 0);
        CHECK(need >= 0 && need < 1199);
        m = Edit_Reflow(text, n, width, tabSize, out, need + 1);
        CHECK_EQ_INT(m, need);
        if (m < 0) continue;

        /* Every non-blank token from plain input survives in exact order; for
         * syntax-heavy input, every word containing a letter/digit survives in
         * order after stripping leading prefix characters. */
        if (!useRich) {
            int a = 0, b = 0;
            while (1) {
                while (a < n && (text[a] == L' ' || text[a] == L'\t' || text[a] == L'\n')) a++;
                while (b < m && (out[b] == L' ' || out[b] == L'\t' || out[b] == L'\n')) b++;
                if (a >= n || b >= m) break;
                if (text[a] != out[b]) break;
                a++;
                b++;
            }
            while (a < n && (text[a] == L' ' || text[a] == L'\t' || text[a] == L'\n')) a++;
            while (b < m && (out[b] == L' ' || out[b] == L'\t' || out[b] == L'\n')) b++;
            CHECK(a == n && b == m);
        } else {
            int pa = 0, pb = 0, wa, la, wb, lb, ga, gb;
            while (1) {
                ga = NextAlnumWord(text, n, &pa, &wa, &la);
                gb = NextAlnumWord(out, m, &pb, &wb, &lb);
                if (!ga || !gb) break;
                CHECK_EQ_INT(lb, la);
                if (lb == la) {
                    CHECK(memcmp(text + wa, out + wb, sizeof(wchar_t) * (size_t)la) == 0);
                }
            }
            CHECK(!ga && !gb);
        }

        /* A final break stays; plain text is strictly 1-pass idempotent, and
         * syntax-heavy text converges to a fixed point within 3 passes. */
        if (n > 0 && text[n - 1] == L'\n') CHECK(m > 0 && out[m - 1] == L'\n');
        if (!useRich) {
            m2 = Edit_Reflow(out, m, width, tabSize, again, 1200);
            CHECK_EQ_INT(m2, m);
            if (m2 == m) CHECK(memcmp(out, again, sizeof(wchar_t) * (size_t)m) == 0);
        } else {
            int pass, curLen = m, stable = 0;
            wchar_t prev[1200];
            memcpy(prev, out, sizeof(wchar_t) * (size_t)m);
            for (pass = 0; pass < 3; pass++) {
                int need2 = Edit_Reflow(prev, curLen, width, tabSize, NULL, 0);
                CHECK(need2 >= 0 && need2 < 1199);
                m2 = Edit_Reflow(prev, curLen, width, tabSize, again, need2 + 1);
                CHECK_EQ_INT(m2, need2);
                if (m2 == curLen &&
                    memcmp(prev, again, sizeof(wchar_t) * (size_t)curLen) == 0) {
                    stable = 1;
                    break;
                }
                curLen = m2;
                memcpy(prev, again, sizeof(wchar_t) * (size_t)curLen);
            }
            CHECK(stable);
        }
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
    /* Avoid breaking right before a marker/prefix word when prior word fits. */
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbb -", -1, 10, 4), L"aaaa|bbbb -");
    CHECK_EQ_WSTR(Wrapped(L"aaaa bb 12.", -1, 10, 4), L"aaaa|bb 12.");
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbb //", -1, 10, 4), L"aaaa|bbb //");
    CHECK_EQ_WSTR(Wrapped(L"aaaa bbbb 1995.", -1, 10, 4), L"aaaa bbbb|1995.");
    CHECK_EQ_WSTR(Wrapped(L"met at 13:56", -1, 10, 4), L"met|at 13:56");
    CHECK_EQ_WSTR(Wrapped(L"on 2026-12-21", -1, 14, 4), L"-");
    CHECK_EQ_WSTR(Wrapped(L"shipped on 2026-12-21", -1, 16, 4), L"shipped|on 2026-12-21");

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
