/*
 * recent.c - The Recent Files list. See recent.h.
 */
#include "pwport.h"
#include "pwutil.h"
#include "recent.h"

static int SameFolded(const wchar_t *a, const wchar_t *b)
{
    while (*a && Pw_FoldCase(*a) == Pw_FoldCase(*b)) {
        a++;
        b++;
    }
    return Pw_FoldCase(*a) == Pw_FoldCase(*b);
}

static int SameExact(const wchar_t *a, const wchar_t *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int Fits(const wchar_t *s, int cap)
{
    int i;

    for (i = 0; i < cap; i++) {
        if (s[i] == 0) return 1;
    }
    return 0;
}

int Recent_Count(wchar_t *const *items, int n)
{
    int i;

    for (i = 0; i < n && items[i][0]; i++) {}
    return i;
}

int Recent_Find(wchar_t *const *items, int n, const wchar_t *path)
{
    int i, count = Recent_Count(items, n);

    if (!path || !path[0]) return -1;
    for (i = 0; i < count; i++) {
        if (SameFolded(items[i], path)) return i;
    }
    return -1;
}

int Recent_Add(wchar_t **items, int n, int cap, const wchar_t *path)
{
    int i, j;

    if (n < 1 || !path || !path[0] || !Fits(path, cap)) return 0;
    i = Recent_Find(items, n, path);
    if (i == 0 && SameExact(items[0], path)) return 0;
    if (i < 0) {
        i = Recent_Count(items, n);   /* the first empty slot... */
        if (i >= n) i = n - 1;        /* ...or the last entry goes */
    }
    for (j = i; j > 0; j--) Pw_StrCopy(items[j], cap, items[j - 1]);
    Pw_StrCopy(items[0], cap, path);
    return 1;
}

int Recent_Remove(wchar_t **items, int n, const wchar_t *path)
{
    int i = Recent_Find(items, n, path), count = Recent_Count(items, n), k;

    if (i < 0) return 0;
    /* Each later entry moves up a slot. Slots are all the same size, so
     * the copy (NUL included) always fits. */
    for (; i + 1 < count; i++) {
        k = 0;
        while ((items[i][k] = items[i + 1][k]) != 0) k++;
    }
    items[count - 1][0] = 0;
    return 1;
}

int Recent_Compact(wchar_t **items, int n, int cap)
{
    int i, j, out = 0, changed = 0, dup;

    for (i = 0; i < n; i++) {
        if (!items[i][0]) continue;
        dup = 0;
        for (j = 0; j < out; j++) {
            if (SameFolded(items[j], items[i])) dup = 1;
        }
        if (dup) {
            changed = 1;
            continue;
        }
        if (out != i) {
            Pw_StrCopy(items[out], cap, items[i]);
            changed = 1;
        }
        out++;
    }
    for (i = out; i < n; i++) items[i][0] = 0;
    return changed;
}

/* Recent_Label's fit test for Pw_FitPath: short enough to show whole. */
static int PathFits(void *ctx, const wchar_t *s)
{
    (void)ctx;
    return lstrlenW(s) <= PW_RECENT_PATH_MAX;
}

#define FIT_BUF 264   /* MAX_PATH + 4: Pw_FitPath's need for any stored path */

int Recent_Label(const wchar_t *path, int number, int full, wchar_t *out, int cap)
{
    static wchar_t fit[FIT_BUF];   /* one label at a time (menus, one thread) */
    const wchar_t *name = path, *p;
    int len = 0, taken = 0, max = full ? PW_RECENT_PATH_MAX : PW_RECENT_NAME_MAX;

    if (!path || number < 1 || number > 9) return -1;
    if (full) {
        /* Longer than FIT_BUF allows (no real path is): cut as it is. */
        if (Pw_FitPath(path, PathFits, NULL, fit, FIT_BUF) >= 0) name = fit;
    } else {
        for (p = path; *p; p++) {
            if (*p == L'\\') name = p + 1;
        }
        if (!name[0]) name = path;
    }

    /* "&N " + up to max chars (each '&' twice) + "..." + NUL */
    if (cap < 3 + 2 * max + 3 + 1) return -1;
    out[len++] = L'&';
    out[len++] = (wchar_t)(L'0' + number);
    out[len++] = L' ';
    for (p = name; *p && taken < max; p++, taken++) {
        if (*p == L'&') out[len++] = L'&';
        out[len++] = *p;
    }
    if (*p) {
        out[len++] = L'.';
        out[len++] = L'.';
        out[len++] = L'.';
    }
    out[len] = 0;
    return len;
}
