/*
 * pwutil.c - Shared helpers for the portable core (see pwutil.h).
 */
#include "pwutil.h"

wchar_t *Pw_AllocChars(int chars)
{
    if (chars <= 0 || chars > PW_MAX_CHARS) return NULL;
    return (wchar_t *)LocalAlloc(LMEM_FIXED, (UINT)chars * sizeof(wchar_t));
}

int *Pw_AllocInts(int count)
{
    if (count <= 0 || count > PW_MAX_CHARS) return NULL;
    return (int *)LocalAlloc(LMEM_FIXED, (UINT)count * sizeof(int));
}

void *Pw_AllocBytes(int bytes)
{
    if (bytes <= 0) return NULL;
    return (void *)LocalAlloc(LMEM_FIXED, (UINT)bytes);
}

void Pw_Free(void *p)
{
    if (p) LocalFree((HLOCAL)p);
}

/* Plain loops on purpose (no CRT). If profiling on device shows these hot,
 * this is the one place to switch to coredll memcpy/memmove. */
void Pw_CopyW(wchar_t *dst, const wchar_t *src, int n)
{
    int i;
    for (i = 0; i < n; i++) dst[i] = src[i];
}

void Pw_MoveW(wchar_t *dst, const wchar_t *src, int n)
{
    int i;
    if (n <= 0 || dst == src) return;
    if (dst < src) {
        for (i = 0; i < n; i++) dst[i] = src[i];
    } else {
        for (i = n - 1; i >= 0; i--) dst[i] = src[i];
    }
}

void Pw_CopyInts(int *dst, const int *src, int n)
{
    int i;
    for (i = 0; i < n; i++) dst[i] = src[i];
}

void Pw_MoveInts(int *dst, const int *src, int n)
{
    int i;
    if (n <= 0 || dst == src) return;
    if (dst < src) {
        for (i = 0; i < n; i++) dst[i] = src[i];
    } else {
        for (i = n - 1; i >= 0; i--) dst[i] = src[i];
    }
}

int Pw_CountChar(const wchar_t *text, int n, wchar_t c)
{
    int i, count = 0;
    for (i = 0; i < n; i++) {
        if (text[i] == c) count++;
    }
    return count;
}

wchar_t Pw_FoldCase(wchar_t c)
{
    unsigned int u = (unsigned int)c;

    if (u < 0x80) {
        if (u >= 'A' && u <= 'Z') return (wchar_t)(u + 32);
        return c;
    }
    /* Latin-1: U+00C0-U+00DE except U+00D7 (multiplication sign). */
    if (u >= 0xC0 && u <= 0xDE && u != 0xD7) return (wchar_t)(u + 32);
    /* Greek capitals U+0391-U+03A9 (U+03A2 is unassigned). */
    if (u >= 0x391 && u <= 0x3A9 && u != 0x3A2) return (wchar_t)(u + 32);
    /* Cyrillic U+0400-U+040F -> U+0450-U+045F, U+0410-U+042F -> +32. */
    if (u >= 0x400 && u <= 0x40F) return (wchar_t)(u + 0x50);
    if (u >= 0x410 && u <= 0x42F) return (wchar_t)(u + 32);
    return c;
}

int Pw_StrCopy(wchar_t *dst, int dstChars, const wchar_t *src)
{
    int i;

    if (!dst || dstChars <= 0) return 0;
    if (!src) {
        dst[0] = 0;
        return 1;
    }
    for (i = 0; i < dstChars - 1 && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
    return src[i] == 0;
}

int Pw_StrAppend(wchar_t *dst, int dstChars, const wchar_t *src)
{
    int pos = 0;

    if (!dst || dstChars <= 0) return 0;
    while (pos < dstChars && dst[pos]) pos++;
    if (pos >= dstChars) {
        dst[dstChars - 1] = 0;
        return 0;
    }
    return Pw_StrCopy(dst + pos, dstChars - pos, src);
}

static int IsSpaceW(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

int Pw_ParseInt(const wchar_t *s, int minVal, int maxVal, int *out)
{
    int neg = 0;
    int digits = 0;
    unsigned long acc = 0;   /* magnitude; capped well before overflow */
    long value;

    if (!s || !out || minVal > maxVal) return PW_EINVAL;

    while (IsSpaceW(*s)) s++;
    if (*s == L'-' || *s == L'+') {
        neg = (*s == L'-');
        s++;
    }
    while (*s >= L'0' && *s <= L'9') {
        /* Past INT_MAX / 10 another digit can't fit, and with a 32-bit
         * long would wrap (4294967297 became 1): stay out of range. */
        if (acc <= 214748364UL) acc = acc * 10UL + (unsigned long)(*s - L'0');
        else acc = 0xFFFFFFFFUL;
        digits++;
        s++;
    }
    while (IsSpaceW(*s)) s++;
    if (*s != 0 || digits == 0) return PW_EINVAL;

    /* Anything beyond 32-bit int magnitude is out of range. */
    if (acc > 0x7FFFFFFFUL && !(neg && acc == 0x80000000UL)) return PW_ERANGE;
    if (neg) {
        value = (acc == 0x80000000UL) ? (-0x7FFFFFFFL - 1L) : -(long)acc;
    } else {
        value = (long)acc;
    }
    if (value < (long)minVal || value > (long)maxVal) return PW_ERANGE;
    *out = (int)value;
    return PW_OK;
}

int Pw_FormatInt(int value, wchar_t *dst, int dstChars)
{
    wchar_t tmp[12];
    unsigned long mag;
    int n = 0;
    int pos = 0;
    int neg = value < 0;

    if (!dst || dstChars <= 0) return 0;
    mag = neg ? (unsigned long)(-(value + 1)) + 1UL : (unsigned long)value;
    do {
        tmp[n++] = (wchar_t)(L'0' + (int)(mag % 10UL));
        mag /= 10UL;
    } while (mag);

    if (n + neg + 1 > dstChars) {
        dst[0] = 0;
        return 0;
    }
    if (neg) dst[pos++] = L'-';
    while (n > 0) dst[pos++] = tmp[--n];
    dst[pos] = 0;
    return pos;
}

int Pw_StepInList(const int *list, int n, int value, int dir)
{
    int i;

    if (!list || n < 1) return value;
    if (dir > 0) {
        for (i = 0; i < n; i++) {
            if (list[i] > value) return list[i];
        }
    } else if (dir < 0) {
        for (i = n - 1; i >= 0; i--) {
            if (list[i] < value) return list[i];
        }
    }
    return value;
}

int Pw_IndexInList(const int *list, int n, int value)
{
    int i;

    if (!list) return -1;
    for (i = 0; i < n; i++) {
        if (list[i] == value) return i;
    }
    return -1;
}

int Pw_FormatMs(int ms, wchar_t *dst, int dstChars)
{
    wchar_t t[16];
    int n, tenths;

    if (!dst || dstChars < 1) return 0;
    dst[0] = 0;
    if (ms < 0) ms = 0;
    if (ms < 1000) {
        n = Pw_FormatInt(ms, t, 16);
        t[n++] = L' ';
        t[n++] = L'm';
    } else {
        tenths = ms / 100 + (ms % 100 >= 50);
        n = Pw_FormatInt(tenths / 10, t, 16);
        t[n++] = L'.';
        t[n++] = (wchar_t)(L'0' + tenths % 10);
        t[n++] = L' ';
    }
    t[n++] = L's';
    t[n] = 0;
    if (n + 1 > dstChars) return 0;
    Pw_StrCopy(dst, dstChars, t);
    return n;
}

/* out = path[0, headLen) + "..." + path[tail...]. Fits: see Pw_FitPath. */
static int Elided(const wchar_t *path, int headLen, int tail, wchar_t *out)
{
    int n = 0, i;

    for (i = 0; i < headLen; i++) out[n++] = path[i];
    out[n++] = L'.';
    out[n++] = L'.';
    out[n++] = L'.';
    for (i = tail; path[i]; i++) out[n++] = path[i];
    out[n] = 0;
    return n;
}

int Pw_FitPath(const wchar_t *path, int (*fits)(void *ctx, const wchar_t *s), void *ctx,
               wchar_t *out, int cap)
{
    int len, first, last, i, n;

    if (out && cap > 0) out[0] = 0;
    if (!path || !out) return -1;
    for (len = 0; path[len]; len++) {}
    if (cap < len + 4) return -1;

    Pw_StrCopy(out, cap, path);
    if (!fits || fits(ctx, out)) return len;

    /* Backslashes after the first char: the one ending the first folder,
     * and the one before the name. */
    first = last = -1;
    for (i = 1; i < len; i++) {
        if (path[i] == L'\\') {
            if (first < 0) first = i;
            last = i;
        }
    }
    if (first < 0) return len;   /* no folder to drop */

    /* Drop folders after the first: keep "\A\" + "..." + from each later
     * backslash on (each candidate drops one more). */
    for (i = first + 1; i < len && first != last; i++) {
        if (path[i] != L'\\') continue;
        n = Elided(path, first + 1, i, out);
        if (fits(ctx, out)) return n;
    }
    return Elided(path, 0, last, out);   /* "...\name.txt": the last resort */
}

int Pw_FirstFit(const wchar_t *const *texts, int n,
                int (*fits)(void *ctx, const wchar_t *s), void *ctx)
{
    int i;

    if (!texts || n < 1) return -1;
    for (i = 0; i < n - 1; i++) {
        if (!fits || fits(ctx, texts[i] ? texts[i] : L"")) return i;
    }
    return n - 1;
}
