/*
 * optdlg.h - The Options window (File > Options).
 *
 * A modal dialog (IDD_OPTIONS in palmweaver.rc) over the settings that
 * have no menu item: what the Tab key types, its width, the reflow
 * column, the editor font, and whether full screen hides the taskbar.
 * The font list is every installed family except symbol fonts. The
 * caller copies its values in and saves what changed; the dialog only
 * edits the struct. View toggles stay on the View menu.
 *
 * 0.3's Options had tabs (Editor / Display / Storage) for settings 0.4
 * hasn't brought back yet; Quick Note storage joins this window with
 * its feature (themes went to View > Theme). 0.3 also ignored invalid numbers silently;
 * here they are refused with a message and the box is focused.
 */
#ifndef OPTDLG_H
#define OPTDLG_H

#include <windows.h>

typedef struct PwOptions {
    int useTabs;    /* 1 = Tab types a tab, 0 = spaces */
    int tabSize;    /* 1-8: spaces to the next stop this wide */
    int colLimit;   /* 20-200: Reflow wraps here */
    int hideTaskbar; /* 1 = full screen hides the taskbar too */
    wchar_t fontFace[LF_FACESIZE];   /* the editor font's family */
    int fontSize;   /* its size: one of sizes[] */
    const int *sizes;   /* in: the sizes to offer, ascending */
    int nSizes;
    int fixedOnly;  /* the font list shows fixed-width families only */
} PwOptions;

#define OPT_CANCEL 0   /* nothing changed */
#define OPT_OK     1   /* *o holds the new values (maybe the same ones) */
#define OPT_RESET  2   /* Reset All was confirmed: *o is untouched */

int Opt_Show(HWND owner, HINSTANCE inst, PwOptions *o);

#endif /* OPTDLG_H */
