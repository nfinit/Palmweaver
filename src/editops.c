/*
 * editops.c - The text behind the editing commands. See editops.h.
 */
#include "pwport.h"
#include "pwutil.h"
#include "editops.h"

void Edit_LineRange(const PwDoc *d, int pos, int *start, int *end)
{
    int line = Doc_LineFromPos(d, pos);

    *start = Doc_LineStart(d, line);
    *end = (line + 1 < Doc_LineCount(d)) ? Doc_LineStart(d, line + 1) : Doc_Length(d);
}

int Edit_TabSpaces(const PwDoc *d, int pos, int tabSize)
{
    int p, col = 0;

    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;
    for (p = Doc_LineStart(d, Doc_LineFromPos(d, pos)); p < pos; p++) {
        if (PW_DOC_AT(d, p) == L'\t') col += tabSize - col % tabSize;
        else col++;
    }
    return tabSize - col % tabSize;
}

int Edit_Column(const PwDoc *d, int pos, int tabSize, int limit)
{
    int p, ls, col = 0;

    if (pos < 0) pos = 0;
    if (pos > Doc_Length(d)) pos = Doc_Length(d);
    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;
    ls = Doc_LineStart(d, Doc_LineFromPos(d, pos));
    if (pos - ls > limit) return pos - ls;   /* too far to read: characters */
    for (p = ls; p < pos; p++) {
        if (PW_DOC_AT(d, p) == L'\t') col += tabSize - col % tabSize;
        else col++;
    }
    return col;
}

static int IsBlankChar(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

/* ---- Paragraph classification shared by AutoWrap and Reflow --------- */

typedef struct LineSrc {
    const PwDoc *doc;
    const wchar_t *buf;
    int start;
    int len;
} LineSrc;

typedef struct LineMeta {
    int quoteLen;    /* [0, quoteLen): comment/quote prefix, ending on non-blank */
    int indentLen;   /* [quoteLen, bodyStart): blanks after quote prefix */
    int bodyStart;   /* quoteLen + indentLen */
    int bulletLen;   /* [bodyStart, bodyStart + bulletLen): list marker + blanks */
    int isBlank;     /* 1 if only blanks follow quoteLen */
    int isStand;     /* 1 if standalone line (rule or bare list marker) */
} LineMeta;

static wchar_t LineAt(const LineSrc *s, int i)
{
    return s->doc ? PW_DOC_AT(s->doc, s->start + i) : s->buf[s->start + i];
}

static void DocLineSrc(const PwDoc *d, int line, LineSrc *s)
{
    s->doc = d;
    s->buf = NULL;
    s->start = Doc_LineStart(d, line);
    s->len = Doc_LineEnd(d, line) - s->start;
}

static void BufLineSrc(const wchar_t *text, int start, int end, LineSrc *s)
{
    s->doc = NULL;
    s->buf = text;
    s->start = start;
    s->len = end - start;
}

/* Would placing this non-blank word at the start of a line make ParseLine
 * read it as a comment/quote prefix, horizontal rule, or list marker? */
static int WordIsLineStartHazard(const LineSrc *s, int off, int len)
{
    wchar_t c;
    int i, allSame;

    if (len <= 0) return 0;
    c = LineAt(s, off);
    if (c == L'/' && len >= 2 && LineAt(s, off + 1) == L'/') return 1;
    if (c == L'#' || c == L';' || c == L'>' || c == L'%') {
        allSame = 1;
        for (i = 1; i < len; i++) {
            if (LineAt(s, off + i) != c) {
                allSame = 0;
                break;
            }
        }
        if (allSame) return 1;
    }
    if ((c == L'-' || c == L'=' || c == L'_' || c == L'*') && len >= 3) {
        allSame = 1;
        for (i = 1; i < len; i++) {
            if (LineAt(s, off + i) != c) {
                allSame = 0;
                break;
            }
        }
        if (allSame) return 1;
    }
    if (len == 1 && (c == L'-' || c == L'*' || c == L'+')) return 1;
    if (len >= 2 && len <= 4 && c >= L'0' && c <= L'9') {
        wchar_t last = LineAt(s, off + len - 1);
        if (last == L'.' || last == L')') {
            for (i = 1; i < len - 1; i++) {
                wchar_t d = LineAt(s, off + i);
                if (d < L'0' || d > L'9') return 0;
            }
            return 1;
        }
    }
    return 0;
}

int Edit_AutoWrap(const PwDoc *d, int caret, int width, int tabSize, int *start, int *end)
{
    int p, ls, le, col = 0, seenText = 0, runStart = -1, runCol = 0;
    int best = -1, bestEnd = -1, prevBest = -1, prevBestEnd = -1;
    int first = -1, firstEnd = -1;
    wchar_t c;

    if (width < 1 || caret < 1 || caret > Doc_Length(d)) return 0;
    c = PW_DOC_AT(d, caret - 1);
    if (IsBlankChar(c) || c == L'\n') return 0;
    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;

    ls = Doc_LineStart(d, Doc_LineFromPos(d, caret));
    for (p = ls; p < caret; p++) {
        c = PW_DOC_AT(d, p);
        if (IsBlankChar(c)) {
            if (seenText && runStart < 0) {   /* a run starts (not indentation) */
                runStart = p;
                runCol = col;
            }
            col += (c == L'\t') ? tabSize - col % tabSize : 1;
        } else {
            if (runStart >= 0) {   /* the run [runStart, p) ends */
                if (runCol <= width) {
                    prevBest = best;
                    prevBestEnd = bestEnd;
                    best = runStart;
                    bestEnd = p;
                } else if (first < 0) {
                    first = runStart;
                    firstEnd = p;
                }
                runStart = -1;
            }
            seenText = 1;
            col++;
        }
    }
    if (col <= width) return 0;
    if (best >= 0 && prevBest >= 0) {
        /* Avoid breaking right before a word that would parse as a marker or
         * prefix at line start, if pulling the prior word down fits width. */
        LineSrc docSrc;
        int wEnd, pwEnd, newCol = 0;

        docSrc.doc = d;
        docSrc.buf = NULL;
        docSrc.start = 0;
        docSrc.len = Doc_Length(d);

        le = Doc_LineEnd(d, Doc_LineFromPos(d, caret));
        for (wEnd = bestEnd; wEnd < le && !IsBlankChar(PW_DOC_AT(d, wEnd)); wEnd++) {}
        if (WordIsLineStartHazard(&docSrc, bestEnd, wEnd - bestEnd)) {
            for (pwEnd = prevBestEnd; pwEnd < le && !IsBlankChar(PW_DOC_AT(d, pwEnd)); pwEnd++) {}
            if (!WordIsLineStartHazard(&docSrc, prevBestEnd, pwEnd - prevBestEnd)) {
                for (p = prevBestEnd; p < caret; p++) {
                    c = PW_DOC_AT(d, p);
                    newCol += (c == L'\t') ? tabSize - newCol % tabSize : 1;
                }
                if (newCol <= width) {
                    best = prevBest;
                    bestEnd = prevBestEnd;
                }
            }
        }
    }
    if (best < 0) {
        best = first;
        bestEnd = firstEnd;
    }
    if (best < 0) return 0;
    *start = best;
    *end = bestEnd;
    return 1;
}

int Edit_IsBlank(const PwDoc *d)
{
    int i, n = Doc_Length(d);
    wchar_t c;

    for (i = 0; i < n; i++) {
        c = PW_DOC_AT(d, i);
        if (c != L' ' && c != L'\t' && c != L'\n' && c != L'\r') return 0;
    }
    return 1;
}

int Edit_Rule(const PwDoc *d, int pos, int width, wchar_t *out, int cap)
{
    int n = 0, i, atStart;

    if (width < 1) return -1;
    atStart = (Doc_LineStart(d, Doc_LineFromPos(d, pos)) == pos);
    if ((atStart ? 0 : 1) + width + 1 + 1 > cap) return -1;
    if (!atStart) out[n++] = L'\n';
    for (i = 0; i < width; i++) out[n++] = L'-';
    out[n++] = L'\n';
    out[n] = 0;
    return n;
}

/* value as exactly `digits` digits (clamped to fit), at out[*n]. */
static void PutNum(wchar_t *out, int *n, int value, int digits)
{
    int i, max = 1;

    for (i = 0; i < digits; i++) max *= 10;
    if (value < 0) value = 0;
    if (value >= max) value = max - 1;
    for (i = digits - 1; i >= 0; i--) {
        out[*n + i] = (wchar_t)(L'0' + value % 10);
        value /= 10;
    }
    *n += digits;
}

int Edit_DateTime(int which, int year, int month, int day, int hour, int minute,
                  wchar_t *out, int cap)
{
    int n = 0, need;

    if (which == PW_DATE) need = 10;
    else if (which == PW_TIME) need = 5;
    else if (which == PW_DATETIME) need = 16;
    else return -1;
    if (cap < need + 1) return -1;
    if (which != PW_TIME) {
        PutNum(out, &n, year, 4);
        out[n++] = L'-';
        PutNum(out, &n, month, 2);
        out[n++] = L'-';
        PutNum(out, &n, day, 2);
        if (which == PW_DATETIME) out[n++] = L' ';
    }
    if (which != PW_DATE) {
        PutNum(out, &n, hour, 2);
        out[n++] = L':';
        PutNum(out, &n, minute, 2);
    }
    out[n] = 0;
    return n;
}

static int IsBlank(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

/* ---- Paragraph boundary classification for Reflow ------------------- */

static int SameLineSpan(const LineSrc *a, int aOff, int aLen,
                        const LineSrc *b, int bOff, int bLen)
{
    int i;

    if (aLen != bLen) return 0;
    for (i = 0; i < aLen; i++) {
        if (LineAt(a, aOff + i) != LineAt(b, bOff + i)) return 0;
    }
    return 1;
}

static void ParseLine(const LineSrc *s, LineMeta *m)
{
    int p = 0, q = 0;

    m->quoteLen = 0;
    m->indentLen = 0;
    m->bodyStart = 0;
    m->bulletLen = 0;
    m->isBlank = 0;
    m->isStand = 0;

    /* Leading repeated comment/quote tokens: //, #, ;, >, %.
     * #, ;, >, % require a blank or EOL afterwards so C directives such as
     * #include / #define are not mistaken for comments. */
    while (p < s->len) {
        int k = p, run;
        wchar_t c;

        while (k < s->len && IsBlank(LineAt(s, k))) k++;
        if (k >= s->len) break;
        c = LineAt(s, k);
        if (c == L'/' && k + 1 < s->len && LineAt(s, k + 1) == L'/') {
            run = k + 2;
            while (run < s->len && LineAt(s, run) == L'/') run++;
            q = run;
            p = run;
        } else if (c == L'#' || c == L';' || c == L'>' || c == L'%') {
            run = k + 1;
            while (run < s->len && LineAt(s, run) == c) run++;
            if (run < s->len && !IsBlank(LineAt(s, run))) break;
            q = run;
            p = run;
        } else {
            break;
        }
    }
    m->quoteLen = q;

    p = q;
    while (p < s->len && IsBlank(LineAt(s, p))) p++;
    m->indentLen = p - q;
    m->bodyStart = p;
    if (p >= s->len) {
        m->isBlank = 1;
        return;
    }

    /* Horizontal rule: trimmed body is 3+ repeats of '-', '=', '_', '*'. */
    {
        int e = s->len, k, all = 1;
        wchar_t rc = LineAt(s, p);

        while (e > p && IsBlank(LineAt(s, e - 1))) e--;
        if ((rc == L'-' || rc == L'=' || rc == L'_' || rc == L'*') && e - p >= 3) {
            for (k = p + 1; k < e; k++) {
                if (LineAt(s, k) != rc) {
                    all = 0;
                    break;
                }
            }
            if (all) {
                m->isStand = 1;
                return;
            }
        }
    }

    /* Explicit list marker: - / * / + or 1. / 1).
     * With following body text it starts a list item; bare on a line it is
     * kept standalone (divider or empty bullet stub) rather than merged. */
    {
        wchar_t c = LineAt(s, p);
        int k;

        if ((c == L'-' || c == L'*' || c == L'+') &&
            (p + 1 >= s->len || IsBlank(LineAt(s, p + 1)))) {
            k = p + 1;
            while (k < s->len && IsBlank(LineAt(s, k))) k++;
            if (k < s->len) m->bulletLen = k - p;
            else m->isStand = 1;
        } else if (c >= L'0' && c <= L'9') {
            /* 1-3 digits so 4-digit years like "1995." are not list items. */
            k = p + 1;
            while (k < s->len && k - p < 3 &&
                   LineAt(s, k) >= L'0' && LineAt(s, k) <= L'9') k++;
            if (k < s->len && (LineAt(s, k) == L'.' || LineAt(s, k) == L')') &&
                (k + 1 >= s->len || IsBlank(LineAt(s, k + 1)))) {
                int t = k + 1;
                while (t < s->len && IsBlank(LineAt(s, t))) t++;
                if (t < s->len) m->bulletLen = t - p;
                else m->isStand = 1;
            }
        }
    }
}

/* Canonical hanging indent width for a bullet line: marker + 1 space. */
static int BulletHangSpaces(const LineSrc *s, const LineMeta *m)
{
    int markLen = m->bulletLen;

    while (markLen > 0 && IsBlank(LineAt(s, m->bodyStart + markLen - 1))) {
        markLen--;
    }
    return markLen + 1;
}

/* Can line `cur` continue the paragraph starting at `p0`?
 * Depends only on (p0, cur) so collapsing a multi-line paragraph onto one
 * line cannot change whether the next line belongs to it. */
static int CanContinuePara(const LineSrc *p0Src, const LineMeta *p0,
                           const LineSrc *curSrc, const LineMeta *cur)
{
    if (p0->isBlank || p0->isStand || cur->isBlank || cur->isStand) return 0;
    if (cur->bulletLen > 0) return 0;
    if (!SameLineSpan(p0Src, 0, p0->quoteLen, curSrc, 0, cur->quoteLen)) return 0;

    /* Exact same indentation after the quote prefix. */
    if (SameLineSpan(p0Src, p0->quoteLen, p0->indentLen,
                     curSrc, cur->quoteLen, cur->indentLen)) return 1;

    /* First-line-indented prose or indented line broken at column 0 by AutoWrap. */
    if (p0->indentLen > 0 && cur->indentLen == 0) return 1;

    /* Hanging indent under a bullet: p0's indent plus (marker + 1) spaces. */
    if (p0->bulletLen > 0) {
        int hang = BulletHangSpaces(p0Src, p0);
        int i;

        if (cur->indentLen == p0->indentLen + hang &&
            SameLineSpan(p0Src, p0->quoteLen, p0->indentLen,
                         curSrc, cur->quoteLen, p0->indentLen)) {
            for (i = 0; i < hang; i++) {
                if (LineAt(curSrc, cur->quoteLen + p0->indentLen + i) != L' ') return 0;
            }
            return 1;
        }
    }
    return 0;
}

int Edit_ReflowRange(const PwDoc *d, int selStart, int selEnd, int *start, int *end)
{
    int first, last, lines = Doc_LineCount(d), t, curLine;
    int blkStart, blkEnd, pStart, pEnd, i;
    LineSrc curSrc, s0, sCur;
    LineMeta curMeta, m0, mCur;

    if (selEnd < selStart) {
        t = selStart;
        selStart = selEnd;
        selEnd = t;
    }
    if (selEnd > selStart) {
        first = Doc_LineFromPos(d, selStart);
        last = Doc_LineFromPos(d, selEnd);
        *start = Doc_LineStart(d, first);
        if (Doc_LineStart(d, last) == selEnd && last > first) {
            *end = selEnd;   /* ends at a line start: that line stays out */
        } else {
            *end = Doc_LineEnd(d, last);
        }
        return *end > *start;
    }

    curLine = Doc_LineFromPos(d, selStart);
    DocLineSrc(d, curLine, &curSrc);
    ParseLine(&curSrc, &curMeta);
    if (curMeta.isBlank || curMeta.isStand) return 0;

    /* Find the enclosing non-blank, non-standalone block with the same quote
     * prefix, then walk it top-to-bottom with CanContinuePara so range
     * detection matches Edit_Reflow's paragraph boundaries identically. */
    blkStart = curLine;
    while (blkStart > 0) {
        DocLineSrc(d, blkStart - 1, &sCur);
        ParseLine(&sCur, &mCur);
        if (mCur.isBlank || mCur.isStand ||
            !SameLineSpan(&curSrc, 0, curMeta.quoteLen, &sCur, 0, mCur.quoteLen)) break;
        blkStart--;
    }
    blkEnd = curLine;
    while (blkEnd + 1 < lines) {
        DocLineSrc(d, blkEnd + 1, &sCur);
        ParseLine(&sCur, &mCur);
        if (mCur.isBlank || mCur.isStand ||
            !SameLineSpan(&curSrc, 0, curMeta.quoteLen, &sCur, 0, mCur.quoteLen)) break;
        blkEnd++;
    }

    pStart = blkStart;
    pEnd = blkEnd;
    DocLineSrc(d, blkStart, &s0);
    ParseLine(&s0, &m0);

    for (i = blkStart + 1; i <= blkEnd; i++) {
        DocLineSrc(d, i, &sCur);
        ParseLine(&sCur, &mCur);
        if (!CanContinuePara(&s0, &m0, &sCur, &mCur)) {
            if (curLine < i) {
                pEnd = i - 1;
                break;
            }
            pStart = i;
            s0 = sCur;
            m0 = mCur;
        }
    }

    *start = Doc_LineStart(d, pStart);
    *end = Doc_LineEnd(d, pEnd);
    return 1;
}

static int SpanCols(const wchar_t *s, int len, int startCol, int tabSize)
{
    int i, col = startCol;

    for (i = 0; i < len; i++) {
        if (s[i] == L'\t') col += tabSize - (col % tabSize);
        else col++;
    }
    return col;
}

static int EmitChar(wchar_t *out, int cap, int *o, wchar_t c)
{
    if (out) {
        if (*o >= cap - 1) return 0;
        out[*o] = c;
    }
    (*o)++;
    return 1;
}

static int EmitSpan(wchar_t *out, int cap, int *o, const wchar_t *src, int len)
{
    if (len <= 0) return 1;
    if (out) {
        if (*o + len > cap - 1) return 0;
        Pw_CopyW(out + *o, src, len);
    }
    *o += len;
    return 1;
}

/* Emit one reflowed paragraph spanning lines in text[paraStart..paraEnd)
 * (where line 1 is p0 and continuation indent comes from contIndent). */
static int EmitParagraph(const wchar_t *text, int paraStart, int paraEnd,
                         const LineSrc *p0Src, const LineMeta *p0,
                         const wchar_t *contIndent, int contIndentLen,
                         int width, int tabSize,
                         wchar_t *out, int cap, int *o, int *outLines)
{
    int i = paraStart, col = 0, wordsOnLine = 0, firstOutLine = 1;
    int prevWordO = 0, prevWs = 0, prevWlen = 0, prevHazard = 0;
    int lineEnd, k, ws, wlen, markLen, contCol;

    contCol = SpanCols(text + p0Src->start, p0->quoteLen, 0, tabSize);
    contCol = SpanCols(contIndent, contIndentLen, contCol, tabSize);

    while (i <= paraEnd) {
        LineSrc ls;
        LineMeta lm;

        for (lineEnd = i; lineEnd < paraEnd && text[lineEnd] != L'\n'; lineEnd++) {}
        BufLineSrc(text, i, lineEnd, &ls);
        ParseLine(&ls, &lm);

        k = i + lm.bodyStart;
        if (i == paraStart && lm.bulletLen > 0) k += lm.bulletLen;

        while (k < lineEnd) {
            int haz;

            while (k < lineEnd && IsBlank(text[k])) k++;
            if (k >= lineEnd) break;
            for (ws = k; k < lineEnd && !IsBlank(text[k]); k++) {}
            wlen = k - ws;
            haz = WordIsLineStartHazard(&ls, ws - i, wlen) ||
                  (p0->quoteLen > 0 && contIndentLen == 0 && text[ws] == L'/');

            if (firstOutLine) {
                if ((*outLines)++ > 0 && !EmitChar(out, cap, o, L'\n')) return 0;
                if (!EmitSpan(out, cap, o, text + p0Src->start, p0->quoteLen + p0->indentLen)) return 0;
                col = SpanCols(text + p0Src->start, p0->quoteLen + p0->indentLen, 0, tabSize);
                if (p0->bulletLen > 0) {
                    /* Normalize bullet trailing whitespace to one single space. */
                    markLen = p0->bulletLen;
                    while (markLen > 0 && IsBlank(text[p0Src->start + p0->bodyStart + markLen - 1])) {
                        markLen--;
                    }
                    if (!EmitSpan(out, cap, o, text + p0Src->start + p0->bodyStart, markLen)) return 0;
                    if (!EmitChar(out, cap, o, L' ')) return 0;
                    col += markLen + 1;
                }
                firstOutLine = 0;
                wordsOnLine = 0;
            } else if (wordsOnLine > 0 && col + 1 + wlen <= width) {
                prevWordO = *o;
                if (!EmitChar(out, cap, o, L' ')) return 0;
                col++;
            } else if (wordsOnLine > 0) {
                /* Avoid starting a continuation line with a marker/prefix word
                 * by pulling the preceding safe word down when both fit. */
                int pullPrev = (haz && wordsOnLine >= 2 && !prevHazard &&
                                contCol + prevWlen + 1 + wlen <= width);
                if (pullPrev) *o = prevWordO;
                if ((*outLines)++ > 0 && !EmitChar(out, cap, o, L'\n')) return 0;
                if (!EmitSpan(out, cap, o, text + p0Src->start, p0->quoteLen)) return 0;
                if (!EmitSpan(out, cap, o, contIndent, contIndentLen)) return 0;
                col = contCol;
                wordsOnLine = 0;
                if (pullPrev) {
                    if (!EmitSpan(out, cap, o, text + prevWs, prevWlen)) return 0;
                    col += prevWlen;
                    wordsOnLine = 1;
                    prevWordO = *o;
                    if (!EmitChar(out, cap, o, L' ')) return 0;
                    col++;
                }
            }

            if (!EmitSpan(out, cap, o, text + ws, wlen)) return 0;
            col += wlen;
            wordsOnLine++;
            prevWs = ws;
            prevWlen = wlen;
            prevHazard = haz;
        }

        if (lineEnd >= paraEnd) break;
        i = lineEnd + 1;
    }
    return 1;
}

int Edit_Reflow(const wchar_t *text, int n, int width, int tabSize, wchar_t *out, int cap)
{
    int i = 0, o = 0, outLines = 0, trailing, body;

    if (width < 20) width = 20;
    if (width > 200) width = 200;
    if (tabSize < 1) tabSize = 1;
    if (tabSize > 8) tabSize = 8;
    if (n < 0 || (n > 0 && !text) || (out && cap < 1)) return -1;
    if (n == 0) {
        if (out) out[0] = 0;
        return 0;
    }
    trailing = (text[n - 1] == L'\n');
    body = trailing ? n - 1 : n;

    while (i <= body) {
        int lineEnd, nextStart, paraEnd, gotCont = 0;
        LineSrc s0, sCur;
        LineMeta m0, mCur;
        const wchar_t *contIndent;
        int contIndentLen;

        for (lineEnd = i; lineEnd < body && text[lineEnd] != L'\n'; lineEnd++) {}
        BufLineSrc(text, i, lineEnd, &s0);
        ParseLine(&s0, &m0);

        if (m0.isBlank) {
            if (outLines++ > 0 && !EmitChar(out, cap, &o, L'\n')) return -1;
            /* Preserve comment/quote prefix on prefix-only separator lines. */
            if (m0.quoteLen > 0 && !EmitSpan(out, cap, &o, text + i, m0.quoteLen)) return -1;
            if (lineEnd >= body) break;
            i = lineEnd + 1;
            continue;
        }
        if (m0.isStand) {
            int trimEnd = lineEnd;
            while (trimEnd > i && IsBlank(text[trimEnd - 1])) trimEnd--;
            if (outLines++ > 0 && !EmitChar(out, cap, &o, L'\n')) return -1;
            if (!EmitSpan(out, cap, &o, text + i, trimEnd - i)) return -1;
            if (lineEnd >= body) break;
            i = lineEnd + 1;
            continue;
        }

        /* Gather all lines belonging to this paragraph. */
        paraEnd = lineEnd;
        contIndent = text + i + m0.quoteLen;
        contIndentLen = m0.indentLen;

        nextStart = lineEnd + 1;
        while (lineEnd < body) {
            int nextEnd;
            for (nextEnd = nextStart; nextEnd < body && text[nextEnd] != L'\n'; nextEnd++) {}
            BufLineSrc(text, nextStart, nextEnd, &sCur);
            ParseLine(&sCur, &mCur);
            if (!CanContinuePara(&s0, &m0, &sCur, &mCur)) break;
            if (!gotCont) {
                contIndent = text + nextStart + mCur.quoteLen;
                contIndentLen = mCur.indentLen;
                gotCont = 1;
            }
            paraEnd = nextEnd;
            lineEnd = nextEnd;
            nextStart = nextEnd + 1;
        }

        if (!EmitParagraph(text, i, paraEnd, &s0, &m0, contIndent, contIndentLen,
                           width, tabSize, out, cap, &o, &outLines)) return -1;
        if (paraEnd >= body) break;
        i = paraEnd + 1;
    }

    if (trailing && !EmitChar(out, cap, &o, L'\n')) return -1;
    if (out) out[o] = 0;
    return o;
}
