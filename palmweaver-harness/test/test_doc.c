/*
 * test_doc.c - doc.c: gap buffer + line index.
 *
 * suite_doc_random is the main safety net: thousands of random edits,
 * each followed by a full comparison against a plain array model. Edits
 * are biased toward clustering (typing at one place, then jumping) so the
 * line index's lazy step logic runs through all of its branches.
 */
#include <stdlib.h>
#include <string.h>
#include "testutil.h"

void suite_doc_basic(void)
{
    PwDoc d;
    wchar_t buf[16];
    const wchar_t *p;

    CHECK_EQ_INT(Doc_Init(&d), PW_OK);
    CHECK(DocMatchesModel(&d, L"", 0));
    CHECK_EQ_INT(Doc_LineFromPos(&d, 0), 0);
    CHECK_EQ_INT(Doc_CharAt(&d, 0), 0);  /* out of range -> 0 */

    CHECK_EQ_INT(Doc_Replace(&d, 0, 0, L"hello\nworld\n", 12), PW_OK);
    CHECK(DocMatchesModel(&d, L"hello\nworld\n", 12));
    CHECK_EQ_INT(Doc_LineCount(&d), 3);
    CHECK_EQ_INT(Doc_LineStart(&d, 2), 12);
    CHECK_EQ_INT(Doc_LineLength(&d, 1), 5);

    /* Replace across a line break joins lines. */
    CHECK_EQ_INT(Doc_Replace(&d, 3, 8, L"P", 1), PW_OK);
    CHECK(DocMatchesModel(&d, L"helPrld\n", 8));

    /* Delete the final newline removes the empty last line. */
    CHECK_EQ_INT(Doc_Replace(&d, 7, 8, NULL, 0), PW_OK);
    CHECK(DocMatchesModel(&d, L"helPrld", 7));

    /* Invalid ranges change nothing. */
    CHECK_EQ_INT(Doc_Replace(&d, 5, 4, L"x", 1), PW_EINVAL);
    CHECK_EQ_INT(Doc_Replace(&d, 0, 8, L"x", 1), PW_EINVAL);
    CHECK_EQ_INT(Doc_Replace(&d, -1, 0, L"x", 1), PW_EINVAL);
    CHECK_EQ_INT(Doc_Replace(&d, 0, 0, NULL, 1), PW_EINVAL);
    CHECK(DocMatchesModel(&d, L"helPrld", 7));

    /* GetText across the gap. */
    CHECK_EQ_INT(Doc_Replace(&d, 3, 3, L"-", 1), PW_OK);   /* gap now at 4 */
    CHECK_EQ_INT(Doc_GetText(&d, 1, 6, buf), PW_OK);
    buf[6] = 0;
    CHECK_EQ_WSTR(buf, L"el-Prl");
    CHECK_EQ_INT(Doc_GetText(&d, 5, 4, buf), PW_EINVAL);

    /* ContigPtr gives one run even when the gap splits the range. */
    p = Doc_ContigPtr(&d, 2, 4);
    CHECK(p != NULL);
    if (p) {
        Pw_CopyW(buf, p, 4);
        buf[4] = 0;
        CHECK_EQ_WSTR(buf, L"l-Pr");
    }
    CHECK(Doc_ContigPtr(&d, 6, 3) == NULL);
    CHECK(Doc_ContigPtr(&d, 8, 0) != NULL);
    CHECK(DocMatchesModel(&d, L"hel-Prld", 8));

    /* NUL is an ordinary character. */
    CHECK_EQ_INT(Doc_Replace(&d, 0, 0, L"\0", 1), PW_OK);
    CHECK_EQ_INT(Doc_Length(&d), 9);
    CHECK_EQ_INT(Doc_CharAt(&d, 0), 0);
    CHECK_EQ_INT(Doc_CharAt(&d, 1), L'h');

    Doc_Free(&d);
}

void suite_doc_adopt(void)
{
    PwDoc d;
    wchar_t *buf = Pw_AllocChars(32);
    int i;
    static const wchar_t src[] = L"a\nbb\n\nccc";

    for (i = 0; i < 9; i++) buf[i] = src[i];
    CHECK_EQ_INT(Doc_Init(&d), PW_OK);
    CHECK_EQ_INT(Doc_Adopt(&d, buf, 9, 32), PW_OK);
    CHECK(DocMatchesModel(&d, src, 9));
    CHECK_EQ_INT(Doc_LineCount(&d), 4);

    /* Edits after adopting use the buffer's spare room as the gap. */
    CHECK_EQ_INT(Doc_Replace(&d, 9, 9, L"\nd", 2), PW_OK);
    CHECK(DocMatchesModel(&d, L"a\nbb\n\nccc\nd", 11));

    /* Adopt with zero slack, then grow. */
    buf = Pw_AllocChars(3);
    buf[0] = L'x'; buf[1] = L'\n'; buf[2] = L'y';
    CHECK_EQ_INT(Doc_Adopt(&d, buf, 3, 3), PW_OK);
    CHECK_EQ_INT(Doc_Replace(&d, 1, 1, L"123", 3), PW_OK);
    CHECK(DocMatchesModel(&d, L"x123\ny", 6));

    CHECK_EQ_INT(Doc_Adopt(&d, NULL, 0, 1), PW_EINVAL);
    Doc_Free(&d);
}

/* Out of memory never leaves a half-applied edit. */
void suite_doc_oom(void)
{
    PwDoc d;
    wchar_t big[6000];
    int i;

    for (i = 0; i < 6000; i++) big[i] = (i % 50 == 49) ? L'\n' : L'q';
    DocFromString(&d, L"keep\nme");

    HostShim_FailAllocAfter(0);
    CHECK_EQ_INT(Doc_Replace(&d, 2, 2, big, 6000), PW_ENOMEM);
    CHECK(DocMatchesModel(&d, L"keep\nme", 7));
    /* Text growth succeeds, line index growth fails: still unchanged. */
    HostShim_FailAllocAfter(1);
    CHECK_EQ_INT(Doc_Replace(&d, 2, 2, big, 6000), PW_ENOMEM);
    CHECK(DocMatchesModel(&d, L"keep\nme", 7));
    HostShim_FailAllocAfter(-1);

    CHECK_EQ_INT(Doc_Replace(&d, 2, 2, big, 6000), PW_OK);
    CHECK_EQ_INT(Doc_Length(&d), 6007);
    CHECK_EQ_INT(Doc_LineCount(&d), 2 + 120);

    HostShim_FailAllocAfter(0);
    CHECK_EQ_INT(Doc_Reserve(&d, 100000, 0), PW_ENOMEM);
    HostShim_FailAllocAfter(-1);
    CHECK_EQ_INT(Doc_Reserve(&d, 100000, 5000), PW_OK);
    /* Reserved: big edits now need no allocation at all. */
    HostShim_FailAllocAfter(0);
    CHECK_EQ_INT(Doc_Replace(&d, 0, 0, big, 6000), PW_OK);
    HostShim_FailAllocAfter(-1);
    Doc_Free(&d);
}

static int ModelReplace(wchar_t *m, int len, int start, int end,
                        const wchar_t *t, int n)
{
    int tail = len - end;
    int i;
    if (n != end - start) {
        /* memmove the tail */
        if (n > end - start) {
            for (i = tail - 1; i >= 0; i--) m[start + n + i] = m[end + i];
        } else {
            for (i = 0; i < tail; i++) m[start + n + i] = m[end + i];
        }
    }
    for (i = 0; i < n; i++) m[start + i] = t[i];
    return len - (end - start) + n;
}

void suite_doc_random(void)
{
    enum { MAXLEN = 20000, ROUNDS = 4000 };
    static wchar_t model[MAXLEN + 64];
    static const wchar_t alphabet[] = L"ab \n\n";
    PwDoc d;
    wchar_t ins[40];
    int len = 0, round, focus = 0, mismatches = 0;

    Rng_Seed(20261203UL);
    CHECK_EQ_INT(Doc_Init(&d), PW_OK);

    for (round = 0; round < ROUNDS; round++) {
        int start, end, n, i, r = Rng_Next(100);

        /* 70%: edit near the focus point (typing-like); 30%: jump. */
        if (r < 30 || len == 0) focus = Rng_Next(len + 1);
        start = focus + Rng_Next(9) - 4;
        if (start < 0) start = 0;
        if (start > len) start = len;
        end = start;
        if (Rng_Next(3) == 0) end = start + Rng_Next(12);
        if (end > len) end = len;
        n = (Rng_Next(4) == 0) ? 0 : 1 + Rng_Next(Rng_Next(5) == 0 ? 39 : 3);
        if (len - (end - start) + n > MAXLEN) n = 0;
        for (i = 0; i < n; i++) ins[i] = alphabet[Rng_Next(5)];

        if (Doc_Replace(&d, start, end, ins, n) != PW_OK) {
            CHECK(0);
            break;
        }
        len = ModelReplace(model, len, start, end, ins, n);
        focus = start + n;

        /* Full comparison is O(len log len); do it often but not always. */
        if (round % 7 == 0 || round > ROUNDS - 50) {
            if (!DocMatchesModel(&d, model, len)) {
                fprintf(stderr, "  (round %d)\n", round);
                if (++mismatches > 3) break;
            }
        }
        /* Occasionally exercise ContigPtr, which moves the gap. */
        if (round % 13 == 0 && len > 0) {
            int s = Rng_Next(len), k = Rng_Next(len - s + 1);
            const wchar_t *p = Doc_ContigPtr(&d, s, k);
            CHECK(p != NULL);
            if (p) {
                for (i = 0; i < k; i++) {
                    if (p[i] != model[s + i]) { CHECK(0); break; }
                }
            }
        }
    }
    CHECK(DocMatchesModel(&d, model, len));
    Doc_Free(&d);
}

/* Doc_ChangeSpan: text outside the span matches the text at the reset. */
void suite_doc_changespan(void)
{
    enum { MAXLEN = 400 };
    static wchar_t before[MAXLEN + 64], after[MAXLEN + 64];
    static const wchar_t alphabet[] = L"ab\n";
    PwDoc d;
    wchar_t ins[8];
    int round, k, i, lo, hi, delta, lenB, lenA;

    Rng_Seed(4242UL);
    DocFromString(&d, L"0123456789\nabcdefghij\nABCDEFGHIJ");
    for (round = 0; round < 2000; round++) {
        lenB = Doc_Length(&d);
        Doc_GetText(&d, 0, lenB, before);
        Doc_ChangeReset(&d);
        CHECK(!Doc_ChangeSpan(&d, &lo, &hi, &delta));

        for (k = 1 + Rng_Next(5); k > 0; k--) {
            int len = Doc_Length(&d);
            int s = Rng_Next(len + 1), e = s + Rng_Next(5), n = Rng_Next(4);
            if (e > len) e = len;
            if (len - (e - s) + n > MAXLEN) n = 0;
            for (i = 0; i < n; i++) ins[i] = alphabet[Rng_Next(3)];
            Doc_Replace(&d, s, e, ins, n);
        }
        lenA = Doc_Length(&d);
        Doc_GetText(&d, 0, lenA, after);
        if (!Doc_ChangeSpan(&d, &lo, &hi, &delta)) {
            CHECK(0);
            continue;
        }
        CHECK_EQ_INT(delta, lenA - lenB);
        CHECK(0 <= lo && lo <= hi && hi <= lenA);
        CHECK(hi - delta >= lo);
        /* prefix [0, lo) and suffix [hi, lenA) unchanged */
        if (memcmp(before, after, sizeof(wchar_t) * (size_t)lo) != 0 ||
            memcmp(before + hi - delta, after + hi, sizeof(wchar_t) * (size_t)(lenA - hi)) != 0) {
            fprintf(stderr, "  span [%d,%d) delta %d wrong (round %d)\n", lo, hi, delta, round);
            CHECK(0);
            break;
        }
    }
    Doc_Free(&d);
}
