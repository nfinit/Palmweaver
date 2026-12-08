/*
 * test_recent.c - recent.c: adding, moving up, dropping the last, removing,
 * compacting what the registry gave back, and menu labels.
 */
#include "check.h"
#include "pwutil.h"
#include "recent.h"

#define N   PW_RECENT_MAX
#define CAP 16   /* small, to test "too long" */

static wchar_t g_slot[N][CAP];
static wchar_t *g_items[N];

static void Clear(void)
{
    int i;
    for (i = 0; i < N; i++) {
        g_items[i] = g_slot[i];
        g_slot[i][0] = 0;
    }
}

static void Set(int i, const wchar_t *s)
{
    Pw_StrCopy(g_slot[i], CAP, s);
}

/* The list as "a|b|c", for one-line checks. */
static const wchar_t *Joined(void)
{
    static wchar_t buf[N * (CAP + 1)];
    int i;

    buf[0] = 0;
    for (i = 0; i < N; i++) {
        if (i) Pw_StrAppend(buf, N * (CAP + 1), L"|");
        Pw_StrAppend(buf, N * (CAP + 1), g_slot[i]);
    }
    return buf;
}

void suite_recent_list(void)
{
    Clear();
    CHECK_EQ_INT(Recent_Count(g_items, N), 0);
    CHECK_EQ_INT(Recent_Find(g_items, N, L"\\a"), -1);

    /* Adding fills from the top. */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\a"), 1);
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\b"), 1);
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\c"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\c|\\b|\\a||");
    CHECK_EQ_INT(Recent_Count(g_items, N), 3);

    /* Already first, same spelling: no change. */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\c"), 0);
    CHECK_EQ_WSTR(Joined(), L"\\c|\\b|\\a||");
    /* Already first, other case: takes the new spelling. */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\C"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\C|\\b|\\a||");

    /* An older one moves to the top; nothing is lost or repeated. */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\A"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\A|\\C|\\b||");
    CHECK_EQ_INT(Recent_Find(g_items, N, L"\\B"), 2);
    CHECK_EQ_INT(Recent_Find(g_items, N, L"\\c"), 1);

    /* Non-ASCII folds too (0.3's lstrcmpiW didn't on CE). */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\\x00C9t\x00E9"), 1);
    CHECK_EQ_INT(Recent_Find(g_items, N, L"\\\x00E9T\x00C9"), 0);

    /* Full: the last one drops. */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\d"), 1);
    CHECK_EQ_INT(Recent_Count(g_items, N), 5);
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\e"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\e|\\d|\\\x00C9t\x00E9|\\A|\\C");
    /* Full, and the last one is re-added: moves up, none dropped. */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\c"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\c|\\e|\\d|\\\x00C9t\x00E9|\\A");

    /* Refused: empty, NULL, too long (15 chars fit in 16; 16 don't). */
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L""), 0);
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, NULL), 0);
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\0123456789abcdef"), 0);
    CHECK_EQ_WSTR(Joined(), L"\\c|\\e|\\d|\\\x00C9t\x00E9|\\A");
    CHECK_EQ_INT(Recent_Add(g_items, N, CAP, L"\\0123456789abcd"), 1);
    CHECK_EQ_WSTR(g_slot[0], L"\\0123456789abcd");
    CHECK_EQ_INT(Recent_Add(g_items, 0, CAP, L"\\x"), 0);

    /* Remove: middle, first, last, missing, case. */
    Clear();
    Recent_Add(g_items, N, CAP, L"\\a");
    Recent_Add(g_items, N, CAP, L"\\b");
    Recent_Add(g_items, N, CAP, L"\\c");
    Recent_Add(g_items, N, CAP, L"\\d");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\C"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\d|\\b|\\a||");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\d"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\b|\\a|||");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\a"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\b||||");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\zz"), 0);
    CHECK_EQ_INT(Recent_Remove(g_items, N, L""), 0);
    CHECK_EQ_INT(Recent_Remove(g_items, N, NULL), 0);
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\b"), 1);
    CHECK_EQ_WSTR(Joined(), L"||||");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\b"), 0);

    /* Remove from a full list: the last slot empties. */
    Clear();
    Set(0, L"\\1"); Set(1, L"\\2"); Set(2, L"\\3"); Set(3, L"\\4"); Set(4, L"\\5");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\2"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\1|\\3|\\4|\\5|");
    CHECK_EQ_INT(Recent_Remove(g_items, N, L"\\5"), 1);
    CHECK_EQ_WSTR(Joined(), L"\\1|\\3|\\4||");

    /* Entries after a gap aren't in the list until compacted. */
    Clear();
    Set(0, L"\\a"); Set(2, L"\\c");
    CHECK_EQ_INT(Recent_Count(g_items, N), 1);
    CHECK_EQ_INT(Recent_Find(g_items, N, L"\\c"), -1);
}

void suite_recent_compact(void)
{
    Clear();
    CHECK_EQ_INT(Recent_Compact(g_items, N, CAP), 0);
    CHECK_EQ_WSTR(Joined(), L"||||");

    Set(0, L"\\a"); Set(1, L"\\b");
    CHECK_EQ_INT(Recent_Compact(g_items, N, CAP), 0);
    CHECK_EQ_WSTR(Joined(), L"\\a|\\b|||");

    /* Gaps close, order kept. */
    Clear();
    Set(1, L"\\a"); Set(3, L"\\b"); Set(4, L"\\c");
    CHECK_EQ_INT(Recent_Compact(g_items, N, CAP), 1);
    CHECK_EQ_WSTR(Joined(), L"\\a|\\b|\\c||");

    /* Repeats (any case) go; the first copy stays. */
    Clear();
    Set(0, L"\\a"); Set(1, L"\\A"); Set(2, L"\\b"); Set(3, L"\\a"); Set(4, L"\\B");
    CHECK_EQ_INT(Recent_Compact(g_items, N, CAP), 1);
    CHECK_EQ_WSTR(Joined(), L"\\a|\\b|||");

    /* Both at once. */
    Clear();
    Set(2, L"\\x"); Set(3, L"\\X"); Set(4, L"\\y");
    CHECK_EQ_INT(Recent_Compact(g_items, N, CAP), 1);
    CHECK_EQ_WSTR(Joined(), L"\\x|\\y|||");
}

void suite_recent_label(void)
{
    wchar_t t[PW_RECENT_LABEL_CAP];

    CHECK_EQ_INT(Recent_Label(L"\\My Documents\\notes.txt", 1, 0, t, PW_RECENT_LABEL_CAP), 12);
    CHECK_EQ_WSTR(t, L"&1 notes.txt");
    CHECK_EQ_INT(Recent_Label(L"notes.txt", 5, 0, t, PW_RECENT_LABEL_CAP), 12);
    CHECK_EQ_WSTR(t, L"&5 notes.txt");
    CHECK_EQ_INT(Recent_Label(L"\\a\\", 9, 0, t, PW_RECENT_LABEL_CAP), 6);
    CHECK_EQ_WSTR(t, L"&9 \\a\\");   /* no name: the whole path */

    /* & shows as &: doubled. */
    Recent_Label(L"\\R&D\\Q&A.txt", 2, 0, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&2 Q&&A.txt");

    /* 32 chars fit; 33 are cut to 32 + "..." */
    Recent_Label(L"\\0123456789abcdef0123456789ABCDEF", 3, 0, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&3 0123456789abcdef0123456789ABCDEF");
    Recent_Label(L"\\0123456789abcdef0123456789ABCDEFg", 3, 0, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&3 0123456789abcdef0123456789ABCDEF...");

    /* Worst case: 32 ampersands and a cut, in exactly the documented cap. */
    CHECK_EQ_INT(Recent_Label(L"&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&&", 4, 0, t, 3 + 64 + 3 + 1), 70);
    CHECK_EQ_INT(t[69], L'.');
    CHECK_EQ_INT(t[70], 0);

    /* Refused. */
    CHECK_EQ_INT(Recent_Label(L"a", 0, 0, t, PW_RECENT_LABEL_CAP), -1);
    CHECK_EQ_INT(Recent_Label(L"a", 10, 0, t, PW_RECENT_LABEL_CAP), -1);
    CHECK_EQ_INT(Recent_Label(NULL, 1, 0, t, PW_RECENT_LABEL_CAP), -1);
    CHECK_EQ_INT(Recent_Label(L"a", 1, 0, t, 3 + 64 + 3), -1);
}

/* Full paths (Options > Display > Show full file paths). */
void suite_recent_label_full(void)
{
    wchar_t t[PW_RECENT_LABEL_CAP], longp[320];
    int i;

    CHECK_EQ_INT(Recent_Label(L"\\My Documents\\notes.txt", 1, 1, t, PW_RECENT_LABEL_CAP), 26);
    CHECK_EQ_WSTR(t, L"&1 \\My Documents\\notes.txt");
    CHECK_EQ_INT(Recent_Label(L"notes.txt", 2, 1, t, PW_RECENT_LABEL_CAP), 12);
    CHECK_EQ_WSTR(t, L"&2 notes.txt");

    /* & shows as &, in the folders too. */
    Recent_Label(L"\\R&D\\Q&A.txt", 3, 1, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&3 \\R&&D\\Q&&A.txt");

    /* Over 60 chars: folders after the first give way (Pw_FitPath). */
    Recent_Label(L"\\Storage Card\\My Documents\\Projects\\Palmweaver\\Drafts\\chapter-one.txt",
                 4, 1, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&4 \\Storage Card\\...\\Projects\\Palmweaver\\Drafts\\chapter-one.txt");
    Recent_Label(L"\\Storage Card\\My Documents\\Projects\\Palmweaver\\Drafts\\chapter-one-a.txt",
                 4, 1, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&4 \\Storage Card\\...\\Palmweaver\\Drafts\\chapter-one-a.txt");

    /* A name too long even alone: "...\" + name, cut at 60 + "...". */
    Recent_Label(L"\\docs\\0123456789012345678901234567890123456789012345678901234567890123.txt",
                 5, 1, t, PW_RECENT_LABEL_CAP);
    CHECK_EQ_WSTR(t, L"&5 ...\\01234567890123456789012345678901234567890123456789012345...");
    CHECK_EQ_INT(lstrlenW(t), 3 + 60 + 3);

    /* Longer than any real path: cut like a name, not refused. */
    for (i = 0; i < 300; i++) longp[i] = (wchar_t)(i % 10 == 0 ? L'\\' : L'x');
    longp[300] = 0;
    CHECK_EQ_INT(Recent_Label(longp, 6, 1, t, PW_RECENT_LABEL_CAP), 3 + 60 + 3);

    /* The documented cap: 3 + 2 * 60 + 3 + 1; one less is refused. */
    CHECK_EQ_INT(Recent_Label(L"\\a.txt", 7, 1, t, 3 + 120 + 3 + 1), 9);
    CHECK_EQ_INT(Recent_Label(L"\\a.txt", 7, 1, t, 3 + 120 + 3), -1);
    CHECK_EQ_INT(PW_RECENT_LABEL_CAP >= 3 + 120 + 3 + 1, 1);
}
