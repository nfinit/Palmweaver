/*
 * benchcore.c - Portable benchmark core, synthetic corpus, and report
 * formatter for Palmweaver Bench (pwbench). See benchcore.h.
 */
#include "benchcore.h"
#include "search.h"
#include "editops.h"
#include "slice.h"
#include "layout.h"

#define LOG_INIT_CHARS   4096
#define LOG_INIT_ROWS    32
#define CORPUS_SLACK     4096
#define TARGET_SAMPLE_MS 150UL   /* minimum target window for micro-loops */

/* ---- profile helpers ------------------------------------------------ */

int Bench_ProfileChars(int profile)
{
    if (profile == BENCH_PROF_QUICK) return 65536;
    if (profile == BENCH_PROF_LARGE) return 524288;
    return 262144;
}

const wchar_t *Bench_ProfileName(int profile)
{
    if (profile == BENCH_PROF_QUICK) return L"Quick (64 KB)";
    if (profile == BENCH_PROF_LARGE) return L"Large (512 KB)";
    return L"Standard (256 KB)";
}

/* ---- integer formatting & math (no CRT, no FPU) --------------------- */

int Bench_FormatULong(unsigned long v, wchar_t *dst, int cap)
{
    wchar_t tmp[16];
    int n = 0, pos = 0;

    if (!dst || cap <= 0) return 0;
    do {
        tmp[n++] = (wchar_t)(L'0' + (int)(v % 10UL));
        v /= 10UL;
    } while (v);
    if (n + 1 > cap) {
        dst[0] = 0;
        return 0;
    }
    while (n > 0) dst[pos++] = tmp[--n];
    dst[pos] = 0;
    return pos;
}

/* Safe (count * 1000) / ms without 32-bit overflow. */
unsigned long Bench_RatePerSec(unsigned long count, unsigned long ms)
{
    if (ms == 0 || count == 0) return 0;
    if (count <= 4294967UL) return (count * 1000UL) / ms;
    return (count / ms) * 1000UL + ((count % ms) * 1000UL) / ms;
}

/* Throughput in KB/s (1 KB = 1024 bytes), overflow-safe on 32-bit ulong. */
unsigned long Bench_KBPerSec(unsigned long bytes, unsigned long ms)
{
    unsigned long kb, rem;

    if (ms == 0 || bytes == 0) return 0;
    if (bytes <= 4194303UL) {
        /* (bytes * 1000) / (ms * 1024), keep precision for small buffers */
        return (bytes * 125UL) / (ms * 128UL);
    }
    kb = bytes / 1024UL;
    rem = bytes % 1024UL;
    return Bench_RatePerSec(kb, ms) + ((rem * 125UL) / (ms * 128UL));
}

/* Microseconds per op = (ms * 1000) / ops, overflow-safe. */
unsigned long Bench_UsPerOp(unsigned long ms, unsigned long ops)
{
    if (ops == 0) return 0;
    if (ms <= 4294967UL) return (ms * 1000UL) / ops;
    return (ms / ops) * 1000UL + ((ms % ops) * 1000UL) / ops;
}

/* FNV-1a 32-bit hash over UTF-16 code units, for fast verification. */
unsigned long Bench_HashText(const wchar_t *buf, int len)
{
    unsigned long h = 2166136261UL;
    int i;

    for (i = 0; i < len; i++) {
        h ^= (unsigned long)(unsigned short)buf[i];
        h *= 16777619UL;
    }
    return h;
}

unsigned long Bench_HashDoc(const PwDoc *d)
{
    unsigned long h = 2166136261UL;
    int i, n = Doc_Length(d);

    for (i = 0; i < n; i++) {
        h ^= (unsigned long)(unsigned short)PW_DOC_AT(d, i);
        h *= 16777619UL;
    }
    return h;
}

static int StrLenW(const wchar_t *s)
{
    int n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

static int StrEqW(const wchar_t *a, const wchar_t *b)
{
    int i = 0;
    if (!a || !b) return a == b;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return 0;
        i++;
    }
    return a[i] == b[i];
}

/* ---- log buffer ----------------------------------------------------- */

static int LogGrowText(PwBenchLog *log, int need)
{
    int newCap;
    wchar_t *nb;

    if (log->len + need + 1 <= log->cap) return PW_OK;
    newCap = log->cap ? log->cap * 2 : LOG_INIT_CHARS;
    while (newCap < log->len + need + 1) {
        if (newCap > PW_MAX_CHARS / 2) {
            newCap = log->len + need + 1;
            break;
        }
        newCap *= 2;
    }
    nb = Pw_AllocChars(newCap);
    if (!nb) {
        log->oom = 1;
        return PW_ENOMEM;
    }
    if (log->text) {
        Pw_CopyW(nb, log->text, log->len + 1);
        Pw_Free(log->text);
    } else {
        nb[0] = 0;
    }
    log->text = nb;
    log->cap = newCap;
    return PW_OK;
}

static int LogGrowRows(PwBenchLog *log)
{
    int newCap, i;
    PwBenchResult *nr;

    if (log->rowCount < log->rowCap) return PW_OK;
    newCap = log->rowCap ? log->rowCap * 2 : LOG_INIT_ROWS;
    nr = (PwBenchResult *)Pw_AllocBytes(newCap * (int)sizeof(PwBenchResult));
    if (!nr) {
        log->oom = 1;
        return PW_ENOMEM;
    }
    for (i = 0; i < log->rowCount; i++) nr[i] = log->rows[i];
    Pw_Free(log->rows);
    log->rows = nr;
    log->rowCap = newCap;
    return PW_OK;
}

int BenchLog_Init(PwBenchLog *log)
{
    if (!log) return PW_EINVAL;
    log->text = NULL;
    log->len = 0;
    log->cap = 0;
    log->rows = NULL;
    log->rowCount = 0;
    log->rowCap = 0;
    log->passed = 0;
    log->failed = 0;
    log->skipped = 0;
    log->oom = 0;
    if (LogGrowText(log, LOG_INIT_CHARS - 1) != PW_OK) return PW_ENOMEM;
    log->text[0] = 0;
    return PW_OK;
}

void BenchLog_Free(PwBenchLog *log)
{
    if (!log) return;
    Pw_Free(log->text);
    Pw_Free(log->rows);
    log->text = NULL;
    log->rows = NULL;
    log->len = log->cap = 0;
    log->rowCount = log->rowCap = 0;
    log->passed = log->failed = log->skipped = log->oom = 0;
}

void BenchLog_Clear(PwBenchLog *log)
{
    if (!log) return;
    log->len = 0;
    if (log->text) log->text[0] = 0;
    log->rowCount = 0;
    log->passed = 0;
    log->failed = 0;
    log->skipped = 0;
    log->oom = 0;
}

int BenchLog_Append(PwBenchLog *log, const wchar_t *s)
{
    int n;

    if (!log || !s) return PW_EINVAL;
    n = StrLenW(s);
    if (n == 0) return PW_OK;
    if (LogGrowText(log, n) != PW_OK) return PW_ENOMEM;
    Pw_CopyW(log->text + log->len, s, n);
    log->len += n;
    log->text[log->len] = 0;
    return PW_OK;
}

static int LogPad(PwBenchLog *log, int count)
{
    int i;
    wchar_t sp[32];

    if (count <= 0) return PW_OK;
    for (i = 0; i < 31; i++) sp[i] = L' ';
    sp[31] = 0;
    while (count > 0) {
        int chunk = count > 31 ? 31 : count;
        sp[chunk] = 0;
        if (BenchLog_Append(log, sp) != PW_OK) return PW_ENOMEM;
        sp[chunk] = L' ';
        count -= chunk;
    }
    return PW_OK;
}

int BenchLog_Line(PwBenchLog *log, const wchar_t *s)
{
    int st;
    if (s && s[0]) {
        st = BenchLog_Append(log, s);
        if (st != PW_OK) return st;
    }
    return BenchLog_Append(log, L"\r\n");
}

int BenchLog_Section(PwBenchLog *log, const wchar_t *title)
{
    if (BenchLog_Line(log, L"") != PW_OK) return PW_ENOMEM;
    if (BenchLog_Append(log, L"--- ") != PW_OK) return PW_ENOMEM;
    if (BenchLog_Append(log, title ? title : L"") != PW_OK) return PW_ENOMEM;
    return BenchLog_Line(log, L" ---");
}

int BenchLog_KeyVal(PwBenchLog *log, const wchar_t *key, const wchar_t *val)
{
    int klen = StrLenW(key);

    if (BenchLog_Append(log, key ? key : L"") != PW_OK) return PW_ENOMEM;
    if (BenchLog_Append(log, L":") != PW_OK) return PW_ENOMEM;
    if (LogPad(log, klen < 13 ? 13 - klen : 1) != PW_OK) return PW_ENOMEM;
    return BenchLog_Line(log, val ? val : L"");
}

int BenchLog_KeyInt(PwBenchLog *log, const wchar_t *key, unsigned long val,
                    const wchar_t *suffix)
{
    wchar_t num[48];

    Bench_FormatULong(val, num, 48);
    if (suffix && suffix[0]) Pw_StrAppend(num, 48, suffix);
    return BenchLog_KeyVal(log, key, num);
}

int BenchLog_Record(PwBenchLog *log, const wchar_t *category,
                    const wchar_t *name, const wchar_t *mode,
                    unsigned long ms, unsigned long ops,
                    unsigned long rate, const wchar_t *unit,
                    int passed, const wchar_t *notes)
{
    PwBenchResult *r;
    wchar_t num[24];
    wchar_t label[72];
    int llen;

    if (!log) return PW_EINVAL;
    if (LogGrowRows(log) != PW_OK) return PW_ENOMEM;
    r = &log->rows[log->rowCount++];
    Pw_StrCopy(r->category, 16, category ? category : L"");
    Pw_StrCopy(r->name, 40, name ? name : L"");
    Pw_StrCopy(r->mode, 28, mode ? mode : L"");
    r->ms = ms;
    r->ops = ops;
    r->rate = rate;
    Pw_StrCopy(r->unit, 12, unit ? unit : L"");
    r->passed = passed;
    Pw_StrCopy(r->notes, 96, notes ? notes : L"");

    if (passed == BENCH_PASS) log->passed++;
    else if (passed == BENCH_FAIL) log->failed++;
    else log->skipped++;

    /* Human-readable row, compact enough for 640px and 480px screens. */
    if (passed == BENCH_PASS) BenchLog_Append(log, L" [OK] ");
    else if (passed == BENCH_FAIL) BenchLog_Append(log, L" [FL] ");
    else BenchLog_Append(log, L" [--] ");

    Pw_StrCopy(label, 72, r->name);
    if (r->mode[0]) {
        Pw_StrAppend(label, 72, L" [");
        Pw_StrAppend(label, 72, r->mode);
        Pw_StrAppend(label, 72, L"]");
    }
    llen = StrLenW(label);
    BenchLog_Append(log, label);
    LogPad(log, llen < 34 ? 34 - llen : 1);

    Bench_FormatULong(ms, num, 24);
    LogPad(log, 6 - StrLenW(num));
    BenchLog_Append(log, num);
    BenchLog_Append(log, L" ms");

    if (rate > 0 && r->unit[0]) {
        BenchLog_Append(log, L"  ");
        Bench_FormatULong(rate, num, 24);
        LogPad(log, 7 - StrLenW(num));
        BenchLog_Append(log, num);
        BenchLog_Append(log, L" ");
        BenchLog_Append(log, r->unit);
    }
    if (r->notes[0]) {
        BenchLog_Append(log, L"  (");
        BenchLog_Append(log, r->notes);
        BenchLog_Append(log, L")");
    }
    return BenchLog_Line(log, L"");
}

int BenchLog_AppendSummary(PwBenchLog *log, unsigned long totalWallMs)
{
    int i, j, ccount = 0;
    wchar_t cats[16][16];
    unsigned long catMs[16];
    int catTests[16];
    unsigned long sumMs = 0;
    wchar_t line[128], num[24];

    if (!log) return PW_EINVAL;
    for (i = 0; i < log->rowCount; i++) {
        const PwBenchResult *r = &log->rows[i];
        int found = -1;
        sumMs += r->ms;
        for (j = 0; j < ccount; j++) {
            if (StrEqW(cats[j], r->category)) {
                found = j;
                break;
            }
        }
        if (found < 0 && ccount < 16) {
            found = ccount++;
            Pw_StrCopy(cats[found], 16, r->category);
            catMs[found] = 0;
            catTests[found] = 0;
        }
        if (found >= 0) {
            catMs[found] += r->ms;
            catTests[found]++;
        }
    }

    BenchLog_Section(log, L"Summary");
    BenchLog_KeyInt(log, L"Passed", (unsigned long)log->passed, L"");
    BenchLog_KeyInt(log, L"Failed", (unsigned long)log->failed, L"");
    if (log->skipped > 0) {
        BenchLog_KeyInt(log, L"Skipped", (unsigned long)log->skipped, L"");
    }
    BenchLog_KeyInt(log, L"Measured", sumMs, L" ms");
    BenchLog_KeyInt(log, L"Wall time", totalWallMs, L" ms");

    if (ccount > 0) {
        BenchLog_Line(log, L"");
        BenchLog_Line(log, L"By category:");
        for (j = 0; j < ccount; j++) {
            Pw_StrCopy(line, 128, L"  ");
            Pw_StrAppend(line, 128, cats[j]);
            Pw_StrAppend(line, 128, L": ");
            Bench_FormatULong(catMs[j], num, 24);
            Pw_StrAppend(line, 128, num);
            Pw_StrAppend(line, 128, L" ms (");
            Bench_FormatULong((unsigned long)catTests[j], num, 24);
            Pw_StrAppend(line, 128, num);
            Pw_StrAppend(line, 128, L" tests)");
            BenchLog_Line(log, line);
        }
    }

    BenchLog_Line(log, L"");
    if (log->failed == 0 && !log->oom) {
        BenchLog_Line(log, L"*** ALL CHECKS PASSED ***");
    } else if (log->oom) {
        BenchLog_Line(log, L"*** OUT OF MEMORY DURING RUN ***");
    } else {
        BenchLog_Line(log, L"*** SOME CHECKS FAILED ***");
    }
    return log->oom ? PW_ENOMEM : PW_OK;
}

/* ---- UTF-8 log writer (report + CSV block) -------------------------- */

typedef struct Utf8Sink {
    PwWriteFn writeFn;
    void *ctx;
    unsigned char buf[1024];
    int used;
    int err;
} Utf8Sink;

static void SinkFlush(Utf8Sink *s)
{
    if (s->err || s->used <= 0) return;
    if (s->writeFn(s->ctx, s->buf, s->used) != PW_OK) s->err = 1;
    s->used = 0;
}

static void SinkByte(Utf8Sink *s, unsigned char b)
{
    if (s->err) return;
    if (s->used >= (int)sizeof(s->buf)) SinkFlush(s);
    if (!s->err) s->buf[s->used++] = b;
}

static void SinkWChar(Utf8Sink *s, wchar_t wc)
{
    unsigned int c = (unsigned int)(unsigned short)wc;

    if (c < 0x80) {
        SinkByte(s, (unsigned char)c);
    } else if (c < 0x800) {
        SinkByte(s, (unsigned char)(0xC0 | (c >> 6)));
        SinkByte(s, (unsigned char)(0x80 | (c & 0x3F)));
    } else {
        SinkByte(s, (unsigned char)(0xE0 | (c >> 12)));
        SinkByte(s, (unsigned char)(0x80 | ((c >> 6) & 0x3F)));
        SinkByte(s, (unsigned char)(0x80 | (c & 0x3F)));
    }
}

static void SinkWStr(Utf8Sink *s, const wchar_t *w)
{
    int i;
    if (!w) return;
    for (i = 0; w[i]; i++) SinkWChar(s, w[i]);
}

/* Emit a CSV field, quoting if it contains comma, quote, or newline. */
static void SinkCsvField(Utf8Sink *s, const wchar_t *w)
{
    int i, quote = 0;

    if (!w) return;
    for (i = 0; w[i]; i++) {
        if (w[i] == L',' || w[i] == L'"' || w[i] == L'\r' || w[i] == L'\n') {
            quote = 1;
            break;
        }
    }
    if (!quote) {
        SinkWStr(s, w);
        return;
    }
    SinkByte(s, '"');
    for (i = 0; w[i]; i++) {
        if (w[i] == L'"') SinkByte(s, '"');
        SinkWChar(s, w[i]);
    }
    SinkByte(s, '"');
}

int BenchLog_WriteUtf8(const PwBenchLog *log, PwWriteFn writeFn, void *ctx)
{
    Utf8Sink s;
    int i;
    wchar_t num[24];

    if (!log || !writeFn) return PW_EINVAL;
    s.writeFn = writeFn;
    s.ctx = ctx;
    s.used = 0;
    s.err = 0;

    if (log->text && log->len > 0) {
        for (i = 0; i < log->len; i++) SinkWChar(&s, log->text[i]);
    }

    SinkWStr(&s, L"\r\n--- CSV ---\r\n");
    SinkWStr(&s, L"category,name,mode,ms,ops,rate,unit,status,notes\r\n");
    for (i = 0; i < log->rowCount; i++) {
        const PwBenchResult *r = &log->rows[i];
        SinkCsvField(&s, r->category); SinkByte(&s, ',');
        SinkCsvField(&s, r->name);     SinkByte(&s, ',');
        SinkCsvField(&s, r->mode);     SinkByte(&s, ',');
        Bench_FormatULong(r->ms, num, 24);   SinkWStr(&s, num); SinkByte(&s, ',');
        Bench_FormatULong(r->ops, num, 24);  SinkWStr(&s, num); SinkByte(&s, ',');
        Bench_FormatULong(r->rate, num, 24); SinkWStr(&s, num); SinkByte(&s, ',');
        SinkCsvField(&s, r->unit);     SinkByte(&s, ',');
        if (r->passed == BENCH_PASS) SinkWStr(&s, L"PASS");
        else if (r->passed == BENCH_FAIL) SinkWStr(&s, L"FAIL");
        else SinkWStr(&s, L"SKIP");
        SinkByte(&s, ',');
        SinkCsvField(&s, r->notes);
        SinkWStr(&s, L"\r\n");
    }
    SinkFlush(&s);
    return s.err ? PW_EIO : PW_OK;
}

/* ---- deterministic synthetic corpus --------------------------------- */

static const wchar_t *const g_words[] = {
    L"the", L"handheld", L"computer", L"runs", L"WindowsCE", L"smoothly",
    L"with", L"Palmweaver", L"editing", L"plain", L"text", L"files",
    L"from", L"storage", L"cards", L"and", L"device", L"memory",
    L"QuickNote", L"captures", L"ideas", L"while", L"Benchmark", L"measures",
    L"every", L"keystroke", L"scroll", L"search", L"reflow", L"undo",
    L"step", L"buffer", L"slice", L"gutter", L"line", L"index",
    L"caf\x00E9", L"na\x00EFve", L"r\x00E9sum\x00E9", L"benchmark"
};
#define WORD_COUNT ((int)(sizeof(g_words) / sizeof(g_words[0])))

static unsigned long RngNext(unsigned long *state)
{
    *state = (*state) * 1664525UL + 1013904223UL;
    return (*state >> 16) & 0x7FFFUL;
}

wchar_t *Bench_MakeCorpus(int targetChars, int *outLen, int *outCap)
{
    int cap, pos = 0, lineNum = 0, lineLen, targetLine, kind;
    unsigned long rng = 0x50574231UL;
    wchar_t *buf;

    if (targetChars < 1024) targetChars = 1024;
    if (targetChars > PW_MAX_CHARS - CORPUS_SLACK) {
        targetChars = PW_MAX_CHARS - CORPUS_SLACK;
    }
    cap = targetChars + CORPUS_SLACK;
    buf = Pw_AllocChars(cap);
    if (!buf) return NULL;

    while (pos < targetChars) {
        lineNum++;
        kind = lineNum % 20;
        if (kind == 0) {
            /* Blank paragraph separator. */
            buf[pos++] = L'\n';
            continue;
        }
        lineLen = 0;
        if (kind == 7 || kind == 14) {
            /* Code-like indented line with tabs. */
            if (pos + 2 < targetChars) {
                buf[pos++] = L'\t';
                if (kind == 14) buf[pos++] = L'\t';
            }
            targetLine = 52 + (int)(RngNext(&rng) % 24UL);
        } else if (kind == 19) {
            /* Long line (~180 chars) to stress wrapping and long-line paths. */
            targetLine = 170 + (int)(RngNext(&rng) % 40UL);
        } else {
            /* Ordinary prose line (~60-76 chars). */
            targetLine = 58 + (int)(RngNext(&rng) % 20UL);
        }

        while (lineLen < targetLine && pos < targetChars - 2) {
            const wchar_t *w = g_words[RngNext(&rng) % (unsigned long)WORD_COUNT];
            int wlen = StrLenW(w);
            if (lineLen > 0) {
                if (pos + 1 + wlen >= targetChars - 1) break;
                buf[pos++] = L' ';
                lineLen++;
            } else if (pos + wlen >= targetChars - 1) {
                break;
            }
            Pw_CopyW(buf + pos, w, wlen);
            pos += wlen;
            lineLen += wlen;
            if ((RngNext(&rng) & 15UL) == 0 && pos < targetChars - 2) {
                buf[pos++] = L',';
                lineLen++;
            }
        }
        if (pos < targetChars - 1) buf[pos++] = L'\n';
        else break;
    }

    if (outLen) *outLen = pos;
    if (outCap) *outCap = cap;
    return buf;
}

/* ---- in-memory stream for pure-CPU Text_Load / Text_Save ------------ */

typedef struct MemStream {
    unsigned char *data;
    int len;
    int cap;
    int pos;
    int oom;
} MemStream;

static int MemStreamWrite(void *ctx, const void *buf, int n)
{
    MemStream *m = (MemStream *)ctx;
    int newCap, i;
    unsigned char *nb;
    const unsigned char *src = (const unsigned char *)buf;

    if (n <= 0) return PW_OK;
    if (m->len + n > m->cap) {
        newCap = m->cap ? m->cap * 2 : 65536;
        while (newCap < m->len + n) newCap *= 2;
        nb = (unsigned char *)Pw_AllocBytes(newCap);
        if (!nb) {
            m->oom = 1;
            return PW_ENOMEM;
        }
        for (i = 0; i < m->len; i++) nb[i] = m->data[i];
        Pw_Free(m->data);
        m->data = nb;
        m->cap = newCap;
    }
    for (i = 0; i < n; i++) m->data[m->len++] = src[i];
    return PW_OK;
}

static int MemStreamRead(void *ctx, void *buf, int want, int *got)
{
    MemStream *m = (MemStream *)ctx;
    int avail = m->len - m->pos;
    int take, i;
    unsigned char *dst = (unsigned char *)buf;

    if (avail <= 0 || want <= 0) {
        *got = 0;
        return PW_OK;
    }
    take = want < avail ? want : avail;
    for (i = 0; i < take; i++) dst[i] = m->data[m->pos + i];
    m->pos += take;
    *got = take;
    return PW_OK;
}

static int MemStreamRewind(void *ctx)
{
    MemStream *m = (MemStream *)ctx;
    m->pos = 0;
    return PW_OK;
}

/* ---- fixed-width metric for Layout_WrapLine benchmark --------------- */

static int FixedMetric(void *ctx, wchar_t ch)
{
    (void)ctx;
    (void)ch;
    return 7;   /* typical Courier New 14 advance width */
}

static void ReportProgress(PwBenchProgressFn fn, void *ctx, const wchar_t *stage)
{
    if (fn) fn(ctx, stage);
}

/* ---- portable core benchmark suite ---------------------------------- */

int Bench_RunCore(PwBenchLog *log, int profile, PwBenchTickFn tick,
                  PwBenchProgressFn progress, void *ctx)
{
    int targetChars = Bench_ProfileChars(profile);
    int cLen = 0, cCap = 0;
    wchar_t *corpus;
    unsigned long origHash, t0, ms;
    PwDoc doc;
    PwHistory hist;
    int ok, lines, i;

    if (!log || !tick) return PW_EINVAL;

    BenchLog_Section(log, L"Core Engine");

    ReportProgress(progress, ctx, L"Generating synthetic corpus...");
    corpus = Bench_MakeCorpus(targetChars, &cLen, &cCap);
    if (!corpus) {
        BenchLog_Record(log, L"Core", L"Corpus alloc", L"", 0, 0, 0, L"",
                        BENCH_FAIL, L"out of memory");
        return PW_ENOMEM;
    }
    origHash = Bench_HashText(corpus, cLen);

    /* 1. Low-level memory primitives (pwutil.c) */
    ReportProgress(progress, ctx, L"Core: memory primitives...");
    {
        int n = 32768;
        wchar_t *a = Pw_AllocChars(n);
        wchar_t *b = Pw_AllocChars(n);
        if (a && b) {
            unsigned long reps = 0, totalBytes = 0;
            int cnt = 0;
            Pw_CopyW(a, corpus, n < cLen ? n : cLen);

            t0 = tick(ctx);
            do {
                Pw_CopyW(b, a, n);
                reps++;
                ms = tick(ctx) - t0;
            } while (ms < TARGET_SAMPLE_MS && reps < 4096UL);
            totalBytes = reps * (unsigned long)n * sizeof(wchar_t);
            ok = (b[0] == a[0] && b[n - 1] == a[n - 1]) ? BENCH_PASS : BENCH_FAIL;
            BenchLog_Record(log, L"Core", L"Pw_CopyW (64 KB)", L"", ms, reps,
                            Bench_KBPerSec(totalBytes, ms), L"KB/s", ok, L"");

            reps = 0;
            t0 = tick(ctx);
            do {
                Pw_MoveW(b + 16, b, n - 16);
                Pw_MoveW(b, b + 16, n - 16);
                reps += 2;
                ms = tick(ctx) - t0;
            } while (ms < TARGET_SAMPLE_MS && reps < 4096UL);
            totalBytes = reps * (unsigned long)(n - 16) * sizeof(wchar_t);
            BenchLog_Record(log, L"Core", L"Pw_MoveW overlap", L"", ms, reps,
                            Bench_KBPerSec(totalBytes, ms), L"KB/s", BENCH_PASS, L"");

            reps = 0;
            t0 = tick(ctx);
            do {
                cnt = Pw_CountChar(corpus, cLen, L'\n');
                reps++;
                ms = tick(ctx) - t0;
            } while (ms < TARGET_SAMPLE_MS && reps < 4096UL);
            totalBytes = reps * (unsigned long)cLen * sizeof(wchar_t);
            BenchLog_Record(log, L"Core", L"Pw_CountChar", L"", ms, reps,
                            Bench_KBPerSec(totalBytes, ms), L"KB/s",
                            cnt > 0 ? BENCH_PASS : BENCH_FAIL, L"");
        }
        Pw_Free(a);
        Pw_Free(b);
    }

    /* 2. Doc_Adopt + line-start index build */
    ReportProgress(progress, ctx, L"Core: Doc_Adopt & line index...");
    if (Doc_Init(&doc) != PW_OK) {
        Pw_Free(corpus);
        return PW_ENOMEM;
    }
    Hist_Init(&hist, 200, 256L * 1024L);

    t0 = tick(ctx);
    ok = (Doc_Adopt(&doc, corpus, cLen, cCap) == PW_OK) ? BENCH_PASS : BENCH_FAIL;
    ms = tick(ctx) - t0;
    if (ok != BENCH_PASS) {
        Pw_Free(corpus);
        Hist_Free(&hist);
        Doc_Free(&doc);
        return PW_ENOMEM;
    }
    /* corpus is now owned by doc */
    lines = Doc_LineCount(&doc);
    {
        wchar_t note[64], n1[16], n2[16];
        Bench_FormatULong((unsigned long)cLen, n1, 16);
        Bench_FormatULong((unsigned long)lines, n2, 16);
        Pw_StrCopy(note, 64, n1);
        Pw_StrAppend(note, 64, L" chars, ");
        Pw_StrAppend(note, 64, n2);
        Pw_StrAppend(note, 64, L" lines");
        BenchLog_Record(log, L"Core", L"Doc_Adopt + LineIdx", L"", ms,
                        (unsigned long)cLen,
                        Bench_KBPerSec((unsigned long)cLen * sizeof(wchar_t), ms),
                        L"KB/s", ok, note);
    }

    /* 3. Doc_LineFromPos binary search */
    ReportProgress(progress, ctx, L"Core: Doc_LineFromPos...");
    {
        unsigned long ops = 0, rng = 0x12345678UL;
        int docLen = Doc_Length(&doc);
        int bad = 0;

        t0 = tick(ctx);
        do {
            for (i = 0; i < 2000; i++) {
                int p = (int)(RngNext(&rng) * 31UL % (unsigned long)(docLen + 1));
                int ln = Doc_LineFromPos(&doc, p);
                if (ln < 0 || ln >= lines || Doc_LineStart(&doc, ln) > p) bad = 1;
            }
            ops += 2000UL;
            ms = tick(ctx) - t0;
        } while (ms < TARGET_SAMPLE_MS && ops < 200000UL);
        BenchLog_Record(log, L"Core", L"Doc_LineFromPos", L"", ms, ops,
                        Bench_RatePerSec(ops, ms), L"ops/s",
                        bad ? BENCH_FAIL : BENCH_PASS, L"");
    }

    /* 4. Sequential typing burst + Undo/Redo verification */
    ReportProgress(progress, ctx, L"Core: typing burst & undo...");
    {
        int mid = Doc_Length(&doc) / 2;
        int cur = mid, typed = 0, st = PW_OK;
        wchar_t ch;
        int s1, e1;

        Hist_Clear(&hist, 1);
        t0 = tick(ctx);
        for (i = 0; i < 600; i++) {
            ch = (i % 30 == 29) ? L'\n' : ((i % 7 == 6) ? L' ' : (wchar_t)(L'a' + (i % 26)));
            st = Hist_Edit(&hist, &doc, cur, cur, &ch, 1, HIST_TYPING, cur, cur);
            if (st != PW_OK) break;
            cur++;
            typed++;
        }
        ms = tick(ctx) - t0;
        ok = (st == PW_OK && Doc_Length(&doc) == cLen + typed) ? BENCH_PASS : BENCH_FAIL;
        BenchLog_Record(log, L"Core", L"Typing burst (600ch)", L"Hist_Edit", ms,
                        (unsigned long)typed, Bench_UsPerOp(ms, (unsigned long)typed),
                        L"us/op", ok, L"");

        /* Undo back to original and verify exact content hash. */
        t0 = tick(ctx);
        {
            unsigned long undos = 0;
            while (Hist_CanUndo(&hist)) {
                if (Hist_Undo(&hist, &doc, &s1, &e1) != PW_OK) {
                    ok = BENCH_FAIL;
                    break;
                }
                undos++;
            }
            ms = tick(ctx) - t0;
            if (Doc_Length(&doc) != cLen || Bench_HashDoc(&doc) != origHash) {
                ok = BENCH_FAIL;
            }
            BenchLog_Record(log, L"Core", L"Undo burst restore", L"verified", ms,
                            undos, Bench_RatePerSec(undos, ms), L"ops/s", ok, L"");
        }
        Hist_Clear(&hist, 1);
    }

    /* 5. Scattered edits (stresses gap moves + stepLine/stepDelta) */
    ReportProgress(progress, ctx, L"Core: scattered edits...");
    {
        int edits = 80, st = PW_OK, s1, e1;
        unsigned long rng = 0x9E3779B9UL;
        const wchar_t *ins = L"[edit]\n";

        Hist_Clear(&hist, 1);
        t0 = tick(ctx);
        for (i = 0; i < edits; i++) {
            int len = Doc_Length(&doc);
            int p = (int)((RngNext(&rng) * 37UL) % (unsigned long)(len > 20 ? len - 10 : 1));
            st = Hist_Edit(&hist, &doc, p, p + 4, ins, 7, HIST_OTHER, p, p + 4);
            if (st != PW_OK) break;
        }
        ms = tick(ctx) - t0;
        ok = (st == PW_OK) ? BENCH_PASS : BENCH_FAIL;
        BenchLog_Record(log, L"Core", L"Scattered edits", L"Gap+Step", ms,
                        (unsigned long)edits, Bench_UsPerOp(ms, (unsigned long)edits),
                        L"us/op", ok, L"80 random jumps");

        while (Hist_CanUndo(&hist)) {
            if (Hist_Undo(&hist, &doc, &s1, &e1) != PW_OK) break;
        }
        if (Doc_Length(&doc) != cLen || Bench_HashDoc(&doc) != origHash) {
            BenchLog_Record(log, L"Core", L"Scattered undo check", L"", 0, 0, 0, L"",
                            BENCH_FAIL, L"hash mismatch");
        }
        Hist_Clear(&hist, 1);
    }

    /* 6. In-memory Text_Save / Text_Load (UTF-8, UTF-16LE, and ANSI, CRLF) */
    BenchLog_Section(log, L"Text I/O (CPU / In-Memory)");
    {
        static const int encs[3] = { PW_ENC_UTF8BOM, PW_ENC_UTF16LE, PW_ENC_ACP };
        static const wchar_t *const encNames[3] = {
            L"UTF-8 CRLF", L"UTF-16LE CRLF", L"ANSI CRLF"
        };
        static const wchar_t *const encProg[3] = {
            L"TextIO: UTF-8 encode/decode...",
            L"TextIO: UTF-16LE encode/decode...",
            L"TextIO: ANSI encode/decode..."
        };
        int eIdx;

        for (eIdx = 0; eIdx < 3; eIdx++) {
            MemStream msBuf;
            PwDoc dec;
            PwTextInfo info;
            int st;

            msBuf.data = NULL;
            msBuf.len = 0;
            msBuf.cap = 0;
            msBuf.pos = 0;
            msBuf.oom = 0;

            ReportProgress(progress, ctx, encProg[eIdx]);
            t0 = tick(ctx);
            st = Text_Save(&doc, encs[eIdx], PW_NL_CRLF, MemStreamWrite, &msBuf);
            ms = tick(ctx) - t0;
            ok = (st == PW_OK && msBuf.len > 0) ? BENCH_PASS : BENCH_FAIL;
            BenchLog_Record(log, L"TextIO", L"Text_Save (mem)", encNames[eIdx], ms,
                            (unsigned long)msBuf.len,
                            Bench_KBPerSec((unsigned long)msBuf.len, ms),
                            L"KB/s", ok, L"");

            if (ok == BENCH_PASS && Doc_Init(&dec) == PW_OK) {
                const wchar_t *note = L"verified";
                int hashOk;

                msBuf.pos = 0;
                t0 = tick(ctx);
                st = Text_Load(&dec, msBuf.len, MemStreamRead, MemStreamRewind, &msBuf, &info);
                ms = tick(ctx) - t0;
                hashOk = (Bench_HashDoc(&dec) == origHash);
                if (encs[eIdx] == PW_ENC_ACP) {
                    /* Non-Latin-1 CE ROMs may map accented chars lossily in CP_ACP. */
                    ok = (st == PW_OK && Doc_Length(&dec) == cLen) ? BENCH_PASS : BENCH_FAIL;
                    if (ok == BENCH_PASS && !hashOk) note = L"cp-mapped";
                } else {
                    ok = (st == PW_OK && Doc_Length(&dec) == cLen && hashOk) ? BENCH_PASS : BENCH_FAIL;
                }
                BenchLog_Record(log, L"TextIO", L"Text_Load (mem)", encNames[eIdx], ms,
                                (unsigned long)msBuf.len,
                                Bench_KBPerSec((unsigned long)msBuf.len, ms),
                                L"KB/s", ok, note);
                Doc_Free(&dec);
            }
            Pw_Free(msBuf.data);
        }
    }

    /* 7. Search, Replace All, Reflow, Slice, Layout */
    BenchLog_Section(log, L"Search, Reflow, Slice & Layout");
    {
        const wchar_t *miss = L"ZqXvNonExist";
        int foundPos = 0, wrapped = 0;
        unsigned long reps, bytes;

        ReportProgress(progress, ctx, L"Search: exact & case-folded scan...");
        reps = 0;
        t0 = tick(ctx);
        do {
            ok = !Search_Find(&doc, miss, 12, 0, PW_FIND_MATCHCASE, &foundPos, &wrapped);
            reps++;
            ms = tick(ctx) - t0;
        } while (ms < TARGET_SAMPLE_MS && reps < 256UL);
        bytes = reps * (unsigned long)cLen * sizeof(wchar_t);
        BenchLog_Record(log, L"Search", L"Search_Find (miss)", L"exact", ms, reps,
                        Bench_KBPerSec(bytes, ms), L"KB/s",
                        ok ? BENCH_PASS : BENCH_FAIL, L"");

        reps = 0;
        t0 = tick(ctx);
        do {
            ok = !Search_Find(&doc, miss, 12, 0, 0, &foundPos, &wrapped);
            reps++;
            ms = tick(ctx) - t0;
        } while (ms < TARGET_SAMPLE_MS && reps < 256UL);
        bytes = reps * (unsigned long)cLen * sizeof(wchar_t);
        BenchLog_Record(log, L"Search", L"Search_Find (miss)", L"folded", ms, reps,
                        Bench_KBPerSec(bytes, ms), L"KB/s",
                        ok ? BENCH_PASS : BENCH_FAIL, L"");

        /* Replace All + single-step Undo */
        ReportProgress(progress, ctx, L"Search: Replace All + Undo...");
        {
            int count = 0, s1 = 0, e1 = 0, st;
            wchar_t note[48], n1[16];

            Hist_Clear(&hist, 1);
            t0 = tick(ctx);
            st = Search_ReplaceAll(&hist, &doc, L"benchmark", 9, L"BENCH_MARK", 10,
                                   0, 0, 0, &count);
            ms = tick(ctx) - t0;
            ok = (st == PW_OK && count > 0) ? BENCH_PASS : BENCH_FAIL;
            Bench_FormatULong((unsigned long)count, n1, 16);
            Pw_StrCopy(note, 48, n1);
            Pw_StrAppend(note, 48, L" matches");
            BenchLog_Record(log, L"Search", L"Search_ReplaceAll", L"folded", ms,
                            (unsigned long)count,
                            Bench_RatePerSec((unsigned long)count, ms),
                            L"ops/s", ok, note);

            t0 = tick(ctx);
            st = Hist_Undo(&hist, &doc, &s1, &e1);
            ms = tick(ctx) - t0;
            ok = (st == PW_OK && Doc_Length(&doc) == cLen &&
                  Bench_HashDoc(&doc) == origHash) ? BENCH_PASS : BENCH_FAIL;
            BenchLog_Record(log, L"Search", L"Undo Replace All", L"1 step", ms,
                            (unsigned long)count,
                            Bench_RatePerSec((unsigned long)count, ms),
                            L"ops/s", ok, L"verified");
            Hist_Clear(&hist, 1);
        }

        /* Edit_Reflow on a ~32 KB chunk */
        ReportProgress(progress, ctx, L"Edit: Edit_Reflow...");
        {
            int chunk = cLen < 32768 ? cLen : 32768;
            wchar_t *inBuf = Pw_AllocChars(chunk);
            wchar_t *outBuf = Pw_AllocChars(chunk + 2048);
            if (inBuf && outBuf && Doc_GetText(&doc, 0, chunk, inBuf) == PW_OK) {
                int outLen = 0;
                reps = 0;
                t0 = tick(ctx);
                do {
                    outLen = Edit_Reflow(inBuf, chunk, 72, outBuf, chunk + 2048);
                    reps++;
                    ms = tick(ctx) - t0;
                } while (ms < TARGET_SAMPLE_MS && reps < 256UL);
                bytes = reps * (unsigned long)chunk * sizeof(wchar_t);
                BenchLog_Record(log, L"Edit", L"Edit_Reflow (72 col)", L"32 KB", ms,
                                reps, Bench_KBPerSec(bytes, ms), L"KB/s",
                                outLen > 0 ? BENCH_PASS : BENCH_FAIL, L"");
            }
            Pw_Free(inBuf);
            Pw_Free(outBuf);
        }

        /* Slice_Render + Slice_Diff (core per-keystroke cost in view.c) */
        ReportProgress(progress, ctx, L"Slice: Render + Diff...");
        {
            PwSlice sl;
            int cap = 10000;
            wchar_t *sbuf = Pw_AllocChars(cap);
            if (sbuf) {
                int rlen = 0, diffOk = 1;
                PwSliceEdit ed;

                Slice_Choose(&doc, cLen / 2, 4000, 12000, &sl);
                reps = 0;
                t0 = tick(ctx);
                do {
                    rlen = Slice_Render(&doc, sl.start, sl.end, sbuf, cap);
                    if (rlen > 10) {
                        /* Mutate 1 non-newline char near middle and diff with hint, as view.c does. */
                        int midCtl = rlen / 2;
                        while (midCtl < rlen - 1 &&
                               (sbuf[midCtl] == L'\r' || sbuf[midCtl] == L'\n')) {
                            midCtl++;
                        }
                        sbuf[midCtl] = (sbuf[midCtl] == L'X') ? L'Y' : L'X';
                        if (!Slice_Diff(&doc, &sl, sbuf, rlen, midCtl, &ed) || ed.len != 1) {
                            diffOk = 0;
                        }
                    } else {
                        diffOk = 0;
                    }
                    reps++;
                    ms = tick(ctx) - t0;
                } while (ms < TARGET_SAMPLE_MS && reps < 2048UL);
                BenchLog_Record(log, L"Slice", L"Render + Diff (4K)", L"1-ch edit", ms,
                                reps, Bench_UsPerOp(ms, reps), L"us/op",
                                diffOk ? BENCH_PASS : BENCH_FAIL, L"");
                Pw_Free(sbuf);
            }
        }

        /* Layout_WrapLine across the whole document (0.5 custom-view engine) */
        ReportProgress(progress, ctx, L"Layout: Layout_WrapLine...");
        {
            PwLayout lo;
            int rowStarts[64];
            unsigned long totalRows = 0;
            int ln, lineCap = 512;
            wchar_t *lbuf = Pw_AllocChars(lineCap);

            lo.wrapWidth = 600;
            lo.tabWidth = 28;
            lo.measure = FixedMetric;
            lo.ctx = NULL;

            if (lbuf) {
                t0 = tick(ctx);
                for (ln = 0; ln < lines; ln++) {
                    int ls = Doc_LineStart(&doc, ln);
                    int ll = Doc_LineLength(&doc, ln);
                    if (ll > lineCap) ll = lineCap;
                    if (ll > 0) Doc_GetText(&doc, ls, ll, lbuf);
                    totalRows += (unsigned long)Layout_WrapLine(&lo, lbuf, ll, rowStarts, 64);
                }
                ms = tick(ctx) - t0;
                {
                    wchar_t note[48], n1[16];
                    Bench_FormatULong(totalRows, n1, 16);
                    Pw_StrCopy(note, 48, n1);
                    Pw_StrAppend(note, 48, L" rows");
                    BenchLog_Record(log, L"Layout", L"Layout_WrapLine", L"600px/7px", ms,
                                    (unsigned long)lines,
                                    Bench_RatePerSec((unsigned long)lines, ms),
                                    L"ln/s", totalRows >= (unsigned long)lines ? BENCH_PASS : BENCH_FAIL,
                                    note);
                }
                Pw_Free(lbuf);
            }
        }
    }

    Hist_Free(&hist);
    Doc_Free(&doc);
    return PW_OK;
}
