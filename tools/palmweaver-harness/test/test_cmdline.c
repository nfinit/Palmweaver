/*
 * test_cmdline.c - cmdline.c: the file argument, quoted or bare, among
 * switches; paths from the root; too long.
 */
#include "check.h"
#include "pwutil.h"
#include "cmdline.h"

#define CAP 64

/* The path Cmd_FilePath finds in cmd ("" if none). */
static const wchar_t *Path(const wchar_t *cmd)
{
    static wchar_t out[CAP];

    out[0] = L'?';
    out[1] = 0;
    CHECK_EQ_INT(Cmd_FilePath(cmd, out, CAP), PW_OK);
    return out;
}

void suite_cmdline_path(void)
{
    /* None. */
    CHECK_EQ_WSTR(Path(NULL), L"");
    CHECK_EQ_WSTR(Path(L""), L"");
    CHECK_EQ_WSTR(Path(L" \t "), L"");
    CHECK_EQ_WSTR(Path(L"/quicknote"), L"");
    CHECK_EQ_WSTR(Path(L"-x /y"), L"");
    CHECK_EQ_WSTR(Path(L"\"\""), L"");

    /* Bare and quoted. */
    CHECK_EQ_WSTR(Path(L"\\a.txt"), L"\\a.txt");
    CHECK_EQ_WSTR(Path(L"  \\a.txt  "), L"\\a.txt");
    CHECK_EQ_WSTR(Path(L"\"\\My Documents\\a b.txt\""), L"\\My Documents\\a b.txt");
    CHECK_EQ_WSTR(Path(L"\"\\a b.txt"), L"\\a b.txt");   /* no closing quote */

    /* Bare with spaces (a %1 association): to the end, trailing cut. */
    CHECK_EQ_WSTR(Path(L"\\My Documents\\a b.txt"), L"\\My Documents\\a b.txt");
    CHECK_EQ_WSTR(Path(L"\\My Documents\\a b.txt \t"), L"\\My Documents\\a b.txt");
    CHECK_EQ_WSTR(Path(L"\\a\tb.txt"), L"\\a\tb.txt");
    /* '-' inside a name is part of it; only a word's first char counts. */
    CHECK_EQ_WSTR(Path(L"\\notes - draft.txt"), L"\\notes - draft.txt");
    CHECK_EQ_WSTR(Path(L"\\a -b.txt"), L"\\a -b.txt");

    /* Switches before and after. */
    CHECK_EQ_WSTR(Path(L"/quicknote \\a.txt"), L"\\a.txt");
    CHECK_EQ_WSTR(Path(L"-quicknote \"\\a b.txt\""), L"\\a b.txt");
    CHECK_EQ_WSTR(Path(L"\\a b.txt /quicknote"), L"\\a b.txt");
    CHECK_EQ_WSTR(Path(L"\\a b.txt   /x /y"), L"\\a b.txt");
    CHECK_EQ_WSTR(Path(L"\"\" \\b.txt"), L"\\b.txt");

    /* The first path only. */
    CHECK_EQ_WSTR(Path(L"\"\\a.txt\" \\b.txt"), L"\\a.txt");
    CHECK_EQ_WSTR(Path(L"\"\\a.txt\"\"\\b.txt\""), L"\\a.txt");

    /* No current folder on CE: from the root. */
    CHECK_EQ_WSTR(Path(L"notes.txt"), L"\\notes.txt");
    CHECK_EQ_WSTR(Path(L"\"My Documents\\a.txt\""), L"\\My Documents\\a.txt");
}

void suite_cmdline_limits(void)
{
    wchar_t out[8];

    /* 7 chars + NUL fit in 8; 8 don't, nor 7 that need the root added. */
    CHECK_EQ_INT(Cmd_FilePath(L"\\abcdef", out, 8), PW_OK);
    CHECK_EQ_WSTR(out, L"\\abcdef");
    CHECK_EQ_INT(Cmd_FilePath(L"\\abcdefg", out, 8), PW_ETOOBIG);
    CHECK_EQ_WSTR(out, L"");
    CHECK_EQ_INT(Cmd_FilePath(L"abcdef", out, 8), PW_OK);
    CHECK_EQ_WSTR(out, L"\\abcdef");
    CHECK_EQ_INT(Cmd_FilePath(L"abcdefg", out, 8), PW_ETOOBIG);
    CHECK_EQ_WSTR(out, L"");

    /* Smallest: one char and the NUL. */
    CHECK_EQ_INT(Cmd_FilePath(L"\\", out, 2), PW_OK);
    CHECK_EQ_WSTR(out, L"\\");
    CHECK_EQ_INT(Cmd_FilePath(L"a", out, 2), PW_ETOOBIG);

    /* Refused. */
    CHECK_EQ_INT(Cmd_FilePath(L"\\a", NULL, 8), PW_EINVAL);
    CHECK_EQ_INT(Cmd_FilePath(L"\\a", out, 1), PW_EINVAL);
    CHECK_EQ_INT(Cmd_FilePath(L"\\a", out, 0), PW_EINVAL);
}

void suite_cmdline_switch(void)
{
    CHECK_EQ_INT(Cmd_HasSwitch(L"/quicknote", L"quicknote"), 1);
    CHECK_EQ_INT(Cmd_HasSwitch(L"-quicknote", L"quicknote"), 1);
    CHECK_EQ_INT(Cmd_HasSwitch(L"  /QuickNote  ", L"quicknote"), 1);
    CHECK_EQ_INT(Cmd_HasSwitch(L"/x /quicknote", L"quicknote"), 1);
    CHECK_EQ_INT(Cmd_HasSwitch(L"\\a b.txt /quicknote", L"quicknote"), 1);
    CHECK_EQ_INT(Cmd_HasSwitch(L"\"\\a -quicknote.txt\" /quicknote", L"quicknote"), 1);

    CHECK_EQ_INT(Cmd_HasSwitch(L"", L"quicknote"), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(NULL, L"quicknote"), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(L"/quicknote", NULL), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(L"/quicknote", L""), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(L"/quicknotes", L"quicknote"), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(L"/quick", L"quicknote"), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(L"quicknote", L"quicknote"), 0);   /* a path */
    CHECK_EQ_INT(Cmd_HasSwitch(L"/", L"quicknote"), 0);
    /* Inside a path: not a switch. */
    CHECK_EQ_INT(Cmd_HasSwitch(L"\\a.txt -quicknote", L"quicknote"), 0);
    CHECK_EQ_INT(Cmd_HasSwitch(L"\"\\a /quicknote\"", L"quicknote"), 0);
    /* The file is still found beside it. */
    {
        wchar_t out[32];
        CHECK_EQ_INT(Cmd_FilePath(L"/quicknote \\a.txt", out, 32), PW_OK);
        CHECK_EQ_WSTR(out, L"\\a.txt");
    }
}

