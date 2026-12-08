/*
 * history.c - Undo/redo for a PwDoc. See history.h for the contract.
 */
#include "history.h"

#define HIST_MERGE_MAX_REMOVED 8   /* backspace/delete merge: chars per edit */

/* ---- helpers --------------------------------------------------------- */

static long EntryBytes(const PwHistEntry *x)
{
    return (long)sizeof(PwHistEntry) + (long)x->cap * (long)sizeof(wchar_t) +
           (long)x->atCount * (long)sizeof(int);
}

/* Ranges an entry covers (1 for a plain replace). */
static int Ranges(const PwHistEntry *x)
{
    return x->atCount > 0 ? x->atCount : 1;
}

/* Chars of removed text stored in buf: per range, or once if all same. */
static int StoredRemoved(const PwHistEntry *x)
{
    return (x->atCount > 0 && !x->same) ? x->atCount * x->removedLen : x->removedLen;
}

static const wchar_t *RemovedText(const PwHistEntry *x, int i)
{
    return x->buf + ((x->atCount > 0 && !x->same) ? i * x->removedLen : 0);
}

static const wchar_t *InsertedText(const PwHistEntry *x)
{
    return x->buf + StoredRemoved(x);
}

/* Where range i starts now that ranges before it have been replaced. */
static int RangeStart(const PwHistEntry *x, int i)
{
    if (x->atCount == 0) return x->pos;
    return x->at[i] + i * (x->insertedLen - x->removedLen);
}

static int IsBlank(wchar_t c)
{
    return c == L' ' || c == L'\t';
}

static int StartsStep(const PwHistory *h, int i)
{
    if (i == 0 || h->e[i].group == 0) return 1;
    return h->e[i - 1].group != h->e[i].group;
}

static void FreeEntry(PwHistEntry *x)
{
    Pw_Free(x->buf);
    x->buf = NULL;
    x->cap = 0;
    Pw_Free(x->at);
    x->at = NULL;
    x->atCount = 0;
}

static int CountNewlines(const wchar_t *t, int n)
{
    return Pw_CountChar(t, n, L'\n');
}

static void DiscardRedo(PwHistory *h)
{
    int i;

    for (i = h->count - 1; i >= h->undoCount; i--) {
        if (StartsStep(h, i)) h->steps--;
        h->bytes -= EntryBytes(&h->e[i]);
        FreeEntry(&h->e[i]);
    }
    h->count = h->undoCount;
    if (h->savedAt > h->undoCount) h->savedAt = -1;
    if (h->cleanAt > h->undoCount) h->cleanAt = -1;
}

/* Drop the oldest step. Returns 0 if nothing can be evicted (empty, or
 * the oldest step is the group currently being recorded). */
static int EvictOldestStep(PwHistory *h)
{
    int k = 1;
    int i;

    if (h->undoCount == 0) return 0;
    if (h->e[0].group != 0) {
        if (h->groupDepth > 0 && h->e[0].group == h->groupId) return 0;
        while (k < h->undoCount && h->e[k].group == h->e[0].group) k++;
    }
    for (i = 0; i < k; i++) {
        h->bytes -= EntryBytes(&h->e[i]);
        FreeEntry(&h->e[i]);
    }
    for (i = k; i < h->count; i++) h->e[i - k] = h->e[i];
    h->count -= k;
    h->undoCount -= k;
    h->steps--;
    if (h->savedAt >= 0) {
        h->savedAt -= k;
        if (h->savedAt < 0) h->savedAt = -1;
    }
    if (h->cleanAt >= 0) {
        h->cleanAt -= k;
        if (h->cleanAt < 0) h->cleanAt = -1;
    }
    return 1;
}

static void FreeAll(PwHistory *h)
{
    int i;
    for (i = 0; i < h->count; i++) FreeEntry(&h->e[i]);
    h->count = 0;
    h->undoCount = 0;
    h->steps = 0;
    h->bytes = 0;
}

/* The edit was applied but cannot be recorded: forget everything. */
static void DropAll(PwHistory *h)
{
    FreeAll(h);
    h->savedAt = -1;
    h->cleanAt = -1;
    h->dropped = 1;
    if (h->groupDepth > 0) h->groupPoisoned = 1;
}

static int EnsureSlot(PwHistory *h)
{
    int newCap, i;
    PwHistEntry *ne;

    if (h->count < h->cap) return PW_OK;
    newCap = h->cap ? h->cap * 2 : 16;
    if (newCap > 0x100000) return PW_ENOMEM;
    ne = (PwHistEntry *)Pw_AllocBytes(newCap * (int)sizeof(PwHistEntry));
    if (!ne) return PW_ENOMEM;
    for (i = 0; i < h->count; i++) ne[i] = h->e[i];
    Pw_Free(h->e);
    h->e = ne;
    h->cap = newCap;
    return PW_OK;
}

/* Grow x->buf to hold at least `need` chars, keeping its content. */
static int GrowEntry(PwHistory *h, PwHistEntry *x, int need)
{
    int newCap;
    wchar_t *nb;

    if (need <= x->cap) return PW_OK;
    newCap = x->cap * 2;
    if (newCap < need) newCap = need;
    if (newCap < 16) newCap = 16;
    nb = Pw_AllocChars(newCap);
    if (!nb) return PW_ENOMEM;
    Pw_CopyW(nb, x->buf, x->removedLen + x->insertedLen);
    Pw_Free(x->buf);
    h->bytes += (long)(newCap - x->cap) * (long)sizeof(wchar_t);
    x->buf = nb;
    x->cap = newCap;
    return PW_OK;
}

/* ---- merging --------------------------------------------------------- */

/* Which merge applies to this edit, or HIST_OTHER for none. */
static int MergeKind(const PwHistory *h, int start, int end,
                     const wchar_t *text, int len, int kind)
{
    const PwHistEntry *last;
    int delLen = end - start;

    if (kind == HIST_OTHER || h->count == 0 || h->count != h->undoCount) return HIST_OTHER;
    if (h->groupDepth > 0 || h->savedAt == h->undoCount || h->cleanAt == h->undoCount) {
        return HIST_OTHER;
    }
    last = &h->e[h->count - 1];
    if (last->group != 0 || last->sealed || last->kind != kind) return HIST_OTHER;

    if (kind == HIST_TYPING) {
        if (delLen != 0 || len <= 0) return HIST_OTHER;
        if (start != last->pos + last->insertedLen) return HIST_OTHER;
        if (CountNewlines(text, len) > 0) return HIST_OTHER;
        /* Word granularity: a word starting after a blank is a new step. */
        if (last->insertedLen > 0 &&
            IsBlank(last->buf[last->removedLen + last->insertedLen - 1]) &&
            !IsBlank(text[0])) {
            return HIST_OTHER;
        }
        return HIST_TYPING;
    }
    if (len != 0 || delLen <= 0 || delLen > HIST_MERGE_MAX_REMOVED) return HIST_OTHER;
    if (last->insertedLen != 0) return HIST_OTHER;
    if (kind == HIST_BACKSPACE && end == last->pos) return HIST_BACKSPACE;
    if (kind == HIST_DELETE && start == last->pos) return HIST_DELETE;
    return HIST_OTHER;
}

/* Apply the edit and fold it into the last entry. PW_OK if merged and
 * applied; PW_ENOMEM if the DOCUMENT could not change; PW_EINVAL if the
 * merge could not be prepared (caller falls back to a new entry). */
static int MergeEdit(PwHistory *h, PwDoc *d, int start, int end,
                     const wchar_t *text, int len, int how)
{
    PwHistEntry *last = &h->e[h->count - 1];
    int delLen = end - start;
    wchar_t removed[HIST_MERGE_MAX_REMOVED];
    int i, status;

    /* (MergeKind only picks plain entries: multi-range ones are sealed.) */
    if (GrowEntry(h, last, last->removedLen + last->insertedLen + len + delLen) != PW_OK) {
        return PW_EINVAL;
    }
    if (delLen > 0 && Doc_GetText(d, start, delLen, removed) != PW_OK) return PW_EINVAL;

    status = Doc_Replace(d, start, end, text, len);
    if (status != PW_OK) return PW_ENOMEM;

    if (how == HIST_TYPING) {
        Pw_CopyW(last->buf + last->removedLen + last->insertedLen, text, len);
        last->insertedLen += len;
    } else if (how == HIST_BACKSPACE) {
        /* Removed text grows at the front. insertedLen is 0. */
        Pw_MoveW(last->buf + delLen, last->buf, last->removedLen);
        for (i = 0; i < delLen; i++) last->buf[i] = removed[i];
        last->removedLen += delLen;
        last->pos = start;
    } else {
        for (i = 0; i < delLen; i++) last->buf[last->removedLen + i] = removed[i];
        last->removedLen += delLen;
    }
    return PW_OK;
}

/* Store a new entry for an edit already applied. On failure the history
 * is dropped (the edit stays). */
static void PushEntry(PwHistory *h, PwHistEntry *x)
{
    DiscardRedo(h);
    if (EnsureSlot(h) != PW_OK) {
        FreeEntry(x);
        DropAll(h);
        return;
    }
    h->e[h->count] = *x;
    h->count++;
    h->undoCount = h->count;
    h->bytes += EntryBytes(x);
    if (StartsStep(h, h->count - 1)) h->steps++;

    while ((h->bytes > h->maxBytes || h->steps > h->maxSteps) && EvictOldestStep(h)) {
        /* evict oldest whole steps */
    }
    if (h->bytes > h->maxBytes) DropAll(h);  /* current group alone is too big */
}

/* Apply one entry backward (undo) or forward (redo). Room must have been
 * reserved; a failure means history and document disagree (a bug). */
static int UndoEntry(PwDoc *d, const PwHistEntry *x)
{
    int i, s;

    for (i = Ranges(x) - 1; i >= 0; i--) {
        s = RangeStart(x, i);
        if (Doc_Replace(d, s, s + x->insertedLen, RemovedText(x, i), x->removedLen) != PW_OK) {
            return PW_EIO;
        }
    }
    return PW_OK;
}

static int RedoEntry(PwDoc *d, const PwHistEntry *x)
{
    int i, s;

    for (i = 0; i < Ranges(x); i++) {
        s = RangeStart(x, i);
        if (Doc_Replace(d, s, s + x->removedLen, InsertedText(x), x->insertedLen) != PW_OK) {
            return PW_EIO;
        }
    }
    return PW_OK;
}

/* Room an entry needs, undone or redone: the net growth of its ranges
 * (each range changes by the same amount, so the peak is the total) and
 * every line break it inserts. */
static void UndoNeeds(const PwHistEntry *x, long *grow, long *lines)
{
    int k = Ranges(x);

    if (x->atCount == 0) {
        *grow += x->removedLen;   /* as before 0.4.0.20: gross, a safe bound */
    } else if (x->removedLen > x->insertedLen) {
        *grow += (long)k * (x->removedLen - x->insertedLen);
    }
    *lines += (long)CountNewlines(x->buf, StoredRemoved(x)) * (x->same ? k : 1);
}

static void RedoNeeds(const PwHistEntry *x, long *grow, long *lines)
{
    int k = Ranges(x);

    if (x->atCount == 0) {
        *grow += x->insertedLen;
    } else if (x->insertedLen > x->removedLen) {
        *grow += (long)k * (x->insertedLen - x->removedLen);
    }
    *lines += (long)CountNewlines(InsertedText(x), x->insertedLen) * k;
}

static int Reserve(PwDoc *d, long grow, long lines)
{
    if (grow > PW_MAX_CHARS || lines > PW_MAX_CHARS) return PW_ENOMEM;
    return Doc_Reserve(d, (int)grow, (int)lines);
}

/* ---- public API -------------------------------------------------------- */

void Hist_Init(PwHistory *h, int maxSteps, long maxBytes)
{
    h->e = NULL;
    h->count = 0;
    h->cap = 0;
    h->undoCount = 0;
    h->steps = 0;
    h->bytes = 0;
    h->maxBytes = maxBytes;
    h->maxSteps = maxSteps > 0 ? maxSteps : 1;
    h->groupDepth = 0;
    h->groupId = 0;
    h->nextGroupId = 1;
    h->groupPoisoned = 0;
    h->savedAt = 0;
    h->cleanAt = -1;
    h->dropped = 0;
}

void Hist_Free(PwHistory *h)
{
    FreeAll(h);
    Pw_Free(h->e);
    h->e = NULL;
    h->cap = 0;
}

void Hist_Clear(PwHistory *h, int docIsSaved)
{
    FreeAll(h);
    h->savedAt = docIsSaved ? 0 : -1;
    h->cleanAt = -1;
    h->groupPoisoned = (h->groupDepth > 0);
}

int Hist_Edit(PwHistory *h, PwDoc *d, int start, int end,
              const wchar_t *text, int len, int kind,
              int selStart, int selEnd)
{
    PwHistEntry x;
    int delLen, need, how, status;

    if (!h || !d || start < 0 || end < start || end > Doc_Length(d) ||
        len < 0 || (len > 0 && !text)) {
        return PW_EINVAL;
    }
    delLen = end - start;
    if (delLen == 0 && len == 0) return PW_OK;

    if (h->groupPoisoned) return Doc_Replace(d, start, end, text, len);

    how = MergeKind(h, start, end, text, len, kind);
    if (how != HIST_OTHER) {
        status = MergeEdit(h, d, start, end, text, len, how);
        if (status != PW_EINVAL) return status;
        /* could not merge: record as a new entry instead */
    }

    need = delLen + len;
    x.pos = start;
    x.removedLen = delLen;
    x.insertedLen = len;
    x.cap = need;
    x.selStart = selStart;
    x.selEnd = selEnd;
    x.kind = kind;
    x.group = (h->groupDepth > 0) ? h->groupId : 0;
    x.sealed = (kind == HIST_TYPING && CountNewlines(text, len) > 0);
    x.buf = NULL;
    x.at = NULL;
    x.atCount = 0;
    x.same = 0;

    if (EntryBytes(&x) > h->maxBytes) {
        /* Too big to ever fit: apply, then forget history. */
        status = Doc_Replace(d, start, end, text, len);
        if (status == PW_OK) DropAll(h);
        return status;
    }

    x.buf = Pw_AllocChars(need);
    if (!x.buf) {
        status = Doc_Replace(d, start, end, text, len);
        if (status == PW_OK) DropAll(h);
        return status;
    }
    Doc_GetText(d, start, delLen, x.buf);
    Pw_CopyW(x.buf + delLen, text, len);

    status = Doc_Replace(d, start, end, text, len);
    if (status != PW_OK) {
        Pw_Free(x.buf);
        return status;
    }

    PushEntry(h, &x);
    return PW_OK;
}

/* Do the ranges hold the same text (exactly)? */
static int AllSame(const PwDoc *d, const int *at, int k, int n)
{
    int i, j;

    for (i = 1; i < k; i++) {
        for (j = 0; j < n; j++) {
            if (Doc_CharAt(d, at[i] + j) != Doc_CharAt(d, at[0] + j)) return 0;
        }
    }
    return 1;
}

/* Apply the ranges forward, with no record. Room is reserved. */
static int ApplyEach(PwDoc *d, const int *at, int k, int n, const wchar_t *repl, int m)
{
    int i, s;

    for (i = 0; i < k; i++) {
        s = at[i] + i * (m - n);
        if (Doc_Replace(d, s, s + n, repl, m) != PW_OK) return PW_EIO;
    }
    return PW_OK;
}

int Hist_ReplaceEach(PwHistory *h, PwDoc *d, const int *at, int k, int n,
                     const wchar_t *repl, int m, int selStart, int selEnd)
{
    PwHistEntry x;
    long grow = 0, lines, stored;
    int i, status;

    if (!h || !d || k < 0 || n < 0 || m < 0 || (k > 0 && !at) || (m > 0 && !repl)) {
        return PW_EINVAL;
    }
    for (i = 0; i < k; i++) {
        if (at[i] < 0 || at[i] > Doc_Length(d) - n || (i > 0 && at[i] < at[i - 1] + n)) {
            return PW_EINVAL;
        }
    }
    if (k == 0 || (n == 0 && m == 0)) return PW_OK;

    /* Room first, so the document either changes completely or not at all. */
    if (m > n) grow = (long)k * (m - n);
    lines = (long)k * CountNewlines(repl, m);
    if (grow > PW_MAX_CHARS - Doc_Length(d)) return PW_ENOMEM;
    if (Reserve(d, grow, lines) != PW_OK) return PW_ENOMEM;

    if (h->groupPoisoned) return ApplyEach(d, at, k, n, repl, m);

    x.pos = at[0];
    x.removedLen = n;
    x.insertedLen = m;
    x.selStart = selStart;
    x.selEnd = selEnd;
    x.kind = HIST_OTHER;
    x.group = (h->groupDepth > 0) ? h->groupId : 0;
    x.sealed = 1;
    x.atCount = k;
    x.same = AllSame(d, at, k, n);
    stored = (x.same ? (long)n : (long)k * n) + m;
    x.cap = (stored > PW_MAX_CHARS) ? PW_MAX_CHARS : (int)stored;
    x.buf = NULL;
    x.at = NULL;

    if (stored > PW_MAX_CHARS || EntryBytes(&x) > h->maxBytes) {
        status = ApplyEach(d, at, k, n, repl, m);   /* too big to ever fit */
        if (status == PW_OK) DropAll(h);
        return status;
    }
    x.buf = Pw_AllocChars(x.cap > 0 ? x.cap : 1);
    x.at = Pw_AllocInts(k);
    if (!x.buf || !x.at) {
        Pw_Free(x.buf);
        Pw_Free(x.at);
        status = ApplyEach(d, at, k, n, repl, m);
        if (status == PW_OK) DropAll(h);
        return status;
    }
    Pw_CopyInts(x.at, at, k);
    for (i = 0; i < (x.same ? 1 : k); i++) Doc_GetText(d, at[i], n, x.buf + i * n);
    Pw_CopyW(x.buf + StoredRemoved(&x), repl, m);

    status = ApplyEach(d, at, k, n, repl, m);
    if (status != PW_OK) {
        FreeEntry(&x);
        return status;
    }
    PushEntry(h, &x);
    return PW_OK;
}

int Hist_Undo(PwHistory *h, PwDoc *d, int *selStart, int *selEnd)
{
    int first, lo, i;
    long grow = 0, lines = 0;

    if (!h || !d || h->undoCount == 0) return PW_EINVAL;

    first = h->undoCount - 1;
    lo = first;
    if (h->e[first].group != 0) {
        while (lo > 0 && h->e[lo - 1].group == h->e[first].group) lo--;
    }

    /* Reserve once so the step cannot fail half-way. */
    for (i = lo; i <= first; i++) UndoNeeds(&h->e[i], &grow, &lines);
    if (Reserve(d, grow, lines) != PW_OK) return PW_ENOMEM;

    for (i = first; i >= lo; i--) {
        if (UndoEntry(d, &h->e[i]) != PW_OK) {
            return PW_EIO;  /* history does not match the document: a bug */
        }
    }
    h->undoCount = lo;
    if (lo > 0) h->e[lo - 1].sealed = 1;
    if (selStart) *selStart = h->e[lo].selStart;
    if (selEnd) *selEnd = h->e[lo].selEnd;
    return PW_OK;
}

int Hist_Redo(PwHistory *h, PwDoc *d, int *selStart, int *selEnd)
{
    int lo, hi, i, end;
    long grow = 0, lines = 0;
    PwHistEntry *x;

    if (!h || !d || h->undoCount >= h->count) return PW_EINVAL;

    lo = h->undoCount;
    hi = lo;
    if (h->e[lo].group != 0) {
        while (hi + 1 < h->count && h->e[hi + 1].group == h->e[lo].group) hi++;
    }

    for (i = lo; i <= hi; i++) RedoNeeds(&h->e[i], &grow, &lines);
    if (Reserve(d, grow, lines) != PW_OK) return PW_ENOMEM;

    for (i = lo; i <= hi; i++) {
        if (RedoEntry(d, &h->e[i]) != PW_OK) return PW_EIO;
    }
    h->undoCount = hi + 1;
    h->e[hi].sealed = 1;
    x = &h->e[hi];
    end = RangeStart(x, Ranges(x) - 1) + x->insertedLen;   /* after the last change */
    if (selStart) *selStart = end;
    if (selEnd) *selEnd = end;
    return PW_OK;
}

int Hist_CanUndo(const PwHistory *h)
{
    return h->undoCount > 0;
}

int Hist_CanRedo(const PwHistory *h)
{
    return h->count > h->undoCount;
}

void Hist_BeginGroup(PwHistory *h)
{
    if (h->groupDepth == 0) {
        h->groupId = h->nextGroupId++;
        if (h->nextGroupId <= 0) h->nextGroupId = 1;
        h->groupPoisoned = 0;
        Hist_Seal(h);
    }
    h->groupDepth++;
}

void Hist_EndGroup(PwHistory *h)
{
    if (h->groupDepth <= 0) return;
    h->groupDepth--;
    if (h->groupDepth == 0) {
        h->groupId = 0;
        h->groupPoisoned = 0;
    }
}

void Hist_Seal(PwHistory *h)
{
    if (h->count > 0) h->e[h->count - 1].sealed = 1;
}

void Hist_MarkSaved(PwHistory *h)
{
    Hist_Seal(h);
    h->savedAt = h->undoCount;
    h->cleanAt = -1;
}

void Hist_MarkUnsaved(PwHistory *h)
{
    h->savedAt = -1;   /* no undo position matches the file */
    h->cleanAt = -1;
}

void Hist_MarkClean(PwHistory *h)
{
    Hist_Seal(h);   /* typing after it is a step of its own */
    h->cleanAt = h->undoCount;
}

int Hist_IsDirty(const PwHistory *h)
{
    return h->savedAt != h->undoCount && h->cleanAt != h->undoCount;
}

int Hist_TakeDropped(PwHistory *h)
{
    int r = h->dropped;
    h->dropped = 0;
    return r;
}
