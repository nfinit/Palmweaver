/*
 * editops.h - The text behind the editing commands (portable).
 *
 * Each function works out WHAT to change; the app applies it with
 * Hist_Edit (one undo step) and View_DocWillChange / View_DocChanged.
 * Lines are the document's lines (split on L'\n'), never the control's
 * wrapped rows (0.3 used rows: V03_LESSONS 1.6).
 */
#ifndef EDITOPS_H
#define EDITOPS_H

#include "doc.h"

/* Cut Line: the whole line holding pos, with its line break: [start of
 * line, start of next line), or to the end of the document on the last
 * line. */
void Edit_LineRange(const PwDoc *d, int pos, int *start, int *end);

/* Tab as spaces: how many spaces reach the next tab stop from pos. Columns
 * count from the start of the line; a tab already in the line reaches the
 * next stop. tabSize 1-8 (clamped). */
int  Edit_TabSpaces(const PwDoc *d, int pos, int tabSize);

/* The status bar's Col: pos's column from the start of its line (0-based),
 * each tab reaching the next stop of tabSize (1-8, clamped), as the edit
 * control draws them. Reads the line up to pos, but no more than limit
 * characters: further out (a file with no line breaks is one line, up to
 * 2 MB) it returns the character count instead. pos is clamped to the
 * document. (A CR-only file is not one line: loading makes each CR a
 * line break.) */
int  Edit_Column(const PwDoc *d, int pos, int tabSize, int limit);

/*
 * Auto-wrap (Vim's textwidth): a non-blank was just typed before caret.
 * If the caret's column is now past width, the blank run to replace with
 * a line break: [*start, *end), and 1. It is the last run on the line
 * before the caret whose text before it fits in width; if none fits, the
 * first (after a word longer than width). Leading indentation is never a
 * break. Columns count tabs to tabSize stops (1-8). 0: no break (within
 * width, a blank was typed, no run to break at, bad arguments).
 */
int  Edit_AutoWrap(const PwDoc *d, int caret, int width, int tabSize, int *start, int *end);

/* 1 if the document holds nothing but spaces, tabs and line breaks (or
 * nothing): an untitled one like that isn't worth a save prompt. Stops
 * at the first other character. */
int  Edit_IsBlank(const PwDoc *d);

/* Insert Rule at pos: a line break first unless pos starts a line, then
 * `width` dashes, then a line break. Returns the length written to out
 * (cap chars, NUL included), or -1 if it doesn't fit or width < 1. */
int  Edit_Rule(const PwDoc *d, int pos, int width, wchar_t *out, int cap);

#define PW_DATE      0   /* YYYY-MM-DD */
#define PW_TIME      1   /* HH:MM (24-hour) */
#define PW_DATETIME  2   /* YYYY-MM-DD HH:MM */

/* Insert Date/Time text (0.3's formats). Returns the length, or -1 if cap
 * (NUL included) is too small or `which` is unknown. Fields are printed
 * as given (year 4 digits, the rest 2), out-of-range values clamped. */
int  Edit_DateTime(int which, int year, int month, int day, int hour, int minute,
                   wchar_t *out, int cap);

/* Reflow: the range to work on. With a selection, it is extended to
 * whole lines (a selection ending at a line start keeps that line out).
 * Without one, the paragraph around pos, bounded by blank lines,
 * horizontal rules, bare list markers, bare date/time headers,
 * comment/quote prefix changes, list markers, timestamp/date entries,
 * and indentation changes (indented lines may continue at column 0 for
 * first-line-indented prose and AutoWrap breaks). Returns 0 if there is
 * nothing to reflow (caret on a blank or standalone header/rule line). */
int  Edit_ReflowRange(const PwDoc *d, int selStart, int selEnd, int *start, int *end);

/* Reflow text[0..n) to `width` columns (20-200, clamped) with `tabSize`
 * column tab stops (1-8, clamped) into out: paragraphs (respecting blank
 * lines, horizontal rules, bare list markers, comment/quote prefixes
 * // # ; > %, list items, timestamp/short-date entries, and indentation)
 * have their lines joined, body whitespace collapsed to single spaces,
 * and words wrapped greedily while preserving prefixes and continuation
 * indents (avoiding breaks right before words that would parse as
 * markers, prefixes, or timestamps/dates); a word longer than the
 * remaining width gets a line to itself. Blank and standalone lines stay;
 * a final line break stays. Pass out == NULL to measure the required
 * length (excluding NUL). Returns the output length, or -1 on invalid
 * arguments or if cap is too small. */
int  Edit_Reflow(const wchar_t *text, int n, int width, int tabSize, wchar_t *out, int cap);

#endif /* EDITOPS_H */
