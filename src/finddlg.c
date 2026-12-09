/*
 * finddlg.c - Find, Find Next, Replace and Go to Line. See finddlg.h.
 *
 * Dialog controls are driven with GetDlgItem + plain messages (BM_*,
 * EM_*, Get/SetWindowTextW), the subset 2089's CE port used on the 620LX.
 */
#include <windows.h>
#include "finddlg.h"
#include "search.h"
#include "view.h"
#include "resource.h"

/* Standard values, in case the CE 2.0 headers lack them. */
#ifndef BST_UNCHECKED
#define BST_UNCHECKED 0
#endif
#ifndef BST_CHECKED
#define BST_CHECKED   1
#endif

#define FIND_CHARS  128      /* each box holds 127 characters (as 0.3) + NUL */
#define BUSY_CHARS  65536    /* above this, say "Searching..." first */
#define MSG_LEN     200      /* status messages built here */

static struct {
    HWND owner;
    HINSTANCE inst;
    PwDoc *doc;
    PwHistory *hist;
    void (*message)(const wchar_t *text);
    wchar_t find[FIND_CHARS];
    wchar_t repl[FIND_CHARS];
    int matchCase;
    HWND replace;    /* the modeless Replace dialog, or NULL */
    void (*activated)(int active, HWND w);   /* Find_SetActivateHook */
    int goLine;      /* Go to Line's answer, 0-based */
} F;

/* ---- helpers ---------------------------------------------------------- */

static void Say(const wchar_t *text)
{
    if (F.message) F.message(text);
}

/* A replace that did not happen: a box, not the status bar (it may be
 * hidden). Nothing was changed. */
static void NoMemoryToReplace(void)
{
    MessageBoxW(F.replace ? F.replace : F.owner,
                L"Not enough memory to replace. Save your work, close other programs, "
                L"and then try again.", L"Replace", MB_OK | MB_ICONERROR);
}

/* Long searches block for a moment on the SH3: say so first. */
static void Busy(const wchar_t *text)
{
    if (Doc_Length(F.doc) > BUSY_CHARS) Say(text);
}

/* "<lead> "<search text>"" */
static void SayWithText(const wchar_t *lead)
{
    wchar_t m[MSG_LEN];

    Pw_StrCopy(m, MSG_LEN, lead);
    Pw_StrAppend(m, MSG_LEN, L" \"");
    Pw_StrAppend(m, MSG_LEN, F.find);
    Pw_StrAppend(m, MSG_LEN, L"\"");
    Say(m);
}

/* Screen y where the Replace dialog starts (the view keeps matches above
 * it), or 0 when it isn't open. */
static int ReplaceTop(void)
{
    RECT r;

    if (!F.replace || !GetWindowRect(F.replace, &r)) return 0;
    return r.top;
}

static void CenterOnOwner(HWND dlg)
{
    RECT o, d;
    int w, h, x, y;

    GetWindowRect(F.owner, &o);
    GetWindowRect(dlg, &d);
    w = d.right - d.left;
    h = d.bottom - d.top;
    x = o.left + (o.right - o.left - w) / 2;
    y = o.top + (o.bottom - o.top - h) / 2;
    if (x < 0) x = 0;   /* larger than the window: keep the caption on */
    if (y < 0) y = 0;   /* the screen */
    MoveWindow(dlg, x, y, w, h, FALSE);
}

/* Replace sits at the bottom right of the text, left of the scrollbar,
 * so matches can be shown above it. */
static void PlaceReplace(HWND dlg)
{
    RECT v, d;
    int w, h, x, y;

    GetWindowRect(View_Hwnd(), &v);
    GetWindowRect(dlg, &d);
    w = d.right - d.left;
    h = d.bottom - d.top;
    x = v.right - w;
    y = v.bottom - h;
    if (x < v.left) x = v.left;
    if (y < v.top) y = v.top;
    MoveWindow(dlg, x, y, w, h, FALSE);
}

/* ---- searching -------------------------------------------------------- */

static int Flags(void)
{
    return F.matchCase ? PW_FIND_MATCHCASE : 0;
}

/* Find Next starts just after the selection's start: a selected match is
 * passed over, and with no selection a match at the caret is found. */
static int NextFrom(void)
{
    int s, e;

    View_GetSel(&s, &e);
    return (s != e) ? s + 1 : s;
}

/* Does the search text match the document at pos? */
static int MatchesAt(int pos)
{
    int i, n = lstrlenW(F.find);
    wchar_t a, b;

    if (n == 0 || pos < 0 || pos > Doc_Length(F.doc) - n) return 0;
    for (i = 0; i < n; i++) {
        a = Doc_CharAt(F.doc, pos + i);
        b = F.find[i];
        if (!F.matchCase) {
            a = Pw_FoldCase(a);
            b = Pw_FoldCase(b);
        }
        if (a != b) return 0;
    }
    return 1;
}

/* Search forward from `from`, continuing from the top. */
static int Locate(int from, int *pos, int *wrapped)
{
    int n = lstrlenW(F.find);

    if (n == 0) return 0;
    Busy(L"Searching...");
    return Search_Find(F.doc, F.find, n, from, Flags() | PW_FIND_WRAP, pos, wrapped);
}

static int FindAndShow(int from)
{
    int pos, wrapped;

    if (!Locate(from, &pos, &wrapped)) {
        SayWithText(L"Not found:");
        return 0;
    }
    View_Reveal(pos, pos + lstrlenW(F.find), ReplaceTop());
    Say(wrapped ? L"Found (continued from the top)" : L"Found");
    return 1;
}

static void ReplaceOne(void)
{
    int s, e, pos, wrapped;
    int n = (int)lstrlenW(F.find), m = (int)lstrlenW(F.repl);   /* CE: unsigned */

    View_GetSel(&s, &e);
    if (e - s != n || !MatchesAt(s)) {
        /* Not on a match: show the next one first (press again to
         * replace it). 0.3's large-file mode replaced unseen; not here. */
        if (FindAndShow(NextFrom())) Say(L"Found (Replace again to replace it)");
        return;
    }
    View_DocWillChange();
    if (Hist_Edit(F.hist, F.doc, s, e, F.repl, m, HIST_OTHER, s, e) != PW_OK) {
        NoMemoryToReplace();
        return;
    }
    View_DocChanged(s + m, s + m);
    if (Locate(s + m, &pos, &wrapped)) {
        View_Reveal(pos, pos + n, ReplaceTop());
        Say(wrapped ? L"Replaced (next match from the top)"
                    : L"Replaced (next match selected)");
    } else {
        Say(L"Replaced (no more matches)");
    }
}

static void ReplaceAll(void)
{
    wchar_t m[MSG_LEN];
    int s, e, st, count = 0;

    Busy(L"Replacing...");
    View_GetSel(&s, &e);
    View_DocWillChange();
    st = Search_ReplaceAll(F.hist, F.doc, F.find, lstrlenW(F.find),
                           F.repl, lstrlenW(F.repl), Flags(), s, e, &count);
    if (count > 0) {
        if (s > Doc_Length(F.doc)) s = Doc_Length(F.doc);
        View_DocChanged(s, s);
    }
    if (st == PW_ENOMEM) {
        NoMemoryToReplace();
        return;
    }
    if (count == 0) {
        SayWithText(L"Not found:");
        return;
    }
    wsprintfW(m, count == 1 ? L"Replaced 1 match" : L"Replaced %d matches", count);
    /* Too big for the undo budget: made, but history was dropped. The
     * view's box says so too; this keeps it in the status bar's record. */
    if (!Hist_CanUndo(F.hist)) Pw_StrAppend(m, MSG_LEN, L" (too large to undo)");
    Say(m);
}

/* ---- dialog fields ---------------------------------------------------- */

/* The search box starts with the selection if it is short and on one
 * line, else with the last search. */
static void FillFind(HWND dlg)
{
    wchar_t t[FIND_CHARS];
    int s, e, i, n;
    HWND box = GetDlgItem(dlg, IDC_FIND_TEXT);

    SendMessageW(box, EM_LIMITTEXT, FIND_CHARS - 1, 0);
    View_GetSel(&s, &e);
    n = e - s;
    if (n > 0 && n < FIND_CHARS && Doc_GetText(F.doc, s, n, t) == PW_OK) {
        t[n] = 0;
        for (i = 0; i < n && t[i] != L'\n'; i++) {}
        if (i == n) Pw_StrCopy(F.find, FIND_CHARS, t);
    }
    SetWindowTextW(box, F.find);
    SendMessageW(GetDlgItem(dlg, IDC_MATCHCASE), BM_SETCHECK,
                 F.matchCase ? BST_CHECKED : BST_UNCHECKED, 0);
    SetFocus(box);
    SendMessageW(box, EM_SETSEL, 0, -1);
}

/* The search buttons, dimmed while "Find what:" is empty. */
static void EnableSearch(HWND dlg)
{
    int on = GetWindowTextLengthW(GetDlgItem(dlg, IDC_FIND_TEXT)) > 0;
    HWND b;

    EnableWindow(GetDlgItem(dlg, IDOK), on);
    if ((b = GetDlgItem(dlg, IDC_REPLACE)) != NULL) EnableWindow(b, on);
    if ((b = GetDlgItem(dlg, IDC_REPLACEALL)) != NULL) EnableWindow(b, on);
}

/* Read the boxes back. 0 (and focus on the search box) if it is empty. */
static int ReadFields(HWND dlg, int withReplace)
{
    GetWindowTextW(GetDlgItem(dlg, IDC_FIND_TEXT), F.find, FIND_CHARS);
    if (withReplace) GetWindowTextW(GetDlgItem(dlg, IDC_REPLACE_TEXT), F.repl, FIND_CHARS);
    F.matchCase = (SendMessageW(GetDlgItem(dlg, IDC_MATCHCASE), BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (F.find[0]) return 1;
    SetFocus(GetDlgItem(dlg, IDC_FIND_TEXT));
    return 0;
}

/* ---- Find ------------------------------------------------------------- */

static BOOL CALLBACK FindProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        CenterOnOwner(dlg);
        FillFind(dlg);
        EnableSearch(dlg);
        return FALSE;   /* focus set by FillFind */
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_FIND_TEXT && HIWORD(wp) == EN_CHANGE) {
            EnableSearch(dlg);
            return TRUE;
        }
        if (LOWORD(wp) == IDOK) {
            if (ReadFields(dlg, 0)) EndDialog(dlg, 1);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

void Find_ShowFind(void)
{
    int r;

    if (F.replace) {   /* Replace is open: it has a search box already */
        SetFocus(GetDlgItem(F.replace, IDC_FIND_TEXT));
        return;
    }
    r = (int)DialogBoxParamW(F.inst, MAKEINTRESOURCEW(IDD_FIND), F.owner, (DLGPROC)FindProc, 0);
    SetFocus(View_Hwnd());
    if (r == 1) FindAndShow(NextFrom());
}

void Find_Next(void)
{
    if (!F.find[0]) {
        Find_ShowFind();
        return;
    }
    FindAndShow(NextFrom());
}

/* ---- Replace (modeless) ----------------------------------------------- */

static BOOL CALLBACK ReplaceProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ACTIVATE:
        if (F.activated) {
            if (LOWORD(wp) == WA_INACTIVE) F.activated(0, (HWND)lp);
            else F.activated(1, dlg);
        }
        break;
    case WM_INITDIALOG:
        PlaceReplace(dlg);
        FillFind(dlg);
        SendMessageW(GetDlgItem(dlg, IDC_REPLACE_TEXT), EM_LIMITTEXT, FIND_CHARS - 1, 0);
        SetWindowTextW(GetDlgItem(dlg, IDC_REPLACE_TEXT), F.repl);
        EnableSearch(dlg);
        return FALSE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_FIND_TEXT:
            if (HIWORD(wp) == EN_CHANGE) EnableSearch(dlg);
            return TRUE;
        case IDOK:   /* Find Next; also Enter */
            if (ReadFields(dlg, 1)) FindAndShow(NextFrom());
            return TRUE;
        case IDC_REPLACE:
            if (ReadFields(dlg, 1)) ReplaceOne();
            return TRUE;
        case IDC_REPLACEALL:
            if (ReadFields(dlg, 1)) ReplaceAll();
            return TRUE;
        case IDCANCEL:   /* Esc */
            Find_Close();
            return TRUE;
        }
        break;
    case WM_CLOSE:
        Find_Close();
        return TRUE;
    case WM_DESTROY:
        F.replace = NULL;
        break;
    }
    return FALSE;
}

void Find_ShowReplace(void)
{
    HWND dlg;

    if (F.replace) {
        FillFind(F.replace);   /* take a new selection; focus the search box */
        return;
    }
    dlg = CreateDialogParamW(F.inst, MAKEINTRESOURCEW(IDD_REPLACE), F.owner,
                             (DLGPROC)ReplaceProc, 0);
    if (!dlg) {
        Say(L"Could not open the Replace dialog box");
        return;
    }
    F.replace = dlg;
    ShowWindow(dlg, SW_SHOW);
    /* Focus the search box once visible. (The 0.4.0.19 "opens unfocused"
     * bug was Command() in main.c focusing the view after every command;
     * Replace now returns before that.) */
    SetFocus(GetDlgItem(dlg, IDC_FIND_TEXT));
    SendMessageW(GetDlgItem(dlg, IDC_FIND_TEXT), EM_SETSEL, 0, -1);
}

void Find_Close(void)
{
    HWND dlg = F.replace;

    if (!dlg) return;
    F.replace = NULL;
    DestroyWindow(dlg);
    if (View_Hwnd()) SetFocus(View_Hwnd());
}

int Find_IsReplace(HWND w)
{
    return F.replace && w && (w == F.replace || IsChild(F.replace, w));
}

void Find_SetActivateHook(void (*hook)(int active, HWND w))
{
    F.activated = hook;
}

int Find_DialogMessage(MSG *msg)
{
    return F.replace && IsDialogMessageW(F.replace, msg);
}

/* ---- Go to Line ------------------------------------------------------- */

static BOOL CALLBACK GoToProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    wchar_t t[48];
    int s, e, n, lines = Doc_LineCount(F.doc);
    HWND box = GetDlgItem(dlg, IDC_LINE);

    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        CenterOnOwner(dlg);
        wsprintfW(t, L"&Line (1-%d):", lines);
        SetWindowTextW(GetDlgItem(dlg, IDC_LINE_LABEL), t);
        View_GetSel(&s, &e);
        wsprintfW(t, L"%d", Doc_LineFromPos(F.doc, e) + 1);
        SendMessageW(box, EM_LIMITTEXT, 10, 0);
        SetWindowTextW(box, t);
        SetFocus(box);
        SendMessageW(box, EM_SETSEL, 0, -1);
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            /* ES_NUMBER doesn't reliably filter on CE: parse strictly.
             * Past the end goes to the last line (as 0.3). */
            GetWindowTextW(box, t, 48);
            if (Pw_ParseInt(t, 1, 0x7FFFFFFF, &n) != PW_OK) {
                wsprintfW(t, L"Type a line number from 1 to %d.", lines);
                MessageBoxW(dlg, t, L"Go to Line", MB_OK | MB_ICONEXCLAMATION);
                SetFocus(box);
                SendMessageW(box, EM_SETSEL, 0, -1);
                return TRUE;
            }
            F.goLine = (n > lines ? lines : n) - 1;
            EndDialog(dlg, 1);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

void Find_ShowGoTo(void)
{
    int r, p;

    r = (int)DialogBoxParamW(F.inst, MAKEINTRESOURCEW(IDD_GOTO), F.owner, (DLGPROC)GoToProc, 0);
    SetFocus(View_Hwnd());
    if (r != 1) return;
    p = Doc_LineStart(F.doc, F.goLine);
    View_Reveal(p, p, ReplaceTop());
}

/* ---- setup ------------------------------------------------------------ */

void Find_Init(HWND owner, HINSTANCE inst, PwDoc *doc, PwHistory *hist,
               void (*message)(const wchar_t *text))
{
    F.owner = owner;
    F.inst = inst;
    F.doc = doc;
    F.hist = hist;
    F.message = message;
    F.find[0] = 0;
    F.repl[0] = 0;
    F.matchCase = 0;
    F.replace = NULL;
    F.goLine = 0;
}
