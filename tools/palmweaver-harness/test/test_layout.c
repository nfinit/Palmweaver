/*
 * test_layout.c - layout.c: wrapping and caret/pixel mapping.
 *
 * Fake font: most chars 10 px, 'W' 20 px, U+0301 (combining) 0 px,
 * surrogate pairs 20 px.
 */
#include "testutil.h"
#include "layout.h"

static int FakeMeasure(void *ctx, wchar_t c)
{
    (void)ctx;
    if (c == L'W') return 20;
    if (c == 0x0301) return 0;
    if (c >= 0xD800 && c <= 0xDBFF) return 20;
    return 10;
}

static PwLayout Lay(int wrap, int tab)
{
    PwLayout lo;
    lo.wrapWidth = wrap;
    lo.tabWidth = tab;
    lo.measure = FakeMeasure;
    lo.ctx = NULL;
    return lo;
}

void suite_layout_wrap(void)
{
    PwLayout lo;
    int rs[16], n;

    lo = Lay(0, 40);
    CHECK_EQ_INT(Layout_WrapLine(&lo, L"no wrapping at all", 18, rs, 16), 1);
    lo = Lay(60, 40);
    CHECK_EQ_INT(Layout_WrapLine(&lo, L"", 0, rs, 16), 1);
    CHECK_EQ_INT(rs[0], 0);

    /* Words: "hello " | "world " | "foo" at 6 chars per row. */
    n = Layout_WrapLine(&lo, L"hello world foo", 15, rs, 16);
    CHECK_EQ_INT(n, 3);
    CHECK_EQ_INT(rs[1], 6);
    CHECK_EQ_INT(rs[2], 12);

    /* A word longer than the row breaks at the last char that fits. */
    lo = Lay(40, 40);
    n = Layout_WrapLine(&lo, L"abcdefghij", 10, rs, 16);
    CHECK_EQ_INT(n, 3);
    CHECK_EQ_INT(rs[1], 4);
    CHECK_EQ_INT(rs[2], 8);

    /* Blanks hang: the run of spaces stays on the first row. */
    n = Layout_WrapLine(&lo, L"aaaa    bbbb", 12, rs, 16);
    CHECK_EQ_INT(n, 2);
    CHECK_EQ_INT(rs[1], 8);

    /* Wide chars, and a row narrower than one char: one unit per row. */
    lo = Lay(30, 40);
    n = Layout_WrapLine(&lo, L"aWa", 3, rs, 16);
    CHECK_EQ_INT(n, 2);
    CHECK_EQ_INT(rs[1], 2);
    lo = Lay(5, 40);
    CHECK_EQ_INT(Layout_WrapLine(&lo, L"abc", 3, rs, 16), 3);

    /* Surrogate pair (20 px) is never split. */
    lo = Lay(30, 40);
    n = Layout_WrapLine(&lo, L"ab\xD834\xDD1E" L"c", 5, rs, 16);
    CHECK_EQ_INT(n, 2);
    CHECK_EQ_INT(rs[1], 2);

    /* Zero-width combining mark stays with its letter. */
    lo = Lay(30, 40);
    n = Layout_WrapLine(&lo, L"abe\x0301z", 5, rs, 16);
    CHECK_EQ_INT(n, 2);
    CHECK_EQ_INT(rs[1], 4);

    /* maxRows smaller than needed: total is still returned. */
    lo = Lay(10, 40);
    CHECK_EQ_INT(Layout_WrapLine(&lo, L"abcdef", 6, rs, 2), 6);
    CHECK_EQ_INT(rs[1], 1);
    CHECK_EQ_INT(Layout_WrapLine(&lo, L"abcdef", 6, NULL, 0), 6);

    CHECK_EQ_INT(Layout_RowOfOffset(rs, 2, 0), 0);
    rs[0] = 0; rs[1] = 6; rs[2] = 12;
    CHECK_EQ_INT(Layout_RowOfOffset(rs, 3, 5), 0);
    CHECK_EQ_INT(Layout_RowOfOffset(rs, 3, 6), 1);
    CHECK_EQ_INT(Layout_RowOfOffset(rs, 3, 15), 2);
}

void suite_layout_caret(void)
{
    PwLayout lo = Lay(0, 40);
    static const wchar_t t[] = L"a\tbW\xD834\xDD1E" L"c";
    int len = 7;

    /* Tabs: 'a' ends at 10, tab jumps to 40. */
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 0), 0);
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 1), 10);
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 2), 40);
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 3), 50);
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 4), 70);
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 6), 90);
    CHECK_EQ_INT(Layout_XOfOffset(&lo, t, len, 0, 7), 100);

    /* Nearest boundary. */
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, -5, 1), 0);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 4, 1), 0);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 5, 1), 1);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 24, 1), 1);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 26, 1), 2);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 79, 1), 4);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 81, 1), 6); /* not 5 */
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, len, 999, 1), 7);
    /* Not the last row: stays before the final unit. */
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, 4, 999, 0), 3);
    CHECK_EQ_INT(Layout_OffsetAtX(&lo, t, len, 0, 6, 999, 0), 4);
}

/* Random lines: check the wrapping invariants on every result. */
void suite_layout_random(void)
{
    static const wchar_t pool[] = L"aW \t\x0301";
    wchar_t text[120];
    int rs[130];
    int round, len, i, n, r, wrap;
    PwLayout lo;

    Rng_Seed(31337UL);
    for (round = 0; round < 3000; round++) {
        len = Rng_Next(100);
        for (i = 0; i < len; i++) {
            if (Rng_Next(15) == 0 && i + 1 < len) {
                text[i++] = 0xD834;
                text[i] = 0xDD1E;
            } else {
                text[i] = pool[Rng_Next(5)];
            }
        }
        wrap = 5 + Rng_Next(120);
        lo = Lay(wrap, 40);
        n = Layout_WrapLine(&lo, text, len, rs, 130);
        CHECK(n >= 1 && n <= 130);
        if (n < 1 || n > 130) continue;

        for (r = 0; r < n; r++) {
            int s = rs[r], e = (r + 1 < n) ? rs[r + 1] : len;
            int x, endInk;

            /* starts increase; rows are never empty (except an empty line) */
            if (r > 0 && !(rs[r] > rs[r - 1])) { CHECK(0); break; }
            /* never split a surrogate pair */
            if (r > 0 && s < len && text[s] >= 0xDC00 && text[s] <= 0xDFFF &&
                text[s - 1] >= 0xD800 && text[s - 1] <= 0xDBFF) { CHECK(0); break; }
            /* the row's ink (without trailing blanks) fits, unless the
             * row holds a single unit */
            endInk = e;
            while (endInk > s && (text[endInk - 1] == L' ' || text[endInk - 1] == L'\t')) endInk--;
            x = Layout_XOfOffset(&lo, text, len, s, endInk);
            if (x > wrap) {
                int units = (endInk - s == 2 && text[s] >= 0xD800 && text[s] <= 0xDBFF) ? 1 : endInk - s;
                /* a lone unit plus zero-width marks is still "one unit" */
                int k, visible = 0;
                for (k = s; k < endInk; k++) {
                    if (text[k] != 0x0301 && !(text[k] >= 0xDC00 && text[k] <= 0xDFFF)) visible++;
                }
                if (!(units == 1 || visible <= 1)) {
                    fprintf(stderr, "  row %d [%d,%d) width %d > %d\n", r, s, endInk, x, wrap);
                    CHECK(0);
                    break;
                }
            }
            /* caret mapping round trip on this row */
            for (i = s; i < e; i++) {
                int px = Layout_XOfOffset(&lo, text, len, s, i);
                int back = Layout_OffsetAtX(&lo, text, len, s, e, px, r == n - 1);
                if (text[i] >= 0xDC00 && text[i] <= 0xDFFF) continue;   /* inside pair */
                if (i > s && px == Layout_XOfOffset(&lo, text, len, s, i - 1)) continue; /* zero width */
                /* Landing after zero-width marks that follow i is fine:
                 * the caret never sits between a letter and its accent. */
                if (back > i) {
                    int k = i;
                    while (k < back && text[k] == 0x0301) k++;
                    if (k == back) continue;
                }
                if (back != i && !(r < n - 1 && i == e - 1)) {
                    fprintf(stderr, "  caret %d -> x %d -> %d\n", i, px, back);
                    CHECK(0);
                    break;
                }
            }
        }
    }
}
