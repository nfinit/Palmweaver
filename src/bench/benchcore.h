/*
 * benchcore.h - Portable benchmark core, synthetic corpus, and report
 * formatter for Palmweaver Bench (pwbench).
 *
 * Compiles both on Windows CE (VC6, C89, no CRT) and on the Linux host
 * test harness (ASan + UBSan). Contains zero Win32 UI or filesystem calls;
 * timing and progress are passed in as callbacks.
 */
#ifndef BENCHCORE_H
#define BENCHCORE_H

#include "pwport.h"
#include "pwutil.h"
#include "doc.h"
#include "history.h"
#include "textio.h"

/* Corpus size profiles. */
#define BENCH_PROF_QUICK    0   /* ~64 KB: fast, safe on 2 MiB CE 2.0 */
#define BENCH_PROF_STANDARD 1   /* ~256 KB: default device comparison */
#define BENCH_PROF_LARGE    2   /* ~512 KB: book-scale stress */

/* Result statuses. */
#define BENCH_PASS  1
#define BENCH_FAIL  0
#define BENCH_SKIP -1

/* Millisecond clock callback (GetTickCount on CE). */
typedef unsigned long (*PwBenchTickFn)(void *ctx);

/* Optional progress callback (called before each test to update UI). */
typedef void (*PwBenchProgressFn)(void *ctx, const wchar_t *stage);

/* One recorded benchmark/validation measurement. */
typedef struct PwBenchResult {
    wchar_t category[16];
    wchar_t name[40];
    wchar_t mode[28];
    unsigned long ms;
    unsigned long ops;
    unsigned long rate;      /* throughput or scaled cost (see unit) */
    wchar_t unit[12];        /* "KB/s", "ops/s", "ms/op", "us/op", "ms" */
    int passed;              /* BENCH_PASS, BENCH_FAIL, BENCH_SKIP */
    wchar_t notes[96];
} PwBenchResult;

/* Growable text + structured result log. */
typedef struct PwBenchLog {
    wchar_t *text;
    int len;
    int cap;
    PwBenchResult *rows;
    int rowCount;
    int rowCap;
    int passed;
    int failed;
    int skipped;
    int oom;
} PwBenchLog;

/* Profile helpers. */
int Bench_ProfileChars(int profile);
const wchar_t *Bench_ProfileName(int profile);

/* Log lifecycle and formatting. */
int  BenchLog_Init(PwBenchLog *log);
void BenchLog_Free(PwBenchLog *log);
void BenchLog_Clear(PwBenchLog *log);
int  BenchLog_Append(PwBenchLog *log, const wchar_t *s);
int  BenchLog_Line(PwBenchLog *log, const wchar_t *s);
int  BenchLog_Section(PwBenchLog *log, const wchar_t *title);
int  BenchLog_KeyVal(PwBenchLog *log, const wchar_t *key, const wchar_t *val);
int  BenchLog_KeyInt(PwBenchLog *log, const wchar_t *key, unsigned long val,
                     const wchar_t *suffix);

/* Record a measurement row and append a formatted summary line to log->text. */
int  BenchLog_Record(PwBenchLog *log, const wchar_t *category,
                     const wchar_t *name, const wchar_t *mode,
                     unsigned long ms, unsigned long ops,
                     unsigned long rate, const wchar_t *unit,
                     int passed, const wchar_t *notes);

/* Normalized 5-pillar scorecard anchored to HP 620LX (75 MHz SH-3, CE 2.0) = 100.
 * Zero means that pillar did not run (partial suite or flash-safe skip). */
typedef struct PwBenchScore {
    unsigned long overall;      /* geometric mean of available non-card pillars */
    unsigned long cpu;          /* Core + TextIO + Search + Layout */
    unsigned long objStore;     /* Object Store (RAM) Save/Load + QuickNote */
    unsigned long card;         /* Storage Card UTF-8 Save/Load + QuickNote */
    unsigned long gdi;          /* Raw CE GDI FillRect / Stripe / Text / BitBlt */
    unsigned long editor;       /* Real view.c typing / wrap+BS / scroll / repaint */
    int cpuN;
    int objN;
    int cardN;
    int gdiN;
    int editorN;
    int overallPillars;
} PwBenchScore;

/* Append the final pass/fail + category breakdown summary to log->text. */
int  BenchLog_AppendSummary(PwBenchLog *log, unsigned long totalWallMs);

/* Compute and append the normalized scorecard (HP 620LX = 100). */
unsigned long Bench_GeoMean(const unsigned long *vals, int count);
void BenchLog_ComputeScore(const PwBenchLog *log, PwBenchScore *out);
int  BenchLog_AppendScorecard(PwBenchLog *log, const PwBenchScore *sc);
int  BenchLog_FormatBrief(const PwBenchLog *log, const PwBenchScore *sc,
                          const wchar_t *metaLines, unsigned long wallMs,
                          wchar_t *dst, int cap);

/* Write the full report (human-readable text + machine-readable CSV block)
 * as UTF-8 with CRLF line endings via writeFn. Returns PW_OK or PW_EIO. */
int  BenchLog_WriteUtf8(const PwBenchLog *log, PwWriteFn writeFn, void *ctx);

/* Integer formatting and rate helpers (pure 32-bit math, no CRT/FPU). */
int           Bench_FormatULong(unsigned long v, wchar_t *dst, int cap);
unsigned long Bench_RatePerSec(unsigned long count, unsigned long ms);
unsigned long Bench_KBPerSec(unsigned long bytes, unsigned long ms);
unsigned long Bench_UsPerOp(unsigned long ms, unsigned long ops);
unsigned long Bench_HashText(const wchar_t *buf, int len);
unsigned long Bench_HashDoc(const PwDoc *d);

/* Generate a deterministic synthetic corpus of approximately targetChars
 * characters (LF-delimited prose, code lines, tabs, long lines, Latin-1).
 * Caller owns the returned buffer (Pw_Free) or passes it to Doc_Adopt.
 * *outLen receives exact char count, *outCap receives allocated capacity. */
wchar_t *Bench_MakeCorpus(int targetChars, int *outLen, int *outCap);

/* Run the portable core + textio + search + editops + slice + layout suite.
 * Returns PW_OK (individual test failures are recorded in log->failed) or
 * PW_ENOMEM if the corpus itself could not be allocated. */
int Bench_RunCore(PwBenchLog *log, int profile, PwBenchTickFn tick,
                  PwBenchProgressFn progress, void *ctx);

#endif /* BENCHCORE_H */
