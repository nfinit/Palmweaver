/*
 * check.h - Minimal counting test kit. No framework, no dependencies.
 *
 * Exit-code contract: the runner returns nonzero if any CHECK failed,
 * so `make test` is loopable by agents and usable as a git hook.
 *
 * Printing wide strings: NEVER use %ls in the host build (glibc expects
 * 32-bit wchar_t; we build with -fshort-wchar). Use pw_narrow().
 */
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>
#include "hostshim.h"

extern int g_checks;
extern int g_fails;

/* Lossy 16-bit-wide -> ASCII for diagnostics ('?' for non-ASCII). */
void pw_narrow(const wchar_t *w, char *out, int outMax);

#define CHECK(expr) \
    do { \
        g_checks++; \
        if (!(expr)) { \
            g_fails++; \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        } \
    } while (0)

#define CHECK_EQ_INT(actual, expected) \
    do { \
        long pw_a = (long)(actual), pw_e = (long)(expected); \
        g_checks++; \
        if (pw_a != pw_e) { \
            g_fails++; \
            fprintf(stderr, "FAIL %s:%d: %s == %s  (got %ld, want %ld)\n", \
                    __FILE__, __LINE__, #actual, #expected, pw_a, pw_e); \
        } \
    } while (0)

#define CHECK_EQ_WSTR(actual, expected) \
    do { \
        const wchar_t *pw_a = (actual); \
        const wchar_t *pw_e = (expected); \
        g_checks++; \
        if (lstrcmpW(pw_a, pw_e) != 0) { \
            char pw_na[256], pw_ne[256]; \
            g_fails++; \
            pw_narrow(pw_a, pw_na, 256); \
            pw_narrow(pw_e, pw_ne, 256); \
            fprintf(stderr, "FAIL %s:%d: %s  (got \"%s\", want \"%s\")\n", \
                    __FILE__, __LINE__, #actual, pw_na, pw_ne); \
        } \
    } while (0)

#define RUN_SUITE(fn) \
    do { \
        int pw_before = g_fails; \
        fprintf(stderr, "suite: %-24s ", #fn); \
        fn(); \
        fprintf(stderr, "%s\n", (g_fails == pw_before) ? "ok" : "FAILED"); \
    } while (0)

#endif /* CHECK_H */
