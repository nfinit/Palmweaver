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

    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"cat", 3, L"dog", 3, 0, 9, 11, &count), PW_OK);
    CHECK_EQ_INT(count, 4);
    CHECK_EQ_WSTR(DocText(&d), L"dog dog dog condog");
    CHECK_EQ_INT(h.steps, 1);
    CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"cat Cat CAT concat");
    /* Undo puts back the selection from before, not the first match. */
    CHECK_EQ_INT(s, 9);
    CHECK_EQ_INT(e, 11);

    /* Replacement containing the needle doesn't loop forever. */
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"a", 1, L"aa", 2, PW_FIND_MATCHCASE, 0, 0, &count), PW_OK);
    CHECK_EQ_INT(count, 3);
    CHECK_EQ_WSTR(DocText(&d), L"caat Caat CAT concaat");

    /* Delete all; across lines; no matches. */
    Hist_Undo(&h, &d, &s, &e);
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L" ", 1, NULL, 0, 0, 0, 0, &count), PW_OK);
    CHECK_EQ_WSTR(DocText(&d), L"catCatCATconcat");
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"zzz", 3, L"y", 1, 0, 0, 0, &count), PW_OK);
    CHECK_EQ_INT(count, 0);
    CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"", 0, L"y", 1, 0, 0, 0, &count), PW_EINVAL);

    Hist_Free(&h);
    Doc_Free(&d);
}

/* Compare against brute force on random docs, all flag combinations
 * and gap positions (start, interior, end). */
void suite_search_random(void)
{
    static const wchar_t alpha[] = { 'a', 'A', 'b', 0x00E9, 0x00C9, '\n' };
    PwDoc d;
    wchar_t text[200], needle[6];
    int round, i, len, n, g, from, flags, pos, wrapped, want, wantWrapped, p, j;

    Rng_Seed(99UL);
    Doc_Init(&d);
    for (round = 0; round < 4000; round++) {
        len = Rng_Next(60);
        for (i = 0; i < len; i++) text[i] = alpha[Rng_Next(6)];
        Doc_Replace(&d, 0, Doc_Length(&d), text, len);
        /* Place the gap at start, interior, or end so ScanUp/ScanDown
         * pre-gap, straddle, and post-gap paths are all exercised. */
        if (len > 0) {
            int mode = Rng_Next(8);
            if (mode == 0) {
                /* Gap at 0: insert then delete a dummy at start. */
                Doc_Replace(&d, 0, 0, text, 1);
                Doc_Replace(&d, 0, 1, NULL, 0);
            } else if (mode < 6) {
                /* Gap inside the document: replace one char with itself. */
                g = Rng_Next(len);
                Doc_Replace(&d, g, g + 1, text + g, 1);
            }
            /* mode 6..7: leave gap at end. */
        }
        n = 1 + Rng_Next(5);
        for (i = 0; i < n; i++) needle[i] = alpha[Rng_Next(5)];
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

/*
 * Replace All against a brute-force model, with undo and redo (0.4.0.20),
 * and the 620LX case: thousands of matches must stay undoable within the
 * app's 256 KB budget (0.4.0.19 recorded one entry per match and lost it).
 */
void suite_search_replace_random(void)
{
    static const wchar_t alpha[] = L"aAb\n";
    static const wchar_t ralpha[] = L"xa\nB";
    PwDoc d;
    PwHistory h;
    wchar_t text[200], want[1200], needle[4], repl[5];
    int round, i, j, len, n, m, fold, count, wantCount, wl, ok, s, e;

    Rng_Seed(4242UL);
    Doc_Init(&d);
    Hist_Init(&h, 100, 1L << 20);
    for (round = 0; round < 3000; round++) {
        len = Rng_Next(80);
        for (i = 0; i < len; i++) text[i] = alpha[Rng_Next(4)];
        text[len] = 0;
        Doc_Replace(&d, 0, Doc_Length(&d), text, len);
        Hist_Clear(&h, 1);
        n = 1 + Rng_Next(3);
        for (i = 0; i < n; i++) needle[i] = alpha[Rng_Next(4)];
        m = Rng_Next(5);
        for (i = 0; i < m; i++) repl[i] = ralpha[Rng_Next(4)];
        fold = Rng_Next(2);

        /* brute force, left to right, no overlaps */
        wl = 0;
        wantCount = 0;
        for (i = 0; i < len; ) {
            ok = (i + n <= len);
            for (j = 0; j < n && ok; j++) {
                wchar_t a = text[i + j], b = needle[j];
                if (fold) { a = Pw_FoldCase(a); b = Pw_FoldCase(b); }
                ok = (a == b);
            }
            if (ok) {
                for (j = 0; j < m; j++) want[wl++] = repl[j];
                i += n;
                wantCount++;
            } else {
                want[wl++] = text[i++];
            }
        }
        want[wl] = 0;

        CHECK_EQ_INT(Search_ReplaceAll(&h, &d, needle, n, repl, m,
                                       fold ? 0 : PW_FIND_MATCHCASE, 0, 0, &count), PW_OK);
        CHECK_EQ_INT(count, wantCount);
        CHECK_EQ_WSTR(DocText(&d), want);
        CHECK_EQ_INT(Doc_LineCount(&d), 1 + Pw_CountChar(want, wl, L'\n'));
        if (count > 0) {
            CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_OK);
            CHECK_EQ_WSTR(DocText(&d), text);
            CHECK_EQ_INT(Hist_Redo(&h, &d, &s, &e), PW_OK);
            CHECK_EQ_WSTR(DocText(&d), want);
        } else {
            CHECK(!Hist_CanUndo(&h));
        }
    }
    Hist_Free(&h);
    Doc_Free(&d);

    /* Giant Brains: ~7,200 "the"; here 20,000 matches, 256 KB budget. */
    {
        enum { N = 20000 };
        static wchar_t big[N * 4];
        for (i = 0; i < N; i++) {
            big[4 * i] = (i % 3) ? L't' : L'T';
            big[4 * i + 1] = L'h';
            big[4 * i + 2] = L'e';
            big[4 * i + 3] = (i % 10 == 9) ? L'\n' : L' ';
        }
        Doc_Init(&d);
        Doc_Replace(&d, 0, 0, big, N * 4);
        Hist_Init(&h, 200, 256L * 1024L);
        CHECK_EQ_INT(Search_ReplaceAll(&h, &d, L"the", 3, L"THE", 3, 0, 40000, 40003, &count), PW_OK);
        CHECK_EQ_INT(count, N);
        CHECK(Hist_CanUndo(&h));
        CHECK_EQ_INT(Hist_TakeDropped(&h), 0);
        CHECK(h.bytes < 256L * 1024L);
        CHECK_EQ_INT(Hist_Undo(&h, &d, &s, &e), PW_OK);
        CHECK_EQ_INT(s, 40000);   /* back where the user was */
        CHECK_EQ_INT(Doc_CharAt(&d, 0), L'T');
        CHECK_EQ_INT(Doc_CharAt(&d, 4), L't');
        CHECK_EQ_INT(Doc_Length(&d), N * 4);
        Hist_Free(&h);
        Doc_Free(&d);
    }
}
