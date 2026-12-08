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

/*
 * One entry is one replace, or (atCount > 0, from Hist_ReplaceEach) the
 * same replacement at many places, stored compactly: the positions, the
 * replaced text of each range (or once, when they were all the same), and
 * the replacement once. 0.4.0.19's Replace All recorded one entry per
 * match; ~7,200 matches overran the 256 KB budget and undo was lost.
 */
typedef struct PwHistEntry {
    int pos;          /* start of the edit (first range) */
    int removedLen;   /* removed text is buf[0, removedLen) (per range) */
    int insertedLen;  /* inserted text follows the removed text(s) */
    int cap;          /* buf capacity in chars */
    wchar_t *buf;
    int selStart;     /* selection before the edit, restored on undo */
    int selEnd;
    int kind;
    int group;        /* 0 = own step; otherwise shared by the whole step */
    int sealed;       /* nothing more merges into this entry */
    int *at;          /* range starts before the edit, ascending; or NULL */
    int atCount;      /* number of ranges; 0 = a single replace at pos */
    int same;         /* every range removed the same text: stored once */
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
    int cleanAt;      /* undoCount also counted unchanged (Hist_MarkClean); -1 none */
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

/* Replace k ranges of n chars, starting at at[0..k) (ascending, not
 * overlapping, positions in the document as it is now), each with
 * repl[0..m), as ONE undo step stored compactly (see PwHistEntry). For
 * Replace All. PW_OK, PW_EINVAL, or PW_ENOMEM with the document unchanged.
 * As with Hist_Edit, a change too big to record is still made and history
 * is dropped (Hist_TakeDropped). */
int  Hist_ReplaceEach(PwHistory *h, PwDoc *d, const int *at, int k, int n,
                      const wchar_t *repl, int m, int selStart, int selEnd);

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
/* The file would now be written differently although the text is the
 * same (its line endings changed): dirty until the next save, whatever
 * is undone or redone. */
void Hist_MarkUnsaved(PwHistory *h);
/* The state now counts as unchanged too, besides the saved one, until
 * the next save or Clear (or until undo/redo can't reach it). For an
 * edit that is no change of the user's: Quick Note's separator line,
 * undoable, but closing an untouched note doesn't ask to save. */
void Hist_MarkClean(PwHistory *h);
/* Document differs from the last saved state (and the clean one). */
int  Hist_IsDirty(const PwHistory *h);

/* Returns 1 once after history was dropped (edit too large / no memory). */
int  Hist_TakeDropped(PwHistory *h);

#endif /* HISTORY_H */
