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
}
