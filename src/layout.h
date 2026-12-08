/*
 * layout.h - Line wrapping and caret/pixel mapping for a custom text view.
 *
 * Pure functions over one logical line (text without its L'\n'), so they
 * can be tested on the host and reused by any view. Character widths come
 * from a callback: the app measures with GDI (and caches widths); tests
 * use a fake table.
 *
 * Rules:
 *   - Break after the last space/tab that fits. A word longer than the
 *     row is broken at the last character that fits (at least one
 *     character per row, so the loop always progresses).
 *   - Spaces and tabs at the end of a row "hang": they never force a break.
 *   - Tabs advance to the next multiple of tabWidth, measured from the
 *     start of the row.
 *   - A surrogate pair is one unit: never split, measured once (the high
 *     surrogate is passed to the callback).
 */
#ifndef LAYOUT_H
#define LAYOUT_H

#include "pwutil.h"

/* Advance width of ch in pixels (>= 0). */
typedef int (*PwMeasureFn)(void *ctx, wchar_t ch);

typedef struct PwLayout {
    int wrapWidth;          /* pixels; <= 0 means no wrapping */
    int tabWidth;           /* pixels between tab stops; <= 0 = a space */
    PwMeasureFn measure;
    void *ctx;
} PwLayout;

/* Split a line into rows. Writes the start offset of each row into
 * rowStarts (rowStarts[0] = 0), at most maxRows entries, and returns the
 * TOTAL number of rows (>= 1) even if it is more than maxRows. */
int Layout_WrapLine(const PwLayout *lo, const wchar_t *text, int len,
                    int *rowStarts, int maxRows);

/* Row containing offset: the last row whose start is <= offset. */
int Layout_RowOfOffset(const int *rowStarts, int rows, int offset);

/* Pixel x of the caret at `offset`, from the start of its row. */
int Layout_XOfOffset(const PwLayout *lo, const wchar_t *text, int len,
                     int rowStart, int offset);

/* Caret offset nearest to pixel x within [rowStart, rowEnd]. For a row
 * that is not the line's last (lastRow == 0) the caret stays before the
 * row's final character, since the offset after it belongs to the next
 * row. Never lands inside a surrogate pair. */
int Layout_OffsetAtX(const PwLayout *lo, const wchar_t *text, int len,
                     int rowStart, int rowEnd, int x, int lastRow);

#endif /* LAYOUT_H */
