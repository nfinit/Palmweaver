/*
 * optdlg.c - The Options window. See optdlg.h.
 *
 * Controls are driven with GetDlgItem + plain messages (BM_*, EM_*, CB_*,
 * TCM_*, Get/SetWindowTextW), as finddlg.c does. The pages are one
 * dialog: the tab strip shows one page's controls and hides the others'
 * (ShowPage, by the ID blocks in resource.h).
 */
#include <windows.h>
#include <commctrl.h>
#include "optdlg.h"
#include "pwutil.h"
#include "quicknote.h"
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
#ifndef TMPF_FIXED_PITCH
#define TMPF_FIXED_PITCH   0x01     /* tmPitchAndFamily: SET means VARIABLE pitch */
#endif
#ifndef CB_FINDSTRINGEXACT
#define CB_FINDSTRINGEXACT 0x0158   /* combo box: find an item by its text */
#endif

#define NUM_CHARS 16   /* number boxes: 3 digits fit; room for junk to refuse */
#define OPT_PAGES 3    /* Editor, Display, Quick Note (IDC_OPT_PAGE0 blocks) */
#define QN_TEXT_CHARS (MAX_PATH + 40)   /* "Folder: " + a folder path */

static const wchar_t *const g_pageNames[OPT_PAGES] = { L"Editor", L"Display", L"Quick Note" };

static struct {
    HWND owner;
    PwOptions *o;
    int done;     /* the loop in Opt_Show stops */
    int result;   /* OPT_OK, OPT_RESET or OPT_CANCEL */
} O;

static void OptEnd(int result)
{
    O.result = result;
    O.done = 1;
}

static int Checked(HWND dlg, int id);
static void ShowPage(HWND dlg, int page);

static void CenterOnOwner(HWND dlg)
{
    RECT o, d;
    int w, h, x, y;

    GetWindowRect(O.owner, &o);
    GetWindowRect(dlg, &d);
    w = d.right - d.left;
    h = d.bottom - d.top;
    x = o.left + (o.right - o.left - w) / 2;
    y = o.top + (o.bottom - o.top - h) / 2;
    if (x < 0) x = 0;   /* taller or wider than its owner: keep the top */
    if (y < 0) y = 0;   /* left corner (caption, tabs) on the screen */
    MoveWindow(dlg, x, y, w, h, FALSE);
}

typedef struct FaceList {
    HWND box;
    int fixedOnly;
} FaceList;

/* EnumFontFamiliesW: each family once, symbol fonts (Wingdings...) left
 * out: they can't show text. With "fixed-width only", proportional ones
 * are left out too: TMPF_FIXED_PITCH set means variable pitch (its name
 * says the opposite; it is the documented test). */
static int CALLBACK AddFace(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{
    FaceList *fl = (FaceList *)lp;
    HWND box = fl->box;

    (void)type;
    if (lf->lfCharSet == SYMBOL_CHARSET || lf->lfFaceName[0] == L'@') return 1;
    if (fl->fixedOnly && (tm->tmPitchAndFamily & TMPF_FIXED_PITCH)) return 1;
    if (SendMessageW(box, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)lf->lfFaceName) == CB_ERR) {
        SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)lf->lfFaceName);
    }
    return 1;
}

/*
 * (Re)fill the font list, keeping `keep` selected. It stays in the list
 * even when the filter would leave it out (or listing failed), so
 * ticking "fixed-width only" never changes the font by itself.
 */
static void FillFaces(HWND dlg, const wchar_t *keep)
{
    HWND face = GetDlgItem(dlg, IDC_OPT_FONTFACE);
    HDC dc = GetDC(dlg);
    FaceList fl;
    int sel;

    SendMessageW(face, CB_RESETCONTENT, 0, 0);
    fl.box = face;
    fl.fixedOnly = Checked(dlg, IDC_OPT_FIXEDONLY);
    if (dc) {
        EnumFontFamiliesW(dc, NULL, (FONTENUMPROC)AddFace, (LPARAM)&fl);
        ReleaseDC(dlg, dc);
    }
    sel = (int)SendMessageW(face, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)keep);
    if (sel == CB_ERR) sel = (int)SendMessageW(face, CB_ADDSTRING, 0, (LPARAM)keep);
    SendMessageW(face, CB_SETCURSEL, (WPARAM)sel, 0);
}

/* The face chosen in the list now, into out (LF_FACESIZE chars); out is
 * left alone if nothing is chosen. */
static void ChosenFace(HWND dlg, wchar_t *out)
{
    HWND face = GetDlgItem(dlg, IDC_OPT_FONTFACE);
    int i = (int)SendMessageW(face, CB_GETCURSEL, 0, 0);

    if (i != CB_ERR && SendMessageW(face, CB_GETLBTEXTLEN, (WPARAM)i, 0) < LF_FACESIZE) {
        SendMessageW(face, CB_GETLBTEXT, (WPARAM)i, (LPARAM)out);
    }
}

static void FillFonts(HWND dlg)
{
    HWND size = GetDlgItem(dlg, IDC_OPT_FONTSIZE);
    wchar_t t[12];
    int i, sel;

    SendMessageW(GetDlgItem(dlg, IDC_OPT_FIXEDONLY), BM_SETCHECK,
                 O.o->fixedOnly ? BST_CHECKED : BST_UNCHECKED, 0);
    FillFaces(dlg, O.o->fontFace);

    for (i = 0; i < O.o->nSizes; i++) {
        Pw_FormatInt(O.o->sizes[i], t, 12);
        SendMessageW(size, CB_ADDSTRING, 0, (LPARAM)t);
    }
    sel = Pw_IndexInList(O.o->sizes, O.o->nSizes, O.o->fontSize);
    if (sel >= 0) SendMessageW(size, CB_SETCURSEL, (WPARAM)sel, 0);
}

/* The page a control is on (by its ID), or -1 for one on every page. */
static int PageOf(int id)
{
    if (id < IDC_OPT_PAGE0 || id >= IDC_OPT_PAGE0 + OPT_PAGES * OPT_PAGE_IDS) return -1;
    return (id - IDC_OPT_PAGE0) / OPT_PAGE_IDS;
}

/* Show page `page`'s controls, hide the others', and select its tab. */
static void ShowPage(HWND dlg, int page)
{
    HWND c;
    int p;

    for (c = GetWindow(dlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        p = PageOf(GetDlgCtrlID(c));
        if (p >= 0) ShowWindow(c, p == page ? SW_SHOW : SW_HIDE);
    }
    SendMessageW(GetDlgItem(dlg, IDC_OPT_PAGES), TCM_SETCURSEL, (WPARAM)page, 0);
}

/* Ctrl+Tab (dir 1) / Ctrl+Shift+Tab (-1): the next or previous page, with
 * focus on its first control (WIG 95 ch. 7, tabs). */
static void NextPage(HWND dlg, int dir)
{
    HWND c;
    int page = (int)SendMessageW(GetDlgItem(dlg, IDC_OPT_PAGES), TCM_GETCURSEL, 0, 0);

    page = (page + dir + OPT_PAGES) % OPT_PAGES;
    ShowPage(dlg, page);
    for (c = GetWindow(dlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        if (PageOf(GetDlgCtrlID(c)) == page && IsWindowEnabled(c) &&
                (GetWindowLong(c, GWL_STYLE) & WS_TABSTOP)) {
            SetFocus(c);
            return;
        }
    }
    SetFocus(GetDlgItem(dlg, IDC_OPT_PAGES));
}

static void AddPages(HWND dlg)
{
    HWND tabs = GetDlgItem(dlg, IDC_OPT_PAGES);
    TCITEMW t;
    int i;

    for (i = 0; i < OPT_PAGES; i++) {
        t.mask = TCIF_TEXT;   /* only pszText is read */
        t.pszText = (wchar_t *)g_pageNames[i];
        SendMessageW(tabs, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&t);
    }
}

/* ---- Quick Note page (shared with Manage Quick Notes: optdlg.h) ------ */

/* The choice shown in the list: a card index, OPT_QN_DEVICE or _MISSING. */
static int ShownPlace(HWND dlg)
{
    HWND box = GetDlgItem(dlg, IDC_OPT_QNPLACE);
    int i = (int)SendMessageW(box, CB_GETCURSEL, 0, 0);

    if (i == CB_ERR) return OPT_QN_DEVICE;
    return (int)SendMessageW(box, CB_GETITEMDATA, (WPARAM)i, 0);
}

/* The path box's text in stored form, into out (MAX_PATH chars); 0 if
 * it isn't a usable path (out is then ""). */
static int TypedPath(HWND dlg, wchar_t *out)
{
    static wchar_t typed[MAX_PATH];   /* modal: one at a time */

    GetWindowTextW(GetDlgItem(dlg, IDC_OPT_QNPATH), typed, MAX_PATH);
    return QNote_NormalizePath(typed, out, MAX_PATH) == PW_OK;
}

/* Under the boxes: the folder the volume and path shown mean. */
void Opt_QnShowFolder(HWND dlg)
{
    static wchar_t t[QN_TEXT_CHARS], name[MAX_PATH], path[MAX_PATH], folder[MAX_PATH];
    HWND box = GetDlgItem(dlg, IDC_OPT_QNPLACE);
    int i = (int)SendMessageW(box, CB_GETCURSEL, 0, 0);
    int place = ShownPlace(dlg);
    const wchar_t *card = NULL;

    folder[0] = 0;
    if (place >= 0 && i != CB_ERR &&
        SendMessageW(box, CB_GETLBTEXTLEN, (WPARAM)i, 0) < MAX_PATH) {
        SendMessageW(box, CB_GETLBTEXT, (WPARAM)i, (LPARAM)name);
        card = name;
    }
    if (TypedPath(dlg, path)) QNote_Folder(card, path, folder, MAX_PATH);   /* "" if too long */
    Pw_StrCopy(t, QN_TEXT_CHARS, L"Folder: ");   /* the list says when the card isn't in */
    Pw_StrAppend(t, QN_TEXT_CHARS, folder[0] ? folder : L"(not a valid path)");
    SetWindowTextW(GetDlgItem(dlg, IDC_OPT_QNFOLDER), t);
}

static void AddPlace(HWND box, const wchar_t *text, int place, int chosen)
{
    int i = (int)SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)text);

    if (i == CB_ERR || i == CB_ERRSPACE) return;
    SendMessageW(box, CB_SETITEMDATA, (WPARAM)i, (LPARAM)place);
    if (place == chosen) SendMessageW(box, CB_SETCURSEL, (WPARAM)i, 0);
}

/* Device memory, the cards that are in, and the chosen card if it isn't. */
void Opt_QnFill(HWND dlg, const PwQnChoice *q)
{
    HWND box = GetDlgItem(dlg, IDC_OPT_QNPLACE);
    HWND path = GetDlgItem(dlg, IDC_OPT_QNPATH);
    int i;

    SendMessageW(path, EM_LIMITTEXT, MAX_PATH - 1, 0);
    SetWindowTextW(path, q->path);   /* before Opt_QnShowFolder reads it */
    AddPlace(box, L"Device memory", OPT_QN_DEVICE, q->place);
    for (i = 0; i < q->nCards && i < OPT_MAX_CARDS; i++) {
        if (q->cards[i] && q->cards[i][0]) AddPlace(box, q->cards[i], i, q->place);
    }
    if (q->place == OPT_QN_MISSING) {
        AddPlace(box, L"Preferred card (not inserted)", OPT_QN_MISSING, q->place);
    }
    if (SendMessageW(box, CB_GETCURSEL, 0, 0) == CB_ERR) SendMessageW(box, CB_SETCURSEL, 0, 0);
    Opt_QnShowFolder(dlg);
}

/* The choice into q: place, and card for a card (from the list's own copy
 * of its name), and path. 0 if the path isn't usable or a card's name is
 * too long (can't be); nothing is said. */
int Opt_QnTake(HWND dlg, PwQnChoice *q)
{
    HWND box = GetDlgItem(dlg, IDC_OPT_QNPLACE);
    int i = (int)SendMessageW(box, CB_GETCURSEL, 0, 0);
    int place = ShownPlace(dlg);

    if (!TypedPath(dlg, q->path)) return 0;
    q->card[0] = 0;
    if (place >= 0) {
        if (i == CB_ERR || SendMessageW(box, CB_GETLBTEXTLEN, (WPARAM)i, 0) >= MAX_PATH) return 0;
        SendMessageW(box, CB_GETLBTEXT, (WPARAM)i, (LPARAM)q->card);
    }
    q->place = place;
    return 1;
}

/* After Opt_QnTake refused the path (its page showing): why, and the box. */
void Opt_QnSayBadPath(HWND dlg, const wchar_t *title)
{
    HWND box = GetDlgItem(dlg, IDC_OPT_QNPATH);

    MessageBoxW(dlg, L"The note path must name a folder, such as \\My Documents\\Notes.\n\n"
                     L"A folder name cannot end with a period or contain any of the "
                     L"following characters:\n: * ? \" < > |",
                title, MB_OK | MB_ICONEXCLAMATION);
    SetFocus(box);
    SendMessageW(box, EM_SETSEL, 0, -1);
}

/* Options' use: the page shown and the reason given when it's refused. */
static int TakePlace(HWND dlg)
{
    if (Opt_QnTake(dlg, &O.o->qn)) return 1;
    ShowPage(dlg, PageOf(IDC_OPT_QNPATH));
    Opt_QnSayBadPath(dlg, L"Options");
    return 0;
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
    wsprintfW(m, L"Type a %s from %d to %d.", what, lo, hi);
    ShowPage(dlg, PageOf(id));   /* the box may be on another page */
    MessageBoxW(dlg, m, L"Options", MB_OK | MB_ICONEXCLAMATION);
    SetFocus(box);
    SendMessageW(box, EM_SETSEL, 0, -1);
    return 0;
}

/* OK: check everything before changing anything. */
static int Accept(HWND dlg)
{
    int useTabs = !Checked(dlg, IDC_OPT_SPACES);
    int tabSize, colLimit, i;

    if (!ReadNumber(dlg, IDC_OPT_TABSIZE, 1, 8, L"tab width", &tabSize)) return 0;
    if (!ReadNumber(dlg, IDC_OPT_COLUMNS, 20, 200, L"reflow width", &colLimit)) return 0;
    if (!TakePlace(dlg)) return 0;
    O.o->useTabs = useTabs;
    O.o->tabSize = tabSize;
    O.o->colLimit = colLimit;
    O.o->autoWrap = Checked(dlg, IDC_OPT_AUTOWRAP);
    O.o->hideTaskbar = Checked(dlg, IDC_OPT_HIDETASKBAR);
    O.o->textStatus = Checked(dlg, IDC_OPT_TEXTSTATUS);
    O.o->lineReverse = Checked(dlg, IDC_OPT_LINEREVERSE);
    O.o->fullPaths = Checked(dlg, IDC_OPT_FULLPATHS);
    O.o->fixedOnly = Checked(dlg, IDC_OPT_FIXEDONLY);
    O.o->newlineMode = Checked(dlg, IDC_OPT_NLCRLF) ? OPT_NL_CRLF :
                       Checked(dlg, IDC_OPT_NLLF) ? OPT_NL_LF :
                       Checked(dlg, IDC_OPT_NLCR) ? OPT_NL_CR : OPT_NL_AUTO;
    ChosenFace(dlg, O.o->fontFace);
    i = (int)SendMessageW(GetDlgItem(dlg, IDC_OPT_FONTSIZE), CB_GETCURSEL, 0, 0);
    if (i >= 0 && i < O.o->nSizes) O.o->fontSize = O.o->sizes[i];
    return 1;
}

static int ConfirmReset(HWND dlg)
{
    return MessageBoxW(dlg,
        L"Reset every setting to its default?\n\n"
        L"This includes Word Wrap, Line Numbers, Inverse Colors, the "
        L"theme, the status bar, the last folder used and Recent Files, "
        L"as well as these options.",
        L"Reset All", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2) == IDYES;
}

static BOOL CALLBACK OptProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG:
        CenterOnOwner(dlg);
        AddPages(dlg);
        SendMessageW(GetDlgItem(dlg, O.o->useTabs ? IDC_OPT_TABS : IDC_OPT_SPACES),
                     BM_SETCHECK, BST_CHECKED, 0);
        SetNumber(dlg, IDC_OPT_TABSIZE, O.o->tabSize);
        SetNumber(dlg, IDC_OPT_COLUMNS, O.o->colLimit);
        SendMessageW(GetDlgItem(dlg, IDC_OPT_AUTOWRAP), BM_SETCHECK,
                     O.o->autoWrap ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(dlg, IDC_OPT_HIDETASKBAR), BM_SETCHECK,
                     O.o->hideTaskbar ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(dlg, IDC_OPT_TEXTSTATUS), BM_SETCHECK,
                     O.o->textStatus ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(dlg, IDC_OPT_LINEREVERSE), BM_SETCHECK,
                     O.o->lineReverse ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(GetDlgItem(dlg, IDC_OPT_LINEREVERSE), O.o->textStatus);
        SendMessageW(GetDlgItem(dlg, IDC_OPT_FULLPATHS), BM_SETCHECK,
                     O.o->fullPaths ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(dlg, O.o->newlineMode == OPT_NL_CRLF ? IDC_OPT_NLCRLF :
                                     O.o->newlineMode == OPT_NL_LF ? IDC_OPT_NLLF :
                                     O.o->newlineMode == OPT_NL_CR ? IDC_OPT_NLCR : IDC_OPT_NLAUTO),
                     BM_SETCHECK, BST_CHECKED, 0);
        FillFonts(dlg);
        Opt_QnFill(dlg, &O.o->qn);
        ShowPage(dlg, 0);
        SetFocus(GetDlgItem(dlg, O.o->useTabs ? IDC_OPT_TABS : IDC_OPT_SPACES));
        return FALSE;   /* focus set above */
    case WM_NOTIFY:
        if (((NMHDR *)lp)->idFrom == IDC_OPT_PAGES && ((NMHDR *)lp)->code == TCN_SELCHANGE) {
            ShowPage(dlg, (int)SendMessageW(GetDlgItem(dlg, IDC_OPT_PAGES), TCM_GETCURSEL, 0, 0));
            return TRUE;
        }
        break;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_OPT_QNPLACE:
            if (HIWORD(wp) == CBN_SELCHANGE) Opt_QnShowFolder(dlg);
            return TRUE;
        case IDC_OPT_QNPATH:
            if (HIWORD(wp) == EN_CHANGE) Opt_QnShowFolder(dlg);
            return TRUE;
        case IDC_OPT_TEXTSTATUS:   /* reverse video means nothing without the line */
            EnableWindow(GetDlgItem(dlg, IDC_OPT_LINEREVERSE), Checked(dlg, IDC_OPT_TEXTSTATUS));
            return TRUE;
        case IDC_OPT_FIXEDONLY: {
            wchar_t keep[LF_FACESIZE];

            keep[0] = 0;
            ChosenFace(dlg, keep);
            FillFaces(dlg, keep[0] ? keep : O.o->fontFace);
            return TRUE;
        }
        case IDC_OPT_RESET:
            if (ConfirmReset(dlg)) OptEnd(OPT_RESET);
            return TRUE;
        case IDOK:
            if (Accept(dlg)) OptEnd(OPT_OK);
            return TRUE;
        case IDCANCEL:
            OptEnd(OPT_CANCEL);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        OptEnd(OPT_CANCEL);
        return TRUE;
    }
    return FALSE;
}

/* Modal, with its own loop rather than DialogBox: the dialog manager
 * would take Ctrl+Tab as Tab, so the loop catches it first. WM_QUIT is
 * posted again for the main loop. The owner is enabled before the dialog
 * goes, so activation returns to it. */
int Opt_Show(HWND owner, HINSTANCE inst, PwOptions *o)
{
    HWND dlg;
    MSG msg;
    BOOL got;

    O.owner = owner;
    O.o = o;
    O.done = 0;
    O.result = OPT_CANCEL;
    dlg = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_OPTIONS), owner, (DLGPROC)OptProc, 0);
    if (!dlg) {
        O.o = NULL;
        return OPT_CANCEL;   /* couldn't open */
    }
    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    while (!O.done) {
        got = GetMessageW(&msg, NULL, 0, 0);
        if (got == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (got < 0) break;
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB &&
                GetKeyState(VK_CONTROL) < 0 && (msg.hwnd == dlg || IsChild(dlg, msg.hwnd))) {
            NextPage(dlg, GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
            continue;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    DestroyWindow(dlg);
    O.o = NULL;
    return O.result;
}
