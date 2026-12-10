/*
 * test_util.c - pwutil.c: parsing, formatting, folding, bounded strings.
 */
#include "check.h"
#include "pwutil.h"

void suite_util(void)
{
    int v = 12345;
    wchar_t buf[16];

    /* Pw_ParseInt: the checked parser that replaces 0.3's n*10+c loops. */
    CHECK_EQ_INT(Pw_ParseInt(L"42", 1, 100, &v), PW_OK);
    CHECK_EQ_INT(v, 42);
    CHECK_EQ_INT(Pw_ParseInt(L"  7  ", 1, 100, &v), PW_OK);
    CHECK_EQ_INT(v, 7);
    CHECK_EQ_INT(Pw_ParseInt(L"-5", -10, 10, &v), PW_OK);
    CHECK_EQ_INT(v, -5);
    v = 999;
    CHECK_EQ_INT(Pw_ParseInt(L"", 0, 10, &v), PW_EINVAL);
    CHECK_EQ_INT(Pw_ParseInt(L"   ", 0, 10, &v), PW_EINVAL);
    CHECK_EQ_INT(Pw_ParseInt(L"12a", 0, 100, &v), PW_EINVAL);
    CHECK_EQ_INT(Pw_ParseInt(L"1 2", 0, 100, &v), PW_EINVAL);
    CHECK_EQ_INT(Pw_ParseInt(L"-", 0, 100, &v), PW_EINVAL);
    CHECK_EQ_INT(Pw_ParseInt(L"101", 0, 100, &v), PW_ERANGE);
    CHECK_EQ_INT(Pw_ParseInt(L"99999999999999999999", 0, 0x7FFFFFFF, &v), PW_ERANGE);
    CHECK_EQ_INT(Pw_ParseInt(L"4294967297", 0, 0x7FFFFFFF, &v), PW_ERANGE);   /* 1 with 32 bits */
    CHECK_EQ_INT(Pw_ParseInt(L"42949672970", 0, 0x7FFFFFFF, &v), PW_ERANGE);
    CHECK_EQ_INT(Pw_ParseInt(L"2147483647", 0, 0x7FFFFFFF, &v), PW_OK);
    CHECK_EQ_INT(v, 0x7FFFFFFF);
    CHECK_EQ_INT(Pw_ParseInt(L"2147483648", 0, 0x7FFFFFFF, &v), PW_ERANGE);
    CHECK_EQ_INT(Pw_ParseInt(L"-2147483648", -0x7FFFFFFF - 1, 0, &v), PW_OK);
    CHECK_EQ_INT(v, -0x7FFFFFFF - 1);
    CHECK_EQ_INT(v == -0x7FFFFFFF - 1, 1); /* untouched on failures above */

    /* Pw_FormatInt */
    CHECK_EQ_INT(Pw_FormatInt(0, buf, 16), 1);
    CHECK_EQ_WSTR(buf, L"0");
    CHECK_EQ_INT(Pw_FormatInt(-1234, buf, 16), 5);
    CHECK_EQ_WSTR(buf, L"-1234");
    CHECK_EQ_INT(Pw_FormatInt(-0x7FFFFFFF - 1, buf, 16), 11);
    CHECK_EQ_WSTR(buf, L"-2147483648");
    CHECK_EQ_INT(Pw_FormatInt(12345, buf, 5), 0);  /* needs 6 with NUL */
    CHECK_EQ_WSTR(buf, L"");
    CHECK_EQ_INT(Pw_FormatInt(1234, buf, 5), 4);

    /* Folding */
    CHECK_EQ_INT(Pw_FoldCase(L'A'), L'a');
    CHECK_EQ_INT(Pw_FoldCase(L'z'), L'z');
    CHECK_EQ_INT(Pw_FoldCase(L'['), L'[');
    CHECK_EQ_INT(Pw_FoldCase(0x00C9), 0x00E9);  /* E acute */
    CHECK_EQ_INT(Pw_FoldCase(0x00D7), 0x00D7);  /* multiplication sign */
    CHECK_EQ_INT(Pw_FoldCase(0x0394), 0x03B4);  /* Delta */
    CHECK_EQ_INT(Pw_FoldCase(0x0416), 0x0436);  /* Zhe */
    CHECK_EQ_INT(Pw_FoldCase(0x0401), 0x0451);  /* Yo */
    CHECK_EQ_INT(Pw_FoldCase(0x4E2D), 0x4E2D);

    /* Bounded strings */
    CHECK_EQ_INT(Pw_StrCopy(buf, 4, L"abc"), 1);
    CHECK_EQ_WSTR(buf, L"abc");
    CHECK_EQ_INT(Pw_StrCopy(buf, 4, L"abcd"), 0);
    CHECK_EQ_WSTR(buf, L"abc");
    Pw_StrCopy(buf, 8, L"ab");
    CHECK_EQ_INT(Pw_StrAppend(buf, 8, L"cde"), 1);
    CHECK_EQ_WSTR(buf, L"abcde");
    CHECK_EQ_INT(Pw_StrAppend(buf, 8, L"fghij"), 0);
    CHECK_EQ_WSTR(buf, L"abcdefg");

    /* Pw_CountChar */
    CHECK_EQ_INT(Pw_CountChar(L"a\nb\n\n", 5, L'\n'), 3);
    CHECK_EQ_INT(Pw_CountChar(L"abc", 3, L'\n'), 0);
    CHECK_EQ_INT(Pw_CountChar(L"\n", 0, L'\n'), 0);

    /* Pw_StepInList / Pw_IndexInList: font sizes. */
    {
        static const int sizes[] = { 8, 9, 10, 12, 14, 16, 24 };
        int n = 7;
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 14, 1), 16);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 14, -1), 12);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 8, 1), 9);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 8, -1), 8);     /* smallest */
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 24, 1), 24);    /* largest */
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 24, -1), 16);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 11, 1), 12);    /* not in the list */
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 11, -1), 10);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 3, -1), 3);     /* below it all */
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 3, 1), 8);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 99, 1), 99);    /* above it all */
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 99, -1), 24);
        CHECK_EQ_INT(Pw_StepInList(sizes, n, 14, 0), 14);
        CHECK_EQ_INT(Pw_StepInList(sizes, 0, 14, 1), 14);
        CHECK_EQ_INT(Pw_StepInList(NULL, n, 14, 1), 14);
        CHECK_EQ_INT(Pw_StepInList(sizes, 1, 14, -1), 8);
        CHECK_EQ_INT(Pw_IndexInList(sizes, n, 8), 0);
        CHECK_EQ_INT(Pw_IndexInList(sizes, n, 24), 6);
        CHECK_EQ_INT(Pw_IndexInList(sizes, n, 14), 4);
        CHECK_EQ_INT(Pw_IndexInList(sizes, n, 11), -1);
        CHECK_EQ_INT(Pw_IndexInList(sizes, 6, 24), -1);
        CHECK_EQ_INT(Pw_IndexInList(NULL, n, 8), -1);
    }

    /* Durations */
    {
        wchar_t t[16];
        CHECK_EQ_INT(Pw_FormatMs(0, t, 16), 4);
        CHECK_EQ_WSTR(t, L"0 ms");
        CHECK_EQ_WSTR((Pw_FormatMs(120, t, 16), t), L"120 ms");
        CHECK_EQ_WSTR((Pw_FormatMs(999, t, 16), t), L"999 ms");
        CHECK_EQ_WSTR((Pw_FormatMs(1000, t, 16), t), L"1.0 s");
        CHECK_EQ_WSTR((Pw_FormatMs(1449, t, 16), t), L"1.4 s");
        CHECK_EQ_WSTR((Pw_FormatMs(1450, t, 16), t), L"1.5 s");
        CHECK_EQ_WSTR((Pw_FormatMs(9960, t, 16), t), L"10.0 s");
        CHECK_EQ_WSTR((Pw_FormatMs(123456, t, 16), t), L"123.5 s");
        CHECK_EQ_WSTR((Pw_FormatMs(-5, t, 16), t), L"0 ms");
        CHECK_EQ_INT(Pw_FormatMs(1450, t, 6), 5);          /* "1.5 s" + NUL */
        CHECK_EQ_INT(Pw_FormatMs(1450, t, 5), 0);
        CHECK_EQ_WSTR(t, L"");
        CHECK_EQ_INT(Pw_FormatMs(1, NULL, 16), 0);
    }

    /* Allocation guards */
    CHECK(Pw_AllocChars(0) == NULL);
    CHECK(Pw_AllocChars(-1) == NULL);
    CHECK(Pw_AllocChars(PW_MAX_CHARS + 1) == NULL);
}

/* Pw_FitPath's fits(): at most *(int *)ctx chars. Counts its calls. */
static int g_fitCalls;
static int FitsChars(void *ctx, const wchar_t *s)
{
    int n = 0;
    g_fitCalls++;
    while (s[n]) n++;
    return n <= *(int *)ctx;
}

/* The path fitted to max chars. */
static const wchar_t *Fit(const wchar_t *path, int max)
{
    static wchar_t out[80];
    CHECK(Pw_FitPath(path, FitsChars, &max, out, 80) >= 0);
    return out;
}

void suite_util_fitpath(void)
{
    const wchar_t *p = L"\\My Documents\\Notes\\2026\\todo.txt";   /* 33 */
    wchar_t out[40];
    int max;

    CHECK_EQ_WSTR(Fit(p, 33), p);
    CHECK_EQ_WSTR(Fit(p, 99), p);
    CHECK_EQ_WSTR(Fit(p, 32), L"\\My Documents\\...\\2026\\todo.txt");   /* 31 */
    CHECK_EQ_WSTR(Fit(p, 30), L"\\My Documents\\...\\todo.txt");         /* 26 */
    CHECK_EQ_WSTR(Fit(p, 25), L"...\\todo.txt");
    CHECK_EQ_WSTR(Fit(p, 3), L"...\\todo.txt");   /* nothing fits: the last */

    /* One folder: itself, then ...\name. */
    CHECK_EQ_WSTR(Fit(L"\\My Documents\\a.txt", 99), L"\\My Documents\\a.txt");
    CHECK_EQ_WSTR(Fit(L"\\My Documents\\a.txt", 10), L"...\\a.txt");
    /* None: only itself. */
    CHECK_EQ_WSTR(Fit(L"\\a.txt", 2), L"\\a.txt");
    CHECK_EQ_WSTR(Fit(L"a.txt", 2), L"a.txt");
    /* Without a leading backslash the first folder still stays. */
    CHECK_EQ_WSTR(Fit(L"A\\BBBB\\CCCC\\n.txt", 12), L"A\\...\\n.txt");
    /* Trailing backslash: "name" is empty, still well formed. */
    CHECK_EQ_WSTR(Fit(L"\\A\\B\\", 3), L"...\\");

    /* Each candidate is offered once, in order; stops at the first fit. */
    g_fitCalls = 0;
    Fit(p, 30);
    CHECK_EQ_INT(g_fitCalls, 3);

    /* No callback: the whole path. */
    CHECK_EQ_INT(Pw_FitPath(p, NULL, NULL, out, 40), 33);
    CHECK_EQ_WSTR(out, p);

    /* cap: length + 4 is enough: "\a\b\c\d" (8) tries "\a\...\c\d"
     * (10) first. Exactly 12 here, so the sanitizer sees any overrun. */
    {
        wchar_t small[12];
        max = 7;
        CHECK_EQ_INT(Pw_FitPath(L"\\a\\b\\c\\d", FitsChars, &max, small, 12), 5);
        CHECK_EQ_WSTR(small, L"...\\d");
        CHECK_EQ_INT(Pw_FitPath(L"\\a\\b\\c\\d", FitsChars, &max, small, 11), -1);
        CHECK_EQ_WSTR(small, L"");
    }
    CHECK_EQ_INT(Pw_FitPath(NULL, FitsChars, &max, out, 40), -1);
    CHECK_EQ_INT(Pw_FitPath(p, FitsChars, &max, NULL, 40), -1);
}

void suite_util_firstfit(void)
{
    const wchar_t *parts[4];
    int max;

    parts[0] = L"340 lines, 9001 chars   UTF-8 CRLF";   /* 34 */
    parts[1] = L"340 lines   UTF-8 CRLF";               /* 22 */
    parts[2] = L"UTF-8 CRLF";                           /* 10 */
    parts[3] = L"";

    max = 80;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 0);
    max = 34;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 0);
    max = 33;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 1);
    max = 10;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 2);
    max = 9;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 3);
    max = -1;   /* nothing fits: the last, never asked about */
    g_fitCalls = 0;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 3);
    CHECK_EQ_INT(g_fitCalls, 3);

    /* Stops at the first that fits. */
    max = 80;
    g_fitCalls = 0;
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, FitsChars, &max), 0);
    CHECK_EQ_INT(g_fitCalls, 1);

    /* One candidate: it, unasked. NULL entries are "". */
    max = 0;
    g_fitCalls = 0;
    CHECK_EQ_INT(Pw_FirstFit(parts, 1, FitsChars, &max), 0);
    CHECK_EQ_INT(g_fitCalls, 0);
    parts[0] = NULL;
    CHECK_EQ_INT(Pw_FirstFit(parts, 2, FitsChars, &max), 0);
    CHECK_EQ_INT(Pw_FirstFit(parts, 4, NULL, NULL), 0);   /* no test: the first */

    CHECK_EQ_INT(Pw_FirstFit(parts, 0, FitsChars, &max), -1);
    CHECK_EQ_INT(Pw_FirstFit(NULL, 3, FitsChars, &max), -1);
}
