/*
 * history.h - Undo/redo for a PwDoc.
 *
 * 0.4 design (see AGENTS/docs/V03_LESSONS.md section 1.2):
 *   - Every change to the document goes through Hist_Edit, which reads the
 *     text being removed FROM THE DOCUMENT, applies the change, and records
 *     one "replace [pos, pos+removed) with inserted" operation. Nothing is
 *     predicted, so positions cannot drift (CRLF, Tab, paste conversions
 *     are all just text by the time they reach here).
 *   - A step is either one entry or a group of entries (Hist_BeginGroup /
 *     Hist_EndGroup) that undo and redo together.
 *   - Limits are a step count and a byte budget. Oldest whole steps are
 *     evicted first. An edit too big for the budget clears the history and
 *     sets a "dropped" flag for the app to report; it is never truncated
 *     (0.3 truncated at 32K and corrupted the text on undo).
 *   - Tracks the saved state, so undoing back to it makes the document
 *     clean again.
 *
 * Failure model: Hist_Edit returns PW_ENOMEM only when the document could
 * not be changed (then nothing changed at all). If the edit succeeds but
 * recording it fails, history is dropped (flagged) and PW_OK is returned.
 */
#ifndef HISTORY_H
#define HISTORY_H

#include "doc.h"

/* Edit kinds, used only to decide merging with the previous step. */
#define HIST_OTHER     0  /* never merges */
#define HIST_TYPING    1  /* typed text at the caret: merges word by word */
#define HIST_BACKSPACE 2  /* deleting backward: consecutive ones merge */
#define HIST_DELETE    3  /* deleting forward: consecutive ones merge */

typedef struct PwHistEntry {
    int pos;          /* start of the edit */
    int removedLen;   /* removed text is buf[0, removedLen) */
    int insertedLen;  /* inserted text is buf[removedLen, +insertedLen) */
    int cap;          /* buf capacity in chars */
    wchar_t *buf;
    int selStart;     /* selection before the edit, restored on undo */
    int selEnd;
    int kind;
    int group;        /* 0 = own step; otherwise shared by the whole step */
    int sealed;       /* nothing more merges into this entry */
} PwHistEntry;

typedef struct PwHistory {
    PwHistEntry *e;   /* [0, undoCount) undoable, [undoCount, count) redoable */
    int count;
    int cap;
    int undoCount;
    int steps;        /* number of steps among all stored entries */
    long bytes;       /* memory charged to stored entries */
    long maxBytes;
    int maxSteps;
    int groupDepth;
    int groupId;
    int nextGroupId;
    int groupPoisoned; /* current group lost its history: stop recording */
    int savedAt;      /* undoCount at last save; -1 if no longer reachable */
    int dropped;      /* sticky until Hist_TakeDropped */
} PwHistory;

void Hist_Init(PwHistory *h, int maxSteps, long maxBytes);
void Hist_Free(PwHistory *h);

/* Forget everything. docIsSaved: the document now matches its file. */
void Hist_Clear(PwHistory *h, int docIsSaved);

/* Replace [start, end) with text[0..len) and record it. selStart/selEnd
 * are the selection before the edit. PW_OK, PW_EINVAL or PW_ENOMEM. */
int  Hist_Edit(PwHistory *h, PwDoc *d, int start, int end,
               const wchar_t *text, int len, int kind,
               int selStart, int selEnd);

/* Undo/redo one step. PW_OK when something was done (selection to show is
 * written to *selStart and *selEnd), PW_EINVAL when there is nothing to do,
 * PW_ENOMEM when the document could not grow (nothing changed). */
int  Hist_Undo(PwHistory *h, PwDoc *d, int *selStart, int *selEnd);
int  Hist_Redo(PwHistory *h, PwDoc *d, int *selStart, int *selEnd);

int  Hist_CanUndo(const PwHistory *h);
int  Hist_CanRedo(const PwHistory *h);

/* Group several Hist_Edit calls into one step. Nestable. */
void Hist_BeginGroup(PwHistory *h);
void Hist_EndGroup(PwHistory *h);

/* Stop merging into the last step (caret moved, focus lost, ...). */
void Hist_Seal(PwHistory *h);

/* The document was just saved. */
void Hist_MarkSaved(PwHistory *h);
/* Document differs from the last saved state. */
int  Hist_IsDirty(const PwHistory *h);

/* Returns 1 once after history was dropped (edit too large / no memory). */
int  Hist_TakeDropped(PwHistory *h);

#endif /* HISTORY_H */
