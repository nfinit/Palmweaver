/*
 * view.h - The document shown in a standard EDIT control.
 *
 * The ONLY module that knows about the EDIT control (decision 2026-12-06:
 * EDIT control for 0.4, custom drawing planned for 0.5). The rest of the
 * app talks to the document through PwDoc/PwHistory and to the screen
 * through these calls, so a custom-drawn view can replace this file.
 *
 * How it works (details in slice.h):
 *   - The control holds one slice of the document, rendered with CRLF.
 *     A small file is one slice covering all of it.
 *   - User edits happen in the control. After each one the view reads the
 *     control's text, finds what changed (Slice_Diff) and applies it to the
 *     document through Hist_Edit. It observes the edit instead of
 *     predicting it.
 *   - Changes made to the document (undo, redo, any command) are mirrored
 *     into the control: only the changed range if it lies in the slice,
 *     otherwise a new slice is loaded.
 *   - When the caret nears an edge of the slice, or scrolling reaches it,
 *     a new slice is loaded around it, keeping its row on screen.
 *   - The vertical scrollbar is the view's own and covers the whole
 *     document, not the slice (0.4.0.8).
 *
 * All positions in this API are document positions.
 */
#ifndef VIEW_H
#define VIEW_H

#include <windows.h>
#include "history.h"
#include "slice.h"

#define VIEW_PROBLEM_NOMEM    1   /* an edit could not be applied: undone */
#define VIEW_PROBLEM_HISTDROP 2   /* an edit was too big for undo history */

typedef struct PwViewHooks {
    /* A key the app handles itself: return 1 and the control never sees
     * it. Called for WM_KEYDOWN, WM_SYSKEYDOWN, WM_CHAR, WM_SYSCHAR,
     * WM_KEYUP and WM_SYSKEYUP. */
    int  (*shortcut)(UINT msg, WPARAM wp);
    void (*textChanged)(void);    /* the document changed */
    void (*caretMoved)(void);     /* selection or caret may have moved */
    void (*problem)(int what);    /* VIEW_PROBLEM_* */
    void (*message)(const wchar_t *text);  /* a short status message */
    /* The control got (gained 1) or lost the keyboard focus. other: the
     * window that had it, or the one getting it (may be NULL: another
     * app's). Called before the control handles it. */
    void (*focus)(int gained, HWND other);
} PwViewHooks;

/* Create the control as a child of parent with ID ctlId. 1 on success. */
int  View_Create(HWND parent, HINSTANCE inst, int ctlId, PwDoc *doc,
                 PwHistory *hist, HFONT font, int wrap, int scrollbars,
                 const PwViewHooks *hooks);
void View_Destroy(void);
HWND View_Hwnd(void);
void View_Move(int x, int y, int w, int h);
void View_Focus(void);

/* The whole document was replaced (open, new): show it from `caret`. */
void View_Reload(int caret);

/* Word wrap on/off: recreates the control (CE can't switch it live). */
int  View_SetWrap(int wrap);

/* View > Scrollbars: show or hide the document scrollbar and, with word
 * wrap off, the control's horizontal one (which takes a new control, as
 * View_SetWrap does). 1 on success; 0 if the control couldn't be remade
 * (nothing changed). */
int  View_SetScrollbars(int on);

/* The editor font (the gutter uses it too): makes a new control with it,
 * keeping the selection and top line. The caller owns the font and may
 * delete the previous one once this returns. 1 on success. */
int  View_SetFont(HFONT font);

void View_GetSel(int *start, int *end);
void View_SetSel(int start, int end);

/* Select [start, end) and bring it into view: left alone if already on
 * screen, else placed a third of the way down. clearY: screen y where a
 * window covering the view starts (the Replace dialog), 0 = none. */
void View_Reveal(int start, int end, int clearY);

/* A change to the document made outside the control (Replace, Replace
 * All): call View_DocWillChange, change it through the history, then
 * View_DocChanged with the selection to show. */
void View_DocWillChange(void);
void View_DocChanged(int selStart, int selEnd);

/* Parent forwards its WM_VSCROLL here: the document scrollbar is a child
 * of the parent. Returns 1 if it was the view's scrollbar. */
int  View_OnScroll(WPARAM wp, LPARAM lp);

/* Timing readout for device performance work: after slow or text-changing
 * messages, report "EDIT x ms, ours y ms" through hooks.message. */
void View_SetTiming(int on);

/* Editor colours: text and background. The gutter's numbers and separator
 * are drawn halfway between the two (the nearest solid colour the screen
 * has, so 8-bit screens don't dither it), or, if plain, in the text colour:
 * on a grayscale screen the middle grey all but vanishes against black
 * (360LX, Inverse Colors). Plain also draws the column indicator and the
 * gutter's separator dotted (every 2nd pixel row): a solid line ghosts the
 * whole height of a passive-matrix screen. Until called, system colours. */
void View_SetColors(COLORREF text, COLORREF back, int plain);

/* The gutter separator's colour (halfway between text and background,
 * a solid one on 8-bit screens): for rules drawn next to the view. */
COLORREF View_RuleColor(void);

/* Column indicator: a 2 px stripe in `color` after column `col` (the
 * font's average width; exact for fixed-width fonts), behind the text:
 * it shows where a row has no text. 0 = off. Follows sideways scrolling.
 * May be called before View_Create. */
void View_SetColumnGuide(int col, COLORREF color);

/* Auto-wrap while typing: a word typed past column `col` moves to a new
 * line (Edit_AutoWrap). 0 = off. May be called before View_Create. */
void View_SetAutoWrap(int col);

/* The main window passes WM_CTLCOLOREDIT/STATIC here first; 1 (and
 * *result, the brush to return) if it was for the view's control. */
int  View_OnCtlColor(UINT msg, WPARAM wp, LPARAM lp, LRESULT *result);

/* Tab key: 0 types a tab (default); 1-8 types spaces to the next stop of
 * that width (one undo step like typing). */
void View_SetTabSpaces(int width);

/* How wide a tab character shows: 1-8 columns of the font's average
 * width (exact for fixed-width fonts). Call before View_Create too, so
 * the first control has it; later calls make a new control (keeping the
 * selection and top line). 1 on success. Until set, the control's own
 * default (8). */
int  View_SetTabWidth(int chars);

/* Show or hide the line-number gutter (on by default). */
void View_SetLineNumbers(int on);

/* Parent forwards EN_CHANGE from the control here. */
void View_OnEditChange(void);

/* Undo/redo through the history; 1 if something was done. */
int  View_Undo(void);
int  View_Redo(void);

/* Clipboard and selection, through the control (observed like typing). */
void View_Cut(void);
void View_Copy(void);
void View_Paste(void);
void View_SelectAll(void);

#endif /* VIEW_H */
