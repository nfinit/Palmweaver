/*
 * test_bench.c - Host tests for src/bench/benchcore.c (corpus generator,
 * integer rate math, log/CSV UTF-8 output, and end-to-end Bench_RunCore).
 */
#include "check.h"
#include "bench/benchcore.h"

typedef struct FakeClock {
    unsigned long ms;
    int progressCount;
} FakeClock;

static unsigned long NextTick(void *ctx)
{
    FakeClock *fc = (FakeClock *)ctx;
    fc->ms += 50UL;   /* finishes adaptive loops in 3-4 iterations */
    return fc->ms;
}

static void CountProgress(void *ctx, const wchar_t *stage)
{
    FakeClock *fc = (FakeClock *)ctx;
    (void)stage;
    fc->progressCount++;
}

typedef struct ByteBuf {
    unsigned char *data;
    int len;
    int cap;
} ByteBuf;

static int ByteBufWrite(void *ctx, const void *buf, int n)
{
    ByteBuf *b = (ByteBuf *)ctx;
    int i, ncap;
    unsigned char *nb;
    const unsigned char *src = (const unsigned char *)buf;

    if (b->len + n > b->cap) {
        ncap = b->cap ? b->cap * 2 : 4096;
        while (ncap < b->len + n) ncap *= 2;
        nb = (unsigned char *)Pw_AllocBytes(ncap);
        if (!nb) return PW_ENOMEM;
        for (i = 0; i < b->len; i++) nb[i] = b->data[i];
        Pw_Free(b->data);
        b->data = nb;
        b->cap = ncap;
    }
    for (i = 0; i < n; i++) b->data[b->len++] = src[i];
    return PW_OK;
}

static int ContainsAscii(const unsigned char *buf, int len, const char *needle)
{
    int i, j, nlen = 0;

    while (needle[nlen]) nlen++;
    for (i = 0; i + nlen <= len; i++) {
        for (j = 0; j < nlen; j++) {
            if (buf[i + j] != (unsigned char)needle[j]) break;
        }
        if (j == nlen) return 1;
    }
    return 0;
}

void suite_bench_core(void)
{
    wchar_t *a, *b;
    int la = 0, ca = 0, lb = 0, cb = 0;
    int i, hasTab = 0, hasNonAscii = 0, maxLine = 0, curLine = 0;
    wchar_t num[24];
    PwBenchLog log;
    FakeClock fc;
    ByteBuf out;

    /* Corpus determinism and composition. */
    a = Bench_MakeCorpus(8192, &la, &ca);
    b = Bench_MakeCorpus(8192, &lb, &cb);
    CHECK(a != NULL && b != NULL);
    CHECK_EQ_INT(la, lb);
    CHECK(la > 7500 && la <= 8192);
    CHECK(ca >= la + 4096);
    CHECK(Bench_HashText(a, la) == Bench_HashText(b, lb));
    for (i = 0; i < la; i++) {
        if (a[i] == L'\t') hasTab = 1;
        if ((unsigned short)a[i] > 0x7F) hasNonAscii = 1;
        if (a[i] == L'\n') {
            if (curLine > maxLine) maxLine = curLine;
            curLine = 0;
        } else {
            curLine++;
        }
    }
    CHECK(hasTab);
    CHECK(hasNonAscii);
    CHECK(maxLine >= 160);
    Pw_Free(a);
    Pw_Free(b);

    /* Formatting and overflow-safe rate helpers. */
    CHECK_EQ_INT(Bench_FormatULong(0UL, num, 24), 1);
    CHECK_EQ_WSTR(num, L"0");
    CHECK_EQ_INT(Bench_FormatULong(123456789UL, num, 24), 9);
    CHECK_EQ_WSTR(num, L"123456789");
    CHECK_EQ_INT((int)Bench_RatePerSec(500UL, 0UL), 0);
    CHECK_EQ_INT((int)Bench_RatePerSec(500UL, 250UL), 2000);
    CHECK_EQ_INT((int)Bench_KBPerSec(1024UL * 100UL, 500UL), 200);
    CHECK_EQ_INT((int)Bench_UsPerOp(100UL, 200UL), 500);

    /* End-to-end portable core benchmark run. */
    CHECK_EQ_INT(BenchLog_Init(&log), PW_OK);
    fc.ms = 1000UL;
    fc.progressCount = 0;
    CHECK_EQ_INT(Bench_RunCore(&log, BENCH_PROF_QUICK, NextTick, CountProgress, &fc), PW_OK);
    CHECK(fc.progressCount >= 9);
    CHECK_EQ_INT(log.failed, 0);
    CHECK_EQ_INT(log.oom, 0);
    CHECK(log.passed >= 16);

    /* CSV quoting check + summary + UTF-8 export. */
    CHECK_EQ_INT(BenchLog_Record(&log, L"Test", L"Quote,Test", L"\"m\"",
                                 12UL, 34UL, 56UL, L"ops/s", BENCH_PASS, L"a, b"),
                 PW_OK);
    CHECK_EQ_INT(BenchLog_AppendSummary(&log, 1234UL), PW_OK);

    out.data = NULL;
    out.len = 0;
    out.cap = 0;
    CHECK_EQ_INT(BenchLog_WriteUtf8(&log, ByteBufWrite, &out), PW_OK);
    CHECK(out.len > 200);
    CHECK(ContainsAscii(out.data, out.len, "ANSI CRLF"));
    CHECK(ContainsAscii(out.data, out.len, "--- CSV ---"));
    CHECK(ContainsAscii(out.data, out.len, "\"Quote,Test\""));
    CHECK(ContainsAscii(out.data, out.len, "\"\"\"m\"\"\""));
    CHECK(ContainsAscii(out.data, out.len, "*** ALL CHECKS PASSED ***"));

    Pw_Free(out.data);
    BenchLog_Free(&log);

    /* Pure-integer geometric mean accuracy check. */
    {
        unsigned long g1[2] = { 100UL, 100UL };
        unsigned long g2[2] = { 50UL, 200UL };
        unsigned long g3[2] = { 25UL, 400UL };
        unsigned long g4[3] = { 100UL, 200UL, 400UL };
        unsigned long g5[2] = { 400UL, 1600UL };
        CHECK_EQ_INT((int)Bench_GeoMean(g1, 2), 100);
        CHECK_EQ_INT((int)Bench_GeoMean(g2, 2), 100);
        CHECK_EQ_INT((int)Bench_GeoMean(g3, 2), 100);
        CHECK(Bench_GeoMean(g4, 3) >= 199UL && Bench_GeoMean(g4, 3) <= 201UL);
        CHECK(Bench_GeoMean(g5, 2) >= 796UL && Bench_GeoMean(g5, 2) <= 804UL);
    }

    /* Full 5-pillar scorecard at exact HP 620LX reference baseline (= 100). */
    {
        PwBenchLog sl;
        PwBenchScore sc;
        wchar_t brief[1024];

        CHECK_EQ_INT(BenchLog_Init(&sl), PW_OK);
        BenchLog_Record(&sl, L"Core",    L"Pw_CopyW (64 KB)",    L"",                  150, 15,  6000,  L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Core",    L"Doc_Adopt + LineIdx", L"",                  150, 1,   3400,  L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Core",    L"Doc_LineFromPos",     L"",                  160, 10,  60000, L"ops/s", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"TextIO",  L"Text_Save (mem)",     L"UTF-8 CRLF",        608, 1,   430,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"TextIO",  L"Text_Load (mem)",     L"UTF-8 CRLF",        510, 1,   515,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"TextIO",  L"Text_Save (mem)",     L"ANSI CRLF",         650, 1,   400,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"TextIO",  L"Text_Load (mem)",     L"ANSI CRLF",         960, 1,   270,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Search",  L"Search_Find (miss)",  L"exact",             168, 2,   6050,  L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Search",  L"Search_Find (miss)",  L"folded",            163, 1,   3150,  L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Layout",  L"Layout_WrapLine",     L"600px/7px",         680, 1,   5200,  L"ln/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Storage", L"File_SaveSafe",       L"ObjStore UTF-8",    2539, 1,  103,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Storage", L"File_Load",           L"ObjStore UTF-8",    1300, 1,  200,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Storage", L"QuickNote burst",     L"ObjStore",          825, 15,  55,    L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Storage", L"File_SaveSafe",       L"Card UTF-8",        3356, 1,  78,    L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Storage", L"File_Load",           L"Card UTF-8",        1713, 1,  152,   L"KB/s",  BENCH_PASS, L"");
        BenchLog_Record(&sl, L"Storage", L"QuickNote burst",     L"Card",              1344, 8,  168,   L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"GDI",     L"FillRect full",       L"solid brush",       220, 10,  45,    L"fps",   BENCH_PASS, L"");
        BenchLog_Record(&sl, L"GDI",     L"Stripe 2px per-row",  L"solid",             201, 30,  149,   L"ops/s", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"GDI",     L"ExtTextOutW direct",  L"Inverse",           300, 2,   6,     L"fps",   BENCH_PASS, L"");
        BenchLog_Record(&sl, L"GDI",     L"BitBlt 1-row scroll", L"screen",            218, 4,   18,    L"fps",   BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Type 15 chars",       L"Plain+Gut+Guide",   930, 15,  62,    L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Type 15 chars",       L"Inverse+Gut+Guide", 930, 15,  62,    L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Wrap para + BS (20)", L"Inverse+Gut+Guide", 1360, 20, 68,    L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Scroll burst (14)",   L"Plain+Gut+Guide",   1764, 14, 126,   L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Scroll burst (14)",   L"Inverse+Gut+Guide", 1764, 14, 126,   L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Full repaint x5",     L"Inverse+Gut+Guide", 1010, 5,  202,   L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Scroll burst (14)",   L"Tahoma+Gut+Guide",  1960, 14, 140,   L"ms/op", BENCH_PASS, L"");
        BenchLog_Record(&sl, L"View",    L"Full repaint x5",     L"Tahoma+Gut+Guide",  1165, 5,  233,   L"ms/op", BENCH_PASS, L"");

        BenchLog_ComputeScore(&sl, &sc);
        CHECK_EQ_INT(sc.cpuN, 10);
        CHECK_EQ_INT(sc.objN, 3);
        CHECK_EQ_INT(sc.cardN, 3);
        CHECK_EQ_INT(sc.gdiN, 4);
        CHECK_EQ_INT(sc.editorN, 8);
        CHECK_EQ_INT(sc.overallPillars, 4);
        CHECK(sc.cpu >= 99UL && sc.cpu <= 101UL);
        CHECK(sc.objStore >= 99UL && sc.objStore <= 101UL);
        CHECK(sc.card >= 99UL && sc.card <= 101UL);
        CHECK(sc.gdi >= 99UL && sc.gdi <= 101UL);
        CHECK(sc.editor >= 99UL && sc.editor <= 101UL);
        CHECK(sc.overall >= 99UL && sc.overall <= 101UL);

        CHECK_EQ_INT(BenchLog_AppendScorecard(&sl, &sc), PW_OK);
        CHECK_EQ_INT(BenchLog_FormatBrief(&sl, &sc, L"Device: HP 620LX\r\n", 150400UL,
                                          brief, 1024), PW_OK);
        CHECK(brief[0] != 0);
        BenchLog_Free(&sl);
    }
}
