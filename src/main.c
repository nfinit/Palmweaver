/*
 * Palmweaver - Text Editor for Windows CE
 * main.c - WinMain, the main window, menus, file commands, status bar.
 *
 * 0.4.0.1: the first build of the 0.4 rewrite. Scope (PLAN.md): main
 * window, command bar and menus, the EDIT view onto document slices,
 * observed undo/redo, open/save keeping each file's encoding and newline
 * style (with safe save), and the status bar.
 *
 * App state lives in one struct (A). The document (PwDoc) owns the text;
 * the view (view.c) shows it; the history (PwHistory) owns undo and the
 * saved/dirty state. Nothing here keeps its own copy of any of those.
 */
#include <windows.h>
#include <commctrl.h>
#include "main.h"
#include "resource.h"
#include "doc.h"
#include "history.h"
#include "textio.h"
#include "view.h"
#include "fileio.h"
#include "filepicker.h"
#include "finddlg.h"
#include "settings.h"
#include "regstore.h"
#include "editops.h"
#include "optdlg.h"
#include "recent.h"
#include "cmdline.h"
#include "quicknote.h"
#include "qnstore.h"
#include "mergedlg.h"
#include "qnmerge.h"

/* Constants older CE SDK headers may lack (0.3 and 2089). */
#ifndef ICON_SMALL
#define ICON_SMALL 0
#endif
#ifndef SWP_FRAMECHANGED
#define SWP_FRAMECHANGED 0x0020
#endif
#ifndef KEYEVENTF_SILENT
#define KEYEVENTF_SILENT 0x0004   /* CE: no key click (CE 2.0 winuser.h) */
#endif

#define FONT_DEFAULT_FACE L"Courier New"
#define FONT_DEFAULT_SIZE 14           /* px cell height, as 0.3 */
#define FONT_FAILED   0                /* ApplyFont results */
#define FONT_OK       1
#define FONT_FALLBACK 2                /* the face wasn't installed: Courier New */
#define APP_CLASS      L"PalmweaverMain"
#define APP_NAME       L"Palmweaver"
#define HIST_MAX_STEPS 200
#define HIST_MAX_BYTES (256L * 1024L)   /* undo memory budget */
#define MSG_CHARS      160
#define MSG_TIMER_ID   1
#define MSG_TIMEOUT_MS 3000            /* temporary messages clear after this */
#define MSG_TIMING_MS  15000           /* ...or this, while Show Timing is on */
#define MSG_PAD        10              /* px of the message part that text can't use (borders, margins) */
#define LINE_PAD       4               /* status line: px before and after its text */
#define LINE_GAP       16              /* status line: px at least between its halves */
#define LINE_TIMER_ID  2               /* status line: repaint once typing pauses */
#define LINE_DELAY_MS  200             /* ... this long after the last change */
#define LINE_STALE_MS  1000            /* ... or at once if it hasn't been this long */
#define FIT_CHARS      (MAX_PATH + 4)  /* a path shortened by Pw_FitPath */
#define PWM_CHECKFRONT (WM_USER + 1)   /* full screen: who is in front now? */
#define PWM_RELAYOUT   (WM_USER + 2)   /* Layout() once the current message is done */
#define PWM_PROBLEM    (WM_USER + 3)   /* a view problem's message box, after the edit */
/* Quick Note windows find each other with these (sent between processes,
 * to windows of APP_CLASS only). Not 0.3's numbers (WM_APP + 0x46/0x47),
 * so a 0.3 window never answers. */
#define PWM_QN_QUERY    (WM_APP + 0x50)   /* "are you the Quick Note window?" */
#define PWM_QN_ACTIVATE (WM_APP + 0x51)   /* "bring today's note up" */
#define PWM_NOTE_QUERY  (WM_APP + 0x52)   /* "have you a note open?" (Merge Quick Notes) */
#define QN_ANSWER       0x514E            /* PWM_QN_QUERY's yes ('QN') */
#define QN_START_MS     5000              /* a second Ctrl+Q this soon waits for the first */
#define TASKBAR_CLASS  L"HHTaskBar"    /* the H/PC taskbar (V03_LESSONS) */
#define THEME_COUNT    4               /* View > Theme: Default, Green, Amber, Blue */
#define COLOR_MAX      0xFFFFFF        /* a COLORREF, saved as a number */
#ifndef CLR_INVALID
#define CLR_INVALID    0xFFFFFFFF      /* GetNearestColor's failure value (standard) */
#endif

HINSTANCE g_hInst;

static struct {
    HWND main;
    HWND cmdbar;
    WNDPROC cmdbarProc;       /* the command bar's own procedure (CmdBarProc) */
    HWND status;
    HFONT font;
    PwDoc doc;
    PwHistory hist;
    wchar_t path[MAX_PATH];   /* "" = untitled */
    int encoding;             /* PW_ENC_* to save with */
    int newline;              /* PW_NL_* to save with */
    int newlineMode;          /* Options > Line endings: OPT_NL_* */
    int wrap;                 /* saved settings: see g_settings */
    int showStatus;
    int lineNums;
    int scrollbars;           /* View > Scrollbars */
    wchar_t fontFace[LF_FACESIZE];   /* the editor font (Options) */
    int fontSize;             /* its cell height in px: one of g_fontSizes */
    int fixedOnly;            /* Options lists fixed-width fonts only */
    int inverse;              /* View > Inverse Colors */
    int showGuide;            /* View > Reflow Indicator (at colLimit; "Column Indicator" until 0.4.0.91) */
    int autoWrap;             /* Options > Editor: auto-wrap while typing (at colLimit) */
    COLORREF colGuide;        /* its colour as shown (ApplyColors) */
    int theme;                /* View > Theme: 0 = Default (system colours) */
    int themedSel;            /* View > Theme > Themed Selection */
    int colorScreen;          /* more than 4 bits a pixel: themes offered */
    int colorsSet;            /* ApplyColors has run: colText/colBack are real */
    COLORREF colText;         /* the editor's colours as shown (ApplyColors) */
    COLORREF colBack;
    int selFlag;              /* saved as SelColorsSet: originals saved, ours maybe on */
    int selOrig[2];           /* the system's highlight colours (COLORREFs) */
    int selOn;                /* our selection colours are in place now */
    COLORREF selCur[2];       /* ... these ones */
    int selMenu;              /* a menu is open: system colours for it */
    int hideTaskbar;          /* full screen hides the taskbar (Options) */
    int taskbarFlag;          /* saved as TaskbarHidden while we hide it */
    int useTabs;              /* Tab types a tab (1) or spaces (0) */
    int tabSize;              /* ... that many columns per stop */
    int colLimit;             /* Reflow wraps here */
    wchar_t lastDir[MAX_PATH];
    int quickNote;            /* this is the Quick Note window (/quicknote) */
    DWORD qnStarted;          /* when Ctrl+Q started a Quick Note process; 0 = not */
    wchar_t qnCard[QNOTE_ID_CAP];   /* QuickNoteCard: "" none yet, "memory", or a card's ID */
    wchar_t qnPath[MAX_PATH];       /* QuickNotePath: the notes folder inside the volume */
    wchar_t recent[PW_RECENT_MAX][MAX_PATH];   /* File > Recent Files, newest first */
    HMENU recentMenu;         /* its popup as built (see RecentMenu) */
    unsigned long recentHash; /* the list the popup shows (RecentHash) */
    int recentShown;          /* 0 until the popup has been filled */
    int fullscreen;           /* View > Full Screen: never saved (owner) */
    int fsHint;               /* full screen: status up just for the entry hint */
    int textStatus;           /* Options: full screen shows the status as a line in
                               * the editor's font, not the bar (FullScreenStatus) */
    int lineReverse;          /* Options: that line in reverse video (FullScreenStatusReverse) */
    int fullPaths;            /* Options: Recent Files and the save prompt show full paths */
    RECT lineRect;            /* the status line's strip; empty when not shown */
    DWORD linePainted;        /* GetTickCount of its last paint */
    wchar_t lineParts[3][MSG_CHARS];   /* the status bar's three texts, for the line */
    wchar_t lineShort[64];    /* part 1 without the char count (narrow screens) */
    int taskbarHidden;        /* we have the taskbar hidden right now */
    int fsSized;              /* full screen resized the window (taskbar mode) */
    RECT normalRect;          /* the window before full screen took it */
    int altUsed;              /* an Alt shortcut ran: swallow the Alt release */
    int fsMenu;               /* full screen: command bar shown for a menu */
    int timing;               /* Debug > Show Timing (always 0 without debug tools) */
    wchar_t msg[MSG_CHARS];   /* temporary status message, "" = none */
    int msgPartW;             /* the status bar's message part, px (Layout) */
    int msgSelStart;          /* selection when it was shown: moving it */
    int msgSelEnd;            /*   clears the message */
    int lastDirty;            /* -1 = title not set yet */
    int problems;             /* PROBLEM_* bits posted, box not shown yet */
    wchar_t statusCache[3][64];
} A;

/*
 * Saved settings (settings.h): one row each. Loaded before the window is
 * made; each saved when it changes (SaveSetting). Value names are 0.3's.
 */
static const PwSetting g_settings[] = {
    { L"WordWrap",      PW_SET_BOOL, 1, 0, 1, &A.wrap,       NULL, 0, NULL },
    /* Off out of the box, as Notepad (owner, 2026-12-09, 0.4.0.102; the
     * full-screen text status line too, 0.4.0.103) */
    { L"ShowStatusBar", PW_SET_BOOL, 0, 0, 1, &A.showStatus, NULL, 0, NULL },   /* full screen too: 0.4.0.112 */
    { L"ShowLineNums",  PW_SET_BOOL, 0, 0, 1, &A.lineNums,   NULL, 0, NULL },
    { L"ShowScrollbars", PW_SET_BOOL, 1, 0, 1, &A.scrollbars, NULL, 0, NULL },
    { L"FontFace",      PW_SET_STR,  0, 0, 0, NULL, A.fontFace, LF_FACESIZE, FONT_DEFAULT_FACE },
    { L"FontSize",      PW_SET_INT, FONT_DEFAULT_SIZE, 8, 24, &A.fontSize, NULL, 0, NULL },
    { L"FixedFontsOnly", PW_SET_BOOL, 0, 0, 1, &A.fixedOnly, NULL, 0, NULL },
    { L"InverseColors", PW_SET_BOOL, 0, 0, 1, &A.inverse,    NULL, 0, NULL },
    { L"ShowColumnIndicator", PW_SET_BOOL, 0, 0, 1, &A.showGuide, NULL, 0, NULL },
    { L"AutoWrapTyping", PW_SET_BOOL, 0, 0, 1, &A.autoWrap, NULL, 0, NULL },   /* 0.3's name and default */
    { L"Theme",         PW_SET_INT,  0, 0, THEME_COUNT - 1, &A.theme, NULL, 0, NULL },
    { L"ThemedSelection", PW_SET_BOOL, 1, 0, 1, &A.themedSel, NULL, 0, NULL },
    /* Not preferences: the system's selection colours, saved before ours
     * replace them, so a start after a crash can put them back (see
     * FixSelColors). */
    { L"SelColorsSet",  PW_SET_BOOL, 0, 0, 1, &A.selFlag,    NULL, 0, NULL },
    { L"SelHighlight",  PW_SET_INT,  0, 0, COLOR_MAX, &A.selOrig[0], NULL, 0, NULL },
    { L"SelHighlightText", PW_SET_INT, 0, 0, COLOR_MAX, &A.selOrig[1], NULL, 0, NULL },
    { L"HideTaskbar",   PW_SET_BOOL, 1, 0, 1, &A.hideTaskbar, NULL, 0, NULL },
    { L"FullScreenStatus", PW_SET_BOOL, 1, 0, 1, &A.textStatus, NULL, 0, NULL },   /* only the form since 0.4.0.112 */
    { L"FullScreenStatusReverse", PW_SET_BOOL, 0, 0, 1, &A.lineReverse, NULL, 0, NULL },
    { L"FullPaths", PW_SET_BOOL, 0, 0, 1, &A.fullPaths, NULL, 0, NULL },
    /* Not a preference: set while the taskbar is hidden, so a start after
     * a crash can bring it back (see FixTaskbar). */
    { L"TaskbarHidden", PW_SET_BOOL, 0, 0, 1, &A.taskbarFlag, NULL, 0, NULL },
    { L"UseTabs",       PW_SET_BOOL, 1, 0, 1, &A.useTabs,    NULL, 0, NULL },
    { L"TabSize",       PW_SET_INT,  4, 1, 8, &A.tabSize,    NULL, 0, NULL },
    { L"ColumnLimit",   PW_SET_INT, 80, 20, 200, &A.colLimit, NULL, 0, NULL },
    { L"NewlineMode",   PW_SET_INT,  OPT_NL_AUTO, OPT_NL_AUTO, OPT_NL_CR, &A.newlineMode, NULL, 0, NULL },
    { L"LastDir",       PW_SET_STR,  0, 0, 0, NULL, A.lastDir, MAX_PATH, NULL },
    { L"QuickNoteCard", PW_SET_STR,  0, 0, 0, NULL, A.qnCard, QNOTE_ID_CAP, NULL },
    { L"QuickNotePath", PW_SET_STR,  0, 0, 0, NULL, A.qnPath, MAX_PATH, QNOTE_DEFAULT_PATH },
};
#define SETTINGS_COUNT ((int)(sizeof(g_settings) / sizeof(g_settings[0])))

/* Font sizes (px cell height, LOGFONT lfHeight > 0): Options lists them,
 * Ctrl+= / Ctrl+- step through them. 0.3 had 10/12/14/16. */
static const int g_fontSizes[] = { 8, 9, 10, 11, 12, 13, 14, 16, 18, 20, 24 };
#define FONT_SIZES ((int)(sizeof(g_fontSizes) / sizeof(g_fontSizes[0])))

/*
 * Recent Files: a table of its own, because it is read back from the
 * registry before every change. A second Palmweaver (Quick Note, later)
 * may have changed it; 0.3 kept one copy per process and the last to exit
 * won (V03_LESSONS 9).
 */
static const PwSetting g_recentSettings[PW_RECENT_MAX] = {
    { L"Recent0", PW_SET_STR, 0, 0, 0, NULL, A.recent[0], MAX_PATH, NULL },
    { L"Recent1", PW_SET_STR, 0, 0, 0, NULL, A.recent[1], MAX_PATH, NULL },
    { L"Recent2", PW_SET_STR, 0, 0, 0, NULL, A.recent[2], MAX_PATH, NULL },
    { L"Recent3", PW_SET_STR, 0, 0, 0, NULL, A.recent[3], MAX_PATH, NULL },
    { L"Recent4", PW_SET_STR, 0, 0, 0, NULL, A.recent[4], MAX_PATH, NULL },
};
static wchar_t *g_recent[PW_RECENT_MAX] = {
    A.recent[0], A.recent[1], A.recent[2], A.recent[3], A.recent[4]
};

static const wchar_t g_filter[] =
    L"Text Documents (*.txt)\0*.txt\0Markdown Documents (*.md)\0*.md\0"
    L"HTML Documents (*.htm)\0*.htm\0All Files (*.*)\0*.*\0";

/* ---- forward declarations ------------------------------------------ */

static void UpdateTitle(void);
static void UpdateStatus(void);
static void SetMsg(const wchar_t *text);
static int  LineShown(void);
static void InvalidateLine(void);
static int  LineHeight(void);
static int  LineTextWidth(const wchar_t *text);
static void PaintLine(HDC dc);
static int  Shown(HWND w);
static void FileError(int st, int saving, const wchar_t *path, const wchar_t *temp);
static void ClearMsg(void);
static int  DoSave(void);
static void Layout(void);
static void MenuBarDone(void);
static LRESULT MenuChar(WPARAM wp, LPARAM lp);
static int  ApplyFont(void);
static void SayFont(int r);
static void SelUpdate(HWND focus, int keepOn);
static void SetSelColors(int on);
static void SelMenuDone(void);
static int  ApplyEdit(int start, int end, const wchar_t *text, int len,
                      int selS, int selE, int caret);
static HWND FindQuickNote(HWND exclude);
static void ActivateQuickNote(HWND w);
static void QuickNoteHere(void);
static void DoQuickNote(void);

/* ---- shortcuts: one table for keys, menus and beep suppression ------ */

/* US-layout keys for ; and ' (0.3 used these codes); not in CE 2.0 headers. */
#ifndef VK_SEMICOLON
#define VK_SEMICOLON 0xBA
#endif
#ifndef VK_QUOTE
#define VK_QUOTE     0xDE
#endif
#ifndef VK_OEM_PLUS
#define VK_OEM_PLUS  0xBB   /* the =/+ key (US layout; 0.3 used this code) */
#endif
#ifndef VK_OEM_MINUS
#define VK_OEM_MINUS 0xBD   /* the -/_ key (US layout; 0.3 used this code) */
#endif

#define MOD_C 1   /* Ctrl */
#define MOD_S 2   /* Shift */
#define MOD_A 4   /* Alt */

typedef struct KeyBind {
    UINT vk;
    int mods;
    int cmd;
} KeyBind;

static const KeyBind g_keys[] = {
    { 'N', MOD_C, IDM_FILE_NEW },
    { 'O', MOD_C, IDM_FILE_OPEN },
    { 'S', MOD_C, IDM_FILE_SAVE },
    { 'W', MOD_C, IDM_FILE_EXIT },        /* Pocket Word's close key */
    { 'Q', MOD_C, IDM_FILE_QUICKNOTE },
    { 'Z', MOD_C, IDM_EDIT_UNDO },
    { 'Y', MOD_C, IDM_EDIT_REDO },
    { 'X', MOD_C, IDM_EDIT_CUT },
    { 'X', MOD_C | MOD_S, IDM_EDIT_CUTLINE },
    { 'C', MOD_C, IDM_EDIT_COPY },
    { 'V', MOD_C, IDM_EDIT_PASTE },
    { 'A', MOD_C, IDM_EDIT_SELECTALL },
    { 'F', MOD_C, IDM_EDIT_FIND },
    { '3', MOD_C, IDM_EDIT_FINDNEXT },
    { VK_F3, 0, IDM_EDIT_FINDNEXT },      /* for devices with F-keys */
    { 'H', MOD_C, IDM_EDIT_REPLACE },
    { 'G', MOD_C, IDM_EDIT_GOTO },
    { VK_SEMICOLON, MOD_C, IDM_EDIT_INSDATE },
    { VK_SEMICOLON, MOD_C | MOD_S, IDM_EDIT_INSDATETIME },  /* Ctrl+: */
    { VK_QUOTE, MOD_C, IDM_EDIT_INSTIME },
    { 'R', MOD_C, IDM_EDIT_INSRULE },
    { 'J', MOD_C, IDM_EDIT_REFLOW },
    { VK_OEM_PLUS, MOD_C, IDM_VIEW_FONTLARGER },
    { VK_OEM_PLUS, MOD_C | MOD_S, IDM_VIEW_FONTLARGER },   /* Ctrl++ */
    { VK_ADD, MOD_C, IDM_VIEW_FONTLARGER },                /* numpad + */
    { VK_OEM_MINUS, MOD_C, IDM_VIEW_FONTSMALLER },
    { VK_SUBTRACT, MOD_C, IDM_VIEW_FONTSMALLER },          /* numpad - */
    { '0', MOD_C, IDM_VIEW_FONTDEFAULT },
    { 'W', MOD_A, IDM_VIEW_WORDWRAP },
    { 'L', MOD_A, IDM_VIEW_LINENUMS },
    { 'I', MOD_A, IDM_VIEW_INVERSE },
    { 'R', MOD_A, IDM_VIEW_GUIDE },
    { 'B', MOD_A, IDM_VIEW_STATUSBAR },
    { 'S', MOD_A, IDM_VIEW_SCROLLBARS },
    { VK_RETURN, MOD_A, IDM_VIEW_FULLSCREEN }
};
#define NKEYS ((int)(sizeof(g_keys) / sizeof(g_keys[0])))

static int CurrentMods(UINT msg)
{
    int m = 0;
    if (GetKeyState(VK_CONTROL) < 0) m |= MOD_C;
    if (GetKeyState(VK_SHIFT) < 0) m |= MOD_S;
    if (GetKeyState(VK_MENU) < 0 || msg == WM_SYSKEYDOWN || msg == WM_SYSCHAR) m |= MOD_A;
    return m;
}

/*
 * Called by the view for every key message. Commands are POSTED, so they
 * run after the control has finished with the key (closing the app from
 * inside the control's own message would destroy it mid-message).
 */
static int AppShortcut(UINT msg, WPARAM wp)
{
    int i, mods = CurrentMods(msg);
    UINT letter;

    /* A key after a menu closed: the command bar it showed can go, and
     * themed selection come back (if WM_EXITMENULOOP didn't). */
    if (A.fsMenu) MenuBarDone();
    if (A.selMenu && msg == WM_KEYDOWN) SelMenuDone();

    /*
     * Releasing Alt opens the menu unless another key went by while it was
     * down, and the key of an Alt shortcut never reaches the system (it is
     * swallowed here), so Alt+B also opened the File menu (owner, 620LX,
     * 0.4.0.32). Swallow the release that follows a handled Alt shortcut.
     * Alt alone still opens the menu; in full screen the command bar shows
     * while it is open (MenuBarShow).
     */
    if ((msg == WM_SYSKEYUP || msg == WM_KEYUP) && wp == VK_MENU) {
        if (!A.altUsed) return 0;
        A.altUsed = 0;
        return 1;
    }
    if (msg == WM_KEYUP || msg == WM_SYSKEYUP) return 0;

    /* Esc leaves full screen (and only then means anything). */
    if (A.fullscreen && wp == VK_ESCAPE && mods == 0) {
        if (msg == WM_KEYDOWN) {
            PostMessageW(A.main, WM_COMMAND, IDM_VIEW_FULLSCREEN, 0);
            return 1;
        }
        if (msg == WM_CHAR) return 1;   /* its character: no beep */
    }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        for (i = 0; i < NKEYS; i++) {
            if (g_keys[i].vk == (UINT)wp && g_keys[i].mods == mods) {
                if (mods & MOD_A) A.altUsed = 1;
                PostMessageW(A.main, WM_COMMAND, (WPARAM)g_keys[i].cmd, 0);
                return 1;
            }
        }
        return 0;
    }
    /* The WM_CHAR/WM_SYSCHAR of a handled combination: swallow it, or the
     * EDIT control beeps (or inserts a control character). */
    if (msg == WM_CHAR && (mods & MOD_C) && wp == 0x1F) {
        return 1;   /* Ctrl+- (Ctrl+_ makes U+001F): Smaller font, no beep */
    }
    if (msg == WM_CHAR && (mods & MOD_C) && wp >= 1 && wp <= 26) {
        letter = (UINT)(L'A' + wp - 1);
    } else if (msg == WM_SYSCHAR) {
        letter = (UINT)wp;
        if (letter >= L'a' && letter <= L'z') letter -= 32;
    } else {
        return 0;
    }
    for (i = 0; i < NKEYS; i++) {
        if (g_keys[i].vk == letter && (g_keys[i].mods & ~MOD_S) == (mods & ~MOD_S)) return 1;
    }
    return 0;
}

/* ---- view hooks ------------------------------------------------------ */

static void OnTextChanged(void)
{
    /* With Show Timing on, readouts stay until replaced (or time out) so
     * they can be read off the device. */
    if (!A.timing) ClearMsg();
    UpdateTitle();
    UpdateStatus();
}

/* Called for every key and pointer message the view sees, including
 * key-ups that move nothing: only a real caret/selection move clears a
 * message (as 0.3 cleared on real key actions). */
static void OnCaretMoved(void)
{
    int s, e;

    if (A.fsMenu) MenuBarDone();   /* a tap after a menu closed */

    if (A.msg[0] && !A.timing) {
        View_GetSel(&s, &e);
        if (s != A.msgSelStart || e != A.msgSelEnd) ClearMsg();
    }
    /* Turn themed selection on once something is selected (keepOn=1 avoids
     * a 2 s SetSysColors repaint when collapsing a selection while editing). */
    SelUpdate(GetFocus(), 1);
    UpdateStatus();
}

/* "Not enough memory to <what>. Save your work, ..." in a box: an action
 * that did not happen is worth more than the status bar (it may be
 * hidden). */
static void NoMemory(const wchar_t *what)
{
    wchar_t m[160];

    Pw_StrCopy(m, 160, L"Not enough memory to ");
    Pw_StrAppend(m, 160, what);
    Pw_StrAppend(m, 160, L". Save your work, close other programs, and then try again.");
    MessageBoxW(A.main, m, APP_NAME, MB_OK | MB_ICONERROR);
}

#define PROBLEM_HISTDROP 1
#define PROBLEM_NOMEM    2

/* The view reports these mid-edit, inside the EDIT control's handling:
 * the box waits for PWM_PROBLEM, and one box per kind however many come. */
static void OnProblem(int what)
{
    int bit = (what == VIEW_PROBLEM_HISTDROP) ? PROBLEM_HISTDROP : PROBLEM_NOMEM;

    if (A.problems & bit) return;
    A.problems |= bit;
    PostMessageW(A.main, PWM_PROBLEM, 0, 0);
}

static void ShowProblems(void)
{
    int p = A.problems;

    A.problems = 0;
    if (p & PROBLEM_NOMEM) NoMemory(L"complete this edit");
    if (p & PROBLEM_HISTDROP) {
        MessageBoxW(A.main, L"The undo history was cleared because this edit is too large to undo.",
                    APP_NAME, MB_OK | MB_ICONEXCLAMATION);
    }
}

/* ---- title and status bar ------------------------------------------ */

static const wchar_t *FileName(void)
{
    const wchar_t *name = A.path, *p;

    if (!A.path[0]) return L"Untitled";
    for (p = A.path; *p; p++) {
        if (*p == L'\\') name = p + 1;
    }
    return name;
}

/* Changes worth keeping: what the title's "*" shows and what closing asks
 * about, so the two always agree. Untitled and nothing but blank space has
 * nothing to keep (owner), however it got that way (Enter, Backspace). A
 * named file emptied still counts: that is a real change to it. The blank
 * scan stops at the first other character. */
static int Unsaved(void)
{
    if (!Hist_IsDirty(&A.hist)) return 0;
    return A.path[0] || !Edit_IsBlank(&A.doc);
}

static void UpdateTitle(void)
{
    wchar_t title[MAX_PATH + 32];
    int dirty = Unsaved();

    /* Only when it changes: each SetWindowText redraws the taskbar
     * button (2089, device). */
    if (dirty == A.lastDirty) return;
    A.lastDirty = dirty;
    /* The marker goes first: the H/PC taskbar truncates long titles, and
     * "name.txt* - Palmweaver" hid it (owner, x86em, 2026-12-06). */
    Pw_StrCopy(title, MAX_PATH + 32, dirty ? L"*" : L"");
    Pw_StrAppend(title, MAX_PATH + 32, FileName());
    Pw_StrAppend(title, MAX_PATH + 32, L" - " APP_NAME);
    SetWindowTextW(A.main, title);
}

static void TitleChanged(void)
{
    A.lastDirty = -1;
    UpdateTitle();
}

/* ---- the full-screen status line ------------------------------------ */

/*
 * In full screen, with Options' "Text status line" on (FullScreenStatus,
 * the default), the status shows as one row in the editor's font and
 * colours at the bottom of the window, under a rule in the gutter
 * separator's colour: message or Ln/Col on the left, counts and encoding
 * on the right; with it off, as the status bar. Whether the status shows
 * at all is View > Status Bar (Alt+B), one setting in both modes. The main window
 * paints it (WM_PAINT); the view stops above it (Layout).
 */
static int LineShown(void)
{
    return A.fullscreen && A.textStatus && (A.showStatus || A.fsHint);
}

static void InvalidateLine(void)
{
    if (A.main && !IsRectEmpty(&A.lineRect)) InvalidateRect(A.main, &A.lineRect, FALSE);
}

/*
 * Its text changed (Ln/Col, counts: every key). A paint per key was too
 * slow on the 620LX (owner: keys queue after three words), and WM_PAINT
 * already waits for queued keys, so that alone doesn't help: the paint
 * waits for a pause in typing instead (LINE_DELAY_MS after the last
 * change; SetTimer on the same ID restarts it), but not longer than
 * LINE_STALE_MS since the last one, so it keeps up about once a second
 * through non-stop typing. Messages and layout changes paint at once.
 */
static void LineChanged(void)
{
    if (!A.main || IsRectEmpty(&A.lineRect)) return;
    if (GetTickCount() - A.linePainted >= LINE_STALE_MS ||
        !SetTimer(A.main, LINE_TIMER_ID, LINE_DELAY_MS, NULL)) {
        InvalidateLine();
    }
}

/* The line's height: the rule, a pixel above and below the text, and a
 * row of the editor's font. */
static int LineHeight(void)
{
    TEXTMETRICW tm;
    HDC dc = GetDC(A.main);
    HFONT old = NULL;
    int h = 16;

    if (!dc) return h + 3;
    if (A.font) old = (HFONT)SelectObject(dc, A.font);
    if (GetTextMetricsW(dc, &tm)) h = tm.tmHeight;
    if (old) SelectObject(dc, old);
    ReleaseDC(A.main, dc);
    return h + 3;
}

/* text's width in px in the editor's font (0 if it can't be measured). */
static int LineTextWidth(const wchar_t *text)
{
    SIZE sz;
    HDC dc = GetDC(A.main);
    HFONT old = NULL;
    int w = 0;

    if (!dc) return 0;
    if (A.font) old = (HFONT)SelectObject(dc, A.font);
    if (GetTextExtentPoint32W(dc, text, lstrlenW(text), &sz)) w = sz.cx;
    if (old) SelectObject(dc, old);
    ReleaseDC(A.main, dc);
    return w;
}

/* Pw_FirstFit's question for the right half: does it fit in room px? */
typedef struct LineFit {
    HDC dc;
    int room;
    int width;   /* out: the last text's width (-1 if it couldn't be measured) */
} LineFit;

static int LineFits(void *ctx, const wchar_t *s)
{
    LineFit *f = (LineFit *)ctx;
    SIZE sz;

    if (!GetTextExtentPoint32W(f->dc, s, lstrlenW(s), &sz)) {
        f->width = -1;
        return 1;   /* can't tell: as is */
    }
    f->width = sz.cx;
    return sz.cx <= f->room;
}

/*
 * Draw the line into dc (the main window's). The right half drops what
 * the room can't take: first the char count, then the line count, then
 * the encoding; the left half is cut at the right half's start.
 */
static void PaintLine(HDC dc)
{
    static wchar_t full[MSG_CHARS + 8], mid[80];   /* one paint at a time */
    const wchar_t *left = A.lineParts[0];
    const wchar_t *right[4];
    RECT r = A.lineRect, band;
    COLORREF fg, bg;
    LineFit f;
    HFONT old = NULL;
    SIZE sz;
    int i, n, x, y;

    if (IsRectEmpty(&r)) return;
    A.linePainted = GetTickCount();
    if (A.font) old = (HFONT)SelectObject(dc, A.font);

    /* Reverse video swaps the editor's colours; its top row is then a
     * gap in the background colour, not the rule (the bar marks it). */
    fg = A.lineReverse ? A.colBack : A.colText;
    bg = A.lineReverse ? A.colText : A.colBack;
    band = r;   /* the rule: a solid fill */
    band.bottom = band.top + 1;
    SetBkColor(dc, A.lineReverse ? A.colBack : View_RuleColor());
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &band, L"", 0, NULL);
    band.top = band.bottom;
    band.bottom = r.bottom;

    Pw_StrCopy(full, MSG_CHARS + 8, A.lineParts[1]);
    Pw_StrAppend(full, MSG_CHARS + 8, L"   ");
    Pw_StrAppend(full, MSG_CHARS + 8, A.lineParts[2]);
    Pw_StrCopy(mid, 80, A.lineShort);
    Pw_StrAppend(mid, 80, L"   ");
    Pw_StrAppend(mid, 80, A.lineParts[2]);
    right[0] = full;
    right[1] = mid;
    right[2] = A.lineParts[2];
    right[3] = L"";
    f.dc = dc;
    f.room = r.right - 2 * LINE_PAD - LINE_GAP;
    f.width = 0;
    if (GetTextExtentPoint32W(dc, left, lstrlenW(left), &sz)) f.room -= sz.cx;
    i = Pw_FirstFit(right, 4, LineFits, &f);
    if (i == 3) f.width = 0;   /* the fallback isn't measured: "" */

    /* Two opaque draws cover the band: the right half (with the gap
     * before it) and the left half, cut where the gap starts. */
    SetTextColor(dc, fg);
    SetBkColor(dc, bg);
    y = band.top + 1;
    x = r.right - LINE_PAD;
    n = (i >= 0) ? lstrlenW(right[i]) : 0;
    if (n > 0 && f.width < 0 &&   /* the fits() call couldn't measure it */
        GetTextExtentPoint32W(dc, right[i], n, &sz)) {
        f.width = sz.cx;
    }
    if (n > 0 && f.width > 0) x -= f.width + LINE_GAP;
    if (x < LINE_PAD) x = LINE_PAD;
    band.left = x;
    ExtTextOutW(dc, x + (n > 0 ? LINE_GAP : 0), y, ETO_OPAQUE | ETO_CLIPPED, &band,
                n > 0 ? right[i] : L"", n > 0 ? n : 0, NULL);
    band.left = r.left;
    band.right = x;
    ExtTextOutW(dc, LINE_PAD, y, ETO_OPAQUE | ETO_CLIPPED, &band, left, lstrlenW(left), NULL);
    if (old) SelectObject(dc, old);
}

static void SetPart(int part, const wchar_t *text)
{
    if (lstrcmpW(A.lineParts[part], text) != 0) {   /* the line shows them too */
        Pw_StrCopy(A.lineParts[part], MSG_CHARS, text);
        LineChanged();
    }
    /* A hidden bar (full screen) gets nothing: Layout resets the cache
     * and sends it all when it shows again. */
    if (!A.status || !Shown(A.status)) return;
    if (lstrcmpW(A.statusCache[part], text) == 0) return;
    Pw_StrCopy(A.statusCache[part], 64, text);
    SendMessageW(A.status, SB_SETTEXTW, (WPARAM)part, (LPARAM)text);
}

static const wchar_t *EncodingName(int enc)
{
    switch (enc) {
    case PW_ENC_UTF16LE: return L"UTF-16";
    case PW_ENC_UTF8BOM: return L"UTF-8 BOM";
    case PW_ENC_UTF8:    return L"UTF-8";
    case PW_ENC_ACP:     return L"ANSI";
    }
    return L"?";
}

static const wchar_t *NewlineName(int nl)
{
    switch (nl) {
    case PW_NL_CRLF: return L"CRLF";
    case PW_NL_LF:   return L"LF";
    case PW_NL_CR:   return L"CR";
    }
    return L"?";
}

/* Col counts tabs to their stops, so it matches the reflow indicator and
 * auto-wrap (owner, 0.4.0.114). That reads the line up to the caret on
 * every move; past this many characters (a file with no line breaks is
 * one line) Col counts characters instead. 4096 is a long paragraph,
 * read in about 2 ms on a 40 MHz SH3 (estimate). */
#define COL_READ_MAX 4096

static void UpdateStatus(void)
{
    wchar_t buf[64];
    int s, e, line, col;

    if (!A.status) return;
    if (A.msg[0]) {
        SetPart(0, A.msg);
    } else {
        View_GetSel(&s, &e);
        line = Doc_LineFromPos(&A.doc, e);
        col = Edit_Column(&A.doc, e, A.tabSize, COL_READ_MAX);
        wsprintfW(buf, L"Ln %d, Col %d", line + 1, col + 1);
        SetPart(0, buf);
    }
    wsprintfW(A.lineShort, L"%d line%s",
              Doc_LineCount(&A.doc), Doc_LineCount(&A.doc) == 1 ? L"" : L"s");
    wsprintfW(buf, L"%d line%s, %d char%s",
              Doc_LineCount(&A.doc), Doc_LineCount(&A.doc) == 1 ? L"" : L"s",
              Doc_Length(&A.doc), Doc_Length(&A.doc) == 1 ? L"" : L"s");
    SetPart(1, buf);
    wsprintfW(buf, L"%s %s", EncodingName(A.encoding), NewlineName(A.newline));
    SetPart(2, buf);
}

/*
 * A temporary message in the status bar's first part. It clears on the
 * first of: the text changing, the caret or selection moving, a command,
 * or MSG_TIMEOUT_MS passing. 0.4.0.2 cleared only on the next command, so
 * "Nothing to undo" stayed up while typing (owner, x86em).
 */
static void SetMsg(const wchar_t *text)
{
    Pw_StrCopy(A.msg, MSG_CHARS, text ? text : L"");
    View_GetSel(&A.msgSelStart, &A.msgSelEnd);
    if (A.main) {
        KillTimer(A.main, MSG_TIMER_ID);
        if (A.msg[0]) SetTimer(A.main, MSG_TIMER_ID,
                               A.timing ? MSG_TIMING_MS : MSG_TIMEOUT_MS, NULL);
    }
    UpdateStatus();
    if (A.status) UpdateWindow(A.status);
    if (LineShown()) {   /* now, not after a pause: before a long job starts */
        KillTimer(A.main, LINE_TIMER_ID);
        InvalidateLine();
        UpdateWindow(A.main);
    }
}

static void ClearMsg(void)
{
    if (!A.msg[0]) return;
    A.msg[0] = 0;
    if (A.main) KillTimer(A.main, MSG_TIMER_ID);
    UpdateStatus();
    if (A.fsHint) {   /* the full-screen hint is gone: so is its line or bar */
        A.fsHint = 0;
        /* Posted: this can run inside the view's text-changed hook, which
         * is no time to resize the control. */
        if (A.main) PostMessageW(A.main, PWM_RELAYOUT, 0, 0);
    }
}

/* SetPathMsg's question to Pw_FitPath: does before + path + after fit? */
typedef struct MsgFit {
    const wchar_t *before;
    const wchar_t *after;
    HDC dc;          /* the status bar's, with its font */
    int width;       /* px available */
} MsgFit;

static int MsgFits(void *ctx, const wchar_t *path)
{
    MsgFit *f = (MsgFit *)ctx;
    wchar_t m[MSG_CHARS];
    SIZE sz;

    Pw_StrCopy(m, MSG_CHARS, f->before);
    if (!Pw_StrAppend(m, MSG_CHARS, path) || !Pw_StrAppend(m, MSG_CHARS, f->after)) return 0;
    if (!GetTextExtentPoint32W(f->dc, m, lstrlenW(m), &sz)) return 1;   /* can't tell: as is */
    return sz.cx <= f->width;
}

/*
 * The message before + path + after, the path shortened to fit the
 * status bar ("\My Documents\...\notes.txt": Pw_FitPath), measured in
 * the bar's own font. Without a status bar to measure, the whole path.
 */
static void SetPathMsg(const wchar_t *before, const wchar_t *path, const wchar_t *after)
{
    MsgFit f;
    wchar_t p[FIT_CHARS], m[MSG_CHARS];
    HFONT font, old = NULL;
    HWND w;

    f.before = before;
    f.after = after;
    f.width = A.msgPartW - MSG_PAD;
    w = LineShown() ? A.main : A.status;   /* measured where it will show */
    f.dc = (w && f.width > 0) ? GetDC(w) : NULL;
    if (f.dc) {
        font = (w == A.main) ? A.font : (HFONT)SendMessageW(A.status, WM_GETFONT, 0, 0);
        if (font) old = (HFONT)SelectObject(f.dc, font);
    }
    if (Pw_FitPath(path, f.dc ? MsgFits : NULL, &f, p, FIT_CHARS) < 0) {
        Pw_StrCopy(p, FIT_CHARS, path);
    }
    if (f.dc) {
        if (old) SelectObject(f.dc, old);
        ReleaseDC(w, f.dc);
    }
    Pw_StrCopy(m, MSG_CHARS, before);
    Pw_StrAppend(m, MSG_CHARS, p);
    Pw_StrAppend(m, MSG_CHARS, after);
    SetMsg(m);
}

/* " (1.4 s)" for a duration in ms, into t (TOOK_CHARS). */
#define TOOK_CHARS 24
static void Took(DWORD ms, wchar_t *t)
{
    wchar_t d[16];

    Pw_FormatMs(ms > 0x7FFFFFFFUL ? 0x7FFFFFFF : (int)ms, d, 16);
    Pw_StrCopy(t, TOOK_CHARS, L" (");
    Pw_StrAppend(t, TOOK_CHARS, d);
    Pw_StrAppend(t, TOOK_CHARS, L")");
}

/* ---- documents ------------------------------------------------------- */

/* Ask to save a changed document. 1 = go ahead, 0 = cancelled. */
static int PromptSave(void)
{
    wchar_t q[MAX_PATH + 48];
    int r;

    if (!Unsaved()) return 1;
    Pw_StrCopy(q, MAX_PATH + 48, L"Save changes to ");
    Pw_StrAppend(q, MAX_PATH + 48, A.fullPaths && A.path[0] ? A.path : FileName());
    Pw_StrAppend(q, MAX_PATH + 48, L"?");
    r = MessageBoxW(A.main, q, APP_NAME, MB_YESNOCANCEL | MB_ICONEXCLAMATION);
    if (r == IDYES) return DoSave();
    /* Only a No may discard: with too little memory for the box it
     * returns 0, and nobody was asked (review, 0.4.0.106). */
    return r == IDNO;
}

/* Line endings (optdlg.h): what Options forces (PW_NL_*), 0 for Auto... */
static int ForcedNewline(void)
{
    if (A.newlineMode == OPT_NL_CRLF) return PW_NL_CRLF;
    if (A.newlineMode == OPT_NL_LF) return PW_NL_LF;
    if (A.newlineMode == OPT_NL_CR) return PW_NL_CR;
    return 0;
}

/* ...and what a new document gets: CRLF unless another style is forced. */
static int NewFileNewline(void)
{
    return ForcedNewline() ? ForcedNewline() : PW_NL_CRLF;
}

/*
 * Tools > Line Endings, or Options forcing a style while a file is open.
 * The text doesn't change (the document holds bare LFs), but what Save
 * writes does, so a document with a file is now changed (Hist_MarkUnsaved).
 * Not an undo step.
 */
static void SetNewline(int nl)
{
    wchar_t m[64];

    if (nl == A.newline) {
        Pw_StrCopy(m, 64, L"Already ");
        Pw_StrAppend(m, 64, NewlineName(nl));
        SetMsg(m);
        return;
    }
    A.newline = nl;
    if (A.path[0]) Hist_MarkUnsaved(&A.hist);   /* untitled: nothing to differ from */
    UpdateTitle();
    Pw_StrCopy(m, 64, L"Will save with ");
    Pw_StrAppend(m, 64, NewlineName(nl));
    Pw_StrAppend(m, 64, L" line endings");
    SetMsg(m);   /* updates the status bar's style too */
}

static void DoNew(void)
{
    if (!PromptSave()) return;
    Doc_Replace(&A.doc, 0, Doc_Length(&A.doc), NULL, 0);   /* no allocation */
    Hist_Clear(&A.hist, 1);
    A.path[0] = 0;
    A.quickNote = 0;
    /* ANSI, as Pocket Word writes .txt (one byte per character in the
     * code page; owner's sample, 2026-12-09). UTF-16 (2026-11-27) showed
     * a box between letters there. The save prompt offers UTF-8 for
     * characters the code page can't hold. */
    A.encoding = PW_ENC_ACP;
    A.newline = NewFileNewline();
    ClearMsg();
    View_Reload(0);
    TitleChanged();
    UpdateStatus();
}

/* Open path into the editor. With reload = 0 (QuickNoteHere, which appends
 * a newline and reloads at the end), loads the document without painting an
 * intermediate view at offset 0. 1 on success; on failure the document is
 * unchanged and the user has been told. */
static int OpenPathOpt(const wchar_t *path, int reload)
{
    PwTextInfo info;
    wchar_t m[MSG_CHARS], t[80], took[TOOK_CHARS];
    int st, converted;
    DWORD t0, tLoad, tView = 0;

    SetMsg(L"Opening...");
    t0 = GetTickCount();
    st = File_Load(path, &A.doc, &info);
    tLoad = GetTickCount() - t0;
    if (st != FILE_OK) {
        SetMsg(NULL);
        FileError(st, 0, path, NULL);
        return 0;   /* the document is unchanged */
    }
    Pw_StrCopy(A.path, MAX_PATH, path);
    if (reload) A.quickNote = 0;
    A.encoding = info.encoding;
    A.newline = ForcedNewline() ? ForcedNewline() : info.newline;
    /* Converting to a forced style: say so, the file differs from now. */
    converted = !info.noNewlines && !info.mixed && A.newline != info.newline;
    Hist_Clear(&A.hist, 1);
    if (reload) {
        tView = GetTickCount();
        View_Reload(0);
        tView = GetTickCount() - tView;
    }
    TitleChanged();
    if (!reload) return 1;

    /* "Opened: \path (1.4 s)"; with something to warn about, the warning
     * takes the path's place: "Opened (1.4 s): mixed line endings (saves
     * as CRLF)", "...: LF line endings (saves as CRLF)", "...: some bytes
     * are not valid text", or "...: mixed line endings and invalid bytes
     * (saves as CRLF)". */
    Took(GetTickCount() - t0, took);
    if (!info.mixed && !converted && !info.badBytes && !A.timing) {
        SetPathMsg(L"Opened: ", path, took);
        return 1;
    }
    Pw_StrCopy(m, MSG_CHARS, L"Opened");
    Pw_StrAppend(m, MSG_CHARS, took);
    if (info.mixed || converted) {
        Pw_StrAppend(m, MSG_CHARS, L": ");
        Pw_StrAppend(m, MSG_CHARS, info.mixed ? L"mixed" : NewlineName(info.newline));
        Pw_StrAppend(m, MSG_CHARS, L" line endings");
        if (info.badBytes) Pw_StrAppend(m, MSG_CHARS, L" and invalid bytes");
        Pw_StrAppend(m, MSG_CHARS, L" (saves as ");
        Pw_StrAppend(m, MSG_CHARS, NewlineName(A.newline));
        Pw_StrAppend(m, MSG_CHARS, L")");
    } else if (info.badBytes) {
        Pw_StrAppend(m, MSG_CHARS, L": some bytes are not valid text");
    }
    if (A.timing) {
        /* file reads, decoding + line index, the first slice, all */
        wsprintfW(t, L" (file %lu, decode %lu, view %lu; total %lu ms)",
                  File_LastReadMs(), tLoad - File_LastReadMs(), tView,
                  GetTickCount() - t0);
        Pw_StrAppend(m, MSG_CHARS, t);
    }
    SetMsg(m);
    return 1;
}

static int OpenPath(const wchar_t *path)
{
    return OpenPathOpt(path, 1);
}

/* Write one setting (its variable, e.g. &A.wrap) to the registry. */
static void SaveSetting(const void *var)
{
    PwSettingsStore store;

    Reg_GetStore(&store);
    if (Settings_Save(g_settings, SETTINGS_COUNT, &store, var) != PW_OK) {
        SetMsg(L"Could not save the setting to the registry");
    }
}

/* QuickNoteCard and QuickNotePath again from the registry: the other
 * window (main or Quick Note, its own process) may have changed them
 * since this one started. Missing (Reset All there): the defaults. A
 * path that isn't usable is taken as the default where it is used
 * (qnstore.c). */
static void LoadQnSettings(void)
{
    PwSettingsStore store;
    int i;

    Reg_GetStore(&store);
    for (i = 0; i < SETTINGS_COUNT; i++) {
        if (g_settings[i].str == A.qnCard || g_settings[i].str == A.qnPath) {
            Settings_Load(&g_settings[i], 1, &store);
        }
    }
}

/* After the picker chose a file: keep its folder for next time. */
static void RememberDir(void)
{
    wchar_t dir[MAX_PATH];

    FilePickerGetLastDir(dir, MAX_PATH);
    if (dir[0] && lstrcmpW(dir, A.lastDir) != 0) {
        Pw_StrCopy(A.lastDir, MAX_PATH, dir);
        SaveSetting(A.lastDir);
    }
}

/* ---- recent files ------------------------------------------------------ */

/* The list as the registry has it now (gaps and repeats tidied). */
static void LoadRecent(void)
{
    PwSettingsStore store;

    Reg_GetStore(&store);
    Settings_Load(g_recentSettings, PW_RECENT_MAX, &store);
    Recent_Compact(g_recent, PW_RECENT_MAX, MAX_PATH);
}

static void SaveRecent(void)
{
    PwSettingsStore store;
    int i, ok = 1;

    Reg_GetStore(&store);
    for (i = 0; i < PW_RECENT_MAX; i++) {
        if (Settings_Save(g_recentSettings, PW_RECENT_MAX, &store, A.recent[i]) != PW_OK) ok = 0;
    }
    if (!ok) SetMsg(L"Could not save Recent Files to the registry");
}

/* After a file was opened or saved under a new name. */
static void AddRecent(const wchar_t *path)
{
    LoadRecent();
    if (Recent_Add(g_recent, PW_RECENT_MAX, MAX_PATH, path)) SaveRecent();
}

static void DropRecent(const wchar_t *path)
{
    LoadRecent();
    if (Recent_Remove(g_recent, PW_RECENT_MAX, path)) SaveRecent();
}

/* A fingerprint of the list, so the popup is rebuilt only when it changed. */
static unsigned long RecentHash(void)
{
    unsigned long h = 5381;
    const wchar_t *p;
    int i;

    for (i = 0; i < PW_RECENT_MAX; i++) {
        for (p = A.recent[i]; *p; p++) h = h * 33 + (unsigned long)*p;
        h = h * 33 + 1;
    }
    return h;
}

#define FILE_MENU_POS   0   /* File on the menu bar */
#define RECENT_MENU_POS 2   /* Recent Files in File (BuildMenu) */

/*
 * The Recent Files popup the user sees. The command bar keeps its own copy
 * of the menu (2089, device), so look it up there; if that fails, use the
 * popup as built (the same thing if the bar didn't copy it).
 */
static HMENU RecentMenu(void)
{
    HMENU bar = A.cmdbar ? CommandBar_GetMenu(A.cmdbar, 0) : NULL;
    HMENU file = bar ? GetSubMenu(bar, FILE_MENU_POS) : NULL;
    HMENU m = file ? GetSubMenu(file, RECENT_MENU_POS) : NULL;

    return m ? m : A.recentMenu;
}

/* Called as menus open (MenuState): reload, and rebuild if it changed. */
static void UpdateRecentMenu(void)
{
    wchar_t label[PW_RECENT_LABEL_CAP];
    HMENU m = RecentMenu();
    unsigned long h;
    int i, count;

    if (!m) return;
    LoadRecent();
    h = RecentHash();
    if (A.recentShown && h == A.recentHash) return;
    for (i = 0; i < 16 && RemoveMenu(m, 0, MF_BYPOSITION); i++) {}
    count = Recent_Count(g_recent, PW_RECENT_MAX);
    if (count == 0) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(Empty)");
    for (i = 0; i < count; i++) {
        if (Recent_Label(A.recent[i], i + 1, A.fullPaths, label, PW_RECENT_LABEL_CAP) > 0) {
            AppendMenuW(m, MF_STRING, IDM_FILE_RECENT + i, label);
        }
    }
    A.recentHash = h;
    A.recentShown = 1;
}

/*
 * File > Recent Files > n. A file that is gone is taken off the list,
 * before asking to save the current one (0.3 kept it: V03_LESSONS 25).
 */
static void DoOpenRecent(int i)
{
    wchar_t path[MAX_PATH], m[MAX_PATH + 96];

    if (i < 0 || i >= Recent_Count(g_recent, PW_RECENT_MAX)) return;
    Pw_StrCopy(path, MAX_PATH, A.recent[i]);
    if (GetFileAttributesW(path) == 0xFFFFFFFF) {
        DropRecent(path);
        Pw_StrCopy(m, MAX_PATH + 96, L"Palmweaver cannot find the file:\n");
        Pw_StrAppend(m, MAX_PATH + 96, path);
        Pw_StrAppend(m, MAX_PATH + 96, L"\n\nIt has been removed from Recent Files.");
        MessageBoxW(A.main, m, APP_NAME, MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    if (!PromptSave()) return;
    if (OpenPath(path)) AddRecent(path);
}

/* ---- Quick Note ----------------------------------------------------- */

/*
 * Ctrl+Q: today's note (\<card>\Notes\YYYY-MM-DD.txt, else in device
 * memory: qnstore.h) in a window of its own, a second Palmweaver started
 * with /quicknote, as 0.3. Owner (2026-12-08): no questions; the status
 * bar says where the note went. Notes stay out of Recent Files.
 */

/* Our window, other than exclude, that answers query with QN_ANSWER, or
 * NULL. Every window of our class is asked (0.3's walk, device-proven). */
static HWND FindAsking(HWND exclude, UINT query)
{
    wchar_t cls[32];
    HWND w = FindWindowW(APP_CLASS, NULL);

    while (w) {
        if (w != exclude && SendMessageW(w, query, 0, 0) == QN_ANSWER) return w;
        do {
            w = GetWindow(w, GW_HWNDNEXT);
        } while (w && (GetClassNameW(w, cls, 32) <= 0 || lstrcmpW(cls, APP_CLASS) != 0));
    }
    return NULL;
}

/* Our Quick Note window, other than exclude, or NULL. */
static HWND FindQuickNote(HWND exclude)
{
    return FindAsking(exclude, PWM_QN_QUERY);
}

/* Does this window hold a note? The Quick Note window, or any file
 * named like one (YYYY-MM-DD.txt), wherever it is: cautious, so a
 * merge never moves a note from under a window that would save it
 * back (owner's case: today's note open from device memory when a
 * card is made the preferred volume). */
static int HoldsNote(void)
{
    const wchar_t *p, *name = A.path;
    int y, m, d;

    if (A.quickNote) return 1;
    for (p = A.path; *p; p++) {
        if (*p == L'\\') name = p + 1;
    }
    return QMerge_ParseName(name, &y, &m, &d);
}

static void ActivateQuickNote(HWND w)
{
    SetForegroundWindow(w);
    PostMessageW(w, PWM_QN_ACTIVATE, 0, 0);   /* posted: it may ask to save */
}

/* A second Palmweaver with /quicknote. CE passes lpCommandLine to its
 * WinMain as is (the arguments only), and takes no STARTUPINFO. */
static int StartQuickNote(void)
{
    wchar_t exe[MAX_PATH], args[16];   /* args writable: Win32 may write to it */
    PROCESS_INFORMATION pi;

    if (!GetModuleFileNameW(g_hInst, exe, MAX_PATH)) return 0;
    Pw_StrCopy(args, 16, L"/quicknote");
    if (!CreateProcessW(exe, args, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi)) return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

/* "Quick Note: \Disk\Notes\2026-12-08.txt", and why if not the card. */
static void QuickNoteSaid(const QnPlace *q)
{
    const wchar_t *why = L"";

    if (q->result == QNOTE_MISSING) why = L" (card not inserted)";
    else if (q->result == QNOTE_UNSURE) why = L" (several cards have notes)";
    else if (q->result == QNOTE_ADOPT) {
        why = q->adoptId[0] ? L" (card chosen automatically)" : L" (card chosen for now)";
    }
    SetPathMsg(L"Quick Note: ", q->path, why);
}

/*
 * Today's note in this window. Already showing it (Ctrl+Q again, or from
 * another window): the caret goes to the end, after a line break if the
 * text doesn't end with one (an undo step, like typing). Otherwise (the
 * first time, a new day, a card put in or out) it is opened after the
 * save prompt, or started empty if there is none yet; that line break
 * is then no change (0.3 made it one: closing an untouched note asked).
 */
static void QuickNoteHere(void)
{
    static QnPlace q;   /* ~1.6 KB: not on the stack */
    wchar_t m[MAX_PATH + 96];
    int len;

    LoadQnSettings();
    if (!Qn_Locate(A.qnCard, A.qnPath, &q)) {
        Pw_StrCopy(m, MAX_PATH + 96, L"Could not create the Quick Note folder:\n");
        Pw_StrAppend(m, MAX_PATH + 96, q.folder);
        Pw_StrAppend(m, MAX_PATH + 96, L"\n\nThe volume may be full or write-protected.");
        MessageBoxW(A.main, m, APP_NAME, MB_OK | MB_ICONERROR);
        return;
    }
    if (q.result == QNOTE_ADOPT && q.adoptId[0] && lstrcmpW(q.adoptId, A.qnCard) != 0) {
        Pw_StrCopy(A.qnCard, QNOTE_ID_CAP, q.adoptId);
        SaveSetting(A.qnCard);
    }

    if (A.path[0] && lstrcmpiW(A.path, q.path) == 0) {
        len = Doc_Length(&A.doc);
        View_Focus();   /* before the selection moves (CE) */
        if (len > 0 && PW_DOC_AT(&A.doc, len - 1) != L'\n') {
            ApplyEdit(len, len, L"\n", 1, len, len, len + 1);
        } else {
            View_SetSel(len, len);
        }
        QuickNoteSaid(&q);
        return;
    }

    if (!PromptSave()) return;
    if (GetFileAttributesW(q.path) != 0xFFFFFFFF) {
        if (!OpenPathOpt(q.path, 0)) return;   /* told why; the document is unchanged */
    } else {   /* none yet today: a new document with the note's name */
        Doc_Replace(&A.doc, 0, Doc_Length(&A.doc), NULL, 0);   /* no allocation */
        Hist_Clear(&A.hist, 1);
        Pw_StrCopy(A.path, MAX_PATH, q.path);
        A.encoding = PW_ENC_ACP;   /* as File > New */
        A.newline = NewFileNewline();
        TitleChanged();
    }
    /* Outside the history, so it is neither a change nor an undo step. */
    len = Doc_Length(&A.doc);
    if (len > 0 && PW_DOC_AT(&A.doc, len - 1) != L'\n' &&
        Doc_Replace(&A.doc, len, len, L"\n", 1) == PW_OK) {
        len++;
    }
    View_Reload(len);
    View_Focus();
    UpdateStatus();
    QuickNoteSaid(&q);
}

/* Is today's note open in this window (by File > Open, say)? */
static int HasTodaysNote(void)
{
    static QnPlace q;   /* ~1.6 KB: not on the stack */

    if (!A.path[0] || !HoldsNote()) return 0;
    LoadQnSettings();
    return Qn_Locate(A.qnCard, A.qnPath, &q) && lstrcmpiW(A.path, q.path) == 0;
}

/* File > Quick Note, Ctrl+Q. */
static void DoQuickNote(void)
{
    HWND w;

    if (A.quickNote) {
        QuickNoteHere();
        return;
    }
    w = FindQuickNote(A.main);
    if (w) {
        ActivateQuickNote(w);
        return;
    }
    /* A second window on the same file would save over this one's. */
    if (HasTodaysNote()) {
        QuickNoteHere();
        return;
    }
    /* Started one a moment ago: two starting together wouldn't see each
     * other, and both would open the note. */
    if (A.qnStarted && GetTickCount() - A.qnStarted < QN_START_MS) {
        SetMsg(L"Quick Note is starting...");
        return;
    }
    if (StartQuickNote()) {
        A.qnStarted = GetTickCount() | 1;   /* never 0 */
        SetMsg(L"Starting Quick Note...");
        return;
    }
    QuickNoteHere();   /* no second window: here, as 0.3 did */
}

/* ---- editing commands ---------------------------------------------- */

/*
 * Replace doc [start, end) with text as one undo step (selection before:
 * selS-selE) and put the caret at `caret`. The text is worked out by
 * editops.c; this applies it the way Find/Replace does. 1 on success.
 */
static int ApplyEdit(int start, int end, const wchar_t *text, int len,
                     int selS, int selE, int caret)
{
    View_DocWillChange();
    if (Hist_Edit(&A.hist, &A.doc, start, end, text, len, HIST_OTHER, selS, selE) != PW_OK) {
        NoMemory(L"complete this edit");
        return 0;
    }
    View_DocChanged(caret, caret);
    return 1;
}

/* Replace the selection with text; the caret goes after it. */
static void InsertText(const wchar_t *text, int len)
{
    int s, e;

    View_GetSel(&s, &e);
    ApplyEdit(s, e, text, len, s, e, s + len);
}

static void DoInsertDate(int which)
{
    SYSTEMTIME st;
    wchar_t t[24];
    int n;

    GetLocalTime(&st);
    n = Edit_DateTime(which, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, t, 24);
    if (n > 0) InsertText(t, n);
}

/* 40 dashes on screens up to 480 px wide, else 72 (as 0.3). */
static void DoInsertRule(void)
{
    wchar_t t[80];
    int s, e, n;

    View_GetSel(&s, &e);
    n = Edit_Rule(&A.doc, s, GetSystemMetrics(SM_CXSCREEN) <= 480 ? 40 : 72, t, 80);
    if (n > 0) ApplyEdit(s, e, t, n, s, e, s + n);
}

/*
 * Cut Line: the caret's whole line, its line break included, to the
 * clipboard (CRLF, as the EDIT control would put it) and out of the
 * document as one undo step. Nothing is removed if the copy fails.
 */
static void DoCutLine(void)
{
    HLOCAL mem;
    wchar_t *p;
    int s, e, ls, le, n, ok = 0;

    View_GetSel(&s, &e);
    Edit_LineRange(&A.doc, s, &ls, &le);
    if (le <= ls) {
        SetMsg(L"Nothing to cut");
        return;
    }
    /* Control characters for [ls, le): each line break becomes CR LF. */
    n = (le - ls) + (Doc_LineFromPos(&A.doc, le) - Doc_LineFromPos(&A.doc, ls));
    /* CE: clipboard data is a LocalAlloc block, and CE's LocalAlloc has
     * no movable memory, so the handle is the pointer. */
    if (OpenClipboard(A.main)) {
        mem = LocalAlloc(LMEM_FIXED, (UINT)(n + 1) * sizeof(wchar_t));
        p = (wchar_t *)mem;
        if (p) ok = (Slice_Render(&A.doc, ls, le, p, n + 1) == n);
        if (ok) {
            EmptyClipboard();
            ok = (SetClipboardData(CF_UNICODETEXT, mem) != NULL);
        }
        if (!ok && mem) LocalFree(mem);
        CloseClipboard();
    }
    if (!ok) {
        SetMsg(L"Could not copy the line to the Clipboard");
        return;
    }
    ApplyEdit(ls, le, NULL, 0, s, e, ls);
}

static int SameText(const wchar_t *a, const wchar_t *b, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

/*
 * Reflow (Ctrl+J): the selection's lines, or the paragraph at the caret,
 * re-wrapped at the column limit as one undo step.
 */
static void DoReflow(void)
{
    wchar_t *text, *out;
    int s, e, rs, re, n, m;

    View_GetSel(&s, &e);
    if (!Edit_ReflowRange(&A.doc, s, e, &rs, &re)) {
        SetMsg(L"No paragraph here to reflow");
        return;
    }
    n = re - rs;
    text = Pw_AllocChars(n + 1);
    out = Pw_AllocChars(n + 65);
    m = -1;
    if (text && out && Doc_GetText(&A.doc, rs, n, text) == PW_OK) {
        m = Edit_Reflow(text, n, A.colLimit, A.tabSize, out, n + 65);
        if (m < 0) {
            /* Wrapping a prefixed/indented line can grow past n + 64. */
            int need = Edit_Reflow(text, n, A.colLimit, A.tabSize, NULL, 0);
            if (need >= 0) {
                Pw_Free(out);
                out = Pw_AllocChars(need + 1);
                if (out) m = Edit_Reflow(text, n, A.colLimit, A.tabSize, out, need + 1);
            }
        }
    }
    if (m < 0) {
        NoMemory(L"reflow");
    } else if (m == n && SameText(text, out, n)) {
        SetMsg(L"Already reflowed");
    } else {
        ApplyEdit(rs, re, out, m, s, e, rs + m);
    }
    Pw_Free(text);
    Pw_Free(out);
}

/* Themes as 0.3 had them: {text, background}, and the column indicator
 * (new in 0.4): red (owner), or a dim tone of a phosphor theme's text.
 * Default's text and background are the system's window colours (row 0's
 * pair unused). */
#define THEME_TEXT  0
#define THEME_BACK  1
#define THEME_GUIDE 2
static const COLORREF g_themes[THEME_COUNT][3] = {
    { RGB(0, 0, 0),       RGB(255, 255, 255), RGB(255, 0, 0) },    /* Default */
    { RGB(0, 255, 0),     RGB(0, 0, 0),       RGB(0, 128, 0) },    /* Green */
    { RGB(255, 191, 0),   RGB(0, 0, 0),       RGB(128, 96, 0) },   /* Amber */
    { RGB(255, 255, 255), RGB(0, 0, 128),     RGB(255, 0, 0) },    /* Blue */
};

/* The column indicator and auto-wrap, both at the reflow width, or off. */
static void ApplyGuide(void)
{
    View_SetColumnGuide(A.showGuide ? A.colLimit : 0, A.colGuide);
    View_SetAutoWrap(A.autoWrap ? A.colLimit : 0);
}

/* The nearest colour the screen shows solid (an 8-bit palette has no
 * amber): text and the empty area below it then match, as no brush
 * dithers. c itself if there's no answer. */
static COLORREF Solid(HDC dc, COLORREF c)
{
    COLORREF n;

    if (!dc) return c;
    n = GetNearestColor(dc, c);
    return n == CLR_INVALID ? c : n;
}

/*
 * The editor's colours: the theme's pair (Default: the system's window
 * colours), swapped by Inverse Colors. Grayscale screens have no themes.
 * The selection follows (SelUpdate).
 */
static void ApplyColors(void)
{
    COLORREF text, back, t;
    int theme = A.colorScreen ? A.theme : 0;
    HDC dc;

    if (theme > 0 && theme < THEME_COUNT) {
        text = g_themes[theme][THEME_TEXT];
        back = g_themes[theme][THEME_BACK];
    } else {
        text = GetSysColor(COLOR_WINDOWTEXT);
        back = GetSysColor(COLOR_WINDOW);
    }
    if (A.inverse) {
        t = text;
        text = back;
        back = t;
    }
    dc = GetDC(NULL);
    A.colText = Solid(dc, text);
    A.colBack = Solid(dc, back);
    /* Grayscale screens: the indicator and the gutter in the text colour
     * (black, or white with Inverse Colors). Red and the halfway grey come
     * out dark grey, unreadable on black (owner, 360LX). */
    A.colGuide = A.colorScreen
               ? Solid(dc, g_themes[theme >= 0 && theme < THEME_COUNT ? theme : 0][THEME_GUIDE])
               : A.colText;
    if (dc) ReleaseDC(NULL, dc);
    A.colorsSet = 1;
    View_SetColors(A.colText, A.colBack, !A.colorScreen);
    ApplyGuide();
    SelUpdate(GetFocus(), 0);
    InvalidateLine();
}

/*
 * Options > Reset All: forget the registry and go back to every default
 * now (0.3 said "take effect on restart" and stopped saving). A later
 * change saves as usual and creates the key again.
 */
static void ResetSettings(void)
{
    int oldWrap = A.wrap, oldStatus = A.showStatus, oldBars = A.scrollbars;
    int oldSize = A.fontSize, fontChanged;
    wchar_t oldFace[LF_FACESIZE];
    int cleared;

    /* The saved system selection colours go with the registry: put them
     * back first (the Options dialog has the focus, so they should be). */
    SetSelColors(0);
    cleared = Reg_Clear();
    Pw_StrCopy(oldFace, LF_FACESIZE, A.fontFace);

    Settings_Reset(g_settings, SETTINGS_COUNT);
    Settings_Reset(g_recentSettings, PW_RECENT_MAX);   /* the menu follows as it opens */
    A.recentShown = 0;   /* and FullPaths may have changed its labels */
    if (A.wrap != oldWrap && !View_SetWrap(A.wrap)) A.wrap = oldWrap;   /* no memory: as shown */
    if (A.scrollbars != oldBars && !View_SetScrollbars(A.scrollbars)) A.scrollbars = oldBars;
    fontChanged = (A.fontSize != oldSize || lstrcmpW(A.fontFace, oldFace) != 0);
    if (fontChanged && ApplyFont() == FONT_FAILED) {   /* keep what is shown */
        Pw_StrCopy(A.fontFace, LF_FACESIZE, oldFace);
        A.fontSize = oldSize;
    }
    if (A.showStatus != oldStatus || A.fullscreen) Layout();   /* FullScreenStatus too */
    if (A.taskbarHidden) {   /* still true: keep the crash marker */
        A.taskbarFlag = 1;
        SaveSetting(&A.taskbarFlag);
    }
    View_SetLineNumbers(A.lineNums);
    View_SetTabSpaces(A.useTabs ? 0 : A.tabSize);
    View_SetTabWidth(A.tabSize);   /* nothing if unchanged */
    ApplyColors();
    FilePickerSetLastDir(L"");
    SetMsg(cleared ? L"Settings reset to their defaults"
                   : L"Settings reset (registry not cleared)");
}

/* Tools > Options: save only what changed. */
/*
 * Options changed Quick Note's preferred volume (placeChanged) or its
 * path. A card gets its marker now, so a card that can't take one is
 * refused here rather than at the next Ctrl+Q (then nothing changes).
 */
/* Make card (NULL: device memory) the Preferred volume: a card gets its
 * marker. 0 (told why, over parent; nothing changed) if it can't. */
static int PreferVolume(HWND parent, const wchar_t *card)
{
    wchar_t id[QNOTE_ID_CAP], m[MAX_PATH + 160];

    if (card && !Qn_MarkCard(card, id)) {
        Pw_StrCopy(m, MAX_PATH + 160, L"Quick Note cannot use the card \"");
        Pw_StrAppend(m, MAX_PATH + 160, card);
        Pw_StrAppend(m, MAX_PATH + 160, L"\". Make sure it is inserted and is not "
                                       L"full or write-protected.\n\n"
                                       L"Quick Note settings were not changed.");
        MessageBoxW(parent, m, APP_NAME, MB_OK | MB_ICONEXCLAMATION);
        return 0;
    }
    if (!card) Pw_StrCopy(id, QNOTE_ID_CAP, QNOTE_MEMORY);
    Pw_StrCopy(A.qnCard, QNOTE_ID_CAP, id);
    SaveSetting(A.qnCard);
    return 1;
}

/* Where notes go, as Options or Manage Quick Notes chose it (placeChanged:
 * the volume, else only the path). 0 if a card couldn't take its marker
 * (told why; nothing changed). */
static int SetNotesPlace(HWND parent, const PwQnChoice *q, int placeChanged)
{
    wchar_t folder[MAX_PATH];
    const wchar_t *card = (q->place >= 0) ? q->card : NULL;

    /* MISSING: the choice stays as it was. */
    if (placeChanged && q->place != OPT_QN_MISSING && !PreferVolume(parent, card)) return 0;
    if (lstrcmpW(q->path, A.qnPath) != 0) {
        Pw_StrCopy(A.qnPath, MAX_PATH, q->path);
        SaveSetting(A.qnPath);
    }
    if (QNote_Folder(card, A.qnPath, folder, MAX_PATH) != PW_OK) return 1;
    SetPathMsg(L"Quick Note: ", folder,
               q->place == OPT_QN_MISSING ? L" (card not inserted)" : L"");
    return 1;
}

/* Where notes go now, for Options and Manage Quick Notes: the cards in
 * (their names point into vols, which must outlive q), the volume and the
 * path. Nothing chosen yet: what Ctrl+Q would use (a card it would
 * adopt, else device memory); left as is, nothing is stored. */
static void QnChoiceNow(PwQnChoice *q, QNoteVolume *vols)
{
    int i, n, which, found;

    LoadQnSettings();   /* the other process may have changed them */
    if (QNote_NormalizePath(A.qnPath, q->path, MAX_PATH) != PW_OK) {
        Pw_StrCopy(q->path, MAX_PATH, QNOTE_DEFAULT_PATH);   /* as qnstore.c takes it */
    }
    n = Qn_ListCards(A.qnPath, vols);
    found = QNote_Choose(vols, n, A.qnCard, &which);
    q->nCards = 0;
    for (i = 0; i < n && i < OPT_MAX_CARDS; i++) q->cards[q->nCards++] = vols[i].name;
    q->place = (which >= 0 && which < q->nCards) ? which :
               found == QNOTE_MISSING ? OPT_QN_MISSING : OPT_QN_DEVICE;
    q->card[0] = 0;
    if (q->place >= 0) Pw_StrCopy(q->card, MAX_PATH, q->cards[q->place]);
}

/* Manage Quick Notes' side: another window with a note open (HoldsNote:
 * it would save a moved note back, or over a merged one); this one's is
 * checked in mergedlg. */
static HWND OtherNote(void)
{
    return FindAsking(A.main, PWM_NOTE_QUERY);
}

/*
 * Tools > Manage Quick Notes (mergedlg.c): where notes go, and merging
 * every volume's notes there. It saves through SetNotesPlace, as Options.
 */
static void DoManageNotes(void)
{
    static ManageArgs a;               /* ~1 KB of names: not on the stack */
    static QNoteVolume vols[QN_MAX_CARDS];

    QnChoiceNow(&a.qn, vols);
    a.busy = A.path;
    a.other = OtherNote;
    a.save = SetNotesPlace;
    Manage_Show(A.main, g_hInst, &a);
    View_Focus();
}

static void DoOptions(void)
{
    PwOptions o;
    QNoteVolume vols[QN_MAX_CARDS];
    int r, qnWas;

    o.useTabs = A.useTabs;
    o.tabSize = A.tabSize;
    o.colLimit = A.colLimit;
    o.autoWrap = A.autoWrap;
    o.hideTaskbar = A.hideTaskbar;
    o.textStatus = A.textStatus;
    o.lineReverse = A.lineReverse;
    o.fullPaths = A.fullPaths;
    Pw_StrCopy(o.fontFace, LF_FACESIZE, A.fontFace);
    o.fontSize = A.fontSize;
    o.sizes = g_fontSizes;
    o.nSizes = FONT_SIZES;
    o.fixedOnly = A.fixedOnly;
    o.newlineMode = A.newlineMode;
    QnChoiceNow(&o.qn, vols);
    qnWas = o.qn.place;
    r = Opt_Show(A.main, g_hInst, &o);
    if (r == OPT_RESET) {
        ResetSettings();
        return;
    }
    if (r != OPT_OK) return;
    if (o.useTabs != A.useTabs) {
        A.useTabs = o.useTabs;
        SaveSetting(&A.useTabs);
    }
    if (o.tabSize != A.tabSize) {
        A.tabSize = o.tabSize;
        SaveSetting(&A.tabSize);
        if (!View_SetTabWidth(A.tabSize)) NoMemory(L"change the tab width");
        UpdateStatus();   /* Col counts tabs to the new stops */
    }
    if (o.colLimit != A.colLimit) {
        A.colLimit = o.colLimit;
        SaveSetting(&A.colLimit);
        ApplyGuide();
    }
    if (o.autoWrap != A.autoWrap) {
        A.autoWrap = o.autoWrap;
        SaveSetting(&A.autoWrap);
        ApplyGuide();
    }
    if (o.fixedOnly != A.fixedOnly) {
        A.fixedOnly = o.fixedOnly;
        SaveSetting(&A.fixedOnly);
    }
    if (o.textStatus != A.textStatus) {
        A.textStatus = o.textStatus;
        SaveSetting(&A.textStatus);
        if (A.fullscreen) Layout();   /* the line and the bar trade places */
    }
    if (o.lineReverse != A.lineReverse) {
        A.lineReverse = o.lineReverse;
        SaveSetting(&A.lineReverse);
        InvalidateLine();
    }
    if (o.fullPaths != A.fullPaths) {
        A.fullPaths = o.fullPaths;
        SaveSetting(&A.fullPaths);
        A.recentShown = 0;   /* relabel as the menu next opens */
    }
    if (o.hideTaskbar != A.hideTaskbar) {
        A.hideTaskbar = o.hideTaskbar;
        SaveSetting(&A.hideTaskbar);
    }
    if (lstrcmpW(o.fontFace, A.fontFace) != 0 || o.fontSize != A.fontSize) {
        wchar_t oldFace[LF_FACESIZE];
        int oldSize = A.fontSize, r;

        Pw_StrCopy(oldFace, LF_FACESIZE, A.fontFace);
        Pw_StrCopy(A.fontFace, LF_FACESIZE, o.fontFace);
        A.fontSize = o.fontSize;
        r = ApplyFont();
        if (r == FONT_FAILED) {
            Pw_StrCopy(A.fontFace, LF_FACESIZE, oldFace);
            A.fontSize = oldSize;
        } else {
            if (lstrcmpW(oldFace, A.fontFace) != 0) SaveSetting(A.fontFace);
            if (oldSize != A.fontSize) SaveSetting(&A.fontSize);
        }
        SayFont(r);
    }
    if (o.newlineMode != A.newlineMode) {
        A.newlineMode = o.newlineMode;
        SaveSetting(&A.newlineMode);
        if (ForcedNewline() && ForcedNewline() != A.newline) SetNewline(ForcedNewline());
        else if (!A.path[0] && !Hist_IsDirty(&A.hist)) A.newline = NewFileNewline();   /* a fresh New */
        UpdateStatus();
    }
    View_SetTabSpaces(A.useTabs ? 0 : A.tabSize);
    if (o.qn.place != qnWas || lstrcmpW(o.qn.path, A.qnPath) != 0) {
        SetNotesPlace(A.main, &o.qn, o.qn.place != qnWas);
    }
}

static void DoOpen(void)
{
    wchar_t file[MAX_PATH];

    if (!PromptSave()) return;
    file[0] = 0;
    if (!FilePicker(A.main, file, MAX_PATH, L"Open", g_filter, NULL, NULL, 0)) return;
    RememberDir();
    if (OpenPath(file)) AddRecent(file);
}

/* An open or save error naming the file: what went wrong, the path, then
 * what may help (for FILE_ERR_RENAME, then the temp file holding the text). */
static void FileError(int st, int saving, const wchar_t *path, const wchar_t *temp)
{
    static wchar_t m[2 * MAX_PATH + 320];   /* two paths and the longest hint */
    const wchar_t *hint = File_ErrorHint(st);

    Pw_StrCopy(m, 2 * MAX_PATH + 320, File_ErrorText(st, saving));
    Pw_StrAppend(m, 2 * MAX_PATH + 320, L"\n");
    Pw_StrAppend(m, 2 * MAX_PATH + 320, path);
    if (hint) {
        Pw_StrAppend(m, 2 * MAX_PATH + 320, L"\n\n");
        Pw_StrAppend(m, 2 * MAX_PATH + 320, hint);
    }
    /* Only over a file that is there: after Save As to a new name there
     * is no original to speak of. */
    if (saving && (st == FILE_ERR_CREATE || st == FILE_ERR_WRITE || st == FILE_ERR_REPLACE) &&
        GetFileAttributesW(path) != 0xFFFFFFFF) {
        Pw_StrAppend(m, 2 * MAX_PATH + 320, L" The original file is unchanged.");
    }
    if (st == FILE_ERR_RENAME && temp && temp[0]) {
        Pw_StrAppend(m, 2 * MAX_PATH + 320, L"\n");
        Pw_StrAppend(m, 2 * MAX_PATH + 320, temp);
    }
    MessageBoxW(A.main, m, APP_NAME, MB_OK | MB_ICONERROR);
}

/* Save to path in the current encoding (asking first if ANSI would lose
 * characters: UTF-8 instead, or '?'s). 1 on success. */
static int SaveTo(const wchar_t *path)
{
    wchar_t temp[MAX_PATH], took[TOOK_CHARS];
    int enc = A.encoding, st, r;
    DWORD t0;

    if (enc == PW_ENC_ACP) {
        if (Text_CountUnencodable(&A.doc, PW_ENC_ACP) != 0) {
            /* One box per condition (WUX 99 p. 244): No's effect is in it. */
            r = MessageBoxW(A.main, L"Some characters in this file cannot be saved with "
                                    L"ANSI encoding. Save as UTF-8 instead?\n\n"
                                    L"(No will save them as question marks)",
                            APP_NAME, MB_YESNOCANCEL | MB_ICONEXCLAMATION);
            if (r != IDYES && r != IDNO) return 0;   /* Cancel, or no box (0) */
            if (r == IDYES) enc = PW_ENC_UTF8BOM;
        }
    }

    SetMsg(L"Saving...");
    t0 = GetTickCount();
    st = File_SaveSafe(path, &A.doc, enc, A.newline, temp, MAX_PATH);
    Took(GetTickCount() - t0, took);
    if (st != FILE_OK) {
        SetMsg(NULL);
        FileError(st, 1, path, temp);
        return 0;
    }
    /* "Saved: \path (0.3 s)"; "Saved as UTF-8: ..." if ANSI couldn't hold
     * it. After the encoding changes, so the status bar shows the new one. */
    r = (enc != A.encoding);
    A.encoding = enc;
    Hist_MarkSaved(&A.hist);
    SetPathMsg(r ? L"Saved as UTF-8: " : L"Saved: ", path, took);
    return 1;
}

static int DoSaveAs(void)
{
    wchar_t file[MAX_PATH];

    Pw_StrCopy(file, MAX_PATH, A.path);
    if (!FilePicker(A.main, file, MAX_PATH, L"Save As", g_filter, L"txt", NULL, 1)) return 0;
    RememberDir();
    if (!SaveTo(file)) return 0;
    /* Only now: a failed Save As leaves the document's path alone. */
    if (lstrcmpiW(file, A.path) != 0) A.quickNote = 0;
    Pw_StrCopy(A.path, MAX_PATH, file);
    TitleChanged();
    AddRecent(file);
    return 1;
}

static int DoSave(void)
{
    if (!A.path[0]) return DoSaveAs();
    if (!SaveTo(A.path)) return 0;
    UpdateTitle();
    return 1;
}

/* ---- menus ------------------------------------------------------------ */

/* The menu bar's titles, in order (MenuChar reads their letters). */
static const wchar_t *const g_menuTitles[] = {
    L"&File", L"&Edit", L"&View", L"&Tools",
#if PW_DEBUG_TOOLS
    L"&Debug",
#endif
    L"&Help"
};
#define NMENUS ((int)(sizeof(g_menuTitles) / sizeof(g_menuTitles[0])))

static HMENU BuildMenu(void)
{
    int i = 0;
    HMENU bar = CreateMenu();
    HMENU file = CreatePopupMenu();
    HMENU recent = CreatePopupMenu();
    HMENU edit = CreatePopupMenu();
    HMENU insert = CreatePopupMenu();
    HMENU cut = CreatePopupMenu();
    HMENU find = CreatePopupMenu();
    HMENU view = CreatePopupMenu();
    HMENU fontSize = CreatePopupMenu();
    HMENU tools = CreatePopupMenu();
    HMENU help = CreatePopupMenu();
    HMENU theme = CreatePopupMenu();
    HMENU endings = CreatePopupMenu();
#if PW_DEBUG_TOOLS
    HMENU debug = CreatePopupMenu();
#endif

    AppendMenuW(file, MF_STRING, IDM_FILE_NEW, L"&New\tCtrl+N");
    AppendMenuW(file, MF_STRING, IDM_FILE_OPEN, L"&Open...\tCtrl+O");
    /* at RECENT_MENU_POS; filled as the menu opens (UpdateRecentMenu) */
    AppendMenuW(recent, MF_STRING | MF_GRAYED, 0, L"(Empty)");
    AppendMenuW(file, MF_POPUP, (UINT)recent, L"&Recent Files");
    AppendMenuW(file, MF_STRING, IDM_FILE_QUICKNOTE, L"&Quick Note\tCtrl+Q");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING, IDM_FILE_SAVE, L"&Save\tCtrl+S");
    AppendMenuW(file, MF_STRING, IDM_FILE_SAVEAS, L"Save &As...");
    AppendMenuW(file, MF_SEPARATOR, 0, NULL);
    AppendMenuW(file, MF_STRING, IDM_FILE_EXIT, L"E&xit\tCtrl+W");

    /* Edit groups Cut and Find into submenus as 0.3 did, so it fits the
     * 620LX's 240 rows (flat, it scrolled: 0.4.0.69). Keys are unchanged. */
    AppendMenuW(edit, MF_STRING, IDM_EDIT_UNDO, L"&Undo\tCtrl+Z");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_REDO, L"&Redo\tCtrl+Y");
    AppendMenuW(edit, MF_SEPARATOR, 0, NULL);
    AppendMenuW(cut, MF_STRING, IDM_EDIT_CUT, L"&Selection\tCtrl+X");
    AppendMenuW(cut, MF_STRING, IDM_EDIT_CUTLINE, L"&Line\tCtrl+Shift+X");
    AppendMenuW(edit, MF_POPUP, (UINT)cut, L"Cu&t");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_COPY, L"&Copy\tCtrl+C");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_PASTE, L"&Paste\tCtrl+V");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_SELECTALL, L"Select &All\tCtrl+A");
    AppendMenuW(edit, MF_SEPARATOR, 0, NULL);
    AppendMenuW(find, MF_STRING, IDM_EDIT_FIND, L"&Find...\tCtrl+F");
    AppendMenuW(find, MF_STRING, IDM_EDIT_FINDNEXT, L"Find &Next\tCtrl+3");
    AppendMenuW(find, MF_STRING, IDM_EDIT_REPLACE, L"&Replace...\tCtrl+H");
    AppendMenuW(edit, MF_POPUP, (UINT)find, L"&Find");
    AppendMenuW(edit, MF_STRING, IDM_EDIT_GOTO, L"&Go to Line...\tCtrl+G");
    AppendMenuW(edit, MF_SEPARATOR, 0, NULL);
    AppendMenuW(insert, MF_STRING, IDM_EDIT_INSDATE, L"&Date\tCtrl+;");
    AppendMenuW(insert, MF_STRING, IDM_EDIT_INSTIME, L"&Time\tCtrl+'");
    AppendMenuW(insert, MF_STRING, IDM_EDIT_INSDATETIME, L"Date && T&ime\tCtrl+:");
    AppendMenuW(insert, MF_STRING, IDM_EDIT_INSRULE, L"Horizontal &Rule\tCtrl+R");
    AppendMenuW(edit, MF_POPUP, (UINT)insert, L"&Insert");

    AppendMenuW(view, MF_STRING, IDM_VIEW_WORDWRAP, L"&Word Wrap\tAlt+W");
    AppendMenuW(view, MF_STRING, IDM_VIEW_LINENUMS, L"&Line Numbers\tAlt+L");
    /* "Reflow", so it reads as the Reflow width's line (owner, 2026-12-09) */
    AppendMenuW(view, MF_STRING, IDM_VIEW_GUIDE, L"&Reflow Indicator\tAlt+R");
    AppendMenuW(view, MF_STRING, IDM_VIEW_STATUSBAR, L"Status &Bar\tAlt+B");
    AppendMenuW(view, MF_STRING, IDM_VIEW_SCROLLBARS, L"&Scroll Bars\tAlt+S");
    AppendMenuW(view, MF_SEPARATOR, 0, NULL);   /* then how it looks (0.3's groups) */
    if (A.colorScreen) {   /* 0.3: themes on colour screens only */
        AppendMenuW(theme, MF_STRING, IDM_VIEW_THEME0, L"&Default");
        AppendMenuW(theme, MF_STRING, IDM_VIEW_THEME0 + 1, L"&Green");
        AppendMenuW(theme, MF_STRING, IDM_VIEW_THEME0 + 2, L"&Amber");
        AppendMenuW(theme, MF_STRING, IDM_VIEW_THEME0 + 3, L"&Blue");
        AppendMenuW(theme, MF_SEPARATOR, 0, NULL);
        AppendMenuW(theme, MF_STRING, IDM_VIEW_THEMEDSEL, L"Themed &Selection");
        AppendMenuW(view, MF_POPUP, (UINT)theme, L"The&me");   /* T: Tools (MenuChar) */
    } else {
        DestroyMenu(theme);
    }
    AppendMenuW(view, MF_STRING, IDM_VIEW_INVERSE, L"&Inverse Colors\tAlt+I");
    AppendMenuW(fontSize, MF_STRING, IDM_VIEW_FONTLARGER, L"&Larger\tCtrl+=");
    AppendMenuW(fontSize, MF_STRING, IDM_VIEW_FONTSMALLER, L"&Smaller\tCtrl+-");
    AppendMenuW(fontSize, MF_STRING, IDM_VIEW_FONTDEFAULT, L"&Default\tCtrl+0");
    AppendMenuW(view, MF_POPUP, (UINT)fontSize, L"Font Si&ze");
    AppendMenuW(view, MF_SEPARATOR, 0, NULL);
    AppendMenuW(view, MF_STRING, IDM_VIEW_FULLSCREEN, L"&Full Screen\tAlt+Enter");

#if PW_DEBUG_TOOLS
    /* Development tools; see PW_DEBUG_TOOLS in resource.h. */
    AppendMenuW(debug, MF_STRING, IDM_DEBUG_TIMING, L"Show &Timing");
    AppendMenuW(debug, MF_SEPARATOR, 0, NULL);
    AppendMenuW(debug, MF_STRING, IDM_DEBUG_VOLUMES, L"List &Volumes");
    AppendMenuW(debug, MF_STRING, IDM_DEBUG_GEOMETRY, L"Window &Geometry");
#endif

    /* Tools: one-off actions and their dialogs (owner, 2026-12-08).
     * Settings live in Options, on/off states in View. */
    AppendMenuW(tools, MF_STRING, IDM_EDIT_REFLOW, L"&Reflow Paragraph\tCtrl+J");
    AppendMenuW(endings, MF_STRING, IDM_FILE_NL_CRLF, L"&CRLF (Windows)");
    AppendMenuW(endings, MF_STRING, IDM_FILE_NL_LF, L"&LF (Unix)");
    AppendMenuW(endings, MF_STRING, IDM_FILE_NL_CR, L"C&R (Classic Mac)");
    AppendMenuW(tools, MF_POPUP, (UINT)endings, L"&Line Endings");
    AppendMenuW(tools, MF_SEPARATOR, 0, NULL);
    AppendMenuW(tools, MF_STRING, IDM_TOOLS_QNMERGE, L"&Manage Quick Notes...");
    AppendMenuW(tools, MF_SEPARATOR, 0, NULL);
    AppendMenuW(tools, MF_STRING, IDM_FILE_OPTIONS, L"&Options");

    AppendMenuW(help, MF_STRING, IDM_HELP_ABOUT, L"&About Palmweaver");

    A.recentMenu = recent;
    A.recentShown = 0;

    /* CE 2.0 headers have no UINT_PTR: popup handles go as UINT (2089). */
    AppendMenuW(bar, MF_POPUP, (UINT)file, g_menuTitles[i++]);
    AppendMenuW(bar, MF_POPUP, (UINT)edit, g_menuTitles[i++]);
    AppendMenuW(bar, MF_POPUP, (UINT)view, g_menuTitles[i++]);
    AppendMenuW(bar, MF_POPUP, (UINT)tools, g_menuTitles[i++]);
#if PW_DEBUG_TOOLS
    AppendMenuW(bar, MF_POPUP, (UINT)debug, g_menuTitles[i++]);
#endif
    AppendMenuW(bar, MF_POPUP, (UINT)help, g_menuTitles[i++]);
    return bar;
}

/* The command bar keeps its own copy of the menu: change items there,
 * by command (2089, device). */
static void MenuState(void)
{
    HMENU m = A.cmdbar ? CommandBar_GetMenu(A.cmdbar, 0) : NULL;
    int i, s, e;

    UpdateRecentMenu();
    if (!m) return;
    EnableMenuItem(m, IDM_EDIT_UNDO, MF_BYCOMMAND | (Hist_CanUndo(&A.hist) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_EDIT_REDO, MF_BYCOMMAND | (Hist_CanRedo(&A.hist) ? MF_ENABLED : MF_GRAYED));
    /* Dimmed when they can't apply (WIG 95 ch. 7; CE's menu guide too):
     * Cut and Copy without a selection, Paste without text to paste,
     * Themed Selection on the Default theme (it only applies to the others). */
    View_GetSel(&s, &e);
    EnableMenuItem(m, IDM_EDIT_CUT, MF_BYCOMMAND | (s != e ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_EDIT_COPY, MF_BYCOMMAND | (s != e ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_EDIT_PASTE, MF_BYCOMMAND |
                   (IsClipboardFormatAvailable(CF_UNICODETEXT) || IsClipboardFormatAvailable(CF_TEXT)
                    ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, IDM_VIEW_THEMEDSEL, MF_BYCOMMAND | (A.theme > 0 ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(m, IDM_FILE_NL_CRLF, MF_BYCOMMAND | (A.newline == PW_NL_CRLF ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_FILE_NL_LF, MF_BYCOMMAND | (A.newline == PW_NL_LF ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_FILE_NL_CR, MF_BYCOMMAND | (A.newline == PW_NL_CR ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_VIEW_WORDWRAP, MF_BYCOMMAND | (A.wrap ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_VIEW_LINENUMS, MF_BYCOMMAND | (A.lineNums ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_VIEW_INVERSE, MF_BYCOMMAND | (A.inverse ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_VIEW_GUIDE, MF_BYCOMMAND | (A.showGuide ? MF_CHECKED : MF_UNCHECKED));
    for (i = 0; i < THEME_COUNT; i++) {
        CheckMenuItem(m, IDM_VIEW_THEME0 + i, MF_BYCOMMAND | (A.theme == i ? MF_CHECKED : MF_UNCHECKED));
    }
    CheckMenuItem(m, IDM_VIEW_THEMEDSEL, MF_BYCOMMAND | (A.themedSel ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_VIEW_SCROLLBARS, MF_BYCOMMAND | (A.scrollbars ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(m, IDM_VIEW_FULLSCREEN, MF_BYCOMMAND | (A.fullscreen ? MF_CHECKED : MF_UNCHECKED));
    /* one setting in both modes; the entry hint shows as on */
    CheckMenuItem(m, IDM_VIEW_STATUSBAR, MF_BYCOMMAND |
                  ((A.showStatus || (A.fullscreen && A.fsHint)) ? MF_CHECKED : MF_UNCHECKED));
#if PW_DEBUG_TOOLS
    CheckMenuItem(m, IDM_DEBUG_TIMING, MF_BYCOMMAND | (A.timing ? MF_CHECKED : MF_UNCHECKED));
#endif
}

/* ---- layout ----------------------------------------------------------- */

/* The window's own visible flag (IsWindowVisible also asks its parents,
 * which aren't visible yet during WM_CREATE). */
static int Shown(HWND w)
{
    return (GetWindowLongW(w, GWL_STYLE) & WS_VISIBLE) ? 1 : 0;
}

static void Layout(void)
{
    RECT rc, sr;
    int top = 0, sbh = 0, parts[3], i;
    int bar = !A.fullscreen || A.fsMenu;
    int line = LineShown();
    int status = A.fullscreen ? (!line && (A.showStatus || A.fsHint)) : A.showStatus;
    int lineH = 0;

    if (!A.main) return;
    GetClientRect(A.main, &rc);
    if (A.cmdbar) {
        if (Shown(A.cmdbar) != bar) ShowWindow(A.cmdbar, bar ? SW_SHOW : SW_HIDE);
        if (!A.fullscreen) top = CommandBar_Height(A.cmdbar);   /* fsMenu: over the text */
    }
    if (A.status) {
        if (Shown(A.status) != status) ShowWindow(A.status, status ? SW_SHOW : SW_HIDE);
        SendMessageW(A.status, WM_SIZE, 0, 0);
        if (status) {
            GetWindowRect(A.status, &sr);
            sbh = sr.bottom - sr.top;
        }
        parts[0] = rc.right * (A.timing ? 72 : 45) / 100;
        A.msgPartW = parts[0];
        parts[1] = rc.right * 78 / 100;
        parts[2] = -1;
        SendMessageW(A.status, SB_SETPARTS, 3, (LPARAM)parts);
        /* Text sent before the parts existed went nowhere: forget what
         * the cache thinks is shown and send it all again. */
        for (i = 0; i < 3; i++) {
            A.statusCache[i][0] = 1;   /* U+0001: matches no real text */
            A.statusCache[i][1] = 0;
        }
    }
    /* The status line: the last row, in the editor's font, under a rule.
     * Messages get what the right half's widest end leaves. */
    SetRectEmpty(&A.lineRect);
    if (line) {
        lineH = LineHeight();
        SetRect(&A.lineRect, 0, rc.bottom - lineH, rc.right, rc.bottom);
        A.msgPartW = rc.right - 2 * LINE_PAD - LINE_GAP - LineTextWidth(L"UTF-16 LE CRLF") + MSG_PAD;
        InvalidateLine();
    }
    View_Move(0, top, rc.right, rc.bottom - top - sbh - lineH);
    UpdateStatus();
}

/* ---- the editor font -------------------------------------------------- */

static int CALLBACK FaceFound(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{
    (void)lf;
    (void)tm;
    (void)type;
    *(int *)lp = 1;
    return 0;   /* one is enough */
}

/* Is a font family of this name installed? (A missing one would be
 * swapped for something else by the font mapper, silently.) */
static int FaceInstalled(const wchar_t *face)
{
    HDC dc = GetDC(NULL);
    int found = 0;

    if (!dc) return 1;   /* can't tell: let the mapper decide */
    EnumFontFamiliesW(dc, face, (FONTENUMPROC)FaceFound, (LPARAM)&found);
    ReleaseDC(NULL, dc);
    return found;
}

static HFONT MakeFont(const wchar_t *face, int size)
{
    LOGFONTW lf;
    static const LOGFONTW zero;

    lf = zero;
    lf.lfHeight = size;   /* > 0: cell height in px, as 0.3 */
    if (lstrcmpiW(face, FONT_DEFAULT_FACE) == 0) lf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN;
    Pw_StrCopy(lf.lfFaceName, LF_FACESIZE, face);
    return CreateFontIndirectW(&lf);
}

/*
 * Make A.fontFace at A.fontSize the editor's font (the view remakes its
 * control with it). A face that isn't installed becomes Courier New for
 * this session; the saved choice is left alone, in case it comes back.
 * On failure the old font stays.
 */
static int ApplyFont(void)
{
    HFONT f, old = A.font;
    int r = FONT_OK;

    if (!FaceInstalled(A.fontFace)) {
        Pw_StrCopy(A.fontFace, LF_FACESIZE, FONT_DEFAULT_FACE);
        r = FONT_FALLBACK;
    }
    f = MakeFont(A.fontFace, A.fontSize);
    if (!f) return FONT_FAILED;
    A.font = f;
    if (View_Hwnd()) View_SetFont(f);   /* none yet at startup: View_Create takes it */
    if (old) DeleteObject(old);
    if (LineShown()) Layout();   /* the line is a row of this font */
    return r;
}

/* "Font: Courier New, 14" (built by hand: the face comes from the system). */
static void SayFont(int r)
{
    wchar_t m[MSG_CHARS], n[12];

    if (r == FONT_FAILED) {
        SetMsg(L"Could not create that font");
        return;
    }
    Pw_StrCopy(m, MSG_CHARS, L"Font: ");
    Pw_StrAppend(m, MSG_CHARS, A.fontFace);
    Pw_StrAppend(m, MSG_CHARS, L", ");
    Pw_FormatInt(A.fontSize, n, 12);
    Pw_StrAppend(m, MSG_CHARS, n);
    if (r == FONT_FALLBACK) Pw_StrAppend(m, MSG_CHARS, L" (saved font not installed)");
    SetMsg(m);
}

/* Ctrl+= / Ctrl+- (dir +1 / -1) step through g_fontSizes; Ctrl+0 (dir 0)
 * goes back to the default size. Saved as it changes. */
static void DoFontSize(int dir)
{
    int old = A.fontSize, r;
    int size = dir ? Pw_StepInList(g_fontSizes, FONT_SIZES, A.fontSize, dir) : FONT_DEFAULT_SIZE;

    if (size == A.fontSize) {
        SetMsg(dir > 0 ? L"Already the largest font size"
             : dir < 0 ? L"Already the smallest font size"
                       : L"Already the default font size");
        return;
    }
    A.fontSize = size;
    r = ApplyFont();
    if (r == FONT_FAILED) A.fontSize = old;
    else SaveSetting(&A.fontSize);
    SayFont(r);
}

/* ---- full screen ------------------------------------------------------ */

/*
 * Full screen hides the command bar. The status, if View > Status Bar is
 * on (one setting in both modes), shows as the status line
 * (FullScreenStatus, on by default: a row of the editor's font,
 * PaintLine) or, with that off, the status bar. With HideTaskbar (on by default) the taskbar goes
 * too, and the window takes the whole screen: there is no other way to
 * cover it (HWND_TOPMOST isn't enough, V03_LESSONS; 0.3 also made the
 * window topmost, which kept it above other apps; 0.4 doesn't).
 *
 * Hiding the taskbar is a system-wide change, so it is kept small
 * (V03_LESSONS rule 9): only while Palmweaver is in front (WM_ACTIVATE),
 * and TaskbarHidden is saved first so that a start after a crash shows it
 * again (FixTaskbar). Full screen itself is never saved (owner).
 */
static void SetTaskbarHidden(int hide)
{
    HWND tb;

    hide = hide ? 1 : 0;
    if (hide == A.taskbarHidden) return;
    tb = FindWindowW(TASKBAR_CLASS, NULL);
    if (hide) {
        if (!tb) return;   /* no taskbar to hide */
        A.taskbarFlag = 1;
        SaveSetting(&A.taskbarFlag);   /* before hiding: a crash now is recoverable */
        ShowWindow(tb, SW_HIDE);
    } else {
        if (tb) ShowWindow(tb, SW_SHOW);
        A.taskbarFlag = 0;
        SaveSetting(&A.taskbarFlag);
    }
    A.taskbarHidden = hide;
}

/* At start: a previous run hid the taskbar and never showed it again. */
static void FixTaskbar(void)
{
    HWND tb;

    if (!A.taskbarFlag) return;
    tb = FindWindowW(TASKBAR_CLASS, NULL);
    if (tb) ShowWindow(tb, SW_SHOW);
    A.taskbarFlag = 0;
    SaveSetting(&A.taskbarFlag);
}

/* Is w ours: the main window, or owned by it (dialogs, message boxes, the
 * file picker), however deep? */
static int IsOurs(HWND w)
{
    HWND up;
    int i;

    for (i = 0; w && i < 8; i++) {
        if (w == A.main) return 1;
        up = GetWindow(w, GW_OWNER);
        w = up ? up : GetParent(w);
    }
    return 0;
}

/*
 * Themed selection: the selection in the theme's colours swapped (0.3).
 * CE has no per-control selection colour, so it takes SetSysColors on
 * COLOR_HIGHLIGHT/HIGHLIGHTTEXT, which changes every app (V03_LESSONS
 * rule 9). So, as with the taskbar:
 *   - ours only while the text has the focus, or the Replace dialog that
 *     shows a match selected in it; never while a menu is open (menus
 *     use the same colours: hw-proven 0.3);
 *   - the system's own are saved (SelHighlight, SelHighlightText) and
 *     marked (SelColorsSet) before ours go in, and a start after a crash
 *     puts them back (FixSelColors); exit clears the mark (SelDone).
 * Each change repaints every window, so nothing is set twice.
 */

/* Is a theme's selection wanted at all? With the option off, still yes if
 * the system's selection would vanish into the background (Blue's navy
 * is the usual highlight colour; Inverse on a grey screen). */
static int SelThemed(void)
{
    COLORREF hi = A.selOn ? (COLORREF)A.selOrig[0] : GetSysColor(COLOR_HIGHLIGHT);

    if (!A.colorsSet) return 0;
    if (A.colorScreen && A.theme > 0 && A.themedSel) return 1;
    return A.colBack == hi;
}

static void SetSelColors(int on)
{
    int el[2];
    COLORREF c[2], hi, ht;

    el[0] = COLOR_HIGHLIGHT;
    el[1] = COLOR_HIGHLIGHTTEXT;
    if (!on) {
        if (!A.selOn) return;
        c[0] = (COLORREF)A.selOrig[0];
        c[1] = (COLORREF)A.selOrig[1];
        SetSysColors(2, el, c);
        A.selOn = 0;
        return;
    }
    c[0] = A.colText;   /* selected text shows as the theme inverted */
    c[1] = A.colBack;
    if (A.selOn && c[0] == A.selCur[0] && c[1] == A.selCur[1]) return;
    if (!A.selOn) {
        /* The system's colours are in place: save them (if new) and the
         * mark, both before changing anything. */
        hi = GetSysColor(COLOR_HIGHLIGHT);
        ht = GetSysColor(COLOR_HIGHLIGHTTEXT);
        if (!A.selFlag || (COLORREF)A.selOrig[0] != hi || (COLORREF)A.selOrig[1] != ht) {
            A.selOrig[0] = (int)hi;
            A.selOrig[1] = (int)ht;
            SaveSetting(&A.selOrig[0]);
            SaveSetting(&A.selOrig[1]);
        }
        if (!A.selFlag) {
            A.selFlag = 1;
            SaveSetting(&A.selFlag);
        }
    }
    if (!SetSysColors(2, el, c)) return;
    A.selCur[0] = c[0];
    A.selCur[1] = c[1];
    A.selOn = 1;
}

/* Ours or the system's, for the window that has (or is getting) the
 * focus. SetSysColors costs ~1.4-2.0 s per call on the 620LX (pwbench),
 * so only engage it once text is actually selected; keepOn avoids a
 * restore stall when a selection collapses while still editing. */
static void SelUpdate(HWND focus, int keepOn)
{
    int want = 0, s = 0, e = 0;

    if (!A.selMenu && focus && SelThemed()) {
        if (focus == View_Hwnd() || Find_IsReplace(focus)) {
            View_GetSel(&s, &e);
            want = (s != e) || (keepOn && A.selOn);
        }
    }
    SetSelColors(want);
}

/* View hook: the text got or lost the focus. */
static void OnViewFocus(int gained, HWND other)
{
    SelUpdate(gained ? View_Hwnd() : other, 0);
}

/* Find hook: the Replace dialog was activated, or something else was.
 * Leaving it for one of ours, the focus decides (the text's hook); for
 * another app, the system's colours go back now. */
static void OnReplaceActivate(int active, HWND w)
{
    if (active) SelUpdate(w, 0);
    else if (!IsOurs(w)) SetSelColors(0);
}

/* A menu opened: system colours while it's open. */
static void SelMenuStart(void)
{
    A.selMenu = 1;
    SetSelColors(0);
}

/* ...and closed (WM_EXITMENULOOP; a key or command as a fallback). */
static void SelMenuDone(void)
{
    if (!A.selMenu) return;
    A.selMenu = 0;
    SelUpdate(GetFocus(), 0);
}

/* Exit: the system's colours, and the mark cleared. */
static void SelDone(void)
{
    SetSelColors(0);
    if (A.selFlag) {
        A.selFlag = 0;
        SaveSetting(&A.selFlag);
    }
}

/* At start: a previous run had its colours in place and never finished. */
static void FixSelColors(void)
{
    int el[2];
    COLORREF c[2];

    if (!A.selFlag) return;
    el[0] = COLOR_HIGHLIGHT;
    el[1] = COLOR_HIGHLIGHTTEXT;
    c[0] = (COLORREF)A.selOrig[0];
    c[1] = (COLORREF)A.selOrig[1];
    SetSysColors(2, el, c);
    A.selFlag = 0;
    SaveSetting(&A.selFlag);
}

/*
 * Full screen hides the command bar, but Alt alone still opens its menu
 * (the system does that). Show the bar while a menu is open so it's clear
 * where the menu came from: on top of the text, which doesn't move. It
 * goes when the menu ends: WM_EXITMENULOOP (in CE 2.0's headers, and 0.3
 * relied on it on the 620LX: V03_LESSONS), a command, or the next key or
 * tap as a fallback. CE 2.0's headers have no WM_MENUSELECT.
 */
static void MenuBarShow(void)
{
    if (!A.fullscreen || A.fsMenu || !A.cmdbar) return;
    A.fsMenu = 1;
    SetWindowPos(A.cmdbar, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
}

static void MenuBarDone(void)
{
    if (!A.fsMenu) return;
    A.fsMenu = 0;
    if (A.fullscreen && A.cmdbar) ShowWindow(A.cmdbar, SW_HIDE);
}

/* A menu title's letter (after its "&"), in upper case; 0 if none. */
static wchar_t MenuLetter(const wchar_t *s)
{
    wchar_t c;

    for (; *s; s++) {
        if (*s != L'&') continue;
        c = s[1];
        if (c == L'&') {   /* "&&" is a plain "&" */
            s++;
            continue;
        }
        return (c >= L'a' && c <= L'z') ? (wchar_t)(c - 32) : c;
    }
    return 0;
}

/*
 * WM_MENUCHAR: a letter no item of the open menu takes. On CE, Alt opens
 * the File menu outright (the desktop only lights the bar), so Alt then V
 * met File's items, matched none, and beeped (owner, 0.4.0.68). If the
 * letter is another menu's on the bar, walk there with Left/Right: the
 * command bar then does everything a tap would (its button, the bar in
 * full screen). keybd_event queues the keys behind this message.
 * MNC_SELECT of the first item (never a submenu here) first, so Right
 * can't open a highlighted submenu instead of moving on. Only from a
 * menu on the bar: in a nested one, Left/Right close and open. Returns
 * -1 when it isn't ours (default handling: the beep).
 */
static LRESULT MenuChar(WPARAM wp, LPARAM lp)
{
    HMENU bar = A.cmdbar ? CommandBar_GetMenu(A.cmdbar, 0) : NULL;
    wchar_t ch = (wchar_t)LOWORD(wp);
    int i, from = -1, to = -1, steps;
    BYTE vk;

    if (!bar || !lp) return -1;
    if (ch >= L'a' && ch <= L'z') ch = (wchar_t)(ch - 32);
    for (i = 0; i < NMENUS; i++) {
        if (GetSubMenu(bar, i) == (HMENU)lp) from = i;
        if (MenuLetter(g_menuTitles[i]) == ch) to = i;
    }
    if (from < 0 || to < 0) return -1;
    vk = (BYTE)(to > from ? VK_RIGHT : VK_LEFT);
    for (steps = to > from ? to - from : from - to; steps > 0; steps--) {
        keybd_event(vk, 0, KEYEVENTF_SILENT, 0);
        keybd_event(vk, 0, KEYEVENTF_KEYUP | KEYEVENTF_SILENT, 0);
    }
    return MAKELRESULT(0, MNC_SELECT);   /* its own letter: stay, no beep */
}

/* The command bar may own its menus rather than pass their messages to
 * us: catch WM_MENUCHAR here too, whichever window it goes to. */
static LRESULT CALLBACK CmdBarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT r;

    if (msg == WM_MENUCHAR) {
        r = MenuChar(wp, lp);
        if (r != -1) return r;
    }
    return CallWindowProcW(A.cmdbarProc, hwnd, msg, wp, lp);
}

static void SetFullScreen(int on)
{
    on = on ? 1 : 0;
    if (on == A.fullscreen || !A.main) return;
    A.fullscreen = on;
    A.fsMenu = 0;
    if (on) {
        GetWindowRect(A.main, &A.normalRect);
        if (A.hideTaskbar) SetTaskbarHidden(1);
        if (A.taskbarHidden) {
            A.fsSized = 1;
            SetWindowPos(A.main, NULL, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                         GetSystemMetrics(SM_CYSCREEN), SWP_NOZORDER);
        }
        /* The menu is gone: say how to come back. With the status hidden,
         * it comes up for the message and goes with it (ClearMsg). */
        A.fsHint = !A.showStatus;
        Layout();
        SetMsg(L"Full screen (Esc or Alt+Enter to exit)");
    } else {
        A.fsHint = 0;
        SetTaskbarHidden(0);   /* maybe already shown (another app was in front) */
        if (A.fsSized) {
            A.fsSized = 0;
            SetWindowPos(A.main, NULL, A.normalRect.left, A.normalRect.top,
                         A.normalRect.right - A.normalRect.left,
                         A.normalRect.bottom - A.normalRect.top, SWP_NOZORDER);
        }
        Layout();
    }
}

/* ---- commands --------------------------------------------------------- */

#if PW_DEBUG_TOOLS
/* mkcab.py tells a Debug build by "debug tools" in it: the fallback box
 * below keeps it. */
#define ABOUT_DEBUG L" (debug tools)"
#define ABOUT_DEBUG_IN L" Debug"   /* inside About's "(SH3...)" */
#else
#define ABOUT_DEBUG L""
#define ABOUT_DEBUG_IN L""
#endif

#if PW_DEBUG_TOOLS
#define VOL_TEXT_CHARS 1024   /* the list's text; longer lists are cut */

/*
 * Debug > List Volumes: every folder in the root, its attributes, and
 * which look like cards. CE shows a mounted card as a root folder with
 * FILE_ATTRIBUTE_TEMPORARY whatever its name ("Storage Card" on 2.0,
 * often renamed "Disk" on the owner's 2.11/3.0 devices, which 0.3's
 * "\Storage Card*" missed). This checks that on real devices before
 * Quick Note relies on it (PLAN: Quick Note).
 */
static void ListVolumes(void)
{
    wchar_t text[VOL_TEXT_CHARS], num[48];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    DWORD at;
    int dirs = 0, files = 0, cards = 0;

    text[0] = 0;
    h = FindFirstFileW(L"\\*", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            at = fd.dwFileAttributes;
            if (!(at & FILE_ATTRIBUTE_DIRECTORY)) {
                files++;
                continue;
            }
            dirs++;
            Pw_StrAppend(text, VOL_TEXT_CHARS, L"\\");
            Pw_StrAppend(text, VOL_TEXT_CHARS, fd.cFileName);   /* not through wsprintf */
            wsprintfW(num, L"   0x%04lX", (unsigned long)at);
            Pw_StrAppend(text, VOL_TEXT_CHARS, num);
            if (at & FILE_ATTRIBUTE_TEMPORARY) {
                cards++;
                Pw_StrAppend(text, VOL_TEXT_CHARS, L"   card");
            }
            Pw_StrAppend(text, VOL_TEXT_CHARS, L"\n");
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    wsprintfW(num, L"\n%d folder%s (%d card%s), %d file%s in \\",
              dirs, dirs == 1 ? L"" : L"s", cards, cards == 1 ? L"" : L"s",
              files, files == 1 ? L"" : L"s");
    Pw_StrAppend(text, VOL_TEXT_CHARS, num);
    MessageBoxW(A.main, text, L"Volumes", MB_OK | MB_ICONINFORMATION);
}
#endif

/* The processor the program was built for, for About's Build line
 * (2089's test; x86em defines _WIN32_WCE_EMULATION). */
#if defined(_WIN32_WCE_EMULATION)
#define ABOUT_CPU L"x86 emulator"
#elif defined(SH3) || defined(_SH3_)
#define ABOUT_CPU L"SH3"
#elif defined(SH4) || defined(_SH4_)
#define ABOUT_CPU L"SH4"
#elif defined(MIPS) || defined(_MIPS_)
#define ABOUT_CPU L"MIPS"
#elif defined(ARM) || defined(_ARM_)
#define ABOUT_CPU L"ARM"
#elif defined(PPC) || defined(_PPC_)
#define ABOUT_CPU L"PowerPC"
#elif defined(x86) || defined(_X86_)
#define ABOUT_CPU L"x86"
#else
#define ABOUT_CPU L"Windows CE"
#endif

static HFONT g_aboutFont;   /* About's name: 12-point bold Tahoma */

/*
 * About Palmweaver (IDD_ABOUT): the layout is the resource's; the
 * copyright, the version line ("Version 0.4.0 (SH3)") and the name's font
 * are set here. The font is made outright: 2089 found one copied from the
 * dialog's font didn't take on CE.
 */
#define ABOUT_VER_CHARS 64   /* "Version 0.4.0.117 (x86 emulator Debug)" is 39 */

static BOOL CALLBACK AboutProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    static const LOGFONTW zero;
    wchar_t ver[ABOUT_VER_CHARS];
    LOGFONTW lf;
    RECT o, d;
    HDC dc;

    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        GetWindowRect(A.main, &o);
        GetWindowRect(dlg, &d);
        o.left += ((o.right - o.left) - (d.right - d.left)) / 2;
        o.top += ((o.bottom - o.top) - (d.bottom - d.top)) / 2;
        if (o.left < 0) o.left = 0;   /* larger than the window: keep the */
        if (o.top < 0) o.top = 0;     /* caption on the screen */
        MoveWindow(dlg, o.left, o.top, d.right - d.left, d.bottom - d.top, FALSE);
        SetDlgItemTextW(dlg, IDC_ABOUT_COPYRIGHT, L"Copyright \x00A9 NFINIT systems 2026");
        /* Joined here, not as one literal: the version must stay a string
         * of its own, which is how mkcab.py tells a build's version. */
        Pw_StrCopy(ver, ABOUT_VER_CHARS, L"Version ");
        Pw_StrAppend(ver, ABOUT_VER_CHARS, PALMWEAVER_VERSION);
        Pw_StrAppend(ver, ABOUT_VER_CHARS, L" (" ABOUT_CPU ABOUT_DEBUG_IN L")");
        SetDlgItemTextW(dlg, IDC_ABOUT_VERSION, ver);
        lf = zero;
        dc = GetDC(dlg);
        lf.lfHeight = dc ? -(12 * GetDeviceCaps(dc, LOGPIXELSY) / 72) : -16;
        if (dc) ReleaseDC(dlg, dc);
        lf.lfWeight = FW_BOLD;
        lf.lfCharSet = DEFAULT_CHARSET;
        Pw_StrCopy(lf.lfFaceName, LF_FACESIZE, L"Tahoma");
        g_aboutFont = CreateFontIndirectW(&lf);
        if (g_aboutFont) {
            SendMessageW(GetDlgItem(dlg, IDC_ABOUT_TITLE), WM_SETFONT, (WPARAM)g_aboutFont, TRUE);
        }
        /* Nothing in About takes focus, so the dialog does, asks for every
         * key and closes on Enter or Esc itself: CE's dialog manager sent
         * no IDOK/IDCANCEL here (owner, x86em, 0.4.0.98). */
        SetFocus(dlg);
        return FALSE;
    case WM_GETDLGCODE:
        SetWindowLong(dlg, DWL_MSGRESULT, DLGC_WANTALLKEYS);
        return TRUE;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:   /* what a window gets when no window has focus */
        if (wp == VK_RETURN || wp == VK_ESCAPE) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    case WM_DESTROY:
        if (g_aboutFont) {
            DeleteObject(g_aboutFont);
            g_aboutFont = NULL;
        }
        break;
    }
    return FALSE;
}

/* Help > About Palmweaver. Without the dialog (out of memory), the old
 * message box says the same in brief. */
#if PW_DEBUG_TOOLS
/* "name: l,t r,b (w x h)" for one rectangle, appended to text. */
static void AddRect(wchar_t *text, int cap, const wchar_t *name, const RECT *r)
{
    wchar_t t[96];

    wsprintfW(t, L"%s: %d,%d %d,%d (%d x %d)\n", name, (int)r->left, (int)r->top,
              (int)r->right, (int)r->bottom, (int)(r->right - r->left), (int)(r->bottom - r->top));
    Pw_StrAppend(text, cap, t);
}

/*
 * Debug > Window Geometry: the screen, the work area, the main window,
 * its client area, the view's control and scrollbar, the status bar and
 * the full-screen status line, in screen coordinates (the line in client
 * ones), and the full-screen flags. For the line drawn off the bottom of
 * x86em's screen (0.4.0.66).
 */
static void ShowGeometry(void)
{
    wchar_t text[VOL_TEXT_CHARS], t[160];
    RECT r;

    text[0] = 0;
    wsprintfW(t, L"Screen: %d x %d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    Pw_StrAppend(text, VOL_TEXT_CHARS, t);
#ifdef SPI_GETWORKAREA   /* not sure CE 2.0's headers have it */
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0)) AddRect(text, VOL_TEXT_CHARS, L"Work area", &r);
#endif
    GetWindowRect(A.main, &r);
    AddRect(text, VOL_TEXT_CHARS, L"Window", &r);
    GetClientRect(A.main, &r);
    AddRect(text, VOL_TEXT_CHARS, L"Client", &r);
    if (View_Hwnd()) {
        GetWindowRect(View_Hwnd(), &r);
        AddRect(text, VOL_TEXT_CHARS, L"Text", &r);
    }
    if (A.status) {
        GetWindowRect(A.status, &r);
        AddRect(text, VOL_TEXT_CHARS, Shown(A.status) ? L"Status bar" : L"Status bar (hidden)", &r);
    }
    AddRect(text, VOL_TEXT_CHARS, L"Line (client)", &A.lineRect);
    wsprintfW(t, L"\nfull %d, sized %d, taskbar hidden %d, line option %d, status %d, hint %d, line shown %d",
              A.fullscreen, A.fsSized, A.taskbarHidden, A.textStatus, A.showStatus, A.fsHint, LineShown());
    Pw_StrAppend(text, VOL_TEXT_CHARS, t);
    MessageBoxW(A.main, text, L"Window Geometry", MB_OK | MB_ICONINFORMATION);
}
#endif

static void ShowAbout(void)
{
    if (DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_ABOUT), A.main,
                        (DLGPROC)AboutProc, 0) == -1) {
        MessageBoxW(A.main, L"Palmweaver " PALMWEAVER_VERSION L"\n" ABOUT_CPU ABOUT_DEBUG,
                    L"About Palmweaver", MB_OK | MB_ICONINFORMATION);
    }
    View_Focus();
}

static void Command(int id)
{
    /* Any command ends a temporary status message, and the menu it came
     * from (full screen). */
    ClearMsg();
    MenuBarDone();
    SelMenuDone();

    switch (id) {
    case IDM_FILE_NEW:    DoNew(); break;
    case IDM_FILE_OPEN:   DoOpen(); break;
    case IDM_FILE_QUICKNOTE: DoQuickNote(); break;
    case IDM_FILE_SAVE:   DoSave(); break;
    case IDM_FILE_SAVEAS: DoSaveAs(); break;
    case IDM_FILE_OPTIONS: DoOptions(); break;
    case IDM_TOOLS_QNMERGE: DoManageNotes(); break;
    case IDM_FILE_NL_CRLF: SetNewline(PW_NL_CRLF); break;
    case IDM_FILE_NL_LF:   SetNewline(PW_NL_LF); break;
    case IDM_FILE_NL_CR:   SetNewline(PW_NL_CR); break;
    case IDM_FILE_EXIT:   SendMessageW(A.main, WM_CLOSE, 0, 0); return;

    case IDM_EDIT_UNDO:
        if (!View_Undo()) SetMsg(L"Nothing to undo");
        break;
    case IDM_EDIT_REDO:
        if (!View_Redo()) SetMsg(L"Nothing to redo");
        break;
    case IDM_EDIT_CUT:       View_Cut(); break;
    case IDM_EDIT_COPY:      View_Copy(); break;
    case IDM_EDIT_PASTE:     View_Paste(); break;
    case IDM_EDIT_SELECTALL: View_SelectAll(); break;
    case IDM_EDIT_FIND:      Find_ShowFind(); break;
    case IDM_EDIT_FINDNEXT:  Find_Next(); break;
    case IDM_EDIT_REPLACE:
        /* Modeless: it keeps the focus. The View_Focus below took it back
         * as soon as the dialog opened (0.4.0.19-20 on the 620LX). */
        Find_ShowReplace();
        return;
    case IDM_EDIT_GOTO:      Find_ShowGoTo(); break;
    case IDM_EDIT_CUTLINE:   DoCutLine(); break;
    case IDM_EDIT_INSDATE:   DoInsertDate(PW_DATE); break;
    case IDM_EDIT_INSTIME:   DoInsertDate(PW_TIME); break;
    case IDM_EDIT_INSDATETIME: DoInsertDate(PW_DATETIME); break;
    case IDM_EDIT_INSRULE:   DoInsertRule(); break;
    case IDM_EDIT_REFLOW:    DoReflow(); break;

    case IDM_VIEW_WORDWRAP:
        if (View_SetWrap(!A.wrap)) {
            A.wrap = !A.wrap;
            SaveSetting(&A.wrap);
        }
        break;
    case IDM_VIEW_LINENUMS:
        A.lineNums = !A.lineNums;
        View_SetLineNumbers(A.lineNums);
        SaveSetting(&A.lineNums);
        break;
    case IDM_VIEW_INVERSE:
        A.inverse = !A.inverse;
        ApplyColors();
        SaveSetting(&A.inverse);
        break;
    case IDM_VIEW_GUIDE:
        A.showGuide = !A.showGuide;
        ApplyGuide();
        SaveSetting(&A.showGuide);
        break;
    case IDM_VIEW_THEME0:
    case IDM_VIEW_THEME0 + 1:
    case IDM_VIEW_THEME0 + 2:
    case IDM_VIEW_THEME0 + 3:
        A.theme = id - IDM_VIEW_THEME0;
        ApplyColors();
        SaveSetting(&A.theme);
        break;
    case IDM_VIEW_THEMEDSEL:
        A.themedSel = !A.themedSel;
        SelUpdate(GetFocus(), 0);
        SaveSetting(&A.themedSel);
        break;
    case IDM_VIEW_STATUSBAR:
        /* One setting in both modes (0.4.0.112). Up only for the entry
         * hint counts as shown: Alt+B then hides it. */
        A.showStatus = !(A.showStatus || (A.fullscreen && A.fsHint));
        A.fsHint = 0;
        Layout();
        SaveSetting(&A.showStatus);
        break;
    case IDM_VIEW_SCROLLBARS:
        /* Saved, in full screen too (as 0.3): hiding them is part of
         * making the most of the screen. */
        if (View_SetScrollbars(!A.scrollbars)) {
            A.scrollbars = !A.scrollbars;
            SaveSetting(&A.scrollbars);
        } else {
            NoMemory(L"change the scroll bars");
        }
        break;
    case IDM_VIEW_FULLSCREEN:
        SetFullScreen(!A.fullscreen);
        break;
    case IDM_VIEW_FONTLARGER:  DoFontSize(1); break;
    case IDM_VIEW_FONTSMALLER: DoFontSize(-1); break;
    case IDM_VIEW_FONTDEFAULT: DoFontSize(0); break;

#if PW_DEBUG_TOOLS
    case IDM_DEBUG_TIMING:
        A.timing = !A.timing;
        View_SetTiming(A.timing);
        Layout();   /* the readout gets a wider status part */
        SetMsg(A.timing ? L"Timing on (times shown here)"
                        : L"Timing off");
        break;

    case IDM_DEBUG_VOLUMES: ListVolumes(); break;
    case IDM_DEBUG_GEOMETRY: ShowGeometry(); break;
#endif

    case IDM_HELP_ABOUT: ShowAbout(); break;

    default:
        if (id >= IDM_FILE_RECENT && id < IDM_FILE_RECENT + PW_RECENT_MAX) {
            DoOpenRecent(id - IDM_FILE_RECENT);
        }
        break;
    }
    View_Focus();
}

/* ---- the main window -------------------------------------------------- */

static int OnCreate(HWND hwnd)
{
    PwViewHooks hooks;
    int font;
    HDC dc;

    A.main = hwnd;

    /* Themes need colour (0.3's test; the menu depends on it). */
    dc = GetDC(NULL);
    if (dc) {
        A.colorScreen = GetDeviceCaps(dc, BITSPIXEL) > 4;
        ReleaseDC(NULL, dc);
    }

    A.cmdbar = CommandBar_Create(g_hInst, hwnd, ID_CMDBAR);
    if (A.cmdbar) {
        CommandBar_InsertMenubarEx(A.cmdbar, NULL, (LPTSTR)BuildMenu(), 0);
        CommandBar_AddAdornments(A.cmdbar, 0, 0);
        A.cmdbarProc = (WNDPROC)GetWindowLongW(A.cmdbar, GWL_WNDPROC);
        if (A.cmdbarProc) SetWindowLongW(A.cmdbar, GWL_WNDPROC, (LONG)CmdBarProc);
    }

    A.status = CreateWindowW(STATUSCLASSNAMEW, NULL,
                             WS_CHILD | (A.showStatus ? WS_VISIBLE : 0),
                             0, 0, 0, 0, hwnd, (HMENU)ID_STATUSBAR, g_hInst, NULL);

    /* A size not in the list (registry edited by hand) is the default. */
    if (Pw_IndexInList(g_fontSizes, FONT_SIZES, A.fontSize) < 0) A.fontSize = FONT_DEFAULT_SIZE;
    font = ApplyFont();   /* A.font; NULL (the system font) if it fails */

    View_SetTabWidth(A.tabSize);   /* before the control is made */
    hooks.shortcut = AppShortcut;
    hooks.textChanged = OnTextChanged;
    hooks.caretMoved = OnCaretMoved;
    hooks.problem = OnProblem;
    hooks.message = SetMsg;
    hooks.focus = OnViewFocus;
    if (!View_Create(hwnd, g_hInst, ID_EDIT, &A.doc, &A.hist, A.font, A.wrap, A.scrollbars, &hooks)) {
        return 0;
    }
    View_SetLineNumbers(A.lineNums);
    View_SetTabSpaces(A.useTabs ? 0 : A.tabSize);
    ApplyColors();
    Find_Init(hwnd, g_hInst, &A.doc, &A.hist, SetMsg);
    Find_SetActivateHook(OnReplaceActivate);
    Layout();
    View_Focus();
    TitleChanged();
    if (font == FONT_FALLBACK) SayFont(font);
    else SetMsg(L"Palmweaver " PALMWEAVER_VERSION);
    return 1;
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        return OnCreate(hwnd) ? 0 : -1;

    case WM_SIZE:
        Layout();
        return 0;

    case WM_SETFOCUS:
        View_Focus();
        return 0;

    case WM_ACTIVATE:
        /* Full screen: the taskbar is hidden only while we're in front.
         * Which window took over is checked once it has (a posted
         * message), so our own dialogs don't bring it back. */
        if (A.fullscreen && A.hideTaskbar) {
            if (LOWORD(wp) == WA_INACTIVE) PostMessageW(hwnd, PWM_CHECKFRONT, 0, 0);
            else if (A.fsSized) SetTaskbarHidden(1);
        }
        break;

    case PWM_RELAYOUT:
        Layout();
        return 0;

    case PWM_PROBLEM:
        if (A.problems) ShowProblems();
        return 0;

    case WM_PAINT: {   /* only the status line is ours to draw */
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);

        if (dc) {
            PaintLine(dc);
            EndPaint(hwnd, &ps);
        }
        return 0;
    }

    case PWM_QN_QUERY:
        return A.quickNote ? QN_ANSWER : 0;

    case PWM_NOTE_QUERY:
        return HoldsNote() ? QN_ANSWER : 0;

    case PWM_QN_ACTIVATE:
        if (A.quickNote) {
            ShowWindow(hwnd, SW_SHOWNORMAL);
            SetForegroundWindow(hwnd);
            /* Disabled: a dialog or question is open here. Its loop passes
             * this on, and the document mustn't change under it. */
            if (IsWindowEnabled(hwnd)) QuickNoteHere();
        }
        return 0;

    case PWM_CHECKFRONT:
        if (A.fullscreen && !IsOurs(GetForegroundWindow())) SetTaskbarHidden(0);
        return 0;

    case WM_TIMER:
        if (wp == MSG_TIMER_ID) {
            ClearMsg();
            return 0;
        }
        if (wp == LINE_TIMER_ID) {   /* typing paused: the status line catches up */
            KillTimer(hwnd, LINE_TIMER_ID);
            InvalidateLine();
            return 0;
        }
        break;

    case WM_VSCROLL:
        if (View_OnScroll(wp, lp)) return 0;
        break;

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        LRESULT brush;
        if (View_OnCtlColor(msg, wp, lp, &brush)) return brush;
        break;
    }

    case WM_ENTERMENULOOP:
        SelMenuStart();
        break;

    case WM_INITMENUPOPUP:
        SelMenuStart();   /* already, unless WM_ENTERMENULOOP didn't come */
        MenuState();
        MenuBarShow();
        break;

    case WM_EXITMENULOOP:
        MenuBarDone();
        SelMenuDone();
        break;

    case WM_MENUCHAR: {
        LRESULT r = MenuChar(wp, lp);
        if (r != -1) return r;
        break;
    }


    case WM_COMMAND:
        if (LOWORD(wp) == ID_EDIT) {
            if (HIWORD(wp) == EN_CHANGE) View_OnEditChange();
            return 0;
        }
        /* IDOK (1) and IDCANCEL (2) are never menu commands. */
        if (LOWORD(wp) > IDCANCEL) Command(LOWORD(wp));
        return 0;

    case WM_CLOSE:
        if (PromptSave()) DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, MSG_TIMER_ID);
        KillTimer(hwnd, LINE_TIMER_ID);
        SetTaskbarHidden(0);
        Find_Close();     /* focuses the text: themed selection again... */
        View_Destroy();
        SelDone();        /* ...so the system's colours go back after */
        if (A.cmdbar) CommandBar_Destroy(A.cmdbar);
        A.cmdbar = NULL;
        A.status = NULL;
        if (A.font) DeleteObject(A.font);
        A.font = NULL;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/*
 * A file named on the command line (Explorer on CE 2.11 and later, or a
 * shell; parsing rules in cmdline.h), opened as File > Open would, once
 * the window is up. If it can't be, the error says so and the document
 * stays a new one. 0.3 took no file argument.
 */
static void OpenArgument(const wchar_t *cmd)
{
    wchar_t file[MAX_PATH];

    if (Cmd_FilePath(cmd, file, MAX_PATH) == PW_ETOOBIG) {
        MessageBoxW(A.main, L"The file name given to Palmweaver is too long to open.",
                    APP_NAME, MB_OK | MB_ICONERROR);
        return;
    }
    if (file[0] && OpenPath(file)) AddRecent(file);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                   LPWSTR lpCmdLine, int nCmdShow)
{
    WNDCLASSW wc;
    MSG msg;
    HWND hwnd;
    LONG style;

    (void)hPrevInstance;
    g_hInst = hInstance;

    /* /quicknote: the Quick Note window. If there is one already, bring
     * it up instead (as 0.3). */
    A.quickNote = Cmd_HasSwitch(lpCmdLine, L"quicknote");
    if (A.quickNote) {
        hwnd = FindQuickNote(NULL);
        if (hwnd) {
            ActivateQuickNote(hwnd);
            return 0;
        }
    }

    {
        PwSettingsStore store;
        Reg_GetStore(&store);
        Settings_Load(g_settings, SETTINGS_COUNT, &store);
        FixTaskbar();
        FixSelColors();
        if (A.lastDir[0]) FilePickerSetLastDir(A.lastDir);
        LoadRecent();
    }
    A.encoding = PW_ENC_ACP;   /* as File > New */
    A.newline = NewFileNewline();
    A.lastDirty = -1;
    if (Doc_Init(&A.doc) != PW_OK) return 1;
    Hist_Init(&A.hist, HIST_MAX_STEPS, HIST_MAX_BYTES);

    InitCommonControls();

    wc.style = 0;
    wc.lpfnWndProc = MainWndProc;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 0;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_PALMWEAVER));
    wc.hCursor = NULL;   /* CE: the wait cursor sticks otherwise (0.3) */
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = NULL;
    wc.lpszClassName = APP_CLASS;
    if (!RegisterClassW(&wc)) return 1;

    /* Overlapped, as 0.3 (no WS_POPUP: popups get no taskbar button). */
    hwnd = CreateWindowW(APP_CLASS, APP_NAME, WS_VISIBLE,
                         CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                         NULL, NULL, hInstance, NULL);
    if (!hwnd) return 1;

    /* The emulator may add a caption to an overlapped window (2089). */
    style = GetWindowLongW(hwnd, GWL_STYLE);
    if (style & WS_CAPTION) {
        SetWindowLongW(hwnd, GWL_STYLE, style & ~WS_CAPTION);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }

    SendMessageW(hwnd, WM_SETICON, ICON_SMALL,
                 (LPARAM)LoadImage(hInstance, MAKEINTRESOURCE(IDI_PALMWEAVER),
                                   IMAGE_ICON, 16, 16, 0));
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    if (A.quickNote) QuickNoteHere();
    else OpenArgument(lpCmdLine);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (Find_DialogMessage(&msg)) continue;   /* Replace: Tab, Enter, Esc */
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Hist_Free(&A.hist);
    Doc_Free(&A.doc);
    return (int)msg.wParam;
}
