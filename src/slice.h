/*
 * slice.h - A slice of the document shown in an EDIT control.
 *
 * 0.4 shows the document through a standard EDIT control, which holds only
 * a slice of it ("always paged": a small file is one slice covering all
 * of it). The CE EDIT control breaks past a 16-bit character index, so
 * slices are kept well under 64K control characters.
 *
 * Invariant kept by view.c: the control's text is exactly the slice
 * rendered with CRLF line breaks (the document itself holds L'\n' only).
 *
 * This file is the portable half of the view: position mapping, choosing
 * slices, rendering, and the two sync directions. Everything is tested on
 * the host; view.c only adds the Win32 calls.
 *
 *   control -> document: after the control changed (typing, paste, cut),
 *     Slice_Diff compares its text with the slice and yields one replace
 *     for Hist_Edit. It observes the result rather than predicting it.
 *   document -> control: after the document changed (undo, redo, any
 *     command), Slice_FromDocChange turns Doc_ChangeSpan into the control
 *     range to replace, or says the slice must be rebuilt.
 */
#ifndef SLICE_H
#define SLICE_H

#include "doc.h"

typedef struct PwSlice {
    int start;   /* document range shown: [start, end) */
    int end;
} PwSlice;

typedef struct PwSliceEdit {
    int start;            /* document range replaced: [start, end) */
    int end;
    const wchar_t *text;  /* new text (points into the caller's buffer) */
    int len;
    int irregular;        /* the control held a lone CR or LF: rebuild it */
} PwSliceEdit;

/* Characters the slice takes in the control (each L'\n' counts twice). */
int  Slice_CtlLength(const PwDoc *d, const PwSlice *s);

/* Document position (clamped to the slice) -> control offset. */
int  Slice_DocToCtl(const PwDoc *d, const PwSlice *s, int pos);

/* Control offset -> document position. An offset between CR and LF maps
 * to the end of the line. */
int  Slice_CtlToDoc(const PwDoc *d, const PwSlice *s, int ctl);

/* The line-number gutter: the file line number (1-based) to show beside a
 * control row starting at control offset rowCtl (EM_LINEINDEX), or 0 for
 * no number: a wrapped continuation, a slice that begins mid-line, the
 * empty row after a slice that ends before the document does, or rowCtl
 * < 0 (no such row). Whole-document numbers, whatever the slice. */
int  Slice_RowLabel(const PwDoc *d, const PwSlice *s, int rowCtl);

/* Choose the slice to show around `anchor`. The whole document if it takes
 * at most wholeMax control chars; otherwise about `target` control chars,
 * on line boundaries where lines are short enough, never splitting a
 * surrogate pair, never over wholeMax. */
void Slice_Choose(const PwDoc *d, int anchor, int target, int wholeMax, PwSlice *out);

/* The same, with `lead` eighths of the target before the anchor (Slice_Choose
 * is lead 4). Leading with the direction of travel puts more of the slice
 * ahead, so moving through a long file loads new slices less often. What
 * one side can't use (an end of the document) goes to the other. */
void Slice_ChooseLead(const PwDoc *d, int anchor, int target, int lead,
                      int wholeMax, PwSlice *out);

/* Write doc [start, end) as CRLF text into out (cap includes the NUL).
 * Returns control chars written, or -1 if cap is too small. */
int  Slice_Render(const PwDoc *d, int start, int end, wchar_t *out, int cap);

/* Compare the control's text (ctl[0..n), read with GetWindowText) with
 * the slice. The buffer is converted to LF in place. hintCtl is the
 * earliest control offset the change can start at (the lower of the
 * selection starts before and after), or -1. It only makes the result
 * tighter, never wrong. Returns 1 and fills *out if anything changed. */
int  Slice_Diff(const PwDoc *d, const PwSlice *s, wchar_t *ctl, int n,
                int hintCtl, PwSliceEdit *out);

/* After the document changed (Doc_ChangeSpan since the last reset), work
 * out how to update a control holding the OLD slice (oldCtlLen chars).
 * Returns 1 if the change lies within the slice: then replace control
 * [*ctlFrom, *ctlTo) with doc [*docFrom, *docTo) rendered, and s->end has
 * been moved. Returns 0 if the slice must be rebuilt (s unchanged). */
int  Slice_FromDocChange(const PwDoc *d, PwSlice *s, int oldCtlLen,
                         int *ctlFrom, int *ctlTo, int *docFrom, int *docTo);

#endif /* SLICE_H */
