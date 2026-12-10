/*
 * mergedlg.h - Tools > Manage Quick Notes (was Merge Quick Notes, until
 * 0.4.0.104): where Quick Notes go (the Location page, Options' Quick Note
 * controls) and gathering every volume's notes there (the Merge page; the
 * rules are qnmerge.c's). App layer.
 */
#ifndef MERGEDLG_H
#define MERGEDLG_H

#include <windows.h>
#include "optdlg.h"   /* PwQnChoice */

typedef struct {
    /* in */
    PwQnChoice qn;           /* where notes go now (as for Options); the
                              * dialog's copy of what is saved, kept up to
                              * date when it saves */
    const wchar_t *busy;     /* the file this window has open ("" if none):
                              * no merge while it is a note */
    /* The app's side. other: a window with a note open (no merge while
     * there is one), else NULL. save: store q as where notes go (place:
     * the volume changed, else only the path); 0 if it couldn't (the
     * reason told, over parent), then nothing changed. */
    HWND (*other)(void);
    int  (*save)(HWND parent, const PwQnChoice *q, int place);
} ManageArgs;

/*
 * The dialog. OK (title bar, Enter) saves the Location page if it
 * changed; Merge saves it, then merges into that volume, tells how it
 * went and closes. 1 if a merge ran (files may have moved, even if it
 * stopped on an error); 0 if not.
 */
int Manage_Show(HWND owner, HINSTANCE inst, ManageArgs *a);

#endif /* MERGEDLG_H */
