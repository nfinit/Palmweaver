/*
 * doc.h - The document: text in a gap buffer plus a line-start index.
 *
 * This is the single owner of document text in 0.4. Views read from it;
 * every change goes through Doc_Replace (normally via Hist_Edit, which also
 * records undo).
 *
 * Text conventions:
 *   - UTF-16 code units, any value allowed (including U+0000).
 *   - Lines are separated by L'\n' ONLY. Files are converted to LF on load
 *     and back to their newline style on save (textio.c); pasted text must
 *     be normalized by the caller before insertion. A lone L'\r' is just a
 *     character as far as the document is concerned.
 *   - Positions are 0-based character offsets in [0, Doc_Length].
 *   - Lines are 0-based. An empty document has one empty line; a document
 *     ending in L'\n' has an empty last line after it.
 *
 * Costs: Doc_Replace is O(distance the gap moves + text length) for the
 * text, and O(lines between this edit and the previous one) amortized for
 * the line index (a pending-delta "step" makes repeated edits at one place
 * O(1)). Line lookups are O(1); position-to-line is O(log lines).
 *
 * Failure model: every function that can allocate either succeeds or
 * returns PW_ENOMEM with the document unchanged.
 *
 * The struct is public so the PW_DOC_AT macro can be used in hot loops
 * (search, drawing). Treat the fields as read-only outside doc.c.
 */
#ifndef DOC_H
#define DOC_H

#include "pwutil.h"

typedef struct PwDoc {
    /* Text gap buffer: chars [0, gapStart) and [gapEnd, cap) are text. */
    wchar_t *buf;
    int cap;
    int gapStart;
    int gapEnd;

    /* Line starts: a gap vector of ints, one entry per line (entry 0 is
     * always 0). Entries with logical index > stepLine are stored without
     * the pending stepDelta, which is added on read. */
    int *ls;
    int lsCap;
    int lsGapStart;
    int lsGapEnd;
    int lineCount;
    int stepLine;
    int stepDelta;

    /* Change tracking since the last Doc_ChangeReset (see Doc_ChangeSpan). */
    int chgAny;
    int chgLo;
    int chgHi;
    int chgDelta;
} PwDoc;

/* Number of characters in the document. */
#define PW_DOC_LEN(d) ((d)->cap - ((d)->gapEnd - (d)->gapStart))

/* Character at position i. No bounds check: 0 <= i < PW_DOC_LEN(d).
 * Cast back to wchar_t: ?: promotes to int, and VC6 warns (C4761) when
 * that is passed to a wchar_t parameter. */
#define PW_DOC_AT(d, i) \
    ((wchar_t)((i) < (d)->gapStart ? (d)->buf[(i)] : (d)->buf[(i) + ((d)->gapEnd - (d)->gapStart)]))

/* Set up an empty document. PW_OK or PW_ENOMEM. */
int  Doc_Init(PwDoc *d);
/* Release all memory. The struct may be re-initialized afterwards. */
void Doc_Free(PwDoc *d);

int  Doc_Length(const PwDoc *d);
int  Doc_LineCount(const PwDoc *d);

/* Character at pos, or 0 when pos is out of range. */
wchar_t Doc_CharAt(const PwDoc *d, int pos);

/* Copy n characters starting at start into out (no terminator added).
 * PW_EINVAL if the range is outside the document. */
int  Doc_GetText(const PwDoc *d, int start, int n, wchar_t *out);

/* Replace [start, end) with text[0..len). len may be 0 (pure delete) and
 * start may equal end (pure insert). PW_OK, PW_EINVAL or PW_ENOMEM. */
int  Doc_Replace(PwDoc *d, int start, int end, const wchar_t *text, int len);

/* Make sure the next edits can grow the text by `chars` and add `lines`
 * line breaks without allocating (used before multi-step undo/redo). */
int  Doc_Reserve(PwDoc *d, int chars, int lines);

/* Take ownership of a filled buffer: text is buf[0..len), and buf has room
 * for cap characters (cap >= len). On PW_OK the document owns buf and its
 * previous contents are freed. On PW_ENOMEM nothing changes and the caller
 * still owns buf. Avoids copying a freshly loaded file. */
int  Doc_Adopt(PwDoc *d, wchar_t *buf, int len, int cap);

/* Line index. Out-of-range arguments are clamped. */
int  Doc_LineStart(const PwDoc *d, int line);
/* End of the line's text, excluding its L'\n'. */
int  Doc_LineEnd(const PwDoc *d, int line);
int  Doc_LineLength(const PwDoc *d, int line);
/* Line containing pos (pos == Doc_Length belongs to the last line). */
int  Doc_LineFromPos(const PwDoc *d, int pos);

/* Change tracking, for views that mirror the text (the EDIT control).
 * After Doc_ChangeReset, every Doc_Replace widens one span. Doc_ChangeSpan
 * returns 0 if nothing changed; otherwise 1 with:
 *   - [*lo, *hi): the changed region in CURRENT positions;
 *   - *delta: total length change.
 * Text before lo is unchanged, and text from hi on equals the old text
 * from hi - delta on. Doc_Adopt resets it. */
void Doc_ChangeReset(PwDoc *d);
int  Doc_ChangeSpan(const PwDoc *d, int *lo, int *hi, int *delta);

/* Pointer to [start, start+n) as one contiguous run, moving the gap out
 * of the way if needed (O(n) at worst). Valid until the next mutation or
 * Doc_ContigPtr call. NULL for an invalid range. For n == 0 returns a
 * valid (non-dereferenceable-beyond-0) pointer. */
const wchar_t *Doc_ContigPtr(PwDoc *d, int start, int n);

#endif /* DOC_H */
