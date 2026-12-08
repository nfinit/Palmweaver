/*
 * cmdline.c - What Palmweaver was started with. See cmdline.h.
 */
#include "pwport.h"
#include "pwutil.h"
#include "cmdline.h"

static int IsSpace(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

/* At a space: does a switch follow the spaces from here? */
static int SwitchFollows(const wchar_t *p)
{
    while (IsSpace(*p)) p++;
    return *p == L'/';
}

int Cmd_FilePath(const wchar_t *cmd, wchar_t *out, int cap)
{
    const wchar_t *p, *start, *end;
    int len, root, i;

    if (!out || cap < 2) return PW_EINVAL;
    out[0] = 0;
    if (!cmd) return PW_OK;

    p = cmd;
    for (;;) {
        while (IsSpace(*p)) p++;
        if (!*p) return PW_OK;
        if (*p == L'/' || *p == L'-') {   /* a switch: skip the word */
            while (*p && !IsSpace(*p)) p++;
            continue;
        }
        if (*p == L'"') {
            start = ++p;
            while (*p && *p != L'"') p++;
            end = p;
            if (*p) p++;
        } else {
            start = p;
            while (*p && !(IsSpace(*p) && SwitchFollows(p))) p++;
            end = p;
            while (end > start && IsSpace(end[-1])) end--;
        }
        if (end > start) break;   /* "" is no path: keep looking */
    }

    len = (int)(end - start);
    root = (*start != L'\\');
    if (len + root + 1 > cap) return PW_ETOOBIG;   /* out stays "" */
    i = 0;
    if (root) out[i++] = L'\\';
    while (start < end) out[i++] = *start++;
    out[i] = 0;
    return PW_OK;
}
