/*
 * optdlg.h - The Options window (Tools > Options).
 *
 * A modal dialog (IDD_OPTIONS in palmweaver.rc) over the settings that
 * have no menu item, on three pages: Editor (what the Tab key types, its
 * width, the reflow column, line endings), Display (the editor font,
 * whether full screen hides the taskbar) and Quick Note (the preferred
 * volume: device memory or one of the cards that are in; and the notes
 * folder's path inside it).
 * The font list is every installed family except symbol fonts. The
 * caller copies its values in and saves what changed; the dialog only
 * edits the struct. View toggles stay on the View menu.
 *
 * 0.3's Options had the same tabs (its third was Storage: "prefer a
 * card"; themes went to View > Theme). 0.3 also ignored invalid numbers
 * silently; here they are refused with a message, on the box's page.
 */
#ifndef OPTDLG_H
#define OPTDLG_H

#include <windows.h>

#define OPT_MAX_CARDS 8   /* = QN_MAX_CARDS (qnstore.h) */

typedef struct PwOptions {
    int useTabs;    /* 1 = Tab types a tab, 0 = spaces */
    int tabSize;    /* 1-8: tab stops this many columns apart (shown, and typed as spaces) */
    int colLimit;   /* 20-200: Reflow wraps here */
    int autoWrap;   /* 1 = typing past colLimit wraps the word */
    int hideTaskbar; /* 1 = full screen hides the taskbar too */
    int textStatus; /* 1 = full screen shows a text status line, not the bar */
    int lineReverse; /* 1 = that line in reverse video */
    int fullPaths;  /* 1 = Recent Files and the save prompt show full paths */
    wchar_t fontFace[LF_FACESIZE];   /* the editor font's family */
    int fontSize;   /* its size: one of sizes[] */
    const int *sizes;   /* in: the sizes to offer, ascending */
    int nSizes;
    int fixedOnly;  /* the font list shows fixed-width families only */
    int newlineMode; /* OPT_NL_*: line endings for opened and new files */
    /* Quick Note: where notes go. */
    int nCards;     /* in: cards to offer (up to OPT_MAX_CARDS) */
    const wchar_t *cards[OPT_MAX_CARDS];   /* in: their names (root folders) */
    int qnPlace;    /* in/out: a card (index into cards), OPT_QN_DEVICE, or
                     * OPT_QN_MISSING (the chosen card isn't in; offered
                     * only when it is the choice coming in) */
    wchar_t qnCard[MAX_PATH];   /* out: the chosen card's name, when qnPlace >= 0 */
    wchar_t qnPath[MAX_PATH];   /* in/out: the notes path, stored form
                                 * (QNote_NormalizePath); typed "/" or "\\" */
} PwOptions;

#define OPT_QN_DEVICE  (-1)   /* device memory */
#define OPT_QN_MISSING (-2)   /* keep the chosen card, though it isn't in */

/* Line endings (0.3's NewlineMode values). Auto: each file keeps its own,
 * new files get CRLF. CRLF or LF: files are converted to it as they open
 * (saved that way), and new files use it. Tools > Line Endings changes
 * one document either way. */
#define OPT_NL_AUTO 0
#define OPT_NL_CRLF 1
#define OPT_NL_LF   2

#define OPT_CANCEL 0   /* nothing changed */
#define OPT_OK     1   /* *o holds the new values (maybe the same ones) */
#define OPT_RESET  2   /* Reset All was confirmed: *o is untouched */

int Opt_Show(HWND owner, HINSTANCE inst, PwOptions *o);

#endif /* OPTDLG_H */
