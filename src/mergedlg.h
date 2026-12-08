/*
 * mergedlg.h - Tools > Merge Quick Notes: gathers every volume's notes
 * into one volume's notes folder (app layer; the rules are qnmerge.c's).
 */
#ifndef MERGEDLG_H
#define MERGEDLG_H

#include <windows.h>

typedef struct {
    /* in */
    const wchar_t *chosen;   /* the stored Quick Note choice (QuickNoteCard):
                              * that volume is offered first */
    const wchar_t *path;     /* the notes path (QuickNotePath, stored form) */
    const wchar_t *busy;     /* the file this window has open ("" if none):
                              * no merge while it is a note */
    /* out, when Merge_Show returns 1 */
    int prefer;              /* make the destination the Preferred volume */
    wchar_t card[MAX_PATH];  /* the destination card's name; "" = device memory */
} MergeArgs;

/*
 * Look for notes, show the dialog, and merge if asked; the outcome is
 * told in a message box. 1 if a merge ran (files may have moved, even
 * if it stopped on an error); 0 if nothing was done.
 */
int Merge_Show(HWND owner, HINSTANCE inst, MergeArgs *a);

#endif /* MERGEDLG_H */
