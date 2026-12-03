/*
 * fakeedit.c - Minimal in-memory EDIT control model. Host-only.
 */
#include "fakeedit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAKEEDIT_MAGIC 0x45444954u /* 'EDIT' */

typedef struct FakeEdit {
    unsigned magic;
    wchar_t *text;   /* NUL-terminated */
    int len;         /* chars, excluding NUL */
    int cap;         /* allocated chars, excluding NUL slot */
    int selStart;
    int selEnd;
} FakeEdit;

static FakeEdit *FE(HWND hwnd)
{
    FakeEdit *e = (FakeEdit *)hwnd;
    if (!e || e->magic != FAKEEDIT_MAGIC) {
        fprintf(stderr, "fakeedit: HWND %p is not a fake edit control\n",
                (void *)hwnd);
        abort();
    }
    return e;
}

static void FE_Reserve(FakeEdit *e, int chars)
{
    int newCap;
    wchar_t *nt;
    if (chars <= e->cap) return;
    newCap = e->cap < 64 ? 64 : e->cap;
    while (newCap < chars) newCap *= 2;
    nt = (wchar_t *)realloc(e->text, ((size_t)newCap + 1) * sizeof(wchar_t));
    if (!nt) { fprintf(stderr, "fakeedit: out of memory\n"); abort(); }
    e->text = nt;
    e->cap = newCap;
}

HWND FakeEdit_Create(void)
{
    FakeEdit *e = (FakeEdit *)calloc(1, sizeof(FakeEdit));
    if (!e) { fprintf(stderr, "fakeedit: out of memory\n"); abort(); }
    e->magic = FAKEEDIT_MAGIC;
    FE_Reserve(e, 16);
    e->text[0] = 0;
    return (HWND)e;
}

void FakeEdit_Destroy(HWND hwnd)
{
    FakeEdit *e = FE(hwnd);
    free(e->text);
    e->magic = 0;
    free(e);
}

const wchar_t *FakeEdit_Text(HWND hwnd) { return FE(hwnd)->text; }

void FakeEdit_GetSel(HWND hwnd, int *outStart, int *outEnd)
{
    FakeEdit *e = FE(hwnd);
    if (outStart) *outStart = e->selStart;
    if (outEnd) *outEnd = e->selEnd;
}

int FakeEdit_Len(HWND hwnd) { return FE(hwnd)->len; }

int FakeEdit_GetText(HWND hwnd, wchar_t *buf, int maxChars)
{
    FakeEdit *e = FE(hwnd);
    int n;
    if (!buf || maxChars <= 0) return 0;
    n = e->len;
    if (n > maxChars - 1) n = maxChars - 1;
    memcpy(buf, e->text, (size_t)n * sizeof(wchar_t));
    buf[n] = 0;
    return n;
}

void FakeEdit_SetText(HWND hwnd, const wchar_t *text)
{
    FakeEdit *e = FE(hwnd);
    int n = lstrlenW(text);
    FE_Reserve(e, n);
    if (n > 0) memcpy(e->text, text, (size_t)n * sizeof(wchar_t));
    e->text[n] = 0;
    e->len = n;
    e->selStart = 0; /* real EDIT resets selection on SetWindowText */
    e->selEnd = 0;
}

static int FE_Clamp(FakeEdit *e, long v)
{
    if (v < 0) return e->len; /* lParam == -1 means "to end" */
    if (v > e->len) return e->len;
    return (int)v;
}

static void FE_ReplaceSel(FakeEdit *e, const wchar_t *ins)
{
    int insLen = ins ? lstrlenW(ins) : 0;
    int s = e->selStart, t = e->selEnd;
    int tail, newLen;
    if (s > t) { int tmp = s; s = t; t = tmp; }
    tail = e->len - t;
    newLen = s + insLen + tail;
    FE_Reserve(e, newLen);
    /* Move tail first (may overlap), then drop in the insertion. */
    memmove(e->text + s + insLen, e->text + t, (size_t)tail * sizeof(wchar_t));
    if (insLen > 0) memcpy(e->text + s, ins, (size_t)insLen * sizeof(wchar_t));
    e->text[newLen] = 0;
    e->len = newLen;
    e->selStart = s + insLen; /* caret lands after inserted text */
    e->selEnd = e->selStart;
}

LRESULT FakeEdit_SendMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    FakeEdit *e = FE(hwnd);

    switch (msg) {
    case EM_SETSEL:
        if ((long)wParam == -1) {
            /* Deselect: collapse at current caret end. */
            e->selStart = e->selEnd;
        } else {
            e->selStart = FE_Clamp(e, (long)wParam);
            e->selEnd = FE_Clamp(e, (long)lParam);
        }
        return 0;

    case EM_GETSEL:
        if (wParam) *(DWORD *)wParam = (DWORD)e->selStart;
        if (lParam) *(DWORD *)lParam = (DWORD)e->selEnd;
        return (LRESULT)(((unsigned long)(e->selEnd & 0xFFFF) << 16) |
                         (unsigned long)(e->selStart & 0xFFFF));

    case EM_REPLACESEL:
        /* wParam = fUndo flag on real control; the model ignores it. */
        FE_ReplaceSel(e, (const wchar_t *)lParam);
        return 0;

    case EM_SCROLLCARET:
        return 0; /* no viewport in the model */

    default:
        fprintf(stderr,
                "fakeedit: message 0x%04X not modeled. If a core module "
                "legitimately needs it, extend fakeedit.c and document the "
                "CE semantics; line-layout messages stay device-only.\n",
                (unsigned)msg);
        abort();
    }
}
