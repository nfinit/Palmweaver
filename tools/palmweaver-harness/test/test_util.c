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

    /* Allocation guards */
    CHECK(Pw_AllocChars(0) == NULL);
    CHECK(Pw_AllocChars(-1) == NULL);
    CHECK(Pw_AllocChars(PW_MAX_CHARS + 1) == NULL);
}
