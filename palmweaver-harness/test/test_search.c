/*
 * test_search.c - search.c: find in both directions, wrapping, folding,
 * Replace All as one undo step. Includes a brute-force cross-check.
 */
#include "testutil.h"
#include "search.h"

void suite_search_find(void)
{
    PwDoc d;
    int pos, wrapped;

    DocFromString(&d, L"Alpha beta ALPHA gamma alpha\n\x00C9t\x00E9");

    CHECK(Search_Find(&d, L"alpha", 5, 0, 0, &pos, &wrapped));
    CHECK_EQ_INT(pos, 0);
    CHECK(Search_Find(&d, L"alpha", 5, 1, 0, &pos, &wrapped));
    CHECK_EQ_INT(pos, 11);
    CHECK(Search_Find(&d, L"alpha", 5, 1, PW_FIND_MATCHCASE, &pos, &wrapped));
    CHECK_EQ_INT(pos, 23);
    CHECK(!Search_Find(&d, L"alpha", 5, 24, PW_FIND_MATCHCASE, &pos, &wrapped));
    CHECK(Search_Find(&d, L"alpha", 5, 24, PW_FIND_MATCHCASE | PW_FIND_WRAP, &pos, &wrapped));
    CHECK_EQ_INT(pos, 23);
    CHECK_EQ_INT(wrapped, 1);

    /* Backward: last match starting before `from`. */
    CHECK(Search_Find(&d, L"alpha", 5, 23, PW_FIND_BACKWARD, &pos, &wrapped));
    CHECK_EQ_INT(pos, 11);
    CHECK(!Search_Find(&d, L"alpha", 5, 0, PW_FIND_BACKWARD, &pos, &wrapped));
    CHECK(Search_Find(&d, L"alpha", 5, 0, PW_FIND_BACKWARD | PW_FIND_WRAP, &pos, &wrapped));
    CHECK_EQ_INT(pos, 23);
    CHECK_EQ_INT(wrapped, 1);

    /* Non-ASCII folding (0.3 folded ASCII only). */
    CHECK(Search_Find(&d, L"\x00E9T\x00C9", 3, 0, 0, &pos, &wrapped));
    CHECK_EQ_INT(pos, 29);
    CHECK(!Search_Find(&d, L"\x00E9T\x00C9", 3, 0, PW_FIND_MATCHCASE, &pos, &wrapped));

    /* Edges: match at the very end, needle longer than doc, empty needle. */
    CHECK(Search_Find(&d, L"t\x00E9", 2, 0, 0, &pos, &wrapped));
    CHECK_EQ_INT(pos, 30);
    CHECK(!Search_Find(&d, L"x", 0, 0, 0, &pos, &wrapped));
    Doc_Free(&d);
    DocFromString(&d, L"ab");
    CHECK(!Search_Find(&d, L"abc", 3, 0, PW_FIND_WRAP, &pos, &wrapped));
    Doc_Free(&d);
}

void suite_search_replace(void)
{
    PwDoc d;
    PwHistory h;
    int count, s, e;

    DocFromString(&d, L"cat Cat CAT concat");
    Hist_Init(&h, 100, 1L << 20);

    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"cat", 3, L"dog", 3, 0, &count), PW_OK);
    CHECK_EQ_INT(count, 4);
    CHECK_EQ_WSTR(DocText(&d), L"dog dog dog condog");
    CHECK_EQ_INT(h.steps, 1);
    CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"cat Cat CAT concat");

    /* Replacement containing the needle doesn't loop forever. */
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"a", 1, L"aa", 2, PW_FIND_MATCHCASE, &count), PW_OK);
    CHECK_EQ_INT(count, 3);
    CHECK_EQ_WSTR(DocText(&d), L"caat Caat CAT concaat");

    /* Delete all; across lines; no matches. */
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L" ", 1, NULL, 0, 0, &count), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"catCatCATconcat");
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"zzz", 3, L"y", 1, 0, &count), PW_OK);
    CHECK_EQ_INT(count, 0);
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"", 0, L"y", 1, 0, &count), PW_EINVAL);

    Hist_Free(&h);
    Doc_Free(&d);
}

/* Compare against brute force on random docs, all flag combinations. */
void suite_search_random(void)
{
    static const wchar_t alpha[] = L"aAb\n";
    PwDoc d;
    wchar_t text[200], needle[4];
    int round, i, len, n, from, flags, pos, wrapped, want, wantWrapped, p, j;

    Rng_Seed(99UL);
    Doc_Init(&d);
    for (round = 0; round < 3000; round++) {
        len = Rng_Next(60);
        for (i = 0; i < len; i++) text[i] = alpha[Rng_Next(4)];
        Doc_Replace(&d, 0, Doc_Length(&d), text, len);
        n = 1 + Rng_Next(3);
        for (i = 0; i < n; i++) needle[i] = alpha[Rng_Next(3)];
        from = Rng_Next(len + 3) - 1;
        flags = Rng_Next(8);

        /* brute force */
        want = -1;
        wantWrapped = 0;
        {
            int f = from < 0 ? 0 : from, last = len - n;
            int fold = !(flags & PW_FIND_MATCHCASE);
            if (f > last + 1) f = last + 1;
            for (j = 0; j < 2 && want < 0 && last >= 0; j++) {
                int lo, hi, step;
                if (!(flags & PW_FIND_BACKWARD)) {
                    lo = j ? 0 : f; hi = j ? f - 1 : last; step = 1;
                } else {
                    lo = j ? last : f - 1; hi = j ? f : 0; step = -1;
                }
                if (j && !(flags & PW_FIND_WRAP)) break;
                for (p = lo; step > 0 ? p <= hi : p >= hi; p += step) {
                    int k, ok = 1;
                    for (k = 0; k < n && ok; k++) {
                        wchar_t a = text[p + k], b = needle[k];
                        if (fold) { a = Pw_FoldCase(a); b = Pw_FoldCase(b); }
                        ok = (a == b);
                    }
                    if (ok) { want = p; wantWrapped = j; break; }
                }
            }
        }
        if (Search_Find(&d, needle, n, from, flags, &pos, &wrapped)) {
            CHECK_EQ_INT(pos, want);
            CHECK_EQ_INT(wrapped, wantWrapped);
        } else {
            CHECK_EQ_INT(-1, want);
        }
    }
    Doc_Free(&d);
}
