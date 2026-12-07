/*
 * testutil.c - Shared helpers for core test suites (host only).
 */
#include <stdlib.h>
#include "testutil.h"

static unsigned long g_rng = 1;

void Rng_Seed(unsigned long seed)
{
    g_rng = seed ? seed : 1;
}

int Rng_Next(int bound)
{
    g_rng = g_rng * 1103515245UL + 12345UL;
    if (bound <= 0) return 0;
    return (int)(((g_rng >> 16) & 0x7FFFUL) % (unsigned long)bound);
}

int DocMatchesModel(PwDoc *d, const wchar_t *model, int len)
{
    int i, line, lines, ok = 1;
    int *starts;

    g_checks++;
    if (Doc_Length(d) != len) {
        fprintf(stderr, "  model: length %d, want %d\n", Doc_Length(d), len);
        g_fails++;
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (PW_DOC_AT(d, i) != model[i] || Doc_CharAt(d, i) != model[i]) {
            fprintf(stderr, "  model: char mismatch at %d\n", i);
            g_fails++;
            return 0;
        }
    }

    starts = (int *)malloc(sizeof(int) * (size_t)(len + 2));
    lines = 1;
    starts[0] = 0;
    for (i = 0; i < len; i++) {
        if (model[i] == L'\n') starts[lines++] = i + 1;
    }
    if (Doc_LineCount(d) != lines) {
        fprintf(stderr, "  model: lineCount %d, want %d\n", Doc_LineCount(d), lines);
        ok = 0;
    }
    for (line = 0; ok && line < lines; line++) {
        int wantEnd = (line + 1 < lines) ? starts[line + 1] - 1 : len;
        if (Doc_LineStart(d, line) != starts[line]) {
            fprintf(stderr, "  model: LineStart(%d)=%d, want %d\n",
                    line, Doc_LineStart(d, line), starts[line]);
            ok = 0;
        } else if (Doc_LineEnd(d, line) != wantEnd) {
            fprintf(stderr, "  model: LineEnd(%d)=%d, want %d\n",
                    line, Doc_LineEnd(d, line), wantEnd);
            ok = 0;
        }
    }
    line = 0;
    for (i = 0; ok && i <= len; i++) {
        while (line + 1 < lines && starts[line + 1] <= i) line++;
        if (Doc_LineFromPos(d, i) != line) {
            fprintf(stderr, "  model: LineFromPos(%d)=%d, want %d\n",
                    i, Doc_LineFromPos(d, i), line);
            ok = 0;
        }
    }
    free(starts);
    if (!ok) g_fails++;
    return ok;
}

void DocFromString(PwDoc *d, const wchar_t *s)
{
    if (Doc_Init(d) != PW_OK || Doc_Replace(d, 0, 0, s, lstrlenW(s)) != PW_OK) {
        fprintf(stderr, "DocFromString: setup failed\n");
        abort();
    }
}

const wchar_t *DocText(const PwDoc *d)
{
    static wchar_t buf[4096];
    int n = Doc_Length(d);
    if (n > 4095) n = 4095;
    Doc_GetText(d, 0, n, buf);
    buf[n] = 0;
    return buf;
}
