/*
 * optdlg.c - The Options window. See optdlg.h.
 *
 * Controls are driven with GetDlgItem + plain messages (BM_*, EM_*,
 * Get/SetWindowTextW, EnableWindow), as finddlg.c does.
 */
#include <windows.h>
#include "optdlg.h"
#include "pwutil.h"
#include "resource.h"

#ifndef BST_UNCHECKED
#define BST_UNCHECKED 0
#endif
#ifndef BST_CHECKED
#define BST_CHECKED   1
#endif

/* Unverified in CE 2.0's headers (no other CE project here uses them);
 * the standard values, so a missing definition can't stop the build. */
#ifndef SYMBOL_CHARSET
#define SYMBOL_CHARSET     2        /* LOGFONT lfCharSet of symbol fonts */
#endif
#ifndef CB_FINDSTRINGEXACT
#define CB_FINDSTRINGEXACT 0x0158   /* combo box: find an item by its text */
#endif

#define NUM_CHARS 16   /* number boxes: 3 digits fit; room for junk to refuse */

static struct {
    HWND owner;
    PwOptions *o;
} O;

static void CenterOnOwner(HWND dlg)
{
    RECT o, d;
    int w, h;

    GetWindowRect(O.owner, &o);
    GetWindowRect(dlg, &d);
    w = d.right - d.left;
    h = d.bottom - d.top;
    MoveWindow(dlg, o.left + (o.right - o.left - w) / 2,
               o.top + (o.bottom - o.top - h) / 2, w, h, FALSE);
}

/* EnumFontFamiliesW: each family once, symbol fonts (Wingdings...) left
 * out: they can't show text. */
static int CALLBACK AddFace(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{
    HWND box = (HWND)lp;

    (void)tm;
    (void)type;
    if (lf->lfCharSet == SYMBOL_CHARSET || lf->lfFaceName[0] == L'@') return 1;
    if (SendMessageW(box, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)lf->lfFaceName) == CB_ERR) {
        SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)lf->lfFaceName);
    }
    return 1;
}

static void FillFonts(HWND dlg)
{
    HWND face = GetDlgItem(dlg, IDC_OPT_FONTFACE), size = GetDlgItem(dlg, IDC_OPT_FONTSIZE);
    HDC dc = GetDC(dlg);
    wchar_t t[12];
    int i, sel;

    if (dc) {
        EnumFontFamiliesW(dc, NULL, (FONTENUMPROC)AddFace, (LPARAM)face);
        ReleaseDC(dlg, dc);
    }
    /* The current face is always there to keep, even if the list failed. */
    sel = (int)SendMessageW(face, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)O.o->fontFace);
    if (sel == CB_ERR) sel = (int)SendMessageW(face, CB_ADDSTRING, 0, (LPARAM)O.o->fontFace);
    SendMessageW(face, CB_SETCURSEL, (WPARAM)sel, 0);

    for (i = 0; i < O.o->nSizes; i++) {
        Pw_FormatInt(O.o->sizes[i], t, 12);
        SendMessageW(size, CB_ADDSTRING, 0, (LPARAM)t);
    }
    sel = Pw_IndexInList(O.o->sizes, O.o->nSizes, O.o->fontSize);
    if (sel >= 0) SendMessageW(size, CB_SETCURSEL, (WPARAM)sel, 0);
}

static int Checked(HWND dlg, int id)
{
    return SendMessageW(GetDlgItem(dlg, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static void SetNumber(HWND dlg, int id, int value)
{
    wchar_t t[NUM_CHARS];
    HWND box = GetDlgItem(dlg, id);

    wsprintfW(t, L"%d", value);
    SendMessageW(box, EM_LIMITTEXT, 3, 0);
    SetWindowTextW(box, t);
}

/* The width only matters for spaces: greyed while Tab types a tab. */
static void SyncTabWidth(HWND dlg)
{
    EnableWindow(GetDlgItem(dlg, IDC_OPT_TABSIZE), Checked(dlg, IDC_OPT_SPACES));
}

/*
 * Read box `id` as a number in [lo, hi]. ES_NUMBER doesn't reliably filter
 * on CE, so parse strictly; on failure say so and focus the box.
 */
static int ReadNumber(HWND dlg, int id, int lo, int hi, const wchar_t *what, int *out)
{
    wchar_t t[NUM_CHARS], m[96];
    HWND box = GetDlgItem(dlg, id);

    GetWindowTextW(box, t, NUM_CHARS);
    if (Pw_ParseInt(t, lo, hi, out) == PW_OK) return 1;
    wsprintfW(m, L"%s must be a number from %d to %d.", what, lo, hi);
    MessageBoxW(dlg, m, L"Options", MB_OK | MB_ICONEXCLAMATION);
    SetFocus(box);
    SendMessageW(box, EM_SETSEL, 0, -1);
    return 0;
}

/* OK: check everything before changing anything. */
static int Accept(HWND dlg)
{
    int useTabs = !Checked(dlg, IDC_OPT_SPACES);
    int tabSize = O.o->tabSize, colLimit, i;

    if (!useTabs && !ReadNumber(dlg, IDC_OPT_TABSIZE, 1, 8, L"Tab width", &tabSize)) return 0;
    if (!ReadNumber(dlg, IDC_OPT_COLUMNS, 20, 200, L"Reflow width", &colLimit)) return 0;
    O.o->useTabs = useTabs;
    O.o->tabSize = tabSize;
    O.o->colLimit = colLimit;
    O.o->hideTaskbar = Checked(dlg, IDC_OPT_HIDETASKBAR);
    i = (int)SendMessageW(GetDlgItem(dlg, IDC_OPT_FONTFACE), CB_GETCURSEL, 0, 0);
    if (i != CB_ERR &&
        SendMessageW(GetDlgItem(dlg, IDC_OPT_FONTFACE), CB_GETLBTEXTLEN, (WPARAM)i, 0) < LF_FACESIZE) {
        SendMessageW(GetDlgItem(dlg, IDC_OPT_FONTFACE), CB_GETLBTEXT, (WPARAM)i, (LPARAM)O.o->fontFace);
    }
    i = (int)SendMessageW(GetDlgItem(dlg, IDC_OPT_FONTSIZE), CB_GETCURSEL, 0, 0);
    if (i >= 0 && i < O.o->nSizes) O.o->fontSize = O.o->sizes[i];
    return 1;
}

static int ConfirmReset(HWND dlg)
{
    return MessageBoxW(dlg,
        L"Reset every setting to its default?\n\n"
        L"This includes Word Wrap, Line Numbers, Inverse Colors, the "
        L"status bar, the last folder used and Recent Files, as well as "
        L"these options.",
        L"Reset All", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

static BOOL CALLBACK OptProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        CenterOnOwner(dlg);
        SendMessageW(GetDlgItem(dlg, O.o->useTabs ? IDC_OPT_TABS : IDC_OPT_SPACES),
                     BM_SETCHECK, BST_CHECKED, 0);
        SetNumber(dlg, IDC_OPT_TABSIZE, O.o->tabSize);
        SetNumber(dlg, IDC_OPT_COLUMNS, O.o->colLimit);
        SendMessageW(GetDlgItem(dlg, IDC_OPT_HIDETASKBAR), BM_SETCHECK,
                     O.o->hideTaskbar ? BST_CHECKED : BST_UNCHECKED, 0);
        SyncTabWidth(dlg);
        FillFonts(dlg);
        SetFocus(GetDlgItem(dlg, O.o->useTabs ? IDC_OPT_TABS : IDC_OPT_SPACES));
        return FALSE;   /* focus set above */
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_OPT_TABS:
        case IDC_OPT_SPACES:
            SyncTabWidth(dlg);
            return TRUE;
        case IDC_OPT_RESET:
            if (ConfirmReset(dlg)) EndDialog(dlg, OPT_RESET);
            return TRUE;
        case IDOK:
            if (Accept(dlg)) EndDialog(dlg, OPT_OK);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, OPT_CANCEL);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, OPT_CANCEL);
        return TRUE;
    }
    return FALSE;
}

int Opt_Show(HWND owner, HINSTANCE inst, PwOptions *o)
{
    int r;

    O.owner = owner;
    O.o = o;
    r = (int)DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_OPTIONS), owner, (DLGPROC)OptProc, 0);
    O.o = NULL;
    return (r == OPT_OK || r == OPT_RESET) ? r : OPT_CANCEL;   /* -1: couldn't open */
}
