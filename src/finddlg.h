/*
 * finddlg.h - Find, Find Next, Replace and Go to Line.
 *
 * The dialogs are resources (palmweaver.rc). Searching is search.c over the
 * whole document; the view only shows the result (View_Reveal) and mirrors
 * replacements (View_DocWillChange / View_DocChanged).
 *
 *   Find        modal; closes and searches. Find Next repeats it.
 *   Replace     modeless; stays open. Replace swaps the selection if it is
 *               a match and moves to the next one; otherwise it selects the
 *               next match first (0.3's normal-mode rule, now the only one).
 *               Replace All is one undo step.
 *   Go to Line  modal; caret to the start of the line.
 *
 * Search text and Match case last for the session (as 0.3).
 */
#ifndef FINDDLG_H
#define FINDDLG_H

#include <windows.h>
#include "history.h"

void Find_Init(HWND owner, HINSTANCE inst, PwDoc *doc, PwHistory *hist,
               void (*message)(const wchar_t *text));

void Find_ShowFind(void);
void Find_Next(void);        /* opens Find if nothing was searched yet */
void Find_ShowReplace(void);
void Find_ShowGoTo(void);

/* The message loop gives each message to this first (Tab, Enter and Esc
 * in the modeless Replace dialog). 1 if it was handled. */
int  Find_DialogMessage(MSG *msg);

/* Close the Replace dialog if open (e.g. on exit). */
void Find_Close(void);

/* Is w the Replace dialog or one of its controls? (It shows the match
 * selected in the text while it has the focus: ES_NOHIDESEL.) */
int  Find_IsReplace(HWND w);

/* Called when the Replace dialog is activated (active 1, w = the dialog)
 * or deactivated (active 0, w = the window being activated, maybe NULL).
 * For themed selection: main.c. Set after Find_Init. */
void Find_SetActivateHook(void (*hook)(int active, HWND w));

#endif /* FINDDLG_H */
