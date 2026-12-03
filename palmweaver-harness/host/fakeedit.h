/*
 * fakeedit.h - Minimal in-memory model of the CE EDIT control.
 *
 * Implements ONLY the message subset the portable core actually uses:
 *   EM_GETSEL, EM_SETSEL, EM_SCROLLCARET (no-op), EM_REPLACESEL
 * plus the GetWindowText* / SetWindowText family (routed via hostshim).
 *
 * Anything else aborts with a named message. This is deliberate: the
 * fake is an executable record of which EDIT semantics the core relies
 * on. Line-layout behavior (EM_LINEINDEX over wrapped visual lines,
 * EM_GETLINE quirks) is explicitly NOT modeled -- that stays in the
 * on-device test column. Resist the urge to "fill in" messages here;
 * extend only when a core module legitimately needs one, and document
 * the CE semantics being modeled when you do.
 *
 * Modeled semantics (matched to Win32/CE EDIT behavior):
 *   - EM_SETSEL: wParam==-1 collapses selection at the current caret;
 *     lParam==-1 extends to end of text; positions are clamped to length.
 *   - EM_REPLACESEL: replaces [selStart, selEnd) with the given text and
 *     leaves an empty selection at the end of the inserted text.
 *   - EM_GETSEL: fills optional WPARAM/LPARAM out-pointers and returns
 *     start/end packed in the low/high words.
 *   - SetWindowText: resets selection to 0,0.
 */
#ifndef FAKEEDIT_H
#define FAKEEDIT_H

#include "hostshim.h"

HWND FakeEdit_Create(void);
void FakeEdit_Destroy(HWND hwnd);

/* Test-side inspection helpers */
const wchar_t *FakeEdit_Text(HWND hwnd);   /* NUL-terminated internal buffer */
void FakeEdit_GetSel(HWND hwnd, int *outStart, int *outEnd);

/* Routed entry points (called by hostshim; tests may also call directly) */
LRESULT FakeEdit_SendMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
int     FakeEdit_Len(HWND hwnd);
int     FakeEdit_GetText(HWND hwnd, wchar_t *buf, int maxChars);
void    FakeEdit_SetText(HWND hwnd, const wchar_t *text);

#endif /* FAKEEDIT_H */
