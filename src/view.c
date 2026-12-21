/*
 * view.c - The document shown in a standard EDIT control. See view.h.
 *
 * Rules that keep this module free of 0.3's state tangles:
 *   - The control's text is ALWAYS the current slice rendered with CRLF.
 *     Every path that breaks that (a user edit) is synced at once, and
 *     anything that cannot be synced reloads the slice from the document.
 *   - Internal queries and changes go to the control's own window
 *     procedure (Ctl), never through ViewProc, so the view never observes
 *     itself. selfEdit marks the view's own changes so EN_CHANGE ignores
 *     them.
 *   - One observed message at a time: depth counts nesting, and only the
 *     outermost message is observed.
 *   - The vertical scrollbar is our own SCROLLBAR control beside the EDIT
 *     (which has none), and covers the WHOLE document in lines. Its thumb
 *     is set from one place (SyncThumb, cached), and its input is
 *     turned into control scrolls or slice loads (View_OnScroll).
 *   - The line-number gutter is a window we paint, left of the EDIT. Each
 *     paint reads the rows on screen from the control and numbers them
 *     from the document (Slice_RowLabel). Nothing is mirrored and there
 *     are no timers (0.3 kept a second EDIT in step with two: V03_LESSONS
 *     1.7). SyncSides brings the gutter and the thumb up to date after
 *     anything that can move the text; the gutter repaints only the rows
 *     whose number changed.
 */
#include <windows.h>
#include "view.h"
#include "editops.h"

#ifndef EM_SETTABSTOPS   /* standard value, in case the CE 2.0 headers lack it */
#define EM_SETTABSTOPS     0x00CB
#endif
#define DLU_PER_CHAR       4   /* EM_SETTABSTOPS counts quarters of the font's average char width */
#define EDIT_MARGIN        2   /* px: the control's left margin (EM_SETMARGINS) */
#define GUIDE_W            2   /* px: the column indicator's width (owner: 2-3) */
#define GUIDE_PAT_H        8   /* px: its pattern's height (8: the old minimum for brushes) */
#define GUIDE_DOT_EVERY    2   /* grayscale: a dot on every 2nd row of pixels (V.dotted) */
#define VIEW_GUIDE_MSG     (WM_USER + 0x50)   /* posted to the control: paint the indicator's rows */
#define GUIDE_ROW_MAX      0x7FFFFFFF         /* "to the last row" */
#define GUIDE_COL_MAX      200                /* columns measured (ColumnLimit's max) */
#ifndef CLR_INVALID   /* GetNearestColor's failure value (standard) */
#define CLR_INVALID        0xFFFFFFFF
#endif
#ifndef ES_NOHIDESEL   /* standard value, in case the CE 2.0 headers lack it */
#define ES_NOHIDESEL       0x0100L
#endif

#define VIEW_TARGET_WRAP   4000    /* control chars per slice, wrap on. 0.4.0.14 */
                                   /* on the 620LX: Enter 88 ms at 4K, 200-430 */
                                   /* at 16K (Debug menu sizes, gone 0.4.0.86) */
#define VIEW_TARGET_NOWRAP (2 * VIEW_TARGET_WRAP)   /* wrap off */
#define VIEW_WHOLE_MAX     (3 * VIEW_TARGET_WRAP)   /* largest "whole document
                                                       in one slice" */
/* Share of a new slice placed before its anchor, in eighths: more of it
 * lies ahead in the direction of travel, so reading through a file loads
 * a new slice about half as often as a centred one would (0.4.0.15). */
#define LEAD_CENTRE        4
#define LEAD_DOWN          2       /* caret moving down: 1/4 above it         */
#define LEAD_UP            6       /* caret moving up: 3/4 above it           */
#define LEAD_TOP_DOWN      1       /* anchor on the top row, scrolling down   */
#define VIEW_HARD_MAX      60000   /* re-slice past this: CE's EDIT breaks at 65536 */
#define VIEW_EDGE_DIV      8       /* re-slice when the caret is within target/8 */
#define VIEW_BUF_MIN       8192    /* scratch buffer kept from the start (chars) */
#define EDIT_TEXT_LIMIT    0x7FFFFFFE
#define VIEW_SB_ID         1010    /* the document scrollbar's control ID */
#define VIEW_TRACK_SETTLE_MS 300   /* dragging the thumb past the slice: load
                                      once the stylus rests this long */
#define VIEW_TRACK_TIMER   0x5057  /* timer ID on the EDIT control ('PW') */
#define VIEW_GUIDE_TIMER   0x5058  /* the indicator's pass, waiting out held keys */
#define GUIDE_WAIT_MS      50      /* how often a waiting pass looks again */
#define GUIDE_WAIT_MAX     20      /* looks before it paints anyway (~1 s) */
#define VIEW_TIMING_MIN_MS 30      /* timing readout: report slower than this */

#define VIEW_GUTTER_ID     1011    /* the gutter's control ID */
#define VIEW_GUTTER_CLASS  L"PalmweaverGutter"
#define VIEW_GUTTER_ROWS   96      /* rows numbered at most (a VGA screen: ~40) */
#define VIEW_GUTTER_LEFT   4       /* px: left padding; numbers right-aligned  */
#define VIEW_GUTTER_RIGHT  6       /* px: right padding, separator included    */
#define VIEW_GUTTER_MIN    20      /* px: narrowest gutter (0.3)               */
#define VIEW_GUTTER_DIGITS 2       /* width for at least this many digits      */

#ifndef COLOR_GRAYTEXT
#define COLOR_GRAYTEXT 17
#endif

#ifndef SM_CXVSCROLL
#define SM_CXVSCROLL 2   /* missing from some CE 2.0 headers (0.3) */
#endif

static struct {
    HWND hwnd;
    HWND parent;
    HINSTANCE inst;
    int ctlId;
    WNDPROC orig;
    PwDoc *doc;
    PwHistory *hist;
    PwViewHooks hooks;
    HFONT font;
    int wrap;
    int lineHeight;
    int x, y, w, h;

    PwSlice sl;
    int depth;        /* nesting of messages inside ViewProc */
    int pending;      /* EN_CHANGE seen during the observed message */
    int adrift;       /* the control didn't take a slice's text (no memory?):
                       * read-only, and never copied into the document,
                       * until a slice loads */
    int selfEdit;     /* > 0 while the view changes the control itself */
    int kind;         /* HIST_* for the observed message */
    int scrolled;     /* a WM_VSCROLL passed at any depth since the last check */
    int preCtlStart, preCtlEnd;
    int preDocStart, preDocEnd;

    wchar_t *buf;     /* control text / rendering scratch */
    int bufCap;

    COLORREF colText;  /* editor colours (View_SetColors) */
    COLORREF colBack;
    COLORREF colNum;   /* gutter numbers and separator: halfway between */
    HBRUSH bgBrush;    /* colBack, for the control and the gutter (or NULL) */
    HBRUSH numBrush;   /* colNum, for the gutter's separator (or NULL); dotted
                        * on grayscale, as the column indicator is */
    HBITMAP numBmp;    /* its pattern when dotted (kept while the brush lives) */

    HWND gutter;      /* line numbers, left of the control (NULL: none) */
    int gutterOn;     /* shown (View_SetLineNumbers) */
    int gutterW;      /* its width in px while shown */
    int digitW;       /* width of one digit in the font */
    int uniformDigits;/* 1 if '0'..'9' all measure digitW: skip GetTextExtent */
    int fixedW;       /* char width if verified fixed-pitch ASCII, else 0 */
    int maxCharW;     /* tmMaxCharWidth, px (upper bound for proportional fonts) */
    int gLabels[VIEW_GUTTER_ROWS];   /* numbers on screen (0 = blank) */
    int gCount;       /* rows in gLabels; -1 = repaint everything */
    int gTop;         /* y of the first row (the control's formatting rect) */
    int gFresh;       /* 1 while SyncGutter's UpdateWindow paints fresh gLabels */
    int gBusy;        /* re-entry guard: resizing the control re-syncs */

    int tabSpaces;    /* Tab inserts spaces to the next stop this wide; 0 = a tab */
    int tabChars;     /* a tab character shows this many columns wide; 0 = the control's default */
    int aveW;         /* the font's average char width, px (MakeEdit) */
    int guideW;       /* px: guideCol characters measured in the font; 0 = unknown */
    int guideCol;     /* column indicator after this column; 0 = off */
    int wrapCol;      /* auto-wrap while typing past this column; 0 = off */
    COLORREF guideColor;
    HBRUSH guideSolid;   /* the stripe's colour (or 8x8 DotBrush when dotted) */
    HBITMAP guideDotBmp; /* its pattern when dotted (kept while the brush lives) */
    int dotted;       /* grayscale (View_SetColors' plain): the indicator is dotted.
                       * A solid line ghosts the panel's whole height on a
                       * passive-matrix screen (360LX, 2026-12-12); dots give the
                       * column half the signal. Every brush aligns to the
                       * control's client origin, so the dots line up across
                       * WM_ERASEBKGND and StripeRows. */
    int guidePending; /* VIEW_GUIDE_MSG is posted: rows to paint gather below */
    int guideWaits;   /* passes put off for queued keys (GuideDue) */
    int guideAll;     /* ...all visible rows */
    int guideFrom;    /* ...else these control rows, inclusive */
    int guideTo;
    int guideFirst;   /* first visible row when the first request came */
    int guideTyping;  /* AfterObserved/LoadSlice/Scroll: skip redundant RequestGuide */
    int guidePainted; /* bumped by StripeBand so callers know WM_PAINT drew the stripe */
    int guideRows;    /* control rows before the observed message */
    int guideX;       /* the stripe's client x; -1 none shown */

    HWND sb;          /* the whole-document vertical scrollbar */
    int sbOn;         /* scrollbars shown (View_SetScrollbars): this one, and
                       * the control's horizontal one when wrap is off */
    int sbWidth;
    int sbPos, sbLines, sbRows;   /* what it shows now (-1 = unknown) */
    int sbThumb;      /* ThumbKey of what it last drew */
    int tracking;     /* the thumb is being dragged: don't move it */
    int trackLine;    /* line to jump to on release, or -1 */

    /* Timing readout (View > Show Timing), for device performance work. */
    int timing;
    int loads;            /* slice loads so far (to spot one in a message) */
    DWORD loadMs;         /* the last slice load, WM_SETTEXT included */
    DWORD loadSetMs;      /* ... of which WM_SETTEXT */
    DWORD loadPosMs;      /* ... of which placing the caret and scrolling */
    DWORD loadPaintMs;    /* ... of which painting the result */
    int loadChars;
    int synced;           /* a control->doc sync happened in this message */
    DWORD tRead, tDiff, tEdit, tView, tApp;   /* ms per phase, this message */
    DWORD tGuide, tErase, tPaint;   /* ms, the last indicator pass (after its
                                     * UpdateWindow), erase, EDIT WM_PAINT */
    /* Home twice / End twice (TwiceKey): the first press, and the doc
     * selection and anchor it left. twKey 0: none pending. */
    int twKey, twShift, twS, twE, twAnchor;
} V;

static LRESULT CALLBACK ViewProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static void SyncSides(void);
static void Place(void);
static int Remake(int wrap, int sbOn);
static void SyncGuide(int force);
static void PaintGuide(void);
static void StripeRows(int from, int to);
static void StripeBand(int top, int bottom);
static void RequestGuide(int from, int to);
static void GuideDue(void);
static void MeasureGuide(void);
static int MayPaintRows(UINT msg, WPARAM wp);
static void GuideAfterEdit(void);
static int  AutoWrap(WPARAM ch);
static void DropGuide(void);

/* ---- small helpers -------------------------------------------------- */

/* Talk to the control directly, bypassing ViewProc. */
static LRESULT Ctl(UINT msg, WPARAM wp, LPARAM lp)
{
    return CallWindowProcW(V.orig, V.hwnd, msg, wp, lp);
}

static int Target(void)
{
    return V.wrap ? VIEW_TARGET_WRAP : VIEW_TARGET_NOWRAP;
}

static void Problem(int what)
{
    if (V.hooks.problem) V.hooks.problem(what);
}

/* Room for `chars` characters plus a terminator. */
static int EnsureBuf(int chars)
{
    wchar_t *nb;
    int cap;

    if (chars + 1 <= V.bufCap) return 1;
    cap = chars + 1 + 1024;
    nb = Pw_AllocChars(cap);
    if (!nb) return 0;
    Pw_Free(V.buf);
    V.buf = nb;
    V.bufCap = cap;
    return 1;
}

static void GetCtlSel(int *s, int *e)
{
    DWORD a = 0, b = 0;
    Ctl(EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    *s = (int)a;
    *e = (int)b;
}

static int DocToCtl(int pos)
{
    return Slice_DocToCtl(V.doc, &V.sl, pos);
}

static int CtlToDoc(int ctl)
{
    return Slice_CtlToDoc(V.doc, &V.sl, ctl);
}

/* The selection in document positions. */
static void GetDocSel(int *s, int *e)
{
    GetCtlSel(s, e);
    *s = CtlToDoc(*s);
    *e = CtlToDoc(*e);
}

static void NotifyCaret(void)
{
    /* Every change the view makes itself ends here (Select All, Find,
     * undo, slice loads): those repaint rows outside the messages
     * ViewProc checks, so the indicator's rows are asked for here too
     * (620LX, 0.4.0.49: Ctrl+A left the selected rows without it).
     * Typing asks for its own rows (GuideAfterEdit). */
    if (V.guideCol && !V.guideTyping) RequestGuide(-1, -1);
    if (V.hooks.caretMoved) V.hooks.caretMoved();
}

static void NotifyText(void)
{
    if (V.hooks.textChanged) V.hooks.textChanged();
}

static int Clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int VisibleRows(void)
{
    RECT rc;
    int rows;

    if (V.lineHeight <= 0) return 1;
    GetClientRect(V.hwnd, &rc);
    rows = (rc.bottom - rc.top) / V.lineHeight;
    return rows > 0 ? rows : 1;
}

/* ---- loading slices ----------------------------------------------- */

/*
 * Show slice ns with the selection [selS, selE]. If row >= 0, scroll so
 * that anchor sits on that screen row (keeps the text still while the
 * slice changes under it); otherwise just bring the caret into view.
 * If memory is short, falls back to a slice that fits the buffer already
 * held, so the control and V.sl never disagree.
 */
static void LoadSlice(const PwSlice *want, int selS, int selE, int anchor, int row)
{
    PwSlice ns = *want;
    int n, line, first, fit;
    DWORD t0 = GetTickCount(), t;

    n = Slice_CtlLength(V.doc, &ns);
    if (!EnsureBuf(n)) {
        fit = (V.bufCap - 2) / 2;
        Slice_Choose(V.doc, anchor, fit, fit, &ns);
        Problem(VIEW_PROBLEM_NOMEM);
    }
    if (Slice_Render(V.doc, ns.start, ns.end, V.buf, V.bufCap) < 0) {
        /* Cannot show anything consistent: stop edits rather than diverge. */
        V.adrift = 1;
        Ctl(EM_SETREADONLY, TRUE, 0);
        Problem(VIEW_PROBLEM_NOMEM);
        return;
    }

    /*
     * Owner, 0.4.0.15: the text "lurches" a few lines when a slice loads.
     * Likely cause: the control paints the new text from its top before
     * the scroll below puts it back in place. So the control doesn't paint
     * until the load is done, then repaints once (proven on the device; the
     * Debug menu's toggle went in 0.4.0.86).
     */
    Ctl(WM_SETREDRAW, FALSE, 0);
    t = GetTickCount();
    V.selfEdit++;
    Ctl(WM_SETTEXT, 0, (LPARAM)V.buf);
    V.selfEdit--;
    V.sl = ns;
    /* Did it take it all? If not, the next key would "correct" the
     * document to what the control holds (review, 0.4.0.106). */
    if ((int)Ctl(WM_GETTEXTLENGTH, 0, 0) != Slice_CtlLength(V.doc, &ns)) {
        V.adrift = 1;
        Ctl(EM_SETREADONLY, TRUE, 0);
        Problem(VIEW_PROBLEM_NOMEM);
    } else if (V.adrift) {
        V.adrift = 0;
        Ctl(EM_SETREADONLY, FALSE, 0);
    }
    V.loadSetMs = GetTickCount() - t;

    t = GetTickCount();
    selS = Clamp(selS, ns.start, ns.end);
    selE = Clamp(selE, ns.start, ns.end);
    anchor = Clamp(anchor, ns.start, ns.end);
    Ctl(EM_SETSEL, (WPARAM)DocToCtl(selS), (LPARAM)DocToCtl(selE));
    /*
     * Without a row: bring the caret on screen, a third of the way down if
     * it is below the first screenful. Done with EM_LINESCROLL like the row
     * case, not EM_SCROLLCARET: undoing a Replace All from mid-document
     * (a reload with no row) showed the slice's top on the 620LX
     * (0.4.0.21), and EM_SCROLLCARET under WM_SETREDRAW FALSE is the
     * suspect. EM_LINESCROLL under the freeze is proven by every scroll.
     */
    if (row == -2) {
        /* Pin anchor at row 0, then pull selE back on screen if it fell off
         * (e.g. font size grew or word wrap expanded lines above the caret). */
        int vis = VisibleRows();
        if (vis < 1) vis = 1;
        line = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(anchor), 0);
        first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        if (line != first) Ctl(EM_LINESCROLL, 0, (LPARAM)(line - first));
        first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        line = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(selE), 0);
        if (line < first) {
            Ctl(EM_LINESCROLL, 0, (LPARAM)(line - first));
        } else if (line >= first + vis) {
            Ctl(EM_LINESCROLL, 0, (LPARAM)(line - (first + vis - 1)));
        }
    } else if (row < 0) {
        anchor = selS;
        line = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(anchor), 0);
        first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        if (line < first || line >= first + VisibleRows()) row = VisibleRows() / 3;
    }
    if (row >= 0) {
        line = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(anchor), 0);
        first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        if (line - row < 0) row = line;
        if (line - row != first) Ctl(EM_LINESCROLL, 0, (LPARAM)(line - row - first));
    }
    V.loadPosMs = GetTickCount() - t;
    t = GetTickCount();
    Ctl(WM_SETREDRAW, TRUE, 0);
    InvalidateRect(V.hwnd, NULL, TRUE);
    UpdateWindow(V.hwnd);   /* paint now, so the timing includes it (StripeBand runs here) */
    V.loadPaintMs = GetTickCount() - t;
    V.loads++;
    V.loadMs = GetTickCount() - t0;
    V.loadChars = Slice_CtlLength(V.doc, &V.sl);
    V.guideTyping++;   /* UpdateWindow already painted the stripe via StripeBand */
    SyncSides();
    V.guideTyping--;
}

/*
 * Load the slice around anchor with the selection [selS, selE] (row as in
 * LoadSlice). If the selection doesn't fit in the new slice it is clamped
 * to it, or with moveSel the caret goes to the anchor instead. That's the
 * rule for scrolling, where the caret was left behind on purpose and a
 * clamped slice edge would be off screen.
 */
static void LoadAround(int anchor, int selS, int selE, int row, int moveSel, int lead)
{
    PwSlice ns;

    Slice_ChooseLead(V.doc, anchor, Target(), lead, VIEW_WHOLE_MAX, &ns);
    if (moveSel && (selS < ns.start || selS > ns.end || selE < ns.start || selE > ns.end)) {
        selS = selE = anchor;
    }
    LoadSlice(&ns, selS, selE, anchor, row);
}

/* Scrolling reached somewhere new: put `anchor` on the top row of a slice
 * around it, keeping the selection if it still fits. */
static void LoadAtTop(int anchor, int lead)
{
    int s, e;

    GetDocSel(&s, &e);
    LoadAround(anchor, s, e, 0, 1, lead);
}

/* New slice around anchor, keeping anchor's screen row if it is visible. */
static void Reslice(int anchor, int keepRow, int lead)
{
    int s, e, row = -1;

    GetDocSel(&s, &e);
    if (keepRow) {
        row = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(anchor), 0) -
              (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        if (row < 0 || row >= VisibleRows()) row = -1;
    }
    LoadAround(anchor, s, e, row, 0, lead);
}

/* ---- control -> document ------------------------------------------ */

/*
 * The control changed: find what changed and apply it to the document.
 * hintCtl: earliest control offset the change can start at (-1 = none).
 * preS/preE: document selection before the change (-1 = unknown).
 */
static void SyncFromControl(int hintCtl, int kind, int preS, int preE)
{
    PwSliceEdit ed;
    int n, got, st, caret, row, changed;
    DWORD t = GetTickCount();

    if (V.adrift) return;   /* not the document's text */
    n = (int)Ctl(WM_GETTEXTLENGTH, 0, 0);
    if (!EnsureBuf(n)) {
        /* Can't even read it: put the document's text back. */
        LoadSlice(&V.sl, V.sl.start, V.sl.start, V.sl.start, -1);
        Problem(VIEW_PROBLEM_NOMEM);
        return;
    }
    got = (int)Ctl(WM_GETTEXT, (WPARAM)(n + 1), (LPARAM)V.buf);
    if (got < 0) got = 0;
    if (got > n) got = n;
    V.tRead += GetTickCount() - t;

    t = GetTickCount();
    changed = Slice_Diff(V.doc, &V.sl, V.buf, got, hintCtl, &ed);
    V.tDiff += GetTickCount() - t;
    if (!changed) return;

    if (preS < 0) {
        preS = ed.start;
        preE = ed.end;
    }
    t = GetTickCount();
    st = Hist_Edit(V.hist, V.doc, ed.start, ed.end, ed.text, ed.len, kind, preS, preE);
    V.tEdit += GetTickCount() - t;
    if (st != PW_OK) {
        /* The document could not take it (out of memory): undo it on
         * screen by showing the document's text again. */
        LoadSlice(&V.sl, preS, preE, preS, -1);
        Problem(VIEW_PROBLEM_NOMEM);
        return;
    }
    V.sl.end += ed.len - (ed.end - ed.start);
    caret = ed.start + ed.len;
    V.synced = 1;

    if (ed.irregular) {
        /* A lone CR or LF got in (pasted text): the document has a line
         * break there; show it as the control expects, CRLF. */
        row = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)-1, 0) - (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        LoadSlice(&V.sl, caret, caret, caret, row >= 0 ? row : -1);
    }
    if (Hist_TakeDropped(V.hist)) Problem(VIEW_PROBLEM_HISTDROP);
    t = GetTickCount();
    NotifyText();
    V.tApp += GetTickCount() - t;
    if (Slice_CtlLength(V.doc, &V.sl) > VIEW_HARD_MAX) Reslice(caret, 1, LEAD_CENTRE);
}

/* ---- document -> control ------------------------------------------ */

/* The document changed (undo/redo/commands) since Doc_ChangeReset. */
static void SyncFromDoc(int selS, int selE)
{
    PwSlice ns = V.sl;
    int oldLen, cf, ct, df, dt, n;

    oldLen = (int)Ctl(WM_GETTEXTLENGTH, 0, 0);
    if (!V.adrift && Slice_FromDocChange(V.doc, &ns, oldLen, &cf, &ct, &df, &dt) &&
        EnsureBuf((dt - df) * 2) &&
        Slice_Render(V.doc, df, dt, V.buf, V.bufCap) >= 0) {
        V.selfEdit++;
        Ctl(EM_SETSEL, (WPARAM)cf, (LPARAM)ct);
        Ctl(EM_REPLACESEL, FALSE, (LPARAM)V.buf);
        V.selfEdit--;
        V.sl = ns;
        n = Slice_CtlLength(V.doc, &V.sl);
        if (selS >= V.sl.start && selE <= V.sl.end && n <= VIEW_HARD_MAX &&
            (int)Ctl(WM_GETTEXTLENGTH, 0, 0) == n) {   /* it took it */
            Ctl(EM_SETSEL, (WPARAM)DocToCtl(selS), (LPARAM)DocToCtl(selE));
            Ctl(EM_SCROLLCARET, 0, 0);
            SyncSides();
            return;
        }
    }
    /* Outside the slice, or the partial update didn't work: rebuild. */
    LoadAround(selS, selS, selE, -1, 0, LEAD_CENTRE);
}

/* ---- slice edges ---------------------------------------------------- */

/* After caret movement: re-slice if the caret is near an inner edge. */
static void CheckEdges(void)
{
    int s, e, len = Doc_Length(V.doc), edge = Target() / VIEW_EDGE_DIV;

    if (V.sl.start == 0 && V.sl.end == len) return;
    GetDocSel(&s, &e);
    if (V.sl.start > 0 && s - V.sl.start < edge) Reslice(s, 1, LEAD_UP);
    else if (V.sl.end < len && V.sl.end - e < edge) Reslice(e, 1, LEAD_DOWN);
}

/* After scrolling: re-slice when the top or bottom of the slice shows,
 * keeping the top visible line where it is. The anchor is on the top row,
 * so going up stays centred (what's below it must still fill the screen). */
static void CheckScroll(void)
{
    int first, count, anchor, len = Doc_Length(V.doc);

    if (V.sl.start == 0 && V.sl.end == len) return;
    first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
    count = (int)Ctl(EM_GETLINECOUNT, 0, 0);
    if (V.sl.start > 0 && first == 0) {
        anchor = CtlToDoc((int)Ctl(EM_LINEINDEX, (WPARAM)first, 0));
        LoadAtTop(anchor, LEAD_CENTRE);
    } else if (V.sl.end < len && first + VisibleRows() >= count) {
        anchor = CtlToDoc((int)Ctl(EM_LINEINDEX, (WPARAM)first, 0));
        LoadAtTop(anchor, LEAD_TOP_DOWN);
    }
}

/* ---- the document scrollbar --------------------------------------- */

/* Document line at the top of the screen. */
static int TopLine(void)
{
    int first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
    int ctl = (int)Ctl(EM_LINEINDEX, (WPARAM)first, 0);
    return Doc_LineFromPos(V.doc, CtlToDoc(ctl < 0 ? 0 : ctl));
}

/*
 * Where the thumb is drawn, as one number: its top and length in pixels
 * (proportional estimate) and whether it touches either end. -2 when the
 * whole document fits.
 */
static int ThumbKey(int pos, int lines, int rows)
{
    unsigned long track = (unsigned long)(V.h - 2 * GetSystemMetrics(SM_CYVSCROLL));
    int top, len, ends;

    if (lines <= rows) return -2;
    if ((long)track <= 0) track = 1;
    top = (int)(track * (unsigned long)pos / (unsigned long)lines);
    len = (int)(track * (unsigned long)rows / (unsigned long)lines);
    ends = (pos <= 0) | ((pos >= lines - rows) << 1);
    return (((top & 0x3FF) << 10 | (len & 0x3FF)) << 2) | ends;
}

/*
 * Put the thumb where the screen is: position = document line at the top,
 * range = all lines, page = visible rows. Only calls SetScrollInfo when
 * something changed, and only redraws when the thumb moves on screen: a
 * redraw cost ~20 ms on the 620LX, and in a long file Enter or PgDn
 * rarely moves the thumb a whole pixel (0.4.0.14). Left alone while the
 * thumb is being dragged, so it doesn't fight the stylus.
 *
 * With word wrap the range counts file lines, not wrapped rows, so a file
 * of long paragraphs gets a slightly uneven thumb; positions stay right.
 */
static void SyncThumb(void)
{
    SCROLLINFO si;
    int pos, lines, rows, key, redraw;

    if (!V.sb || !V.sbOn || !V.hwnd || V.tracking) return;
    pos = TopLine();
    lines = Doc_LineCount(V.doc);
    rows = VisibleRows();
    if (pos == V.sbPos && lines == V.sbLines && rows == V.sbRows) return;
    key = ThumbKey(pos, lines, rows);
    redraw = (V.sbPos < 0 || key != V.sbThumb);   /* sbPos -1: forced */
    V.sbThumb = key;
    V.sbPos = pos;
    V.sbLines = lines;
    V.sbRows = rows;

    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = lines - 1;
    si.nPage = (UINT)rows;
    si.nPos = pos;
    si.nTrackPos = 0;
    SetScrollInfo(V.sb, SB_CTL, &si, redraw);
}

/* ---- the line-number gutter --------------------------------------- */

static int GutterWidth(void)
{
    return (V.gutter && V.gutterOn) ? V.gutterW : 0;
}

/* Width for a document of `lines` lines: the widest number plus padding.
 * Whole-document numbers, so it doesn't change as slices load. */
static int GutterWidthFor(int lines)
{
    int digits = 1, w;

    while (lines >= 10) {
        lines /= 10;
        digits++;
    }
    if (digits < VIEW_GUTTER_DIGITS) digits = VIEW_GUTTER_DIGITS;
    w = VIEW_GUTTER_LEFT + digits * V.digitW + VIEW_GUTTER_RIGHT;
    return w < VIEW_GUTTER_MIN ? VIEW_GUTTER_MIN : w;
}

/*
 * The numbers for the rows on screen now, into out[0..max). Returns the
 * row count; *top gets the first row's y. Rows are read from the control
 * (EM_LINEINDEX counts wrapped rows), so wrapping is the control's own.
 * The first row sits at the top of the control's formatting rectangle
 * (it scrolls by whole rows), which also covers an empty control.
 */
static int GutterLabels(int *out, int max, int *top)
{
    RECT fr, cr;
    int first, count, rows, r;

    Ctl(EM_GETRECT, 0, (LPARAM)&fr);
    GetClientRect(V.hwnd, &cr);   /* excludes the horizontal scrollbar */
    *top = fr.top;
    if (V.lineHeight <= 0 || cr.bottom <= fr.top) return 0;
    rows = (cr.bottom - fr.top + V.lineHeight - 1) / V.lineHeight;
    if (rows > max) rows = max;
    first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
    count = (int)Ctl(EM_GETLINECOUNT, 0, 0);
    for (r = 0; r < rows; r++) {
        out[r] = (first + r < count)
               ? Slice_RowLabel(V.doc, &V.sl, (int)Ctl(EM_LINEINDEX, (WPARAM)(first + r), 0))
               : 0;
    }
    return rows;
}

static void PaintGutter(HWND g)
{
    PAINTSTRUCT ps;
    HDC dc;
    HFONT old = NULL;
    HBRUSH bg;
    RECT gr, rr, cr;
    SIZE sz;
    wchar_t t[16];
    int r, y, n, bottom, textW;

    dc = BeginPaint(g, &ps);
    if (!dc) return;
    GetClientRect(g, &gr);
    bg = V.bgBrush ? V.bgBrush : GetSysColorBrush(COLOR_WINDOW);
    if (V.hwnd) {
        /* Plain OS exposure reads from the control; SyncGutter passes fresh labels. */
        if (!V.gFresh) {
            V.gCount = GutterLabels(V.gLabels, VIEW_GUTTER_ROWS, &V.gTop);
        }
        V.gFresh = 0;
        GetClientRect(V.hwnd, &cr);
        bottom = cr.bottom;
    } else {
        V.gCount = 0;
        V.gTop = 0;
        bottom = 0;
    }
    if (V.font) old = (HFONT)SelectObject(dc, V.font);
    SetBkColor(dc, V.colBack);
    SetTextColor(dc, V.colNum);

    rr.left = 0;
    rr.right = gr.right - 1;          /* the last column is the separator */
    rr.top = 0;
    rr.bottom = V.gTop;
    if (rr.bottom > rr.top && rr.bottom > ps.rcPaint.top &&
        rr.top < ps.rcPaint.bottom && ps.rcPaint.left < rr.right) {
        FillRect(dc, &rr, bg);
    }
    y = V.gTop;
    for (r = 0; r < V.gCount; r++, y += V.lineHeight) {
        rr.top = y;
        rr.bottom = y + V.lineHeight;
        if (rr.bottom > bottom) rr.bottom = bottom;   /* a partly shown row */
        if (rr.bottom <= ps.rcPaint.top) continue;
        if (rr.top >= ps.rcPaint.bottom) break;
        if (ps.rcPaint.left >= rr.right) continue;
        n = 0;
        t[0] = 0;
        if (V.gLabels[r] > 0) {
            n = Pw_FormatInt(V.gLabels[r], t, 16);
        }
        textW = 0;
        if (n > 0) {
            if (V.uniformDigits && V.digitW > 0) {
                textW = n * V.digitW;
            } else if (GetTextExtentPoint32W(dc, t, n, &sz)) {
                textW = sz.cx;
            }
        }
        ExtTextOutW(dc, gr.right - VIEW_GUTTER_RIGHT - textW, y, ETO_OPAQUE | ETO_CLIPPED,
                    &rr, t, (UINT)n, NULL);
    }
    y = V.gTop + V.gCount * V.lineHeight;
    rr.top = y < bottom ? y : bottom;
    rr.bottom = gr.bottom;
    if (rr.bottom > rr.top && rr.bottom > ps.rcPaint.top &&
        rr.top < ps.rcPaint.bottom && ps.rcPaint.left < rr.right) {
        FillRect(dc, &rr, bg);
    }

    if (ps.rcPaint.right > gr.right - 1) {
        rr.left = gr.right - 1;
        rr.right = gr.right;
        rr.top = ps.rcPaint.top;
        rr.bottom = ps.rcPaint.bottom;
        if (rr.bottom > rr.top) {
            FillRect(dc, &rr, V.numBrush ? V.numBrush : GetSysColorBrush(COLOR_BTNSHADOW));
        }
    }

    if (old) SelectObject(dc, old);
    EndPaint(g, &ps);
}

static LRESULT CALLBACK GutterProc(HWND g, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        PaintGutter(g);
        return 0;
    case WM_ERASEBKGND:
        return 1;   /* PaintGutter covers every pixel */
    case WM_LBUTTONDOWN:
        if (V.hwnd) SetFocus(V.hwnd);   /* a tap here keeps the caret */
        return 0;
    }
    return DefWindowProcW(g, msg, wp, lp);
}

/*
 * Check whether labels[0..fullRows) is a pure vertical shift of
 * V.gLabels[0..fullRows) by `delta` rows (delta > 0 = scrolled down).
 */
static int GutterShiftMatch(const int *labels, int fullRows, int delta)
{
    int r;

    if (delta > 0) {
        for (r = 0; r < fullRows - delta; r++) {
            if (labels[r] != V.gLabels[r + delta]) return 0;
        }
        return 1;
    }
    for (r = -delta; r < fullRows; r++) {
        if (labels[r] != V.gLabels[r + delta]) return 0;
    }
    return 1;
}

/*
 * Bring the gutter up to date with the screen: widen or narrow it if the
 * line count gained or lost a digit, then scroll or repaint only the rows
 * whose number changed, at once, so it keeps step with the text.
 */
static void SyncGutter(void)
{
    int labels[VIEW_GUTTER_ROWS], n, top, r, w, changed = 0, shift = 0;
    RECT rr, gr, cr;

    if (!V.gutter || !V.gutterOn || !V.hwnd || V.gBusy) return;
    V.gBusy = 1;
    w = GutterWidthFor(Doc_LineCount(V.doc));
    if (w != V.gutterW) {
        V.gutterW = w;
        Place();   /* the control re-wraps at its new width */
        V.gCount = -1;
    }
    n = GutterLabels(labels, VIEW_GUTTER_ROWS, &top);
    if (n != V.gCount || top != V.gTop) {
        changed = 1;
        InvalidateRect(V.gutter, NULL, FALSE);
    } else {
        for (r = 0; r < n; r++) {
            if (labels[r] != V.gLabels[r]) {
                changed = 1;
                break;
            }
        }
        if (changed) {
            GetClientRect(V.gutter, &gr);
            GetClientRect(V.hwnd, &cr);
            /* Pure vertical scroll: BitBlt the overlapping rows and paint
             * only the newly exposed row(s) instead of redrawing all rows. */
            if (V.lineHeight > 0) {
                int fullRows = (cr.bottom - top) / V.lineHeight;
                int d, maxD;
                if (fullRows > n) fullRows = n;
                maxD = fullRows / 2;
                for (d = 1; d <= maxD; d++) {
                    if (GutterShiftMatch(labels, fullRows, d)) { shift = d; break; }
                    if (GutterShiftMatch(labels, fullRows, -d)) { shift = -d; break; }
                }
                if (shift != 0) {
                    rr.left = 0;
                    rr.right = gr.right - 1;
                    rr.top = top;
                    rr.bottom = top + fullRows * V.lineHeight;
                    ScrollWindowEx(V.gutter, 0, -shift * V.lineHeight, &rr, &rr,
                                   NULL, NULL, SW_INVALIDATE);
                    if (n > fullRows && labels[fullRows] != V.gLabels[fullRows]) {
                        rr.top = top + fullRows * V.lineHeight;
                        rr.bottom = cr.bottom;
                        InvalidateRect(V.gutter, &rr, FALSE);
                    }
                }
            }
            if (shift == 0) {
                rr = gr;
                rr.right = gr.right - 1;
                for (r = 0; r < n; r++) {
                    if (labels[r] == V.gLabels[r]) continue;
                    rr.top = top + r * V.lineHeight;
                    rr.bottom = rr.top + V.lineHeight;
                    InvalidateRect(V.gutter, &rr, FALSE);
                }
            }
        }
    }
    if (changed) {
        for (r = 0; r < n; r++) V.gLabels[r] = labels[r];
        V.gCount = n;
        V.gTop = top;
        V.gFresh = 1;
        UpdateWindow(V.gutter);
        V.gFresh = 0;
    }
    V.gBusy = 0;
}

/* After anything that can move the text: the gutter, then the thumb. */
static void SyncSides(void)
{
    SyncGutter();
    SyncThumb();
    /* The view's own changes (slices, undo, a new size) move or repaint
     * it too. With word wrap on, SyncGuide only checks the width: at
     * start the control is 1 px wide until View_Move, and the control's
     * WM_SIZE didn't reach ViewProc to place it (620LX, 0.4.0.44: hidden
     * until toggled). */
    if (V.guideCol) {
        SyncGuide(0);
        if (!V.guideTyping) RequestGuide(-1, -1);
    }
}

/* Scroll so document line `line` is at the top. Within the slice this is a
 * control scroll; otherwise (or when allowReslice and the slice would run
 * out below) a new slice is loaded around it. Returns 1 if it moved. */
static int ScrollToLine(int line, int allowReslice)
{
    int p, first, vis, rowsLeft;

    if (line < 0) line = 0;
    if (line >= Doc_LineCount(V.doc)) line = Doc_LineCount(V.doc) - 1;
    p = Doc_LineStart(V.doc, line);

    if (p >= V.sl.start && p <= V.sl.end) {
        vis = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(p), 0);
        rowsLeft = (int)Ctl(EM_GETLINECOUNT, 0, 0) - vis;
        if (!allowReslice || rowsLeft > VisibleRows() || V.sl.end == Doc_Length(V.doc)) {
            first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
            if (vis != first) {
                int p0 = V.guidePainted;
                Ctl(EM_LINESCROLL, 0, (LPARAM)(vis - first));
                if (V.guideX >= 0 && V.guidePainted == p0 && !GetUpdateRect(V.hwnd, NULL, FALSE)) {
                    StripeRows(vis, GUIDE_ROW_MAX);
                }
            }
            return 1;
        }
    }
    if (!allowReslice) return 0;
    LoadAtTop(p, LEAD_DOWN);
    return 1;
}

/* With timing on: the last slice load, appended to a status message.
 * `loaded` marks one that happened during this message. */
static void AppendLoad(wchar_t *m, int cap, int loaded)
{
    wchar_t l[64];

    if (!V.timing || V.loads == 0) return;
    wsprintfW(l, L"|load %lu/%d%s st %lu ps %lu pt %lu", V.loadMs, V.loadChars,
              loaded ? L"*" : L"", V.loadSetMs, V.loadPosMs, V.loadPaintMs);
    Pw_StrAppend(m, cap, l);
}

/* "Line x of y" while dragging the thumb. Carries the load figures when
 * timing is on, or the drag would hide them (owner, 0.4.0.16). */
static void TrackMessage(int line)
{
    wchar_t m[112];

    if (!V.hooks.message) return;
    wsprintfW(m, L"Line %d of %d", line + 1, Doc_LineCount(V.doc));
    AppendLoad(m, 112, 0);
    V.hooks.message(m);
}

static void ResetPhases(void)
{
    V.tRead = V.tDiff = V.tEdit = V.tView = V.tApp = 0;
}

/*
 * Timing readout: where an observed message's time went, in ms.
 *   EDIT  the control's own handling (insert, re-wrap, repaint)
 *   rd    reading the control's text (WM_GETTEXT)
 *   df    comparing it with the slice (Slice_Diff)
 *   ed    applying it to the document and undo history (Hist_Edit)
 *   vw    view upkeep: slice edges and loads, scrollbar (line queries)
 *   ui    the app's hooks: title and status bar
 * The last slice load (ms / control chars, then st = WM_SETTEXT and
 * ps = placing the caret and scrolling, pt = painting, all included in ms)
 * stays on the
 * end, so a load isn't lost when the next key overwrites the message.
 */
static void ReportTiming(DWORD ctlMs, int loadsBefore)
{
    wchar_t m[160];
    DWORD ours = V.tRead + V.tDiff + V.tEdit + V.tView + V.tApp;
    int loaded = (V.loads != loadsBefore);

    if (!V.timing || !V.hooks.message) return;
    if (!V.synced && !loaded && ctlMs + ours < VIEW_TIMING_MIN_MS) return;
    wsprintfW(m, L"EDIT %lu|rd %lu df %lu ed %lu vw %lu ui %lu",
              ctlMs, V.tRead, V.tDiff, V.tEdit, V.tView, V.tApp);
    if (V.guideCol) {   /* the previous key's: they come after the readout */
        wchar_t g[48];
        wsprintfW(g, L"|gd %lu er %lu pt %lu", V.tGuide, V.tErase, V.tPaint);
        Pw_StrAppend(m, 160, g);
    }
    AppendLoad(m, 160, loaded);
    V.hooks.message(m);
}

/* ---- the subclass procedure ----------------------------------------- */

/*
 * A double-tap selects a word, and the EDIT control (as on desktop
 * Windows) includes the spaces after it. Keep the control's own word
 * rules but drop trailing blanks, so typing over a word keeps its space
 * (owner request, 2026-12-06). A selection of blanks only is left as is.
 */
static void TrimWordSelection(void)
{
    int s, e, ds, de;

    GetCtlSel(&s, &e);
    if (e <= s) return;
    ds = CtlToDoc(s);
    de = CtlToDoc(e);
    while (de > ds && (PW_DOC_AT(V.doc, de - 1) == L' ' || PW_DOC_AT(V.doc, de - 1) == L'\t')) de--;
    if (de == ds || de == CtlToDoc(e)) return;
    Ctl(EM_SETSEL, (WPARAM)DocToCtl(ds), (LPARAM)DocToCtl(de));
    Hist_Seal(V.hist);
    NotifyCaret();
}

static int IsObserved(UINT msg)
{
    switch (msg) {
    case WM_CHAR: case WM_KEYDOWN: case WM_KEYUP:
    case WM_CUT: case WM_PASTE: case WM_CLEAR: case EM_REPLACESEL:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_MOUSEMOVE:
    case WM_VSCROLL:
        return 1;
    }
    return 0;
}

static int ChangesText(UINT msg)
{
    return msg == WM_CHAR || msg == WM_KEYDOWN || msg == WM_CUT ||
           msg == WM_PASTE || msg == WM_CLEAR || msg == EM_REPLACESEL;
}

static int KindOf(UINT msg, WPARAM wp)
{
    if (msg == WM_CHAR) {
        if (wp == 8) return HIST_BACKSPACE;
        if (wp >= 32 || wp == L'\t' || wp == L'\r') return HIST_TYPING;
        return HIST_OTHER;
    }
    if (msg == WM_KEYDOWN && wp == VK_DELETE) return HIST_DELETE;
    return HIST_OTHER;
}

static void AfterObserved(UINT msg)
{
    int s, e, hint, moved;
    DWORD t;

    /* Back in the text: a thumb drag is over even if CE never sent its
     * closing SB_THUMBPOSITION/SB_ENDSCROLL. */
    V.tracking = 0;
    V.trackLine = -1;

    /* EN_CHANGE should have told us; if the length moved without one,
     * sync anyway (same-length changes always send EN_CHANGE). */
    if (!V.pending && ChangesText(msg) &&
        (int)Ctl(WM_GETTEXTLENGTH, 0, 0) != Slice_CtlLength(V.doc, &V.sl)) {
        V.pending = 1;
    }

    GetCtlSel(&s, &e);
    moved = (s != V.preCtlStart || e != V.preCtlEnd);
    if (V.pending) {
        V.pending = 0;
        hint = (V.preCtlStart < s) ? V.preCtlStart : s;
        SyncFromControl(hint, V.kind, V.preDocStart, V.preDocEnd);
    } else if (moved) {
        Hist_Seal(V.hist);   /* caret moved: next typing is a new step */
    }

    /* Nothing changed (a letter's key-down or key-up, a still mouse):
     * skip the upkeep. A keystroke is three messages, and 0.4.0.11 did
     * all of this three times per key (620LX timing, 2026-12-06). */
    if (!V.synced && !moved && !V.scrolled) return;

    t = GetTickCount();
    if (V.scrolled) {
        V.scrolled = 0;
        CheckScroll();
    } else if (msg != WM_MOUSEMOVE && msg != WM_LBUTTONDOWN) {
        CheckEdges();
    }
    SyncSides();
    V.tView += GetTickCount() - t;

    t = GetTickCount();
    NotifyCaret();
    V.tApp += GetTickCount() - t;
}

/* |dx| + |dy| (no CRT abs on CE) */
static int Dist(int dx, int dy)
{
    return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
}

/* 1 if the caret is at the selection's start (ctl positions s < e), 0 if
 * at its end: the control doesn't say which end is the anchor, so the
 * caret's pixel is compared with both ends'. -1 if it can't tell. */
static int CaretAtStart(int s, int e)
{
    POINT pt;
    LRESULT ps, pe;
    int ds, de;

    if (s == e) return 1;
    if (!GetCaretPos(&pt)) return -1;
    ps = Ctl(EM_POSFROMCHAR, (WPARAM)s, 0);
    pe = Ctl(EM_POSFROMCHAR, (WPARAM)e, 0);   /* -1 at the very end, maybe */
    if (ps == -1 && pe == -1) return -1;
    ds = ps == -1 ? 0x7FFF : Dist((short)LOWORD(ps) - pt.x, (short)HIWORD(ps) - pt.y);
    de = pe == -1 ? 0x7FFF : Dist((short)LOWORD(pe) - pt.x, (short)HIWORD(pe) - pt.y);
    if (ps == -1) return de <= 2 ? 0 : 1;   /* not at the end: at the start */
    if (pe == -1) return ds <= 2 ? 1 : 0;
    return ds <= de;
}

/* After a first Home or End went through the control: where it left the
 * selection. */
static void TwiceNote(void)
{
    GetDocSel(&V.twS, &V.twE);
}

/*
 * Home twice, End twice (as the BRIEF editor; owner, 2026-12-09): the
 * first press is the control's (start or end of the row); pressed again
 * straight after, the document's start or end, and with Shift the
 * selection is taken there (to the slice's edge, as Select All, until
 * selection lives in the doc). Ctrl+Home/End stay as they were; this is
 * for keyboards without them in reach (the 620LX: Alt+Left/Right are
 * Home/End, and with Ctrl they arrive as Ctrl+Alt+Left/Right). "Straight
 * after": no other key between (Shift, Ctrl and Alt don't count, so the
 * 620LX's Alt may be let go), the same Shift state, and the selection
 * where the first press left it (a tap, Find or Go to Line in between
 * start over). A held key's repeats are first presses.
 * Returns 1 when it took the key; else sets *first if this Home or End
 * is a first press for TwiceNote to record once the control has it.
 */
static int TwiceKey(WPARAM wp, LPARAM lp, int *first)
{
    int shift, s, e, to, cs, ce, at;

    if (wp == VK_SHIFT || wp == VK_CONTROL || wp == VK_MENU) return 0;
    if ((wp != VK_HOME && wp != VK_END) || GetKeyState(VK_CONTROL) < 0) {
        V.twKey = 0;
        return 0;
    }
    shift = GetKeyState(VK_SHIFT) < 0;
    GetDocSel(&s, &e);
    if (!(lp & 0x40000000) && V.twKey == (int)wp && V.twShift == shift &&
            s == V.twS && e == V.twE) {
        V.twKey = 0;
        if (shift) {
            to = (wp == VK_HOME) ? V.sl.start : V.sl.end;
            View_SetSel(V.twAnchor, to);
        } else {
            to = (wp == VK_HOME) ? 0 : Doc_Length(V.doc);
            View_SetSel(to, to);
        }
        return 1;
    }
    V.twKey = (int)wp;
    V.twShift = shift;
    /* The anchor (the end the caret isn't at) now, not after the press:
     * near a slice's edge that loads a new slice, and the caret is then
     * always at the selection's end. */
    GetCtlSel(&cs, &ce);
    at = CaretAtStart(cs, ce);
    if (at < 0) at = (wp == VK_HOME);
    V.twAnchor = at ? e : s;
    *first = 1;
    return 0;
}

static LRESULT CALLBACK ViewProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT r;
    RECT band;
    int observe, s, e, loadsBefore = 0, restripe = 0, twice = 0;
    int wrapped = 0, preFirst = 0;
    DWORD t0 = 0, t1 = 0;

    /* The indicator's rows, once per burst of messages (RequestGuide). */
    if (msg == VIEW_GUIDE_MSG) {
        if (hwnd == V.hwnd) GuideDue();
        return 0;
    }
    if (msg == WM_TIMER && wp == VIEW_GUIDE_TIMER) {
        KillTimer(hwnd, VIEW_GUIDE_TIMER);
        if (hwnd == V.hwnd) GuideDue();
        return 0;
    }

    /* A window being replaced (word wrap toggle) is no longer the view. */
    if (hwnd != V.hwnd) return CallWindowProcW(V.orig, hwnd, msg, wp, lp);

    /* The editor background, including below the last row: CE's EDIT
     * only colours rows holding text from WM_CTLCOLOREDIT (0.3,
     * hw-proven). */
    if (msg == WM_ERASEBKGND && V.bgBrush) {
        RECT rc, gr;
        DWORD te = GetTickCount();
        if (GetClipBox((HDC)wp, &rc) == ERROR) GetClientRect(hwnd, &rc);
        /* Two fills, not the stripe's screen-wide pattern brush: tiling
         * that may be what made Backspace slow with the indicator on
         * (620LX, 0.4.0.52: typing draws, deleting erases). The stripe's
         * own brush is solid, or an 8 px pattern when dotted. */
        FillRect((HDC)wp, &rc, V.bgBrush);
        if (V.guideX >= 0 && V.guideSolid) {
            gr = rc;
            if (gr.left < V.guideX) gr.left = V.guideX;
            if (gr.right > V.guideX + GUIDE_W) gr.right = V.guideX + GUIDE_W;
            if (gr.left < gr.right) FillRect((HDC)wp, &gr, V.guideSolid);
        }
        V.tErase = GetTickCount() - te;
        return 1;
    }

    /* Focus: the app themes the selection only while the text has it. */
    if ((msg == WM_SETFOCUS || msg == WM_KILLFOCUS) && V.hooks.focus) {
        V.hooks.focus(msg == WM_SETFOCUS, (HWND)wp);
    }

    /* Key-ups go too: the app swallows the Alt release after an Alt
     * shortcut, or the system opens the menu (see AppShortcut). */
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_CHAR || msg == WM_SYSCHAR ||
         msg == WM_KEYUP || msg == WM_SYSKEYUP) &&
        V.hooks.shortcut && V.hooks.shortcut(msg, wp)) {
        /* A command's key between two Homes: not "straight after". */
        if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) &&
            wp != VK_SHIFT && wp != VK_CONTROL && wp != VK_MENU) {
            V.twKey = 0;
        }
        return 0;
    }
    /* Tab as spaces: replace the tab with spaces to the next stop, sent
     * back through here so it is observed (and undone) like any typing. */
    if (msg == WM_CHAR && wp == L'\t' && V.tabSpaces > 0 && V.depth == 0 && V.selfEdit == 0) {
        wchar_t sp[9];
        int i, n;
        GetDocSel(&s, &e);
        n = Edit_TabSpaces(V.doc, s < e ? s : e, V.tabSpaces);
        for (i = 0; i < n; i++) sp[i] = L' ';
        sp[n] = 0;
        SendMessageW(hwnd, EM_REPLACESEL, TRUE, (LPARAM)sp);
        return 0;
    }

    /* CE's own EDIT undo is broken (0.3, hw-proven); use ours. */
    if (msg == WM_UNDO || msg == EM_UNDO) return View_Undo();

    /* The stylus rested while dragging the thumb past the slice. */
    if (msg == WM_TIMER && wp == VIEW_TRACK_TIMER) {
        KillTimer(hwnd, VIEW_TRACK_TIMER);
        if (V.tracking && V.trackLine >= 0) {
            e = V.trackLine;
            V.trackLine = -1;
            loadsBefore = V.loads;
            ResetPhases();
            t0 = GetTickCount();
            ScrollToLine(e, 1);
            V.tView = GetTickCount() - t0;
            if (V.timing) ReportTiming(0, loadsBefore);
        }
        return 0;
    }

    /* Home or End pressed again, straight after (TwiceKey). */
    if (msg == WM_KEYDOWN && V.depth == 0 && TwiceKey(wp, lp, &twice)) return 0;

    /* Ctrl+Home / Ctrl+End: the document's ends, not the slice's (the
     * control alone would stop at the slice edge). */
    if (msg == WM_KEYDOWN && (wp == VK_HOME || wp == VK_END) &&
        GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) >= 0) {
        s = (wp == VK_HOME) ? 0 : Doc_Length(V.doc);
        View_SetSel(s, s);
        return 0;
    }

    observe = (V.depth == 0 && V.selfEdit == 0 && IsObserved(msg));
    if (observe) {
        GetCtlSel(&s, &e);
        V.preCtlStart = s;
        V.preCtlEnd = e;
        V.preDocStart = CtlToDoc(s);
        V.preDocEnd = CtlToDoc(e);
        V.kind = KindOf(msg, wp);
        V.pending = 0;
        V.synced = 0;
        loadsBefore = V.loads;
        ResetPhases();
        if (V.guideCol) {
            V.guideRows = (int)Ctl(EM_GETLINECOUNT, 0, 0);
            preFirst = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        }
        t0 = GetTickCount();
    }
    /*
     * Scrollbar use arrives as WM_VSCROLL NESTED inside another message
     * (the tap that started the drag), so note it at any depth and check
     * the slice edges once the outermost message is done. 0.4.0.3 only
     * looked at top-level WM_VSCROLL and never re-sliced (owner, x86em).
     */
    if (msg == WM_VSCROLL && V.selfEdit == 0) V.scrolled = 1;

    if (msg == WM_PAINT) {
        t0 = GetTickCount();
        /* Rows painted across the stripe get it back right after (StripeBand). */
        restripe = V.guideX >= 0 && V.guideSolid && GetUpdateRect(hwnd, &band, FALSE) &&
                   band.left < V.guideX + GUIDE_W && band.right > V.guideX;
    }
    V.depth++;
    r = CallWindowProcW(V.orig, hwnd, msg, wp, lp);
    V.depth--;
    if (msg == WM_PAINT) {
        if (restripe) StripeBand(band.top, band.bottom);
        V.tPaint = GetTickCount() - t0;
    }
    if (observe) t1 = GetTickCount();
    if (V.depth == 0 && V.hwnd) {
        if (msg == WM_LBUTTONDBLCLK) TrimWordSelection();
        if (observe) {
            V.guideTyping = 1;   /* SyncSides inside: rows requested below */
            AfterObserved(msg);
            if (msg == WM_CHAR) wrapped = AutoWrap(wp);
            V.guideTyping = 0;
            if (V.timing) ReportTiming(t1 - t0, loadsBefore);
        } else if (V.scrolled) {
            V.scrolled = 0;
            CheckScroll();
            SyncSides();
            NotifyCaret();
        } else if (msg == WM_TIMER || msg == WM_SIZE) {
            SyncSides();   /* e.g. auto-scroll while selecting */
        }
        /* The indicator moves with sideways scrolling (any message can
         * cause it: keys, taps, the scrollbar), or off the edge on a
         * resize. */
        if (V.guideCol) {
            if (msg != WM_PAINT && msg != WM_ERASEBKGND && (!V.wrap || msg == WM_SIZE)) {
                SyncGuide(0);
            }
            if (MayPaintRows(msg, wp)) {
                if (wrapped || (observe && ChangesText(msg) &&
                    (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0) != preFirst)) {
                    StripeRows(0, GUIDE_ROW_MAX);
                } else if (observe && ChangesText(msg)) {
                    GuideAfterEdit();
                } else {
                    RequestGuide(-1, -1);
                }
            }
        }
        if (twice) TwiceNote();
    }
    return r;
}

/* ---- creating the control ------------------------------------------- */

static int EditWidth(void)
{
    int w = V.w - ((V.sb && V.sbOn) ? V.sbWidth : 0) - GutterWidth();
    return w > 0 ? w : 0;
}

/* Gutter | control | scrollbar, in the view's rectangle. */
static void Place(void)
{
    int gw = GutterWidth();

    if (V.gutter && gw > 0) MoveWindow(V.gutter, V.x, V.y, gw, V.h, TRUE);
    if (V.hwnd) MoveWindow(V.hwnd, V.x + gw, V.y, EditWidth(), V.h, TRUE);
    if (V.sb && V.sbOn) MoveWindow(V.sb, V.x + gw + EditWidth(), V.y,
                         V.w - gw - EditWidth(), V.h, TRUE);
}

static HWND MakeEdit(void)
{
    /* No WS_VSCROLL: the document scrollbar (V.sb) replaces it. No border
     * either, so the two sit flush with nothing to patch (0.3 needed a 1px
     * "seam" static and a corner filler). */
    /* ES_NOHIDESEL: a match stays highlighted while the Replace dialog
     * has the focus (0.4.0.19). */
    DWORD style = WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL;
    HWND h;
    HDC dc;
    HFONT old;
    TEXTMETRICW tm;
    SIZE digit;

    /* Without wrap, ES_AUTOHSCROLL keeps lines whole even when the
     * horizontal scrollbar is hidden (View_SetScrollbars). */
    if (!V.wrap) style |= ES_AUTOHSCROLL | (V.sbOn ? WS_HSCROLL : 0);
    /*
     * Create at 0x0, then move to the real size: CE's EDIT appears to set
     * up its scrollbars on resize. Created at full size (0.4.0.5's word
     * wrap toggle) it had no vertical scrollbar at all, while startup
     * (created 1x1, then laid out) and 0.3's toggle (created 0x0, then
     * resized; device-proven) both had one. Inferred, owner x86em,
     * 2026-12-06. Callers load text after this, so it wraps at the
     * right width (0.3 lesson: size before content).
     */
    h = CreateWindowW(L"EDIT", NULL, style, 0, 0, 0, 0,
                      V.parent, (HMENU)V.ctlId, V.inst, NULL);
    if (!h) return NULL;
    MoveWindow(h, V.x + GutterWidth(), V.y, EditWidth(), V.h, TRUE);

    SendMessageW(h, EM_LIMITTEXT, (WPARAM)EDIT_TEXT_LIMIT, 0);
    SendMessageW(h, EM_SETMARGINS, EC_LEFTMARGIN, MAKELONG(2, 0));
    if (V.font) SendMessageW(h, WM_SETFONT, (WPARAM)V.font, TRUE);
    if (V.tabChars > 0) {   /* after the font: the units are its average width */
        int stop = V.tabChars * DLU_PER_CHAR;
        SendMessageW(h, EM_SETTABSTOPS, 1, (LPARAM)&stop);
    }

    V.lineHeight = 0;
    V.uniformDigits = 0;
    V.fixedW = 0;
    V.maxCharW = 0;
    dc = GetDC(h);
    if (dc) {
        SIZE s1, s2, s3;
        int d, same = 1;
        wchar_t dcCh;

        old = V.font ? (HFONT)SelectObject(dc, V.font) : NULL;
        if (GetTextMetricsW(dc, &tm)) {
            V.lineHeight = tm.tmHeight;
            V.aveW = tm.tmAveCharWidth;
            V.maxCharW = tm.tmMaxCharWidth;
        }
        if (GetTextExtentPoint32W(dc, L"0", 1, &digit) && digit.cx > 0) {
            V.digitW = digit.cx;
            for (d = 1; d <= 9; d++) {
                dcCh = (wchar_t)(L'0' + d);
                if (!GetTextExtentPoint32W(dc, &dcCh, 1, &s1) || s1.cx != V.digitW) {
                    same = 0;
                    break;
                }
            }
            V.uniformDigits = same;
            /* Verify fixed-pitch ASCII width (skip EM_POSFROMCHAR in StripeRows). */
            if (same && (tm.tmPitchAndFamily & TMPF_FIXED_PITCH) == 0 &&
                GetTextExtentPoint32W(dc, L"i", 1, &s1) &&
                GetTextExtentPoint32W(dc, L"W", 1, &s2) &&
                GetTextExtentPoint32W(dc, L" ", 1, &s3) &&
                s1.cx == V.digitW && s2.cx == V.digitW && s3.cx == V.digitW) {
                V.fixedW = V.digitW;
            }
        }
        if (old) SelectObject(dc, old);
        ReleaseDC(h, dc);
    }

    V.orig = (WNDPROC)SetWindowLongW(h, GWL_WNDPROC, (LONG)ViewProc);
    V.hwnd = h;
    V.sbPos = V.sbLines = V.sbRows = -1;
    V.gCount = -1;
    if (V.gutter) InvalidateRect(V.gutter, NULL, FALSE);
    V.guidePending = V.guideWaits = 0;   /* one posted to an old control died with it */
    MeasureGuide();   /* the font, and so the column's x, may differ */
    if (V.guideCol) SyncGuide(1);
    return h;
}

/* ---- public API ------------------------------------------------------ */

int View_Create(HWND parent, HINSTANCE inst, int ctlId, PwDoc *doc,
                PwHistory *hist, HFONT font, int wrap, int scrollbars,
                const PwViewHooks *hooks)
{
    static int gutterClass = 0;   /* registered once per process */
    WNDCLASSW wc;

    V.hwnd = NULL;
    V.parent = parent;
    V.inst = inst;
    V.ctlId = ctlId;
    V.doc = doc;
    V.hist = hist;
    V.font = font;
    V.wrap = wrap;
    V.sbOn = scrollbars ? 1 : 0;
    V.x = V.y = 0;
    V.w = V.h = 1;
    V.sl.start = V.sl.end = 0;
    V.depth = V.pending = V.selfEdit = V.scrolled = 0;
    V.tracking = 0;
    V.trackLine = -1;
    V.timing = 0;
    V.loads = 0;
    if (hooks) V.hooks = *hooks;

    V.buf = Pw_AllocChars(VIEW_BUF_MIN);
    V.bufCap = V.buf ? VIEW_BUF_MIN : 0;
    if (!V.buf) return 0;

    V.colText = GetSysColor(COLOR_WINDOWTEXT);
    V.colBack = GetSysColor(COLOR_WINDOW);
    V.colNum = GetSysColor(COLOR_GRAYTEXT);
    V.bgBrush = V.numBrush = NULL;
    V.numBmp = NULL;
    V.guideSolid = NULL;
    V.guideDotBmp = NULL;
    V.guidePainted = 0;
    V.guideX = -1;

    /* The gutter. Without it the app still works, with no line numbers. */
    V.gutterOn = 1;
    V.gutterW = 0;
    V.gCount = -1;
    V.gFresh = 0;
    V.gBusy = 0;
    V.digitW = 8;
    if (!gutterClass) {
        wc.style = 0;
        wc.lpfnWndProc = GutterProc;
        wc.cbClsExtra = 0;
        wc.cbWndExtra = 0;
        wc.hInstance = inst;
        wc.hIcon = NULL;
        wc.hCursor = NULL;
        wc.hbrBackground = NULL;   /* PaintGutter covers it */
        wc.lpszMenuName = NULL;
        wc.lpszClassName = VIEW_GUTTER_CLASS;
        gutterClass = (RegisterClassW(&wc) != 0);
    }
    V.gutter = gutterClass
             ? CreateWindowW(VIEW_GUTTER_CLASS, NULL, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                             parent, (HMENU)VIEW_GUTTER_ID, inst, NULL)
             : NULL;

    V.sbWidth = GetSystemMetrics(SM_CXVSCROLL);
    if (V.sbWidth <= 0) V.sbWidth = 13;
    V.sb = CreateWindowW(L"SCROLLBAR", NULL, WS_CHILD | (V.sbOn ? WS_VISIBLE : 0) | SBS_VERT,
                         0, 0, 0, 0, parent, (HMENU)VIEW_SB_ID, inst, NULL);
    /* Without it, the app still works; the document just can't be
     * scrolled with a bar (keys and the caret still page it). */

    if (!MakeEdit()) return 0;
    View_Reload(0);
    return 1;
}

void View_Destroy(void)
{
    HWND h = V.hwnd;

    V.hwnd = NULL;
    if (h) DestroyWindow(h);
    if (V.sb) DestroyWindow(V.sb);
    V.sb = NULL;
    if (V.gutter) DestroyWindow(V.gutter);
    V.gutter = NULL;
    if (V.bgBrush) DeleteObject(V.bgBrush);
    if (V.numBrush) DeleteObject(V.numBrush);
    if (V.numBmp) DeleteObject(V.numBmp);   /* after its brush */
    V.bgBrush = V.numBrush = NULL;
    V.numBmp = NULL;
    DropGuide();
    Pw_Free(V.buf);
    V.buf = NULL;
    V.bufCap = 0;
}

HWND View_Hwnd(void)
{
    return V.hwnd;
}

void View_Move(int x, int y, int w, int h)
{
    V.x = x;
    V.y = y;
    V.w = w;
    V.h = h;
    Place();
    V.sbPos = -1;
    V.gCount = -1;
    SyncSides();
}

/* Halfway between two colours: gray numbers on any background. */
static COLORREF Blend(COLORREF a, COLORREF b)
{
    return RGB((GetRValue(a) + GetRValue(b)) / 2,
               (GetGValue(a) + GetGValue(b)) / 2,
               (GetBValue(a) + GetBValue(b)) / 2);
}

/* ---- the column indicator ------------------------------------------ */

/*
 * The column indicator is drawn behind the text (a row whose text reaches
 * the column has no stripe there, which marks it), in two places:
 *
 *  - On erase (WM_ERASEBKGND): fills the clip box with solid V.bgBrush and
 *    overdraws the 2 px stripe with V.guideSolid (solid on colour, 8x8
 *    DotBrush when dotted). The old screen-wide background pattern brush
 *    was dropped after 620LX pwbench showed pattern FillRects are ~16-28x
 *    slower than solid ones; WM_CTLCOLOREDIT returns solid V.bgBrush.
 *  - Over rows and below the last row (StripeRows / StripeBand / PaintGuide):
 *    CE's EDIT fills each row's empty end with the text background colour,
 *    not the brush (620LX, 0.4.0.43), and deleted trailing rows clear the
 *    same way (0.4.0.47). StripeRows coalesces contiguous bare rows and
 *    trailing empty space into vertical runs, one FillRect per run.
 *
 * The stripe's x moves with horizontal scrolling (word wrap off), checked
 * after each message: the control is repainted when it moves.
 */

static void DropGuide(void)
{
    if (V.guideSolid) DeleteObject(V.guideSolid);
    if (V.guideDotBmp) DeleteObject(V.guideDotBmp);   /* after its brush */
    V.guideSolid = NULL;
    V.guideDotBmp = NULL;
    V.guideX = -1;
    V.guidePending = V.guideWaits = 0;   /* a posted paint may die with the old control */
}

/*
 * The stripe on the visible rows asked for whose text ends left of it.
 * Per row: its start, length and last char's x, from the control (or the
 * fixed-pitch ASCII fast path in RowReachesGuide). A row's end is its last
 * char's x plus an average width (exact for fixed-width fonts; a tab
 * there may end further, over blank space only).
 */
/* The visible rows' first: its number, and *topY its client y. */
static int FirstRow(int *topY)
{
    int first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
    LRESULT pos = Ctl(EM_POSFROMCHAR, (WPARAM)Ctl(EM_LINEINDEX, (WPARAM)first, 0), 0);

    *topY = (pos != -1) ? (short)HIWORD(pos) : 0;   /* signed: 0.3 lesson */
    if (*topY < 0 || *topY >= V.lineHeight) *topY = 0;
    return first;
}

/* 1 if control row [idx, idx+len) reaches or crosses V.guideX.
 * Fast paths with word wrap on skip EM_POSFROMCHAR (~3 ms/row on SH3):
 *  - Verified fixed-pitch fonts: pure ASCII rows clear of the boundary.
 *  - Proportional fonts: short non-control rows guaranteed left of guideX
 *    even if every glyph were tmMaxCharWidth wide. */
static int RowReachesGuide(int idx, int len)
{
    LRESULT pos;

    if (len <= 0) return 0;
    if (V.wrap) {
        if (V.fixedW > 0) {
            int shortOk = (EDIT_MARGIN + (len + 1) * V.fixedW <= V.guideX);
            int longOk = (EDIT_MARGIN + (len - 1) * V.fixedW > V.guideX);
            if (shortOk || longOk) {
                int docPos = CtlToDoc(idx);
                if (docPos + len <= V.sl.end) {
                    int k, ascii = 1;
                    for (k = 0; k < len; k++) {
                        wchar_t c = PW_DOC_AT(V.doc, docPos + k);
                        if (c < 0x20 || c > 0x7E) {
                            ascii = 0;
                            break;
                        }
                    }
                    if (ascii) return longOk ? 1 : 0;
                }
            }
        } else if (V.maxCharW > 0 &&
                   EDIT_MARGIN + (len + 1) * V.maxCharW <= V.guideX) {
            int docPos = CtlToDoc(idx);
            if (docPos + len <= V.sl.end) {
                int k, plain = 1;
                for (k = 0; k < len; k++) {
                    if (PW_DOC_AT(V.doc, docPos + k) < 0x20) {
                        plain = 0;   /* tabs can expand wider than maxCharW */
                        break;
                    }
                }
                if (plain) return 0;
            }
        }
    }
    pos = Ctl(EM_POSFROMCHAR, (WPARAM)(idx + len - 1), 0);
    return pos == -1 || (short)LOWORD(pos) + V.aveW > V.guideX;
}

/*
 * The stripe on control rows from..to (clipped to the visible ones) whose
 * text ends left of it. Reaching the last row, below it too: rows deleted
 * there are cleared with the text background colour, not the brush
 * (620LX, 0.4.0.47: select all + Backspace left them white).
 *
 * Contiguous bare rows (and the empty space below the last row) are merged
 * into a single FillRect per vertical run: on CE 2.0/SH3 each FillRect
 * crosses GWES (~10 ms fixed cost), so 12 per-row rects took 118 ms solid /
 * 300 ms dotted vs. ~15 ms for one merged rect (pwbench, 620LX).
 */
static void StripeRows(int from, int to)
{
    RECT rc, r;
    HDC dc = NULL;
    int first, last, origTo, row, idx, len, topY;
    int runTop = -1, runBot = -1, yTop, yBot, belowTop;

    if (V.guideX < 0 || !V.guideSolid || !V.hwnd || V.lineHeight <= 0) return;
    GetClientRect(V.hwnd, &rc);
    first = FirstRow(&topY);
    last = first + (rc.bottom + V.lineHeight - 1) / V.lineHeight - 1;
    row = (int)Ctl(EM_GETLINECOUNT, 0, 0) - 1;
    if (last > row) last = row;
    origTo = to;
    if (from < first) from = first;
    if (to > last) to = last;

    r.left = V.guideX < 0 ? 0 : V.guideX;
    r.right = V.guideX + GUIDE_W;

    for (row = from; row <= to; row++) {
        idx = (int)Ctl(EM_LINEINDEX, (WPARAM)row, 0);
        if (idx < 0) break;
        len = (int)Ctl(EM_LINELENGTH, (WPARAM)idx, 0);
        if (RowReachesGuide(idx, len)) {
            /* Text reaches the column: flush any open bare run above. */
            if (runTop >= 0) {
                if (!dc) {
                    dc = GetDC(V.hwnd);
                    if (!dc) return;
                    HideCaret(V.hwnd);
                }
                r.top = runTop;
                r.bottom = runBot;
                FillRect(dc, &r, V.guideSolid);
                runTop = -1;
            }
            continue;
        }
        yTop = topY + (row - first) * V.lineHeight;
        yBot = yTop + V.lineHeight;
        if (yTop >= rc.bottom) break;
        if (yBot > rc.bottom) yBot = rc.bottom;
        if (runTop < 0) {
            runTop = yTop;
            runBot = yBot;
        } else {
            runBot = yBot;
        }
    }

    /* Empty space below the last row: merge with a trailing bare run. */
    if (origTo >= last) {
        belowTop = topY + (last - first + 1) * V.lineHeight;
        if (belowTop < rc.bottom) {
            if (runTop >= 0 && runBot == belowTop) {
                runBot = rc.bottom;
            } else {
                if (runTop >= 0) {
                    if (!dc) {
                        dc = GetDC(V.hwnd);
                        if (!dc) return;
                        HideCaret(V.hwnd);
                    }
                    r.top = runTop;
                    r.bottom = runBot;
                    FillRect(dc, &r, V.guideSolid);
                }
                runTop = belowTop;
                runBot = rc.bottom;
            }
        }
    }

    if (runTop >= 0) {
        if (!dc) {
            dc = GetDC(V.hwnd);
            if (!dc) return;
            HideCaret(V.hwnd);
        }
        r.top = runTop;
        r.bottom = runBot;
        FillRect(dc, &r, V.guideSolid);
    }
    if (dc) {
        ShowCaret(V.hwnd);
        ReleaseDC(V.hwnd, dc);
    }
}

/*
 * The EDIT painted (WM_PAINT) the band top..bottom (client y): put the
 * stripe back on those rows at once, in the same message. A posted pass
 * left it wiped meanwhile: a flicker on the typed row, or gone while a
 * key was held (owner, 620LX, 0.4.0.54).
 */
static void StripeBand(int top, int bottom)
{
    int topY, first;

    if (V.lineHeight <= 0 || bottom <= top) return;
    first = FirstRow(&topY);
    if (top < topY) top = topY;
    StripeRows(first + (top - topY) / V.lineHeight,
               first + (bottom - 1 - topY) / V.lineHeight);
    V.guidePainted++;
}

/* The posted pass (RequestGuide): the rows asked for since. */
static void PaintGuide(void)
{
    int first, topY, from, to;
    DWORD t;

    if (V.guideX < 0 || !V.guideSolid || !V.hwnd || V.lineHeight <= 0) {
        V.guidePending = 0;
        return;
    }
    /* A big edit (select all, Backspace) invalidates rather than draws:
     * let that WM_PAINT happen first, or it wipes the stripe just drawn
     * (brief gaps, owner 620LX 0.4.0.46). Still "pending" meanwhile, so
     * its request only joins this pass (as all rows). */
    UpdateWindow(V.hwnd);
    V.guidePending = 0;
    t = GetTickCount();
    first = FirstRow(&topY);
    from = first;
    to = GUIDE_ROW_MAX;
    if (!V.guideAll && first == V.guideFirst) {   /* scrolled since: all */
        if (V.guideFrom > from) from = V.guideFrom;
        to = V.guideTo;
    }
    StripeRows(from, to);
    V.tGuide = GetTickCount() - t;
}

/*
 * The pass is due: paint, unless key messages are still queued (a held
 * Backspace or letter repeats faster than the 620LX handles keys). Then
 * look again on a timer, which comes after input: painting per key
 * forced a repaint per key (UpdateWindow), where the EDIT alone paints
 * once the keys run out (owner, 0.4.0.51: Backspace slow with the
 * indicator on). Still pending meanwhile, so later requests join it.
 * GUIDE_WAIT_MAX bounds the wait in case the filter misreports.
 */
static void GuideDue(void)
{
    MSG m;

    if (V.guideWaits < GUIDE_WAIT_MAX &&
        PeekMessageW(&m, NULL, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE) &&
        SetTimer(V.hwnd, VIEW_GUIDE_TIMER, GUIDE_WAIT_MS, NULL)) {
        V.guideWaits++;
        return;
    }
    V.guideWaits = 0;
    PaintGuide();
}

/*
 * Ask for the stripe on control rows from..to (inclusive; from < 0: all
 * visible rows). Requests gather until the posted VIEW_GUIDE_MSG comes,
 * after the keystroke's other messages (WM_CHAR is queued before it), so
 * a key costs one pass, not one per message (620LX, 0.4.0.45: typing
 * noticeably slower with the indicator on).
 */
static void RequestGuide(int from, int to)
{
    int first;

    if (V.guideX < 0 || !V.guideSolid || !V.hwnd) return;
    first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
    if (!V.guidePending) {
        V.guideAll = 0;
        V.guideFrom = GUIDE_ROW_MAX;
        V.guideTo = -1;
        V.guideFirst = first;
    } else if (first != V.guideFirst) {
        V.guideAll = 1;
    }
    if (from < 0) {
        V.guideAll = 1;
    } else {
        if (from < V.guideFrom) V.guideFrom = from;
        if (to > V.guideTo) V.guideTo = to;
    }
    if (V.guidePending) return;
    if (PostMessageW(V.hwnd, VIEW_GUIDE_MSG, 0, 0)) V.guidePending = 1;
    else PaintGuide();   /* queue full: now */
}

/*
 * After an edit from the keyboard (typing, Delete, paste): the rows it
 * can have repainted run from the selection's old and new rows, less one
 * (word wrap can pull a word up), to one past them; to the bottom if the
 * row count changed or word wrap may have reflowed what follows.
 */
static void GuideAfterEdit(void)
{
    int s, e, a, b, c, lo, top, rowsNow;

    GetCtlSel(&s, &e);
    a = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)V.preCtlStart, 0);
    b = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)V.preCtlEnd, 0);
    c = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)e, 0);
    lo = a < b ? a : b;
    if (c < lo) lo = c;
    top = a > b ? a : b;
    if (c > top) top = c;
    rowsNow = (int)Ctl(EM_GETLINECOUNT, 0, 0);
    /* Paint the affected rows synchronously in one coalesced pass: no
     * redundant posted RequestGuide on top (if the EDIT invalidated a wider
     * region instead of drawing directly, WM_PAINT -> StripeBand covers it).
     * With word wrap on and unchanged row count, words can reflow through
     * the rest of the edited paragraph, but never past its hard newline;
     * bound the pass to that paragraph's last row instead of the whole
     * viewport (~20 ms/char saved on normal 1-row lines, 620LX pwbench). */
    if (rowsNow != V.guideRows) {
        StripeRows(lo > 0 ? lo - 1 : 0, GUIDE_ROW_MAX);
    } else if (V.wrap) {
        int paraRow = GUIDE_ROW_MAX;
        if (V.doc) {
            int docPos = CtlToDoc(e);
            int paraEnd = Doc_LineEnd(V.doc, Doc_LineFromPos(V.doc, docPos));
            if (paraEnd > V.sl.end) paraEnd = V.sl.end;
            paraRow = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(paraEnd), 0);
            if (paraRow < top) paraRow = top;
        }
        StripeRows(lo > 0 ? lo - 1 : 0, paraRow);
    } else {
        StripeRows(lo > 0 ? lo - 1 : 0, top);
    }
}

/*
 * Auto-wrap while typing (Options > Editor; owner, 2026-12-08: their Vim
 * habit of textwidth): a non-blank typed past the reflow width moves its
 * word to a new line, breaking at the last blank before it
 * (Edit_AutoWrap). 0.3 broke at the caret, mid-word. The break is its own
 * undo step, so Undo right after it takes back only the break. From
 * 0.4.0.51 to .89 it came with the column indicator; it is its own option
 * again, as in 0.3, because a View command shouldn't change the text
 * (WIG 95 ch. 7, "The View Menu").
 */
static int AutoWrap(WPARAM ch)
{
    int s, e, ws, we, caret;

    if (!V.wrapCol || V.kind != HIST_TYPING || ch <= 32 || ch == 127) return 0;
    /* Only after the character really went in at the caret. */
    GetDocSel(&s, &e);
    if (s != e || s < 1 || PW_DOC_AT(V.doc, s - 1) != (wchar_t)ch) return 0;
    if (!Edit_AutoWrap(V.doc, s, V.wrapCol, V.tabChars > 0 ? V.tabChars : 8, &ws, &we)) return 0;

    Hist_Seal(V.hist);
    Doc_ChangeReset(V.doc);
    if (Hist_Edit(V.hist, V.doc, ws, we, L"\n", 1, HIST_OTHER, s, s) != PW_OK) {
        Problem(VIEW_PROBLEM_NOMEM);
        return 0;
    }
    caret = s - (we - ws) + 1;
    SyncFromDoc(caret, caret);
    Hist_Seal(V.hist);   /* the next letter starts a new typing step */
    if (Hist_TakeDropped(V.hist)) Problem(VIEW_PROBLEM_HISTDROP);
    NotifyText();
    NotifyCaret();
    return 1;
}

/* Messages after which the control may have repainted rows directly (not
 * via WM_PAINT, which StripeBand already handles synchronously). */
static int MayPaintRows(UINT msg, WPARAM wp)
{
    switch (msg) {
    case WM_CHAR:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
    case WM_VSCROLL: case WM_HSCROLL: case WM_TIMER:
    case WM_SETFOCUS: case WM_KILLFOCUS:
    case WM_CUT: case WM_PASTE: case WM_CLEAR: case WM_UNDO:
    case EM_REPLACESEL: case EM_SETSEL: case WM_SETTEXT: case EM_LINESCROLL:
        return 1;
    case WM_KEYDOWN:
        /* Only delete or navigation/selection keys; plain letters paint on WM_CHAR. */
        return wp == VK_DELETE || (wp >= VK_PRIOR && wp <= VK_DOWN);
    case WM_MOUSEMOVE:   /* selecting by dragging */
        return (wp & MK_LBUTTON) != 0;
    }
    return 0;
}

/*
 * The column's x from the text itself: the width of guideCol characters
 * in the control's font. guideCol * tmAveCharWidth drifted from the text
 * (620LX, 0.4.0.51: auto-wrap broke a few characters past the stripe):
 * a fraction of a pixel per character adds up over 80.
 */
static void MeasureGuide(void)
{
    wchar_t run[GUIDE_COL_MAX];
    HDC dc;
    HGDIOBJ old = NULL;
    SIZE sz;
    int i, n = V.guideCol;

    V.guideW = 0;
    if (!V.hwnd || n <= 0) return;
    if (n > GUIDE_COL_MAX) n = GUIDE_COL_MAX;
    for (i = 0; i < n; i++) run[i] = L'x';
    dc = GetDC(V.hwnd);
    if (!dc) return;
    if (V.font) old = SelectObject(dc, V.font);
    if (GetTextExtentPoint32W(dc, run, n, &sz) && sz.cx > 0) {
        V.guideW = sz.cx;
        if (V.guideCol > n) V.guideW = (int)((long)sz.cx * V.guideCol / n);
    }
    if (old) SelectObject(dc, old);
    ReleaseDC(V.hwnd, dc);
}

/* Where the stripe belongs now (client x), or -1: off or out of view. */
static int GuideX(void)
{
    RECT rc;
    int x, first;
    LRESULT pos;

    if (!V.guideCol || !V.hwnd || V.aveW <= 0) return -1;
    x = EDIT_MARGIN + (V.guideW > 0 ? V.guideW : V.guideCol * V.aveW) - GUIDE_W / 2;
    if (!V.wrap) {
        /* Scrolled sideways: the first visible row's start says how far
         * (works with the horizontal scrollbar hidden, too). */
        first = (int)Ctl(EM_LINEINDEX, (WPARAM)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0), 0);
        pos = Ctl(EM_POSFROMCHAR, (WPARAM)first, 0);
        if (first >= 0 && pos != -1) x += (short)LOWORD(pos) - EDIT_MARGIN;
    }
    GetClientRect(V.hwnd, &rc);
    if (x + GUIDE_W <= 0 || x >= rc.right) return -1;
    return x;
}

/* Paints columns [left, right) of a GUIDE_PAT_H-high pattern with stripe:
 * every row, or every GUIDE_DOT_EVERY-th one when dotted. The one rule for
 * the indicator's and the gutter separator's dots. */
static void StripePattern(HDC mem, int left, int right, HBRUSH stripe, int dotted)
{
    RECT r;
    int y;

    r.left = left;
    r.right = right;
    for (y = 0; y < GUIDE_PAT_H; y += dotted ? GUIDE_DOT_EVERY : GUIDE_PAT_H) {
        r.top = y;
        r.bottom = dotted ? y + 1 : GUIDE_PAT_H;
        FillRect(mem, &r, stripe);
    }
}

/* A brush of fg dots on bg (8 x GUIDE_PAT_H: the same at any x), for a
 * vertical line drawn dotted. Its bitmap goes in *keep, to be deleted
 * after the brush (CE may not copy it). NULL if GDI can't. */
static HBRUSH DotBrush(HDC dc, COLORREF fg, COLORREF bg, HBITMAP *keep)
{
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, 8, GUIDE_PAT_H);
    HBRUSH back = CreateSolidBrush(bg), dots = CreateSolidBrush(fg), out = NULL;
    HGDIOBJ old;
    RECT r;

    *keep = NULL;
    if (mem && bmp && back && dots) {
        old = SelectObject(mem, bmp);
        r.left = 0;
        r.top = 0;
        r.right = 8;
        r.bottom = GUIDE_PAT_H;
        FillRect(mem, &r, back);
        StripePattern(mem, 0, 8, dots, 1);
        SelectObject(mem, old);
        out = CreatePatternBrush(bmp);
        if (out) {
            *keep = bmp;
            bmp = NULL;
        }
    }
    if (bmp) DeleteObject(bmp);
    if (back) DeleteObject(back);
    if (dots) DeleteObject(dots);
    if (mem) DeleteDC(mem);
    return out;
}

/* The stripe's brush (solid on colour, 8x8 DotBrush when dotted). The
 * screen-wide background pattern brush was dropped after 620LX pwbench
 * showed pattern FillRects are ~28x slower than solid ones (622 vs 22 ms);
 * WM_CTLCOLOREDIT now returns solid V.bgBrush and WM_ERASEBKGND/StripeRows
 * paint the 2 px stripe directly. */
static void MakeGuide(int x)
{
    HDC dc;
    HBITMAP dots = NULL;
    HBRUSH rows = NULL;

    V.guideX = x;
    if (V.dotted) {
        dc = GetDC(V.hwnd);
        if (dc) {
            rows = DotBrush(dc, V.guideColor, V.colBack, &dots);
            ReleaseDC(V.hwnd, dc);
        }
    }
    if (rows) {
        V.guideSolid = rows;
        V.guideDotBmp = dots;
    } else {
        V.guideSolid = CreateSolidBrush(V.guideColor);
    }
}

/* Rebuild if the stripe moved (or force: colours, column, new control). */
static void SyncGuide(int force)
{
    int x = GuideX();

    if (!force && x == V.guideX) return;
    if (!force && x < 0 && !V.guideSolid) {   /* nothing shown, nothing to show */
        V.guideX = -1;
        return;
    }
    DropGuide();
    if (x >= 0) MakeGuide(x);
    if (V.hwnd) InvalidateRect(V.hwnd, NULL, TRUE);
}

void View_SetColumnGuide(int col, COLORREF color)
{
    V.guideCol = col < 0 ? 0 : col;
    V.guideColor = color;
    MeasureGuide();
    SyncGuide(1);
}

void View_SetAutoWrap(int col)
{
    V.wrapCol = col < 0 ? 0 : col;
}

COLORREF View_RuleColor(void)
{
    return V.colNum;
}

void View_SetColors(COLORREF text, COLORREF back, int plain)
{
    COLORREF num = plain ? text : Blend(text, back);
    HDC dc = GetDC(NULL);
    HBRUSH bg;
    HBRUSH nb = NULL;
    HBITMAP nbmp = NULL;

    /* A blend is rarely in an 8-bit palette: use the nearest that is, so
     * the separator is a solid line; but not if that is the text or the
     * background colour itself (the numbers would vanish or shout). */
    if (dc && !plain) {
        COLORREF n = GetNearestColor(dc, num);
        if (n != CLR_INVALID && n != text && n != back) num = n;
    }
    bg = CreateSolidBrush(back);
    /* Grayscale: the separator dotted, as the indicator (0.4.0.117), else
     * solid; solid too if the dots can't be made. */
    if (dc && plain) nb = DotBrush(dc, num, back, &nbmp);
    if (!nb) nb = CreateSolidBrush(num);
    if (dc) ReleaseDC(NULL, dc);   /* on every path (0.4.0.111-116 kept it when plain) */

    if (!bg || !nb) {   /* out of GDI memory: keep the colours we have */
        if (bg) DeleteObject(bg);
        if (nb) DeleteObject(nb);
        if (nbmp) DeleteObject(nbmp);
        return;
    }
    if (V.bgBrush) DeleteObject(V.bgBrush);
    if (V.numBrush) DeleteObject(V.numBrush);
    if (V.numBmp) DeleteObject(V.numBmp);   /* after its brush */
    V.bgBrush = bg;
    V.numBrush = nb;
    V.numBmp = nbmp;
    V.colText = text;
    V.colBack = back;
    V.colNum = num;
    V.dotted = plain ? 1 : 0;
    if (V.guideCol) SyncGuide(1);   /* its background is the old one */
    if (V.hwnd) InvalidateRect(V.hwnd, NULL, TRUE);
    if (V.gutter) InvalidateRect(V.gutter, NULL, FALSE);
}

int View_OnCtlColor(UINT msg, WPARAM wp, LPARAM lp, LRESULT *result)
{
    if ((msg != WM_CTLCOLOREDIT && msg != WM_CTLCOLORSTATIC) ||
        !V.hwnd || (HWND)lp != V.hwnd || !V.bgBrush) {
        return 0;
    }
    SetTextColor((HDC)wp, V.colText);
    SetBkColor((HDC)wp, V.colBack);
    *result = (LRESULT)V.bgBrush;
    return 1;
}

void View_SetTabSpaces(int width)
{
    V.tabSpaces = (width < 0) ? 0 : (width > 8 ? 8 : width);
}

/* A new control (Remake), as for the font: a live EM_SETTABSTOPS neither
 * repaints nor rewraps for certain. */
int View_SetTabWidth(int chars)
{
    chars = chars < 1 ? 1 : (chars > 8 ? 8 : chars);
    if (chars == V.tabChars) return 1;
    V.tabChars = chars;
    if (!V.hwnd) return 1;   /* before View_Create: MakeEdit uses it */
    return Remake(V.wrap, V.sbOn);
}

void View_SetLineNumbers(int on)
{
    V.gutterOn = on ? 1 : 0;
    if (!V.gutter) return;
    ShowWindow(V.gutter, V.gutterOn ? SW_SHOW : SW_HIDE);
    if (!V.hwnd) return;
    if (V.gutterOn) V.gutterW = GutterWidthFor(Doc_LineCount(V.doc));
    Place();
    V.sbPos = -1;
    V.gCount = -1;
    SyncSides();
}

int View_OnScroll(WPARAM wp, LPARAM lp)
{
    SCROLLINFO si;
    int code = (int)LOWORD(wp), line, rows;

    if (!V.sb || (HWND)lp != V.sb || !V.hwnd) return 0;
    rows = VisibleRows();

    switch (code) {
    case SB_LINEUP:
    case SB_LINEDOWN:
    case SB_PAGEUP:
    case SB_PAGEDOWN: {
        int p0 = V.guidePainted;
        CheckScroll();   /* at a slice edge: load more first */
        if (code == SB_LINEUP) Ctl(EM_LINESCROLL, 0, (LPARAM)-1);
        else if (code == SB_LINEDOWN) Ctl(EM_LINESCROLL, 0, 1);
        else if (code == SB_PAGEUP) Ctl(EM_LINESCROLL, 0, (LPARAM)-(rows > 1 ? rows - 1 : 1));
        else Ctl(EM_LINESCROLL, 0, (LPARAM)(rows > 1 ? rows - 1 : 1));
        CheckScroll();
        /* If EM_LINESCROLL painted directly without WM_PAINT (and didn't
         * leave an update rect for StripeBand), stripe only the newly
         * exposed row(s) synchronously. */
        if (V.guideX >= 0 && V.guidePainted == p0 && !GetUpdateRect(V.hwnd, NULL, FALSE)) {
            int first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
            if (code == SB_LINEUP) StripeRows(first, first);
            else if (code == SB_LINEDOWN) StripeRows(first + rows - 1, GUIDE_ROW_MAX);
            else StripeRows(first, GUIDE_ROW_MAX);
        }
        break;
    }
    case SB_TOP:
        ScrollToLine(0, 1);
        break;
    case SB_BOTTOM:
        ScrollToLine(Doc_LineCount(V.doc) - 1, 1);
        break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION:
        line = (int)HIWORD(wp);   /* 16-bit; the 32-bit value below wins */
        si.cbSize = sizeof(si);
        si.fMask = SIF_TRACKPOS;
        if (GetScrollInfo(V.sb, SB_CTL, &si)) line = si.nTrackPos;
        if (code == SB_THUMBTRACK) {
            /*
             * Live within the loaded slice. Past it, load only once the
             * stylus RESTS (VIEW_TRACK_SETTLE_MS without movement) or on
             * release. Loading while it moves, even every 250 ms (0.4.0.9),
             * stalled the whole SH3 and the thumb lagged behind the stylus
             * (owner, 620LX). If CE's tracking loop doesn't deliver the
             * timer, this is simply load-on-release.
             */
            V.tracking = 1;
            if (ScrollToLine(line, 0)) {
                V.trackLine = -1;
                KillTimer(V.hwnd, VIEW_TRACK_TIMER);
            } else {
                V.trackLine = line;
                SetTimer(V.hwnd, VIEW_TRACK_TIMER, VIEW_TRACK_SETTLE_MS, NULL);
            }
            TrackMessage(line);
        } else {
            KillTimer(V.hwnd, VIEW_TRACK_TIMER);
            V.tracking = 0;
            V.trackLine = -1;
            ScrollToLine(line, 1);
        }
        break;
    case SB_ENDSCROLL:
        KillTimer(V.hwnd, VIEW_TRACK_TIMER);
        V.tracking = 0;
        if (V.trackLine >= 0) {
            line = V.trackLine;
            V.trackLine = -1;
            ScrollToLine(line, 1);
        }
        CheckScroll();
        break;
    default:
        return 1;
    }
    V.sbPos = -1;   /* re-send: the stylus may have left the thumb elsewhere */
    V.guideTyping++;   /* scroll/LoadSlice already handled the stripe */
    SyncSides();
    NotifyCaret();
    V.guideTyping--;
    return 1;
}

void View_SetTiming(int on)
{
    V.timing = on;
}

void View_Focus(void)
{
    if (V.hwnd) SetFocus(V.hwnd);
}

void View_Reload(int caret)
{
    if (!V.hwnd) return;
    V.twKey = 0;   /* another document: a Home or End before it doesn't count */
    Ctl(EM_SETREADONLY, FALSE, 0);
    LoadAround(caret, caret, caret, -1, 0, LEAD_CENTRE);
    V.guideTyping++;   /* LoadAround -> LoadSlice already painted the stripe */
    NotifyCaret();
    V.guideTyping--;
}

/*
 * Replace the control with one made for (wrap, sbOn): CE can't change
 * word wrap or a control's own scrollbar on a live control. The selection
 * and top line are kept; sized first, then filled (0.3 lesson). If the
 * new one can't be made, the old settings are made again. 1 if the new
 * settings took.
 */
static int Remake(int wrap, int sbOn)
{
    HWND old = V.hwnd;
    int s, e, first, top, caretRow, caretVis, oldWrap = V.wrap, oldSb = V.sbOn;

    GetDocSel(&s, &e);
    first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
    top = CtlToDoc((int)Ctl(EM_LINEINDEX, (WPARAM)first, 0));
    caretRow = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(e), 0);
    caretVis = (caretRow >= first && caretRow < first + VisibleRows());

    V.hwnd = NULL;
    DestroyWindow(old);
    V.wrap = wrap;
    V.sbOn = sbOn;
    if (!MakeEdit()) {
        V.wrap = oldWrap;
        V.sbOn = oldSb;
        if (!MakeEdit()) return 0;
    }
    if (V.gutterOn) V.gutterW = GutterWidthFor(Doc_LineCount(V.doc));
    Place();
    LoadAround(top, s, e, caretVis ? -2 : 0, 0, LEAD_TOP_DOWN);
    if (caretVis && (e < V.sl.start || e > V.sl.end)) {
        LoadAround(e, s, e, -1, 0, LEAD_CENTRE);
    }
    SetFocus(V.hwnd);
    return V.wrap == wrap && V.sbOn == sbOn;
}

int View_SetWrap(int wrap)
{
    wrap = wrap ? 1 : 0;
    if (!V.hwnd || wrap == V.wrap) return 1;
    return Remake(wrap, V.sbOn);
}

/*
 * A new font: a new control, made with it (Remake), so the text wraps,
 * the line height and the gutter's digit width all come from the font in
 * one go (0.3 sent WM_SETFONT and caught the gutter up on a timer). The
 * caller owns the font and may delete the old one after this returns.
 */
int View_SetFont(HFONT font)
{
    int ok;

    if (!font) return 0;
    V.font = font;
    if (!V.hwnd) return 1;
    ok = Remake(V.wrap, V.sbOn);
    if (V.gutterOn) V.gutterW = GutterWidthFor(Doc_LineCount(V.doc));
    Place();
    V.gCount = -1;
    V.sbPos = -1;
    if (V.gutter) InvalidateRect(V.gutter, NULL, TRUE);
    SyncSides();
    return ok;
}

int View_SetScrollbars(int on)
{
    int ok = 1;

    on = on ? 1 : 0;
    if (on == V.sbOn) return 1;
    if (!V.hwnd) {
        V.sbOn = on;
        return 1;
    }
    /* Wrap off: the control's horizontal bar goes or comes with it. */
    if (!V.wrap) ok = Remake(V.wrap, on);
    else V.sbOn = on;
    if (V.sb) ShowWindow(V.sb, V.sbOn ? SW_SHOW : SW_HIDE);
    Place();
    V.sbPos = -1;   /* the thumb shows the right place when it comes back */
    SyncSides();
    return ok;
}

void View_GetSel(int *start, int *end)
{
    int s = 0, e = 0;

    if (V.hwnd) GetDocSel(&s, &e);
    if (start) *start = s;
    if (end) *end = e;
}

void View_SetSel(int start, int end)
{
    if (!V.hwnd) return;
    if (start >= V.sl.start && end <= V.sl.end) {
        Ctl(EM_SETSEL, (WPARAM)DocToCtl(start), (LPARAM)DocToCtl(end));
        Ctl(EM_SCROLLCARET, 0, 0);
        SyncSides();
    } else {
        LoadAround(end, start, end, -1, 0, LEAD_CENTRE);
    }
    Hist_Seal(V.hist);
    NotifyCaret();
}

void View_OnEditChange(void)
{
    if (!V.hwnd || V.selfEdit) return;
    if (V.depth > 0) {
        V.pending = 1;   /* handled when the observed message returns */
        return;
    }
    /* A change outside any message we watch: sync without hints. */
    SyncFromControl(-1, HIST_OTHER, -1, -1);
    NotifyCaret();
}

/*
 * Select [start, end) and make sure it can be seen. If its row is already
 * on screen (above clearY, a screen y where a dialog starts; 0 = none)
 * nothing scrolls; otherwise it goes a third of the way down the clear
 * part. Near a slice edge a new slice is loaded around it.
 */
void View_Reveal(int start, int end, int clearY)
{
    int len, rows, avail, target, edge, line, first, row;
    POINT pt;

    if (!V.hwnd) return;
    len = Doc_Length(V.doc);
    start = Clamp(start, 0, len);
    end = Clamp(end, start, len);

    rows = VisibleRows();
    avail = rows;
    if (clearY > 0 && V.lineHeight > 0) {
        pt.x = 0;
        pt.y = 0;
        ClientToScreen(V.hwnd, &pt);
        avail = (clearY - pt.y) / V.lineHeight;
        if (avail < 1) avail = 1;
        if (avail > rows) avail = rows;
    }
    target = avail / 3;
    edge = Target() / VIEW_EDGE_DIV;

    if (start >= V.sl.start && end <= V.sl.end &&
        !(V.sl.start > 0 && start - V.sl.start < edge) &&
        !(V.sl.end < len && V.sl.end - end < edge)) {
        Ctl(EM_SETSEL, (WPARAM)DocToCtl(start), (LPARAM)DocToCtl(end));
        line = (int)Ctl(EM_LINEFROMCHAR, (WPARAM)DocToCtl(start), 0);
        first = (int)Ctl(EM_GETFIRSTVISIBLELINE, 0, 0);
        row = line - first;
        if (row < 0 || row >= avail) Ctl(EM_LINESCROLL, 0, (LPARAM)(row - target));
        SyncSides();
    } else {
        LoadAround(start, start, end, target, 0, LEAD_CENTRE);
    }
    Hist_Seal(V.hist);
    NotifyCaret();
}

void View_DocWillChange(void)
{
    if (!V.hwnd) return;
    Hist_Seal(V.hist);
    Doc_ChangeReset(V.doc);
}

void View_DocChanged(int selStart, int selEnd)
{
    if (!V.hwnd) return;
    SyncFromDoc(selStart, selEnd);
    Hist_Seal(V.hist);
    if (Hist_TakeDropped(V.hist)) Problem(VIEW_PROBLEM_HISTDROP);
    NotifyText();
    NotifyCaret();
}

/* Undo or redo one step and mirror it into the control. */
static int StepHistory(int redo)
{
    int s, e, st;

    if (!V.hwnd) return 0;
    Doc_ChangeReset(V.doc);
    st = redo ? Hist_Redo(V.hist, V.doc, &s, &e) : Hist_Undo(V.hist, V.doc, &s, &e);
    if (st == PW_ENOMEM) Problem(VIEW_PROBLEM_NOMEM);
    if (st != PW_OK) return 0;
    SyncFromDoc(s, e);
    NotifyText();
    NotifyCaret();
    return 1;
}

int View_Undo(void)
{
    return StepHistory(0);
}

int View_Redo(void)
{
    return StepHistory(1);
}

/* These go through ViewProc on purpose: the change is observed like a
 * keystroke. */
void View_Cut(void)
{
    if (V.hwnd) SendMessageW(V.hwnd, WM_CUT, 0, 0);
}

void View_Copy(void)
{
    if (V.hwnd) SendMessageW(V.hwnd, WM_COPY, 0, 0);
}

void View_Paste(void)
{
    if (V.hwnd) SendMessageW(V.hwnd, WM_PASTE, 0, 0);
}

void View_SelectAll(void)
{
    /* The control holds one slice, so for a large document this selects
     * the slice only (known limit until selection lives in the doc). */
    if (!V.hwnd) return;
    SetFocus(V.hwnd);
    Ctl(EM_SETSEL, 0, (LPARAM)-1);
    NotifyCaret();
}
